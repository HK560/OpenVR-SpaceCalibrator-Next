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

enum class CalibrationGuidance
{
	Idle,
	Preparing,
	TrackingLost,
	MoveTooFast,
	MoveTooSlow,
	NeedMoreAngles,
	CollectingSamples,
	SolveRetrying,
	Succeeded,
	Failed,
};

enum class CalibrationSpeedState
{
	Idle,
	TooSlow,
	Good,
	TooFast,
};

// 校准过程中用于实时数据面板与操作引导的遥测状态。
struct CalibrationLiveTelemetry
{
	bool active = false;
	int collectedSamples = 0;
	int targetSamples = 0;
	double elapsedSeconds = 0.0;
	double maxDurationSeconds = 30.0;
	int solveAttempts = 0;

	bool referenceTracking = false;
	bool targetTracking = false;

	double angularSpeedDegPerSec = 0.0;
	CalibrationSpeedState speedState = CalibrationSpeedState::Idle;

	double primaryAxisSpreadDeg = 0.0;
	double coverageProgress = 0.0;
	bool coverageSufficient = false;

	CalibrationGuidance guidance = CalibrationGuidance::Idle;
	std::string guidanceTitle;
	std::string guidanceDetail;

	// 内部平滑与评估节流缓存，UI 不应直接读取。
	struct InternalState
	{
		double sessionStartTime = -1.0;
		bool hasLastMotionPose = false;
		double lastMotionTime = -1.0;
		CalibrationPose lastReferencePose;
		int lastCoverageSampleCount = -1;
		double lastCoverageEvalTime = -1.0;
		double fastSpeedHoldUntil = -1.0;
	} internal;
};

// 持续校准运行态监控遥测与实时日志
struct ContinuousLiveTelemetry
{
	struct LogEntry
	{
		enum Level
		{
			Info,
			Success,
			Warning,
			Error
		};

		Level level = Info;
		std::string text;
	};

	bool active = false;
	bool paused = false;
	bool referenceTracking = false;
	bool targetTracking = false;
	ContinuousSolveStatus lastSolveStatus = ContinuousSolveStatus::NotReady;

	int windowSamples = 0;
	int minSamples = 24;
	int maxWindowSamples = 300;
	int solveCount = 0;
	int updateCount = 0;
	int rejectCount = 0;
	int persistCount = 0;

	double lastDeltaRotDeg = 0.0;
	double lastDeltaPosMm = 0.0;
	double lastRotRmsDeg = 0.0;
	double lastPosRmsMm = 0.0;
	int lastInliers = 0;
	int lastInputSamples = 0;

	double startTime = -1.0;
	double uptimeSeconds = 0.0;
	double lastUpdateTime = -1.0;
	double lastUpdateElapsedSeconds = -1.0;

	std::string lastLoggedPauseMessage;
	ContinuousSolveStatus lastLoggedSolveStatus = ContinuousSolveStatus::NotReady;

	std::vector<LogEntry> logs;
	uint64_t logRevision = 0;

	void AppendLog(double elapsedSeconds, LogEntry::Level level, const std::string &message)
	{
		const int totalSec = elapsedSeconds > 0.0 ? static_cast<int>(elapsedSeconds) : 0;
		const int mins = totalSec / 60;
		const int secs = totalSec % 60;
		char prefix[32];
		snprintf(prefix, sizeof(prefix), "[%02d:%02d] ", mins, secs);

		LogEntry entry;
		entry.level = level;
		entry.text = std::string(prefix) + message;
		if (logs.size() >= 200)
			logs.erase(logs.begin());
		logs.push_back(entry);
		++logRevision;
	}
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
	std::string languagePreference = "auto";
	bool rememberLastDevices = true;
	std::string lastReferenceTrackingSystem;
	std::string lastReferenceDeviceSerial;
	std::string lastTargetTrackingSystem;
	std::string lastTargetDeviceSerial;

	// 本次校准进行中暂存的参与设备（仅运行态，求解成功时提交为上次校准设备）
	std::string pendingCalibrationReferenceSystem;
	std::string pendingCalibrationReferenceSerial;
	std::string pendingCalibrationTargetSystem;
	std::string pendingCalibrationTargetSerial;

	CalibrationSession session;
	ContinuousCalibration continuous;
	bool continuousActive = false;
	bool continuousInitialized = false;
	ContinuousLiveTelemetry continuousTelemetry;

	bool hasQualityReport = false;
	bool lastCalibrationSucceeded = false;
	CalibrationQuality lastQuality;
	std::string lastFailureReason;
	CalibrationFailure lastLoggedSolveFailure = CalibrationFailure::None;
	CalibrationLiveTelemetry liveTelemetry;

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
	uint64_t logRevision = 0;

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
		pendingCalibrationReferenceSystem.clear();
		pendingCalibrationReferenceSerial.clear();
		pendingCalibrationTargetSystem.clear();
		pendingCalibrationTargetSerial.clear();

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
		liveTelemetry = CalibrationLiveTelemetry();
		continuousTelemetry = ContinuousLiveTelemetry();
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
		++logRevision;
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
void CancelCalibrationCommand(CalibrationRuntimeState &ctx);
void StartContinuousCalibrationCommand(
	CalibrationRuntimeState &ctx,
	const std::string &referenceSerial,
	const std::string &targetSerial);
void StopContinuousCalibrationCommand(CalibrationRuntimeState &ctx);
std::string FailureReasonText(CalibrationFailure failure);

// 纯状态机/采样/求解/连续校准/批量 transform 指令生成；不访问 OpenVR 或 IPC。
CalibrationTickActions ProcessCalibrationTick(
	CalibrationRuntimeState &ctx,
	double time,
	const RuntimePoseSnapshot &snapshot);
