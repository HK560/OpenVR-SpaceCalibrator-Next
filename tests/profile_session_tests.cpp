#include "CalibrationMath.h"
#include "CalibrationProfile.h"
#include "CalibrationSession.h"
#include "ContinuousCalibration.h"

#include <Eigen/Dense>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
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
		const Eigen::Vector3d normalized = axis.normalized();
		return NormalizeQuaternion(Eigen::Quaterniond(Eigen::AngleAxisd(angle, normalized)));
	}

	void TestProfileSerialization()
	{
		CalibrationProfileData profile;
		profile.valid = true;
		profile.referenceTrackingSystem = "oculus";
		profile.targetTrackingSystem = "lighthouse";
		profile.rotation = NormalizeQuaternion(Eigen::Quaterniond(Eigen::AngleAxisd(0.7, Eigen::Vector3d(0.2, 0.9, 0.1).normalized())));
		profile.translationCm = Eigen::Vector3d(12.5, -4.25, 30.0);
		profile.scale = 1.05;
		profile.calibrationSpeed = 2;
		profile.chaperone.valid = true;
		profile.chaperone.autoApply = false;
		profile.chaperone.playSpaceSize = { 2.0f, 1.5f };
		profile.chaperone.standingCenter.assign(12, 0.25f);
		profile.chaperone.geometry.assign(24, 1.5f);

		CalibrationProfileSettings settings;
		settings.continuousCalibration = true;
		settings.referenceDeviceSerial = "REF-001";
		settings.targetDeviceSerial = "TGT-002";
		settings.calibrationAlgorithm = CalibrationAlgorithm::TimeAligned;
		settings.language = "ja";
		settings.rememberLastDevices = false;
		settings.lastReferenceTrackingSystem = "oculus";
		settings.lastReferenceDeviceSerial = "LAST-REF-1";
		settings.lastTargetTrackingSystem = "lighthouse";
		settings.lastTargetDeviceSerial = "LAST-TGT-2";

		std::stringstream stream;
		std::string error;
		Check(SerializeProfiles(profile, settings, stream, &error), "serialize valid profile");
		const std::string json = stream.str();
		Check(json.find("rotation_quaternion") != std::string::npos, "new profile writes quaternion");
		Check(json.find("\"valid\"") != std::string::npos, "new profile writes valid flag");

		std::stringstream input(json);
		CalibrationProfileData parsedProfile;
		CalibrationProfileSettings parsedSettings;
		Check(DeserializeProfiles(input, parsedProfile, parsedSettings, &error), "deserialize valid profile");
		Check(parsedProfile.valid, "parsed profile valid");
		Check(parsedProfile.referenceTrackingSystem == profile.referenceTrackingSystem, "parsed reference system");
		Check(parsedProfile.targetTrackingSystem == profile.targetTrackingSystem, "parsed target system");
		Check(std::abs(parsedProfile.rotation.dot(profile.rotation)) > 0.999999, "parsed quaternion matches");
		Check((parsedProfile.translationCm - profile.translationCm).norm() < 1.0e-9, "parsed translation matches");
		Check(std::abs(parsedProfile.scale - 1.05) < 1.0e-9, "parsed scale matches");
		Check(parsedProfile.calibrationSpeed == 2, "parsed calibration speed");
		Check(parsedProfile.chaperone.valid && !parsedProfile.chaperone.autoApply, "parsed chaperone flags");
		Check(parsedProfile.chaperone.geometry.size() == 24, "parsed chaperone geometry");
		Check(parsedSettings.continuousCalibration, "parsed continuous setting");
		Check(parsedSettings.referenceDeviceSerial == "REF-001", "parsed reference serial");
		Check(parsedSettings.targetDeviceSerial == "TGT-002", "parsed target serial");
		Check(parsedSettings.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned, "parsed time-aligned algorithm setting");
		Check(parsedSettings.language == "ja", "parsed language setting");
		Check(!parsedSettings.rememberLastDevices, "parsed remember_last_devices false");
		Check(parsedSettings.lastReferenceTrackingSystem == "oculus", "parsed last reference tracking system");
		Check(parsedSettings.lastReferenceDeviceSerial == "LAST-REF-1", "parsed last reference serial");
		Check(parsedSettings.lastTargetTrackingSystem == "lighthouse", "parsed last target tracking system");
		Check(parsedSettings.lastTargetDeviceSerial == "LAST-TGT-2", "parsed last target serial");

		// 旧格式只有 Euler 字段。
		const std::string legacyJson =
			"[{\"reference_tracking_system\":\"oculus\",\"target_tracking_system\":\"lighthouse\","
			"\"roll\":10.0,\"yaw\":20.0,\"pitch\":30.0,\"x\":1.0,\"y\":2.0,\"z\":3.0,"
			"\"scale\":1.0,\"calibration_speed\":1.0}]";
		std::stringstream legacyInput(legacyJson);
		Check(DeserializeProfiles(legacyInput, parsedProfile, parsedSettings, &error), "deserialize legacy profile");
		Check(parsedProfile.valid, "legacy profile valid");
		const Eigen::Quaterniond expectedLegacy = QuaternionFromEulerAngles(Eigen::Vector3d(10.0, 20.0, 30.0));
		Check(std::abs(parsedProfile.rotation.dot(expectedLegacy)) > 0.999999, "legacy Euler fallback matches");
		Check(parsedProfile.calibrationSpeed == 1, "legacy speed parsed");
		Check(!parsedSettings.continuousCalibration, "legacy settings default off");
		Check(parsedSettings.language == "auto", "legacy settings default language auto");
		Check(parsedSettings.rememberLastDevices, "legacy settings default remember_last_devices true");
		Check(parsedSettings.lastReferenceTrackingSystem.empty() && parsedSettings.lastReferenceDeviceSerial.empty(),
			"legacy settings default empty remembered reference");
		Check(parsedSettings.lastTargetTrackingSystem.empty() && parsedSettings.lastTargetDeviceSerial.empty(),
			"legacy settings default empty remembered target");

		// 非法四元数回退到 Euler。
		const std::string badQuaternionJson =
			"[{\"reference_tracking_system\":\"a\",\"target_tracking_system\":\"b\","
			"\"roll\":0.0,\"yaw\":0.0,\"pitch\":0.0,\"x\":0.0,\"y\":0.0,\"z\":0.0,"
			"\"rotation_quaternion\":[0,0,0,0]}]";
		std::stringstream badInput(badQuaternionJson);
		Check(DeserializeProfiles(badInput, parsedProfile, parsedSettings, &error), "deserialize bad quaternion profile");
		Check(parsedProfile.valid, "bad quaternion falls back to Euler");
		Check(std::abs(std::abs(parsedProfile.rotation.w()) - 1.0) < 1.0e-9, "fallback quaternion identity");

		// settings-only 清除语义。
		CalibrationProfileData cleared;
		cleared.valid = false;
		CalibrationProfileSettings clearedSettings;
		clearedSettings.continuousCalibration = false;
		clearedSettings.referenceDeviceSerial = "R";
		clearedSettings.targetDeviceSerial = "T";
		clearedSettings.calibrationAlgorithm = CalibrationAlgorithm::TimeAligned;
		clearedSettings.language = "zh-TW";
		clearedSettings.rememberLastDevices = true;
		clearedSettings.lastReferenceTrackingSystem = "oculus";
		clearedSettings.lastReferenceDeviceSerial = "KEEP-REF";
		clearedSettings.lastTargetTrackingSystem = "lighthouse";
		clearedSettings.lastTargetDeviceSerial = "KEEP-TGT";
		std::stringstream clearedStream;
		Check(SerializeProfiles(cleared, clearedSettings, clearedStream, &error), "serialize cleared settings-only");
		std::stringstream clearedInput(clearedStream.str());
		Check(DeserializeProfiles(clearedInput, parsedProfile, parsedSettings, &error), "deserialize settings-only");
		Check(!parsedProfile.valid, "settings-only has no valid profile");
		Check(parsedSettings.referenceDeviceSerial == "R" && parsedSettings.targetDeviceSerial == "T", "settings-only keeps serials");
		Check(parsedSettings.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned, "settings-only keeps selected algorithm");
		Check(parsedSettings.language == "zh-TW", "settings-only keeps language preference");
		Check(parsedSettings.rememberLastDevices, "settings-only keeps remember_last_devices");
		Check(parsedSettings.lastReferenceTrackingSystem == "oculus" && parsedSettings.lastReferenceDeviceSerial == "KEEP-REF",
			"settings-only keeps last remembered reference device");
		Check(parsedSettings.lastTargetTrackingSystem == "lighthouse" && parsedSettings.lastTargetDeviceSerial == "KEEP-TGT",
			"settings-only keeps last remembered target device");

		// 非法 language 值回退 auto，欧洲语言可正确往返。
		const std::string badLangJson =
			"[{\"type\":\"settings\",\"continuous_calibration\":false,\"language\":\"xx-INVALID\"}]";
		std::stringstream badLangInput(badLangJson);
		Check(DeserializeProfiles(badLangInput, parsedProfile, parsedSettings, &error), "invalid language parses safely");
		Check(parsedSettings.language == "auto", "invalid language falls back to auto");

		const std::string ruLangJson =
			"[{\"type\":\"settings\",\"continuous_calibration\":false,\"language\":\"ru-RU\"}]";
		std::stringstream ruLangInput(ruLangJson);
		Check(DeserializeProfiles(ruLangInput, parsedProfile, parsedSettings, &error), "Russian language parses");
		Check(parsedSettings.language == "ru", "ru-RU normalizes to ru on load");

		// 损坏 JSON 不崩溃。
		std::stringstream corruptInput("{not json");
		Check(!DeserializeProfiles(corruptInput, parsedProfile, parsedSettings, &error), "corrupt json returns false");
		Check(error.find("parse") != std::string::npos || !error.empty(), "corrupt json error populated");

		// 只含四元数、缺少旧 Euler 字段的新 profile 仍可加载。
		const std::string quaternionOnlyJson =
			"[{\"reference_tracking_system\":\"a\",\"target_tracking_system\":\"b\","
			"\"x\":1.0,\"y\":2.0,\"z\":3.0,\"valid\":true,"
			"\"rotation_quaternion\":[1,0,0,0]}]";
		std::stringstream quaternionOnlyInput(quaternionOnlyJson);
		Check(DeserializeProfiles(quaternionOnlyInput, parsedProfile, parsedSettings, &error), "quaternion-only profile parses");
		Check(parsedProfile.valid && std::abs(parsedProfile.rotation.w() - 1.0) < 1.0e-9, "quaternion-only profile rotation valid");

		// 非法非有限值/零范数四元数不得写入 JSON。
		CalibrationProfileData invalidProfile = profile;
		invalidProfile.rotation = Eigen::Quaterniond(0.0, 0.0, 0.0, 0.0);
		std::stringstream invalidStream;
		Check(!SerializeProfiles(invalidProfile, settings, invalidStream, &error), "zero quaternion profile rejected on serialize");
		invalidProfile = profile;
		invalidProfile.translationCm(0) = std::numeric_limits<double>::quiet_NaN();
		Check(!SerializeProfiles(invalidProfile, settings, invalidStream, &error), "NaN translation profile rejected on serialize");
	}

	CalibrationPose MakeRotatingPose(double angle)
	{
		const Eigen::Vector3d axis = Eigen::Vector3d(0.2, 1.0, 0.3).normalized();
		return CalibrationPose(AxisAngleQuaternion(axis, angle), Eigen::Vector3d(std::cos(angle) * 0.2, 0.1, std::sin(angle) * 0.2));
	}

	void TestSessionLifecycle()
	{
		CalibrationSession session;
		CalibrationSessionConfig config;
		config.sampleBudget = 20;
		config.sampleIntervalSeconds = 1.0 / 90.0;
		config.maxTrackingLossSeconds = 1.0;
		config.maxDurationSeconds = 30.0;
		config.minSampleAngleRad = 0.004363323;
		config.solveRetryIntervalSeconds = 0.25;

		session.Start(1.0, 20, 1.0, config);
		Check(session.IsActive(), "session active after start");
		Check(session.ProgressCurrent() == 0 && session.ProgressTarget() == 20, "initial progress");

		double now = 1.0;
		int accepted = 0;
		bool shouldSolve = false;
		for (int i = 0; i < 40; ++i)
		{
			now += 1.0 / 90.0;
			const double angle = i * 0.03;
			const CalibrationPose ref = MakeRotatingPose(angle);
			const CalibrationPose tgt = MakeRotatingPose(angle + 0.2);
			const CalibrationSessionUpdate update = session.OnPose(now, true, true, ref, tgt);
			if (update.sampleAccepted)
				++accepted;
			if (update.shouldSolve)
				shouldSolve = true;
			Check(session.ProgressCurrent() >= 0 && session.ProgressCurrent() <= session.ProgressTarget(), "progress bounded");
		}
		Check(accepted >= 20, "session accepted samples");
		Check(shouldSolve, "session requests solve once buffer full");
		Check(session.IsBufferFull(), "session buffer full");
		Check(session.RetainedCount() <= 20, "session rolling buffer bounded");

		// 无效求解结果：继续收集，保持 active。
		CalibrationSolveResult invalidResult;
		invalidResult.valid = false;
		invalidResult.failure = CalibrationFailure::LowCoverage;
		session.OnSolveAttempt(invalidResult);
		Check(session.IsActive(), "invalid solve keeps session collecting");
		Check(!session.HasValidResult(), "invalid solve has no valid result");

		// 有效结果：完成并清空缓冲。
		CalibrationSolveResult validResult;
		validResult.valid = true;
		validResult.rotation = AxisAngleQuaternion(Eigen::Vector3d::UnitY(), 0.1);
		validResult.translation = Eigen::Vector3d(0.01, 0.02, 0.03);
		session.OnSolveAttempt(validResult);
		Check(!session.IsActive(), "valid solve stops collecting");
		Check(session.Phase() == CalibrationSessionPhase::Solved, "session solved phase");
		Check(session.HasValidResult(), "session has valid result");
		Check(session.RetainedCount() == 0, "session clears buffer on solve");

		// Abort/重新开始不残留旧样本。
		session.Start(2.0, 5, 1.0, config);
		double t = 2.0;
		for (int i = 0; i < 6; ++i)
		{
			t += 1.0 / 90.0;
			session.OnPose(t, true, true, MakeRotatingPose(i * 0.1), MakeRotatingPose(i * 0.1 + 0.1));
		}
		Check(session.RetainedCount() > 0, "restart session collects samples");
		session.Abort();
		Check(session.RetainedCount() == 0 && session.Phase() == CalibrationSessionPhase::Idle, "abort clears buffer");
		session.Start(3.0, 5, 1.0, config);
		Check(session.AcceptedCount() == 0 && session.RetainedCount() == 0, "restart after abort has no stale samples");
	}

	void TestSessionTrackingAndTimeout()
	{
		CalibrationSession session;
		CalibrationSessionConfig config;
		config.sampleBudget = 100;
		config.maxTrackingLossSeconds = 1.0;
		config.maxDurationSeconds = 30.0;
		session.Start(0.0, 100, 1.0, config);

		// 短暂丢失（<1s）跳过，不失败。
		CalibrationSessionUpdate update = session.OnPose(0.1, true, false, CalibrationPose(), CalibrationPose());
		Check(update.failure == CalibrationSessionFailure::None, "short tracking loss no failure");
		update = session.OnPose(0.5, false, true, CalibrationPose(), CalibrationPose());
		Check(session.IsActive() && update.failure == CalibrationSessionFailure::None, "short loss remains active");
		update = session.OnPose(0.8, true, true, MakeRotatingPose(0.1), MakeRotatingPose(0.2));
		Check(session.IsActive() && update.sampleAccepted, "tracking recovers and accepts");

		// 持续丢失 >=1s 失败并清空。
		update = session.OnPose(1.0, false, false, CalibrationPose(), CalibrationPose());
		Check(update.failure == CalibrationSessionFailure::None, "loss starts");
		update = session.OnPose(1.5, false, true, CalibrationPose(), CalibrationPose());
		Check(update.failure == CalibrationSessionFailure::None, "loss under threshold");
		update = session.OnPose(2.05, true, false, CalibrationPose(), CalibrationPose());
		Check(update.failure == CalibrationSessionFailure::TrackingLost, "loss over threshold fails");
		Check(session.Phase() == CalibrationSessionPhase::Failed, "failed phase on tracking loss");
		Check(session.RetainedCount() == 0, "failed session clears buffer");

		// 无运动导致超时。
		session.Start(10.0, 10, 1.0, config);
		const CalibrationPose frozen = MakeRotatingPose(0.3);
		for (int i = 0; i < 5; ++i)
			session.OnPose(10.0 + i * 0.1, true, true, frozen, frozen);
		update = session.OnPose(10.0 + 30.5, true, true, frozen, frozen);
		Check(update.failure == CalibrationSessionFailure::Timeout, "timeout failure emitted");
		Check(session.Phase() == CalibrationSessionPhase::Failed, "timeout failed phase");
		Check(session.Failure() == CalibrationSessionFailure::Timeout, "timeout failure stored");
	}

	struct ContinuousFixture
	{
		Eigen::Quaterniond trueRotation = Eigen::Quaterniond::Identity();
		Eigen::Vector3d trueTranslation = Eigen::Vector3d::Zero();
		Eigen::Quaterniond heldRotation = Eigen::Quaterniond::Identity();
		Eigen::Vector3d heldTranslation = Eigen::Vector3d::Zero();
		double scale = 1.0;
	};

	std::vector<CalibrationSample> MakeCorrectedSamples(
		const ContinuousFixture &fixture,
		const Eigen::Quaterniond &currentRotation,
		const Eigen::Vector3d &currentTranslation,
		unsigned seed,
		int count,
		double startTime,
		const Eigen::Vector3d &basePosition = Eigen::Vector3d::Zero())
	{
		std::mt19937 rng(seed);
		std::normal_distribution<double> normal(0.0, 1.0);
		const Eigen::Matrix3d trueMatrix = fixture.trueRotation.toRotationMatrix();
		std::vector<CalibrationSample> result;
		for (int i = 0; i < count; ++i)
		{
			const Eigen::Quaterniond refRotation = RandomQuaternion(rng);
			const Eigen::Vector3d refPosition =
				basePosition + Eigen::Vector3d(normal(rng) * 0.25, normal(rng) * 0.25, normal(rng) * 0.25);
			const Eigen::Quaterniond rawTargetRotation = NormalizeQuaternion(
				fixture.trueRotation.conjugate() * refRotation * fixture.heldRotation);
			const Eigen::Vector3d rawTargetPosition =
				(trueMatrix.transpose() * (refPosition + refRotation.toRotationMatrix() * fixture.heldTranslation - fixture.trueTranslation)) / fixture.scale;

			CalibrationSample sample;
			sample.reference = CalibrationPose(refRotation, refPosition);
			sample.target.rotation = NormalizeQuaternion(currentRotation * rawTargetRotation);
			sample.target.position = currentRotation * (fixture.scale * rawTargetPosition) + currentTranslation;
			sample.time = startTime + i * (1.0 / 30.0);
			result.push_back(sample);
		}
		return result;
	}

	void FeedSamples(ContinuousCalibration &continuous, const std::vector<CalibrationSample> &samples)
	{
		for (size_t i = 0; i < samples.size(); ++i)
		{
			continuous.OnPose(
				samples[i].time, true, true,
				samples[i].reference, samples[i].target);
		}
	}

	void TestContinuousCalibration()
	{
		std::mt19937 rng(991);
		ContinuousFixture fixture;
		fixture.trueRotation = RandomQuaternion(rng);
		fixture.trueTranslation = Eigen::Vector3d(0.35, -0.12, 0.45);
		fixture.heldRotation = RandomQuaternion(rng);
		fixture.heldTranslation = Eigen::Vector3d(0.04, -0.02, 0.03);
		fixture.scale = 1.0;

		ContinuousCalibration continuous;
		continuous.Reset(0.0, fixture.trueRotation, fixture.trueTranslation, fixture.scale);
		continuous.SetEnabled(true);

		// 当前校准正确：所有已校正样本应给出接近恒等增量，不得改变当前 profile（无反馈回路）。
		const std::vector<CalibrationSample> correctSamples =
			MakeCorrectedSamples(fixture, fixture.trueRotation, fixture.trueTranslation, 1001, 60, 0.0);
		FeedSamples(continuous, correctSamples);
		Check(!continuous.ShouldSolve(0.0), "continuous respects solve interval");
		ContinuousSolveOutcome outcome = continuous.Solve(3.0);
		Check(outcome.status == ContinuousSolveStatus::NoChange, "correct profile yields no change");
		Check(!outcome.updated, "correct profile does not update");
		Check(std::abs(continuous.CurrentRotation().dot(fixture.trueRotation)) > 0.9999999, "current rotation unchanged");
		Check((continuous.CurrentTranslation() - fixture.trueTranslation).norm() < 1.0e-9, "current translation unchanged");

		// 当前 profile 有轻微漂移：增量组合应降低误差。
		const Eigen::Quaterniond errorRotation = AxisAngleQuaternion(Eigen::Vector3d(0.4, 0.6, 0.7), 0.5 * kPi / 180.0);
		const Eigen::Quaterniond driftedRotation = NormalizeQuaternion(errorRotation * fixture.trueRotation);
		const Eigen::Vector3d driftedTranslation = fixture.trueTranslation + Eigen::Vector3d(0.008, -0.006, 0.007);

		ContinuousCalibration driftSolver;
		driftSolver.Reset(0.0, driftedRotation, driftedTranslation, fixture.scale);
		driftSolver.SetEnabled(true);
		const std::vector<CalibrationSample> driftedSamples =
			MakeCorrectedSamples(fixture, driftedRotation, driftedTranslation, 1002, 60, 0.0);
		FeedSamples(driftSolver, driftedSamples);
		outcome = driftSolver.Solve(3.0);
		std::cout << "continuous drift update status=" << static_cast<int>(outcome.status)
			<< " rotErrBefore=" << Degrees(RotationAngleRad(driftedRotation * fixture.trueRotation.conjugate()))
			<< " rotErrAfter=" << Degrees(RotationAngleRad(driftSolver.CurrentRotation() * fixture.trueRotation.conjugate()))
			<< " transErrAfterMm=" << (driftSolver.CurrentTranslation() - fixture.trueTranslation).norm() * 1000.0 << "\n";
		Check(outcome.status == ContinuousSolveStatus::Updated, "drift triggers update");
		Check(driftSolver.RetainedCount() == 0, "continuous clears window after update");
		const double beforeRotationError = RotationAngleRad(driftedRotation * fixture.trueRotation.conjugate());
		const double afterRotationError = RotationAngleRad(driftSolver.CurrentRotation() * fixture.trueRotation.conjugate());
		const double beforeTranslationError = (driftedTranslation - fixture.trueTranslation).norm();
		const double afterTranslationError = (driftSolver.CurrentTranslation() - fixture.trueTranslation).norm();
		Check(afterRotationError < beforeRotationError, "drift smoothing reduces rotation error");
		Check(afterTranslationError < beforeTranslationError, "drift smoothing reduces translation error");

		// 非 1 scale 组合：scale 保持不变，误差降低。
		ContinuousFixture scaledFixture = fixture;
		scaledFixture.scale = 1.1;
		ContinuousCalibration scaledSolver;
		scaledSolver.Reset(0.0, driftedRotation, driftedTranslation, scaledFixture.scale);
		scaledSolver.SetEnabled(true);
		const std::vector<CalibrationSample> scaledSamples =
			MakeCorrectedSamples(scaledFixture, driftedRotation, driftedTranslation, 1003, 60, 0.0);
		FeedSamples(scaledSolver, scaledSamples);
		outcome = scaledSolver.Solve(3.0);
		Check(outcome.status == ContinuousSolveStatus::Updated, "scaled drift triggers update");
		Check(std::abs(scaledSolver.CurrentScale() - 1.1) < 1.0e-12, "continuous keeps scale unchanged");
		Check(RotationAngleRad(scaledSolver.CurrentRotation() * scaledFixture.trueRotation.conjugate()) <
			RotationAngleRad(driftedRotation * scaledFixture.trueRotation.conjugate()), "scaled rotation error reduced");
		Check((scaledSolver.CurrentTranslation() - scaledFixture.trueTranslation).norm() <
			(driftedTranslation - scaledFixture.trueTranslation).norm(), "scaled translation error reduced");

		// 突发 slip（大幅偏移）被拒绝且保持当前值。
		ContinuousCalibration slipSolver;
		slipSolver.Reset(0.0, fixture.trueRotation, fixture.trueTranslation, fixture.scale);
		slipSolver.SetEnabled(true);
		std::vector<CalibrationSample> slippedSamples =
			MakeCorrectedSamples(fixture, fixture.trueRotation, fixture.trueTranslation, 1004, 60, 0.0);
		const Eigen::Quaterniond slipRotation = AxisAngleQuaternion(Eigen::Vector3d::UnitX(), 20.0 * kPi / 180.0);
		for (size_t i = 10; i < 50; ++i)
		{
			slippedSamples[i].target.rotation = NormalizeQuaternion(slipRotation * slippedSamples[i].target.rotation);
			slippedSamples[i].target.position += Eigen::Vector3d(0.15, 0.1, -0.12);
		}
		FeedSamples(slipSolver, slippedSamples);
		outcome = slipSolver.Solve(3.0);
		Check(outcome.status == ContinuousSolveStatus::RejectedLargeIncrement ||
			outcome.status == ContinuousSolveStatus::Invalid ||
			outcome.status == ContinuousSolveStatus::NoChange, "slipped continuous candidate rejected/no-change");
		Check(!outcome.updated, "slipped candidate must not update");
		Check(std::abs(slipSolver.CurrentRotation().dot(fixture.trueRotation)) > 0.9999999, "slip leaves rotation unchanged");
		Check((slipSolver.CurrentTranslation() - fixture.trueTranslation).norm() < 1.0e-9, "slip leaves translation unchanged");

		// 限频持久化。
		Check(driftSolver.ShouldPersist(3.0) == false, "persist interval not elapsed");
		Check(driftSolver.ShouldPersist(10.0), "persist allowed after interval");
		driftSolver.MarkPersisted(10.0);
		Check(!driftSolver.ShouldPersist(11.0), "persist cleared after mark");
	}

	void TestContinuousLeverArmMetrics()
	{
		// 远离世界原点的质心：0.1° 旋转在原点杠杆臂下会产生约 5.5mm 的平移范数（超过 2mm 死区），
		// 但在用户质心处的等效位移应接近 0，因此必须判定 NoChange。
		const Eigen::Vector3d pivot(3.0, -1.0, 2.0);
		const Eigen::Vector3d axis = Eigen::Vector3d::UnitZ();
		{
			ContinuousFixture fixture;
			fixture.trueRotation = AxisAngleQuaternion(axis, 0.1 * kPi / 180.0);
			fixture.trueTranslation = pivot - fixture.trueRotation * pivot;
			fixture.heldRotation = Eigen::Quaterniond::Identity();
			fixture.heldTranslation = Eigen::Vector3d::Zero();
			fixture.scale = 1.0;
			Check(fixture.trueTranslation.norm() > 0.005, "lever arm fixture translation norm exceeds 5mm");

			ContinuousCalibration continuous;
			continuous.Reset(0.0, Eigen::Quaterniond::Identity(), Eigen::Vector3d::Zero(), 1.0);
			continuous.SetEnabled(true);
			const std::vector<CalibrationSample> samples =
				MakeCorrectedSamples(fixture, Eigen::Quaterniond::Identity(), Eigen::Vector3d::Zero(), 1301, 60, 0.0, pivot);
			FeedSamples(continuous, samples);
			const ContinuousSolveOutcome outcome = continuous.Solve(3.0);
			Check(outcome.status == ContinuousSolveStatus::NoChange, "far-origin small rotation stays inside centroid deadband");
			Check(!outcome.updated, "far-origin small rotation must not update profile");
		}

		// 1.2° 旋转在 3m 杠杆臂下原点平移范数 > 50mm，但质心处等效位移很小，应接受更新而不是误判突变。
		{
			ContinuousFixture fixture;
			fixture.trueRotation = AxisAngleQuaternion(axis, 1.2 * kPi / 180.0);
			fixture.trueTranslation = pivot - fixture.trueRotation * pivot;
			fixture.heldRotation = Eigen::Quaterniond::Identity();
			fixture.heldTranslation = Eigen::Vector3d::Zero();
			fixture.scale = 1.0;
			Check(fixture.trueTranslation.norm() > 0.05, "lever arm large-rotation fixture translation norm exceeds 50mm");

			ContinuousCalibration continuous;
			continuous.Reset(0.0, Eigen::Quaterniond::Identity(), Eigen::Vector3d::Zero(), 1.0);
			continuous.SetEnabled(true);
			const std::vector<CalibrationSample> samples =
				MakeCorrectedSamples(fixture, Eigen::Quaterniond::Identity(), Eigen::Vector3d::Zero(), 1302, 60, 0.0, pivot);
			FeedSamples(continuous, samples);
			const ContinuousSolveOutcome outcome = continuous.Solve(3.0);
			Check(outcome.status == ContinuousSolveStatus::Updated, "far-origin rotation update not falsely rejected by origin translation norm");
			Check(outcome.updated, "far-origin rotation update applied");
		}
	}
}

int main()
{
	TestProfileSerialization();
	TestSessionLifecycle();
	TestSessionTrackingAndTimeout();
	TestContinuousCalibration();
	TestContinuousLeverArmMetrics();

	if (g_failures != 0)
	{
		std::cerr << g_failures << " feature test(s) failed\n";
		return 1;
	}
	std::cout << "All profile/session/continuous tests passed\n";
	return 0;
}
