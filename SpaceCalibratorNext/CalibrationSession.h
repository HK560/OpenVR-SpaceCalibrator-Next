#pragma once

#include "CalibrationMath.h"

#include <vector>

enum class CalibrationSessionPhase
{
	Idle,
	Collecting,
	Solved,
	Failed,
};

enum class CalibrationSessionFailure
{
	None,
	TrackingLost,
	Timeout,
};

struct CalibrationSessionConfig
{
	size_t sampleBudget = 100;
	double sampleIntervalSeconds = 1.0 / 90.0;
	double maxTrackingLossSeconds = 1.0;
	double maxDurationSeconds = 30.0;
	double minSampleAngleRad = 0.004363323;
	double solveRetryIntervalSeconds = 0.25;
};

struct CalibrationSessionUpdate
{
	bool sampleAccepted = false;
	bool shouldSolve = false;
	bool trackingValid = true;
	CalibrationSessionFailure failure = CalibrationSessionFailure::None;
};

// 纯采样/计时/状态机控制器，不依赖 OpenVR 或 IPC。
class CalibrationSession
{
public:
	CalibrationSession();

	void Start(double now, size_t budget, double scale, const CalibrationSessionConfig &config = CalibrationSessionConfig());
	void Abort();

	CalibrationSessionUpdate OnPose(
		double now,
		bool referenceValid,
		bool targetValid,
		const CalibrationPose &reference,
		const CalibrationPose &target);

	// 应用层完成一次 SolveCalibration 后把结果回传；有效则结束收集，无效则继续滚动等待重试。
	void OnSolveAttempt(const CalibrationSolveResult &result);
	void Fail(CalibrationSessionFailure failure);

	bool IsActive() const { return phase == CalibrationSessionPhase::Collecting; }
	bool IsBufferFull() const;
	bool CanAttemptSolve(double now) const;

	const std::vector<CalibrationSample> &Samples() const { return samples; }
	double Scale() const { return scale; }
	size_t RetainedCount() const { return samples.size(); }
	size_t AcceptedCount() const { return acceptedCount; }
	size_t Budget() const { return config.sampleBudget; }
	int ProgressCurrent() const;
	int ProgressTarget() const;
	CalibrationSessionPhase Phase() const { return phase; }
	CalibrationSessionFailure Failure() const { return failure; }
	const CalibrationSolveResult &LastSolveResult() const { return lastSolveResult; }
	bool HasValidResult() const { return phase == CalibrationSessionPhase::Solved && lastSolveResult.valid; }

private:
	void ClearSamples();

	CalibrationSessionConfig config;
	std::vector<CalibrationSample> samples;
	size_t acceptedCount;
	double scale;
	CalibrationSessionPhase phase;
	CalibrationSessionFailure failure;
	CalibrationSolveResult lastSolveResult;
	double startTime;
	double lastAcceptedTime;
	double trackingLossStart;
	double lastSolveAttemptTime;
};
