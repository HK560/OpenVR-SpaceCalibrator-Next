#include "CalibrationMath.h"

#include <Eigen/Dense>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace
{
	int g_failures = 0;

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
		return radians * 180.0 / 3.14159265358979323846;
	}

	Eigen::Quaterniond RandomQuaternion(std::mt19937 &rng)
	{
		std::normal_distribution<double> normal(0.0, 1.0);
		Eigen::Vector4d values(normal(rng), normal(rng), normal(rng), normal(rng));
		values.normalize();
		return NormalizeQuaternion(Eigen::Quaterniond(values(0), values(1), values(2), values(3)));
	}

	Eigen::Quaterniond SmallRotation(std::mt19937 &rng, double sigmaRad)
	{
		std::normal_distribution<double> normal(0.0, sigmaRad);
		Eigen::Vector3d axis(normal(rng), normal(rng), normal(rng));
		const double norm = axis.norm();
		if (norm < 1.0e-9)
			return Eigen::Quaterniond::Identity();
		const double angle = normal(rng);
		return NormalizeQuaternion(Eigen::Quaterniond(Eigen::AngleAxisd(angle, axis / norm)));
	}

	struct SyntheticData
	{
		Eigen::Quaterniond calibrationRotation = Eigen::Quaterniond::Identity();
		Eigen::Vector3d calibrationTranslation = Eigen::Vector3d::Zero();
		Eigen::Quaterniond heldRotation = Eigen::Quaterniond::Identity();
		Eigen::Vector3d heldTranslation = Eigen::Vector3d::Zero();
		double scale = 1.0;
		std::vector<CalibrationSample> samples;
	};

	SyntheticData MakeSyntheticData(
		int count,
		double scale,
		double orientationNoiseSigmaDeg,
		double positionNoiseSigmaMeters,
		unsigned seed,
		bool nearPiMix = false)
	{
		std::mt19937 rng(seed);
		std::normal_distribution<double> normal(0.0, 1.0);

		SyntheticData data;
		data.scale = scale;
		data.calibrationRotation = RandomQuaternion(rng);
		data.calibrationTranslation = Eigen::Vector3d(normal(rng) * 0.5, normal(rng) * 0.3, normal(rng) * 0.5);
		data.heldRotation = RandomQuaternion(rng);
		data.heldTranslation = Eigen::Vector3d(0.05, -0.03, 0.02);

		const double orientationNoise = orientationNoiseSigmaDeg * 3.14159265358979323846 / 180.0;
		const Eigen::Matrix3d calibrationMatrix = data.calibrationRotation.toRotationMatrix();

		for (int i = 0; i < count; ++i)
		{
			Eigen::Quaterniond refRotation;
			if (nearPiMix && i >= count - 12)
			{
				// 构造一批相对某个基准朝向接近 180 度的样本，覆盖四元数符号翻转区间。
				const Eigen::Vector3d axis = Eigen::Vector3d(normal(rng), normal(rng), normal(rng)).normalized();
				const double angle = (174.0 + 5.5 * (static_cast<double>(i % 5) / 4.0)) * 3.14159265358979323846 / 180.0;
				const Eigen::Quaterniond base = RandomQuaternion(std::mt19937(4242));
				refRotation = NormalizeQuaternion(Eigen::AngleAxisd(angle, axis) * base);
			}
			else
			{
				refRotation = RandomQuaternion(rng);
			}

			const Eigen::Vector3d refPosition = Eigen::Vector3d(normal(rng) * 0.3, normal(rng) * 0.3, normal(rng) * 0.3);
			const Eigen::Quaterniond targetRotation = NormalizeQuaternion(
				data.calibrationRotation.conjugate() * refRotation * data.heldRotation);
			const Eigen::Vector3d targetPosition =
				(calibrationMatrix.transpose() * (refPosition + refRotation.toRotationMatrix() * data.heldTranslation - data.calibrationTranslation)) / scale;

			CalibrationSample sample;
			sample.reference.rotation = NormalizeQuaternion(refRotation * SmallRotation(rng, orientationNoise));
			sample.reference.position = refPosition + Eigen::Vector3d(normal(rng), normal(rng), normal(rng)) * positionNoiseSigmaMeters;
			sample.target.rotation = NormalizeQuaternion(targetRotation * SmallRotation(rng, orientationNoise));
			sample.target.position = targetPosition + Eigen::Vector3d(normal(rng), normal(rng), normal(rng)) * positionNoiseSigmaMeters;
			sample.time = i * 0.011;
			data.samples.push_back(sample);
		}
		return data;
	}

	void PrintResult(const std::string &name, const CalibrationSolveResult &result)
	{
		std::cout << name << ": valid=" << (result.valid ? "yes" : "no")
			<< " failure=" << CalibrationFailureToString(result.failure)
			<< " inliers=" << result.quality.inlierCount
			<< "/" << result.quality.inputCount
			<< " refined=" << result.quality.refined
			<< " rotRms=" << result.quality.rotationRmsDeg
			<< " posRmsMm=" << result.quality.positionRmsMm
			<< " timeMs=" << result.quality.solveMilliseconds << "\n";
	}

	void TestExactRecovery()
	{
		const SyntheticData data = MakeSyntheticData(80, 1.0, 0.0, 0.0, 1234);
		const CalibrationSolveResult result = SolveCalibration(data.samples, data.scale, CalibrationOptions());
		PrintResult("exact", result);
		Check(result.valid, "exact data should solve");
		if (result.valid)
		{
			const double rotationErrorDeg = Degrees(RotationAngleRad(result.rotation * data.calibrationRotation.conjugate()));
			const double translationErrorMm = (result.translation - data.calibrationTranslation).norm() * 1000.0;
			Check(rotationErrorDeg < 0.01, "exact rotation error should be < 0.01 deg");
			Check(translationErrorMm < 0.1, "exact translation error should be < 0.1 mm");
			Check(std::abs(result.rotation.toRotationMatrix().determinant() - 1.0) < 1.0e-9, "rotation determinant must be +1");
		}
	}

	void TestKnownScale()
	{
		const double scales[] = { 0.9, 1.1 };
		for (int i = 0; i < 2; ++i)
		{
			const SyntheticData data = MakeSyntheticData(70, scales[i], 0.0, 0.0, 222 + i);
			const CalibrationSolveResult result = SolveCalibration(data.samples, data.scale, CalibrationOptions());
			PrintResult(std::string("scale ") + std::to_string(scales[i]), result);
			Check(result.valid, "scaled exact data should solve");
			if (result.valid)
			{
				const double rotationErrorDeg = Degrees(RotationAngleRad(result.rotation * data.calibrationRotation.conjugate()));
				const double translationErrorMm = (result.translation - data.calibrationTranslation).norm() * 1000.0;
				Check(rotationErrorDeg < 0.01, "scaled exact rotation error should be < 0.01 deg");
				Check(translationErrorMm < 0.1, "scaled exact translation error should be < 0.1 mm");
			}
		}
	}

	void TestDegenerateInputs()
	{
		CalibrationOptions options;
		CalibrationSolveResult result = SolveCalibration(std::vector<CalibrationSample>(), 1.0, options);
		Check(!result.valid && result.failure == CalibrationFailure::NotEnoughSamples, "empty input should be invalid");

		const SyntheticData data = MakeSyntheticData(40, 1.0, 0.0, 0.0, 333);
		// 所有姿态相同：没有有效 pair。
		std::vector<CalibrationSample> identical;
		for (int i = 0; i < 40; ++i)
		{
			CalibrationSample sample = data.samples[0];
			identical.push_back(sample);
		}
		result = SolveCalibration(identical, 1.0, options);
		PrintResult("identical", result);
		Check(!result.valid, "identical poses should be invalid");

		// 仅绕一个固定轴旋转：覆盖度不足。
		std::vector<CalibrationSample> singleAxis;
		const Eigen::Vector3d axis = Eigen::Vector3d::UnitZ();
		std::mt19937 rng(444);
		std::uniform_real_distribution<double> angleDist(-1.2, 1.2);
		for (int i = 0; i < 80; ++i)
		{
			const double angle = angleDist(rng);
			const Eigen::Quaterniond refRotation = NormalizeQuaternion(Eigen::Quaterniond(Eigen::AngleAxisd(angle, axis)));
			const Eigen::Vector3d refPosition = Eigen::Vector3d(0.1 * std::cos(angle), 0.1 * std::sin(angle), 0.02 * static_cast<double>(i % 3));
			const Eigen::Quaterniond targetRotation = NormalizeQuaternion(
				data.calibrationRotation.conjugate() * refRotation * data.heldRotation);
			const Eigen::Vector3d targetPosition =
				data.calibrationRotation.toRotationMatrix().transpose() *
				(refPosition + refRotation.toRotationMatrix() * data.heldTranslation - data.calibrationTranslation);
			CalibrationSample sample;
			sample.reference = CalibrationPose(refRotation, refPosition);
			sample.target = CalibrationPose(targetRotation, targetPosition);
			singleAxis.push_back(sample);
		}
		result = SolveCalibration(singleAxis, 1.0, options);
		PrintResult("single axis", result);
		Check(!result.valid && result.failure == CalibrationFailure::LowCoverage, "single axis rotation should fail with low coverage");

		result = SolveCalibration(data.samples, 0.0, options);
		Check(!result.valid && result.failure == CalibrationFailure::NonFiniteResult, "zero scale should be invalid");
	}

	void TestNoisyAndOutliers()
	{
		CalibrationOptions options;
		const SyntheticData clean = MakeSyntheticData(120, 1.0, 0.08, 0.0005, 555);
		CalibrationSolveResult cleanResult = SolveCalibration(clean.samples, clean.scale, options);
		PrintResult("noisy clean", cleanResult);
		Check(cleanResult.valid, "noisy clean data should solve");
		if (cleanResult.valid)
		{
			Check(Degrees(RotationAngleRad(cleanResult.rotation * clean.calibrationRotation.conjugate())) < 1.0, "noisy clean rotation error < 1 deg");
			Check((cleanResult.translation - clean.calibrationTranslation).norm() * 1000.0 < 5.0, "noisy clean translation error < 5 mm");
		}

		// IID 10% 离群。
		SyntheticData iid = MakeSyntheticData(120, 1.0, 0.08, 0.0005, 556);
		std::mt19937 rng(556);
		std::normal_distribution<double> normal(0.0, 1.0);
		for (int i = 0; i < 12; ++i)
		{
			const int index = i * 10 + 3;
			const Eigen::Vector3d axis = Eigen::Vector3d(normal(rng), normal(rng), normal(rng)).normalized();
			iid.samples[index].target.rotation = NormalizeQuaternion(
				Eigen::AngleAxisd(0.25, axis) * iid.samples[index].target.rotation);
			iid.samples[index].target.position += Eigen::Vector3d(0.12, -0.04, 0.07);
		}
		CalibrationSolveResult iidResult = SolveCalibration(iid.samples, iid.scale, options);
		PrintResult("iid outliers", iidResult);
		Check(iidResult.valid, "IID outlier data should solve");
		if (iidResult.valid)
		{
			Check(Degrees(RotationAngleRad(iidResult.rotation * iid.calibrationRotation.conjugate())) < 1.0, "IID outlier rotation error < 1 deg");
			Check((iidResult.translation - iid.calibrationTranslation).norm() * 1000.0 < 8.0, "IID outlier translation error < 8 mm");
			Check(iidResult.quality.rejectedCount >= 8, "IID outliers should be rejected");
		}

		// 连续 25% 滑移段。
		SyntheticData segment = MakeSyntheticData(120, 1.0, 0.08, 0.0005, 557);
		for (int i = 30; i < 60; ++i)
		{
			const Eigen::Vector3d axis = Eigen::Vector3d(0.3, 0.5, 0.8).normalized();
			segment.samples[i].target.rotation = NormalizeQuaternion(
				Eigen::AngleAxisd(0.22, axis) * segment.samples[i].target.rotation);
			segment.samples[i].target.position += Eigen::Vector3d(-0.09, 0.06, 0.04);
		}
		CalibrationSolveResult segmentResult = SolveCalibration(segment.samples, segment.scale, options);
		PrintResult("contiguous slip", segmentResult);
		Check(segmentResult.valid, "contiguous slip data should solve");
		if (segmentResult.valid)
		{
			Check(Degrees(RotationAngleRad(segmentResult.rotation * segment.calibrationRotation.conjugate())) < 1.0, "contiguous slip rotation error < 1 deg");
			Check((segmentResult.translation - segment.calibrationTranslation).norm() * 1000.0 < 8.0, "contiguous slip translation error < 8 mm");
			Check(segmentResult.quality.rejectedCount >= 20, "contiguous slip segment should be rejected");
		}

		// 纯平移跳变（姿态正常）。
		SyntheticData translationJump = MakeSyntheticData(120, 1.0, 0.08, 0.0005, 558);
		for (int i = 70; i < 85; ++i)
			translationJump.samples[i].target.position += Eigen::Vector3d(0.1, 0.09, -0.08);
		CalibrationSolveResult jumpResult = SolveCalibration(translationJump.samples, translationJump.scale, options);
		PrintResult("translation jump", jumpResult);
		Check(jumpResult.valid, "translation jump data should solve");
		if (jumpResult.valid)
		{
			Check((jumpResult.translation - translationJump.calibrationTranslation).norm() * 1000.0 < 8.0, "translation jump error < 8 mm");
			Check(jumpResult.quality.rejectedCount >= 10, "translation jump samples should be rejected");
		}

		// 高杠杆飞点：单帧 15~20m 遮挡/反光飞点 + 多帧 5m 跳变，L2 初估会被完全拉偏。
		SyntheticData flying = MakeSyntheticData(120, 1.0, 0.08, 0.0005, 559);
		flying.samples[10].target.position += Eigen::Vector3d(15.0, -9.0, 18.0);
		flying.samples[70].reference.position += Eigen::Vector3d(-20.0, 14.0, -11.0);
		for (int i = 90; i < 94; ++i)
			flying.samples[i].target.position += Eigen::Vector3d(5.0, -6.0, 4.0);
		CalibrationSolveResult flyingResult = SolveCalibration(flying.samples, flying.scale, options);
		PrintResult("high leverage flying points", flyingResult);
		Check(flyingResult.valid, "high leverage flying point data should solve");
		if (flyingResult.valid)
		{
			Check(Degrees(RotationAngleRad(flyingResult.rotation * flying.calibrationRotation.conjugate())) < 1.0, "flying point rotation error < 1 deg");
			Check((flyingResult.translation - flying.calibrationTranslation).norm() * 1000.0 < 8.0, "flying point translation error < 8 mm");
			Check(flyingResult.quality.rejectedCount >= 5, "flying point samples should be rejected");
		}
	}

	void TestNearPi()
	{
		const SyntheticData data = MakeSyntheticData(100, 1.0, 0.05, 0.0002, 777, true);
		const CalibrationSolveResult result = SolveCalibration(data.samples, data.scale, CalibrationOptions());
		PrintResult("near pi", result);
		Check(result.valid, "near-pi data should solve");
		if (result.valid)
		{
			Check(Degrees(RotationAngleRad(result.rotation * data.calibrationRotation.conjugate())) < 1.0, "near-pi rotation error < 1 deg");
			Check((result.translation - data.calibrationTranslation).norm() * 1000.0 < 5.0, "near-pi translation error < 5 mm");
		}
	}

	void TestRefinement()
	{
		const SyntheticData data = MakeSyntheticData(120, 1.0, 0.08, 0.0005, 999);

		CalibrationOptions closedFormOptions;
		closedFormOptions.enableRefinement = false;
		const CalibrationSolveResult closedForm = SolveCalibration(data.samples, data.scale, closedFormOptions);
		PrintResult("refinement off", closedForm);
		Check(closedForm.valid, "closed-form noisy data should solve");
		Check(closedForm.quality.refined == 0, "closed-form solve must not be marked refined");

		CalibrationOptions refinedOptions;
		refinedOptions.enableRefinement = true;
		const CalibrationSolveResult refined = SolveCalibration(data.samples, data.scale, refinedOptions);
		PrintResult("refinement on", refined);
		Check(refined.valid, "refined noisy data should solve");
		if (closedForm.valid && refined.valid)
		{
			Check(refined.quality.rotationRmsDeg <= closedForm.quality.rotationRmsDeg * 1.05 + 1.0e-4, "refinement must not significantly worsen rotation RMS");
			Check(refined.quality.positionRmsMm <= closedForm.quality.positionRmsMm * 1.05 + 1.0e-4, "refinement must not significantly worsen position RMS");
			Check(refined.quality.refined == 1, "noisy data should accept refinement");
		}

		// 禁用迭代/不支持时应安全回退闭式解。
		CalibrationOptions fallbackOptions;
		fallbackOptions.refinementMaxIterations = 0;
		const CalibrationSolveResult fallback = SolveCalibration(data.samples, data.scale, fallbackOptions);
		Check(fallback.valid, "zero refinement iterations should return closed-form result");
		Check(fallback.quality.refined == 0, "zero refinement iterations must not mark refined");
	}

	void TestPerformance()
	{
		const SyntheticData data = MakeSyntheticData(500, 1.0, 0.08, 0.0005, 888);
		const CalibrationSolveResult result = SolveCalibration(data.samples, data.scale, CalibrationOptions());
		PrintResult("n500", result);
		Check(result.valid, "N=500 data should solve");
		Check(result.quality.solveMilliseconds < 500.0, "N=500 solve should be under 500 ms in test build");
	}
}

int main()
{
	TestExactRecovery();
	TestKnownScale();
	TestDegenerateInputs();
	TestNoisyAndOutliers();
	TestNearPi();
	TestRefinement();
	TestPerformance();

	if (g_failures != 0)
	{
		std::cerr << g_failures << " test(s) failed\n";
		return 1;
	}
	std::cout << "All calibration math tests passed\n";
	return 0;
}
