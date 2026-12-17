#include "CalibrationController.h"
#include "Localization.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
	const double kPi = 3.14159265358979323846;
	const double kCollectionSampleIntervalSeconds = 1.0 / 90.0;
	const double kContinuousTickIntervalSeconds = 1.0 / 30.0;
	const uint32_t kInvalidDeviceId = static_cast<uint32_t>(-1);
	const double kTooFastAngularDegPerSec = 180.0;
	const double kTooFastLinearMetersPerSec = 0.75;
	const double kTooSlowAngularDegPerSec = 18.0;
	const double kMotionSmoothingTauSeconds = 0.12;
	const double kCoverageEvalIntervalSeconds = 0.15;

	void ClearPendingCalibrationDevices(CalibrationRuntimeState &ctx)
	{
		ctx.pendingCalibrationReferenceSystem.clear();
		ctx.pendingCalibrationReferenceSerial.clear();
		ctx.pendingCalibrationTargetSystem.clear();
		ctx.pendingCalibrationTargetSerial.clear();
	}

	void RecordLastCalibratedDevices(
		CalibrationRuntimeState &ctx,
		const std::string &referenceSystem,
		const std::string &referenceSerial,
		const std::string &targetSystem,
		const std::string &targetSerial)
	{
		if (!ctx.rememberLastDevices)
			return;
		if (!referenceSystem.empty() && !referenceSerial.empty())
		{
			ctx.lastReferenceTrackingSystem = referenceSystem;
			ctx.lastReferenceDeviceSerial = referenceSerial;
		}
		if (!targetSystem.empty() && !targetSerial.empty())
		{
			ctx.lastTargetTrackingSystem = targetSystem;
			ctx.lastTargetDeviceSerial = targetSerial;
		}
	}

	RuntimeTransformCommand MakeResetCommand(uint32_t id)
	{
		RuntimeTransformCommand command;
		command.id = id;
		command.enabled = false;
		command.translationMeters = Eigen::Vector3d::Zero();
		command.rotation = Eigen::Quaterniond::Identity();
		command.scale = 1.0;
		return command;
	}

	RuntimeTransformCommand MakeProfileCommand(const CalibrationRuntimeState &ctx, uint32_t id)
	{
		RuntimeTransformCommand command;
		command.id = id;
		command.enabled = true;
		command.translationMeters = ctx.calibratedTranslation * 0.01;
		command.rotation = NormalizeQuaternion(ctx.calibratedRotationQuaternion);
		command.scale = ctx.calibratedScale >= 0.01 ? ctx.calibratedScale : 0.01;
		return command;
	}

	std::vector<RuntimeTransformCommand> BuildProfileCommands(
		CalibrationRuntimeState &ctx,
		const RuntimePoseSnapshot &snapshot)
	{
		std::vector<RuntimeTransformCommand> commands;
		ctx.enabled = ctx.validProfile;

		for (size_t i = 0; i < snapshot.devices.size(); ++i)
		{
			const RuntimeDevice &device = snapshot.devices[i];
			if (!ctx.enabled)
			{
				commands.push_back(MakeResetCommand(device.id));
				continue;
			}

			if (device.isHmd)
			{
				if (device.trackingSystem != ctx.referenceTrackingSystem)
					ctx.enabled = false;
				commands.push_back(MakeResetCommand(device.id));
				continue;
			}

			if (device.trackingSystem != ctx.targetTrackingSystem)
			{
				commands.push_back(MakeResetCommand(device.id));
				continue;
			}

			commands.push_back(MakeProfileCommand(ctx, device.id));
		}
		return commands;
	}

	void SuspendContinuous(CalibrationRuntimeState &ctx, bool clearStatus)
	{
		ctx.continuous.SetEnabled(false);
		ctx.continuous.ClearWindow();
		ctx.continuousActive = false;
		ctx.continuousInitialized = false;
		ctx.continuousTelemetry.active = false;
		if (clearStatus)
			ctx.continuousStatusMessage.clear();
	}

	uint32_t FindDeviceIdBySerial(
		const RuntimePoseSnapshot &snapshot,
		const std::string &trackingSystem,
		const std::string &serial)
	{
		if (serial.empty())
			return kInvalidDeviceId;
		for (size_t i = 0; i < snapshot.devices.size(); ++i)
		{
			const RuntimeDevice &device = snapshot.devices[i];
			if (device.isTrackingReference)
				continue;
			if (device.trackingSystem == trackingSystem && device.serial == serial)
				return device.id;
		}
		return kInvalidDeviceId;
	}

	void RunContinuousCalibration(
		CalibrationRuntimeState &ctx,
		double time,
		const RuntimePoseSnapshot &snapshot,
		CalibrationTickActions &actions)
	{
		if (!ctx.validProfile || !ctx.enabled || !ctx.continuousCalibration)
		{
			if (ctx.continuousActive || ctx.continuousInitialized)
				SuspendContinuous(ctx, false);
			ctx.continuousTelemetry.active = false;
			if (ctx.continuousCalibration && ctx.validProfile && !ctx.enabled)
			{
				ctx.continuousTelemetry.paused = true;
				ctx.continuousStatusMessage = Tr(TextId::ContStatusPausedHmd);
				if (ctx.continuousTelemetry.lastLoggedPauseMessage != ctx.continuousStatusMessage)
				{
					ctx.continuousTelemetry.lastLoggedPauseMessage = ctx.continuousStatusMessage;
					ctx.continuousTelemetry.AppendLog(
						ctx.continuousTelemetry.uptimeSeconds,
						ContinuousLiveTelemetry::LogEntry::Warning,
						ctx.continuousStatusMessage);
				}
			}
			return;
		}

		if (ctx.continuousReferenceSerial.empty() || ctx.continuousTargetSerial.empty())
		{
			SuspendContinuous(ctx, false);
			ctx.continuousStatusMessage = Tr(TextId::ContStatusPausedMissingSerial);
			ctx.continuousTelemetry.paused = true;
			if (ctx.continuousTelemetry.lastLoggedPauseMessage != ctx.continuousStatusMessage)
			{
				ctx.continuousTelemetry.lastLoggedPauseMessage = ctx.continuousStatusMessage;
				ctx.continuousTelemetry.AppendLog(
					ctx.continuousTelemetry.uptimeSeconds,
					ContinuousLiveTelemetry::LogEntry::Error,
					ctx.continuousStatusMessage);
			}
			return;
		}

		const uint32_t referenceId = FindDeviceIdBySerial(
			snapshot, ctx.referenceTrackingSystem, ctx.continuousReferenceSerial);
		const uint32_t targetId = FindDeviceIdBySerial(
			snapshot, ctx.targetTrackingSystem, ctx.continuousTargetSerial);
		if (referenceId == kInvalidDeviceId || targetId == kInvalidDeviceId)
		{
			SuspendContinuous(ctx, false);
			ctx.continuousStatusMessage = Tr(TextId::ContStatusPausedDeviceNotFound);
			ctx.continuousTelemetry.paused = true;
			ctx.continuousTelemetry.referenceTracking = (referenceId != kInvalidDeviceId);
			ctx.continuousTelemetry.targetTracking = (targetId != kInvalidDeviceId);
			if (ctx.continuousTelemetry.lastLoggedPauseMessage != ctx.continuousStatusMessage)
			{
				ctx.continuousTelemetry.lastLoggedPauseMessage = ctx.continuousStatusMessage;
				ctx.continuousTelemetry.AppendLog(
					ctx.continuousTelemetry.uptimeSeconds,
					ContinuousLiveTelemetry::LogEntry::Warning,
					ctx.continuousStatusMessage);
			}
			return;
		}

		if (!ctx.continuousInitialized)
		{
			ctx.continuous.Reset(
				time,
				ctx.calibratedRotationQuaternion,
				ctx.calibratedTranslation * 0.01,
				ctx.calibratedScale);
			ctx.continuous.SetEnabled(true);
			ctx.continuousInitialized = true;
			ctx.continuousActive = true;
			ctx.continuousStatusMessage = Tr(TextId::ContStatusRunning);

			ContinuousLiveTelemetry &ct = ctx.continuousTelemetry;
			if (ct.startTime < 0.0)
				ct.startTime = time;
			ct.active = true;
			ct.paused = false;
			ct.minSamples = static_cast<int>(ctx.continuous.MinSamples());
			ct.maxWindowSamples = static_cast<int>(ctx.continuous.MaxWindowSamples());
			ct.lastLoggedPauseMessage.clear();
			ct.AppendLog(
				ct.uptimeSeconds,
				ContinuousLiveTelemetry::LogEntry::Info,
				Tr(TextId::ContLogStarted));
		}

		if (!ctx.continuousActive)
			return;

		ctx.wantedUpdateInterval = kContinuousTickIntervalSeconds;
		const RuntimeDevice *referenceDevice = snapshot.FindById(referenceId);
		const RuntimeDevice *targetDevice = snapshot.FindById(targetId);
		const bool referenceValid = referenceDevice != nullptr && referenceDevice->validPose;
		const bool targetValid = targetDevice != nullptr && targetDevice->validPose;
		const CalibrationPose referencePose = referenceValid ? referenceDevice->pose : CalibrationPose();
		const CalibrationPose targetPose = targetValid ? targetDevice->pose : CalibrationPose();

		ctx.continuous.OnPose(time, referenceValid, targetValid, referencePose, targetPose);

		ContinuousLiveTelemetry &ct = ctx.continuousTelemetry;
		ct.active = true;
		ct.paused = false;
		ct.referenceTracking = referenceValid;
		ct.targetTracking = targetValid;
		ct.windowSamples = static_cast<int>(ctx.continuous.RetainedCount());
		ct.minSamples = static_cast<int>(ctx.continuous.MinSamples());
		ct.maxWindowSamples = static_cast<int>(ctx.continuous.MaxWindowSamples());
		ct.uptimeSeconds = (ct.startTime >= 0.0) ? std::max(0.0, time - ct.startTime) : 0.0;
		if (ct.lastUpdateTime >= 0.0)
			ct.lastUpdateElapsedSeconds = std::max(0.0, time - ct.lastUpdateTime);

		if (ctx.continuous.ShouldSolve(time))
		{
			const ContinuousSolveOutcome outcome = ctx.continuous.Solve(time);
			++ct.solveCount;
			ct.lastSolveStatus = outcome.status;
			ct.lastDeltaRotDeg = outcome.deltaRotationDeg;
			ct.lastDeltaPosMm = outcome.deltaTranslationMm;
			if (outcome.incrementalResult.quality.inputCount > 0)
			{
				ct.lastRotRmsDeg = outcome.incrementalResult.quality.rotationRmsDeg;
				ct.lastPosRmsMm = outcome.incrementalResult.quality.positionRmsMm;
				ct.lastInliers = outcome.incrementalResult.quality.inlierCount;
				ct.lastInputSamples = outcome.incrementalResult.quality.inputCount;
			}

			switch (outcome.status)
			{
			case ContinuousSolveStatus::Updated:
			{
				SetCalibrationRotation(ctx, outcome.rotation);
				ctx.calibratedTranslation = outcome.translation * 100.0;
				actions.applyProfile = true;
				actions.transformCommands = BuildProfileCommands(ctx, snapshot);
				ctx.timeLastScan = time;
				ctx.continuousStatusMessage = Tr(TextId::ContStatusUpdated);
				++ct.updateCount;
				ct.lastUpdateTime = time;
				ct.lastUpdateElapsedSeconds = 0.0;
				ct.lastLoggedSolveStatus = ContinuousSolveStatus::Updated;
				ct.AppendLog(
					ct.uptimeSeconds,
					ContinuousLiveTelemetry::LogEntry::Success,
					TrFormat(
						TextId::ContLogUpdatedFmt,
						outcome.deltaRotationDeg,
						outcome.deltaTranslationMm,
						ct.lastRotRmsDeg,
						ct.lastPosRmsMm,
						ct.lastInliers,
						ct.lastInputSamples));
				break;
			}
			case ContinuousSolveStatus::RejectedLargeIncrement:
				ctx.continuousStatusMessage = Tr(TextId::ContStatusRejected);
				++ct.rejectCount;
				ct.lastLoggedSolveStatus = ContinuousSolveStatus::RejectedLargeIncrement;
				ct.AppendLog(
					ct.uptimeSeconds,
					ContinuousLiveTelemetry::LogEntry::Warning,
					TrFormat(
						TextId::ContLogRejectedFmt,
						outcome.deltaRotationDeg,
						outcome.deltaTranslationMm));
				break;
			case ContinuousSolveStatus::Invalid:
				ctx.continuousStatusMessage = Tr(TextId::ContStatusInvalid);
				if (ct.lastLoggedSolveStatus != ContinuousSolveStatus::Invalid)
				{
					ct.lastLoggedSolveStatus = ContinuousSolveStatus::Invalid;
					ct.AppendLog(
						ct.uptimeSeconds,
						ContinuousLiveTelemetry::LogEntry::Warning,
						Tr(TextId::ContLogInvalid));
				}
				break;
			case ContinuousSolveStatus::NoChange:
				ctx.continuousStatusMessage = Tr(TextId::ContStatusRunning);
				ct.lastLoggedSolveStatus = ContinuousSolveStatus::NoChange;
				break;
			case ContinuousSolveStatus::NotReady:
			default:
				break;
			}
		}

		// 独立于本次是否更新检查持久化：若更新后进入死区/设备静止，也不能丢失尚未保存的漂移。
		if (ctx.continuous.ShouldPersist(time))
		{
			actions.saveProfile = true;
			ctx.continuous.MarkPersisted(time);
			++ct.persistCount;
			ct.AppendLog(
				ct.uptimeSeconds,
				ContinuousLiveTelemetry::LogEntry::Info,
				Tr(TextId::ContLogPersisted));
		}
	}

	CalibrationCoverage EvaluateSessionCoverage(const std::vector<CalibrationSample> &samples)
	{
		std::vector<int> indices;
		indices.reserve(samples.size());
		for (size_t i = 0; i < samples.size(); ++i)
			indices.push_back(static_cast<int>(i));
		return EvaluateOrientationCoverage(samples, indices);
	}

	void ApplyCoverageResult(
		CalibrationLiveTelemetry &telemetry,
		const CalibrationCoverage &coverage,
		const CalibrationOptions &options,
		int sampleCount)
	{
		if (sampleCount < 3)
		{
			telemetry.primaryAxisSpreadDeg = 0.0;
			telemetry.coverageProgress = 0.0;
			telemetry.coverageSufficient = false;
			return;
		}

		telemetry.primaryAxisSpreadDeg = std::sqrt(std::max(0.0, coverage.eigenvalues(0))) * 180.0 / kPi;
		telemetry.coverageSufficient =
			coverage.secondAxisRms >= options.minCoverageSecondAxisRmsRad &&
			coverage.ratio >= options.minCoverageEigenRatio;

		const double axisFactor = std::min(1.0, coverage.secondAxisRms / std::max(1.0e-6, options.minCoverageSecondAxisRmsRad));
		const double ratioFactor = std::min(1.0, coverage.ratio / std::max(1.0e-6, options.minCoverageEigenRatio));
		telemetry.coverageProgress = std::max(0.0, std::min(1.0, std::min(axisFactor, ratioFactor)));
	}

	void UpdateMotionMetrics(
		CalibrationLiveTelemetry &telemetry,
		double time,
		bool referenceValid,
		const CalibrationPose &referencePose)
	{
		if (!referenceValid)
		{
			telemetry.internal.hasLastMotionPose = false;
			telemetry.internal.fastSpeedHoldUntil = -1.0;
			telemetry.angularSpeedDegPerSec = 0.0;
			telemetry.speedState = CalibrationSpeedState::Idle;
			return;
		}

		double instLinearMeters = 0.0;
		if (telemetry.internal.hasLastMotionPose)
		{
			const double dt = time - telemetry.internal.lastMotionTime;
			if (dt > 1.0e-4 && dt <= 0.5)
			{
				const Eigen::Quaterniond delta = NormalizeQuaternion(
					referencePose.rotation * telemetry.internal.lastReferencePose.rotation.conjugate());
				const double instAngularDeg = (RotationAngleRad(delta) * 180.0 / kPi) / dt;
				instLinearMeters = (referencePose.position - telemetry.internal.lastReferencePose.position).norm() / dt;
				const double alpha = 1.0 - std::exp(-dt / kMotionSmoothingTauSeconds);
				telemetry.angularSpeedDegPerSec =
					(1.0 - alpha) * telemetry.angularSpeedDegPerSec + alpha * instAngularDeg;
			}
		}

		telemetry.internal.lastReferencePose = referencePose;
		telemetry.internal.lastMotionTime = time;
		telemetry.internal.hasLastMotionPose = true;

		if (telemetry.angularSpeedDegPerSec > kTooFastAngularDegPerSec ||
			instLinearMeters > kTooFastLinearMetersPerSec)
		{
			telemetry.internal.fastSpeedHoldUntil = time + 0.45;
		}

		// 采样准入只看旋转角度变化，因此仅根据角速度判定过慢，避免纯平移误报节奏良好。
		if (telemetry.angularSpeedDegPerSec > kTooFastAngularDegPerSec ||
			instLinearMeters > kTooFastLinearMetersPerSec ||
			time < telemetry.internal.fastSpeedHoldUntil)
		{
			telemetry.speedState = CalibrationSpeedState::TooFast;
		}
		else if (telemetry.angularSpeedDegPerSec < kTooSlowAngularDegPerSec)
		{
			telemetry.speedState = CalibrationSpeedState::TooSlow;
		}
		else
		{
			telemetry.speedState = CalibrationSpeedState::Good;
		}
	}

	void UpdateCoverageMetrics(CalibrationRuntimeState &ctx, double time)
	{
		const std::vector<CalibrationSample> &samples = ctx.session.Samples();
		const int sampleCount = static_cast<int>(samples.size());
		CalibrationOptions options;
		options.algorithm = ctx.calibrationAlgorithm;

		if (sampleCount < 3)
		{
			ApplyCoverageResult(ctx.liveTelemetry, CalibrationCoverage(), options, sampleCount);
			return;
		}

		const bool countChangedEnough =
			ctx.liveTelemetry.internal.lastCoverageSampleCount < 0 ||
			(sampleCount - ctx.liveTelemetry.internal.lastCoverageSampleCount) >= 4;
		const bool intervalElapsed =
			ctx.liveTelemetry.internal.lastCoverageEvalTime < 0.0 ||
			(time - ctx.liveTelemetry.internal.lastCoverageEvalTime) >= kCoverageEvalIntervalSeconds;
		if (!countChangedEnough && !intervalElapsed)
			return;

		const CalibrationCoverage coverage = EvaluateSessionCoverage(samples);
		ApplyCoverageResult(ctx.liveTelemetry, coverage, options, sampleCount);
		ctx.liveTelemetry.internal.lastCoverageSampleCount = sampleCount;
		ctx.liveTelemetry.internal.lastCoverageEvalTime = time;
	}

	void UpdateLiveGuidance(CalibrationRuntimeState &ctx, bool settling)
	{
		CalibrationLiveTelemetry &t = ctx.liveTelemetry;

		if (!t.referenceTracking || !t.targetTracking)
		{
			t.guidance = CalibrationGuidance::TrackingLost;
			if (!t.referenceTracking && !t.targetTracking)
				t.guidanceTitle = Tr(TextId::GuidanceTrackingLostBothTitle);
			else if (!t.referenceTracking)
				t.guidanceTitle = Tr(TextId::GuidanceTrackingLostRefTitle);
			else
				t.guidanceTitle = Tr(TextId::GuidanceTrackingLostTargetTitle);
			t.guidanceDetail = Tr(TextId::GuidanceTrackingLostDetail);
			return;
		}

		if (settling)
		{
			t.guidance = CalibrationGuidance::Preparing;
			t.guidanceTitle = Tr(TextId::GuidancePreparingTitle);
			t.guidanceDetail = Tr(TextId::GuidancePreparingDetail);
			return;
		}

		if (t.speedState == CalibrationSpeedState::TooFast)
		{
			t.guidance = CalibrationGuidance::MoveTooFast;
			t.guidanceTitle = Tr(TextId::GuidanceTooFastTitle);
			t.guidanceDetail = Tr(TextId::GuidanceTooFastDetail);
			return;
		}

		if (t.solveAttempts > 0 && ctx.lastLoggedSolveFailure != CalibrationFailure::None)
		{
			const CalibrationFailure failure = ctx.lastLoggedSolveFailure;
			if (failure == CalibrationFailure::LowCoverage ||
				failure == CalibrationFailure::NoValidPairs ||
				failure == CalibrationFailure::IllConditionedTranslation)
			{
				t.guidance = CalibrationGuidance::NeedMoreAngles;
				t.guidanceTitle = Tr(TextId::GuidanceSingleAxisTitle);
				t.guidanceDetail = Tr(TextId::GuidanceSingleAxisDetail);
			}
			else
			{
				t.guidance = CalibrationGuidance::SolveRetrying;
				t.guidanceTitle = FailureReasonText(failure);
				t.guidanceDetail = Tr(TextId::GuidanceRetryingDetail);
			}
			return;
		}

		const int angleCheckThreshold = std::max(20, (t.targetSamples * 35) / 100);
		if (t.collectedSamples >= angleCheckThreshold && !t.coverageSufficient)
		{
			t.guidance = CalibrationGuidance::NeedMoreAngles;
			if (t.primaryAxisSpreadDeg < 10.0)
			{
				t.guidanceTitle = Tr(TextId::GuidanceSmallMotionTitle);
				t.guidanceDetail = Tr(TextId::GuidanceSmallMotionDetail);
			}
			else
			{
				t.guidanceTitle = Tr(TextId::GuidanceSingleAxisTitle);
				t.guidanceDetail = Tr(TextId::GuidanceSingleAxisDetail);
			}
			return;
		}

		if (t.elapsedSeconds > 0.6 && t.speedState == CalibrationSpeedState::TooSlow)
		{
			t.guidance = CalibrationGuidance::MoveTooSlow;
			t.guidanceTitle = Tr(TextId::GuidanceTooSlowTitle);
			t.guidanceDetail = Tr(TextId::GuidanceTooSlowDetail);
			return;
		}

		t.guidance = CalibrationGuidance::CollectingSamples;
		t.guidanceTitle = Tr(TextId::GuidanceGoodTitle);
		t.guidanceDetail = Tr(TextId::GuidanceGoodDetail);
	}
}

std::string FailureReasonText(CalibrationFailure failure)
{
	switch (failure)
	{
	case CalibrationFailure::NotEnoughSamples:
		return Tr(TextId::FailureNotEnoughSamples);
	case CalibrationFailure::NoValidPairs:
		return Tr(TextId::FailureNoValidPairs);
	case CalibrationFailure::RotationSolveFailed:
		return Tr(TextId::FailureRotationSolveFailed);
	case CalibrationFailure::LowCoverage:
		return Tr(TextId::FailureLowCoverage);
	case CalibrationFailure::IllConditionedTranslation:
		return Tr(TextId::FailureIllConditionedTranslation);
	case CalibrationFailure::TooManyOutliers:
		return Tr(TextId::FailureTooManyOutliers);
	case CalibrationFailure::NonFiniteResult:
		return Tr(TextId::FailureNonFiniteResult);
	case CalibrationFailure::ExcessiveResidual:
		return Tr(TextId::FailureExcessiveResidual);
	case CalibrationFailure::None:
	default:
		return "";
	}
}

void SetCalibrationRotation(CalibrationRuntimeState &ctx, const Eigen::Quaterniond &rotation)
{
	ctx.calibratedRotationQuaternion = NormalizeQuaternion(rotation);
	ctx.calibratedRotation = EulerAnglesFromQuaternion(ctx.calibratedRotationQuaternion);
}

void StartCalibrationCommand(CalibrationRuntimeState &ctx)
{
	SuspendContinuous(ctx, true);
	ClearPendingCalibrationDevices(ctx);
	ctx.state = CalibrationState::Begin;
	ctx.wantedUpdateInterval = kCollectionSampleIntervalSeconds;
	ctx.messages.clear();
	++ctx.logRevision;
	ctx.hasQualityReport = false;
	ctx.lastQuality = CalibrationQuality();
	ctx.lastFailureReason = "";
	ctx.lastLoggedSolveFailure = CalibrationFailure::None;
	ctx.timeLastTrackingWarning = -1.0;
	ctx.collectionSettleTime = 0.0;
	ctx.liveTelemetry = CalibrationLiveTelemetry();
	ctx.liveTelemetry.active = true;
	ctx.liveTelemetry.targetSamples = static_cast<int>(ctx.SampleCount());
	ctx.liveTelemetry.guidance = CalibrationGuidance::Preparing;
	ctx.liveTelemetry.guidanceTitle = Tr(TextId::GuidancePreparingTitle);
	ctx.liveTelemetry.guidanceDetail = Tr(TextId::GuidanceCheckingTrackingDetail);
}

void CancelCalibrationCommand(CalibrationRuntimeState &ctx)
{
	if (ctx.state != CalibrationState::Begin && ctx.state != CalibrationState::Collecting)
		return;

	SuspendContinuous(ctx, false);
	ClearPendingCalibrationDevices(ctx);
	ctx.session.Abort();
	ctx.state = CalibrationState::None;
	ctx.wantedUpdateInterval = 1.0;
	ctx.timeLastScan = -10.0;
	ctx.liveTelemetry.active = false;
	ctx.liveTelemetry.guidance = CalibrationGuidance::Idle;
	ctx.liveTelemetry.guidanceTitle = Tr(TextId::GuidanceCancelledTitle);
	ctx.liveTelemetry.guidanceDetail = Tr(TextId::GuidanceCancelledDetail);
	ctx.Log(Tr(TextId::LogCalibrationCancelled));
}

void StartContinuousCalibrationCommand(
	CalibrationRuntimeState &ctx,
	const std::string &referenceSerial,
	const std::string &targetSerial)
{
	if (!ctx.validProfile)
		return;

	ctx.state = CalibrationState::None;
	ctx.continuousCalibration = true;
	ctx.continuousReferenceSerial = referenceSerial;
	ctx.continuousTargetSerial = targetSerial;
	RecordLastCalibratedDevices(
		ctx,
		ctx.referenceTrackingSystem,
		referenceSerial,
		ctx.targetTrackingSystem,
		targetSerial);
	ctx.continuousInitialized = false;
	ctx.continuousActive = false;
	ctx.continuousStatusMessage = Tr(TextId::ContStatusWaiting);
	ctx.continuousTelemetry = ContinuousLiveTelemetry();
	ctx.continuousTelemetry.minSamples = static_cast<int>(ctx.continuous.MinSamples());
	ctx.continuousTelemetry.maxWindowSamples = static_cast<int>(ctx.continuous.MaxWindowSamples());
	ctx.continuousTelemetry.AppendLog(
		0.0,
		ContinuousLiveTelemetry::LogEntry::Info,
		Tr(TextId::ContLogEntered));
	ctx.wantedUpdateInterval = kContinuousTickIntervalSeconds;
}

void StopContinuousCalibrationCommand(CalibrationRuntimeState &ctx)
{
	SuspendContinuous(ctx, true);
	ctx.continuousCalibration = false;
	ctx.continuousTelemetry = ContinuousLiveTelemetry();
	ctx.wantedUpdateInterval = 1.0;
}

CalibrationTickActions ProcessCalibrationTick(
	CalibrationRuntimeState &ctx,
	double time,
	const RuntimePoseSnapshot &snapshot)
{
	CalibrationTickActions actions;

	if (ctx.state == CalibrationState::None)
	{
		ctx.wantedUpdateInterval = 1.0;

		if ((time - ctx.timeLastScan) >= 1.0)
		{
			actions.applyProfile = true;
			actions.transformCommands = BuildProfileCommands(ctx, snapshot);
			ctx.timeLastScan = time;
		}

		RunContinuousCalibration(ctx, time, snapshot, actions);
		return actions;
	}

	if (ctx.state == CalibrationState::Editing)
	{
		if (ctx.continuousActive || ctx.continuousInitialized)
			SuspendContinuous(ctx, false);
		ctx.wantedUpdateInterval = 0.1;

		if ((time - ctx.timeLastScan) >= 0.1)
		{
			actions.applyProfile = true;
			actions.transformCommands = BuildProfileCommands(ctx, snapshot);
			ctx.timeLastScan = time;
		}
		return actions;
	}

	if (ctx.state == CalibrationState::Begin)
	{
		SuspendContinuous(ctx, false);
		bool ok = true;

		const RuntimeDevice *referenceDevice = snapshot.FindById(ctx.referenceID);
		const RuntimeDevice *targetDevice = snapshot.FindById(ctx.targetID);
		const std::string referenceSerial = referenceDevice ? referenceDevice->serial : "";
		const std::string targetSerial = targetDevice ? targetDevice->serial : "";

		ctx.Log(TrFormat(TextId::LogRefDeviceInfoFmt, ctx.referenceID, referenceSerial.c_str()));
		ctx.Log(TrFormat(TextId::LogTargetDeviceInfoFmt, ctx.targetID, targetSerial.c_str()));

		if (referenceDevice == nullptr || referenceDevice->isTrackingReference)
		{
			ctx.Log(Tr(TextId::LogMissingRefDevice));
			ok = false;
		}
		else if (!referenceDevice->validPose)
		{
			ctx.Log(Tr(TextId::LogRefNotTracking));
			ok = false;
		}

		if (targetDevice == nullptr || targetDevice->isTrackingReference)
		{
			ctx.Log(Tr(TextId::LogMissingTargetDevice));
			ok = false;
		}
		else if (!targetDevice->validPose)
		{
			ctx.Log(Tr(TextId::LogTargetNotTracking));
			ok = false;
		}

		if (!ok)
		{
			ClearPendingCalibrationDevices(ctx);
			ctx.state = CalibrationState::None;
			ctx.wantedUpdateInterval = 1.0;
			ctx.liveTelemetry.active = false;
			ctx.liveTelemetry.referenceTracking = referenceDevice != nullptr && !referenceDevice->isTrackingReference && referenceDevice->validPose;
			ctx.liveTelemetry.targetTracking = targetDevice != nullptr && !targetDevice->isTrackingReference && targetDevice->validPose;
			ctx.liveTelemetry.guidance = CalibrationGuidance::Failed;
			ctx.liveTelemetry.guidanceTitle = Tr(TextId::GuidanceDevicesNotReadyTitle);
			ctx.liveTelemetry.guidanceDetail = Tr(TextId::GuidanceDevicesNotReadyDetail);
			ctx.lastFailureReason = ctx.liveTelemetry.guidanceTitle;
			ctx.lastCalibrationSucceeded = false;
			ctx.hasQualityReport = true;
			ctx.Log(Tr(TextId::LogCalibrationAborted));
			return actions;
		}

		ctx.referenceTrackingSystem = referenceDevice->trackingSystem;
		ctx.targetTrackingSystem = targetDevice->trackingSystem;
		ctx.pendingCalibrationReferenceSystem = referenceDevice->trackingSystem;
		ctx.pendingCalibrationReferenceSerial = referenceDevice->serial;
		ctx.pendingCalibrationTargetSystem = targetDevice->trackingSystem;
		ctx.pendingCalibrationTargetSerial = targetDevice->serial;

		// 采集期间把目标设备驱动偏移复位到 identity/scale=1；手动 scale 仍在上下文中，
		// 离线求解方程按已知 scale 计算，完成后应用完整 transform。
		actions.transformCommands.push_back(MakeResetCommand(ctx.targetID));

		CalibrationSessionConfig sessionConfig;
		sessionConfig.sampleBudget = ctx.SampleCount();
		sessionConfig.sampleIntervalSeconds = kCollectionSampleIntervalSeconds;
		sessionConfig.solveRetryIntervalSeconds =
			sessionConfig.sampleBudget >= 500 ? 1.0 : (sessionConfig.sampleBudget >= 250 ? 0.5 : 0.25);
		ctx.session.Start(time, ctx.SampleCount(), ctx.calibratedScale, sessionConfig);
		ctx.collectionSettleTime = time + 0.1;
		ctx.lastLoggedSolveFailure = CalibrationFailure::None;
		ctx.lastFailureReason.clear();
		ctx.state = CalibrationState::Collecting;
		ctx.wantedUpdateInterval = kCollectionSampleIntervalSeconds;

		ctx.liveTelemetry = CalibrationLiveTelemetry();
		ctx.liveTelemetry.active = true;
		ctx.liveTelemetry.targetSamples = static_cast<int>(sessionConfig.sampleBudget);
		ctx.liveTelemetry.maxDurationSeconds = sessionConfig.maxDurationSeconds;
		ctx.liveTelemetry.internal.sessionStartTime = time;
		ctx.liveTelemetry.referenceTracking = true;
		ctx.liveTelemetry.targetTracking = true;
		UpdateLiveGuidance(ctx, true);

		ctx.Log(ctx.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned
			? Tr(TextId::LogStartTimeAligned)
			: Tr(TextId::LogStartOriginal));
		ctx.Log(Tr(TextId::LogMoveSlowlyTip));
		return actions;
	}

	if (ctx.state == CalibrationState::Collecting)
	{
		ctx.wantedUpdateInterval = kCollectionSampleIntervalSeconds;
		const RuntimeDevice *referenceDevice = snapshot.FindById(ctx.referenceID);
		const RuntimeDevice *targetDevice = snapshot.FindById(ctx.targetID);
		const bool referenceValid = referenceDevice != nullptr && !referenceDevice->isTrackingReference && referenceDevice->validPose;
		const bool targetValid = targetDevice != nullptr && !targetDevice->isTrackingReference && targetDevice->validPose;
		const CalibrationPose referencePose = referenceValid ? referenceDevice->pose : CalibrationPose();
		const CalibrationPose targetPose = targetValid ? targetDevice->pose : CalibrationPose();

		ctx.liveTelemetry.referenceTracking = referenceValid;
		ctx.liveTelemetry.targetTracking = targetValid;
		if (ctx.liveTelemetry.internal.sessionStartTime >= 0.0)
			ctx.liveTelemetry.elapsedSeconds = std::max(0.0, time - ctx.liveTelemetry.internal.sessionStartTime);
		UpdateMotionMetrics(ctx.liveTelemetry, time, referenceValid, referencePose);

		if (time < ctx.collectionSettleTime)
		{
			UpdateLiveGuidance(ctx, true);
			return actions;
		}

		const CalibrationSessionUpdate update = ctx.session.OnPose(
			time, referenceValid, targetValid, referencePose, targetPose);
		ctx.liveTelemetry.collectedSamples = static_cast<int>(ctx.session.RetainedCount());
		ctx.liveTelemetry.targetSamples = static_cast<int>(ctx.session.Budget());
		if (update.sampleAccepted)
		{
			ctx.Progress(ctx.session.ProgressCurrent(), ctx.session.ProgressTarget());
			UpdateCoverageMetrics(ctx, time);
		}

		if (!update.trackingValid && update.failure == CalibrationSessionFailure::None)
		{
			UpdateLiveGuidance(ctx, false);
			if (ctx.timeLastTrackingWarning < 0.0 || (time - ctx.timeLastTrackingWarning) >= 1.0)
			{
				ctx.Log(Tr(TextId::LogTrackingTemporarilyLost));
				ctx.timeLastTrackingWarning = time;
			}
			return actions;
		}

		if (update.failure != CalibrationSessionFailure::None)
		{
			const std::string reason = update.failure == CalibrationSessionFailure::TrackingLost
				? Tr(TextId::LogTrackingLostAborted)
				: Tr(TextId::LogTimeoutInsufficientCoverage);
			ctx.Log("\n");
			ctx.Log(reason + "\n");
			ctx.lastFailureReason = reason;
			ctx.hasQualityReport = true;
			ctx.lastCalibrationSucceeded = false;
			ctx.lastQuality = CalibrationQuality();
			ctx.liveTelemetry.active = false;
			ctx.liveTelemetry.guidance = CalibrationGuidance::Failed;
			ctx.liveTelemetry.guidanceTitle = update.failure == CalibrationSessionFailure::TrackingLost
				? Tr(TextId::GuidanceTrackingLostTimeoutTitle)
				: Tr(TextId::GuidanceTimeoutTitle);
			ctx.liveTelemetry.guidanceDetail = update.failure == CalibrationSessionFailure::TrackingLost
				? Tr(TextId::GuidanceTrackingLostTimeoutDetail)
				: Tr(TextId::GuidanceTimeoutDetail);
			ClearPendingCalibrationDevices(ctx);
			ctx.state = CalibrationState::None;
			ctx.wantedUpdateInterval = 1.0;
			actions.applyProfile = true;
			actions.transformCommands = BuildProfileCommands(ctx, snapshot);
			ctx.timeLastScan = time;
			return actions;
		}

		UpdateLiveGuidance(ctx, false);
		if (!update.shouldSolve)
			return actions;

		++ctx.liveTelemetry.solveAttempts;

		// 求解前先做 O(N) 覆盖度预检，姿态几乎无变化时直接失败避免反复跑完整 RANSAC+LM。
		const std::vector<CalibrationSample> &bufferedSamples = ctx.session.Samples();
		const CalibrationCoverage quickCoverage = EvaluateSessionCoverage(bufferedSamples);
		CalibrationOptions solveOptions;
		solveOptions.algorithm = ctx.calibrationAlgorithm;
		ApplyCoverageResult(
			ctx.liveTelemetry, quickCoverage, solveOptions, static_cast<int>(bufferedSamples.size()));
		ctx.liveTelemetry.internal.lastCoverageSampleCount = static_cast<int>(bufferedSamples.size());
		ctx.liveTelemetry.internal.lastCoverageEvalTime = time;

		CalibrationSolveResult result;
		if (quickCoverage.secondAxisRms < solveOptions.minCoverageSecondAxisRmsRad ||
			quickCoverage.ratio < solveOptions.minCoverageEigenRatio)
		{
			result.failure = CalibrationFailure::LowCoverage;
			result.quality.inputCount = static_cast<int>(bufferedSamples.size());
			result.quality.coverageEigenvalues = quickCoverage.eigenvalues;
		}
		else
		{
			result = SolveCalibration(bufferedSamples, ctx.session.Scale(), solveOptions);
		}
		ctx.lastQuality = result.quality;
		ctx.hasQualityReport = true;
		ctx.lastCalibrationSucceeded = result.valid;
		ctx.session.OnSolveAttempt(result);

		if (result.valid)
		{
			SetCalibrationRotation(ctx, result.rotation);
			ctx.calibratedTranslation = result.translation * 100.0;
			ctx.validProfile = true;
			ctx.lastFailureReason.clear();
			ctx.lastLoggedSolveFailure = CalibrationFailure::None;

			// 新校准完成后默认关闭连续模式并清空旧设备绑定，需用户重新显式确认绑定。
			SuspendContinuous(ctx, false);
			ctx.continuousCalibration = false;
			ctx.continuousReferenceSerial.clear();
			ctx.continuousTargetSerial.clear();
			ctx.continuousStatusMessage.clear();

			RecordLastCalibratedDevices(
				ctx,
				ctx.pendingCalibrationReferenceSystem,
				ctx.pendingCalibrationReferenceSerial,
				ctx.pendingCalibrationTargetSystem,
				ctx.pendingCalibrationTargetSerial);
			ClearPendingCalibrationDevices(ctx);

			ctx.Log("\n");
			ctx.Log(TrFormat(
				TextId::LogCalibrationCompleteMetricsFmt,
				result.quality.rotationRmsDeg,
				result.quality.positionRmsMm,
				result.quality.inlierCount,
				result.quality.inputCount,
				result.quality.rejectedCount));
			if (result.quality.temporalAligned)
			{
				if (result.quality.estimatedTimeOffsetMs >= 0.0)
				{
					ctx.Log(TrFormat(
						TextId::LogTimeOffsetLagFmt,
						result.quality.estimatedTimeOffsetMs));
				}
				else
				{
					ctx.Log(TrFormat(
						TextId::LogTimeOffsetLeadFmt,
						std::abs(result.quality.estimatedTimeOffsetMs)));
				}
			}
			else if (ctx.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned)
			{
				ctx.Log(Tr(TextId::LogTimeOffsetFallback));
			}
			ctx.Log(Tr(TextId::LogCalibrationSaved));

			ctx.liveTelemetry.active = false;
			ctx.liveTelemetry.collectedSamples = ctx.liveTelemetry.targetSamples;
			ctx.liveTelemetry.guidance = CalibrationGuidance::Succeeded;
			ctx.liveTelemetry.guidanceTitle = Tr(TextId::GuidanceSucceededTitle);
			ctx.liveTelemetry.guidanceDetail = Tr(TextId::GuidanceSucceededDetail);

			ctx.state = CalibrationState::None;
			ctx.wantedUpdateInterval = 1.0;
			actions.applyProfile = true;
			actions.transformCommands = BuildProfileCommands(ctx, snapshot);
			actions.saveProfile = true;
			ctx.timeLastScan = time;
			return actions;
		}

		ctx.lastFailureReason = FailureReasonText(result.failure);
		if (ctx.lastLoggedSolveFailure != result.failure)
		{
			ctx.lastLoggedSolveFailure = result.failure;
			ctx.Log(TrFormat(TextId::LogRetryCollectingFmt, ctx.lastFailureReason.c_str()));
		}
		UpdateLiveGuidance(ctx, false);
		return actions;
	}

	return actions;
}
