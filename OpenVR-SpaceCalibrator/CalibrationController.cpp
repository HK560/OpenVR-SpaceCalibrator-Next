#include "CalibrationController.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace
{
	const double kCollectionSampleIntervalSeconds = 1.0 / 90.0;
	const double kContinuousTickIntervalSeconds = 1.0 / 30.0;
	const uint32_t kInvalidDeviceId = static_cast<uint32_t>(-1);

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
			return;
		}

		if (ctx.continuousReferenceSerial.empty() || ctx.continuousTargetSerial.empty())
		{
			SuspendContinuous(ctx, false);
			ctx.continuousStatusMessage = "连续校准已暂停：缺少绑定设备序列号";
			return;
		}

		const uint32_t referenceId = FindDeviceIdBySerial(
			snapshot, ctx.referenceTrackingSystem, ctx.continuousReferenceSerial);
		const uint32_t targetId = FindDeviceIdBySerial(
			snapshot, ctx.targetTrackingSystem, ctx.continuousTargetSerial);
		if (referenceId == kInvalidDeviceId || targetId == kInvalidDeviceId)
		{
			SuspendContinuous(ctx, false);
			ctx.continuousStatusMessage = "连续校准已暂停：未找到绑定的设备";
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
			ctx.continuousStatusMessage = "连续校准：运行中";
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
		if (ctx.continuous.ShouldSolve(time))
		{
			const ContinuousSolveOutcome outcome = ctx.continuous.Solve(time);
			switch (outcome.status)
			{
			case ContinuousSolveStatus::Updated:
			{
				SetCalibrationRotation(ctx, outcome.rotation);
				ctx.calibratedTranslation = outcome.translation * 100.0;
				actions.applyProfile = true;
				actions.transformCommands = BuildProfileCommands(ctx, snapshot);
				ctx.timeLastScan = time;
				ctx.continuousStatusMessage = "连续校准：已平滑更新";
				break;
			}
			case ContinuousSolveStatus::RejectedLargeIncrement:
				ctx.continuousStatusMessage = "连续校准：检测到突变，已拒绝更新";
				break;
			case ContinuousSolveStatus::Invalid:
				ctx.continuousStatusMessage = "连续校准：样本质量不足，已保持当前校准";
				break;
			case ContinuousSolveStatus::NoChange:
				ctx.continuousStatusMessage = "连续校准：运行中";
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
		}
	}
}

std::string FailureReasonText(CalibrationFailure failure)
{
	switch (failure)
	{
	case CalibrationFailure::NotEnoughSamples:
		return "有效样本不足";
	case CalibrationFailure::NoValidPairs:
		return "旋转变化不足，请在不同方向转动设备";
	case CalibrationFailure::RotationSolveFailed:
		return "旋转求解失败，请重新校准";
	case CalibrationFailure::LowCoverage:
		return "转动方向覆盖不足，请在不同方向缓慢转动";
	case CalibrationFailure::IllConditionedTranslation:
		return "平移条件不足，请增加转动方向";
	case CalibrationFailure::TooManyOutliers:
		return "异常样本过多，请固定设备后重试";
	case CalibrationFailure::NonFiniteResult:
		return "求解出现无效数值，请重试";
	case CalibrationFailure::ExcessiveResidual:
		return "残差过大，请固定设备并放慢动作重试";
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
	ctx.state = CalibrationState::Begin;
	ctx.wantedUpdateInterval = kCollectionSampleIntervalSeconds;
	ctx.messages.clear();
	ctx.hasQualityReport = false;
	ctx.lastQuality = CalibrationQuality();
	ctx.lastFailureReason = "";
	ctx.lastLoggedSolveFailure = CalibrationFailure::None;
	ctx.timeLastTrackingWarning = -1.0;
	ctx.collectionSettleTime = 0.0;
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

		char buf[512];
		snprintf(buf, sizeof buf, "参考设备 ID：%u，序列号：%s\n", ctx.referenceID, referenceSerial.c_str());
		ctx.Log(buf);
		snprintf(buf, sizeof buf, "目标设备 ID：%u，序列号：%s\n", ctx.targetID, targetSerial.c_str());
		ctx.Log(buf);

		if (referenceDevice == nullptr || referenceDevice->isTrackingReference)
		{
			ctx.Log("缺少参考设备\n");
			ok = false;
		}
		else if (!referenceDevice->validPose)
		{
			ctx.Log("参考设备未正在追踪\n");
			ok = false;
		}

		if (targetDevice == nullptr || targetDevice->isTrackingReference)
		{
			ctx.Log("缺少目标设备\n");
			ok = false;
		}
		else if (!targetDevice->validPose)
		{
			ctx.Log("目标设备未正在追踪\n");
			ok = false;
		}

		if (!ok)
		{
			ctx.state = CalibrationState::None;
			ctx.wantedUpdateInterval = 1.0;
			ctx.Log("校准中止！\n");
			return actions;
		}

		ctx.referenceTrackingSystem = referenceDevice->trackingSystem;
		ctx.targetTrackingSystem = targetDevice->trackingSystem;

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
		ctx.Log(ctx.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned
			? "开始校准...（算法：时间对齐，抗延迟）\n"
			: "开始校准...（算法：原始）\n");
		ctx.Log("请缓慢匀速画 8 字，速度过快会降低校准精度。\n");
		return actions;
	}

	if (ctx.state == CalibrationState::Collecting)
	{
		ctx.wantedUpdateInterval = kCollectionSampleIntervalSeconds;
		if (time < ctx.collectionSettleTime)
			return actions;

		const RuntimeDevice *referenceDevice = snapshot.FindById(ctx.referenceID);
		const RuntimeDevice *targetDevice = snapshot.FindById(ctx.targetID);
		const bool referenceValid = referenceDevice != nullptr && !referenceDevice->isTrackingReference && referenceDevice->validPose;
		const bool targetValid = targetDevice != nullptr && !targetDevice->isTrackingReference && targetDevice->validPose;
		const CalibrationPose referencePose = referenceValid ? referenceDevice->pose : CalibrationPose();
		const CalibrationPose targetPose = targetValid ? targetDevice->pose : CalibrationPose();

		const CalibrationSessionUpdate update = ctx.session.OnPose(
			time, referenceValid, targetValid, referencePose, targetPose);
		if (update.sampleAccepted)
			ctx.Progress(ctx.session.ProgressCurrent(), ctx.session.ProgressTarget());

		if (!update.trackingValid && update.failure == CalibrationSessionFailure::None)
		{
			if (ctx.timeLastTrackingWarning < 0.0 || (time - ctx.timeLastTrackingWarning) >= 1.0)
			{
				ctx.Log("追踪暂时丢失，等待恢复...\n");
				ctx.timeLastTrackingWarning = time;
			}
			return actions;
		}

		if (update.failure != CalibrationSessionFailure::None)
		{
			const std::string reason = update.failure == CalibrationSessionFailure::TrackingLost
				? "追踪长时间丢失，校准中止！"
				: "校准超时：姿态覆盖不足，请重新开始并缓慢转动设备";
			ctx.Log("\n");
			ctx.Log(reason + "\n");
			ctx.lastFailureReason = reason;
			ctx.hasQualityReport = true;
			ctx.lastCalibrationSucceeded = false;
			ctx.lastQuality = CalibrationQuality();
			ctx.state = CalibrationState::None;
			ctx.wantedUpdateInterval = 1.0;
			actions.applyProfile = true;
			actions.transformCommands = BuildProfileCommands(ctx, snapshot);
			ctx.timeLastScan = time;
			return actions;
		}

		if (!update.shouldSolve)
			return actions;

		// 求解前先做 O(N) 覆盖度预检，姿态几乎无变化时直接失败避免反复跑完整 RANSAC+LM。
		const std::vector<CalibrationSample> &bufferedSamples = ctx.session.Samples();
		std::vector<int> allIndices;
		allIndices.reserve(bufferedSamples.size());
		for (size_t i = 0; i < bufferedSamples.size(); ++i)
			allIndices.push_back(static_cast<int>(i));
		const CalibrationCoverage quickCoverage = EvaluateOrientationCoverage(bufferedSamples, allIndices);
		CalibrationOptions solveOptions;
		solveOptions.algorithm = ctx.calibrationAlgorithm;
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

			ctx.Log("\n");
			char buf[512];
			snprintf(
				buf, sizeof buf,
				"校准完成：旋转残差=%.3f°，位置残差=%.2f mm，内点=%d/%d，剔除=%d\n",
				result.quality.rotationRmsDeg,
				result.quality.positionRmsMm,
				result.quality.inlierCount,
				result.quality.inputCount,
				result.quality.rejectedCount);
			ctx.Log(buf);
			if (result.quality.temporalAligned)
			{
				if (result.quality.estimatedTimeOffsetMs >= 0.0)
				{
					snprintf(
						buf, sizeof buf,
						"时间对齐：估计目标延迟 %.1f ms，已校正\n",
						result.quality.estimatedTimeOffsetMs);
				}
				else
				{
					snprintf(
						buf, sizeof buf,
						"时间对齐：估计目标超前 %.1f ms（参考滞后），已校正\n",
						std::abs(result.quality.estimatedTimeOffsetMs));
				}
				ctx.Log(buf);
			}
			else if (ctx.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned)
			{
				ctx.Log("时间对齐：未检测到显著时间偏置，已使用原始算法\n");
			}
			ctx.Log("校准完成，配置已保存\n");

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
			ctx.Log(ctx.lastFailureReason + "，继续采集...\n");
		}
		return actions;
	}

	return actions;
}
