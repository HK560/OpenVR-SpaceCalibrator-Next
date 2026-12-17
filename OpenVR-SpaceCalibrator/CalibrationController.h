#pragma once

#include <Eigen/Core>
#include <Eigen/Geometry>

#include <cstdint>
#include <string>
#include <vector>

#include "CalibrationMath.h"
#include "CalibrationSession.h"
#include "ContinuousCalibration.h"

enum class CalibrationState
{
	None,
	Begin,
	Collecting,
	Editing,
};

// 与具体 OpenVR/IPC 解耦的设备快照，供纯控制器与模拟测试环境使用。
struct RuntimeDevice
{
	uint32_t id = 0;
	bool isHmd = false;
	bool isTrackingReference = false;
	bool validPose = false;
	CalibrationPose pose;
	std::string trackingSystem;
	std::string serial;
};

struct RuntimePoseSnapshot
{
	std::vector<RuntimeDevice> devices;

	const RuntimeDevice *FindById(uint32_t id) const
	{
		for (size_t i = 0; i < devices.size(); ++i)
		{
			if (devices[i].id == id)
				return &devices[i];
		}
		return nullptr;
	}
};

struct RuntimeTransformCommand
{
	uint32_t id = 0;
	bool enabled = false;
	Eigen::Vector3d translationMeters = Eigen::Vector3d::Zero();
	Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
	double scale = 1.0;
};

struct CalibrationTickActions
{
	std::vector<RuntimeTransformCommand> transformCommands;
	bool applyProfile = false;
	bool saveProfile = false;
};

struct CalibrationRuntimeState
{
	CalibrationState state = CalibrationState::None;
	uint32_t referenceID = static_cast<uint32_t>(-1);
	uint32_t targetID = static_cast<uint32_t>(-1);

	// calibratedRotation 为兼容/UI 编辑保存的 Euler 角度 [roll(Z), yaw(Y), pitch(X)]（度）；
	// calibratedRotationQuaternion 为规范旋转表示，应用与保存优先使用。
	Eigen::Vector3d calibratedRotation = Eigen::Vector3d::Zero();
	Eigen::Quaterniond calibratedRotationQuaternion = Eigen::Quaterniond::Identity();
	Eigen::Vector3d calibratedTranslation = Eigen::Vector3d::Zero();
	double calibratedScale = 1.0;

	std::string referenceTrackingSystem;
	std::string targetTrackingSystem;

	bool continuousCalibration = false;
	std::string continuousReferenceSerial;
	std::string continuousTargetSerial;
	std::string continuousStatusMessage;

	bool enabled = false;
	bool validProfile = false;
	double timeLastScan = 0;
	double wantedUpdateInterval = 1.0;
	double timeLastTrackingWarning = -1.0;
	double collectionSettleTime = 0.0;

	enum Speed
	{
		FAST = 0,
		SLOW = 1,
		VERY_SLOW = 2
	};
	Speed calibrationSpeed = FAST;
	CalibrationAlgorithm calibrationAlgorithm = CalibrationAlgorithm::Original;

	CalibrationSession session;
	ContinuousCalibration continuous;
	bool continuousActive = false;
	bool continuousInitialized = false;

	bool hasQualityReport = false;
	bool lastCalibrationSucceeded = false;
	CalibrationQuality lastQuality;
	std::string lastFailureReason;
	CalibrationFailure lastLoggedSolveFailure = CalibrationFailure::None;

	struct Message
	{
		enum Type
		{
			String,
			Progress
		} type = String;

		Message(Type type) : type(type) { }

		std::string str;
		int progress = 0, target = 1;
	};

	std::vector<Message> messages;

	// 清除校准数据但保留连续模式设置（settings 独立持久化）。
	void Clear()
	{
		state = CalibrationState::None;
		calibratedRotation = Eigen::Vector3d::Zero();
		calibratedRotationQuaternion = Eigen::Quaterniond::Identity();
		calibratedTranslation = Eigen::Vector3d::Zero();
		calibratedScale = 1.0;
		referenceTrackingSystem = "";
		targetTrackingSystem = "";
		enabled = false;
		validProfile = false;
		continuousCalibration = false;
		continuousReferenceSerial.clear();
		continuousTargetSerial.clear();

		session.Abort();
		continuous.SetEnabled(false);
		continuous.ClearWindow();
		continuousActive = false;
		continuousInitialized = false;
		continuousStatusMessage = "";
		hasQualityReport = false;
		lastCalibrationSucceeded = false;
		lastQuality = CalibrationQuality();
		lastFailureReason = "";
		lastLoggedSolveFailure = CalibrationFailure::None;
		timeLastTrackingWarning = -1.0;
		collectionSettleTime = 0.0;
		wantedUpdateInterval = 1.0;
	}

	size_t SampleCount() const
	{
		switch (calibrationSpeed)
		{
		case FAST:
			return 100;
		case SLOW:
			return 250;
		case VERY_SLOW:
			return 500;
		}
		return 100;
	}

	void Log(const std::string &msg)
	{
		if (messages.empty() || messages.back().type == Message::Progress)
			messages.push_back(Message(Message::String));

		messages.back().str += msg;
	}

	void Progress(int current, int target)
	{
		if (messages.empty() || messages.back().type == Message::String)
			messages.push_back(Message(Message::Progress));

		messages.back().progress = current;
		messages.back().target = target;
	}
};

void SetCalibrationRotation(CalibrationRuntimeState &ctx, const Eigen::Quaterniond &rotation);
void StartCalibrationCommand(CalibrationRuntimeState &ctx);
std::string FailureReasonText(CalibrationFailure failure);

// 纯状态机/采样/求解/连续校准/批量 transform 指令生成；不访问 OpenVR 或 IPC。
CalibrationTickActions ProcessCalibrationTick(
	CalibrationRuntimeState &ctx,
	double time,
	const RuntimePoseSnapshot &snapshot);
