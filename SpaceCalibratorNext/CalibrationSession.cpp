#include "CalibrationSession.h"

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

CalibrationSession::CalibrationSession()
	: acceptedCount(0)
	, scale(1.0)
	, phase(CalibrationSessionPhase::Idle)
	, failure(CalibrationSessionFailure::None)
	, startTime(0.0)
	, lastAcceptedTime(-1.0)
	, trackingLossStart(-1.0)
	, lastSolveAttemptTime(-1.0)
{
}

void CalibrationSession::ClearSamples()
{
	samples.clear();
}

void CalibrationSession::Start(double now, size_t budget, double scaleValue, const CalibrationSessionConfig &newConfig)
{
	config = newConfig;
	config.sampleBudget = std::max<size_t>(1, budget);
	samples.clear();
	acceptedCount = 0;
	scale = (scaleValue > 0.0 && std::isfinite(scaleValue)) ? scaleValue : 1.0;
	phase = CalibrationSessionPhase::Collecting;
	failure = CalibrationSessionFailure::None;
	lastSolveResult = CalibrationSolveResult();
	startTime = now;
	lastAcceptedTime = -1.0;
	trackingLossStart = -1.0;
	lastSolveAttemptTime = -1.0;
}

void CalibrationSession::Abort()
{
	ClearSamples();
	phase = CalibrationSessionPhase::Idle;
	failure = CalibrationSessionFailure::None;
	trackingLossStart = -1.0;
	lastSolveAttemptTime = -1.0;
}

void CalibrationSession::Fail(CalibrationSessionFailure newFailure)
{
	ClearSamples();
	phase = CalibrationSessionPhase::Failed;
	failure = newFailure;
}

bool CalibrationSession::IsBufferFull() const
{
	return samples.size() >= config.sampleBudget;
}

bool CalibrationSession::CanAttemptSolve(double now) const
{
	if (phase != CalibrationSessionPhase::Collecting)
		return false;
	if (!IsBufferFull())
		return false;
	if (lastSolveAttemptTime < 0.0)
		return true;
	return (now - lastSolveAttemptTime) >= config.solveRetryIntervalSeconds;
}

int CalibrationSession::ProgressCurrent() const
{
	const size_t current = std::min(acceptedCount, config.sampleBudget);
	return static_cast<int>(current);
}

int CalibrationSession::ProgressTarget() const
{
	return static_cast<int>(config.sampleBudget);
}

CalibrationSessionUpdate CalibrationSession::OnPose(
	double now,
	bool referenceValid,
	bool targetValid,
	const CalibrationPose &reference,
	const CalibrationPose &target)
{
	CalibrationSessionUpdate update;
	if (phase != CalibrationSessionPhase::Collecting)
		return update;

	if ((now - startTime) >= config.maxDurationSeconds)
	{
		Fail(CalibrationSessionFailure::Timeout);
		update.failure = CalibrationSessionFailure::Timeout;
		update.trackingValid = false;
		return update;
	}

	if (!referenceValid || !targetValid)
	{
		update.trackingValid = false;
		if (trackingLossStart < 0.0)
			trackingLossStart = now;
		if ((now - trackingLossStart) >= config.maxTrackingLossSeconds)
		{
			Fail(CalibrationSessionFailure::TrackingLost);
			update.failure = CalibrationSessionFailure::TrackingLost;
		}
		return update;
	}
	trackingLossStart = -1.0;

	if (lastAcceptedTime >= 0.0 && (now - lastAcceptedTime) < config.sampleIntervalSeconds - 1.0e-9)
		return update;

	if (!samples.empty())
	{
		const CalibrationPose &lastReference = samples.back().reference;
		const CalibrationPose &lastTarget = samples.back().target;
		const double referenceDelta = PoseAngleBetween(reference, lastReference);
		const double targetDelta = PoseAngleBetween(target, lastTarget);
		if (std::max(referenceDelta, targetDelta) < config.minSampleAngleRad)
			return update;
	}

	CalibrationSample sample(reference, target, now);
	samples.push_back(sample);
	++acceptedCount;
	lastAcceptedTime = now;
	if (samples.size() > config.sampleBudget)
		samples.erase(samples.begin());

	update.sampleAccepted = true;
	if (CanAttemptSolve(now))
	{
		lastSolveAttemptTime = now;
		update.shouldSolve = true;
	}
	return update;
}

void CalibrationSession::OnSolveAttempt(const CalibrationSolveResult &result)
{
	if (phase != CalibrationSessionPhase::Collecting)
		return;
	lastSolveResult = result;
	if (result.valid)
	{
		phase = CalibrationSessionPhase::Solved;
		failure = CalibrationSessionFailure::None;
		ClearSamples();
	}
}
