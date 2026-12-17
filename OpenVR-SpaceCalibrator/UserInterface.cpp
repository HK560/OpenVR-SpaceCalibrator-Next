#include "stdafx.h"
#include "UserInterface.h"
#include "Calibration.h"
#include "Configuration.h"
#include "../Version.h"

#include <thread>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui/imgui.h>

struct VRDevice
{
	int id = -1;
	vr::TrackedDeviceClass deviceClass;
	std::string model = "";
	std::string serial = "";
	std::string trackingSystem = "";
	vr::ETrackedControllerRole controllerRole = vr::TrackedControllerRole_Invalid;
};

struct VRState
{
	std::vector<std::string> trackingSystems;
	std::vector<VRDevice> devices;
};

void TextWithWidth(const char *label, const char *text, float width);

static std::string DeviceSerialForId(uint32_t id)
{
	if (!vr::VRSystem() || id == static_cast<uint32_t>(-1) || id >= vr::k_unMaxTrackedDeviceCount)
		return "";
	char buffer[256];
	buffer[0] = 0;
	vr::ETrackedPropertyError error = vr::TrackedProp_Success;
	vr::VRSystem()->GetStringTrackedDeviceProperty(id, vr::Prop_SerialNumber_String, buffer, sizeof(buffer), &error);
	if (error != vr::TrackedProp_Success)
		return "";
	return std::string(buffer);
}

VRState LoadVRState();
void BuildSystemSelection(const VRState &state);
void BuildDeviceSelections(const VRState &state);
void BuildProfileEditor();
void BuildMenu(bool runningInOverlay);

static const ImGuiWindowFlags bareWindowFlags =
	ImGuiWindowFlags_NoTitleBar |
	ImGuiWindowFlags_NoResize |
	ImGuiWindowFlags_NoMove;

namespace
{
	const ImVec4 kColorSuccess(0.24f, 0.78f, 0.44f, 1.0f);
	const ImVec4 kColorInfo(0.30f, 0.72f, 0.96f, 1.0f);
	const ImVec4 kColorWarning(0.95f, 0.68f, 0.20f, 1.0f);
	const ImVec4 kColorDanger(0.92f, 0.30f, 0.28f, 1.0f);
	const ImVec4 kColorMuted(0.62f, 0.66f, 0.72f, 1.0f);

	ImVec4 GuidanceAccentColor(CalibrationGuidance guidance)
	{
		switch (guidance)
		{
		case CalibrationGuidance::CollectingSamples:
		case CalibrationGuidance::Succeeded:
			return kColorSuccess;
		case CalibrationGuidance::MoveTooFast:
		case CalibrationGuidance::MoveTooSlow:
		case CalibrationGuidance::NeedMoreAngles:
		case CalibrationGuidance::SolveRetrying:
			return kColorWarning;
		case CalibrationGuidance::TrackingLost:
		case CalibrationGuidance::Failed:
			return kColorDanger;
		case CalibrationGuidance::Preparing:
		case CalibrationGuidance::Idle:
		default:
			return kColorInfo;
		}
	}

	ImVec4 SpeedAccentColor(CalibrationSpeedState state)
	{
		switch (state)
		{
		case CalibrationSpeedState::Good:
			return kColorSuccess;
		case CalibrationSpeedState::TooFast:
			return kColorDanger;
		case CalibrationSpeedState::TooSlow:
			return kColorWarning;
		case CalibrationSpeedState::Idle:
		default:
			return kColorMuted;
		}
	}

	const char *SpeedStateLabel(CalibrationSpeedState state)
	{
		switch (state)
		{
		case CalibrationSpeedState::Good:
			return "理想";
		case CalibrationSpeedState::TooFast:
			return "过快";
		case CalibrationSpeedState::TooSlow:
			return "过慢";
		case CalibrationSpeedState::Idle:
		default:
			return "待机";
		}
	}

	void DrawGuidanceBanner(const CalibrationLiveTelemetry &telemetry)
	{
		ImGuiStyle &style = ImGui::GetStyle();
		const ImVec4 accent = GuidanceAccentColor(telemetry.guidance);
		const ImVec2 topLeft = ImGui::GetCursorScreenPos();
		const float availWidth = (std::max)(120.0f, ImGui::GetContentRegionAvailWidth());
		const float padX = 18.0f;
		const float padY = 14.0f;
		const float textWrapWidth = (std::max)(80.0f, availWidth - padX * 2.0f);

		const char *title = telemetry.guidanceTitle.empty() ? "准备校准" : telemetry.guidanceTitle.c_str();
		const char *detail = telemetry.guidanceDetail.empty() ? "请缓慢匀速立体画 8 字" : telemetry.guidanceDetail.c_str();

		const ImVec2 titleSize = ImGui::CalcTextSize(title, nullptr, false, textWrapWidth);
		const ImVec2 detailSize = ImGui::CalcTextSize(detail, nullptr, false, textWrapWidth);
		const float bannerHeight = padY * 2.0f + titleSize.y + detailSize.y + style.ItemSpacing.y * 0.5f;

		ImDrawList *drawList = ImGui::GetWindowDrawList();
		const ImVec4 bgColor(accent.x * 0.22f, accent.y * 0.22f, accent.z * 0.22f, 0.35f);
		drawList->AddRectFilled(
			topLeft,
			ImVec2(topLeft.x + availWidth, topLeft.y + bannerHeight),
			ImGui::GetColorU32(bgColor),
			4.0f);
		drawList->AddRectFilled(
			topLeft,
			ImVec2(topLeft.x + 5.0f, topLeft.y + bannerHeight),
			ImGui::GetColorU32(accent),
			2.0f);

		ImGui::SetCursorScreenPos(ImVec2(topLeft.x + padX, topLeft.y + padY));
		ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + textWrapWidth);
		ImGui::TextColored(accent, "%s", title);
		ImGui::SetCursorScreenPos(ImVec2(topLeft.x + padX, topLeft.y + padY + titleSize.y + style.ItemSpacing.y * 0.5f));
		ImGui::TextColored(ImVec4(0.88f, 0.90f, 0.94f, 1.0f), "%s", detail);
		ImGui::PopTextWrapPos();

		ImGui::SetCursorScreenPos(ImVec2(topLeft.x, topLeft.y + bannerHeight + style.ItemSpacing.y));
	}

	void BuildCalibrationProgressModal()
	{
		auto &io = ImGui::GetIO();
		ImGuiStyle &style = ImGui::GetStyle();

		ImGui::SetNextWindowPos(ImVec2(20.0f, 20.0f), ImGuiSetCond_Always);
		ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x - 40.0f, io.DisplaySize.y - 40.0f), ImGuiSetCond_Always);
		ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.09f, 0.10f, 0.12f, 1.0f));
		const bool popupOpened = ImGui::BeginPopupModal("校准进度", nullptr, bareWindowFlags);
		ImGui::PopStyleColor();
		if (!popupOpened)
			return;

		const CalibrationLiveTelemetry &t = CalCtx.liveTelemetry;
		const bool isRunning = CalCtx.state == CalibrationState::Begin || CalCtx.state == CalibrationState::Collecting;

		// 1. 极简顶栏：阶段与算法 + 异常追踪提示与耗时
		const char *algoText = CalCtx.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned
			? "时间对齐（抗延迟）"
			: "原始算法";
		if (isRunning)
			ImGui::Text("正在校准 · %s", algoText);
		else if (CalCtx.lastCalibrationSucceeded)
			ImGui::TextColored(kColorSuccess, "校准完成 · %s", algoText);
		else
			ImGui::TextColored(kColorDanger, "校准未完成 · %s", algoText);

		char rightHeader[96] = "";
		if (isRunning)
		{
			if (!t.referenceTracking && !t.targetTracking)
				snprintf(rightHeader, sizeof rightHeader, "参考/目标丢失  %.1fs / %.0fs", t.elapsedSeconds, t.maxDurationSeconds);
			else if (!t.referenceTracking)
				snprintf(rightHeader, sizeof rightHeader, "参考丢失  %.1fs / %.0fs", t.elapsedSeconds, t.maxDurationSeconds);
			else if (!t.targetTracking)
				snprintf(rightHeader, sizeof rightHeader, "目标丢失  %.1fs / %.0fs", t.elapsedSeconds, t.maxDurationSeconds);
			else
				snprintf(rightHeader, sizeof rightHeader, "%.1fs / %.0fs", t.elapsedSeconds, t.maxDurationSeconds);
		}
		else if (!t.referenceTracking || !t.targetTracking)
		{
			if (!t.referenceTracking && !t.targetTracking)
				snprintf(rightHeader, sizeof rightHeader, "参考/目标丢失");
			else if (!t.referenceTracking)
				snprintf(rightHeader, sizeof rightHeader, "参考丢失");
			else
				snprintf(rightHeader, sizeof rightHeader, "目标丢失");
		}

		if (rightHeader[0] != '\0')
		{
			const float rightWidth = ImGui::CalcTextSize(rightHeader).x;
			const float rightX = ImGui::GetWindowContentRegionMax().x - rightWidth;
			const float leftEndX = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
			if (rightX > leftEndX + 20.0f)
			{
				ImGui::SameLine();
				ImGui::SetCursorPosX(rightX);
				if (!t.referenceTracking || !t.targetTracking)
				{
					const char *lossText = (!t.referenceTracking && !t.targetTracking)
						? "参考/目标丢失"
						: (!t.referenceTracking ? "参考丢失" : "目标丢失");
					ImGui::TextColored(kColorDanger, "%s", lossText);
					if (isRunning)
					{
						ImGui::SameLine(0.0f, 0.0f);
						ImGui::TextColored(kColorMuted, "  %.1fs / %.0fs", t.elapsedSeconds, t.maxDurationSeconds);
					}
				}
				else if (isRunning)
				{
					ImGui::TextColored(kColorMuted, "%.1fs / %.0fs", t.elapsedSeconds, t.maxDurationSeconds);
				}
			}
		}

		ImGui::Dummy(ImVec2(0.0f, 10.0f));

		// 2. 唯一视觉焦点：操作引导横幅
		DrawGuidanceBanner(t);
		ImGui::Dummy(ImVec2(0.0f, 4.0f));

		// 3. 唯一主进度条（仅运行中或存在已采集样本/成功时显示）
		if (isRunning || CalCtx.lastCalibrationSucceeded || t.collectedSamples > 0)
		{
			const float sampleFraction = t.targetSamples > 0
				? (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(t.collectedSamples) / static_cast<float>(t.targetSamples)))
				: 0.0f;
			char sampleOverlay[64];
			snprintf(
				sampleOverlay, sizeof sampleOverlay,
				"有效样本 %d / %d (%d%%)",
				t.collectedSamples,
				t.targetSamples,
				static_cast<int>(sampleFraction * 100.0f + 0.5f));
			ImGui::PushStyleColor(ImGuiCol_PlotHistogram, GuidanceAccentColor(t.guidance));
			ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.12f, 0.14f, 0.18f, 1.0f));
			ImGui::ProgressBar(sampleFraction, ImVec2(-1.0f, ImGui::GetTextLineHeight() * 1.4f), sampleOverlay);
			ImGui::PopStyleColor(2);
			ImGui::Dummy(ImVec2(0.0f, 10.0f));
		}

		// 4. 轻量单行状态 / 最终质量摘要
		if (isRunning)
		{
			ImGui::Columns(2, "LiveStatusRow", false);
			ImGui::TextColored(kColorMuted, "速度：");
			ImGui::SameLine(0.0f, 0.0f);
			ImGui::TextColored(SpeedAccentColor(t.speedState), "%s", SpeedStateLabel(t.speedState));
			if (t.speedState != CalibrationSpeedState::Idle)
			{
				ImGui::SameLine(0.0f, 0.0f);
				ImGui::TextColored(kColorMuted, "  (%.0f °/s)", t.angularSpeedDegPerSec);
			}
			ImGui::NextColumn();

			ImGui::TextColored(kColorMuted, "角度覆盖：");
			ImGui::SameLine(0.0f, 0.0f);
			if (t.collectedSamples < 3)
			{
				ImGui::TextColored(kColorMuted, "待采集");
			}
			else if (t.coverageSufficient)
			{
				ImGui::TextColored(kColorSuccess, "已达标");
			}
			else
			{
				ImGui::TextColored(kColorWarning, "进行中 %.0f%%", t.coverageProgress * 100.0);
			}
			ImGui::Columns(1);
			ImGui::Dummy(ImVec2(0.0f, 10.0f));
		}
		else if (CalCtx.lastCalibrationSucceeded)
		{
			if (CalCtx.lastQuality.temporalAligned)
			{
				ImGui::Text(
					"旋转残差 %.3f°  ·  位置残差 %.2f mm  ·  内点 %d/%d  ·  对齐 %+.1f ms",
					CalCtx.lastQuality.rotationRmsDeg,
					CalCtx.lastQuality.positionRmsMm,
					CalCtx.lastQuality.inlierCount,
					CalCtx.lastQuality.inputCount,
					CalCtx.lastQuality.estimatedTimeOffsetMs);
			}
			else
			{
				ImGui::Text(
					"旋转残差 %.3f°  ·  位置残差 %.2f mm  ·  内点 %d/%d",
					CalCtx.lastQuality.rotationRmsDeg,
					CalCtx.lastQuality.positionRmsMm,
					CalCtx.lastQuality.inlierCount,
					CalCtx.lastQuality.inputCount);
			}
			ImGui::Dummy(ImVec2(0.0f, 10.0f));
		}

		// 5. 默认折叠的详细日志 + 固定底栏按钮
		const float buttonHeight = ImGui::GetTextLineHeight() * 2.0f;
		const float footerReserve = buttonHeight + style.ItemSpacing.y * 2.0f;
		if (ImGui::CollapsingHeader("详细日志"))
		{
			const float logHeight = (std::max)(80.0f, ImGui::GetContentRegionAvail().y - footerReserve);
			static uint64_t s_lastScrolledLogRevision = 0;

			ImGui::BeginChild("CalibrationLogRegion", ImVec2(0.0f, logHeight), false);
			for (size_t i = 0; i < CalCtx.messages.size(); ++i)
			{
				const CalibrationContext::Message &message = CalCtx.messages[i];
				if (message.type == CalibrationContext::Message::String && !message.str.empty())
					ImGui::TextWrapped("%s", message.str.c_str());
			}
			if (CalCtx.logRevision != s_lastScrolledLogRevision)
			{
				ImGui::SetScrollHere(1.0f);
				s_lastScrolledLogRevision = CalCtx.logRevision;
			}
			ImGui::EndChild();
		}

		const float bottomY = ImGui::GetWindowHeight() - style.WindowPadding.y - buttonHeight;
		if (bottomY > ImGui::GetCursorPosY())
			ImGui::SetCursorPosY(bottomY);

		const float availButtonWidth = (std::max)(120.0f, ImGui::GetContentRegionAvailWidth());
		if (isRunning)
		{
			if (ImGui::Button("取消校准", ImVec2(availButtonWidth, buttonHeight)))
			{
				CancelCalibration();
				ImGui::CloseCurrentPopup();
			}
		}
		else if (!CalCtx.lastCalibrationSucceeded)
		{
			const float halfWidth = (availButtonWidth - style.ItemSpacing.x) * 0.5f;
			if (ImGui::Button("重新校准", ImVec2(halfWidth, buttonHeight)))
				StartCalibration();
			ImGui::SameLine();
			if (ImGui::Button("关闭", ImVec2(halfWidth, buttonHeight)))
				ImGui::CloseCurrentPopup();
		}
		else
		{
			if (ImGui::Button("关闭", ImVec2(availButtonWidth, buttonHeight)))
				ImGui::CloseCurrentPopup();
		}

		ImGui::EndPopup();
	}
}

void BuildMainWindow(bool runningInOverlay)
{
	auto &io = ImGui::GetIO();

	ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiSetCond_Always);
	ImGui::SetNextWindowSize(io.DisplaySize, ImGuiSetCond_Always);

	if (!ImGui::Begin("MainWindow", nullptr, bareWindowFlags))
	{
		ImGui::End();
		return;
	}

	ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ImGui::GetStyleColorVec4(ImGuiCol_Button));

	auto state = LoadVRState();
	BuildSystemSelection(state);
	BuildDeviceSelections(state);
	BuildMenu(runningInOverlay);

	ImGui::PopStyleColor();
	ImGui::End();
}

void BuildMenu(bool runningInOverlay)
{
	ImGuiStyle &style = ImGui::GetStyle();
	const float bottomLineHeight = ImGui::GetItemsLineHeightWithSpacing() * 1.6f;
	bool openCalibrationPopup = false;

	ImGui::Dummy(ImVec2(0.0f, 4.0f));
	const float scrollHeight = (std::max)(120.0f, ImGui::GetContentRegionAvail().y - bottomLineHeight - style.ItemSpacing.y);
	ImGui::BeginChild("MainMenuScroll", ImVec2(0.0f, scrollHeight), false);

	if (CalCtx.state == CalibrationState::None)
	{
		if (CalCtx.validProfile && !CalCtx.enabled)
		{
			ImGui::TextColored(ImColor(0.8f, 0.2f, 0.2f), "未检测到参考（%s）头显，配置已禁用", CalCtx.referenceTrackingSystem.c_str());
			ImGui::Dummy(ImVec2(0.0f, 4.0f));
		}

		float width = ImGui::GetContentRegionAvailWidth(), scale = 1.0f;
		if (CalCtx.validProfile)
		{
			width -= style.FramePadding.x * 4.0f;
			scale = 1.0f / 3.0f;
		}

		if (ImGui::Button("开始校准", ImVec2(width * scale, ImGui::GetTextLineHeight() * 2)))
		{
			openCalibrationPopup = true;
			StartCalibration();
		}

		if (CalCtx.validProfile)
		{
			ImGui::SameLine();
			if (ImGui::Button("编辑校准", ImVec2(width * scale, ImGui::GetTextLineHeight() * 2)))
			{
				CalCtx.state = CalibrationState::Editing;
			}

			ImGui::SameLine();
			if (ImGui::Button("清除校准", ImVec2(width * scale, ImGui::GetTextLineHeight() * 2)))
			{
				CalCtx.Clear();
				SaveProfile(CalCtx);
			}
		}

		width = ImGui::GetContentRegionAvailWidth();
		scale = 1.0f;
		if (CalCtx.chaperone.valid)
		{
			width -= style.FramePadding.x * 2.0f;
			scale = 0.5;
		}

		ImGui::Dummy(ImVec2(0.0f, 4.0f));
		if (ImGui::Button("将房间边界复制到配置", ImVec2(width * scale, ImGui::GetTextLineHeight() * 2)))
		{
			LoadChaperoneBounds();
			SaveProfile(CalCtx);
		}

		if (CalCtx.chaperone.valid)
		{
			ImGui::SameLine();
			if (ImGui::Button("粘贴房间边界", ImVec2(width * scale, ImGui::GetTextLineHeight() * 2)))
			{
				ApplyChaperoneBounds();
			}

			if (ImGui::Checkbox(" 几何重置时自动粘贴房间边界", &CalCtx.chaperone.autoApply))
			{
				SaveProfile(CalCtx);
			}
		}

		ImGui::Dummy(ImVec2(0.0f, 4.0f));
		auto speed = CalCtx.calibrationSpeed;

		ImGui::Columns(4, NULL, false);
		ImGui::Text("校准速度");

		ImGui::NextColumn();
		if (ImGui::RadioButton(" 快速          ", speed == CalibrationContext::FAST))
			CalCtx.calibrationSpeed = CalibrationContext::FAST;

		ImGui::NextColumn();
		if (ImGui::RadioButton(" 慢速          ", speed == CalibrationContext::SLOW))
			CalCtx.calibrationSpeed = CalibrationContext::SLOW;

		ImGui::NextColumn();
		if (ImGui::RadioButton(" 极慢          ", speed == CalibrationContext::VERY_SLOW))
			CalCtx.calibrationSpeed = CalibrationContext::VERY_SLOW;

		ImGui::Columns(1);

		ImGui::Dummy(ImVec2(0.0f, 4.0f));
		ImGui::Columns(3, NULL, false);
		ImGui::Text("校准算法");

		ImGui::NextColumn();
		if (ImGui::RadioButton(" 原始算法（默认）", CalCtx.calibrationAlgorithm == CalibrationAlgorithm::Original) &&
			CalCtx.calibrationAlgorithm != CalibrationAlgorithm::Original)
		{
			CalCtx.calibrationAlgorithm = CalibrationAlgorithm::Original;
			SaveProfile(CalCtx);
		}

		ImGui::NextColumn();
		if (ImGui::RadioButton(" 时间对齐（抗延迟）", CalCtx.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned) &&
			CalCtx.calibrationAlgorithm != CalibrationAlgorithm::TimeAligned)
		{
			CalCtx.calibrationAlgorithm = CalibrationAlgorithm::TimeAligned;
			SaveProfile(CalCtx);
		}

		ImGui::Columns(1);
		ImGui::TextColored(ImColor(0.9f, 0.7f, 0.2f), "提示：请缓慢匀速画 8 字，速度过快会降低校准精度");

		ImGui::Dummy(ImVec2(0.0f, 4.0f));
		if (CalCtx.validProfile)
		{
			if (ImGui::Checkbox(" 启用连续校准（需将目标设备固定在参考设备上）", &CalCtx.continuousCalibration))
			{
				if (CalCtx.continuousCalibration)
				{
					CalCtx.continuousReferenceSerial = DeviceSerialForId(CalCtx.referenceID);
					CalCtx.continuousTargetSerial = DeviceSerialForId(CalCtx.targetID);
					CalCtx.continuousStatusMessage = "连续校准：等待运行";
				}
				else
				{
					CalCtx.continuousStatusMessage.clear();
				}
				SaveProfile(CalCtx);
			}
		}
		else
		{
			ImGui::TextDisabled("完成一次校准后可启用连续校准");
		}

		if (!CalCtx.continuousStatusMessage.empty())
			ImGui::TextWrapped("%s", CalCtx.continuousStatusMessage.c_str());

		if (CalCtx.hasQualityReport)
		{
			if (CalCtx.lastCalibrationSucceeded)
			{
				ImGui::Text(
					"上次校准：旋转残差 %.3f°，位置残差 %.2f mm，内点 %d/%d，剔除 %d",
					CalCtx.lastQuality.rotationRmsDeg,
					CalCtx.lastQuality.positionRmsMm,
					CalCtx.lastQuality.inlierCount,
					CalCtx.lastQuality.inputCount,
					CalCtx.lastQuality.rejectedCount);
				if (CalCtx.lastQuality.temporalAligned)
				{
					if (CalCtx.lastQuality.estimatedTimeOffsetMs >= 0.0)
					{
						ImGui::Text(
							"时间对齐：估计目标延迟 %.1f ms，已校正",
							CalCtx.lastQuality.estimatedTimeOffsetMs);
					}
					else
					{
						ImGui::Text(
							"时间对齐：估计目标超前 %.1f ms（参考滞后），已校正",
							std::abs(CalCtx.lastQuality.estimatedTimeOffsetMs));
					}
				}
			}
			else if (!CalCtx.lastFailureReason.empty())
			{
				ImGui::TextColored(ImColor(0.8f, 0.2f, 0.2f), "上次校准失败：%s", CalCtx.lastFailureReason.c_str());
			}
		}
	}
	else if (CalCtx.state == CalibrationState::Editing)
	{
		BuildProfileEditor();

		if (ImGui::Button("保存配置", ImVec2(ImGui::GetWindowContentRegionWidth(), ImGui::GetTextLineHeight() * 2)))
		{
			SaveProfile(CalCtx);
			CalCtx.state = CalibrationState::None;
		}
	}
	else
	{
		ImGui::Button("正在校准...", ImVec2(ImGui::GetWindowContentRegionWidth(), ImGui::GetTextLineHeight() * 2));
	}

	ImGui::EndChild();

	if (openCalibrationPopup)
		ImGui::OpenPopup("校准进度");

	ImGui::SetNextWindowPos(ImVec2(10.0f, ImGui::GetWindowHeight() - ImGui::GetItemsLineHeightWithSpacing()));
	ImGui::BeginChild("bottom line", ImVec2(ImGui::GetWindowWidth() - 20.0f, ImGui::GetItemsLineHeightWithSpacing() * 2), false);
	ImGui::Text("OpenVR 空间校准器 v" SPACECAL_VERSION_STRING " - 作者 tach/pushrax");
	if (runningInOverlay)
	{
		ImGui::SameLine();
		ImGui::Text("- 关闭 VR 面板后可使用鼠标");
	}
	ImGui::EndChild();

	BuildCalibrationProgressModal();
}

void BuildSystemSelection(const VRState &state)
{
	if (state.trackingSystems.empty())
	{
		ImGui::Text("未检测到任何被追踪的设备");
		return;
	}

	ImGuiStyle &style = ImGui::GetStyle();
	float paneWidth = ImGui::GetWindowContentRegionWidth() / 2 - style.FramePadding.x;

	TextWithWidth("ReferenceSystemLabel", "参考空间", paneWidth);
	ImGui::SameLine();
	TextWithWidth("TargetSystemLabel", "目标空间", paneWidth);

	int currentReferenceSystem = -1;
	int currentTargetSystem = -1;
	int firstReferenceSystemNotTargetSystem = -1;

	std::vector<const char *> referenceSystems;
	for (auto &str : state.trackingSystems)
	{
		if (str == CalCtx.referenceTrackingSystem)
		{
			currentReferenceSystem = (int) referenceSystems.size();
		}
		else if (firstReferenceSystemNotTargetSystem == -1 && str != CalCtx.targetTrackingSystem)
		{
			firstReferenceSystemNotTargetSystem = (int) referenceSystems.size();
		}
		referenceSystems.push_back(str.c_str());
	}

	if (currentReferenceSystem == -1 && CalCtx.referenceTrackingSystem == "")
	{
		currentReferenceSystem = firstReferenceSystemNotTargetSystem;
	}

	ImGui::PushItemWidth(paneWidth);
	ImGui::Combo("##ReferenceTrackingSystem", &currentReferenceSystem, &referenceSystems[0], (int) referenceSystems.size());

	if (currentReferenceSystem != -1 && currentReferenceSystem < (int) referenceSystems.size())
	{
		CalCtx.referenceTrackingSystem = std::string(referenceSystems[currentReferenceSystem]);
		if (CalCtx.referenceTrackingSystem == CalCtx.targetTrackingSystem)
			CalCtx.targetTrackingSystem = "";
	}

	if (CalCtx.targetTrackingSystem == "")
		currentTargetSystem = 0;

	std::vector<const char *> targetSystems;
	for (auto &str : state.trackingSystems)
	{
		if (str != CalCtx.referenceTrackingSystem)
		{
			if (str != "" && str == CalCtx.targetTrackingSystem)
				currentTargetSystem = (int) targetSystems.size();
			targetSystems.push_back(str.c_str());
		}
	}

	ImGui::SameLine();
	ImGui::Combo("##TargetTrackingSystem", &currentTargetSystem, &targetSystems[0], (int) targetSystems.size());

	if (currentTargetSystem != -1 && currentTargetSystem < targetSystems.size())
	{
		CalCtx.targetTrackingSystem = std::string(targetSystems[currentTargetSystem]);
	}

	ImGui::PopItemWidth();
}

void AppendSeparated(std::string &buffer, const std::string &suffix)
{
	if (!buffer.empty())
		buffer += " | ";
	buffer += suffix;
}

std::string LabelString(const VRDevice &device)
{
	std::string label;

	/*if (device.controllerRole == vr::TrackedControllerRole_LeftHand)
		label = "Left Controller";
	else if (device.controllerRole == vr::TrackedControllerRole_RightHand)
		label = "Right Controller";
	else if (device.deviceClass == vr::TrackedDeviceClass_Controller)
		label = "Controller";
	else if (device.deviceClass == vr::TrackedDeviceClass_HMD)
		label = "HMD";
	else if (device.deviceClass == vr::TrackedDeviceClass_GenericTracker)
		label = "Tracker";*/

	AppendSeparated(label, device.model);
	AppendSeparated(label, device.serial);
	return label;
}

void BuildDeviceSelection(const VRState &state, int &selected, const std::string &system)
{
	ImGui::TextColored(ImColor(0.5f, 0.5f, 0.5f), "设备来源：%s", system.c_str());

	if (selected != -1)
	{
		bool matched = false;
		for (auto &device : state.devices)
		{
			if (device.trackingSystem != system)
				continue;

			if (selected == device.id)
			{
				matched = true;
				break;
			}
		}

		if (!matched)
		{
			// Device is no longer present.
			selected = -1;
		}
	}

	if (selected == -1)
	{
		for (auto &device : state.devices)
		{
			if (device.trackingSystem != system)
				continue;

			if (device.controllerRole == vr::TrackedControllerRole_LeftHand)
			{
				selected = device.id;
				break;
			}
		}
	}

	for (auto &device : state.devices)
	{
		if (device.trackingSystem != system)
			continue;

		if (selected == -1)
			selected = device.id;

		auto label = LabelString(device);
		if (ImGui::Selectable(label.c_str(), selected == device.id))
			selected = device.id;
	}
}

void BuildDeviceSelections(const VRState &state)
{
	ImGuiStyle &style = ImGui::GetStyle();
	ImVec2 paneSize(ImGui::GetWindowContentRegionWidth() / 2 - style.FramePadding.x, ImGui::GetTextLineHeightWithSpacing() * 5 + style.ItemSpacing.y * 4);

	ImGui::BeginChild("left device pane", paneSize, true);
	static int selectedRefDevice = -1;
	BuildDeviceSelection(state, selectedRefDevice, CalCtx.referenceTrackingSystem);
	CalCtx.referenceID = selectedRefDevice;
	ImGui::EndChild();

	ImGui::SameLine();

	ImGui::BeginChild("right device pane", paneSize, true);
	static int selectedCalDevice = -1;
	BuildDeviceSelection(state, selectedCalDevice, CalCtx.targetTrackingSystem);
	CalCtx.targetID = selectedCalDevice;
	ImGui::EndChild();

	if (ImGui::Button("识别所选设备（闪烁指示灯或振动）", ImVec2(ImGui::GetWindowContentRegionWidth(), ImGui::GetTextLineHeightWithSpacing() + 4.0f)))
	{
		for (unsigned i = 0; i < 100; ++i)
		{
			vr::VRSystem()->TriggerHapticPulse(CalCtx.targetID, 0, 2000);
			vr::VRSystem()->TriggerHapticPulse(CalCtx.referenceID, 0, 2000);
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
	}
}

VRState LoadVRState()
{
	VRState state;
	auto &trackingSystems = state.trackingSystems;

	char buffer[vr::k_unMaxPropertyStringSize];

	for (uint32_t id = 0; id < vr::k_unMaxTrackedDeviceCount; ++id)
	{
		vr::ETrackedPropertyError err = vr::TrackedProp_Success;
		auto deviceClass = vr::VRSystem()->GetTrackedDeviceClass(id);
		if (deviceClass == vr::TrackedDeviceClass_Invalid)
			continue;

		if (deviceClass != vr::TrackedDeviceClass_TrackingReference)
		{
			vr::VRSystem()->GetStringTrackedDeviceProperty(id, vr::Prop_TrackingSystemName_String, buffer, vr::k_unMaxPropertyStringSize, &err);

			if (err == vr::TrackedProp_Success)
			{
				std::string system(buffer);
				auto existing = std::find(trackingSystems.begin(), trackingSystems.end(), system);
				if (existing != trackingSystems.end())
				{
					if (deviceClass == vr::TrackedDeviceClass_HMD)
					{
						trackingSystems.erase(existing);
						trackingSystems.insert(trackingSystems.begin(), system);
					}
				}
				else
				{
					trackingSystems.push_back(system);
				}

				VRDevice device;
				device.id = id;
				device.deviceClass = deviceClass;
				device.trackingSystem = system;

				vr::VRSystem()->GetStringTrackedDeviceProperty(id, vr::Prop_ModelNumber_String, buffer, vr::k_unMaxPropertyStringSize, &err);
				device.model = std::string(buffer);

				vr::VRSystem()->GetStringTrackedDeviceProperty(id, vr::Prop_SerialNumber_String, buffer, vr::k_unMaxPropertyStringSize, &err);
				device.serial = std::string(buffer);

				device.controllerRole = (vr::ETrackedControllerRole) vr::VRSystem()->GetInt32TrackedDeviceProperty(id, vr::Prop_ControllerRoleHint_Int32, &err);
				state.devices.push_back(device);
			}
			else
			{
				printf("failed to get tracking system name for id %d\n", id);
			}
		}
	}

	return state;
}

void BuildProfileEditor()
{
	ImGuiStyle &style = ImGui::GetStyle();
	float width = ImGui::GetWindowContentRegionWidth() / 3.0f - style.FramePadding.x;
	float widthF = width - style.FramePadding.x;

	TextWithWidth("YawLabel", "偏航角", width);
	ImGui::SameLine();
	TextWithWidth("PitchLabel", "俯仰角", width);
	ImGui::SameLine();
	TextWithWidth("RollLabel", "翻滚角", width);

	const Eigen::Vector3d previousRotation = CalCtx.calibratedRotation;

	ImGui::PushItemWidth(widthF);
	ImGui::InputDouble("##Yaw", &CalCtx.calibratedRotation(1), 0.1, 1.0, "%.8f");
	ImGui::SameLine();
	ImGui::InputDouble("##Pitch", &CalCtx.calibratedRotation(2), 0.1, 1.0, "%.8f");
	ImGui::SameLine();
	ImGui::InputDouble("##Roll", &CalCtx.calibratedRotation(0), 0.1, 1.0, "%.8f");

	if ((CalCtx.calibratedRotation - previousRotation).squaredNorm() > 0.0)
		CalCtx.calibratedRotationQuaternion = NormalizeQuaternion(QuaternionFromEulerAngles(CalCtx.calibratedRotation));

	if (std::abs(std::abs(CalCtx.calibratedRotation(1)) - 90.0) < 1.0)
		ImGui::TextColored(ImColor(0.9f, 0.7f, 0.2f), "偏航角接近 90°，欧拉角编辑可能不稳定");

	TextWithWidth("XLabel", "X", width);
	ImGui::SameLine();
	TextWithWidth("YLabel", "Y", width);
	ImGui::SameLine();
	TextWithWidth("ZLabel", "Z", width);

	ImGui::InputDouble("##X", &CalCtx.calibratedTranslation(0), 1.0, 10.0, "%.8f");
	ImGui::SameLine();
	ImGui::InputDouble("##Y", &CalCtx.calibratedTranslation(1), 1.0, 10.0, "%.8f");
	ImGui::SameLine();
	ImGui::InputDouble("##Z", &CalCtx.calibratedTranslation(2), 1.0, 10.0, "%.8f");

	TextWithWidth("ScaleLabel", "缩放比例", width);

	ImGui::InputDouble("##Scale", &CalCtx.calibratedScale, 0.0001, 0.01, "%.8f");
	if (CalCtx.calibratedScale < 0.01)
		CalCtx.calibratedScale = 0.01;
	ImGui::PopItemWidth();
}

void TextWithWidth(const char *label, const char *text, float width)
{
	ImGui::BeginChild(label, ImVec2(width, ImGui::GetTextLineHeightWithSpacing()));
	ImGui::Text(text);
	ImGui::EndChild();
}
