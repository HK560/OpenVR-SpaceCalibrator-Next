#pragma once

#include <openvr.h>

#include "CalibrationController.h"

// 应用层上下文：纯控制器状态 + OpenVR 设备位姿/房间边界。
struct CalibrationContext : CalibrationRuntimeState
{
	vr::TrackedDevicePose_t devicePoses[vr::k_unMaxTrackedDeviceCount];

	struct Chaperone
	{
		bool valid = false;
		bool autoApply = true;
		std::vector<vr::HmdQuad_t> geometry;
		vr::HmdMatrix34_t standingCenter = vr::HmdMatrix34_t();
		vr::HmdVector2_t playSpaceSize = vr::HmdVector2_t();
	} chaperone;

	void Clear()
	{
		CalibrationRuntimeState::Clear();
		chaperone.geometry.clear();
		chaperone.standingCenter = vr::HmdMatrix34_t();
		chaperone.playSpaceSize = vr::HmdVector2_t();
		chaperone.valid = false;
	}
};

extern CalibrationContext CalCtx;

void InitCalibrator();
void RefreshTrackedDevices();
void CalibrationTick(double time);
void StartCalibration();
void CancelCalibration();
void LoadChaperoneBounds();
void ApplyChaperoneBounds();
