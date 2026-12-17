#pragma once

#include "CalibrationMath.h"

#include <deque>
#include <vector>

enum class ContinuousSolveStatus
{
	NotReady,
	Invalid,
	RejectedLargeIncrement,
	NoChange,
	Updated,
};

struct ContinuousCalibrationConfig
{
	size_t maxWindowSamples = 300;
	double windowSeconds = 4.0;
	size_t minSamples = 24;
	double minWindowSeconds = 1.0;
	double minSampleAngleRad = 0.004363323;
	double solveIntervalSeconds = 0.5;
	double persistIntervalSeconds = 5.0;
	double smoothingFactor = 0.1;
	double deadbandRotationRad = 0.0035;
	double deadbandTranslationMeters = 0.002;
	double maxIncrementRotationRad = 0.10;
	double maxIncrementTranslationMeters = 0.05;
};

struct ContinuousSolveOutcome
{
	ContinuousSolveStatus status = ContinuousSolveStatus::NotReady;
	CalibrationSolveResult incrementalResult;
	bool updated = false;
	bool shouldPersist = false;
	double deltaRotationDeg = 0.0;
	double deltaTranslationMm = 0.0;
	Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
	Eigen::Vector3d translation = Eigen::Vector3d::Zero();
};

// 连续校准纯逻辑：输入为驱动已应用当前 transform 后的目标位姿，求解增量 Δ 并组合 Δ ∘ X_cur。
class ContinuousCalibration
{
public:
	ContinuousCalibration();

	void Reset(
		double now,
		const Eigen::Quaterniond &rotation,
		const Eigen::Vector3d &translation,
		double scale);

	void SetEnabled(bool value) { enabled = value; }
	bool Enabled() const { return enabled; }
	void ClearWindow();

	void OnPose(
		double now,
		bool referenceValid,
		bool targetValid,
		const CalibrationPose &reference,
		const CalibrationPose &target);

	bool ShouldSolve(double now) const;
	size_t RetainedCount() const { return samples.size(); }
	size_t MinSamples() const { return config.minSamples; }
	size_t MaxWindowSamples() const { return config.maxWindowSamples; }
	ContinuousSolveOutcome Solve(double now, const CalibrationOptions &options = CalibrationOptions());

	Eigen::Quaterniond CurrentRotation() const { return currentRotation; }
	Eigen::Vector3d CurrentTranslation() const { return currentTranslation; }
	double CurrentScale() const { return scale; }
	bool ShouldPersist(double now) const;
	void MarkPersisted(double now);

private:
	ContinuousCalibrationConfig config;
	bool enabled;
	Eigen::Quaterniond currentRotation;
	Eigen::Vector3d currentTranslation;
	double scale;
	std::deque<CalibrationSample> samples;
	double lastAcceptedTime;
	double lastSolveTime;
	double lastPersistTime;
	double lastPoseTime;
	bool changedSincePersist;
};
