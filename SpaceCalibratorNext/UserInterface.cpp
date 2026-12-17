#include "stdafx.h"
#include "UserInterface.h"
#include "UIStyle.h"
#include "Calibration.h"
#include "Configuration.h"
#include "../Version.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <imgui/imgui.h>

struct VRDevice
{
	int id = -1;
	vr::TrackedDeviceClass deviceClass = vr::TrackedDeviceClass_Invalid;
	std::string model;
	std::string serial;
	std::string trackingSystem;
	vr::ETrackedControllerRole controllerRole = vr::TrackedControllerRole_Invalid;
	bool trackingValid = false;
};

struct VRState
{
	std::vector<std::string> trackingSystems;
	std::vector<VRDevice> devices;
};

namespace
{
	enum class MainTab
	{
		Calibration = 0,
		Advanced = 1
	};

	enum class PreviewPreset
	{
		Uncalibrated = 0,
		Calibrated = 1,
		CalibratingGood = 2,
		CalibratingTooFast = 3,
		CalibratingNeedAngles = 4,
		CalibratingTrackingLost = 5,
		CalibratedModal = 6,
		ContinuousRunning = 7,
		ContinuousWarning = 8
	};

	const ImGuiWindowFlags kBareWindowFlags =
		ImGuiWindowFlags_NoTitleBar |
		ImGuiWindowFlags_NoResize |
		ImGuiWindowFlags_NoMove;

	MainTab g_activeTab = MainTab::Calibration;

	// 非阻塞设备识别触觉脉冲状态
	double g_identifyEndTime = -1.0;
	double g_lastHapticPulseTime = -1.0;

	// 清除配置二次确认截止时间
	double g_clearConfirmDeadline = -1.0;

	// 手动微调备份（支持取消/切页自动还原，不污染已生效配置）
	bool g_hasEditBackup = false;
	Eigen::Vector3d g_editBackupRotation = Eigen::Vector3d::Zero();
	Eigen::Quaterniond g_editBackupQuaternion = Eigen::Quaterniond::Identity();
	Eigen::Vector3d g_editBackupTranslation = Eigen::Vector3d::Zero();
	double g_editBackupScale = 1.0;

	// 离线预览模式状态
	PreviewPreset g_previewPreset = PreviewPreset::Uncalibrated;
	bool g_previewInitialized = false;
	bool g_previewShowSwitcher = true;

	// 主页“持续校准”启动模式偏好（勾选后需点击“开始持续校准”才进入持续校准界面）
	bool g_continuousModeSelected = false;

	bool IsModalPreviewPreset(PreviewPreset preset)
	{
		return preset == PreviewPreset::CalibratingGood ||
			preset == PreviewPreset::CalibratingTooFast ||
			preset == PreviewPreset::CalibratingNeedAngles ||
			preset == PreviewPreset::CalibratingTrackingLost ||
			preset == PreviewPreset::CalibratedModal;
	}

	std::string DeviceSerialForId(uint32_t id, bool previewMode)
	{
		if (previewMode)
		{
			if (id == 0) return "LHR-INDEX-HMD01";
			if (id == 1) return "LHR-KNUCKLES-L01";
			if (id == 3) return "WMHD-QUEST-L01";
			return "SIM-DEVICE";
		}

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

	UIDeviceIconType DeviceIconForDevice(const VRDevice &device)
	{
		if (device.deviceClass == vr::TrackedDeviceClass_HMD)
			return UIDeviceIconType::Hmd;
		if (device.deviceClass == vr::TrackedDeviceClass_GenericTracker)
			return UIDeviceIconType::Tracker;
		if (device.deviceClass == vr::TrackedDeviceClass_Controller)
		{
			if (device.controllerRole == vr::TrackedControllerRole_LeftHand)
				return UIDeviceIconType::LeftController;
			if (device.controllerRole == vr::TrackedControllerRole_RightHand)
				return UIDeviceIconType::RightController;
			return UIDeviceIconType::Controller;
		}
		return UIDeviceIconType::Generic;
	}

	VRState LoadLiveVRState()
	{
		VRState state;
		if (!vr::VRSystem())
			return state;

		auto &trackingSystems = state.trackingSystems;
		char buffer[vr::k_unMaxPropertyStringSize];

		for (uint32_t id = 0; id < vr::k_unMaxTrackedDeviceCount; ++id)
		{
			vr::ETrackedPropertyError err = vr::TrackedProp_Success;
			const auto deviceClass = vr::VRSystem()->GetTrackedDeviceClass(id);
			if (deviceClass == vr::TrackedDeviceClass_Invalid)
				continue;

			if (deviceClass != vr::TrackedDeviceClass_TrackingReference)
			{
				buffer[0] = 0;
				vr::VRSystem()->GetStringTrackedDeviceProperty(
					id, vr::Prop_TrackingSystemName_String, buffer, vr::k_unMaxPropertyStringSize, &err);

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
					device.id = static_cast<int>(id);
					device.deviceClass = deviceClass;
					device.trackingSystem = system;
					device.trackingValid = CalCtx.devicePoses[id].bPoseIsValid;

					buffer[0] = 0;
					vr::VRSystem()->GetStringTrackedDeviceProperty(
						id, vr::Prop_ModelNumber_String, buffer, vr::k_unMaxPropertyStringSize, &err);
					device.model = (err == vr::TrackedProp_Success) ? std::string(buffer) : "";

					buffer[0] = 0;
					vr::VRSystem()->GetStringTrackedDeviceProperty(
						id, vr::Prop_SerialNumber_String, buffer, vr::k_unMaxPropertyStringSize, &err);
					device.serial = (err == vr::TrackedProp_Success) ? std::string(buffer) : "";

					device.controllerRole = static_cast<vr::ETrackedControllerRole>(
						vr::VRSystem()->GetInt32TrackedDeviceProperty(id, vr::Prop_ControllerRoleHint_Int32, &err));
					state.devices.push_back(device);
				}
			}
		}

		return state;
	}

	VRState BuildPreviewVRState()
	{
		VRState state;
		state.trackingSystems.push_back("lighthouse");
		state.trackingSystems.push_back("oculus");

		VRDevice hmd;
		hmd.id = 0;
		hmd.deviceClass = vr::TrackedDeviceClass_HMD;
		hmd.model = "Valve Index HMD";
		hmd.serial = "LHR-INDEX-HMD01";
		hmd.trackingSystem = "lighthouse";
		hmd.trackingValid = true;
		state.devices.push_back(hmd);

		VRDevice leftRef;
		leftRef.id = 1;
		leftRef.deviceClass = vr::TrackedDeviceClass_Controller;
		leftRef.model = "Knuckles Left";
		leftRef.serial = "LHR-KNUCKLES-L01";
		leftRef.trackingSystem = "lighthouse";
		leftRef.controllerRole = vr::TrackedControllerRole_LeftHand;
		leftRef.trackingValid = true;
		state.devices.push_back(leftRef);

		VRDevice rightRef;
		rightRef.id = 2;
		rightRef.deviceClass = vr::TrackedDeviceClass_Controller;
		rightRef.model = "Knuckles Right";
		rightRef.serial = "LHR-KNUCKLES-R01";
		rightRef.trackingSystem = "lighthouse";
		rightRef.controllerRole = vr::TrackedControllerRole_RightHand;
		rightRef.trackingValid = false;
		state.devices.push_back(rightRef);

		VRDevice leftTarget;
		leftTarget.id = 3;
		leftTarget.deviceClass = vr::TrackedDeviceClass_Controller;
		leftTarget.model = "Quest Touch Left";
		leftTarget.serial = "WMHD-QUEST-L01";
		leftTarget.trackingSystem = "oculus";
		leftTarget.controllerRole = vr::TrackedControllerRole_LeftHand;
		leftTarget.trackingValid = true;
		state.devices.push_back(leftTarget);

		VRDevice tracker;
		tracker.id = 4;
		tracker.deviceClass = vr::TrackedDeviceClass_GenericTracker;
		tracker.model = "VIVE Tracker 3.0";
		tracker.serial = "LHR-TRACKER-01";
		tracker.trackingSystem = "oculus";
		tracker.trackingValid = true;
		state.devices.push_back(tracker);

		return state;
	}

	void ApplyPreviewPreset(PreviewPreset preset)
	{
		g_previewPreset = preset;
		CalCtx.Clear();
		CalCtx.referenceTrackingSystem = "lighthouse";
		CalCtx.targetTrackingSystem = "oculus";
		CalCtx.referenceID = 1;
		CalCtx.targetID = 3;
		CalCtx.calibrationAlgorithm = CalibrationAlgorithm::TimeAligned;

		switch (preset)
		{
		case PreviewPreset::Uncalibrated:
			g_continuousModeSelected = false;
			break;

		case PreviewPreset::Calibrated:
			CalCtx.validProfile = true;
			CalCtx.enabled = true;
			CalCtx.calibratedRotation = Eigen::Vector3d(1.25, -14.80, 0.45);
			CalCtx.calibratedRotationQuaternion = NormalizeQuaternion(QuaternionFromEulerAngles(CalCtx.calibratedRotation));
			CalCtx.calibratedTranslation = Eigen::Vector3d(18.4, -4.2, -31.6);
			CalCtx.calibratedScale = 1.0;
			CalCtx.hasQualityReport = true;
			CalCtx.lastCalibrationSucceeded = true;
			CalCtx.lastQuality.rotationRmsDeg = 0.142;
			CalCtx.lastQuality.positionRmsMm = 2.15;
			CalCtx.lastQuality.inlierCount = 97;
			CalCtx.lastQuality.inputCount = 100;
			CalCtx.lastQuality.temporalAligned = true;
			CalCtx.lastQuality.estimatedTimeOffsetMs = 11.4;
			CalCtx.continuousCalibration = false;
			CalCtx.continuousActive = false;
			CalCtx.continuousStatusMessage.clear();
			g_continuousModeSelected = true;
			break;

		case PreviewPreset::CalibratingGood:
		case PreviewPreset::CalibratingTooFast:
		case PreviewPreset::CalibratingNeedAngles:
		case PreviewPreset::CalibratingTrackingLost:
		{
			CalCtx.state = CalibrationState::Collecting;
			CalCtx.liveTelemetry.active = true;
			CalCtx.liveTelemetry.collectedSamples = 64;
			CalCtx.liveTelemetry.targetSamples = 100;
			CalCtx.liveTelemetry.elapsedSeconds = 8.4;
			CalCtx.liveTelemetry.maxDurationSeconds = 30.0;
			CalCtx.liveTelemetry.referenceTracking = true;
			CalCtx.liveTelemetry.targetTracking = true;
			CalCtx.liveTelemetry.coverageProgress = 0.85;
			CalCtx.liveTelemetry.coverageSufficient = true;

			if (preset == PreviewPreset::CalibratingGood)
			{
				CalCtx.liveTelemetry.angularSpeedDegPerSec = 58.0;
				CalCtx.liveTelemetry.speedState = CalibrationSpeedState::Good;
				CalCtx.liveTelemetry.guidance = CalibrationGuidance::CollectingSamples;
				CalCtx.liveTelemetry.guidanceTitle = "动作节奏良好";
				CalCtx.liveTelemetry.guidanceDetail = "请保持缓慢匀速、多方向画 8 字";
			}
			else if (preset == PreviewPreset::CalibratingTooFast)
			{
				CalCtx.liveTelemetry.angularSpeedDegPerSec = 205.0;
				CalCtx.liveTelemetry.speedState = CalibrationSpeedState::TooFast;
				CalCtx.liveTelemetry.guidance = CalibrationGuidance::MoveTooFast;
				CalCtx.liveTelemetry.guidanceTitle = "动作过快，请放慢速度";
				CalCtx.liveTelemetry.guidanceDetail = "速度过快会放大追踪延迟误差，请平稳缓慢转动";
			}
			else if (preset == PreviewPreset::CalibratingNeedAngles)
			{
				CalCtx.liveTelemetry.coverageProgress = 0.42;
				CalCtx.liveTelemetry.coverageSufficient = false;
				CalCtx.liveTelemetry.angularSpeedDegPerSec = 46.0;
				CalCtx.liveTelemetry.speedState = CalibrationSpeedState::Good;
				CalCtx.liveTelemetry.guidance = CalibrationGuidance::NeedMoreAngles;
				CalCtx.liveTelemetry.guidanceTitle = "转动方向较单一，请多方向转动";
				CalCtx.liveTelemetry.guidanceDetail = "不要只在同一平面画圈，请加入倾斜与翻转动作";
			}
			else
			{
				CalCtx.liveTelemetry.targetTracking = false;
				CalCtx.liveTelemetry.angularSpeedDegPerSec = 0.0;
				CalCtx.liveTelemetry.speedState = CalibrationSpeedState::Idle;
				CalCtx.liveTelemetry.guidance = CalibrationGuidance::TrackingLost;
				CalCtx.liveTelemetry.guidanceTitle = "目标设备丢失追踪";
				CalCtx.liveTelemetry.guidanceDetail = "请确保设备处于追踪视野内，等待恢复";
			}
			CalCtx.Log("正在收集校准样本...\n");
			break;
		}

		case PreviewPreset::CalibratedModal:
			CalCtx.state = CalibrationState::None;
			CalCtx.validProfile = true;
			CalCtx.enabled = true;
			CalCtx.hasQualityReport = true;
			CalCtx.lastCalibrationSucceeded = true;
			CalCtx.lastQuality.rotationRmsDeg = 0.118;
			CalCtx.lastQuality.positionRmsMm = 1.78;
			CalCtx.lastQuality.inlierCount = 98;
			CalCtx.lastQuality.inputCount = 100;
			CalCtx.lastQuality.temporalAligned = true;
			CalCtx.lastQuality.estimatedTimeOffsetMs = 9.8;
			CalCtx.liveTelemetry.collectedSamples = 100;
			CalCtx.liveTelemetry.targetSamples = 100;
			CalCtx.liveTelemetry.referenceTracking = true;
			CalCtx.liveTelemetry.targetTracking = true;
			CalCtx.liveTelemetry.guidance = CalibrationGuidance::Succeeded;
			CalCtx.liveTelemetry.guidanceTitle = "校准完成";
			CalCtx.liveTelemetry.guidanceDetail = "配置已生效并保存";
			CalCtx.Log("校准求解完成，配置已生效并保存\n");
			break;

		case PreviewPreset::ContinuousRunning:
		case PreviewPreset::ContinuousWarning:
		{
			CalCtx.validProfile = true;
			CalCtx.enabled = true;
			CalCtx.calibratedRotation = Eigen::Vector3d(1.25, -14.80, 0.45);
			CalCtx.calibratedRotationQuaternion = NormalizeQuaternion(QuaternionFromEulerAngles(CalCtx.calibratedRotation));
			CalCtx.calibratedTranslation = Eigen::Vector3d(18.4, -4.2, -31.6);
			CalCtx.calibratedScale = 1.0;
			CalCtx.continuousCalibration = true;
			CalCtx.continuousReferenceSerial = "LHR-KNUCKLES-L01";
			CalCtx.continuousTargetSerial = "WMHD-QUEST-L01";
			g_continuousModeSelected = true;

			ContinuousLiveTelemetry &ct = CalCtx.continuousTelemetry;
			ct = ContinuousLiveTelemetry();
			ct.minSamples = 24;
			ct.maxWindowSamples = 300;
			ct.solveCount = 26;
			ct.updateCount = 5;
			ct.rejectCount = (preset == PreviewPreset::ContinuousWarning) ? 2 : 0;
			ct.persistCount = 4;
			ct.lastRotRmsDeg = 0.084;
			ct.lastPosRmsMm = 1.32;
			ct.lastInliers = 54;
			ct.lastInputSamples = 56;
			ct.uptimeSeconds = 194.0;
			ct.lastUpdateElapsedSeconds = 6.2;

			if (preset == PreviewPreset::ContinuousRunning)
			{
				CalCtx.continuousActive = true;
				CalCtx.continuousStatusMessage = "连续校准：已平滑更新";
				ct.active = true;
				ct.paused = false;
				ct.referenceTracking = true;
				ct.targetTracking = true;
				ct.windowSamples = 68;
				ct.lastSolveStatus = ContinuousSolveStatus::Updated;
				ct.lastDeltaRotDeg = 0.062;
				ct.lastDeltaPosMm = 1.45;
				ct.AppendLog(0.0, ContinuousLiveTelemetry::LogEntry::Info, "已进入持续校准模式，等待设备连接与采集...");
				ct.AppendLog(1.0, ContinuousLiveTelemetry::LogEntry::Info, "持续校准已启动，开始采集滑动窗口样本");
				ct.AppendLog(18.0, ContinuousLiveTelemetry::LogEntry::Success, "平滑更新：Δ旋转 0.145°，Δ位移 3.12 mm（残差 0.098° / 1.54 mm，内点 46/48）");
				ct.AppendLog(24.0, ContinuousLiveTelemetry::LogEntry::Info, "已自动保存平滑修正后的空间配置");
				ct.AppendLog(92.0, ContinuousLiveTelemetry::LogEntry::Success, "平滑更新：Δ旋转 0.088°，Δ位移 2.04 mm（残差 0.091° / 1.41 mm，内点 51/52）");
				ct.AppendLog(188.0, ContinuousLiveTelemetry::LogEntry::Success, "平滑更新：Δ旋转 0.062°，Δ位移 1.45 mm（残差 0.084° / 1.32 mm，内点 54/56）");
				ct.AppendLog(193.0, ContinuousLiveTelemetry::LogEntry::Info, "已自动保存平滑修正后的空间配置");
			}
			else
			{
				CalCtx.continuousActive = false;
				CalCtx.continuousStatusMessage = "连续校准：检测到突变，已拒绝更新";
				ct.active = true;
				ct.paused = false;
				ct.referenceTracking = true;
				ct.targetTracking = false;
				ct.windowSamples = 32;
				ct.lastSolveStatus = ContinuousSolveStatus::RejectedLargeIncrement;
				ct.lastDeltaRotDeg = 7.420;
				ct.lastDeltaPosMm = 68.50;
				ct.AppendLog(0.0, ContinuousLiveTelemetry::LogEntry::Info, "已进入持续校准模式，等待设备连接与采集...");
				ct.AppendLog(1.0, ContinuousLiveTelemetry::LogEntry::Info, "持续校准已启动，开始采集滑动窗口样本");
				ct.AppendLog(45.0, ContinuousLiveTelemetry::LogEntry::Success, "平滑更新：Δ旋转 0.112°，Δ位移 2.40 mm（残差 0.095° / 1.48 mm，内点 49/50）");
				ct.AppendLog(132.0, ContinuousLiveTelemetry::LogEntry::Warning, "滑窗样本方向覆盖或质量不足，保持当前校准");
				ct.AppendLog(186.0, ContinuousLiveTelemetry::LogEntry::Warning, "检测到较大跳变（Δ旋转 7.42°，Δ位移 68.5 mm），已拒绝本次更新");
				ct.AppendLog(192.0, ContinuousLiveTelemetry::LogEntry::Warning, "目标设备当前未处于追踪视野，暂停新增采样");
			}
			break;
		}
		}
	}

	ImVec4 GuidanceAccentColor(CalibrationGuidance guidance)
	{
		switch (guidance)
		{
		case CalibrationGuidance::CollectingSamples:
		case CalibrationGuidance::Succeeded:
			return UIColors::Success;
		case CalibrationGuidance::MoveTooFast:
		case CalibrationGuidance::MoveTooSlow:
		case CalibrationGuidance::NeedMoreAngles:
		case CalibrationGuidance::SolveRetrying:
			return UIColors::Warning;
		case CalibrationGuidance::TrackingLost:
		case CalibrationGuidance::Failed:
			return UIColors::Danger;
		case CalibrationGuidance::Preparing:
		case CalibrationGuidance::Idle:
		default:
			return UIColors::Accent;
		}
	}

	ImVec4 SpeedAccentColor(CalibrationSpeedState state)
	{
		switch (state)
		{
		case CalibrationSpeedState::Good:
			return UIColors::Success;
		case CalibrationSpeedState::TooFast:
			return UIColors::Danger;
		case CalibrationSpeedState::TooSlow:
			return UIColors::Warning;
		case CalibrationSpeedState::Idle:
		default:
			return UIColors::TextSecondary;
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

	void BeginEditBackupIfNeeded()
	{
		if (!g_hasEditBackup)
		{
			g_editBackupRotation = CalCtx.calibratedRotation;
			g_editBackupQuaternion = CalCtx.calibratedRotationQuaternion;
			g_editBackupTranslation = CalCtx.calibratedTranslation;
			g_editBackupScale = CalCtx.calibratedScale;
			g_hasEditBackup = true;
		}
		CalCtx.state = CalibrationState::Editing;
	}

	void RestoreEditBackup()
	{
		if (g_hasEditBackup)
		{
			CalCtx.calibratedRotation = g_editBackupRotation;
			CalCtx.calibratedRotationQuaternion = g_editBackupQuaternion;
			CalCtx.calibratedTranslation = g_editBackupTranslation;
			CalCtx.calibratedScale = g_editBackupScale;
			g_hasEditBackup = false;
		}
		if (CalCtx.state == CalibrationState::Editing)
			CalCtx.state = CalibrationState::None;
	}

	// 非阻塞更新设备振动脉冲
	void UpdateIdentifyHaptics(double now, bool previewMode)
	{
		if (previewMode || g_identifyEndTime < 0.0)
			return;

		if (now >= g_identifyEndTime)
		{
			g_identifyEndTime = -1.0;
			return;
		}

		if (g_lastHapticPulseTime < 0.0 || (now - g_lastHapticPulseTime) >= 0.01)
		{
			g_lastHapticPulseTime = now;
			if (vr::VRSystem())
			{
				if (CalCtx.targetID != static_cast<uint32_t>(-1))
					vr::VRSystem()->TriggerHapticPulse(CalCtx.targetID, 0, 2000);
				if (CalCtx.referenceID != static_cast<uint32_t>(-1))
					vr::VRSystem()->TriggerHapticPulse(CalCtx.referenceID, 0, 2000);
			}
		}
	}

	void DrawSectionCaption(const char *label)
	{
		UIFonts &fonts = GetUIFonts();
		if (fonts.small) ImGui::PushFont(fonts.small);
		ImGui::TextColored(UIColors::TextSecondary, "%s", label);
		if (fonts.small) ImGui::PopFont();
	}


	bool DrawPrimaryButton(const char *label, float width, float height, bool disabled)
	{
		if (disabled)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_Text, UIColors::TextDisabled);
			ImGui::Button(label, ImVec2(width, height));
			ImGui::PopStyleColor(4);
			return false;
		}

		ImGui::PushStyleColor(ImGuiCol_Button, UIColors::Accent);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UIColors::AccentHover);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, UIColors::AccentActive);
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
		const bool clicked = ImGui::Button(label, ImVec2(width, height));
		ImGui::PopStyleColor(4);
		return clicked;
	}

	void BuildTopBar()
	{
		UIFonts &fonts = GetUIFonts();

		if (DrawNavTab("##TabCalibration", "空间校准", g_activeTab == MainTab::Calibration))
		{
			if (g_activeTab != MainTab::Calibration)
			{
				RestoreEditBackup();
				g_activeTab = MainTab::Calibration;
			}
		}
		ImGui::SameLine(0.0f, 8.0f);
		if (DrawNavTab("##TabAdvanced", "高级与边界", g_activeTab == MainTab::Advanced))
		{
			g_activeTab = MainTab::Advanced;
		}

		// 右侧单一状态徽标
		const char *badgeText = "未校准";
		ImVec4 badgeColor = UIColors::TextDisabled;
		if (CalCtx.state == CalibrationState::Begin || CalCtx.state == CalibrationState::Collecting)
		{
			badgeText = "正在校准";
			badgeColor = UIColors::Accent;
		}
		else if (CalCtx.validProfile && !CalCtx.enabled)
		{
			badgeText = "参考头显未连接";
			badgeColor = UIColors::Danger;
		}
		else if (CalCtx.continuousCalibration && CalCtx.continuousActive)
		{
			badgeText = "连续校准中";
			badgeColor = UIColors::Success;
		}
		else if (CalCtx.validProfile)
		{
			badgeText = "校准已生效";
			badgeColor = UIColors::Success;
		}

		ImFont *smallFont = fonts.small ? fonts.small : ImGui::GetFont();
		const ImVec2 badgeTextSz = smallFont->CalcTextSizeA(smallFont->FontSize, FLT_MAX, 0.0f, badgeText);
		const float badgeWidth = 24.0f + 9.0f + 8.0f + badgeTextSz.x;
		const float rightX = ImGui::GetWindowContentRegionMax().x - badgeWidth;
		ImGui::SameLine();
		ImGui::SetCursorPosX(rightX);
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 5.0f);
		DrawStatusBadge(badgeText, badgeColor);

		// 极细分割线
		const ImVec2 lineStart = ImGui::GetCursorScreenPos();
		const float contentWidth = ImGui::GetContentRegionAvailWidth();
		ImGui::GetWindowDrawList()->AddLine(
			ImVec2(lineStart.x, lineStart.y + 4.0f),
			ImVec2(lineStart.x + contentWidth, lineStart.y + 4.0f),
			ImGui::GetColorU32(UIColors::Divider),
			1.0f);
		ImGui::Dummy(ImVec2(0.0f, 12.0f));
	}

	void BuildSystemCombos(const VRState &state, float colWidth, float gap)
	{
		if (state.trackingSystems.empty())
			return;

		int currentReferenceSystem = -1;
		int firstRefNotTarget = -1;
		std::vector<const char *> referenceSystems;
		for (const auto &str : state.trackingSystems)
		{
			if (str == CalCtx.referenceTrackingSystem)
				currentReferenceSystem = static_cast<int>(referenceSystems.size());
			else if (firstRefNotTarget == -1 && str != CalCtx.targetTrackingSystem)
				firstRefNotTarget = static_cast<int>(referenceSystems.size());
			referenceSystems.push_back(str.c_str());
		}

		if (currentReferenceSystem == -1 && CalCtx.referenceTrackingSystem.empty())
			currentReferenceSystem = firstRefNotTarget;
		if (currentReferenceSystem == -1 && !referenceSystems.empty())
			currentReferenceSystem = 0;

		if (currentReferenceSystem >= 0 && currentReferenceSystem < static_cast<int>(referenceSystems.size()))
		{
			CalCtx.referenceTrackingSystem = referenceSystems[currentReferenceSystem];
			if (CalCtx.referenceTrackingSystem == CalCtx.targetTrackingSystem)
				CalCtx.targetTrackingSystem.clear();
		}

		std::vector<const char *> targetSystems;
		int currentTargetSystem = -1;
		for (const auto &str : state.trackingSystems)
		{
			if (str != CalCtx.referenceTrackingSystem)
			{
				if (!str.empty() && str == CalCtx.targetTrackingSystem)
					currentTargetSystem = static_cast<int>(targetSystems.size());
				targetSystems.push_back(str.c_str());
			}
		}

		if (currentTargetSystem == -1 && !targetSystems.empty())
			currentTargetSystem = 0;
		if (currentTargetSystem >= 0 && currentTargetSystem < static_cast<int>(targetSystems.size()))
			CalCtx.targetTrackingSystem = targetSystems[currentTargetSystem];

		const float startX = ImGui::GetCursorPosX();

		// 标签行
		DrawSectionCaption("参考空间（基准不动）");
		ImGui::SameLine(startX + colWidth + gap);
		DrawSectionCaption("目标空间（将被校准）");

		// 下拉框行
		ImGui::PushItemWidth(colWidth);
		const char *refPreview = (currentReferenceSystem >= 0 && currentReferenceSystem < static_cast<int>(referenceSystems.size()))
			? referenceSystems[currentReferenceSystem]
			: "选择参考空间";
		if (ImGui::BeginCombo("##ReferenceTrackingSystem", refPreview))
		{
			for (int i = 0; i < static_cast<int>(referenceSystems.size()); ++i)
			{
				const bool isSelected = (i == currentReferenceSystem);
				if (ImGui::Selectable(referenceSystems[i], isSelected))
				{
					CalCtx.referenceTrackingSystem = referenceSystems[i];
					if (CalCtx.referenceTrackingSystem == CalCtx.targetTrackingSystem)
						CalCtx.targetTrackingSystem.clear();
				}
				if (isSelected)
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}

		ImGui::SameLine(startX + colWidth + gap);
		const char *tgtPreview = !targetSystems.empty()
			? targetSystems[currentTargetSystem]
			: "未检测到第二个追踪空间";
		if (ImGui::BeginCombo("##TargetTrackingSystem", tgtPreview))
		{
			for (int i = 0; i < static_cast<int>(targetSystems.size()); ++i)
			{
				const bool isSelected = (i == currentTargetSystem);
				if (ImGui::Selectable(targetSystems[i], isSelected))
					CalCtx.targetTrackingSystem = targetSystems[i];
				if (isSelected)
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}
		ImGui::PopItemWidth();
	}

	bool BuildDeviceColumnList(
		const char *childId,
		const VRState &state,
		int &selected,
		const std::string &system,
		float width,
		float height,
		bool *outSelectedTrackingValid)
	{
		if (outSelectedTrackingValid)
			*outSelectedTrackingValid = false;

		if (selected != -1)
		{
			bool matched = false;
			for (const auto &device : state.devices)
			{
				if (device.trackingSystem == system && selected == device.id)
				{
					matched = true;
					break;
				}
			}
			if (!matched)
				selected = -1;
		}

		if (selected == -1)
		{
			for (const auto &device : state.devices)
			{
				if (device.trackingSystem == system && device.controllerRole == vr::TrackedControllerRole_LeftHand)
				{
					selected = device.id;
					break;
				}
			}
		}

		bool hasAny = false;
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 8.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));
		ImGui::BeginChild(childId, ImVec2(width, height), false, ImGuiWindowFlags_AlwaysUseWindowPadding);

		const float rowWidth = (std::max)(120.0f, ImGui::GetContentRegionAvailWidth());
		for (size_t i = 0; i < state.devices.size(); ++i)
		{
			const auto &device = state.devices[i];
			if (device.trackingSystem != system)
				continue;

			hasAny = true;
			if (selected == -1)
				selected = device.id;

			if (selected == device.id && outSelectedTrackingValid)
				*outSelectedTrackingValid = device.trackingValid;

			char rowId[48];
			snprintf(rowId, sizeof(rowId), "##dev_%s_%d", childId, device.id);
			if (DrawDeviceRow(
				rowId,
				DeviceIconForDevice(device),
				device.model.c_str(),
				device.serial.c_str(),
				selected == device.id,
				device.trackingValid,
				rowWidth))
			{
				selected = device.id;
				if (outSelectedTrackingValid)
					*outSelectedTrackingValid = device.trackingValid;
			}
		}

		if (!hasAny)
		{
			UIFonts &fonts = GetUIFonts();
			if (fonts.small) ImGui::PushFont(fonts.small);
			ImGui::Dummy(ImVec2(0.0f, height * 0.35f));
			ImGui::SetCursorPosX(18.0f);
			ImGui::TextColored(UIColors::TextDisabled, "当前空间暂无可用设备");
			if (fonts.small) ImGui::PopFont();
		}

		ImGui::EndChild();
		ImGui::PopStyleVar(2);
		return hasAny;
	}

	void BuildCalibrationTab(const VRState &state, double now, bool previewMode, bool *outOpenModal)
	{
		UIFonts &fonts = GetUIFonts();
		const float totalWidth = ImGui::GetContentRegionAvailWidth();
		const float totalHeight = ImGui::GetContentRegionAvail().y;
		const float colGap = 28.0f;
		const float leftWidth = std::floor((totalWidth - colGap) * 0.56f);
		const float rightWidth = totalWidth - colGap - leftWidth;

		const ImVec2 topOrigin = ImGui::GetCursorPos();
		const ImGuiStyle &style = ImGui::GetStyle();

		// ---------------- 左栏：选择对齐设备 ----------------
		ImGui::BeginGroup();
		if (state.trackingSystems.empty())
		{
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 24.0f));
			ImGui::BeginChild("NoDevicesCard", ImVec2(leftWidth, totalHeight), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
			if (fonts.heading) ImGui::PushFont(fonts.heading);
			ImGui::TextColored(UIColors::TextPrimary, "未检测到被追踪设备");
			if (fonts.heading) ImGui::PopFont();
			ImGui::Dummy(ImVec2(0.0f, 8.0f));
			ImGui::TextWrapped("请先开启头显、手柄或追踪器，并确认 SteamVR 正常识别设备。");
			ImGui::EndChild();
			ImGui::PopStyleVar();
		}
		else
		{
			DrawAlignmentFlowBar(
				CalCtx.referenceTrackingSystem.c_str(),
				CalCtx.targetTrackingSystem.c_str(),
				leftWidth);
			ImGui::Dummy(ImVec2(0.0f, 4.0f));

			const float subGap = 14.0f;
			const float subColW = (leftWidth - subGap) * 0.5f;
			BuildSystemCombos(state, subColW, subGap);
			ImGui::Dummy(ImVec2(0.0f, 4.0f));

			const float identifyHeight = 42.0f;
			const float usedAbove = ImGui::GetCursorPosY() - topOrigin.y;
			const float listHeight = (std::max)(160.0f, totalHeight - usedAbove - identifyHeight - style.ItemSpacing.y);

			static int selectedRefDevice = -1;
			static int selectedCalDevice = -1;
			if (previewMode)
			{
				if (selectedRefDevice == -1) selectedRefDevice = static_cast<int>(CalCtx.referenceID);
				if (selectedCalDevice == -1) selectedCalDevice = static_cast<int>(CalCtx.targetID);
			}

			bool refTrackingValid = false;
			bool targetTrackingValid = false;
			BuildDeviceColumnList(
				"RefDeviceList", state, selectedRefDevice, CalCtx.referenceTrackingSystem,
				subColW, listHeight, &refTrackingValid);
			CalCtx.referenceID = static_cast<uint32_t>(selectedRefDevice);

			ImGui::SameLine(0.0f, subGap);
			BuildDeviceColumnList(
				"TargetDeviceList", state, selectedCalDevice, CalCtx.targetTrackingSystem,
				subColW, listHeight, &targetTrackingValid);
			CalCtx.targetID = static_cast<uint32_t>(selectedCalDevice);

			const bool canIdentify = (selectedRefDevice != -1 || selectedCalDevice != -1);
			const bool identifying = (g_identifyEndTime > now);
			const char *identifyLabel = identifying ? "正在识别设备..." : "识别所选设备（振动 / 闪烁）";
			if (!canIdentify)
			{
				ImGui::PushStyleColor(ImGuiCol_Button, UIColors::ControlBg);
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UIColors::ControlBg);
				ImGui::PushStyleColor(ImGuiCol_Text, UIColors::TextDisabled);
				ImGui::Button(identifyLabel, ImVec2(leftWidth, identifyHeight));
				ImGui::PopStyleColor(3);
			}
			else if (ImGui::Button(identifyLabel, ImVec2(leftWidth, identifyHeight)))
			{
				g_identifyEndTime = now + 0.45;
				g_lastHapticPulseTime = -1.0;
			}
		}
		ImGui::EndGroup();

		// ---------------- 右栏：校准方式与执行 ----------------
		ImGui::SetCursorPos(ImVec2(topOrigin.x + leftWidth + colGap, topOrigin.y));
		ImGui::BeginGroup();

		// 1. 核心设置卡（采样速度 + 校准算法 + 连续校准开关）
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
		ImGui::BeginChild("CalibrationConfigPanel", ImVec2(rightWidth, 276.0f), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
		const float innerW = ImGui::GetContentRegionAvailWidth();

		DrawSectionCaption("采样速度");
		const char *speedLabels[3] = { "快速", "慢速", "极慢" };
		int speedIdx = static_cast<int>(CalCtx.calibrationSpeed);
		if (DrawSegmentedControl("##SpeedSeg", speedLabels, 3, &speedIdx, innerW, 38.0f))
			CalCtx.calibrationSpeed = static_cast<CalibrationContext::Speed>(speedIdx);

		ImGui::Dummy(ImVec2(0.0f, 4.0f));
		DrawSectionCaption("校准算法");
		const char *algoLabels[2] = { "标准算法", "时间对齐（抗延迟）" };
		int algoIdx = (CalCtx.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned) ? 1 : 0;
		if (DrawSegmentedControl("##AlgoSeg", algoLabels, 2, &algoIdx, innerW, 38.0f))
		{
			CalCtx.calibrationAlgorithm = (algoIdx == 1)
				? CalibrationAlgorithm::TimeAligned
				: CalibrationAlgorithm::Original;
			if (!previewMode)
				SaveProfile(CalCtx);
		}

		ImGui::Dummy(ImVec2(0.0f, 6.0f));
		const float switchY = ImGui::GetCursorPosY();
		ImGui::TextColored(
			CalCtx.validProfile ? UIColors::TextPrimary : UIColors::TextDisabled,
			"持续校准");
		ImGui::SameLine();
		ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 46.0f);
		ImGui::SetCursorPosY(switchY + 2.0f);
		if (!CalCtx.validProfile)
			g_continuousModeSelected = false;
		bool contSelected = g_continuousModeSelected;
		if (DrawToggleSwitch("##ContinuousSwitch", &contSelected, !CalCtx.validProfile))
			g_continuousModeSelected = contSelected;

		if (fonts.small) ImGui::PushFont(fonts.small);
		if (!CalCtx.validProfile)
			ImGui::TextColored(UIColors::TextDisabled, "完成一次校准后可启用（需将目标固定在参考设备上）");
		else if (g_continuousModeSelected)
			ImGui::TextColored(UIColors::Accent, "已选定：点击下方“开始持续校准”进入独立监控界面");
		else
			ImGui::TextColored(UIColors::TextSecondary, "勾选后点击下方按钮，将进入后台持续漂移精修模式");
		if (fonts.small) ImGui::PopFont();

		ImGui::EndChild();
		ImGui::PopStyleVar();

		// 2. 主行动按钮
		const bool readyToCalibrate =
			!state.trackingSystems.empty() &&
			!CalCtx.referenceTrackingSystem.empty() &&
			!CalCtx.targetTrackingSystem.empty() &&
			CalCtx.referenceID != static_cast<uint32_t>(-1) &&
			CalCtx.targetID != static_cast<uint32_t>(-1);

		const bool startContinuousMode = CalCtx.validProfile && g_continuousModeSelected;
		const char *ctaLabel = (CalCtx.state == CalibrationState::Begin || CalCtx.state == CalibrationState::Collecting)
			? "正在校准..."
			: (startContinuousMode ? "开始持续校准" : "开始空间校准");
		if (DrawPrimaryButton(ctaLabel, rightWidth, 52.0f, !readyToCalibrate))
		{
			if (startContinuousMode)
			{
				if (previewMode)
				{
					ApplyPreviewPreset(PreviewPreset::ContinuousRunning);
				}
				else
				{
					const std::string refSerial = DeviceSerialForId(CalCtx.referenceID, false);
					const std::string tgtSerial = DeviceSerialForId(CalCtx.targetID, false);
					StartContinuousCalibrationCommand(CalCtx, refSerial, tgtSerial);
					SaveProfile(CalCtx);
				}
			}
			else
			{
				*outOpenModal = true;
				if (previewMode)
					ApplyPreviewPreset(PreviewPreset::CalibratingGood);
				else
					StartCalibration();
			}
		}

		if (!readyToCalibrate)
		{
			if (fonts.small) ImGui::PushFont(fonts.small);
			ImGui::TextColored(UIColors::TextSecondary, "请先确保两个追踪空间均已连接并选中设备");
			if (fonts.small) ImGui::PopFont();
		}

		// 3. 底部质量结果或 3 步极简引导图
		const float remainH = (std::max)(96.0f, topOrigin.y + totalHeight - ImGui::GetCursorPosY() - style.ItemSpacing.y * 0.25f);

		if (CalCtx.hasQualityReport)
		{
			if (CalCtx.lastCalibrationSucceeded)
			{
				ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 14.0f));
				ImGui::BeginChild("QualitySummaryCard", ImVec2(rightWidth, remainH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);

				DrawSectionCaption("上次校准质量");
				ImGui::Dummy(ImVec2(0.0f, 2.0f));

				ImGui::Columns(3, "QualityCols", false);
				if (fonts.heading) ImGui::PushFont(fonts.heading);
				ImGui::TextColored(UIColors::Success, "%.3f°", CalCtx.lastQuality.rotationRmsDeg);
				if (fonts.heading) ImGui::PopFont();
				DrawSectionCaption("旋转残差");
				ImGui::NextColumn();

				if (fonts.heading) ImGui::PushFont(fonts.heading);
				ImGui::TextColored(UIColors::Success, "%.2f mm", CalCtx.lastQuality.positionRmsMm);
				if (fonts.heading) ImGui::PopFont();
				DrawSectionCaption("位置残差");
				ImGui::NextColumn();

				const int inlierPct = CalCtx.lastQuality.inputCount > 0
					? static_cast<int>(100.0 * CalCtx.lastQuality.inlierCount / CalCtx.lastQuality.inputCount + 0.5)
					: 0;
				if (fonts.heading) ImGui::PushFont(fonts.heading);
				ImGui::TextColored(UIColors::TextPrimary, "%d%%", inlierPct);
				if (fonts.heading) ImGui::PopFont();
				DrawSectionCaption("内点比例");
				ImGui::Columns(1);

				if (CalCtx.lastQuality.temporalAligned)
				{
					ImGui::Dummy(ImVec2(0.0f, 2.0f));
					if (fonts.small) ImGui::PushFont(fonts.small);
					if (CalCtx.lastQuality.estimatedTimeOffsetMs >= 0.0)
						ImGui::TextColored(UIColors::Accent, "时间对齐：目标延迟 %.1f ms 已校正", CalCtx.lastQuality.estimatedTimeOffsetMs);
					else
						ImGui::TextColored(UIColors::Accent, "时间对齐：目标超前 %.1f ms 已校正", std::abs(CalCtx.lastQuality.estimatedTimeOffsetMs));
					if (fonts.small) ImGui::PopFont();
				}

				ImGui::EndChild();
				ImGui::PopStyleVar();
			}
			else if (!CalCtx.lastFailureReason.empty())
			{
				ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
				ImGui::BeginChild("FailureSummaryCard", ImVec2(rightWidth, remainH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
				DrawSectionCaption("上次校准失败");
				ImGui::Dummy(ImVec2(0.0f, 4.0f));
				ImGui::TextColored(UIColors::Danger, "%s", CalCtx.lastFailureReason.c_str());
				ImGui::EndChild();
				ImGui::PopStyleVar();
			}
		}
		else
		{
			DrawThreeStepGuide(rightWidth);
		}

		ImGui::EndGroup();
	}

	void BuildAdvancedTab(double now, bool previewMode)
	{
		UIFonts &fonts = GetUIFonts();
		const float totalWidth = ImGui::GetContentRegionAvailWidth();
		const float totalHeight = ImGui::GetContentRegionAvail().y;
		const float colGap = 28.0f;
		const float colWidth = (totalWidth - colGap) * 0.5f;
		const ImVec2 topOrigin = ImGui::GetCursorPos();
		const ImGuiStyle &style = ImGui::GetStyle();

		// ---------------- 左栏：6DoF 手动微调 ----------------
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
		ImGui::BeginChild("ManualEditCard", ImVec2(colWidth, totalHeight), false, ImGuiWindowFlags_AlwaysUseWindowPadding);

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("手动参数微调");
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("微调旋转、位移与缩放参数（单位：度 / 毫米）");
		ImGui::Dummy(ImVec2(0.0f, 10.0f));

		if (!CalCtx.validProfile)
		{
			ImGui::TextColored(UIColors::TextDisabled, "完成一次校准后可在此微调参数");
		}
		else
		{
			const float innerW = ImGui::GetContentRegionAvailWidth();
			const float fieldGap = 12.0f;
			const float fieldW = (innerW - fieldGap * 2.0f) / 3.0f;
			const float fieldStartX = ImGui::GetCursorPosX();

			const Eigen::Vector3d prevRotation = CalCtx.calibratedRotation;
			const Eigen::Vector3d prevTranslation = CalCtx.calibratedTranslation;
			const double prevScale = CalCtx.calibratedScale;

			DrawSectionCaption("偏航角 (°)");
			ImGui::SameLine(fieldStartX + fieldW + fieldGap);
			DrawSectionCaption("俯仰角 (°)");
			ImGui::SameLine(fieldStartX + (fieldW + fieldGap) * 2.0f);
			DrawSectionCaption("翻滚角 (°)");

			ImGui::PushItemWidth(fieldW);
			ImGui::InputDouble("##Yaw", &CalCtx.calibratedRotation(1), 0.0, 0.0, "%.6f");
			ImGui::SameLine(fieldStartX + fieldW + fieldGap);
			ImGui::InputDouble("##Pitch", &CalCtx.calibratedRotation(2), 0.0, 0.0, "%.6f");
			ImGui::SameLine(fieldStartX + (fieldW + fieldGap) * 2.0f);
			ImGui::InputDouble("##Roll", &CalCtx.calibratedRotation(0), 0.0, 0.0, "%.6f");

			if ((CalCtx.calibratedRotation - prevRotation).squaredNorm() > 0.0)
			{
				BeginEditBackupIfNeeded();
				CalCtx.calibratedRotationQuaternion = NormalizeQuaternion(QuaternionFromEulerAngles(CalCtx.calibratedRotation));
			}

			if (std::abs(std::abs(CalCtx.calibratedRotation(1)) - 90.0) < 1.0)
			{
				if (fonts.small) ImGui::PushFont(fonts.small);
				ImGui::TextColored(UIColors::Warning, "偏航角接近 90°，欧拉角编辑可能不稳定");
				if (fonts.small) ImGui::PopFont();
			}

			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			DrawSectionCaption("X 偏移");
			ImGui::SameLine(fieldStartX + fieldW + fieldGap);
			DrawSectionCaption("Y 偏移");
			ImGui::SameLine(fieldStartX + (fieldW + fieldGap) * 2.0f);
			DrawSectionCaption("Z 偏移");

			ImGui::InputDouble("##X", &CalCtx.calibratedTranslation(0), 0.0, 0.0, "%.6f");
			ImGui::SameLine(fieldStartX + fieldW + fieldGap);
			ImGui::InputDouble("##Y", &CalCtx.calibratedTranslation(1), 0.0, 0.0, "%.6f");
			ImGui::SameLine(fieldStartX + (fieldW + fieldGap) * 2.0f);
			ImGui::InputDouble("##Z", &CalCtx.calibratedTranslation(2), 0.0, 0.0, "%.6f");

			if ((CalCtx.calibratedTranslation - prevTranslation).squaredNorm() > 0.0)
				BeginEditBackupIfNeeded();

			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			DrawSectionCaption("缩放比例");
			ImGui::InputDouble("##Scale", &CalCtx.calibratedScale, 0.0, 0.0, "%.6f");
			if (CalCtx.calibratedScale < 0.01)
				CalCtx.calibratedScale = 0.01;
			if (std::abs(CalCtx.calibratedScale - prevScale) > 0.0)
				BeginEditBackupIfNeeded();
			ImGui::PopItemWidth();

			ImGui::Dummy(ImVec2(0.0f, 16.0f));
			const float btnW = (innerW - 12.0f) * 0.5f;
			if (DrawPrimaryButton("保存修改", btnW, 44.0f, false))
			{
				g_hasEditBackup = false;
				CalCtx.state = CalibrationState::None;
				if (!previewMode)
					SaveProfile(CalCtx);
			}
			ImGui::SameLine(0.0f, 12.0f);
			if (ImGui::Button("还原", ImVec2(btnW, 44.0f)))
				RestoreEditBackup();
		}

		ImGui::EndChild();
		ImGui::PopStyleVar();

		// ---------------- 右栏：房间边界与配置维护 ----------------
		ImGui::SetCursorPos(ImVec2(topOrigin.x + colWidth + colGap, topOrigin.y));
		ImGui::BeginGroup();

		const float upperH = std::floor(totalHeight * 0.54f);
		const float lowerH = (std::max)(120.0f, totalHeight - upperH - style.ItemSpacing.y);

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
		ImGui::BeginChild("ChaperoneCard", ImVec2(colWidth, upperH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
		const float chaperoneInnerW = ImGui::GetContentRegionAvailWidth();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("房间边界");
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("备份并在空间重置后快速恢复游玩边界");
		ImGui::Dummy(ImVec2(0.0f, 10.0f));

		if (ImGui::Button("复制当前房间边界到配置", ImVec2(chaperoneInnerW, 44.0f)))
		{
			if (previewMode)
			{
				CalCtx.chaperone.valid = true;
			}
			else
			{
				LoadChaperoneBounds();
				SaveProfile(CalCtx);
			}
		}

		if (CalCtx.chaperone.valid)
		{
			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			if (ImGui::Button("立即粘贴房间边界", ImVec2(chaperoneInnerW, 44.0f)))
			{
				if (!previewMode)
					ApplyChaperoneBounds();
			}

			ImGui::Dummy(ImVec2(0.0f, 8.0f));
			const float toggleY = ImGui::GetCursorPosY();
			ImGui::Text("几何重置时自动粘贴房间边界");
			ImGui::SameLine();
			ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - 46.0f);
			ImGui::SetCursorPosY(toggleY + 2.0f);
			if (DrawToggleSwitch("##AutoApplyChaperone", &CalCtx.chaperone.autoApply))
			{
				if (!previewMode)
					SaveProfile(CalCtx);
			}
		}
		else
		{
			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			if (fonts.small) ImGui::PushFont(fonts.small);
			ImGui::TextColored(UIColors::TextDisabled, "尚未保存房间边界快照");
			if (fonts.small) ImGui::PopFont();
		}

		ImGui::EndChild();
		ImGui::PopStyleVar();

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
		ImGui::BeginChild("MaintenanceCard", ImVec2(colWidth, lowerH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
		const float maintInnerW = ImGui::GetContentRegionAvailWidth();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("配置维护");
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("清除后将重置当前空间对齐参数与连续校准绑定");
		ImGui::Dummy(ImVec2(0.0f, 14.0f));

		if (g_clearConfirmDeadline > 0.0 && now > g_clearConfirmDeadline)
			g_clearConfirmDeadline = -1.0;

		const bool confirmingClear = (g_clearConfirmDeadline > now);
		if (!CalCtx.validProfile)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_Text, UIColors::TextDisabled);
			ImGui::Button("清除校准配置", ImVec2(maintInnerW, 44.0f));
			ImGui::PopStyleColor(3);
		}
		else if (confirmingClear)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, UIColors::Danger);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
			if (ImGui::Button("再次点击确认清除", ImVec2(maintInnerW, 44.0f)))
			{
				g_clearConfirmDeadline = -1.0;
				g_hasEditBackup = false;
				g_continuousModeSelected = false;
				CalCtx.Clear();
				if (!previewMode)
					SaveProfile(CalCtx);
			}
			ImGui::PopStyleColor(3);
		}
		else
		{
			ImGui::PushStyleColor(ImGuiCol_Text, UIColors::Danger);
			if (ImGui::Button("清除校准配置", ImVec2(maintInnerW, 44.0f)))
				g_clearConfirmDeadline = now + 2.5;
			ImGui::PopStyleColor();
		}

		ImGui::EndChild();
		ImGui::PopStyleVar();
		ImGui::EndGroup();
	}

	void DrawPreviewPresetButtons(bool closePopupOnNonModal)
	{
		UIFonts &fonts = GetUIFonts();
		if (fonts.small) ImGui::PushFont(fonts.small);
		ImGui::TextColored(UIColors::TextSecondary, "预览状态:");
		struct PresetItem { PreviewPreset preset; const char *label; bool isModal; };
		const PresetItem items[] = {
			{ PreviewPreset::Uncalibrated, "未校准", false },
			{ PreviewPreset::Calibrated, "已校准", false },
			{ PreviewPreset::CalibratingGood, "校准中(良好)", true },
			{ PreviewPreset::CalibratingTooFast, "校准中(过快)", true },
			{ PreviewPreset::CalibratingNeedAngles, "校准中(单平面)", true },
			{ PreviewPreset::CalibratingTrackingLost, "校准中(丢追踪)", true },
			{ PreviewPreset::CalibratedModal, "校准完成", true },
			{ PreviewPreset::ContinuousRunning, "持续校准(运行)", false },
			{ PreviewPreset::ContinuousWarning, "持续校准(告警)", false },
		};
		for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); ++i)
		{
			ImGui::SameLine(0.0f, 8.0f);
			const bool active = (g_previewPreset == items[i].preset);
			if (active)
				ImGui::PushStyleColor(ImGuiCol_Button, UIColors::Accent);
			if (ImGui::Button(items[i].label, ImVec2(0.0f, 24.0f)))
			{
				ApplyPreviewPreset(items[i].preset);
				if (closePopupOnNonModal && !items[i].isModal)
					ImGui::CloseCurrentPopup();
			}
			if (active)
				ImGui::PopStyleColor();
		}
		if (fonts.small) ImGui::PopFont();
	}


	void BuildCalibrationProgressModal(double now, bool previewMode)
	{
		auto &io = ImGui::GetIO();
		UIFonts &fonts = GetUIFonts();
		ImGuiStyle &style = ImGui::GetStyle();

		const float margin = 20.0f;
		ImGui::SetNextWindowPos(ImVec2(margin, margin), ImGuiSetCond_Always);
		ImGui::SetNextWindowSize(
			ImVec2(io.DisplaySize.x - margin * 2.0f, io.DisplaySize.y - margin * 2.0f),
			ImGuiSetCond_Always);

		ImGui::PushStyleColor(ImGuiCol_PopupBg, UIColors::CanvasBg);
		const bool popupOpened = ImGui::BeginPopupModal("校准进度", nullptr, kBareWindowFlags);
		ImGui::PopStyleColor();
		if (!popupOpened)
			return;

		if (previewMode && !IsModalPreviewPreset(g_previewPreset))
		{
			ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
			return;
		}

		const CalibrationLiveTelemetry &t = CalCtx.liveTelemetry;
		const bool isRunning = CalCtx.state == CalibrationState::Begin || CalCtx.state == CalibrationState::Collecting;

		// 1. 极简顶栏：状态 + 算法名（左），设备追踪连接点 + 耗时（右）
		const char *algoText = CalCtx.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned
			? "时间对齐（抗延迟）"
			: "标准算法";
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		if (isRunning)
			ImGui::Text("正在校准 · %s", algoText);
		else if (CalCtx.lastCalibrationSucceeded)
			ImGui::TextColored(UIColors::Success, "校准完成 · %s", algoText);
		else
			ImGui::TextColored(UIColors::Danger, "校准未完成 · %s", algoText);
		if (fonts.heading) ImGui::PopFont();

		// 右侧实时连接指示与计时
		char rightInfo[64] = "";
		if (isRunning)
			snprintf(rightInfo, sizeof(rightInfo), "%.1fs / %.0fs", t.elapsedSeconds, t.maxDurationSeconds);

		const float rightEdge = ImGui::GetWindowContentRegionMax().x;
		ImFont *smallFont = fonts.small ? fonts.small : ImGui::GetFont();
		const float timeW = (rightInfo[0] != '\0') ? smallFont->CalcTextSizeA(smallFont->FontSize, FLT_MAX, 0.0f, rightInfo).x + 16.0f : 0.0f;
		const float statusClusterW = 148.0f + timeW;

		ImGui::SameLine();
		ImGui::SetCursorPosX((std::max)(ImGui::GetCursorPosX(), rightEdge - statusClusterW));
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6.0f);

		if (fonts.small) ImGui::PushFont(fonts.small);
		ImDrawList *headerDrawList = ImGui::GetWindowDrawList();
		const ImVec2 refPos = ImGui::GetCursorScreenPos();
		headerDrawList->AddCircleFilled(
			ImVec2(refPos.x + 4.0f, refPos.y + smallFont->FontSize * 0.52f),
			4.0f,
			ImGui::GetColorU32(t.referenceTracking ? UIColors::Success : UIColors::Danger),
			12);
		ImGui::Dummy(ImVec2(12.0f, smallFont->FontSize));
		ImGui::SameLine(0.0f, 2.0f);
		ImGui::TextColored(t.referenceTracking ? UIColors::TextPrimary : UIColors::Danger, "参考");

		ImGui::SameLine(0.0f, 14.0f);
		const ImVec2 tgtPos = ImGui::GetCursorScreenPos();
		headerDrawList->AddCircleFilled(
			ImVec2(tgtPos.x + 4.0f, tgtPos.y + smallFont->FontSize * 0.52f),
			4.0f,
			ImGui::GetColorU32(t.targetTracking ? UIColors::Success : UIColors::Danger),
			12);
		ImGui::Dummy(ImVec2(12.0f, smallFont->FontSize));
		ImGui::SameLine(0.0f, 2.0f);
		ImGui::TextColored(t.targetTracking ? UIColors::TextPrimary : UIColors::Danger, "目标");
		if (rightInfo[0] != '\0')
		{
			ImGui::SameLine(0.0f, 16.0f);
			ImGui::TextColored(UIColors::TextSecondary, "%s", rightInfo);
		}
		if (fonts.small) ImGui::PopFont();

		ImGui::Dummy(ImVec2(0.0f, 8.0f));

		// 2. 主体双栏区
		const bool showSwitcher = previewMode && g_previewShowSwitcher;
		const float contentW = ImGui::GetContentRegionAvailWidth();
		const float buttonHeight = 46.0f;
		const float previewRowReserve = showSwitcher ? 34.0f : 0.0f;
		const float logReserve = 46.0f;
		const float bodyH = (std::max)(260.0f, ImGui::GetContentRegionAvail().y - buttonHeight - logReserve - previewRowReserve - 20.0f);
		const float colGap = 24.0f;
		const float leftW = std::floor((contentW - colGap) * 0.55f);
		const float rightW = contentW - colGap - leftW;
		const ImVec2 bodyOrigin = ImGui::GetCursorPos();

		// 左栏：8 字动态矢量引导图 + 下方主操作口令横幅
		ImGui::BeginGroup();
		const float bannerH = 84.0f;
		const float diagramH = (std::max)(180.0f, bodyH - bannerH - style.ItemSpacing.y);
		DrawFigureEightGuide(t, now, leftW, diagramH);

		const ImVec4 accent = GuidanceAccentColor(t.guidance);
		const ImVec2 bannerPos = ImGui::GetCursorScreenPos();
		ImDrawList *drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(
			bannerPos,
			ImVec2(bannerPos.x + leftW, bannerPos.y + bannerH),
			ImGui::GetColorU32(UIColors::SurfaceBg),
			6.0f);
		drawList->AddRectFilled(
			bannerPos,
			ImVec2(bannerPos.x + 5.0f, bannerPos.y + bannerH),
			ImGui::GetColorU32(accent),
			2.0f);

		const char *title = t.guidanceTitle.empty() ? "准备校准" : t.guidanceTitle.c_str();
		const char *detail = t.guidanceDetail.empty() ? "请缓慢匀速立体画 8 字" : t.guidanceDetail.c_str();
		ImGui::SetCursorScreenPos(ImVec2(bannerPos.x + 18.0f, bannerPos.y + 12.0f));
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(accent, "%s", title);
		if (fonts.heading) ImGui::PopFont();

		ImGui::SetCursorScreenPos(ImVec2(bannerPos.x + 18.0f, bannerPos.y + 46.0f));
		if (fonts.small) ImGui::PushFont(fonts.small);
		ImGui::TextColored(UIColors::TextSecondary, "%s", detail);
		if (fonts.small) ImGui::PopFont();
		ImGui::SetCursorScreenPos(ImVec2(bannerPos.x, bannerPos.y + bannerH));
		ImGui::Dummy(ImVec2(leftW, 0.0f));
		ImGui::EndGroup();

		// 右栏：直觉仪表 / 最终质量摘要
		ImGui::SetCursorPos(ImVec2(bodyOrigin.x + leftW + colGap, bodyOrigin.y));
		ImGui::BeginGroup();
		if (isRunning)
		{
			const float cardH = std::floor((bodyH - style.ItemSpacing.y * 2.0f) / 3.0f);

			// 仪表 1：有效样本
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
			ImGui::BeginChild("SampleMeter", ImVec2(rightW, cardH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
			const float w1 = ImGui::GetContentRegionAvailWidth();
			const float sampleFrac = t.targetSamples > 0
				? (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(t.collectedSamples) / static_cast<float>(t.targetSamples)))
				: 0.0f;
			DrawSectionCaption("有效样本");
			ImGui::Dummy(ImVec2(0.0f, 2.0f));
			if (fonts.heading) ImGui::PushFont(fonts.heading);
			ImGui::TextColored(UIColors::TextPrimary, "%d / %d", t.collectedSamples, t.targetSamples);
			if (fonts.heading) ImGui::PopFont();
			char pctBuf[24];
			snprintf(pctBuf, sizeof(pctBuf), "%d%%", static_cast<int>(sampleFrac * 100.0f + 0.5f));
			ImGui::SameLine();
			if (fonts.heading) ImGui::PushFont(fonts.heading);
			const float pctW = ImGui::CalcTextSize(pctBuf).x;
			ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - pctW);
			ImGui::TextColored(accent, "%s", pctBuf);
			if (fonts.heading) ImGui::PopFont();
			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			DrawFlatProgressBar(sampleFrac, w1, 10.0f, accent);
			ImGui::EndChild();
			ImGui::PopStyleVar();

			// 仪表 2：转动速度区间尺
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
			ImGui::BeginChild("SpeedMeter", ImVec2(rightW, cardH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
			const float w2 = ImGui::GetContentRegionAvailWidth();
			DrawSectionCaption("实时转动速度");
			ImGui::SameLine();
			char spdBuf[48];
			if (t.speedState == CalibrationSpeedState::Idle)
				snprintf(spdBuf, sizeof(spdBuf), "%s", SpeedStateLabel(t.speedState));
			else
				snprintf(spdBuf, sizeof(spdBuf), "%s · %.0f °/s", SpeedStateLabel(t.speedState), t.angularSpeedDegPerSec);
			if (fonts.small) ImGui::PushFont(fonts.small);
			const float spdW = ImGui::CalcTextSize(spdBuf).x;
			ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - spdW);
			ImGui::TextColored(SpeedAccentColor(t.speedState), "%s", spdBuf);
			if (fonts.small) ImGui::PopFont();
			ImGui::Dummy(ImVec2(0.0f, 10.0f));
			DrawSpeedGauge(t.angularSpeedDegPerSec, t.speedState, w2);
			ImGui::EndChild();
			ImGui::PopStyleVar();

			// 仪表 3：姿态方向覆盖
			const float lastCardH = (std::max)(80.0f, bodyH - cardH * 2.0f - style.ItemSpacing.y * 2.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 16.0f));
			ImGui::BeginChild("CoverageMeter", ImVec2(rightW, lastCardH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
			const float w3 = ImGui::GetContentRegionAvailWidth();
			DrawSectionCaption("姿态方向覆盖");
			ImGui::Dummy(ImVec2(0.0f, 2.0f));
			char covBuf[48];
			ImVec4 covColor = UIColors::TextSecondary;
			float covFrac = static_cast<float>(t.coverageProgress);
			if (t.collectedSamples < 3)
			{
				snprintf(covBuf, sizeof(covBuf), "待采集");
				covFrac = 0.0f;
			}
			else if (t.coverageSufficient)
			{
				snprintf(covBuf, sizeof(covBuf), "已达标");
				covColor = UIColors::Success;
				covFrac = 1.0f;
			}
			else
			{
				snprintf(covBuf, sizeof(covBuf), "进行中 %.0f%%", t.coverageProgress * 100.0);
				covColor = UIColors::Warning;
			}
			if (fonts.heading) ImGui::PushFont(fonts.heading);
			ImGui::TextColored(covColor, "%s", covBuf);
			if (fonts.heading) ImGui::PopFont();
			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			DrawFlatProgressBar(covFrac, w3, 10.0f, covColor);
			ImGui::EndChild();
			ImGui::PopStyleVar();
		}
		else if (CalCtx.lastCalibrationSucceeded)
		{
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
			ImGui::BeginChild("ResultCard", ImVec2(rightW, bodyH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
			DrawSectionCaption("校准结果指标");
			ImGui::Dummy(ImVec2(0.0f, 12.0f));

			ImGui::Columns(2, "ModalResultCols", false);
			if (fonts.heading) ImGui::PushFont(fonts.heading);
			ImGui::TextColored(UIColors::Success, "%.3f°", CalCtx.lastQuality.rotationRmsDeg);
			if (fonts.heading) ImGui::PopFont();
			DrawSectionCaption("旋转残差");
			ImGui::NextColumn();

			if (fonts.heading) ImGui::PushFont(fonts.heading);
			ImGui::TextColored(UIColors::Success, "%.2f mm", CalCtx.lastQuality.positionRmsMm);
			if (fonts.heading) ImGui::PopFont();
			DrawSectionCaption("位置残差");
			ImGui::Columns(1);

			ImGui::Dummy(ImVec2(0.0f, 18.0f));
			ImGui::Columns(2, "ModalResultCols2", false);
			if (fonts.heading) ImGui::PushFont(fonts.heading);
			ImGui::Text("%d / %d", CalCtx.lastQuality.inlierCount, CalCtx.lastQuality.inputCount);
			if (fonts.heading) ImGui::PopFont();
			DrawSectionCaption("有效内点样本");
			ImGui::NextColumn();

			if (CalCtx.lastQuality.temporalAligned)
			{
				if (fonts.heading) ImGui::PushFont(fonts.heading);
				ImGui::TextColored(UIColors::Accent, "%+.1f ms", CalCtx.lastQuality.estimatedTimeOffsetMs);
				if (fonts.heading) ImGui::PopFont();
				DrawSectionCaption("时间延迟对齐");
			}
			ImGui::Columns(1);

			ImGui::EndChild();
			ImGui::PopStyleVar();
		}
		else
		{
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 18.0f));
			ImGui::BeginChild("FailedCard", ImVec2(rightW, bodyH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
			DrawSectionCaption("校准未能完成");
			ImGui::Dummy(ImVec2(0.0f, 10.0f));
			ImGui::TextColored(
				UIColors::Danger,
				"%s",
				CalCtx.lastFailureReason.empty() ? "请确保设备稳定追踪并重试" : CalCtx.lastFailureReason.c_str());
			ImGui::EndChild();
			ImGui::PopStyleVar();
		}
		ImGui::EndGroup();

		// 3. 折叠详细日志（默认折叠）
		ImGui::SetCursorPos(ImVec2(bodyOrigin.x, bodyOrigin.y + bodyH + style.ItemSpacing.y));
		if (ImGui::CollapsingHeader("详细日志"))
		{
			const float logH = (std::max)(60.0f, ImGui::GetContentRegionAvail().y - buttonHeight - style.ItemSpacing.y * 2.0f);
			static uint64_t s_lastScrolledLogRevision = 0;

			ImGui::BeginChild("CalibrationLogRegion", ImVec2(contentW, logH), false);
			if (fonts.small) ImGui::PushFont(fonts.small);
			for (size_t i = 0; i < CalCtx.messages.size(); ++i)
			{
				const CalibrationContext::Message &message = CalCtx.messages[i];
				if (message.type == CalibrationContext::Message::String && !message.str.empty())
					ImGui::TextWrapped("%s", message.str.c_str());
			}
			if (fonts.small) ImGui::PopFont();
			if (CalCtx.logRevision != s_lastScrolledLogRevision)
			{
				ImGui::SetScrollHere(1.0f);
				s_lastScrolledLogRevision = CalCtx.logRevision;
			}
			ImGui::EndChild();
		}

		// 4. 固定底栏操作按钮
		const float bottomY = ImGui::GetWindowHeight() - style.WindowPadding.y - buttonHeight - (showSwitcher ? 34.0f : 0.0f);
		if (bottomY > ImGui::GetCursorPosY())
			ImGui::SetCursorPosY(bottomY);

		const float availBtnW = (std::max)(120.0f, ImGui::GetContentRegionAvailWidth());
		if (isRunning)
		{
			if (ImGui::Button("取消校准", ImVec2(availBtnW, buttonHeight)))
			{
				if (previewMode)
					ApplyPreviewPreset(PreviewPreset::Uncalibrated);
				else
					CancelCalibration();
				ImGui::CloseCurrentPopup();
			}
		}
		else if (!CalCtx.lastCalibrationSucceeded)
		{
			const float halfW = (availBtnW - style.ItemSpacing.x) * 0.5f;
			if (DrawPrimaryButton("重新校准", halfW, buttonHeight, false))
			{
				if (previewMode)
					ApplyPreviewPreset(PreviewPreset::CalibratingGood);
				else
					StartCalibration();
			}
			ImGui::SameLine();
			if (ImGui::Button("关闭", ImVec2(halfW, buttonHeight)))
			{
				if (previewMode)
					ApplyPreviewPreset(PreviewPreset::Uncalibrated);
				ImGui::CloseCurrentPopup();
			}
		}
		else
		{
			if (DrawPrimaryButton("完成", availBtnW, buttonHeight, false))
			{
				if (previewMode)
					ApplyPreviewPreset(PreviewPreset::Calibrated);
				ImGui::CloseCurrentPopup();
			}
		}

		if (showSwitcher)
		{
			ImGui::Dummy(ImVec2(0.0f, 4.0f));
			DrawPreviewPresetButtons(true);
		}

		ImGui::EndPopup();
	}

	void BuildBottomBar(bool runningInOverlay, bool previewMode)
	{
		UIFonts &fonts = GetUIFonts();
		const bool showSwitcher = previewMode && g_previewShowSwitcher;
		const float footerY = ImGui::GetWindowHeight() - (showSwitcher ? 70.0f : 36.0f);
		ImGui::SetCursorPos(ImVec2(24.0f, footerY));

		if (fonts.small) ImGui::PushFont(fonts.small);
		ImGui::TextColored(UIColors::TextDisabled, "Space Calibrator Next v" SPACECAL_VERSION_STRING "  |  Author: HK560  |  Fork of pushrax/OpenVR-SpaceCalibrator");
		if (runningInOverlay)
		{
			const char *hint = "关闭 VR 面板后可使用鼠标";
			const float hintW = ImGui::CalcTextSize(hint).x;
			ImGui::SameLine();
			ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - hintW);
			ImGui::TextColored(UIColors::TextDisabled, "%s", hint);
		}
		else if (showSwitcher)
		{
			const char *hint = "离线预览模式";
			const float hintW = ImGui::CalcTextSize(hint).x;
			ImGui::SameLine();
			ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - hintW);
			ImGui::TextColored(UIColors::Accent, "%s", hint);
		}
		if (fonts.small) ImGui::PopFont();
	}

	// 独立全画布“持续校准监控”界面：显示滑窗采样、增量/残差、当前变换、实时日志与底部退出按钮
	void BuildContinuousCalibrationView(bool runningInOverlay, bool previewMode)
	{
		UIFonts &fonts = GetUIFonts();
		const ImGuiStyle &style = ImGui::GetStyle();
		const ContinuousLiveTelemetry &ct = CalCtx.continuousTelemetry;
		const bool showSwitcher = previewMode && g_previewShowSwitcher;

		// 1. 顶部标题与追踪连接状态
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("持续校准监控");
		if (fonts.heading) ImGui::PopFont();
		ImGui::SameLine(0.0f, 12.0f);
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6.0f);
		DrawSectionCaption("后台实时漂移精修（请将目标设备固定在参考设备上）");

		const int totalSec = ct.uptimeSeconds > 0.0 ? static_cast<int>(ct.uptimeSeconds) : 0;
		char uptimeBuf[48];
		snprintf(uptimeBuf, sizeof(uptimeBuf), "运行 %02d:%02d", totalSec / 60, totalSec % 60);

		ImFont *smallFont = fonts.small ? fonts.small : ImGui::GetFont();
		const float uptimeW = smallFont->CalcTextSizeA(smallFont->FontSize, FLT_MAX, 0.0f, uptimeBuf).x;
		const float rightEdge = ImGui::GetWindowContentRegionMax().x;
		const float clusterW = 140.0f + uptimeW + 16.0f;
		ImGui::SameLine();
		ImGui::SetCursorPosX((std::max)(ImGui::GetCursorPosX(), rightEdge - clusterW));

		if (fonts.small) ImGui::PushFont(fonts.small);
		ImDrawList *topDraw = ImGui::GetWindowDrawList();
		const ImVec2 refDotPos = ImGui::GetCursorScreenPos();
		topDraw->AddCircleFilled(
			ImVec2(refDotPos.x + 4.0f, refDotPos.y + smallFont->FontSize * 0.52f),
			4.0f,
			ImGui::GetColorU32(ct.referenceTracking ? UIColors::Success : UIColors::Danger),
			12);
		ImGui::Dummy(ImVec2(12.0f, smallFont->FontSize));
		ImGui::SameLine(0.0f, 2.0f);
		ImGui::TextColored(ct.referenceTracking ? UIColors::TextPrimary : UIColors::Danger, "参考");

		ImGui::SameLine(0.0f, 14.0f);
		const ImVec2 tgtDotPos = ImGui::GetCursorScreenPos();
		topDraw->AddCircleFilled(
			ImVec2(tgtDotPos.x + 4.0f, tgtDotPos.y + smallFont->FontSize * 0.52f),
			4.0f,
			ImGui::GetColorU32(ct.targetTracking ? UIColors::Success : UIColors::Danger),
			12);
		ImGui::Dummy(ImVec2(12.0f, smallFont->FontSize));
		ImGui::SameLine(0.0f, 2.0f);
		ImGui::TextColored(ct.targetTracking ? UIColors::TextPrimary : UIColors::Danger, "目标");

		ImGui::SameLine(0.0f, 16.0f);
		ImGui::TextColored(UIColors::TextSecondary, "%s", uptimeBuf);
		if (fonts.small) ImGui::PopFont();

		// 2. 状态横幅（带左侧语义色条 + 绑定设备信息）
		const float contentW = ImGui::GetContentRegionAvailWidth();
		const float bannerH = 54.0f;
		const ImVec2 bannerPos = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(contentW, bannerH));

		ImVec4 statusColor = UIColors::Accent;
		if (ct.paused || !ct.referenceTracking || !ct.targetTracking ||
			ct.lastSolveStatus == ContinuousSolveStatus::RejectedLargeIncrement ||
			ct.lastSolveStatus == ContinuousSolveStatus::Invalid)
		{
			statusColor = UIColors::Warning;
		}
		else if (ct.lastSolveStatus == ContinuousSolveStatus::Updated || ct.active)
		{
			statusColor = UIColors::Success;
		}

		ImDrawList *drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(
			bannerPos,
			ImVec2(bannerPos.x + contentW, bannerPos.y + bannerH),
			ImGui::GetColorU32(UIColors::SurfaceBg),
			6.0f);
		drawList->AddRectFilled(
			bannerPos,
			ImVec2(bannerPos.x + 5.0f, bannerPos.y + bannerH),
			ImGui::GetColorU32(statusColor),
			2.0f);

		const char *statusText = CalCtx.continuousStatusMessage.empty()
			? "持续校准：等待采集"
			: CalCtx.continuousStatusMessage.c_str();
		ImFont *regularFont = fonts.regular ? fonts.regular : ImGui::GetFont();
		drawList->AddText(
			regularFont,
			regularFont->FontSize,
			ImVec2(bannerPos.x + 18.0f, bannerPos.y + (bannerH - regularFont->FontSize) * 0.5f),
			ImGui::GetColorU32(statusColor),
			statusText);

		char bindingBuf[160];
		snprintf(
			bindingBuf,
			sizeof(bindingBuf),
			"基准 %s (%s)  <-  目标 %s (%s)",
			CalCtx.referenceTrackingSystem.empty() ? "-" : CalCtx.referenceTrackingSystem.c_str(),
			CalCtx.continuousReferenceSerial.empty() ? "-" : CalCtx.continuousReferenceSerial.c_str(),
			CalCtx.targetTrackingSystem.empty() ? "-" : CalCtx.targetTrackingSystem.c_str(),
			CalCtx.continuousTargetSerial.empty() ? "-" : CalCtx.continuousTargetSerial.c_str());
		const ImVec2 bindSz = smallFont->CalcTextSizeA(smallFont->FontSize, FLT_MAX, 0.0f, bindingBuf);
		drawList->AddText(
			smallFont,
			smallFont->FontSize,
			ImVec2(bannerPos.x + contentW - 18.0f - bindSz.x, bannerPos.y + (bannerH - smallFont->FontSize) * 0.5f),
			ImGui::GetColorU32(UIColors::TextSecondary),
			bindingBuf);

		// 3. 主体左右双栏（左：实时数据面板，右：实时日志面板）
		const float exitBtnH = 48.0f;
		const float footerReserve = showSwitcher ? 76.0f : 42.0f;
		const float bodyH = (std::max)(340.0f, ImGui::GetContentRegionAvail().y - exitBtnH - footerReserve - style.ItemSpacing.y * 2.0f);
		const float colGap = 24.0f;
		const float leftW = std::floor((contentW - colGap) * 0.52f);
		const float rightW = contentW - colGap - leftW;
		const ImVec2 bodyOrigin = ImGui::GetCursorPos();

		ImGui::PushStyleColor(ImGuiCol_ChildBg, UIColors::SurfaceBg);

		// ---------------- 左栏：4 个紧凑数据卡片 ----------------
		const ImGuiWindowFlags staticCardFlags =
			ImGuiWindowFlags_AlwaysUseWindowPadding |
			ImGuiWindowFlags_NoScrollbar |
			ImGuiWindowFlags_NoScrollWithMouse;
		ImGui::BeginGroup();
		const float card1H = 104.0f;
		const float card2H = 154.0f;
		const float card3H = 82.0f;
		const float card4H = (std::max)(118.0f, bodyH - card1H - card2H - card3H - style.ItemSpacing.y * 3.0f);

		// 卡 1：滑动窗口采样
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 13.0f));
		ImGui::BeginChild("ContinuousWindowCard", ImVec2(leftW, card1H), false, staticCardFlags);
		const float w1 = ImGui::GetContentRegionAvailWidth();
		DrawSectionCaption("滑动窗口采样");
		ImGui::SameLine();
		char thresholdBuf[64];
		snprintf(thresholdBuf, sizeof(thresholdBuf), "满 %d 采样自动求解", ct.minSamples);
		if (fonts.small) ImGui::PushFont(fonts.small);
		const float thW = ImGui::CalcTextSize(thresholdBuf).x;
		ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - thW);
		ImGui::TextColored(UIColors::TextSecondary, "%s", thresholdBuf);
		if (fonts.small) ImGui::PopFont();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%d / %d", ct.windowSamples, ct.maxWindowSamples);
		if (fonts.heading) ImGui::PopFont();

		const float winFrac = ct.maxWindowSamples > 0
			? static_cast<float>(ct.windowSamples) / static_cast<float>(ct.maxWindowSamples)
			: 0.0f;
		DrawFlatProgressBar(winFrac, w1, 8.0f, statusColor);
		ImGui::EndChild();
		ImGui::PopStyleVar();

		// 卡 2：2x2 实时增量与残差指标
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 13.0f));
		ImGui::BeginChild("ContinuousMetricsCard", ImVec2(leftW, card2H), false, staticCardFlags);
		ImGui::Columns(2, "ContMetricCols", false);
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(
			ct.lastSolveStatus == ContinuousSolveStatus::RejectedLargeIncrement ? UIColors::Warning : UIColors::TextPrimary,
			"%.3f°", ct.lastDeltaRotDeg);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("最近增量旋转");
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(
			ct.lastSolveStatus == ContinuousSolveStatus::RejectedLargeIncrement ? UIColors::Warning : UIColors::TextPrimary,
			"%.2f mm", ct.lastDeltaPosMm);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("最近增量位移");
		ImGui::Columns(1);

		ImGui::Dummy(ImVec2(0.0f, 4.0f));
		ImGui::Columns(2, "ContRmsCols", false);
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(UIColors::Success, "%.3f°", ct.lastRotRmsDeg);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("增量旋转残差");
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(UIColors::Success, "%.2f mm", ct.lastPosRmsMm);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("增量位置残差");
		ImGui::Columns(1);
		ImGui::EndChild();
		ImGui::PopStyleVar();

		// 卡 3：运行统计四列条
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));
		ImGui::BeginChild("ContinuousStatsCard", ImVec2(leftW, card3H), false, staticCardFlags);
		ImGui::Columns(4, "ContStatCols", false);
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(UIColors::Success, "%d", ct.updateCount);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("平滑更新");
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%d", ct.solveCount);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("求解次数");
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(ct.rejectCount > 0 ? UIColors::Warning : UIColors::TextPrimary, "%d", ct.rejectCount);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("拒绝突变");
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%d", ct.persistCount);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption("自动保存");
		ImGui::Columns(1);
		ImGui::EndChild();
		ImGui::PopStyleVar();

		// 卡 4：当前生效空间变换
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));
		ImGui::BeginChild("ContinuousTransformCard", ImVec2(leftW, card4H), false, staticCardFlags);
		DrawSectionCaption("当前生效空间变换");

		ImGui::Columns(3, "ContTransformCols", false);
		ImGui::Text("%.2f°", CalCtx.calibratedRotation(1));
		DrawSectionCaption("偏航角");
		ImGui::NextColumn();
		ImGui::Text("%.2f°", CalCtx.calibratedRotation(2));
		DrawSectionCaption("俯仰角");
		ImGui::NextColumn();
		ImGui::Text("%.2f°", CalCtx.calibratedRotation(0));
		DrawSectionCaption("翻滚角");
		ImGui::Columns(1);

		ImGui::Columns(4, "ContTransPosCols", false);
		ImGui::Text("%.2f", CalCtx.calibratedTranslation(0));
		DrawSectionCaption("X (cm)");
		ImGui::NextColumn();
		ImGui::Text("%.2f", CalCtx.calibratedTranslation(1));
		DrawSectionCaption("Y (cm)");
		ImGui::NextColumn();
		ImGui::Text("%.2f", CalCtx.calibratedTranslation(2));
		DrawSectionCaption("Z (cm)");
		ImGui::NextColumn();
		ImGui::Text("%.4f", CalCtx.calibratedScale);
		DrawSectionCaption("缩放");
		ImGui::Columns(1);
		ImGui::EndChild();
		ImGui::PopStyleVar();

		ImGui::EndGroup();

		// ---------------- 右栏：实时运行日志 ----------------
		ImGui::SetCursorPos(ImVec2(bodyOrigin.x + leftW + colGap, bodyOrigin.y));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 14.0f));
		ImGui::BeginChild("ContinuousLogPanel", ImVec2(rightW, bodyH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);

		DrawSectionCaption("实时运行日志");
		ImGui::SameLine();
		char inlierBuf[64];
		if (ct.lastInputSamples > 0)
			snprintf(inlierBuf, sizeof(inlierBuf), "最近内点 %d / %d", ct.lastInliers, ct.lastInputSamples);
		else
			snprintf(inlierBuf, sizeof(inlierBuf), "等待首次求解");
		if (fonts.small) ImGui::PushFont(fonts.small);
		const float inlierW = ImGui::CalcTextSize(inlierBuf).x;
		ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - inlierW);
		ImGui::TextColored(UIColors::TextSecondary, "%s", inlierBuf);
		if (fonts.small) ImGui::PopFont();

		const ImVec2 logDivStart = ImGui::GetCursorScreenPos();
		const float logInnerW = ImGui::GetContentRegionAvailWidth();
		ImGui::GetWindowDrawList()->AddLine(
			ImVec2(logDivStart.x, logDivStart.y + 2.0f),
			ImVec2(logDivStart.x + logInnerW, logDivStart.y + 2.0f),
			ImGui::GetColorU32(UIColors::Divider),
			1.0f);
		ImGui::Dummy(ImVec2(0.0f, 8.0f));

		static uint64_t s_lastContinuousLogRevision = 0;
		const float logScrollH = (std::max)(80.0f, ImGui::GetContentRegionAvail().y);
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
		ImGui::BeginChild("ContinuousLogScroll", ImVec2(0.0f, logScrollH), false);
		ImGui::PopStyleColor();
		if (fonts.small) ImGui::PushFont(fonts.small);
		for (size_t i = 0; i < ct.logs.size(); ++i)
		{
			const ContinuousLiveTelemetry::LogEntry &entry = ct.logs[i];
			ImVec4 logCol = UIColors::TextPrimary;
			if (entry.level == ContinuousLiveTelemetry::LogEntry::Success) logCol = UIColors::Success;
			else if (entry.level == ContinuousLiveTelemetry::LogEntry::Warning) logCol = UIColors::Warning;
			else if (entry.level == ContinuousLiveTelemetry::LogEntry::Error) logCol = UIColors::Danger;

			ImGui::PushStyleColor(ImGuiCol_Text, logCol);
			ImGui::TextWrapped("%s", entry.text.c_str());
			ImGui::PopStyleColor();
			ImGui::Dummy(ImVec2(0.0f, 2.0f));
		}
		if (fonts.small) ImGui::PopFont();
		if (ct.logRevision != s_lastContinuousLogRevision)
		{
			ImGui::SetScrollHere(1.0f);
			s_lastContinuousLogRevision = ct.logRevision;
		}
		ImGui::EndChild();

		ImGui::EndChild();
		ImGui::PopStyleVar();
		ImGui::PopStyleColor();

		// 4. 底部固定“退出持续校准”按钮
		ImGui::SetCursorPos(ImVec2(bodyOrigin.x, bodyOrigin.y + bodyH + style.ItemSpacing.y));
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.184f, 0.125f, 0.141f, 1.0f));
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UIColors::Danger);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.750f, 0.220f, 0.220f, 1.0f));
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.980f, 0.850f, 0.850f, 1.0f));
		if (ImGui::Button("退出持续校准", ImVec2(contentW, exitBtnH)))
		{
			g_continuousModeSelected = false;
			if (previewMode)
			{
				ApplyPreviewPreset(PreviewPreset::Calibrated);
				g_continuousModeSelected = false;
			}
			else
			{
				StopContinuousCalibrationCommand(CalCtx);
				SaveProfile(CalCtx);
			}
		}
		ImGui::PopStyleColor(4);

		BuildBottomBar(runningInOverlay, previewMode);
	}

	void BuildPreviewSwitcherOverlay()
	{
		if (ImGui::IsPopupOpen("校准进度"))
			return;

		auto &io = ImGui::GetIO();
		ImGui::SetNextWindowPos(ImVec2(20.0f, io.DisplaySize.y - 38.0f), ImGuiSetCond_Always);
		ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x - 40.0f, 34.0f), ImGuiSetCond_Always);

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8.0f, 4.0f));
		ImGui::PushStyleColor(ImGuiCol_WindowBg, UIColors::SurfaceElevated);
		if (ImGui::Begin("PreviewSwitcher", nullptr, kBareWindowFlags | ImGuiWindowFlags_NoScrollbar))
		{
			DrawPreviewPresetButtons(false);
		}
		ImGui::End();
		ImGui::PopStyleColor();
		ImGui::PopStyleVar();
	}

	void RenderMainWindowImpl(const VRState &state, bool runningInOverlay, double now, bool previewMode)
	{
		auto &io = ImGui::GetIO();
		UIFonts &fonts = GetUIFonts();
		if (fonts.regular) ImGui::PushFont(fonts.regular);

		UpdateIdentifyHaptics(now, previewMode);

		ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiSetCond_Always);
		ImGui::SetNextWindowSize(io.DisplaySize, ImGuiSetCond_Always);

		const bool showSwitcher = previewMode && g_previewShowSwitcher;
		if (!ImGui::Begin("MainWindow", nullptr, kBareWindowFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse))
		{
			ImGui::End();
			if (fonts.regular) ImGui::PopFont();
			return;
		}

		const bool inContinuousScreen =
			CalCtx.validProfile &&
			CalCtx.continuousCalibration &&
			CalCtx.state != CalibrationState::Begin &&
			CalCtx.state != CalibrationState::Collecting;

		if (inContinuousScreen)
		{
			BuildContinuousCalibrationView(runningInOverlay, previewMode);
			ImGui::End();

			if (showSwitcher)
				BuildPreviewSwitcherOverlay();

			if (fonts.regular) ImGui::PopFont();
			return;
		}

		BuildTopBar();

		// 中部工作区（外层透明容器，保留底部页脚空间）
		const float footerSpace = showSwitcher ? 76.0f : 42.0f;
		const float workHeight = (std::max)(260.0f, ImGui::GetContentRegionAvail().y - footerSpace);
		ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
		ImGui::BeginChild("WorkspaceArea", ImVec2(0.0f, workHeight), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleColor();

		ImGui::PushStyleColor(ImGuiCol_ChildBg, UIColors::SurfaceBg);

		bool openCalibrationPopup = false;
		if (g_activeTab == MainTab::Calibration)
			BuildCalibrationTab(state, now, previewMode, &openCalibrationPopup);
		else
			BuildAdvancedTab(now, previewMode);

		ImGui::PopStyleColor();
		ImGui::EndChild();

		if (openCalibrationPopup)
			ImGui::OpenPopup("校准进度");

		if (previewMode && IsModalPreviewPreset(g_previewPreset) && !ImGui::IsPopupOpen("校准进度"))
			ImGui::OpenPopup("校准进度");

		BuildBottomBar(runningInOverlay, previewMode);
		BuildCalibrationProgressModal(now, previewMode);

		ImGui::End();

		if (showSwitcher)
			BuildPreviewSwitcherOverlay();

		if (fonts.regular) ImGui::PopFont();
	}
}

void BuildMainWindow(bool runningInOverlay)
{
	const VRState state = LoadLiveVRState();
	RenderMainWindowImpl(state, runningInOverlay, ImGui::GetTime(), false);
}

void BuildPreviewWindow(double timeSeconds)
{
	if (!g_previewInitialized)
	{
		ApplyPreviewPreset(PreviewPreset::Uncalibrated);
		g_previewInitialized = true;
	}
	const VRState state = BuildPreviewVRState();
	RenderMainWindowImpl(state, false, timeSeconds, true);
}

void SetPreviewState(int presetIndex, int tabIndex)
{
	if (presetIndex < static_cast<int>(PreviewPreset::Uncalibrated) ||
		presetIndex > static_cast<int>(PreviewPreset::ContinuousWarning))
	{
		presetIndex = static_cast<int>(PreviewPreset::Uncalibrated);
	}
	ApplyPreviewPreset(static_cast<PreviewPreset>(presetIndex));
	g_activeTab = (tabIndex == 1) ? MainTab::Advanced : MainTab::Calibration;
	g_previewInitialized = true;
}

void SetPreviewShowSwitcher(bool show)
{
	g_previewShowSwitcher = show;
}
