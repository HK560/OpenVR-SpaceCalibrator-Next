#include "stdafx.h"
#include "Calibration.h"
#include "Configuration.h"
#include "IPCClient.h"

#include <cstdint>
#include <string>
#include <vector>

#include <Eigen/Dense>

static IPCClient Driver;
CalibrationContext CalCtx;

void InitCalibrator()
{
	Driver.Connect();
}

namespace
{
	CalibrationPose MakeCalibrationPose(const vr::HmdMatrix34_t &matrix)
	{
		Eigen::Matrix3d rotation;
		for (int row = 0; row < 3; ++row)
		{
			for (int column = 0; column < 3; ++column)
				rotation(row, column) = matrix.m[row][column];
		}
		Eigen::Quaterniond quaternion(rotation);
		quaternion = NormalizeQuaternion(quaternion);
		const Eigen::Vector3d position(matrix.m[0][3], matrix.m[1][3], matrix.m[2][3]);
		return CalibrationPose(quaternion, position);
	}

	vr::HmdQuaternion_t VRRotationQuat(const Eigen::Quaterniond &rotation)
	{
		const Eigen::Quaterniond normalized = NormalizeQuaternion(rotation);
		vr::HmdQuaternion_t result;
		result.x = normalized.x();
		result.y = normalized.y();
		result.z = normalized.z();
		result.w = normalized.w();
		return result;
	}

	vr::HmdVector3d_t VRTranslationVecMeters(const Eigen::Vector3d &translationMeters)
	{
		vr::HmdVector3d_t result;
		result.v[0] = translationMeters(0);
		result.v[1] = translationMeters(1);
		result.v[2] = translationMeters(2);
		return result;
	}

	struct CachedDeviceProperties
	{
		vr::ETrackedDeviceClass deviceClass = vr::TrackedDeviceClass_Invalid;
		std::string trackingSystem;
		std::string serial;
	};

	CachedDeviceProperties g_devicePropertyCache[vr::k_unMaxTrackedDeviceCount];
	double g_devicePropertyCacheTime = -1.0;

	RuntimePoseSnapshot BuildRuntimeSnapshot(const CalibrationContext &ctx, double time, bool forceRefresh)
	{
		RuntimePoseSnapshot snapshot;
		if (!vr::VRSystem())
			return snapshot;

		const bool refreshAll = forceRefresh || g_devicePropertyCacheTime < 0.0 ||
			time < g_devicePropertyCacheTime || (time - g_devicePropertyCacheTime) >= 1.0;
		if (refreshAll)
			g_devicePropertyCacheTime = time;

		for (uint32_t id = 0; id < vr::k_unMaxTrackedDeviceCount; ++id)
		{
			const vr::ETrackedDeviceClass deviceClass = vr::VRSystem()->GetTrackedDeviceClass(id);
			if (deviceClass == vr::TrackedDeviceClass_Invalid)
			{
				g_devicePropertyCache[id].deviceClass = vr::TrackedDeviceClass_Invalid;
				continue;
			}

			CachedDeviceProperties &cache = g_devicePropertyCache[id];
			if (!forceRefresh && cache.deviceClass == deviceClass && !refreshAll &&
				(deviceClass == vr::TrackedDeviceClass_TrackingReference || !cache.trackingSystem.empty() || !cache.serial.empty()))
			{
				// 复用缓存属性，避免连续校准 30Hz 热路径重复读取 OpenVR 设备属性。
			}
			else
			{
				cache.deviceClass = deviceClass;
				cache.trackingSystem.clear();
				cache.serial.clear();
				if (deviceClass != vr::TrackedDeviceClass_TrackingReference)
				{
					char buffer[vr::k_unMaxPropertyStringSize];
					vr::ETrackedPropertyError error = vr::TrackedProp_Success;
					buffer[0] = 0;
					vr::VRSystem()->GetStringTrackedDeviceProperty(
						id, vr::Prop_TrackingSystemName_String, buffer, vr::k_unMaxPropertyStringSize, &error);
					if (error == vr::TrackedProp_Success)
						cache.trackingSystem = buffer;

					error = vr::TrackedProp_Success;
					buffer[0] = 0;
					vr::VRSystem()->GetStringTrackedDeviceProperty(
						id, vr::Prop_SerialNumber_String, buffer, vr::k_unMaxPropertyStringSize, &error);
					if (error == vr::TrackedProp_Success)
						cache.serial = buffer;
				}
			}

			RuntimeDevice device;
			device.id = id;
			device.isHmd = id == vr::k_unTrackedDeviceIndex_Hmd;
			device.isTrackingReference = deviceClass == vr::TrackedDeviceClass_TrackingReference;
			device.trackingSystem = cache.trackingSystem;
			device.serial = cache.serial;
			if (!device.isTrackingReference && ctx.devicePoses[id].bPoseIsValid)
			{
				device.validPose = true;
				device.pose = MakeCalibrationPose(ctx.devicePoses[id].mDeviceToAbsoluteTracking);
			}

			snapshot.devices.push_back(device);
		}
		return snapshot;
	}

	void ExecuteTransformCommands(const std::vector<RuntimeTransformCommand> &commands)
	{
		for (size_t i = 0; i < commands.size(); ++i)
		{
			const RuntimeTransformCommand &command = commands[i];
			protocol::Request req(protocol::RequestSetDeviceTransform);
			req.setDeviceTransform = {
				command.id,
				command.enabled,
				VRTranslationVecMeters(command.translationMeters),
				VRRotationQuat(command.rotation),
				command.scale
			};
			Driver.SendBlocking(req);
		}
	}
}

static_assert(vr::k_unTrackedDeviceIndex_Hmd == 0, "HMD index expected to be 0");

void RefreshTrackedDevices()
{
	// 失效 OpenVR 设备属性缓存，确保手动刷新后能立即读取最新设备状态。
	g_devicePropertyCacheTime = -1.0;
}

void StartCalibration()
{
	StartCalibrationCommand(CalCtx);
}

void CancelCalibration()
{
	CancelCalibrationCommand(CalCtx);
}

void CalibrationTick(double time)
{
	if (!vr::VRSystem())
		return;

	auto &ctx = CalCtx;
	vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(
		vr::TrackingUniverseRawAndUncalibrated, 0.0f, ctx.devicePoses, vr::k_unMaxTrackedDeviceCount);

	const RuntimePoseSnapshot snapshot = BuildRuntimeSnapshot(ctx, time, ctx.state == CalibrationState::Begin);
	const CalibrationTickActions actions = ProcessCalibrationTick(ctx, time, snapshot);

	ExecuteTransformCommands(actions.transformCommands);

	if (actions.applyProfile && ctx.enabled && ctx.chaperone.valid && ctx.chaperone.autoApply)
	{
		uint32_t quadCount = 0;
		vr::VRChaperoneSetup()->GetLiveCollisionBoundsInfo(nullptr, &quadCount);

		// SteamVR 重置为空白房间边界时使用空几何；手动调整不会清空几何。
		if (quadCount != ctx.chaperone.geometry.size())
			ApplyChaperoneBounds();
	}

	if (actions.saveProfile)
		SaveProfile(ctx);
}

void LoadChaperoneBounds()
{
	vr::VRChaperoneSetup()->RevertWorkingCopy();

	uint32_t quadCount = 0;
	vr::VRChaperoneSetup()->GetLiveCollisionBoundsInfo(nullptr, &quadCount);

	CalCtx.chaperone.geometry.resize(quadCount);
	if (quadCount > 0)
		vr::VRChaperoneSetup()->GetLiveCollisionBoundsInfo(&CalCtx.chaperone.geometry[0], &quadCount);
	vr::VRChaperoneSetup()->GetWorkingStandingZeroPoseToRawTrackingPose(&CalCtx.chaperone.standingCenter);
	vr::VRChaperoneSetup()->GetWorkingPlayAreaSize(&CalCtx.chaperone.playSpaceSize.v[0], &CalCtx.chaperone.playSpaceSize.v[1]);
	CalCtx.chaperone.valid = true;
}

void ApplyChaperoneBounds()
{
	vr::VRChaperoneSetup()->RevertWorkingCopy();
	if (!CalCtx.chaperone.geometry.empty())
		vr::VRChaperoneSetup()->SetWorkingCollisionBoundsInfo(
			&CalCtx.chaperone.geometry[0], static_cast<uint32_t>(CalCtx.chaperone.geometry.size()));
	vr::VRChaperoneSetup()->SetWorkingStandingZeroPoseToRawTrackingPose(&CalCtx.chaperone.standingCenter);
	vr::VRChaperoneSetup()->SetWorkingPlayAreaSize(CalCtx.chaperone.playSpaceSize.v[0], CalCtx.chaperone.playSpaceSize.v[1]);
	vr::VRChaperoneSetup()->CommitWorkingCopy(vr::EChaperoneConfigFile_Live);
}
