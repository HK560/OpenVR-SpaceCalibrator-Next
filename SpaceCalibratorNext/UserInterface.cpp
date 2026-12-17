#include "stdafx.h"
#include "UserInterface.h"
#include "UIStyle.h"
#include "Calibration.h"
#include "Configuration.h"
#include "DeviceSelection.h"
#include "Localization.h"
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

	const char *kCalibrationModalId = "CalibrationProgressModal";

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

	// 参考/目标空间与设备的自动/手动选中状态
	SpaceSelectionState g_spaceSelectionState;

	RememberedDevicesConfig MakeRememberedConfig()
	{
		RememberedDevicesConfig config;
		config.rememberLastDevices = CalCtx.rememberLastDevices;
		config.referenceTrackingSystem = CalCtx.lastReferenceTrackingSystem;
		config.referenceDeviceSerial = CalCtx.lastReferenceDeviceSerial;
		config.targetTrackingSystem = CalCtx.lastTargetTrackingSystem;
		config.targetDeviceSerial = CalCtx.lastTargetDeviceSerial;
		return config;
	}

	std::vector<SelectableDevice> ToSelectableDevices(const VRState &state)
	{
		std::vector<SelectableDevice> result;
		result.reserve(state.devices.size());
		for (size_t i = 0; i < state.devices.size(); ++i)
		{
			SelectableDevice item;
			item.id = state.devices[i].id;
			item.trackingSystem = state.devices[i].trackingSystem;
			item.serial = state.devices[i].serial;
			result.push_back(item);
		}
		return result;
	}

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
		g_spaceSelectionState.Reset();
		CalCtx.Clear();
		CalCtx.rememberLastDevices = true;
		CalCtx.lastReferenceTrackingSystem = "lighthouse";
		CalCtx.lastReferenceDeviceSerial = "LHR-KNUCKLES-L01";
		CalCtx.lastTargetTrackingSystem = "oculus";
		CalCtx.lastTargetDeviceSerial = "WMHD-QUEST-L01";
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
				CalCtx.liveTelemetry.guidanceTitle = Tr(TextId::GuidanceGoodTitle);
				CalCtx.liveTelemetry.guidanceDetail = Tr(TextId::GuidanceGoodDetail);
			}
			else if (preset == PreviewPreset::CalibratingTooFast)
			{
				CalCtx.liveTelemetry.angularSpeedDegPerSec = 205.0;
				CalCtx.liveTelemetry.speedState = CalibrationSpeedState::TooFast;
				CalCtx.liveTelemetry.guidance = CalibrationGuidance::MoveTooFast;
				CalCtx.liveTelemetry.guidanceTitle = Tr(TextId::GuidanceTooFastTitle);
				CalCtx.liveTelemetry.guidanceDetail = Tr(TextId::GuidanceTooFastDetail);
			}
			else if (preset == PreviewPreset::CalibratingNeedAngles)
			{
				CalCtx.liveTelemetry.coverageProgress = 0.42;
				CalCtx.liveTelemetry.coverageSufficient = false;
				CalCtx.liveTelemetry.angularSpeedDegPerSec = 46.0;
				CalCtx.liveTelemetry.speedState = CalibrationSpeedState::Good;
				CalCtx.liveTelemetry.guidance = CalibrationGuidance::NeedMoreAngles;
				CalCtx.liveTelemetry.guidanceTitle = Tr(TextId::GuidanceSingleAxisTitle);
				CalCtx.liveTelemetry.guidanceDetail = Tr(TextId::GuidanceSingleAxisDetail);
			}
			else
			{
				CalCtx.liveTelemetry.targetTracking = false;
				CalCtx.liveTelemetry.angularSpeedDegPerSec = 0.0;
				CalCtx.liveTelemetry.speedState = CalibrationSpeedState::Idle;
				CalCtx.liveTelemetry.guidance = CalibrationGuidance::TrackingLost;
				CalCtx.liveTelemetry.guidanceTitle = Tr(TextId::GuidanceTrackingLostTargetTitle);
				CalCtx.liveTelemetry.guidanceDetail = Tr(TextId::GuidanceTrackingLostDetail);
			}
			CalCtx.Log(Tr(TextId::LogCollectingSamples));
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
			CalCtx.liveTelemetry.guidanceTitle = Tr(TextId::GuidanceSucceededTitle);
			CalCtx.liveTelemetry.guidanceDetail = Tr(TextId::GuidanceSucceededDetail);
			CalCtx.Log(Tr(TextId::LogCalibrationSaved));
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
				CalCtx.continuousStatusMessage = Tr(TextId::ContStatusUpdated);
				ct.active = true;
				ct.paused = false;
				ct.referenceTracking = true;
				ct.targetTracking = true;
				ct.windowSamples = 68;
				ct.lastSolveStatus = ContinuousSolveStatus::Updated;
				ct.lastDeltaRotDeg = 0.062;
				ct.lastDeltaPosMm = 1.45;
				ct.AppendLog(0.0, ContinuousLiveTelemetry::LogEntry::Info, Tr(TextId::ContLogEntered));
				ct.AppendLog(1.0, ContinuousLiveTelemetry::LogEntry::Info, Tr(TextId::ContLogStarted));
				ct.AppendLog(18.0, ContinuousLiveTelemetry::LogEntry::Success, TrFormat(TextId::ContLogUpdatedFmt, 0.145, 3.12, 0.098, 1.54, 46, 48));
				ct.AppendLog(24.0, ContinuousLiveTelemetry::LogEntry::Info, Tr(TextId::ContLogPersisted));
				ct.AppendLog(92.0, ContinuousLiveTelemetry::LogEntry::Success, TrFormat(TextId::ContLogUpdatedFmt, 0.088, 2.04, 0.091, 1.41, 51, 52));
				ct.AppendLog(188.0, ContinuousLiveTelemetry::LogEntry::Success, TrFormat(TextId::ContLogUpdatedFmt, 0.062, 1.45, 0.084, 1.32, 54, 56));
				ct.AppendLog(193.0, ContinuousLiveTelemetry::LogEntry::Info, Tr(TextId::ContLogPersisted));
			}
			else
			{
				CalCtx.continuousActive = false;
				CalCtx.continuousStatusMessage = Tr(TextId::ContStatusRejected);
				ct.active = true;
				ct.paused = false;
				ct.referenceTracking = true;
				ct.targetTracking = false;
				ct.windowSamples = 32;
				ct.lastSolveStatus = ContinuousSolveStatus::RejectedLargeIncrement;
				ct.lastDeltaRotDeg = 7.420;
				ct.lastDeltaPosMm = 68.50;
				ct.AppendLog(0.0, ContinuousLiveTelemetry::LogEntry::Info, Tr(TextId::ContLogEntered));
				ct.AppendLog(1.0, ContinuousLiveTelemetry::LogEntry::Info, Tr(TextId::ContLogStarted));
				ct.AppendLog(45.0, ContinuousLiveTelemetry::LogEntry::Success, TrFormat(TextId::ContLogUpdatedFmt, 0.112, 2.40, 0.095, 1.48, 49, 50));
				ct.AppendLog(132.0, ContinuousLiveTelemetry::LogEntry::Warning, Tr(TextId::ContLogInvalid));
				ct.AppendLog(186.0, ContinuousLiveTelemetry::LogEntry::Warning, TrFormat(TextId::ContLogRejectedFmt, 7.42, 68.5));
				ct.AppendLog(192.0, ContinuousLiveTelemetry::LogEntry::Warning, Tr(TextId::ContLogPreviewTargetLost));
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
			return Tr(TextId::SpeedStateGood);
		case CalibrationSpeedState::TooFast:
			return Tr(TextId::SpeedStateTooFast);
		case CalibrationSpeedState::TooSlow:
			return Tr(TextId::SpeedStateTooSlow);
		case CalibrationSpeedState::Idle:
		default:
			return Tr(TextId::SpeedStateIdle);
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
		UIFonts &fonts = GetUIFonts();
		ImFont *btnFont = nullptr;
		if (fonts.heading)
		{
			const float headingW = fonts.heading->CalcTextSizeA(GetFontLogicalSize(fonts.heading), FLT_MAX, 0.0f, label).x;
			if (headingW <= width - 28.0f)
				btnFont = fonts.heading;
		}
		if (btnFont)
			ImGui::PushFont(btnFont);

		if (disabled)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_Text, UIColors::TextDisabled);
			ImGui::Button(label, ImVec2(width, height));
			ImGui::PopStyleColor(4);
			if (btnFont) ImGui::PopFont();
			return false;
		}

		ImGui::PushStyleColor(ImGuiCol_Button, UIColors::Accent);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UIColors::AccentHover);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, UIColors::AccentActive);
		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
		const bool clicked = ImGui::Button(label, ImVec2(width, height));
		ImGui::PopStyleColor(4);
		if (btnFont) ImGui::PopFont();
		return clicked;
	}

	void DrawLanguageSelector(bool previewMode, float minLeftX, float rightEdgeX, float topY)
	{
		UIFonts &fonts = GetUIFonts();
		ImFont *smallFont = fonts.small ? fonts.small : ImGui::GetFont();
		const float fontSize = GetFontLogicalSize(smallFont);

		const std::string &currentPref = GetLanguagePreference();
		const std::string previewText = (currentPref == "auto")
			? TrFormat(TextId::LangAutoOption, LanguageNativeName(GetDetectedSystemLanguage()))
			: std::string(LanguageNativeName(GetActiveLanguage()));

		const ImVec2 textSz = smallFont->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, previewText.c_str());
		const float height = UIMetrics::kTopPillHeight;
		const float padLeft = 12.0f;
		const float iconSize = 18.0f;
		const float iconGap = 8.0f;
		const float arrowReserve = 24.0f;
		const float maxAllowedWidth = (std::max)(110.0f, rightEdgeX - minLeftX);
		const float idealWidth = (std::min)(240.0f, (std::max)(145.0f, padLeft + iconSize + iconGap + textSz.x + arrowReserve));
		const float buttonWidth = (std::min)(idealWidth, maxAllowedWidth);

		ImGui::SetCursorPos(ImVec2(rightEdgeX - buttonWidth, topY));
		const ImVec2 pos = ImGui::GetCursorScreenPos();
		const bool clicked = ImGui::InvisibleButton("##LanguageSelectorBtn", ImVec2(buttonWidth, height));
		const bool hovered = ImGui::IsItemHovered();
		const bool popupOpen = ImGui::IsPopupOpen("##LanguageSelectorPopup");

		ImDrawList *drawList = ImGui::GetWindowDrawList();
		const ImVec4 bgCol = (hovered || popupOpen) ? UIColors::ControlHover : UIColors::SurfaceBg;
		drawList->AddRectFilled(
			pos,
			ImVec2(pos.x + buttonWidth, pos.y + height),
			ImGui::GetColorU32(bgCol),
			height * 0.5f);

		const ImVec2 iconCenter(pos.x + padLeft + iconSize * 0.5f, pos.y + height * 0.5f);
		DrawGlobeIcon(
			drawList,
			iconCenter,
			iconSize,
			ImGui::GetColorU32(popupOpen ? UIColors::Accent : UIColors::TextSecondary));

		const float textX = pos.x + padLeft + iconSize + iconGap;
		const float textMaxW = (std::max)(36.0f, buttonWidth - padLeft - iconSize - iconGap - arrowReserve);
		DrawTruncatedText(
			drawList,
			smallFont,
			fontSize,
			ImVec2(textX, pos.y + (height - textSz.y) * 0.5f),
			ImGui::GetColorU32(UIColors::TextPrimary),
			previewText.c_str(),
			textMaxW);

		// 右侧极简下三角箭头
		const float arrowX = pos.x + buttonWidth - 15.0f;
		const float arrowY = pos.y + height * 0.5f - 2.5f;
		drawList->AddTriangleFilled(
			ImVec2(arrowX - 4.5f, arrowY),
			ImVec2(arrowX + 4.5f, arrowY),
			ImVec2(arrowX, arrowY + 5.5f),
			ImGui::GetColorU32(UIColors::TextSecondary));

		if (clicked)
			ImGui::OpenPopup("##LanguageSelectorPopup");

		struct LangOption
		{
			const char *code;
			std::string label;
		};
		std::vector<LangOption> options;
		options.reserve(1 + static_cast<size_t>(Language::Count));
		options.push_back({ "auto", TrFormat(TextId::LangAutoOption, LanguageNativeName(GetDetectedSystemLanguage())) });
		for (size_t i = 0; i < static_cast<size_t>(Language::Count); ++i)
		{
			const Language lang = static_cast<Language>(i);
			options.push_back({ LanguageCode(lang), LanguageNativeName(lang) });
		}

		ImFont *popupFont = fonts.regular ? fonts.regular : smallFont;
		const float popupFontSize = GetFontLogicalSize(popupFont);
		float maxOptionWidth = 220.0f;
		for (size_t i = 0; i < options.size(); ++i)
		{
			const ImVec2 optSz = popupFont->CalcTextSizeA(popupFontSize, FLT_MAX, 0.0f, options[i].label.c_str());
			maxOptionWidth = (std::max)(maxOptionWidth, optSz.x + 20.0f);
		}
		const float popupPadding = 20.0f;
		const float popupRightLimit = ImGui::GetIO().DisplaySize.x - 16.0f;
		const float popupX = (std::min)(pos.x, popupRightLimit - (maxOptionWidth + popupPadding));

		ImGui::SetNextWindowPos(ImVec2(popupX, pos.y + height + 6.0f), ImGuiSetCond_Always);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 4.0f));
		if (popupFont) ImGui::PushFont(popupFont);
		if (ImGui::BeginPopup("##LanguageSelectorPopup"))
		{
			for (size_t i = 0; i < options.size(); ++i)
			{
				const bool isSelected = (currentPref == options[i].code);
				if (ImGui::Selectable(options[i].label.c_str(), isSelected, 0, ImVec2(maxOptionWidth, 34.0f)))
				{
					if (currentPref != options[i].code)
					{
						CalCtx.languagePreference = options[i].code;
						SetLanguagePreference(options[i].code);
						if (previewMode)
							ApplyPreviewPreset(g_previewPreset);
						else
							SaveProfile(CalCtx);
					}
				}
				if (isSelected)
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndPopup();
		}
		if (popupFont) ImGui::PopFont();
		ImGui::PopStyleVar(2);
	}

	void BuildTopBar(bool previewMode)
	{
		if (DrawNavTab("##TabCalibration", Tr(TextId::TabCalibration), g_activeTab == MainTab::Calibration))
		{
			if (g_activeTab != MainTab::Calibration)
			{
				RestoreEditBackup();
				g_activeTab = MainTab::Calibration;
			}
		}
		ImGui::SameLine(0.0f, 10.0f);
		if (DrawNavTab("##TabAdvanced", Tr(TextId::TabAdvanced), g_activeTab == MainTab::Advanced))
		{
			g_activeTab = MainTab::Advanced;
		}
		ImGui::SameLine(0.0f, 12.0f);
		const float minSelectorLeftX = ImGui::GetCursorPosX();

		// 右侧状态徽标
		const char *badgeText = Tr(TextId::StatusUncalibrated);
		ImVec4 badgeColor = UIColors::TextDisabled;
		if (CalCtx.state == CalibrationState::Begin || CalCtx.state == CalibrationState::Collecting)
		{
			badgeText = Tr(TextId::StatusCalibrating);
			badgeColor = UIColors::Accent;
		}
		else if (CalCtx.validProfile && !CalCtx.enabled)
		{
			badgeText = Tr(TextId::StatusRefHmdMissing);
			badgeColor = UIColors::Danger;
		}
		else if (CalCtx.continuousCalibration && CalCtx.continuousActive)
		{
			badgeText = Tr(TextId::StatusContinuousActive);
			badgeColor = UIColors::Success;
		}
		else if (CalCtx.validProfile)
		{
			badgeText = Tr(TextId::StatusCalibrated);
			badgeColor = UIColors::Success;
		}

		const float badgeWidth = CalcStatusBadgeWidth(badgeText);
		const float badgeX = ImGui::GetWindowContentRegionMax().x - badgeWidth;
		const float topBadgeY = ImGui::GetCursorPosY() + (UIMetrics::kNavTabHeight - UIMetrics::kTopPillHeight) * 0.5f;

		DrawLanguageSelector(previewMode, minSelectorLeftX, badgeX - 12.0f, topBadgeY);

		ImGui::SetCursorPos(ImVec2(badgeX, topBadgeY));
		DrawStatusBadge(badgeText, badgeColor);

		// 极细分割线
		const ImVec2 lineStart = ImGui::GetCursorScreenPos();
		const float contentWidth = ImGui::GetContentRegionAvailWidth();
		ImGui::GetWindowDrawList()->AddLine(
			ImVec2(lineStart.x, lineStart.y + 4.0f),
			ImVec2(lineStart.x + contentWidth, lineStart.y + 4.0f),
			ImGui::GetColorU32(UIColors::Divider),
			1.0f);
		ImGui::Dummy(ImVec2(0.0f, 10.0f));
	}

	void BuildSystemCombos(const VRState &state, float colWidth, float gap)
	{
		if (state.trackingSystems.empty())
			return;

		ResolveTrackingSystemSelection(
			state.trackingSystems,
			MakeRememberedConfig(),
			CalCtx.validProfile,
			g_spaceSelectionState,
			CalCtx.referenceTrackingSystem,
			CalCtx.targetTrackingSystem);

		int currentReferenceSystem = -1;
		std::vector<const char *> referenceSystems;
		for (const auto &str : state.trackingSystems)
		{
			if (str == CalCtx.referenceTrackingSystem)
				currentReferenceSystem = static_cast<int>(referenceSystems.size());
			referenceSystems.push_back(str.c_str());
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

		const float startX = ImGui::GetCursorPosX();

		// 标签行
		DrawSectionCaption(Tr(TextId::RefSpaceCaption));
		ImGui::SameLine(startX + colWidth + gap);
		DrawSectionCaption(Tr(TextId::TargetSpaceCaption));

		// 下拉框行
		ImGui::PushItemWidth(colWidth);
		const char *refPreview = (currentReferenceSystem >= 0 && currentReferenceSystem < static_cast<int>(referenceSystems.size()))
			? referenceSystems[currentReferenceSystem]
			: Tr(TextId::SelectRefSpace);
		if (ImGui::BeginCombo("##ReferenceTrackingSystem", refPreview))
		{
			for (int i = 0; i < static_cast<int>(referenceSystems.size()); ++i)
			{
				const bool isSelected = (i == currentReferenceSystem);
				if (ImGui::Selectable(referenceSystems[i], isSelected))
				{
					if (CalCtx.referenceTrackingSystem != referenceSystems[i])
					{
						CalCtx.referenceTrackingSystem = referenceSystems[i];
						g_spaceSelectionState.manualReferenceSystem = true;
						if (CalCtx.referenceTrackingSystem == CalCtx.targetTrackingSystem)
						{
							CalCtx.targetTrackingSystem.clear();
							g_spaceSelectionState.manualTargetSystem = false;
						}
					}
				}
				if (isSelected)
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}

		ImGui::SameLine(startX + colWidth + gap);
		const char *tgtPreview = (currentTargetSystem >= 0 && currentTargetSystem < static_cast<int>(targetSystems.size()))
			? targetSystems[currentTargetSystem]
			: Tr(TextId::NoSecondTrackingSpace);
		if (ImGui::BeginCombo("##TargetTrackingSystem", tgtPreview))
		{
			for (int i = 0; i < static_cast<int>(targetSystems.size()); ++i)
			{
				const bool isSelected = (i == currentTargetSystem);
				if (ImGui::Selectable(targetSystems[i], isSelected))
				{
					if (CalCtx.targetTrackingSystem != targetSystems[i])
					{
						CalCtx.targetTrackingSystem = targetSystems[i];
						g_spaceSelectionState.manualTargetSystem = true;
					}
				}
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
		const std::vector<SelectableDevice> &selectableDevices,
		DeviceColumnSelectionState &columnState,
		const std::string &system,
		bool rememberLastDevices,
		const std::string &rememberedSystem,
		const std::string &rememberedSerial,
		float width,
		float height,
		bool *outSelectedTrackingValid)
	{
		if (outSelectedTrackingValid)
			*outSelectedTrackingValid = false;

		SyncDeviceColumnSelection(
			selectableDevices,
			system,
			rememberLastDevices,
			rememberedSystem,
			rememberedSerial,
			columnState);

		bool hasAny = false;
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 10.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 8.0f));
		ImGui::BeginChild(childId, ImVec2(width, height), false, ImGuiWindowFlags_AlwaysUseWindowPadding);

		const float rowWidth = (std::max)(120.0f, ImGui::GetContentRegionAvailWidth());
		for (size_t i = 0; i < state.devices.size(); ++i)
		{
			const auto &device = state.devices[i];
			if (device.trackingSystem != system)
				continue;

			hasAny = true;
			if (columnState.selectedId == device.id && outSelectedTrackingValid)
				*outSelectedTrackingValid = device.trackingValid;

			char rowId[48];
			snprintf(rowId, sizeof(rowId), "##dev_%s_%d", childId, device.id);
			if (DrawDeviceRow(
				rowId,
				DeviceIconForDevice(device),
				device.model.c_str(),
				device.serial.c_str(),
				columnState.selectedId == device.id,
				device.trackingValid,
				rowWidth))
			{
				SelectDeviceManually(columnState, device.id, device.serial, system);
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
			ImGui::TextColored(UIColors::TextDisabled, "%s", Tr(TextId::NoDevicesInSpace));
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
		const float colGap = 24.0f;
		const float leftWidth = std::floor((totalWidth - colGap) * 0.58f);
		const float rightWidth = totalWidth - colGap - leftWidth;

		const ImVec2 topOrigin = ImGui::GetCursorPos();
		const ImGuiStyle &style = ImGui::GetStyle();

		// ---------------- 左栏：选择对齐设备 ----------------
		ImGui::BeginGroup();
		if (state.trackingSystems.empty())
		{
			ClearDeviceSelections(g_spaceSelectionState);
			CalCtx.referenceID = static_cast<uint32_t>(-1);
			CalCtx.targetID = static_cast<uint32_t>(-1);

			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24.0f, 24.0f));
			ImGui::BeginChild("NoDevicesCard", ImVec2(leftWidth, totalHeight), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
			if (fonts.heading) ImGui::PushFont(fonts.heading);
			ImGui::TextColored(UIColors::TextPrimary, "%s", Tr(TextId::NoTrackedDevicesTitle));
			if (fonts.heading) ImGui::PopFont();
			ImGui::Dummy(ImVec2(0.0f, 10.0f));
			ImGui::TextWrapped("%s", Tr(TextId::NoTrackedDevicesDesc));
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
			ImGui::Dummy(ImVec2(0.0f, 6.0f));

			const float identifyHeight = 48.0f;
			const float usedAbove = ImGui::GetCursorPosY() - topOrigin.y;
			const float listHeight = (std::max)(180.0f, totalHeight - usedAbove - identifyHeight - style.ItemSpacing.y);

			const std::vector<SelectableDevice> selectableDevices = ToSelectableDevices(state);

			bool refTrackingValid = false;
			bool targetTrackingValid = false;
			BuildDeviceColumnList(
				"RefDeviceList", state, selectableDevices, g_spaceSelectionState.reference,
				CalCtx.referenceTrackingSystem, CalCtx.rememberLastDevices,
				CalCtx.lastReferenceTrackingSystem, CalCtx.lastReferenceDeviceSerial,
				subColW, listHeight, &refTrackingValid);

			ImGui::SameLine(0.0f, subGap);
			BuildDeviceColumnList(
				"TargetDeviceList", state, selectableDevices, g_spaceSelectionState.target,
				CalCtx.targetTrackingSystem, CalCtx.rememberLastDevices,
				CalCtx.lastTargetTrackingSystem, CalCtx.lastTargetDeviceSerial,
				subColW, listHeight, &targetTrackingValid);

			CalCtx.referenceID = static_cast<uint32_t>(g_spaceSelectionState.reference.selectedId);
			CalCtx.targetID = static_cast<uint32_t>(g_spaceSelectionState.target.selectedId);

			const char *refreshLabel = Tr(TextId::BtnRefreshDevices);
			const float refreshTextW = ImGui::CalcTextSize(refreshLabel).x;
			const float refreshWidth = (std::min)(240.0f, (std::max)(175.0f, refreshTextW + 36.0f));
			const float identifyWidth = (std::max)(140.0f, leftWidth - refreshWidth - subGap);

			const bool canIdentify = (g_spaceSelectionState.reference.selectedId != -1 || g_spaceSelectionState.target.selectedId != -1);
			const bool identifying = (g_identifyEndTime > now);
			const char *identifyLabel = identifying ? Tr(TextId::IdentifyingButton) : Tr(TextId::IdentifyButton);
			if (!canIdentify)
			{
				ImGui::PushStyleColor(ImGuiCol_Button, UIColors::ControlBg);
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UIColors::ControlBg);
				ImGui::PushStyleColor(ImGuiCol_Text, UIColors::TextDisabled);
				ImGui::Button(identifyLabel, ImVec2(identifyWidth, identifyHeight));
				ImGui::PopStyleColor(3);
			}
			else if (ImGui::Button(identifyLabel, ImVec2(identifyWidth, identifyHeight)))
			{
				g_identifyEndTime = now + 0.45;
				g_lastHapticPulseTime = -1.0;
			}

			ImGui::SameLine(0.0f, subGap);
			if (ImGui::Button(refreshLabel, ImVec2(refreshWidth, identifyHeight)))
			{
				VRState refreshedState = state;
				if (!previewMode)
				{
					RefreshTrackedDevices();
					refreshedState = LoadLiveVRState();
				}
				const std::vector<SelectableDevice> refreshedSelectable = ToSelectableDevices(refreshedState);
				RefreshDeviceSelections(
					refreshedState.trackingSystems,
					refreshedSelectable,
					MakeRememberedConfig(),
					CalCtx.validProfile,
					g_spaceSelectionState,
					CalCtx.referenceTrackingSystem,
					CalCtx.targetTrackingSystem);
				CalCtx.referenceID = static_cast<uint32_t>(g_spaceSelectionState.reference.selectedId);
				CalCtx.targetID = static_cast<uint32_t>(g_spaceSelectionState.target.selectedId);
			}
		}
		ImGui::EndGroup();

		// ---------------- 右栏：校准方式与执行 ----------------
		ImGui::SetCursorPos(ImVec2(topOrigin.x + leftWidth + colGap, topOrigin.y));
		ImGui::BeginGroup();

		// 1. 核心设置卡（采样速度 + 校准算法 + 连续校准开关）
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 16.0f));
		ImGui::BeginChild(
			"CalibrationConfigPanel",
			ImVec2(rightWidth, 316.0f),
			false,
			ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		const float innerW = ImGui::GetContentRegionAvailWidth();

		DrawSectionCaption(Tr(TextId::SampleSpeedCaption));
		const char *speedLabels[3] = {
			Tr(TextId::SpeedFast),
			Tr(TextId::SpeedSlow),
			Tr(TextId::SpeedVerySlow)
		};
		int speedIdx = static_cast<int>(CalCtx.calibrationSpeed);
		if (DrawSegmentedControl("##SpeedSeg", speedLabels, 3, &speedIdx, innerW, 46.0f))
			CalCtx.calibrationSpeed = static_cast<CalibrationContext::Speed>(speedIdx);

		ImGui::Dummy(ImVec2(0.0f, 4.0f));
		DrawSectionCaption(Tr(TextId::AlgorithmCaption));
		const char *algoLabels[2] = {
			Tr(TextId::AlgoStandard),
			Tr(TextId::AlgoTimeAligned)
		};
		int algoIdx = (CalCtx.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned) ? 1 : 0;
		if (DrawSegmentedControl("##AlgoSeg", algoLabels, 2, &algoIdx, innerW, 46.0f))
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
			"%s", Tr(TextId::ContinuousCalibrationTitle));
		ImGui::SameLine();
		ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - UIMetrics::kToggleSwitchWidth);
		ImGui::SetCursorPosY(switchY - 1.0f);
		if (!CalCtx.validProfile)
			g_continuousModeSelected = false;
		bool contSelected = g_continuousModeSelected;
		if (DrawToggleSwitch("##ContinuousSwitch", &contSelected, !CalCtx.validProfile))
			g_continuousModeSelected = contSelected;

		if (fonts.small) ImGui::PushFont(fonts.small);
		ImVec4 hintColor = UIColors::TextSecondary;
		const char *hintText = Tr(TextId::ContinuousHintDefault);
		if (!CalCtx.validProfile)
		{
			hintColor = UIColors::TextDisabled;
			hintText = Tr(TextId::ContinuousHintNeedProfile);
		}
		else if (g_continuousModeSelected)
		{
			hintColor = UIColors::Accent;
			hintText = Tr(TextId::ContinuousHintSelected);
		}
		ImGui::PushStyleColor(ImGuiCol_Text, hintColor);
		ImGui::TextWrapped("%s", hintText);
		ImGui::PopStyleColor();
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
			? Tr(TextId::BtnCalibrating)
			: (startContinuousMode ? Tr(TextId::BtnStartContinuous) : Tr(TextId::BtnStartCalibration));
		if (DrawPrimaryButton(ctaLabel, rightWidth, 60.0f, !readyToCalibrate))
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
			ImGui::TextColored(UIColors::TextSecondary, "%s", Tr(TextId::ReadyHintSelectDevices));
			if (fonts.small) ImGui::PopFont();
		}

		// 3. 底部质量结果或 3 步极简引导图
		const float remainH = (std::max)(112.0f, topOrigin.y + totalHeight - ImGui::GetCursorPosY() - style.ItemSpacing.y * 0.25f);

		if (CalCtx.hasQualityReport)
		{
			if (CalCtx.lastCalibrationSucceeded)
			{
				ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 16.0f));
				ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 4.0f));
				ImGui::BeginChild(
					"QualitySummaryCard",
					ImVec2(rightWidth, remainH),
					false,
					ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

				DrawSectionCaption(Tr(TextId::LastQualityCaption));
				ImGui::Dummy(ImVec2(0.0f, 6.0f));

				ImGui::Columns(3, "QualityCols", false);
				if (fonts.heading) ImGui::PushFont(fonts.heading);
				ImGui::TextColored(UIColors::Success, "%.3f°", CalCtx.lastQuality.rotationRmsDeg);
				if (fonts.heading) ImGui::PopFont();
				DrawSectionCaption(Tr(TextId::MetricRotationRms));
				ImGui::NextColumn();

				if (fonts.heading) ImGui::PushFont(fonts.heading);
				ImGui::TextColored(UIColors::Success, "%.2f mm", CalCtx.lastQuality.positionRmsMm);
				if (fonts.heading) ImGui::PopFont();
				DrawSectionCaption(Tr(TextId::MetricPositionRms));
				ImGui::NextColumn();

				const int inlierPct = CalCtx.lastQuality.inputCount > 0
					? static_cast<int>(100.0 * CalCtx.lastQuality.inlierCount / CalCtx.lastQuality.inputCount + 0.5)
					: 0;
				if (fonts.heading) ImGui::PushFont(fonts.heading);
				ImGui::TextColored(UIColors::TextPrimary, "%d%%", inlierPct);
				if (fonts.heading) ImGui::PopFont();
				DrawSectionCaption(Tr(TextId::MetricInlierRatio));
				ImGui::Columns(1);

				if (CalCtx.lastQuality.temporalAligned)
				{
					ImGui::Dummy(ImVec2(0.0f, 10.0f));
					if (fonts.small) ImGui::PushFont(fonts.small);
					ImGui::PushStyleColor(ImGuiCol_Text, UIColors::Accent);
					if (CalCtx.lastQuality.estimatedTimeOffsetMs >= 0.0)
					{
						ImGui::TextWrapped(
							"%s",
							TrFormat(TextId::TimeAlignedDelayCorrected, CalCtx.lastQuality.estimatedTimeOffsetMs).c_str());
					}
					else
					{
						ImGui::TextWrapped(
							"%s",
							TrFormat(TextId::TimeAlignedLeadCorrected, std::abs(CalCtx.lastQuality.estimatedTimeOffsetMs)).c_str());
					}
					ImGui::PopStyleColor();
					if (fonts.small) ImGui::PopFont();
				}

				ImGui::EndChild();
				ImGui::PopStyleVar(2);
			}
			else if (!CalCtx.lastFailureReason.empty())
			{
				ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 16.0f));
				ImGui::BeginChild("FailureSummaryCard", ImVec2(rightWidth, remainH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
				DrawSectionCaption(Tr(TextId::LastFailureCaption));
				ImGui::Dummy(ImVec2(0.0f, 6.0f));
				ImGui::PushStyleColor(ImGuiCol_Text, UIColors::Danger);
				ImGui::TextWrapped("%s", CalCtx.lastFailureReason.c_str());
				ImGui::PopStyleColor();
				ImGui::EndChild();
				ImGui::PopStyleVar();
			}
		}
		else
		{
			DrawThreeStepGuide(rightWidth, (std::min)(remainH, 168.0f));
		}

		ImGui::EndGroup();
	}

	void BuildAdvancedTab(double now, bool previewMode)
	{
		UIFonts &fonts = GetUIFonts();
		const float totalWidth = ImGui::GetContentRegionAvailWidth();
		const float totalHeight = ImGui::GetContentRegionAvail().y;
		const float colGap = 24.0f;
		const float colWidth = (totalWidth - colGap) * 0.5f;
		const ImVec2 topOrigin = ImGui::GetCursorPos();
		const ImGuiStyle &style = ImGui::GetStyle();

		// ---------------- 左栏：6DoF 手动微调 ----------------
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 18.0f));
		ImGui::BeginChild("ManualEditCard", ImVec2(colWidth, totalHeight), false, ImGuiWindowFlags_AlwaysUseWindowPadding);

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%s", Tr(TextId::ManualEditTitle));
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::ManualEditSubtitle));
		ImGui::Dummy(ImVec2(0.0f, 10.0f));

		if (!CalCtx.validProfile)
		{
			ImGui::TextColored(UIColors::TextDisabled, "%s", Tr(TextId::ManualEditNeedProfile));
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

			DrawSectionCaption(Tr(TextId::YawLabelDeg));
			ImGui::SameLine(fieldStartX + fieldW + fieldGap);
			DrawSectionCaption(Tr(TextId::PitchLabelDeg));
			ImGui::SameLine(fieldStartX + (fieldW + fieldGap) * 2.0f);
			DrawSectionCaption(Tr(TextId::RollLabelDeg));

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
				ImGui::TextColored(UIColors::Warning, "%s", Tr(TextId::GimbalLockWarning));
				if (fonts.small) ImGui::PopFont();
			}

			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			DrawSectionCaption(Tr(TextId::OffsetXLabel));
			ImGui::SameLine(fieldStartX + fieldW + fieldGap);
			DrawSectionCaption(Tr(TextId::OffsetYLabel));
			ImGui::SameLine(fieldStartX + (fieldW + fieldGap) * 2.0f);
			DrawSectionCaption(Tr(TextId::OffsetZLabel));

			ImGui::InputDouble("##X", &CalCtx.calibratedTranslation(0), 0.0, 0.0, "%.6f");
			ImGui::SameLine(fieldStartX + fieldW + fieldGap);
			ImGui::InputDouble("##Y", &CalCtx.calibratedTranslation(1), 0.0, 0.0, "%.6f");
			ImGui::SameLine(fieldStartX + (fieldW + fieldGap) * 2.0f);
			ImGui::InputDouble("##Z", &CalCtx.calibratedTranslation(2), 0.0, 0.0, "%.6f");

			if ((CalCtx.calibratedTranslation - prevTranslation).squaredNorm() > 0.0)
				BeginEditBackupIfNeeded();

			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			DrawSectionCaption(Tr(TextId::ScaleLabel));
			ImGui::InputDouble("##Scale", &CalCtx.calibratedScale, 0.0, 0.0, "%.6f");
			if (CalCtx.calibratedScale < 0.01)
				CalCtx.calibratedScale = 0.01;
			if (std::abs(CalCtx.calibratedScale - prevScale) > 0.0)
				BeginEditBackupIfNeeded();
			ImGui::PopItemWidth();

			ImGui::Dummy(ImVec2(0.0f, 16.0f));
			const float btnW = (innerW - 12.0f) * 0.5f;
			if (DrawPrimaryButton(Tr(TextId::BtnSaveChanges), btnW, 52.0f, false))
			{
				g_hasEditBackup = false;
				CalCtx.state = CalibrationState::None;
				if (!previewMode)
					SaveProfile(CalCtx);
			}
			ImGui::SameLine(0.0f, 12.0f);
			if (ImGui::Button(Tr(TextId::BtnRevert), ImVec2(btnW, 52.0f)))
				RestoreEditBackup();
		}

		ImGui::EndChild();
		ImGui::PopStyleVar();

		// ---------------- 右栏：房间边界与配置维护 ----------------
		ImGui::SetCursorPos(ImVec2(topOrigin.x + colWidth + colGap, topOrigin.y));
		ImGui::BeginGroup();

		const float upperH = std::floor(totalHeight * 0.45f);
		const float lowerH = (std::max)(140.0f, totalHeight - upperH - style.ItemSpacing.y);

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 18.0f));
		ImGui::BeginChild("ChaperoneCard", ImVec2(colWidth, upperH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
		const float chaperoneInnerW = ImGui::GetContentRegionAvailWidth();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%s", Tr(TextId::ChaperoneTitle));
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::ChaperoneSubtitle));
		ImGui::Dummy(ImVec2(0.0f, 8.0f));

		if (ImGui::Button(Tr(TextId::BtnCopyChaperone), ImVec2(chaperoneInnerW, 48.0f)))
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
			if (ImGui::Button(Tr(TextId::BtnPasteChaperone), ImVec2(chaperoneInnerW, 48.0f)))
			{
				if (!previewMode)
					ApplyChaperoneBounds();
			}

			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			const float toggleY = ImGui::GetCursorPosY();
			ImGui::Text("%s", Tr(TextId::AutoApplyChaperone));
			ImGui::SameLine();
			ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - UIMetrics::kToggleSwitchWidth);
			ImGui::SetCursorPosY(toggleY - 1.0f);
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
			ImGui::TextColored(UIColors::TextDisabled, "%s", Tr(TextId::NoSavedChaperone));
			if (fonts.small) ImGui::PopFont();
		}

		ImGui::EndChild();
		ImGui::PopStyleVar();

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 18.0f));
		ImGui::BeginChild("MaintenanceCard", ImVec2(colWidth, lowerH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
		const float maintInnerW = ImGui::GetContentRegionAvailWidth();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%s", Tr(TextId::MaintenanceTitle));
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::MaintenanceSubtitle));
		ImGui::Dummy(ImVec2(0.0f, 10.0f));

		const float rememberSwitchY = ImGui::GetCursorPosY();
		ImFont *regularFont = fonts.regular ? fonts.regular : ImGui::GetFont();
		const float regularLogicalSize = GetFontLogicalSize(regularFont);
		const float rememberLabelMaxW = (std::max)(100.0f, maintInnerW - UIMetrics::kToggleSwitchWidth - 12.0f);
		DrawTruncatedText(
			ImGui::GetWindowDrawList(),
			regularFont,
			regularLogicalSize,
			ImGui::GetCursorScreenPos(),
			ImGui::GetColorU32(UIColors::TextPrimary),
			Tr(TextId::RememberLastDevicesTitle),
			rememberLabelMaxW);
		ImGui::Dummy(ImVec2(rememberLabelMaxW, regularLogicalSize));
		ImGui::SameLine();
		ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - UIMetrics::kToggleSwitchWidth);
		ImGui::SetCursorPosY(rememberSwitchY - 1.0f);
		if (DrawToggleSwitch("##RememberLastDevices", &CalCtx.rememberLastDevices))
		{
			if (!previewMode)
				SaveProfile(CalCtx);
		}

		if (fonts.small) ImGui::PushFont(fonts.small);
		ImGui::PushStyleColor(ImGuiCol_Text, UIColors::TextSecondary);
		ImGui::TextWrapped("%s", Tr(TextId::RememberLastDevicesHint));
		ImGui::PopStyleColor();
		if (fonts.small) ImGui::PopFont();

		ImGui::Dummy(ImVec2(0.0f, 8.0f));
		const ImVec2 maintDivStart = ImGui::GetCursorScreenPos();
		ImGui::GetWindowDrawList()->AddLine(
			maintDivStart,
			ImVec2(maintDivStart.x + maintInnerW, maintDivStart.y),
			ImGui::GetColorU32(UIColors::Divider),
			1.0f);
		ImGui::Dummy(ImVec2(0.0f, 10.0f));

		if (g_clearConfirmDeadline > 0.0 && now > g_clearConfirmDeadline)
			g_clearConfirmDeadline = -1.0;

		const bool confirmingClear = (g_clearConfirmDeadline > now);
		if (!CalCtx.validProfile)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, UIColors::ControlBg);
			ImGui::PushStyleColor(ImGuiCol_Text, UIColors::TextDisabled);
			ImGui::Button(Tr(TextId::BtnClearCalibration), ImVec2(maintInnerW, 50.0f));
			ImGui::PopStyleColor(3);
		}
		else if (confirmingClear)
		{
			ImGui::PushStyleColor(ImGuiCol_Button, UIColors::Danger);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 1.0f));
			if (ImGui::Button(Tr(TextId::BtnConfirmClear), ImVec2(maintInnerW, 50.0f)))
			{
				g_clearConfirmDeadline = -1.0;
				g_hasEditBackup = false;
				g_continuousModeSelected = false;
				g_spaceSelectionState.Reset();
				CalCtx.Clear();
				if (!previewMode)
					SaveProfile(CalCtx);
			}
			ImGui::PopStyleColor(3);
		}
		else
		{
			ImGui::PushStyleColor(ImGuiCol_Text, UIColors::Danger);
			if (ImGui::Button(Tr(TextId::BtnClearCalibration), ImVec2(maintInnerW, 50.0f)))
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
		ImGui::TextColored(UIColors::TextSecondary, "%s", Tr(TextId::PreviewStateLabel));
		struct PresetItem { PreviewPreset preset; const char *label; bool isModal; };
		const PresetItem items[] = {
			{ PreviewPreset::Uncalibrated, Tr(TextId::PreviewUncalibrated), false },
			{ PreviewPreset::Calibrated, Tr(TextId::PreviewCalibrated), false },
			{ PreviewPreset::CalibratingGood, Tr(TextId::PreviewCalibratingGood), true },
			{ PreviewPreset::CalibratingTooFast, Tr(TextId::PreviewCalibratingTooFast), true },
			{ PreviewPreset::CalibratingNeedAngles, Tr(TextId::PreviewCalibratingNeedAngles), true },
			{ PreviewPreset::CalibratingTrackingLost, Tr(TextId::PreviewCalibratingTrackingLost), true },
			{ PreviewPreset::CalibratedModal, Tr(TextId::PreviewCalibratedModal), true },
			{ PreviewPreset::ContinuousRunning, Tr(TextId::PreviewContinuousRunning), false },
			{ PreviewPreset::ContinuousWarning, Tr(TextId::PreviewContinuousWarning), false },
		};
		for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); ++i)
		{
			ImGui::SameLine(0.0f, 8.0f);
			const bool active = (g_previewPreset == items[i].preset);
			if (active)
				ImGui::PushStyleColor(ImGuiCol_Button, UIColors::Accent);
			if (ImGui::Button(items[i].label, ImVec2(0.0f, 28.0f)))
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

		const float margin = 16.0f;
		ImGui::SetNextWindowPos(ImVec2(margin, margin), ImGuiSetCond_Always);
		ImGui::SetNextWindowSize(
			ImVec2(io.DisplaySize.x - margin * 2.0f, io.DisplaySize.y - margin * 2.0f),
			ImGuiSetCond_Always);

		ImGui::PushStyleColor(ImGuiCol_PopupBg, UIColors::CanvasBg);
		const bool popupOpened = ImGui::BeginPopupModal(kCalibrationModalId, nullptr, kBareWindowFlags);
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
			? Tr(TextId::AlgoTimeAligned)
			: Tr(TextId::AlgoStandard);
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		if (isRunning)
			ImGui::Text("%s", TrFormat(TextId::ModalCalibratingTitle, algoText).c_str());
		else if (CalCtx.lastCalibrationSucceeded)
			ImGui::TextColored(UIColors::Success, "%s", TrFormat(TextId::ModalCompletedTitle, algoText).c_str());
		else
			ImGui::TextColored(UIColors::Danger, "%s", TrFormat(TextId::ModalIncompleteTitle, algoText).c_str());
		if (fonts.heading) ImGui::PopFont();

		// 右侧实时连接指示与计时（按文本长度自适应）
		char rightInfo[64] = "";
		if (isRunning)
			snprintf(rightInfo, sizeof(rightInfo), "%.1fs / %.0fs", t.elapsedSeconds, t.maxDurationSeconds);

		const float rightEdge = ImGui::GetWindowContentRegionMax().x;
		ImFont *smallFont = fonts.small ? fonts.small : ImGui::GetFont();
		const float smallSize = GetFontLogicalSize(smallFont);
		const char *refTag = Tr(TextId::TagReference);
		const char *tgtTag = Tr(TextId::TagTarget);
		const float refTagW = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, refTag).x;
		const float tgtTagW = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, tgtTag).x;
		const float timeW = (rightInfo[0] != '\0') ? smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, rightInfo).x + 18.0f : 0.0f;
		const float statusClusterW = 16.0f + refTagW + 16.0f + 16.0f + tgtTagW + timeW;

		ImGui::SameLine();
		ImGui::SetCursorPosX((std::max)(ImGui::GetCursorPosX(), rightEdge - statusClusterW));
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6.0f);

		if (fonts.small) ImGui::PushFont(fonts.small);
		ImDrawList *headerDrawList = ImGui::GetWindowDrawList();
		const ImVec2 refPos = ImGui::GetCursorScreenPos();
		headerDrawList->AddCircleFilled(
			ImVec2(refPos.x + 5.5f, refPos.y + smallSize * 0.52f),
			5.5f,
			ImGui::GetColorU32(t.referenceTracking ? UIColors::Success : UIColors::Danger),
			14);
		ImGui::Dummy(ImVec2(14.0f, smallSize));
		ImGui::SameLine(0.0f, 3.0f);
		ImGui::TextColored(t.referenceTracking ? UIColors::TextPrimary : UIColors::Danger, "%s", refTag);

		ImGui::SameLine(0.0f, 16.0f);
		const ImVec2 tgtPos = ImGui::GetCursorScreenPos();
		headerDrawList->AddCircleFilled(
			ImVec2(tgtPos.x + 5.5f, tgtPos.y + smallSize * 0.52f),
			5.5f,
			ImGui::GetColorU32(t.targetTracking ? UIColors::Success : UIColors::Danger),
			14);
		ImGui::Dummy(ImVec2(14.0f, smallSize));
		ImGui::SameLine(0.0f, 3.0f);
		ImGui::TextColored(t.targetTracking ? UIColors::TextPrimary : UIColors::Danger, "%s", tgtTag);
		if (rightInfo[0] != '\0')
		{
			ImGui::SameLine(0.0f, 18.0f);
			ImGui::TextColored(UIColors::TextSecondary, "%s", rightInfo);
		}
		if (fonts.small) ImGui::PopFont();

		ImGui::Dummy(ImVec2(0.0f, 6.0f));

		// 2. 主体双栏区
		const bool showSwitcher = previewMode && g_previewShowSwitcher;
		const float contentW = ImGui::GetContentRegionAvailWidth();
		const float buttonHeight = 54.0f;
		const float previewRowReserve = showSwitcher ? 38.0f : 0.0f;
		const float logReserve = 48.0f;
		const float bodyH = (std::max)(300.0f, ImGui::GetContentRegionAvail().y - buttonHeight - logReserve - previewRowReserve - 20.0f);
		const float colGap = 24.0f;
		const float leftW = std::floor((contentW - colGap) * 0.54f);
		const float rightW = contentW - colGap - leftW;
		const ImVec2 bodyOrigin = ImGui::GetCursorPos();

		// 左栏：8 字动态矢量引导图 + 下方主操作口令横幅
		ImGui::BeginGroup();
		const float bannerH = 104.0f;
		const float diagramH = (std::max)(180.0f, bodyH - bannerH - style.ItemSpacing.y);
		DrawFigureEightGuide(t, now, leftW, diagramH);

		const ImVec4 accent = GuidanceAccentColor(t.guidance);
		const ImVec2 bannerPos = ImGui::GetCursorScreenPos();
		ImDrawList *drawList = ImGui::GetWindowDrawList();
		drawList->AddRectFilled(
			bannerPos,
			ImVec2(bannerPos.x + leftW, bannerPos.y + bannerH),
			ImGui::GetColorU32(UIColors::SurfaceBg),
			8.0f);
		drawList->AddRectFilled(
			bannerPos,
			ImVec2(bannerPos.x + 6.0f, bannerPos.y + bannerH),
			ImGui::GetColorU32(accent),
			2.5f);

		const char *title = t.guidanceTitle.empty() ? Tr(TextId::DefaultGuidanceTitle) : t.guidanceTitle.c_str();
		const char *detail = t.guidanceDetail.empty() ? Tr(TextId::DefaultGuidanceDetail) : t.guidanceDetail.c_str();
		ImFont *headingFont = fonts.heading ? fonts.heading : ImGui::GetFont();
		DrawTruncatedText(
			drawList,
			headingFont,
			GetFontLogicalSize(headingFont),
			ImVec2(bannerPos.x + 18.0f, bannerPos.y + 12.0f),
			ImGui::GetColorU32(accent),
			title,
			leftW - 32.0f);

		ImGui::SetCursorScreenPos(ImVec2(bannerPos.x + 18.0f, bannerPos.y + 48.0f));
		if (fonts.small) ImGui::PushFont(fonts.small);
		ImGui::PushTextWrapPos(bannerPos.x + leftW - 18.0f);
		ImGui::TextColored(ImVec4(0.886f, 0.910f, 0.941f, 1.0f), "%s", detail);
		ImGui::PopTextWrapPos();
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
			ImFont *metricFont = fonts.metric ? fonts.metric : (fonts.heading ? fonts.heading : ImGui::GetFont());

			// 仪表 1：有效样本
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 14.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 5.0f));
			ImGui::BeginChild(
				"SampleMeter",
				ImVec2(rightW, cardH),
				false,
				ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			const float w1 = ImGui::GetContentRegionAvailWidth();
			const float sampleFrac = t.targetSamples > 0
				? (std::max)(0.0f, (std::min)(1.0f, static_cast<float>(t.collectedSamples) / static_cast<float>(t.targetSamples)))
				: 0.0f;
			DrawSectionCaption(Tr(TextId::ValidSamplesCaption));
			ImGui::Dummy(ImVec2(0.0f, 2.0f));
			if (metricFont) ImGui::PushFont(metricFont);
			ImGui::TextColored(UIColors::TextPrimary, "%d / %d", t.collectedSamples, t.targetSamples);
			if (metricFont) ImGui::PopFont();
			char pctBuf[24];
			snprintf(pctBuf, sizeof(pctBuf), "%d%%", static_cast<int>(sampleFrac * 100.0f + 0.5f));
			ImGui::SameLine();
			if (metricFont) ImGui::PushFont(metricFont);
			const float pctW = ImGui::CalcTextSize(pctBuf).x;
			ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - pctW);
			ImGui::TextColored(accent, "%s", pctBuf);
			if (metricFont) ImGui::PopFont();
			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			DrawFlatProgressBar(sampleFrac, w1, 14.0f, accent);
			ImGui::EndChild();
			ImGui::PopStyleVar(2);

			// 仪表 2：转动速度区间尺
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 14.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 5.0f));
			ImGui::BeginChild(
				"SpeedMeter",
				ImVec2(rightW, cardH),
				false,
				ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			const float w2 = ImGui::GetContentRegionAvailWidth();
			DrawSectionCaption(Tr(TextId::LiveAngularSpeedCaption));
			ImGui::SameLine();
			char spdBuf[48];
			if (t.speedState == CalibrationSpeedState::Idle)
				snprintf(spdBuf, sizeof(spdBuf), "%s", SpeedStateLabel(t.speedState));
			else
				snprintf(spdBuf, sizeof(spdBuf), "%s · %.0f °/s", SpeedStateLabel(t.speedState), t.angularSpeedDegPerSec);
			if (fonts.regular) ImGui::PushFont(fonts.regular);
			const float spdW = ImGui::CalcTextSize(spdBuf).x;
			ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - spdW);
			ImGui::TextColored(SpeedAccentColor(t.speedState), "%s", spdBuf);
			if (fonts.regular) ImGui::PopFont();
			ImGui::Dummy(ImVec2(0.0f, 8.0f));
			DrawSpeedGauge(t.angularSpeedDegPerSec, t.speedState, w2);
			ImGui::EndChild();
			ImGui::PopStyleVar(2);

			// 仪表 3：姿态方向覆盖
			const float lastCardH = (std::max)(96.0f, bodyH - cardH * 2.0f - style.ItemSpacing.y * 2.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 14.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 5.0f));
			ImGui::BeginChild(
				"CoverageMeter",
				ImVec2(rightW, lastCardH),
				false,
				ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			const float w3 = ImGui::GetContentRegionAvailWidth();
			DrawSectionCaption(Tr(TextId::OrientationCoverageCaption));
			ImGui::Dummy(ImVec2(0.0f, 2.0f));
			std::string covText;
			ImVec4 covColor = UIColors::TextSecondary;
			float covFrac = static_cast<float>(t.coverageProgress);
			if (t.collectedSamples < 3)
			{
				covText = Tr(TextId::CoveragePending);
				covFrac = 0.0f;
			}
			else if (t.coverageSufficient)
			{
				covText = Tr(TextId::CoverageSufficient);
				covColor = UIColors::Success;
				covFrac = 1.0f;
			}
			else
			{
				covText = TrFormat(TextId::CoverageProgressFmt, t.coverageProgress * 100.0);
				covColor = UIColors::Warning;
			}
			if (fonts.heading) ImGui::PushFont(fonts.heading);
			ImGui::TextColored(covColor, "%s", covText.c_str());
			if (fonts.heading) ImGui::PopFont();
			ImGui::Dummy(ImVec2(0.0f, 6.0f));
			DrawFlatProgressBar(covFrac, w3, 14.0f, covColor);
			ImGui::EndChild();
			ImGui::PopStyleVar(2);
		}
		else if (CalCtx.lastCalibrationSucceeded)
		{
			ImFont *metricFont = fonts.metric ? fonts.metric : fonts.heading;
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 20.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 4.0f));
			ImGui::BeginChild(
				"ResultCard",
				ImVec2(rightW, bodyH),
				false,
				ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			DrawSectionCaption(Tr(TextId::CalibrationResultsCaption));
			ImGui::Dummy(ImVec2(0.0f, 14.0f));

			ImGui::Columns(2, "ModalResultCols", false);
			if (metricFont) ImGui::PushFont(metricFont);
			ImGui::TextColored(UIColors::Success, "%.3f°", CalCtx.lastQuality.rotationRmsDeg);
			if (metricFont) ImGui::PopFont();
			DrawSectionCaption(Tr(TextId::MetricRotationRms));
			ImGui::NextColumn();

			if (metricFont) ImGui::PushFont(metricFont);
			ImGui::TextColored(UIColors::Success, "%.2f mm", CalCtx.lastQuality.positionRmsMm);
			if (metricFont) ImGui::PopFont();
			DrawSectionCaption(Tr(TextId::MetricPositionRms));
			ImGui::Columns(1);

			ImGui::Dummy(ImVec2(0.0f, 22.0f));
			ImGui::Columns(2, "ModalResultCols2", false);
			if (metricFont) ImGui::PushFont(metricFont);
			ImGui::Text("%d / %d", CalCtx.lastQuality.inlierCount, CalCtx.lastQuality.inputCount);
			if (metricFont) ImGui::PopFont();
			DrawSectionCaption(Tr(TextId::ValidInliersCaption));
			ImGui::NextColumn();

			if (CalCtx.lastQuality.temporalAligned)
			{
				if (metricFont) ImGui::PushFont(metricFont);
				ImGui::TextColored(UIColors::Accent, "%+.1f ms", CalCtx.lastQuality.estimatedTimeOffsetMs);
				if (metricFont) ImGui::PopFont();
				DrawSectionCaption(Tr(TextId::TemporalOffsetCaption));
			}
			ImGui::Columns(1);

			ImGui::EndChild();
			ImGui::PopStyleVar(2);
		}
		else
		{
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22.0f, 20.0f));
			ImGui::BeginChild("FailedCard", ImVec2(rightW, bodyH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);
			DrawSectionCaption(Tr(TextId::CalibrationFailedCaption));
			ImGui::Dummy(ImVec2(0.0f, 10.0f));
			ImGui::PushStyleColor(ImGuiCol_Text, UIColors::Danger);
			ImGui::TextWrapped(
				"%s",
				CalCtx.lastFailureReason.empty() ? Tr(TextId::CalibrationFailedFallback) : CalCtx.lastFailureReason.c_str());
			ImGui::PopStyleColor();
			ImGui::EndChild();
			ImGui::PopStyleVar();
		}
		ImGui::EndGroup();

		// 3. 折叠详细日志（默认折叠，使用稳定 ID）
		ImGui::SetCursorPos(ImVec2(bodyOrigin.x, bodyOrigin.y + bodyH + style.ItemSpacing.y));
		char detailHeader[128];
		snprintf(detailHeader, sizeof(detailHeader), "%s###CalibrationDetailLog", Tr(TextId::DetailLog));
		if (ImGui::CollapsingHeader(detailHeader))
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
		const float bottomY = ImGui::GetWindowHeight() - style.WindowPadding.y - buttonHeight - (showSwitcher ? 38.0f : 0.0f);
		if (bottomY > ImGui::GetCursorPosY())
			ImGui::SetCursorPosY(bottomY);

		const float availBtnW = (std::max)(120.0f, ImGui::GetContentRegionAvailWidth());
		if (isRunning)
		{
			if (ImGui::Button(Tr(TextId::BtnCancelCalibration), ImVec2(availBtnW, buttonHeight)))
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
			if (DrawPrimaryButton(Tr(TextId::BtnRetryCalibration), halfW, buttonHeight, false))
			{
				if (previewMode)
					ApplyPreviewPreset(PreviewPreset::CalibratingGood);
				else
					StartCalibration();
			}
			ImGui::SameLine();
			if (ImGui::Button(Tr(TextId::BtnClose), ImVec2(halfW, buttonHeight)))
			{
				if (previewMode)
					ApplyPreviewPreset(PreviewPreset::Uncalibrated);
				ImGui::CloseCurrentPopup();
			}
		}
		else
		{
			if (DrawPrimaryButton(Tr(TextId::BtnDone), availBtnW, buttonHeight, false))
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
		const float footerY = ImGui::GetWindowHeight() - (showSwitcher ? 76.0f : 38.0f);
		ImGui::SetCursorPos(ImVec2(20.0f, footerY));

		ImFont *smallFont = fonts.small ? fonts.small : ImGui::GetFont();
		const float smallSize = GetFontLogicalSize(smallFont);
		const char *creditText = "Space Calibrator Next v" SPACECAL_VERSION_STRING "  |  Author: HK560  |  Fork of pushrax/OpenVR-SpaceCalibrator";

		const char *rightHint = nullptr;
		ImVec4 rightColor = UIColors::TextDisabled;
		if (runningInOverlay)
		{
			rightHint = Tr(TextId::FooterOverlayHint);
		}
		else if (showSwitcher)
		{
			rightHint = Tr(TextId::FooterPreviewHint);
			rightColor = UIColors::Accent;
		}

		const float rightHintW = rightHint ? smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, rightHint).x : 0.0f;
		const float availW = ImGui::GetContentRegionAvailWidth();
		const float leftMaxW = rightHint ? (std::max)(120.0f, availW - rightHintW - 16.0f) : availW;

		DrawTruncatedText(
			ImGui::GetWindowDrawList(),
			smallFont,
			smallSize,
			ImGui::GetCursorScreenPos(),
			ImGui::GetColorU32(UIColors::TextDisabled),
			creditText,
			leftMaxW);

		if (rightHint)
		{
			if (fonts.small) ImGui::PushFont(fonts.small);
			ImGui::SetCursorPos(ImVec2(ImGui::GetWindowContentRegionMax().x - rightHintW, footerY));
			ImGui::TextColored(rightColor, "%s", rightHint);
			if (fonts.small) ImGui::PopFont();
		}
	}

	// 独立全画布“持续校准监控”界面：显示滑窗采样、增量/残差、当前变换、实时日志与底部退出按钮
	void BuildContinuousCalibrationView(bool runningInOverlay, bool previewMode)
	{
		UIFonts &fonts = GetUIFonts();
		const ImGuiStyle &style = ImGui::GetStyle();
		const ContinuousLiveTelemetry &ct = CalCtx.continuousTelemetry;
		const bool showSwitcher = previewMode && g_previewShowSwitcher;

		// 1. 顶部标题与追踪连接状态
		const int totalSec = ct.uptimeSeconds > 0.0 ? static_cast<int>(ct.uptimeSeconds) : 0;
		const std::string uptimeStr = TrFormat(TextId::UptimeFmt, totalSec / 60, totalSec % 60);

		ImFont *smallFont = fonts.small ? fonts.small : ImGui::GetFont();
		const float smallSize = GetFontLogicalSize(smallFont);
		const char *refTag = Tr(TextId::TagReference);
		const char *tgtTag = Tr(TextId::TagTarget);
		const float refTagW = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, refTag).x;
		const float tgtTagW = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, tgtTag).x;
		const float uptimeW = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, uptimeStr.c_str()).x;
		const float rightEdge = ImGui::GetWindowContentRegionMax().x;
		const float clusterW = 16.0f + refTagW + 16.0f + 16.0f + tgtTagW + 18.0f + uptimeW;

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%s", Tr(TextId::ContinuousViewTitle));
		if (fonts.heading) ImGui::PopFont();
		ImGui::SameLine(0.0f, 12.0f);
		ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 7.0f);

		const float subtitleMaxW = (std::max)(80.0f, rightEdge - clusterW - ImGui::GetCursorPosX() - 16.0f);
		const ImVec2 subtitlePos = ImGui::GetCursorScreenPos();
		ImGui::Dummy(ImVec2(subtitleMaxW, smallSize));
		DrawTruncatedText(
			ImGui::GetWindowDrawList(),
			smallFont,
			smallSize,
			subtitlePos,
			ImGui::GetColorU32(UIColors::TextSecondary),
			Tr(TextId::ContinuousViewSubtitle),
			subtitleMaxW);

		ImGui::SameLine();
		ImGui::SetCursorPosX((std::max)(ImGui::GetCursorPosX(), rightEdge - clusterW));

		if (fonts.small) ImGui::PushFont(fonts.small);
		ImDrawList *topDraw = ImGui::GetWindowDrawList();
		const ImVec2 refDotPos = ImGui::GetCursorScreenPos();
		topDraw->AddCircleFilled(
			ImVec2(refDotPos.x + 5.5f, refDotPos.y + smallSize * 0.52f),
			5.5f,
			ImGui::GetColorU32(ct.referenceTracking ? UIColors::Success : UIColors::Danger),
			14);
		ImGui::Dummy(ImVec2(14.0f, smallSize));
		ImGui::SameLine(0.0f, 3.0f);
		ImGui::TextColored(ct.referenceTracking ? UIColors::TextPrimary : UIColors::Danger, "%s", refTag);

		ImGui::SameLine(0.0f, 16.0f);
		const ImVec2 tgtDotPos = ImGui::GetCursorScreenPos();
		topDraw->AddCircleFilled(
			ImVec2(tgtDotPos.x + 5.5f, tgtDotPos.y + smallSize * 0.52f),
			5.5f,
			ImGui::GetColorU32(ct.targetTracking ? UIColors::Success : UIColors::Danger),
			14);
		ImGui::Dummy(ImVec2(14.0f, smallSize));
		ImGui::SameLine(0.0f, 3.0f);
		ImGui::TextColored(ct.targetTracking ? UIColors::TextPrimary : UIColors::Danger, "%s", tgtTag);

		ImGui::SameLine(0.0f, 18.0f);
		ImGui::TextColored(UIColors::TextSecondary, "%s", uptimeStr.c_str());
		if (fonts.small) ImGui::PopFont();

		// 2. 状态横幅（带左侧语义色条 + 绑定设备信息）
		const float contentW = ImGui::GetContentRegionAvailWidth();
		const float bannerH = 56.0f;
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
			8.0f);
		drawList->AddRectFilled(
			bannerPos,
			ImVec2(bannerPos.x + 6.0f, bannerPos.y + bannerH),
			ImGui::GetColorU32(statusColor),
			2.5f);

		const std::string bindingStr = TrFormat(
			TextId::BindingBannerFmt,
			CalCtx.referenceTrackingSystem.empty() ? "-" : CalCtx.referenceTrackingSystem.c_str(),
			CalCtx.continuousReferenceSerial.empty() ? "-" : CalCtx.continuousReferenceSerial.c_str(),
			CalCtx.targetTrackingSystem.empty() ? "-" : CalCtx.targetTrackingSystem.c_str(),
			CalCtx.continuousTargetSerial.empty() ? "-" : CalCtx.continuousTargetSerial.c_str());
		const ImVec2 bindSz = smallFont->CalcTextSizeA(smallSize, FLT_MAX, 0.0f, bindingStr.c_str());
		const float bindMaxW = (std::min)(bindSz.x, contentW * 0.48f);
		const float bindStartX = bannerPos.x + contentW - 18.0f - bindMaxW;
		DrawTruncatedText(
			drawList,
			smallFont,
			smallSize,
			ImVec2(bindStartX, bannerPos.y + (bannerH - smallSize) * 0.5f),
			ImGui::GetColorU32(UIColors::TextSecondary),
			bindingStr.c_str(),
			bindMaxW);

		const char *statusText = CalCtx.continuousStatusMessage.empty()
			? Tr(TextId::ContinuousWaitingStatus)
			: CalCtx.continuousStatusMessage.c_str();
		ImFont *regularFont = fonts.regular ? fonts.regular : ImGui::GetFont();
		const float regularSize = GetFontLogicalSize(regularFont);
		const float statusMaxW = (std::max)(100.0f, bindStartX - (bannerPos.x + 18.0f) - 16.0f);
		DrawTruncatedText(
			drawList,
			regularFont,
			regularSize,
			ImVec2(bannerPos.x + 18.0f, bannerPos.y + (bannerH - regularSize) * 0.5f),
			ImGui::GetColorU32(statusColor),
			statusText,
			statusMaxW);

		// 3. 主体左右双栏（左：实时数据面板，右：实时日志面板）
		const float exitBtnH = 52.0f;
		const float footerReserve = showSwitcher ? 80.0f : 44.0f;
		const float bodyH = (std::max)(360.0f, ImGui::GetContentRegionAvail().y - exitBtnH - footerReserve - style.ItemSpacing.y * 2.0f);
		const float colGap = 20.0f;
		const float leftW = std::floor((contentW - colGap) * 0.53f);
		const float rightW = contentW - colGap - leftW;
		const ImVec2 bodyOrigin = ImGui::GetCursorPos();

		ImGui::PushStyleColor(ImGuiCol_ChildBg, UIColors::SurfaceBg);

		// ---------------- 左栏：4 个紧凑数据卡片 ----------------
		const ImGuiWindowFlags staticCardFlags =
			ImGuiWindowFlags_AlwaysUseWindowPadding |
			ImGuiWindowFlags_NoScrollbar |
			ImGuiWindowFlags_NoScrollWithMouse;
		ImGui::BeginGroup();
		const float card1H = 108.0f;
		const float card2H = 162.0f;
		const float card3H = 90.0f;
		const float card4H = (std::max)(128.0f, bodyH - card1H - card2H - card3H - style.ItemSpacing.y * 3.0f);

		// 卡 1：滑动窗口采样
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 4.0f));
		ImGui::BeginChild("ContinuousWindowCard", ImVec2(leftW, card1H), false, staticCardFlags);
		const float w1 = ImGui::GetContentRegionAvailWidth();
		DrawSectionCaption(Tr(TextId::SlidingWindowSamplesCaption));
		ImGui::SameLine();
		const std::string thresholdStr = TrFormat(TextId::AutoSolveThresholdFmt, ct.minSamples);
		if (fonts.small) ImGui::PushFont(fonts.small);
		const float thW = ImGui::CalcTextSize(thresholdStr.c_str()).x;
		ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - thW);
		ImGui::TextColored(UIColors::TextSecondary, "%s", thresholdStr.c_str());
		if (fonts.small) ImGui::PopFont();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%d / %d", ct.windowSamples, ct.maxWindowSamples);
		if (fonts.heading) ImGui::PopFont();

		ImGui::Dummy(ImVec2(0.0f, 2.0f));
		const float winFrac = ct.maxWindowSamples > 0
			? static_cast<float>(ct.windowSamples) / static_cast<float>(ct.maxWindowSamples)
			: 0.0f;
		DrawFlatProgressBar(winFrac, w1, 12.0f, statusColor);
		ImGui::EndChild();
		ImGui::PopStyleVar(2);

		// 卡 2：2x2 实时增量与残差指标
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 3.0f));
		ImGui::BeginChild("ContinuousMetricsCard", ImVec2(leftW, card2H), false, staticCardFlags);
		ImGui::Columns(2, "ContMetricCols", false);
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(
			ct.lastSolveStatus == ContinuousSolveStatus::RejectedLargeIncrement ? UIColors::Warning : UIColors::TextPrimary,
			"%.3f°", ct.lastDeltaRotDeg);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::LastDeltaRotationCaption));
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(
			ct.lastSolveStatus == ContinuousSolveStatus::RejectedLargeIncrement ? UIColors::Warning : UIColors::TextPrimary,
			"%.2f mm", ct.lastDeltaPosMm);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::LastDeltaTranslationCaption));
		ImGui::Columns(1);

		ImGui::Dummy(ImVec2(0.0f, 8.0f));
		ImGui::Columns(2, "ContRmsCols", false);
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(UIColors::Success, "%.3f°", ct.lastRotRmsDeg);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::DeltaRotationRmsCaption));
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(UIColors::Success, "%.2f mm", ct.lastPosRmsMm);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::DeltaPositionRmsCaption));
		ImGui::Columns(1);
		ImGui::EndChild();
		ImGui::PopStyleVar(2);

		// 卡 3：运行统计四列条
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 3.0f));
		ImGui::BeginChild("ContinuousStatsCard", ImVec2(leftW, card3H), false, staticCardFlags);
		ImGui::Columns(4, "ContStatCols", false);
		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(UIColors::Success, "%d", ct.updateCount);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::StatSmoothUpdates));
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%d", ct.solveCount);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::StatSolveCount));
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::TextColored(ct.rejectCount > 0 ? UIColors::Warning : UIColors::TextPrimary, "%d", ct.rejectCount);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::StatRejectedSpikes));
		ImGui::NextColumn();

		if (fonts.heading) ImGui::PushFont(fonts.heading);
		ImGui::Text("%d", ct.persistCount);
		if (fonts.heading) ImGui::PopFont();
		DrawSectionCaption(Tr(TextId::StatAutoSaved));
		ImGui::Columns(1);
		ImGui::EndChild();
		ImGui::PopStyleVar(2);

		// 卡 4：当前生效空间变换
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(12.0f, 3.0f));
		ImGui::BeginChild("ContinuousTransformCard", ImVec2(leftW, card4H), false, staticCardFlags);
		DrawSectionCaption(Tr(TextId::ActiveTransformCaption));
		ImGui::Dummy(ImVec2(0.0f, 4.0f));

		ImGui::Columns(3, "ContTransformCols", false);
		ImGui::Text("%.2f°", CalCtx.calibratedRotation(1));
		DrawSectionCaption(Tr(TextId::YawShort));
		ImGui::NextColumn();
		ImGui::Text("%.2f°", CalCtx.calibratedRotation(2));
		DrawSectionCaption(Tr(TextId::PitchShort));
		ImGui::NextColumn();
		ImGui::Text("%.2f°", CalCtx.calibratedRotation(0));
		DrawSectionCaption(Tr(TextId::RollShort));
		ImGui::Columns(1);

		ImGui::Dummy(ImVec2(0.0f, 6.0f));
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
		DrawSectionCaption(Tr(TextId::ScaleShort));
		ImGui::Columns(1);
		ImGui::EndChild();
		ImGui::PopStyleVar(2);

		ImGui::EndGroup();

		// ---------------- 右栏：实时运行日志 ----------------
		ImGui::SetCursorPos(ImVec2(bodyOrigin.x + leftW + colGap, bodyOrigin.y));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 14.0f));
		ImGui::BeginChild("ContinuousLogPanel", ImVec2(rightW, bodyH), false, ImGuiWindowFlags_AlwaysUseWindowPadding);

		DrawSectionCaption(Tr(TextId::RealtimeLogCaption));
		ImGui::SameLine();
		const std::string inlierStr = (ct.lastInputSamples > 0)
			? TrFormat(TextId::RecentInliersFmt, ct.lastInliers, ct.lastInputSamples)
			: std::string(Tr(TextId::WaitingFirstSolve));
		if (fonts.small) ImGui::PushFont(fonts.small);
		const float inlierW = ImGui::CalcTextSize(inlierStr.c_str()).x;
		ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - inlierW);
		ImGui::TextColored(UIColors::TextSecondary, "%s", inlierStr.c_str());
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
			ImGui::Dummy(ImVec2(0.0f, 4.0f));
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
		if (ImGui::Button(Tr(TextId::BtnExitContinuous), ImVec2(contentW, exitBtnH)))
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
		if (ImGui::IsPopupOpen(kCalibrationModalId))
			return;

		auto &io = ImGui::GetIO();
		ImGui::SetNextWindowPos(ImVec2(20.0f, io.DisplaySize.y - 40.0f), ImGuiSetCond_Always);
		ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x - 40.0f, 36.0f), ImGuiSetCond_Always);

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

		BuildTopBar(previewMode);

		// 中部工作区（外层透明容器，保留底部页脚空间）
		const float footerSpace = showSwitcher ? 80.0f : 42.0f;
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
			ImGui::OpenPopup(kCalibrationModalId);

		if (previewMode && IsModalPreviewPreset(g_previewPreset) && !ImGui::IsPopupOpen(kCalibrationModalId))
			ImGui::OpenPopup(kCalibrationModalId);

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
