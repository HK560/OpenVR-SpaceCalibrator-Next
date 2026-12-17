#include "ContinuousCalibration.h"

#include <algorithm>
#include <cmath>

namespace
{
	double PoseAngleBetween(const CalibrationPose &first, const CalibrationPose &second)
	{
		const Eigen::Quaterniond a = NormalizeQuaternion(first.rotation);
		const Eigen::Quaterniond b = NormalizeQuaternion(second.rotation);
		const double dot = std::abs(a.dot(b));
		return 2.0 * std::acos(std::max(0.0, std::min(1.0, dot)));
	}
}

ContinuousCalibration::ContinuousCalibration()
	: enabled(false)
	, currentRotation(Eigen::Quaterniond::Identity())
	, currentTranslation(Eigen::Vector3d::Zero())
	, scale(1.0)
	, lastAcceptedTime(-1.0)
	, lastSolveTime(-1.0)
	, lastPersistTime(-1.0)
	, lastPoseTime(-1.0)
	, changedSincePersist(false)
{
}

void ContinuousCalibration::Reset(
	double now,
	const Eigen::Quaterniond &rotation,
	const Eigen::Vector3d &translation,
	double scaleValue)
{
	ClearWindow();
	currentRotation = NormalizeQuaternion(rotation);
	currentTranslation = translation;
	scale = (scaleValue > 0.0 && std::isfinite(scaleValue)) ? scaleValue : 1.0;
	lastAcceptedTime = -1.0;
	lastSolveTime = now;
	lastPersistTime = now;
	lastPoseTime = now;
	changedSincePersist = false;
}

void ContinuousCalibration::ClearWindow()
{
	samples.clear();
	lastAcceptedTime = -1.0;
}

void ContinuousCalibration::OnPose(
	double now,
	bool referenceValid,
	bool targetValid,
	const CalibrationPose &reference,
	const CalibrationPose &target)
{
	if (!enabled)
		return;
	if (!referenceValid || !targetValid)
		return;

	lastPoseTime = now;
	while (!samples.empty() && (now - samples.front().time) > config.windowSeconds)
		samples.pop_front();

	if (!samples.empty())
	{
		const CalibrationPose &lastReference = samples.back().reference;
		const CalibrationPose &lastTarget = samples.back().target;
		const double referenceDelta = PoseAngleBetween(reference, lastReference);
		const double targetDelta = PoseAngleBetween(target, lastTarget);
		if (std::max(referenceDelta, targetDelta) < config.minSampleAngleRad)
			return;
	}

	samples.push_back(CalibrationSample(reference, target, now));
	lastAcceptedTime = now;
	if (samples.size() > config.maxWindowSamples)
		samples.pop_front();
}

bool ContinuousCalibration::ShouldSolve(double now) const
{
	if (!enabled)
		return false;
	if (samples.size() < config.minSamples)
		return false;
	if (!samples.empty())
	{
		const double span = samples.back().time - samples.front().time;
		if (span < config.minWindowSeconds)
			return false;
	}
	if (lastSolveTime >= 0.0 && (now - lastSolveTime) < config.solveIntervalSeconds)
		return false;
	return true;
}

ContinuousSolveOutcome ContinuousCalibration::Solve(double now, const CalibrationOptions &options)
{
	ContinuousSolveOutcome outcome;
	outcome.rotation = currentRotation;
	outcome.translation = currentTranslation;
	if (!ShouldSolve(now))
		return outcome;

	lastSolveTime = now;
	const CalibrationSolveResult incremental = SolveCalibration(
		std::vector<CalibrationSample>(samples.begin(), samples.end()), 1.0, options);
	outcome.incrementalResult = incremental;

	if (!incremental.valid)
	{
		outcome.status = ContinuousSolveStatus::Invalid;
		return outcome;
	}

	// 用窗口样本目标位置质心处的等效位移衡量平移增量，避免世界原点远离用户时的
	// 杠杆臂把合理的小旋转漂移放大成巨大的平移范数（或反之让噪声穿透死区）。
	Eigen::Vector3d targetCentroid = Eigen::Vector3d::Zero();
	for (size_t i = 0; i < samples.size(); ++i)
		targetCentroid += samples[i].target.position;
	if (!samples.empty())
		targetCentroid /= static_cast<double>(samples.size());

	const Eigen::Quaterniond rotation = NormalizeQuaternion(incremental.rotation);
	const double rotationAngle = RotationAngleRad(rotation);
	const Eigen::Vector3d centroidDisplacement =
		(rotation * targetCentroid + incremental.translation) - targetCentroid;
	const double translationMagnitude = centroidDisplacement.norm();
	outcome.deltaRotationDeg = rotationAngle * (180.0 / 3.14159265358979323846);
	outcome.deltaTranslationMm = translationMagnitude * 1000.0;
	if (rotationAngle > config.maxIncrementRotationRad ||
		translationMagnitude > config.maxIncrementTranslationMeters)
	{
		outcome.status = ContinuousSolveStatus::RejectedLargeIncrement;
		return outcome;
	}

	if (rotationAngle < config.deadbandRotationRad &&
		translationMagnitude < config.deadbandTranslationMeters)
	{
		outcome.status = ContinuousSolveStatus::NoChange;
		return outcome;
	}

	const Eigen::Quaterniond targetRotation = NormalizeQuaternion(rotation * currentRotation);
	const Eigen::Vector3d targetTranslation = rotation * currentTranslation + incremental.translation;

	const double alpha = std::max(0.0, std::min(1.0, config.smoothingFactor));
	currentRotation = NormalizeQuaternion(currentRotation.slerp(alpha, targetRotation));
	currentTranslation = currentTranslation + alpha * (targetTranslation - currentTranslation);
	changedSincePersist = true;
	ClearWindow();

	outcome.status = ContinuousSolveStatus::Updated;
	outcome.updated = true;
	outcome.rotation = currentRotation;
	outcome.translation = currentTranslation;
	outcome.shouldPersist = ShouldPersist(now);
	return outcome;
}

bool ContinuousCalibration::ShouldPersist(double now) const
{
	if (!enabled || !changedSincePersist)
		return false;
	if (lastPersistTime < 0.0)
		return true;
	return (now - lastPersistTime) >= config.persistIntervalSeconds;
}

void ContinuousCalibration::MarkPersisted(double now)
{
	lastPersistTime = now;
	changedSincePersist = false;
}
