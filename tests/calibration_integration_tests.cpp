#include "CalibrationController.h"
#include "CalibrationProfile.h"
#include "Localization.h"
#include "calibration_test_helpers.h"

#include <Eigen/Dense>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <map>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace
{
	int g_failures = 0;
	const double kPi = 3.14159265358979323846;

	void Check(bool condition, const std::string &message)
	{
		if (!condition)
		{
			std::cerr << "FAIL: " << message << "\n";
			++g_failures;
		}
	}

	double Degrees(double radians)
	{
		return radians * 180.0 / kPi;
	}

	Eigen::Quaterniond RandomQuaternion(std::mt19937 &rng)
	{
		std::normal_distribution<double> normal(0.0, 1.0);
		Eigen::Vector4d values(normal(rng), normal(rng), normal(rng), normal(rng));
		values.normalize();
		return NormalizeQuaternion(Eigen::Quaterniond(values(0), values(1), values(2), values(3)));
	}

	Eigen::Quaterniond AxisAngleQuaternion(const Eigen::Vector3d &axis, double angle)
	{
		return NormalizeQuaternion(Eigen::Quaterniond(Eigen::AngleAxisd(angle, axis.normalized())));
	}

	Eigen::Quaterniond SmallRotation(std::mt19937 &rng, double sigmaRad)
	{
		std::normal_distribution<double> normal(0.0, sigmaRad);
		Eigen::Vector3d axis(normal(rng), normal(rng), normal(rng));
		if (axis.norm() < 1.0e-9)
			return Eigen::Quaterniond::Identity();
		const double angle = normal(rng);
		return NormalizeQuaternion(Eigen::Quaterniond(Eigen::AngleAxisd(angle, axis.normalized())));
	}

	struct FakeTransform
	{
		bool enabled = false;
		Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
		Eigen::Vector3d translationMeters = Eigen::Vector3d::Zero();
		double scale = 1.0;
	};

	struct FakeDevice
	{
		uint32_t id = 0;
		bool isHmd = false;
		bool isTrackingReference = false;
		std::string trackingSystem;
		std::string serial;
	};

	// 模拟两个追踪空间 + 驱动侧 transform 应用（与 ServerTrackedDeviceProvider 的组合顺序一致）。
	class SimulatedVrEnvironment
	{
	public:
		Eigen::Quaterniond trueRotation = Eigen::Quaterniond::Identity();
		Eigen::Vector3d trueTranslation = Eigen::Vector3d::Zero();
		Eigen::Quaterniond heldRotation = Eigen::Quaterniond::Identity();
		Eigen::Vector3d heldTranslation = Eigen::Vector3d::Zero();
		double trueScale = 1.0;

		std::vector<FakeDevice> devices;
		std::map<uint32_t, FakeTransform> transforms;
		std::map<uint32_t, CalibrationPose> generatedDevicePoses;
		bool referenceTrackingValid = true;
		bool targetTrackingValid = true;

		double orientationNoiseSigmaDeg = 0.0;
		double positionNoiseSigmaMeters = 0.0;
		int glitchStartTick = -1;
		int glitchLength = 0;

		// 连续图 8 轨迹模式：用于验证相对时间偏置算法。
		bool smoothMotion = false;
		double motionTime = 0.0;
		double motionPeriodSeconds = 1.8;
		double targetDelaySeconds = 0.0;

		int saveCount = 0;
		int applyProfileCount = 0;
		int transformCommandCount = 0;
		uint64_t tickIndex = 0;

		SimulatedVrEnvironment()
		{
			FakeDevice hmd;
			hmd.id = 0;
			hmd.isHmd = true;
			hmd.trackingSystem = "REF";
			hmd.serial = "HMD0";
			devices.push_back(hmd);

			FakeDevice reference;
			reference.id = 1;
			reference.trackingSystem = "REF";
			reference.serial = "REF1";
			devices.push_back(reference);

			FakeDevice target;
			target.id = 2;
			target.trackingSystem = "TGT";
			target.serial = "TGT2";
			devices.push_back(target);

			FakeDevice targetSecond;
			targetSecond.id = 3;
			targetSecond.trackingSystem = "TGT";
			targetSecond.serial = "TGT3";
			devices.push_back(targetSecond);

			FakeDevice trackingReference;
			trackingReference.id = 4;
			trackingReference.isTrackingReference = true;
			devices.push_back(trackingReference);
		}

		void AdvanceMotion()
		{
			std::mt19937 rng(0x12340000u + static_cast<uint32_t>(tickIndex));
			std::normal_distribution<double> normal(0.0, 1.0);
			const Eigen::Matrix3d trueMatrix = trueRotation.toRotationMatrix();

			CalibrationPose referencePose;
			CalibrationPose rawTargetPose;
			if (smoothMotion)
			{
				const double t = motionTime;
				motionTime += 1.0 / 90.0;
				referencePose = test_helpers::MakeFigureEightPose(t, motionPeriodSeconds);
				const CalibrationPose delayedReference = test_helpers::MakeFigureEightPose(t - targetDelaySeconds, motionPeriodSeconds);
				rawTargetPose.rotation = NormalizeQuaternion(
					trueRotation.conjugate() * delayedReference.rotation * heldRotation);
				rawTargetPose.position =
					(trueMatrix.transpose() *
						(delayedReference.position +
							delayedReference.rotation.toRotationMatrix() * heldTranslation - trueTranslation)) / trueScale;
			}
			else
			{
				const Eigen::Quaterniond refRotation = RandomQuaternion(rng);
				const Eigen::Vector3d refPosition = Eigen::Vector3d(normal(rng) * 0.35, normal(rng) * 0.35, normal(rng) * 0.35);
				referencePose = CalibrationPose(refRotation, refPosition);
				rawTargetPose.rotation = NormalizeQuaternion(trueRotation.conjugate() * referencePose.rotation * heldRotation);
				rawTargetPose.position =
					(trueMatrix.transpose() *
						(referencePose.position + referencePose.rotation.toRotationMatrix() * heldTranslation - trueTranslation)) / trueScale;
			}

			generatedDevicePoses[0] = referencePose;
			generatedDevicePoses[1] = referencePose;

			std::mt19937 noiseRng(0xBEEF0000u + static_cast<uint32_t>(tickIndex));
			const double orientationNoise = orientationNoiseSigmaDeg * kPi / 180.0;
			CalibrationPose noisyReference = referencePose;
			if (orientationNoise > 0.0)
			{
				noisyReference.rotation = NormalizeQuaternion(referencePose.rotation * SmallRotation(noiseRng, orientationNoise));
				std::normal_distribution<double> posNoise(0.0, positionNoiseSigmaMeters);
				noisyReference.position += Eigen::Vector3d(posNoise(noiseRng), posNoise(noiseRng), posNoise(noiseRng));
			}

			CalibrationPose correctedTarget = ApplyDriverTransform(2, rawTargetPose);
			CalibrationPose correctedTargetSecond = correctedTarget;

			if (orientationNoise > 0.0)
			{
				correctedTarget.rotation = NormalizeQuaternion(correctedTarget.rotation * SmallRotation(noiseRng, orientationNoise));
				std::normal_distribution<double> posNoise(0.0, positionNoiseSigmaMeters);
				correctedTarget.position += Eigen::Vector3d(posNoise(noiseRng), posNoise(noiseRng), posNoise(noiseRng));
			}
			if (glitchStartTick >= 0 && static_cast<int>(tickIndex) >= glitchStartTick &&
				static_cast<int>(tickIndex) < glitchStartTick + glitchLength)
			{
				correctedTarget.position += Eigen::Vector3d(0.15, -0.08, 0.11);
				const Eigen::Quaterniond glitch = AxisAngleQuaternion(Eigen::Vector3d(0.4, 0.2, 0.8), 18.0 * kPi / 180.0);
				correctedTarget.rotation = NormalizeQuaternion(glitch * correctedTarget.rotation);
			}

			generatedDevicePoses[2] = correctedTarget;
			generatedDevicePoses[3] = correctedTargetSecond;
			generatedDevicePoses[1] = noisyReference;
			generatedDevicePoses[0] = noisyReference;
			++tickIndex;
		}

		RuntimePoseSnapshot BuildSnapshot() const
		{
			RuntimePoseSnapshot snapshot;
			for (size_t i = 0; i < devices.size(); ++i)
			{
				const FakeDevice &source = devices[i];
				RuntimeDevice device;
				device.id = source.id;
				device.isHmd = source.isHmd;
				device.isTrackingReference = source.isTrackingReference;
				device.trackingSystem = source.trackingSystem;
				device.serial = source.serial;

				if (!source.isTrackingReference)
				{
					if (source.id == 1)
						device.validPose = referenceTrackingValid;
					else if (source.id == 2 || source.id == 3)
						device.validPose = targetTrackingValid && (targetTrackingValid || !source.isHmd);
					else
						device.validPose = true;

					if (device.validPose)
					{
						std::map<uint32_t, CalibrationPose>::const_iterator it = generatedDevicePoses.find(source.id);
						if (it != generatedDevicePoses.end())
							device.pose = it->second;
					}
				}
				snapshot.devices.push_back(device);
			}
			return snapshot;
		}

		void ApplyActions(const CalibrationTickActions &actions)
		{
			for (size_t i = 0; i < actions.transformCommands.size(); ++i)
			{
				const RuntimeTransformCommand &command = actions.transformCommands[i];
				FakeTransform &transform = transforms[command.id];
				transform.enabled = command.enabled;
				transform.rotation = NormalizeQuaternion(command.rotation);
				transform.translationMeters = command.translationMeters;
				transform.scale = command.scale;
				++transformCommandCount;
			}
			if (actions.applyProfile)
				++applyProfileCount;
			if (actions.saveProfile)
				++saveCount;
		}

		CalibrationPose ApplyDriverTransform(uint32_t id, const CalibrationPose &rawPose) const
		{
			std::map<uint32_t, FakeTransform>::const_iterator it = transforms.find(id);
			CalibrationPose result = rawPose;
			if (it == transforms.end() || !it->second.enabled)
				return result;
			const FakeTransform &transform = it->second;
			result.rotation = NormalizeQuaternion(transform.rotation * rawPose.rotation);
			result.position = transform.rotation * (transform.scale * rawPose.position) + transform.translationMeters;
			return result;
		}
	};

	struct SyntheticFixture
	{
		SimulatedVrEnvironment env;
	};

	SyntheticFixture MakeFixture(unsigned seed)
	{
		std::mt19937 rng(seed);
		SyntheticFixture fixture;
		fixture.env.trueRotation = RandomQuaternion(rng);
		fixture.env.trueTranslation = Eigen::Vector3d(0.42, -0.18, 0.55);
		fixture.env.heldRotation = RandomQuaternion(rng);
		fixture.env.heldTranslation = Eigen::Vector3d(0.05, -0.03, 0.02);
		fixture.env.trueScale = 1.1;
		return fixture;
	}

	void InitializeManualContext(CalibrationRuntimeState &ctx, const SimulatedVrEnvironment &env)
	{
		ctx = CalibrationRuntimeState();
		ctx.referenceID = 1;
		ctx.targetID = 2;
		ctx.referenceTrackingSystem = "REF";
		ctx.targetTrackingSystem = "TGT";
		ctx.calibratedScale = env.trueScale;
		ctx.calibrationSpeed = CalibrationRuntimeState::FAST;
	}

	bool RunManualCalibration(
		CalibrationRuntimeState &ctx,
		SimulatedVrEnvironment &env,
		double startTime,
		double tickInterval,
		int maxTicks,
		bool &sawSave,
		int &ticksTaken)
	{
		StartCalibrationCommand(ctx);
		double time = startTime;
		sawSave = false;
		ticksTaken = 0;
		for (int i = 0; i < maxTicks; ++i)
		{
			time += tickInterval;
			env.AdvanceMotion();
			const RuntimePoseSnapshot snapshot = env.BuildSnapshot();
			const CalibrationTickActions actions = ProcessCalibrationTick(ctx, time, snapshot);
			sawSave = sawSave || actions.saveProfile;
			env.ApplyActions(actions);
			++ticksTaken;
			if (ctx.state == CalibrationState::None && ctx.validProfile && i > 5)
				return true;
		}
		return false;
	}

	void TestManualCalibrationWithNoiseAndGlitch()
	{
		SyntheticFixture fixture = MakeFixture(7001);
		SimulatedVrEnvironment &env = fixture.env;
		env.orientationNoiseSigmaDeg = 0.05;
		env.positionNoiseSigmaMeters = 0.0004;
		env.glitchStartTick = 35;
		env.glitchLength = 3;

		CalibrationRuntimeState ctx;
		InitializeManualContext(ctx, env);
		ctx.continuousCalibration = true;
		ctx.continuousReferenceSerial = "OLD-REF";
		ctx.continuousTargetSerial = "OLD-TGT";
		Check(!ctx.validProfile, "manual fixture starts without profile");
		Check(env.saveCount == 0, "manual fixture starts without saves");

		bool sawSave = false;
		int ticks = 0;
		const bool completed = RunManualCalibration(ctx, env, 10.0, 1.0 / 90.0, 400, sawSave, ticks);
		std::cout << "integration manual: completed=" << (completed ? "yes" : "no")
			<< " ticks=" << ticks
			<< " valid=" << (ctx.validProfile ? "yes" : "no")
			<< " rotErrDeg=" << Degrees(RotationAngleRad(ctx.calibratedRotationQuaternion * env.trueRotation.conjugate()))
			<< " transErrMm=" << (ctx.calibratedTranslation - env.trueTranslation * 100.0).norm() * 10.0
			<< " qualityRotDeg=" << ctx.lastQuality.rotationRmsDeg
			<< " qualityPosMm=" << ctx.lastQuality.positionRmsMm
			<< " saves=" << env.saveCount << "\n";

		Check(completed, "manual calibration should complete through controller tick loop");
		Check(ctx.validProfile, "manual calibration sets valid profile");
		Check(sawSave && env.saveCount == 1, "manual calibration requests exactly one profile save");
		Check(ctx.lastCalibrationSucceeded && ctx.hasQualityReport, "manual calibration records quality success");
		Check(ticks >= 100, "manual calibration collects expected sample count before finishing");
		Check(Degrees(RotationAngleRad(ctx.calibratedRotationQuaternion * env.trueRotation.conjugate())) < 1.0, "manual integration rotation error < 1 deg");
		Check((ctx.calibratedTranslation - env.trueTranslation * 100.0).norm() * 10.0 < 8.0, "manual integration translation error < 8 mm");
		Check(std::abs(ctx.calibratedScale - env.trueScale) < 1.0e-9, "manual integration preserves known scale");
		Check(!ctx.continuousCalibration && ctx.continuousReferenceSerial.empty() && ctx.continuousTargetSerial.empty(),
			"new manual calibration disables continuous mode and clears old device bindings");

		const FakeTransform &targetTransform = env.transforms[2];
		Check(targetTransform.enabled, "target device transform enabled after manual calibration");
		Check(std::abs(targetTransform.scale - env.trueScale) < 1.0e-9, "driver target scale equals manual scale");
		Check(Degrees(RotationAngleRad(targetTransform.rotation * env.trueRotation.conjugate())) < 1.0, "driver target rotation matches calibration");
		Check((targetTransform.translationMeters - env.trueTranslation).norm() < 0.008, "driver target translation matches calibration");
		Check(env.transforms[3].enabled, "all target-tracking-system devices receive transform");
		Check(!env.transforms[1].enabled && !env.transforms[0].enabled, "reference devices remain reset/untransformed");
		Check(!ctx.messages.empty(), "manual run logs messages");
		// 进度消息始终不超过 100%。
		for (size_t i = 0; i < ctx.messages.size(); ++i)
		{
			if (ctx.messages[i].type == CalibrationRuntimeState::Message::Progress)
				Check(ctx.messages[i].progress <= ctx.messages[i].target, "progress must not exceed target");
		}
	}

	void TestFailurePreservesOldProfileAndRestoresDriver()
	{
		SyntheticFixture fixture = MakeFixture(7002);
		SimulatedVrEnvironment &env = fixture.env;

		CalibrationRuntimeState ctx;
		InitializeManualContext(ctx, env);
		const Eigen::Quaterniond oldRotation = AxisAngleQuaternion(Eigen::Vector3d(0.2, 0.7, 0.3), 15.0 * kPi / 180.0);
		const Eigen::Vector3d oldTranslationCm(12.0, -7.5, 22.0);
		SetCalibrationRotation(ctx, oldRotation);
		ctx.calibratedTranslation = oldTranslationCm;
		ctx.validProfile = true;
		ctx.state = CalibrationState::None;
		ctx.timeLastScan = 0.0;

		// 初始扫描把旧 profile 应用到驱动模拟；再开始新校准。
		env.AdvanceMotion();
		CalibrationTickActions actions = ProcessCalibrationTick(ctx, 1.0, env.BuildSnapshot());
		env.ApplyActions(actions);
		Check(env.transforms[2].enabled && std::abs(env.transforms[2].rotation.dot(NormalizeQuaternion(oldRotation))) > 0.999999, "old profile applied before retry");

		StartCalibrationCommand(ctx);
		double time = 1.0;
		time += 1.0 / 90.0;
		env.AdvanceMotion();
		actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
		env.ApplyActions(actions);
		Check(ctx.state == CalibrationState::Collecting, "second calibration enters collecting");
		Check(!env.transforms[2].enabled, "begin calibration resets target driver transform");

		// 持续丢失追踪 >1s：新校准失败，不得覆盖旧 profile，并恢复旧驱动 transform。
		env.referenceTrackingValid = false;
		const int previousSaves = env.saveCount;
		for (int i = 0; i < 120; ++i)
		{
			time += 1.0 / 90.0;
			env.AdvanceMotion();
			actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
			env.ApplyActions(actions);
			if (ctx.state == CalibrationState::None)
				break;
		}
		Check(ctx.state == CalibrationState::None, "tracking loss aborts calibration state");
		Check(ctx.validProfile, "failed retry preserves valid old profile");
		Check(env.saveCount == previousSaves, "failed retry does not save profile");
		Check(!ctx.lastCalibrationSucceeded && !ctx.lastFailureReason.empty(), "failed retry records failure reason");
		Check(std::abs(ctx.calibratedRotationQuaternion.dot(oldRotation)) > 0.999999, "failed retry preserves old rotation");
		Check((ctx.calibratedTranslation - oldTranslationCm).norm() < 1.0e-9, "failed retry preserves old translation");
		Check(env.transforms[2].enabled && std::abs(env.transforms[2].rotation.dot(NormalizeQuaternion(oldRotation))) > 0.999999, "failed retry restores old driver transform");
		Check(ctx.lastQuality.inlierCount == 0, "failed retry quality reset on abort");
	}

	void SetupContinuousContext(
		CalibrationRuntimeState &ctx,
		SimulatedVrEnvironment &env,
		const Eigen::Quaterniond &profileRotation,
		const Eigen::Vector3d &profileTranslationMeters)
	{
		ctx = CalibrationRuntimeState();
		ctx.referenceID = 1;
		ctx.targetID = 2;
		ctx.referenceTrackingSystem = "REF";
		ctx.targetTrackingSystem = "TGT";
		ctx.calibratedScale = env.trueScale;
		SetCalibrationRotation(ctx, profileRotation);
		ctx.calibratedTranslation = profileTranslationMeters * 100.0;
		ctx.validProfile = true;
		ctx.state = CalibrationState::None;
		ctx.timeLastScan = 0.0;
		ctx.continuousCalibration = true;
		ctx.continuousReferenceSerial = "REF1";
		ctx.continuousTargetSerial = "TGT2";

		env.AdvanceMotion();
		const CalibrationTickActions actions = ProcessCalibrationTick(ctx, 1.0, env.BuildSnapshot());
		env.ApplyActions(actions);
	}

	void TestContinuousIntegrationNoDriftAndDrift()
	{
		// 1) 当前校准正确：连续模式不得改变现有 profile，且不应保存。
		{
			SyntheticFixture fixture = MakeFixture(7101);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			SetupContinuousContext(ctx, env, env.trueRotation, env.trueTranslation);
			const int initialSaves = env.saveCount;
			const Eigen::Quaterniond initialRotation = ctx.calibratedRotationQuaternion;
			const Eigen::Vector3d initialTranslation = ctx.calibratedTranslation;
			double time = 1.0;
			for (int i = 0; i < 120; ++i)
			{
				time += 1.0 / 30.0;
				env.AdvanceMotion();
				const CalibrationTickActions actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
				env.ApplyActions(actions);
			}
			std::cout << "integration continuous correct: active=" << (ctx.continuousActive ? "yes" : "no")
				<< " savesAdded=" << (env.saveCount - initialSaves)
				<< " status=" << ctx.continuousStatusMessage << "\n";
			Check(ctx.continuousCalibration, "continuous setting remains enabled");
			Check(std::abs(ctx.calibratedRotationQuaternion.dot(initialRotation)) > 0.9999999, "correct continuous profile rotation unchanged");
			Check((ctx.calibratedTranslation - initialTranslation).norm() < 1.0e-7, "correct continuous profile translation unchanged");
			Check(env.saveCount == initialSaves, "correct continuous profile does not save drift");
			Check(!ctx.continuousTelemetry.paused, "continuous runs without pause on correct profile");
		}

		// 2) 当前 profile 轻微漂移：组合 Δ 应逐步降低误差，且保存遵守 >=5s 限频。
		{
			SyntheticFixture fixture = MakeFixture(7102);
			SimulatedVrEnvironment &env = fixture.env;
			const Eigen::Quaterniond errorRotation = AxisAngleQuaternion(Eigen::Vector3d(0.4, 0.6, 0.7), 0.5 * kPi / 180.0);
			const Eigen::Quaterniond driftedRotation = NormalizeQuaternion(errorRotation * env.trueRotation);
			const Eigen::Vector3d driftedTranslation = env.trueTranslation + Eigen::Vector3d(0.01, -0.008, 0.009);

			CalibrationRuntimeState ctx;
			SetupContinuousContext(ctx, env, driftedRotation, driftedTranslation);
			const double initialRotationError = RotationAngleRad(ctx.calibratedRotationQuaternion * env.trueRotation.conjugate());
			const double initialTranslationError = (ctx.calibratedTranslation - env.trueTranslation * 100.0).norm();
			const int initialSaves = env.saveCount;
			double firstSaveTime = -1.0;
			double time = 1.0;
			for (int i = 0; i < 390; ++i) // 13s at 30Hz
			{
				time += 1.0 / 30.0;
				env.AdvanceMotion();
				const CalibrationTickActions actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
				if (actions.saveProfile && firstSaveTime < 0.0)
					firstSaveTime = time;
				env.ApplyActions(actions);
			}
			const double finalRotationError = RotationAngleRad(ctx.calibratedRotationQuaternion * env.trueRotation.conjugate());
			const double finalTranslationError = (ctx.calibratedTranslation - env.trueTranslation * 100.0).norm();
			std::cout << "integration continuous drift: rotErr " << Degrees(initialRotationError) << " -> " << Degrees(finalRotationError)
				<< " deg, transErr " << initialTranslationError * 10.0 << " -> " << finalTranslationError * 10.0
				<< " mm, savesAdded=" << (env.saveCount - initialSaves)
				<< " firstSaveTime=" << firstSaveTime << " status=" << ctx.continuousStatusMessage << "\n";
			Check(ctx.validProfile, "continuous drift keeps valid profile");
			Check(finalRotationError < initialRotationError, "continuous drift reduces rotation error");
			Check(finalTranslationError < initialTranslationError, "continuous drift reduces translation error");
			Check(std::abs(ctx.calibratedScale - env.trueScale) < 1.0e-9, "continuous drift preserves scale");
			Check(env.saveCount > initialSaves, "continuous drift eventually persists update");
			Check(firstSaveTime < 0.0 || firstSaveTime >= 1.0 + 5.0 - 0.2, "continuous persistence respects 5s throttle");
			Check(env.transforms[2].enabled, "continuous updates keep driver transform applied");
			Check(Degrees(RotationAngleRad(env.transforms[2].rotation * env.trueRotation.conjugate())) < 0.5, "continuous driver rotation reflects updated profile");
		}

		// 3) 缺失绑定设备：暂停、不改 profile、不保存。
		{
			SyntheticFixture fixture = MakeFixture(7103);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			SetupContinuousContext(ctx, env, env.trueRotation, env.trueTranslation);
			ctx.continuousTargetSerial = "MISSING-SERIAL";
			ctx.continuousInitialized = false;
			ctx.continuousActive = false;
			ctx.continuous.SetEnabled(false);
			const int initialSaves = env.saveCount;
			const Eigen::Quaterniond initialRotation = ctx.calibratedRotationQuaternion;
			double time = 2.0;
			for (int i = 0; i < 60; ++i)
			{
				time += 1.0 / 30.0;
				env.AdvanceMotion();
				const CalibrationTickActions actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
				env.ApplyActions(actions);
			}
			Check(!ctx.continuousActive, "missing serial pauses continuous mode");
			Check(ctx.continuousTelemetry.paused, "missing serial marks continuous telemetry paused");
			Check(ctx.continuousStatusMessage == Tr(TextId::ContStatusPausedDeviceNotFound), "missing serial shows localized pause status");
			Check(env.saveCount == initialSaves, "missing serial does not save profile");
			Check(std::abs(ctx.calibratedRotationQuaternion.dot(initialRotation)) > 0.9999999, "missing serial leaves profile unchanged");
		}

		// 4) 手动校准/Editing 挂起连续校准。
		{
			SyntheticFixture fixture = MakeFixture(7104);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			SetupContinuousContext(ctx, env, env.trueRotation, env.trueTranslation);
			double time = 1.0;
			time += 1.0 / 30.0;
			env.AdvanceMotion();
			CalibrationTickActions actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
			env.ApplyActions(actions);
			ctx.state = CalibrationState::Editing;
			time += 0.1;
			env.AdvanceMotion();
			actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
			env.ApplyActions(actions);
			Check(!ctx.continuousActive && !ctx.continuousInitialized, "editing suspends continuous calibration");
		}
	}

	void TestContinuousPersistenceAfterNoMoreUpdates()
	{
		SyntheticFixture fixture = MakeFixture(7105);
		SimulatedVrEnvironment &env = fixture.env;
		const Eigen::Quaterniond errorRotation = AxisAngleQuaternion(Eigen::Vector3d(0.3, 0.5, 0.8), 0.5 * kPi / 180.0);
		const Eigen::Quaterniond driftedRotation = NormalizeQuaternion(errorRotation * env.trueRotation);
		const Eigen::Vector3d driftedTranslation = env.trueTranslation + Eigen::Vector3d(0.01, -0.008, 0.009);

		CalibrationRuntimeState ctx;
		SetupContinuousContext(ctx, env, driftedRotation, driftedTranslation);
		double time = 1.0;
		bool sawUpdate = false;
		const int savesBeforeUpdate = env.saveCount;
		for (int i = 0; i < 150 && !sawUpdate; ++i)
		{
			time += 1.0 / 30.0;
			const Eigen::Quaterniond previousRotation = ctx.calibratedRotationQuaternion;
			const Eigen::Vector3d previousTranslation = ctx.calibratedTranslation;
			env.AdvanceMotion();
			const CalibrationTickActions actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
			env.ApplyActions(actions);
			if (std::abs(ctx.calibratedRotationQuaternion.dot(previousRotation)) < 0.9999999 ||
				(ctx.calibratedTranslation - previousTranslation).norm() > 1.0e-9)
			{
				sawUpdate = true;
			}
		}
		Check(sawUpdate, "continuous persistence fixture performs an early update");
		Check(env.saveCount == savesBeforeUpdate, "early update before persist interval is not saved immediately");
		const Eigen::Quaterniond afterUpdateRotation = ctx.calibratedRotationQuaternion;
		const Eigen::Vector3d afterUpdateTranslation = ctx.calibratedTranslation;

		// 更新后让追踪失效（不再产生新样本/新求解），推进到超过 5s 保存间隔仍必须持久化这次更新。
		env.referenceTrackingValid = false;
		env.targetTrackingValid = false;
		while (time < 1.0 + 5.5)
		{
			time += 1.0 / 30.0;
			env.AdvanceMotion();
			const CalibrationTickActions actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
			env.ApplyActions(actions);
		}
		Check(env.saveCount > savesBeforeUpdate, "continuous update is persisted later even when no further update occurs");
		Check(std::abs(ctx.calibratedRotationQuaternion.dot(afterUpdateRotation)) > 0.9999999, "persistence without new updates keeps rotation unchanged");
		Check((ctx.calibratedTranslation - afterUpdateTranslation).norm() < 1.0e-9, "persistence without new updates keeps translation unchanged");
	}

	void TestHmdMismatchDisablesProfile()
	{
		SyntheticFixture fixture = MakeFixture(7201);
		SimulatedVrEnvironment &env = fixture.env;
		CalibrationRuntimeState ctx;
		SetupContinuousContext(ctx, env, env.trueRotation, env.trueTranslation);
		ctx.continuousCalibration = false;
		// 修改 HMD 追踪系统名，模拟换用不同追踪系统的 HMD。
		for (size_t i = 0; i < env.devices.size(); ++i)
		{
			if (env.devices[i].isHmd)
				env.devices[i].trackingSystem = "OTHER";
		}
		env.AdvanceMotion();
		const CalibrationTickActions actions = ProcessCalibrationTick(ctx, 10.0, env.BuildSnapshot());
		env.ApplyActions(actions);
		Check(!ctx.enabled, "HMD tracking system mismatch disables profile");
		bool targetCommandEnabled = false;
		for (size_t i = 0; i < actions.transformCommands.size(); ++i)
		{
			if (actions.transformCommands[i].id == 2 && actions.transformCommands[i].enabled)
				targetCommandEnabled = true;
		}
		Check(!targetCommandEnabled, "disabled profile resets target command even on mismatch");
		Check(!env.transforms[2].enabled, "driver target transform disabled after mismatch");
	}

	void TestProfilePersistenceFromIntegration()
	{
		SyntheticFixture fixture = MakeFixture(7301);
		SimulatedVrEnvironment &env = fixture.env;
		CalibrationRuntimeState ctx;
		InitializeManualContext(ctx, env);
		bool sawSave = false;
		int ticks = 0;
		const bool completed = RunManualCalibration(ctx, env, 20.0, 1.0 / 90.0, 400, sawSave, ticks);
		Check(completed, "profile persistence fixture calibration completes");
		Check(sawSave, "profile persistence fixture saved");

		CalibrationProfileData profile;
		profile.valid = ctx.validProfile;
		profile.referenceTrackingSystem = ctx.referenceTrackingSystem;
		profile.targetTrackingSystem = ctx.targetTrackingSystem;
		profile.rotation = ctx.calibratedRotationQuaternion;
		profile.translationCm = ctx.calibratedTranslation;
		profile.scale = ctx.calibratedScale;
		profile.calibrationSpeed = static_cast<int>(ctx.calibrationSpeed);
		CalibrationProfileSettings settings;
		settings.continuousCalibration = ctx.continuousCalibration;
		settings.referenceDeviceSerial = ctx.continuousReferenceSerial;
		settings.targetDeviceSerial = ctx.continuousTargetSerial;
		// 手动流程使用选择的设备 serial 保存在 UI 侧；这里确认可序列化字段往返。
		settings.continuousCalibration = true;
		settings.referenceDeviceSerial = "REF1";
		settings.targetDeviceSerial = "TGT2";

		std::stringstream stream;
		std::string error;
		Check(SerializeProfiles(profile, settings, stream, &error), "integration profile serializes");
		CalibrationProfileData loadedProfile;
		CalibrationProfileSettings loadedSettings;
		std::stringstream input(stream.str());
		Check(DeserializeProfiles(input, loadedProfile, loadedSettings, &error), "integration profile deserializes");
		Check(loadedProfile.valid, "integration profile valid after roundtrip");
		Check(std::abs(loadedProfile.rotation.dot(profile.rotation)) > 0.999999, "integration profile rotation roundtrip");
		Check((loadedProfile.translationCm - profile.translationCm).norm() < 1.0e-9, "integration profile translation roundtrip");
		Check(std::abs(loadedProfile.scale - profile.scale) < 1.0e-12, "integration profile scale roundtrip");
		Check(loadedSettings.continuousCalibration && loadedSettings.referenceDeviceSerial == "REF1", "integration settings roundtrip");
	}

	struct TimeAlignedRunResult
	{
		bool completed = false;
		double rotationErrorDeg = 0.0;
		double translationErrorMm = 0.0;
		bool temporalAligned = false;
		double estimatedTimeOffsetMs = 0.0;
		std::string logText;
	};

	TimeAlignedRunResult RunFigureEightCalibration(
		CalibrationAlgorithm algorithm,
		unsigned seed,
		double delaySeconds,
		double periodSeconds = 1.8,
		double orientationNoiseSigmaDeg = 0.03)
	{
		SyntheticFixture fixture = MakeFixture(seed);
		SimulatedVrEnvironment &env = fixture.env;
		env.smoothMotion = true;
		env.motionPeriodSeconds = periodSeconds;
		env.targetDelaySeconds = delaySeconds;
		env.orientationNoiseSigmaDeg = orientationNoiseSigmaDeg;
		env.positionNoiseSigmaMeters = 0.0002;

		CalibrationRuntimeState ctx;
		InitializeManualContext(ctx, env);
		ctx.calibrationAlgorithm = algorithm;
		bool sawSave = false;
		int ticks = 0;
		const bool completed = RunManualCalibration(ctx, env, 10.0, 1.0 / 90.0, 400, sawSave, ticks);

		TimeAlignedRunResult result;
		result.completed = completed;
		result.rotationErrorDeg = Degrees(RotationAngleRad(ctx.calibratedRotationQuaternion * env.trueRotation.conjugate()));
		result.translationErrorMm = (ctx.calibratedTranslation - env.trueTranslation * 100.0).norm() * 10.0;
		result.temporalAligned = ctx.lastQuality.temporalAligned;
		result.estimatedTimeOffsetMs = ctx.lastQuality.estimatedTimeOffsetMs;
		for (size_t i = 0; i < ctx.messages.size(); ++i)
		{
			if (ctx.messages[i].type == CalibrationRuntimeState::Message::String)
				result.logText += ctx.messages[i].str;
		}
		return result;
	}

	void TestTimeAlignedAlgorithmIntegration()
	{
		SetLanguagePreference("zh-CN");
		const TimeAlignedRunResult original = RunFigureEightCalibration(
			CalibrationAlgorithm::Original, 7201, 0.04);
		const TimeAlignedRunResult aligned = RunFigureEightCalibration(
			CalibrationAlgorithm::TimeAligned, 7201, 0.04);

		std::cout << "integration time-aligned: original rotErr=" << original.rotationErrorDeg
			<< " transErrMm=" << original.translationErrorMm
			<< " | aligned rotErr=" << aligned.rotationErrorDeg
			<< " transErrMm=" << aligned.translationErrorMm
			<< " temporal=" << (aligned.temporalAligned ? "yes" : "no")
			<< " offsetMs=" << aligned.estimatedTimeOffsetMs << "\n";

		Check(original.completed, "original algorithm completes delayed figure-eight calibration");
		Check(aligned.completed, "time-aligned algorithm completes delayed figure-eight calibration");
		Check(aligned.temporalAligned, "time-aligned algorithm estimates and applies time offset");
		Check(std::abs(aligned.estimatedTimeOffsetMs - 40.0) < 10.0,
			"integration estimated delay close to 40 ms");
		Check(aligned.rotationErrorDeg < 0.8, "integration time-aligned rotation error < 0.8 deg");
		Check(aligned.translationErrorMm < 5.0, "integration time-aligned translation error < 5 mm");
		Check(aligned.rotationErrorDeg < original.rotationErrorDeg,
			"integration time-aligned rotation error improves over original");
		Check(aligned.logText.find(Tr(TextId::LogMoveSlowlyTip)) != std::string::npos,
			"calibration log warns user not to move too fast");
		Check(aligned.logText.find(Tr(TextId::LogStartTimeAligned)) != std::string::npos,
			"calibration log reports time-aligned algorithm");

		// 负延迟（参考滞后、目标超前）端到端验证。
		const TimeAlignedRunResult negativeAligned = RunFigureEightCalibration(
			CalibrationAlgorithm::TimeAligned, 7202, -0.04);
		Check(negativeAligned.completed, "negative-delay time-aligned calibration completes");
		Check(negativeAligned.temporalAligned, "negative-delay triggers temporal alignment");
		Check(std::abs(negativeAligned.estimatedTimeOffsetMs - (-40.0)) < 10.0,
			"integration estimated negative delay close to -40 ms");
		Check(negativeAligned.rotationErrorDeg < 0.8, "integration negative-delay rotation error < 0.8 deg");
		Check(negativeAligned.translationErrorMm < 5.0, "integration negative-delay translation error < 5 mm");
		Check(negativeAligned.logText.find("目标超前") != std::string::npos,
			"negative-delay calibration log reports target leading");

		// 零延迟慢速带噪端到端验证：应安全回退至原始算法。
		const TimeAlignedRunResult zeroAligned = RunFigureEightCalibration(
			CalibrationAlgorithm::TimeAligned, 7203, 0.0, 3.0, 0.08);
		Check(zeroAligned.completed, "zero-delay slow noisy calibration completes");
		Check(!zeroAligned.temporalAligned, "zero-delay slow noisy falls back to original");
		Check(zeroAligned.rotationErrorDeg < 0.3, "zero-delay fallback rotation error < 0.3 deg");
		Check(zeroAligned.logText.find(Tr(TextId::LogTimeOffsetFallback)) != std::string::npos,
			"zero-delay fallback log reports falling back to original algorithm");

		// 英文环境下日志与 Clear() 保留语言偏好验证。
		SetLanguagePreference("en");
		const TimeAlignedRunResult enAligned = RunFigureEightCalibration(
			CalibrationAlgorithm::TimeAligned, 7201, 0.04);
		Check(enAligned.completed, "English time-aligned calibration completes");
		Check(enAligned.logText.find(Tr(TextId::LogStartTimeAligned)) != std::string::npos,
			"English calibration log reports time-aligned algorithm");
		CalibrationRuntimeState clearCtx;
		clearCtx.languagePreference = "ja";
		clearCtx.validProfile = true;
		clearCtx.Clear();
		Check(clearCtx.languagePreference == "ja", "Clear preserves user language preference");
		SetLanguagePreference("zh-CN");
	}

	void StepManualPose(
		CalibrationRuntimeState &ctx,
		SimulatedVrEnvironment &env,
		double time,
		const CalibrationPose &refPose)
	{
		const Eigen::Matrix3d trueMatrix = env.trueRotation.toRotationMatrix();
		CalibrationPose rawTargetPose;
		rawTargetPose.rotation = NormalizeQuaternion(
			env.trueRotation.conjugate() * refPose.rotation * env.heldRotation);
		rawTargetPose.position =
			(trueMatrix.transpose() *
				(refPose.position + refPose.rotation.toRotationMatrix() * env.heldTranslation - env.trueTranslation)) /
			env.trueScale;

		env.generatedDevicePoses[0] = refPose;
		env.generatedDevicePoses[1] = refPose;
		env.generatedDevicePoses[2] = env.ApplyDriverTransform(2, rawTargetPose);
		env.generatedDevicePoses[3] = env.generatedDevicePoses[2];

		const CalibrationTickActions actions = ProcessCalibrationTick(ctx, time, env.BuildSnapshot());
		env.ApplyActions(actions);
	}

	void TestLiveTelemetryAndGuidance()
	{
		// 1. 静止 -> 过快 -> 单轴角度不足 -> 追踪丢失
		{
			SyntheticFixture fixture = MakeFixture(8301);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			StartCalibrationCommand(ctx);

			const double dt = 1.0 / 90.0;
			double t = 1.0;
			const CalibrationPose staticPose = test_helpers::MakeFigureEightPose(0.0, 2.2);
			for (int i = 0; i < 80; ++i)
			{
				StepManualPose(ctx, env, t, staticPose);
				t += dt;
			}
			Check(ctx.liveTelemetry.active, "telemetry active during collection");
			Check(ctx.liveTelemetry.speedState == CalibrationSpeedState::TooSlow,
				"stationary motion reports TooSlow");
			Check(ctx.liveTelemetry.guidance == CalibrationGuidance::MoveTooSlow,
				"stationary motion triggers MoveTooSlow guidance");

			// 高速旋转（~320 deg/s）应触发 MoveTooFast。
			for (int i = 0; i < 20; ++i)
			{
				const double angle = static_cast<double>(i) * (3.5 * kPi / 180.0);
				CalibrationPose fastPose(
					AxisAngleQuaternion(Eigen::Vector3d::UnitY(), angle),
					Eigen::Vector3d(0.1 * std::sin(angle), 0.0, 0.0));
				StepManualPose(ctx, env, t, fastPose);
				t += dt;
			}
			Check(ctx.liveTelemetry.speedState == CalibrationSpeedState::TooFast,
				"fast motion reports TooFast");
			Check(ctx.liveTelemetry.guidance == CalibrationGuidance::MoveTooFast,
				"fast motion triggers MoveTooFast guidance");

			// 目标设备丢失追踪应立即进入 TrackingLost 引导。
			env.targetTrackingValid = false;
			StepManualPose(ctx, env, t, test_helpers::MakeFigureEightPose(0.5, 3.2));
			Check(!ctx.liveTelemetry.targetTracking && ctx.liveTelemetry.referenceTracking,
				"telemetry tracks per-device tracking state");
			Check(ctx.liveTelemetry.guidance == CalibrationGuidance::TrackingLost,
				"tracking loss triggers TrackingLost guidance");
			Check(ctx.liveTelemetry.guidanceTitle == Tr(TextId::GuidanceTrackingLostTargetTitle),
				"TrackingLost guidance identifies missing target device");
		}

		// 1b. 独立会话只绕单一轴来回转动，累积超过 35% 样本，应触发 NeedMoreAngles。
		{
			SyntheticFixture fixture = MakeFixture(8304);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			StartCalibrationCommand(ctx);

			const double dt = 1.0 / 90.0;
			double t = 1.0;
			for (int i = 0; i < 85; ++i)
			{
				const double angle = 0.8 * std::sin(static_cast<double>(i) * 0.015);
				CalibrationPose singleAxisPose(
					AxisAngleQuaternion(Eigen::Vector3d::UnitZ(), angle),
					Eigen::Vector3d::Zero());
				StepManualPose(ctx, env, t, singleAxisPose);
				t += dt;
			}
			Check(ctx.liveTelemetry.collectedSamples >= 35, "single-axis motion collected enough samples for angle check");
			Check(!ctx.liveTelemetry.coverageSufficient, "single-axis motion has insufficient coverage");
			Check(ctx.liveTelemetry.coverageProgress < 1.0, "insufficient coverage keeps progress below 100%");
			Check(ctx.liveTelemetry.guidance == CalibrationGuidance::NeedMoreAngles,
				"single-axis motion triggers NeedMoreAngles guidance");
		}

		// 1c. 纯线性平移（无旋转）不应增加样本，且速度判定应为 TooSlow。
		{
			SyntheticFixture fixture = MakeFixture(8305);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			StartCalibrationCommand(ctx);

			const double dt = 1.0 / 90.0;
			double t = 1.0;
			const Eigen::Quaterniond fixedRot = AxisAngleQuaternion(Eigen::Vector3d::UnitY(), 0.25);
			for (int i = 0; i < 80; ++i)
			{
				CalibrationPose translatePose(
					fixedRot,
					Eigen::Vector3d(0.30 * static_cast<double>(i) * dt, 0.0, 0.0));
				StepManualPose(ctx, env, t, translatePose);
				t += dt;
			}
			Check(ctx.liveTelemetry.collectedSamples <= 1,
				"pure translation without rotation does not accumulate samples");
			Check(ctx.liveTelemetry.speedState == CalibrationSpeedState::TooSlow,
				"pure translation without rotation reports TooSlow");
			Check(ctx.liveTelemetry.guidance == CalibrationGuidance::MoveTooSlow,
				"pure translation without rotation triggers MoveTooSlow guidance");
		}

		// 2. 正常缓慢画 8 字 -> 采集节奏良好 -> 覆盖达标 -> 校准完成。
		{
			SyntheticFixture fixture = MakeFixture(8302);
			SimulatedVrEnvironment &env = fixture.env;
			env.smoothMotion = true;
			env.motionPeriodSeconds = 3.2;
			env.orientationNoiseSigmaDeg = 0.03;
			env.positionNoiseSigmaMeters = 0.0002;

			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			StartCalibrationCommand(ctx);

			bool sawCollectingGood = false;
			bool sawCoverageReady = false;
			bool progressConsistentWhenReady = true;
			double t = 5.0;
			for (int tick = 0; tick < 300; ++tick)
			{
				env.AdvanceMotion();
				const CalibrationTickActions actions = ProcessCalibrationTick(ctx, t, env.BuildSnapshot());
				env.ApplyActions(actions);
				if (ctx.liveTelemetry.guidance == CalibrationGuidance::CollectingSamples)
					sawCollectingGood = true;
				if (ctx.liveTelemetry.coverageSufficient)
				{
					sawCoverageReady = true;
					if (ctx.liveTelemetry.coverageProgress < 1.0 - 1.0e-6)
						progressConsistentWhenReady = false;
				}
				if (ctx.state == CalibrationState::None)
					break;
				t += 1.0 / 90.0;
			}
			Check(sawCollectingGood, "normal figure-eight enters CollectingSamples guidance");
			Check(sawCoverageReady, "normal figure-eight reaches sufficient coverage");
			Check(progressConsistentWhenReady, "coverageSufficient implies coverageProgress == 1.0");
			Check(ctx.validProfile && ctx.liveTelemetry.guidance == CalibrationGuidance::Succeeded,
				"completed calibration sets Succeeded telemetry guidance");
			Check(!ctx.liveTelemetry.active, "completed calibration marks telemetry inactive");
		}

		// 3. 取消校准应立刻退出采集并恢复原有效校准 transform。
		{
			SyntheticFixture fixture = MakeFixture(8303);
			SimulatedVrEnvironment &env = fixture.env;
			env.smoothMotion = true;
			env.motionPeriodSeconds = 2.0;

			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			SetCalibrationRotation(ctx, env.trueRotation);
			ctx.calibratedTranslation = env.trueTranslation * 100.0;
			ctx.validProfile = true;

			StartCalibrationCommand(ctx);
			double t = 2.0;
			for (int tick = 0; tick < 20; ++tick)
			{
				env.AdvanceMotion();
				const CalibrationTickActions actions = ProcessCalibrationTick(ctx, t, env.BuildSnapshot());
				env.ApplyActions(actions);
				t += 1.0 / 90.0;
			}
			Check(!env.transforms[2].enabled, "collection resets target transform while running");

			CancelCalibrationCommand(ctx);
			Check(ctx.state == CalibrationState::None, "cancel returns state to None");
			Check(!ctx.liveTelemetry.active, "cancel marks telemetry inactive");

			env.AdvanceMotion();
			const CalibrationTickActions restoreActions = ProcessCalibrationTick(ctx, t, env.BuildSnapshot());
			env.ApplyActions(restoreActions);
			Check(restoreActions.applyProfile && env.transforms[2].enabled,
				"next tick after cancel immediately restores previous target transform");
		}

		// 4. Begin 阶段目标设备未就绪直接中止并正确设置失败终态。
		{
			SyntheticFixture fixture = MakeFixture(8306);
			SimulatedVrEnvironment &env = fixture.env;
			env.targetTrackingValid = false;

			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			StartCalibrationCommand(ctx);
			StepManualPose(ctx, env, 1.0, test_helpers::MakeFigureEightPose(0.0, 2.0));

			Check(ctx.state == CalibrationState::None, "Begin failure returns state to None");
			Check(!ctx.liveTelemetry.active, "Begin failure marks telemetry inactive");
			Check(ctx.liveTelemetry.guidance == CalibrationGuidance::Failed,
				"Begin failure sets Failed telemetry guidance");
			Check(!ctx.lastCalibrationSucceeded && ctx.hasQualityReport,
				"Begin failure records failed quality report");
		}

		// 5. 采集中途持续丢失追踪超过超时窗口后进入 Failed 终态。
		{
			SyntheticFixture fixture = MakeFixture(8307);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			StartCalibrationCommand(ctx);

			const double dt = 1.0 / 90.0;
			double t = 1.0;
			for (int i = 0; i < 15; ++i)
			{
				StepManualPose(ctx, env, t, test_helpers::MakeFigureEightPose(static_cast<double>(i) * dt, 2.5));
				t += dt;
			}
			env.targetTrackingValid = false;
			for (int i = 0; i < 120 && ctx.state != CalibrationState::None; ++i)
			{
				StepManualPose(ctx, env, t, test_helpers::MakeFigureEightPose(0.5, 2.5));
				t += dt;
			}
			Check(ctx.state == CalibrationState::None, "persistent tracking loss terminates calibration");
			Check(!ctx.liveTelemetry.active, "persistent tracking loss marks telemetry inactive");
			Check(ctx.liveTelemetry.guidance == CalibrationGuidance::Failed,
				"persistent tracking loss sets Failed guidance");
			Check(!ctx.lastCalibrationSucceeded, "persistent tracking loss marks calibration failed");
		}
	}

	void TestRememberedDeviceRecording()
	{
		// 1. 手动校准成功且 rememberLastDevices=true：记录本次校准设备。
		{
			SyntheticFixture fixture = MakeFixture(8401);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			ctx.rememberLastDevices = true;
			bool sawSave = false;
			int ticks = 0;
			const bool completed = RunManualCalibration(ctx, env, 10.0, 1.0 / 90.0, 400, sawSave, ticks);
			Check(completed && sawSave, "remembered device fixture manual calibration completes");
			Check(ctx.lastReferenceTrackingSystem == "REF" && ctx.lastReferenceDeviceSerial == "REF1",
				"manual calibration remembers reference device");
			Check(ctx.lastTargetTrackingSystem == "TGT" && ctx.lastTargetDeviceSerial == "TGT2",
				"manual calibration remembers target device");
			Check(ctx.pendingCalibrationReferenceSerial.empty() && ctx.pendingCalibrationTargetSerial.empty(),
				"pending calibration device serials cleared after success");

			// Clear() 清除校准参数后仍保留记忆开关与上次校准设备。
			ctx.Clear();
			Check(ctx.rememberLastDevices, "Clear preserves rememberLastDevices");
			Check(ctx.lastReferenceTrackingSystem == "REF" && ctx.lastReferenceDeviceSerial == "REF1",
				"Clear preserves last remembered reference device");
			Check(ctx.lastTargetTrackingSystem == "TGT" && ctx.lastTargetDeviceSerial == "TGT2",
				"Clear preserves last remembered target device");
		}

		// 2. 校准失败或取消不覆盖已有记忆设备。
		{
			SyntheticFixture fixture = MakeFixture(8402);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			ctx.rememberLastDevices = true;
			ctx.lastReferenceTrackingSystem = "OLD_REF_SYS";
			ctx.lastReferenceDeviceSerial = "OLD_REF_SER";
			ctx.lastTargetTrackingSystem = "OLD_TGT_SYS";
			ctx.lastTargetDeviceSerial = "OLD_TGT_SER";

			env.targetTrackingValid = false;
			StartCalibrationCommand(ctx);
			StepManualPose(ctx, env, 1.0, test_helpers::MakeFigureEightPose(0.0, 2.0));
			Check(ctx.lastReferenceDeviceSerial == "OLD_REF_SER" && ctx.lastTargetDeviceSerial == "OLD_TGT_SER",
				"Begin failure preserves existing remembered devices");

			env.targetTrackingValid = true;
			StartCalibrationCommand(ctx);
			StepManualPose(ctx, env, 2.0, test_helpers::MakeFigureEightPose(0.1, 2.0));
			CancelCalibrationCommand(ctx);
			Check(ctx.lastReferenceDeviceSerial == "OLD_REF_SER" && ctx.lastTargetDeviceSerial == "OLD_TGT_SER",
				"Cancel calibration preserves existing remembered devices");
			Check(ctx.pendingCalibrationReferenceSerial.empty() && ctx.pendingCalibrationTargetSerial.empty(),
				"Cancel clears pending calibration devices");
		}

		// 3. rememberLastDevices=false 时校准成功不覆盖旧记忆设备。
		{
			SyntheticFixture fixture = MakeFixture(8403);
			SimulatedVrEnvironment &env = fixture.env;
			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			ctx.rememberLastDevices = false;
			ctx.lastReferenceTrackingSystem = "KEEP_REF_SYS";
			ctx.lastReferenceDeviceSerial = "KEEP_REF_SER";
			ctx.lastTargetTrackingSystem = "KEEP_TGT_SYS";
			ctx.lastTargetDeviceSerial = "KEEP_TGT_SER";

			bool sawSave = false;
			int ticks = 0;
			const bool completed = RunManualCalibration(ctx, env, 10.0, 1.0 / 90.0, 400, sawSave, ticks);
			Check(completed, "disabled memory calibration completes");
			Check(ctx.lastReferenceTrackingSystem == "KEEP_REF_SYS" && ctx.lastReferenceDeviceSerial == "KEEP_REF_SER",
				"disabled memory preserves old reference device");
			Check(ctx.lastTargetTrackingSystem == "KEEP_TGT_SYS" && ctx.lastTargetDeviceSerial == "KEEP_TGT_SER",
				"disabled memory preserves old target device");
		}

		// 4. 启动持续校准时，开启记忆则更新记忆设备，关闭记忆则不覆盖。
		{
			CalibrationRuntimeState ctx;
			ctx.validProfile = true;
			ctx.referenceTrackingSystem = "REF";
			ctx.targetTrackingSystem = "TGT";
			ctx.rememberLastDevices = true;
			StartContinuousCalibrationCommand(ctx, "CONT-REF-1", "CONT-TGT-2");
			Check(ctx.lastReferenceTrackingSystem == "REF" && ctx.lastReferenceDeviceSerial == "CONT-REF-1",
				"continuous calibration start updates remembered reference device");
			Check(ctx.lastTargetTrackingSystem == "TGT" && ctx.lastTargetDeviceSerial == "CONT-TGT-2",
				"continuous calibration start updates remembered target device");

			ctx.rememberLastDevices = false;
			StartContinuousCalibrationCommand(ctx, "CONT-REF-3", "CONT-TGT-4");
			Check(ctx.lastReferenceDeviceSerial == "CONT-REF-1" && ctx.lastTargetDeviceSerial == "CONT-TGT-2",
				"continuous calibration with memory disabled preserves previous remembered devices");
		}

		// 5. 若某侧设备序列号为空（异常驱动），不得用空串覆盖原有有效记忆设备。
		{
			SyntheticFixture fixture = MakeFixture(8404);
			SimulatedVrEnvironment &env = fixture.env;
			env.devices[2].serial.clear(); // 目标设备 TGT2 序列号为空

			CalibrationRuntimeState ctx;
			InitializeManualContext(ctx, env);
			ctx.rememberLastDevices = true;
			ctx.lastReferenceTrackingSystem = "OLD_REF_SYS";
			ctx.lastReferenceDeviceSerial = "OLD_REF_SER";
			ctx.lastTargetTrackingSystem = "KEEP_TGT_SYS";
			ctx.lastTargetDeviceSerial = "KEEP_TGT_SER";

			bool sawSave = false;
			int ticks = 0;
			const bool completed = RunManualCalibration(ctx, env, 10.0, 1.0 / 90.0, 400, sawSave, ticks);
			Check(completed, "calibration with empty target serial completes");
			Check(ctx.lastReferenceTrackingSystem == "REF" && ctx.lastReferenceDeviceSerial == "REF1",
				"non-empty reference device serial updates remembered reference");
			Check(ctx.lastTargetTrackingSystem == "KEEP_TGT_SYS" && ctx.lastTargetDeviceSerial == "KEEP_TGT_SER",
				"empty target device serial must not overwrite existing remembered target");
		}
	}
}

int main()
{
	TestManualCalibrationWithNoiseAndGlitch();
	TestFailurePreservesOldProfileAndRestoresDriver();
	TestContinuousIntegrationNoDriftAndDrift();
	TestContinuousPersistenceAfterNoMoreUpdates();
	TestHmdMismatchDisablesProfile();
	TestProfilePersistenceFromIntegration();
	TestTimeAlignedAlgorithmIntegration();
	TestLiveTelemetryAndGuidance();
	TestRememberedDeviceRecording();

	if (g_failures != 0)
	{
		std::cerr << g_failures << " integration test(s) failed\n";
		return 1;
	}
	std::cout << "All calibration integration tests passed\n";
	return 0;
}
