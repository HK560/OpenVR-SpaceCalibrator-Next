#include "CalibrationMath.h"
#include "TemporalAlignment.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <random>

namespace
{
	const double kPi = 3.14159265358979323846;

	struct PairObservation
	{
		int first;
		int second;
		Eigen::Vector3d refVec;
		Eigen::Vector3d tgtVec;
		double angleRad;
	};

	struct RotationSolve
	{
		bool valid = false;
		Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
	};

	template <typename T>
	bool IsFiniteScalar(T value)
	{
		return std::isfinite(static_cast<double>(value));
	}

	bool IsFiniteQuaternion(const Eigen::Quaterniond &q)
	{
		return IsFiniteScalar(q.w()) && IsFiniteScalar(q.x()) && IsFiniteScalar(q.y()) && IsFiniteScalar(q.z());
	}

	bool IsFiniteVector(const Eigen::Vector3d &v)
	{
		return IsFiniteScalar(v.x()) && IsFiniteScalar(v.y()) && IsFiniteScalar(v.z());
	}

	Eigen::Matrix3d QuaternionToMatrix(const Eigen::Quaterniond &q)
	{
		return NormalizeQuaternion(q).toRotationMatrix();
	}

	double Median(std::vector<double> values)
	{
		if (values.empty())
			return 0.0;
		std::sort(values.begin(), values.end());
		const size_t middle = values.size() / 2;
		if (values.size() % 2 == 0)
			return 0.5 * (values[middle - 1] + values[middle]);
		return values[middle];
	}

	double RobustUpperThreshold(const std::vector<double> &values, double minimum, double sigmaMultiplier)
	{
		if (values.empty())
			return minimum;
		const double median = Median(values);
		std::vector<double> deviations;
		deviations.reserve(values.size());
		for (size_t i = 0; i < values.size(); ++i)
			deviations.push_back(std::abs(values[i] - median));
		const double mad = Median(deviations);
		const double threshold = median + sigmaMultiplier * 1.4826 * mad;
		return std::max(minimum, threshold);
	}

	RotationSolve SolveRotationFromWeightedVectors(
		const std::vector<PairObservation> &pairs,
		const std::vector<double> &weights,
		const std::vector<int> *indices = nullptr)
	{
		Eigen::Matrix3d cross = Eigen::Matrix3d::Zero();
		const size_t count = indices ? indices->size() : pairs.size();
		if (weights.size() != pairs.size())
			return RotationSolve();

		for (size_t k = 0; k < count; ++k)
		{
			const size_t index = indices ? static_cast<size_t>((*indices)[k]) : k;
			const PairObservation &pair = pairs[index];
			const double weight = weights[index];
			if (!(weight > 0.0) || !IsFiniteScalar(weight))
				continue;
			cross += weight * (pair.refVec * pair.tgtVec.transpose());
		}

		Eigen::Matrix3d rotationMatrix;
		if (!SolveKabschRotation(cross, rotationMatrix))
			return RotationSolve();

		Eigen::Quaterniond q(rotationMatrix);
		q = NormalizeQuaternion(q);
		if (!IsFiniteQuaternion(q))
			return RotationSolve();

		RotationSolve result;
		result.valid = true;
		result.rotation = q;
		return result;
	}

	bool ComputeQuaternionDelta(
		const CalibrationSample &first,
		const CalibrationSample &second,
		Eigen::Quaterniond &refDelta,
		Eigen::Quaterniond &targetDelta,
		double &refAngle,
		double &targetAngle)
	{
		refDelta = NormalizeQuaternion(first.reference.rotation * second.reference.rotation.conjugate());
		targetDelta = NormalizeQuaternion(first.target.rotation * second.target.rotation.conjugate());
		if (!IsFiniteQuaternion(refDelta) || !IsFiniteQuaternion(targetDelta))
			return false;

		refAngle = RotationAngleRad(refDelta);
		targetAngle = RotationAngleRad(targetDelta);
		return IsFiniteScalar(refAngle) && IsFiniteScalar(targetAngle);
	}

	// 中等角度的 pair 用于 RANSAC 与初始旋转；避免近 0 与近 180 度的符号歧义。
	std::vector<PairObservation> BuildModeratePairs(
		const std::vector<CalibrationSample> &samples,
		const CalibrationOptions &options)
	{
		std::vector<PairObservation> pairs;
		const size_t n = samples.size();
		if (n < 2)
			return pairs;

		for (size_t i = 1; i < n; ++i)
		{
			for (size_t j = 0; j < i; ++j)
			{
				Eigen::Quaterniond refDelta;
				Eigen::Quaterniond targetDelta;
				double refAngle = 0.0;
				double targetAngle = 0.0;
				if (!ComputeQuaternionDelta(samples[i], samples[j], refDelta, targetDelta, refAngle, targetAngle))
					continue;

				if (refAngle < options.minRelativeAngleRad || targetAngle < options.minRelativeAngleRad)
					continue;
				if (refAngle > options.maxModerateAngleRad || targetAngle > options.maxModerateAngleRad)
					continue;
				if (std::abs(refAngle - targetAngle) > options.maxAngleMismatchRad)
					continue;

				// 中等角度区间内统一取 w>=0 的表示，使两套相对旋转向量符号一致。
				if (refDelta.w() < 0.0)
					refDelta.coeffs() *= -1.0;
				if (targetDelta.w() < 0.0)
					targetDelta.coeffs() *= -1.0;

				PairObservation pair;
				pair.first = static_cast<int>(i);
				pair.second = static_cast<int>(j);
				pair.refVec = refDelta.vec();
				pair.tgtVec = targetDelta.vec();
				pair.angleRad = 0.5 * (refAngle + targetAngle);

				if (pair.refVec.norm() > 1.0e-6 && pair.tgtVec.norm() > 1.0e-6)
					pairs.push_back(pair);
			}
		}
		return pairs;
	}

	// 在已有粗旋转下，把近 180 度 pair 按轴向量对齐后纳入，统一所有 pair 的符号。
	std::vector<PairObservation> BuildAllPairsForInliers(
		const std::vector<CalibrationSample> &samples,
		const std::vector<int> &inlierIndices,
		const Eigen::Quaterniond &roughRotation,
		const CalibrationOptions &options)
	{
		std::vector<PairObservation> pairs;
		const Eigen::Matrix3d roughMatrix = QuaternionToMatrix(roughRotation);

		for (size_t b = 1; b < inlierIndices.size(); ++b)
		{
			for (size_t a = 0; a < b; ++a)
			{
				const int i = inlierIndices[b];
				const int j = inlierIndices[a];
				Eigen::Quaterniond refDelta;
				Eigen::Quaterniond targetDelta;
				double refAngle = 0.0;
				double targetAngle = 0.0;
				if (!ComputeQuaternionDelta(samples[i], samples[j], refDelta, targetDelta, refAngle, targetAngle))
					continue;

				if (refAngle < options.minRelativeAngleRad || targetAngle < options.minRelativeAngleRad)
					continue;
				if (std::abs(refAngle - targetAngle) > options.maxAngleMismatchRad)
					continue;

				if (refDelta.w() < 0.0)
					refDelta.coeffs() *= -1.0;
				if (targetDelta.w() < 0.0)
					targetDelta.coeffs() *= -1.0;

				Eigen::Vector3d refVec = refDelta.vec();
				Eigen::Vector3d tgtVec = targetDelta.vec();
				if (refVec.norm() < 1.0e-6 || tgtVec.norm() < 1.0e-6)
					continue;

				// 只有近 180 度区间存在 w 接近 0 的符号翻转歧义，才按粗旋转对齐向量方向；
				// 中等角度由 w>=0 唯一确定方向，反向向量应保持为离群对交给鲁棒权重处理。
				const bool nearPi = refAngle > options.maxModerateAngleRad || targetAngle > options.maxModerateAngleRad;
				if (nearPi && refVec.dot(roughMatrix * tgtVec) < 0.0)
					tgtVec *= -1.0;

				PairObservation pair;
				pair.first = i;
				pair.second = j;
				pair.refVec = refVec;
				pair.tgtVec = tgtVec;
				pair.angleRad = 0.5 * (refAngle + targetAngle);
				pairs.push_back(pair);
			}
		}
		return pairs;
	}

	RotationSolve RefineRotationWithHuber(
		const std::vector<CalibrationSample> &samples,
		const std::vector<int> &inlierIndices,
		const Eigen::Quaterniond &initialRotation,
		const CalibrationOptions &options,
		int &pairCountOut)
	{
		RotationSolve solve;
		solve.valid = true;
		solve.rotation = initialRotation;

		for (int iteration = 0; iteration < 2; ++iteration)
		{
			const std::vector<PairObservation> pairs = BuildAllPairsForInliers(samples, inlierIndices, solve.rotation, options);
			if (pairs.empty())
				return RotationSolve();

			const Eigen::Matrix3d rotationMatrix = QuaternionToMatrix(solve.rotation);
			std::vector<double> residuals;
			residuals.reserve(pairs.size());
			for (size_t i = 0; i < pairs.size(); ++i)
			{
				const Eigen::Vector3d refUnit = pairs[i].refVec.normalized();
				const Eigen::Vector3d rotatedTarget = (rotationMatrix * pairs[i].tgtVec).normalized();
				const double cosine = std::max(-1.0, std::min(1.0, refUnit.dot(rotatedTarget)));
				residuals.push_back(std::acos(cosine));
			}

			const double median = Median(residuals);
			const double huberThreshold = std::max(0.02, median * 2.5);
			std::vector<double> weights(pairs.size(), 1.0);
			for (size_t i = 0; i < pairs.size(); ++i)
			{
				if (residuals[i] > huberThreshold)
					weights[i] = huberThreshold / residuals[i];
			}

			const RotationSolve next = SolveRotationFromWeightedVectors(pairs, weights);
			if (!next.valid)
				return RotationSolve();
			solve.rotation = next.rotation;
			pairCountOut = static_cast<int>(pairs.size());
		}

		return solve;
	}

	Eigen::Quaterniond AverageQuaternions(const std::vector<Eigen::Quaterniond> &quaternions)
	{
		if (quaternions.empty())
			return Eigen::Quaterniond::Identity();
		Eigen::Matrix4d accumulator = Eigen::Matrix4d::Zero();
		for (size_t i = 0; i < quaternions.size(); ++i)
		{
			const Eigen::Quaterniond q = NormalizeQuaternion(quaternions[i]);
			Eigen::Vector4d vector(q.w(), q.x(), q.y(), q.z());
			accumulator += vector * vector.transpose();
		}
		Eigen::SelfAdjointEigenSolver<Eigen::Matrix4d> solver(accumulator);
		const Eigen::Vector4d principal = solver.eigenvectors().col(3);
		Eigen::Quaterniond average(principal(0), principal(1), principal(2), principal(3));
		return NormalizeQuaternion(average);
	}

	std::vector<int> DetectOrientationInliers(
		const std::vector<CalibrationSample> &samples,
		const std::vector<int> &candidateIndices,
		const Eigen::Quaterniond &rotation,
		const CalibrationOptions &options,
		Eigen::Quaterniond &heldOffsetRotation,
		const Eigen::Quaterniond *seedCenter = nullptr)
	{
		if (candidateIndices.empty())
			return std::vector<int>();

		std::vector<Eigen::Quaterniond> heldRotations;
		heldRotations.reserve(candidateIndices.size());
		for (size_t k = 0; k < candidateIndices.size(); ++k)
		{
			const CalibrationSample &sample = samples[candidateIndices[k]];
			Eigen::Quaterniond held = sample.reference.rotation.conjugate() * rotation * sample.target.rotation;
			held = NormalizeQuaternion(held);
			if (!IsFiniteQuaternion(held))
				held = Eigen::Quaterniond::Identity();
			heldRotations.push_back(held);
		}

		// 优先使用 RANSAC 内点集合得到的中心，避免大量同向滑移把全量球面均值拉偏。
		heldOffsetRotation = seedCenter ? NormalizeQuaternion(*seedCenter) : AverageQuaternions(heldRotations);
		std::vector<double> residuals;
		residuals.reserve(heldRotations.size());
		for (size_t i = 0; i < heldRotations.size(); ++i)
		{
			const double dot = std::abs(heldRotations[i].dot(heldOffsetRotation));
			const double angle = 2.0 * std::acos(std::max(0.0, std::min(1.0, dot)));
			residuals.push_back(angle);
		}
		const double threshold = RobustUpperThreshold(residuals, options.orientationOutlierMinRad, options.robustSigmaMultiplier);

		std::vector<int> inliers;
		inliers.reserve(candidateIndices.size());
		for (size_t i = 0; i < candidateIndices.size(); ++i)
		{
			if (residuals[i] <= threshold)
				inliers.push_back(candidateIndices[i]);
		}
		return inliers;
	}

	std::vector<int> DetectPositionInliers(
		const std::vector<CalibrationSample> &samples,
		const std::vector<int> &candidateIndices,
		const Eigen::Quaterniond &rotation,
		const Eigen::Vector3d &translation,
		const Eigen::Vector3d &heldOffsetTranslation,
		double scale,
		const CalibrationOptions &options,
		std::vector<double> &residualsOut)
	{
		const Eigen::Matrix3d rotationMatrix = QuaternionToMatrix(rotation);
		std::vector<double> residuals;
		residuals.reserve(candidateIndices.size());
		for (size_t k = 0; k < candidateIndices.size(); ++k)
		{
			const CalibrationSample &sample = samples[candidateIndices[k]];
			const Eigen::Matrix3d refRotation = QuaternionToMatrix(sample.reference.rotation);
			const Eigen::Vector3d predicted = rotationMatrix * (scale * sample.target.position) + translation;
			const Eigen::Vector3d actual = sample.reference.position + refRotation * heldOffsetTranslation;
			residuals.push_back((actual - predicted).norm());
		}
		residualsOut = residuals;
		const double threshold = RobustUpperThreshold(residuals, options.positionOutlierMinMeters, options.robustSigmaMultiplier);

		std::vector<int> inliers;
		inliers.reserve(candidateIndices.size());
		for (size_t i = 0; i < candidateIndices.size(); ++i)
		{
			if (residuals[i] <= threshold)
				inliers.push_back(candidateIndices[i]);
		}
		return inliers;
	}

	bool SolveTranslationLinear(
		const std::vector<CalibrationSample> &samples,
		const std::vector<int> &inlierIndices,
		const Eigen::Quaterniond &rotation,
		double scale,
		const CalibrationOptions &options,
		Eigen::Vector3d &translationOut,
		Eigen::Vector3d &heldOffsetTranslationOut,
		double &conditionOut)
	{
		const int sampleCount = static_cast<int>(inlierIndices.size());
		if (sampleCount < 2)
			return false;

		const Eigen::Matrix3d rotationMatrix = QuaternionToMatrix(rotation);
		const int rows = sampleCount * 3;
		Eigen::MatrixXd coefficients = Eigen::MatrixXd::Zero(rows, 6);
		Eigen::VectorXd constants = Eigen::VectorXd::Zero(rows);
		std::vector<Eigen::Matrix3d> referenceRotations(sampleCount);

		for (int k = 0; k < sampleCount; ++k)
		{
			const CalibrationSample &sample = samples[inlierIndices[static_cast<size_t>(k)]];
			const Eigen::Matrix3d refRotation = QuaternionToMatrix(sample.reference.rotation);
			referenceRotations[static_cast<size_t>(k)] = refRotation;
			const int row = k * 3;
			coefficients.block<3, 3>(row, 0) = Eigen::Matrix3d::Identity();
			coefficients.block<3, 3>(row, 3) = -refRotation;
			constants.segment<3>(row) = sample.reference.position - rotationMatrix * (scale * sample.target.position);
		}

		auto solveWeighted = [&](const Eigen::VectorXd &weights, Eigen::VectorXd &solution, double &condition) -> bool
		{
			Eigen::MatrixXd weightedCoefficients = coefficients;
			Eigen::VectorXd weightedConstants = constants;
			for (int k = 0; k < sampleCount; ++k)
			{
				const double weight = std::max(0.0, weights(k));
				const double sqrtWeight = std::sqrt(weight);
				weightedCoefficients.middleRows(k * 3, 3) *= sqrtWeight;
				weightedConstants.segment<3>(k * 3) *= sqrtWeight;
			}
			Eigen::JacobiSVD<Eigen::MatrixXd> svd(weightedCoefficients, Eigen::ComputeThinU | Eigen::ComputeThinV);
			const Eigen::VectorXd singularValues = svd.singularValues();
			if (singularValues.size() != 6 || !singularValues.allFinite())
				return false;
			const double largest = singularValues(0);
			const double smallest = singularValues(5);
			if (largest <= 0.0)
				return false;
			condition = (smallest > 0.0) ? largest / smallest : std::numeric_limits<double>::infinity();
			solution = svd.solve(weightedConstants);
			return solution.allFinite();
		};

		auto residualNorm = [&](int k, const Eigen::VectorXd &solution) -> double
		{
			const Eigen::Vector3d translation = solution.head<3>(3);
			const Eigen::Vector3d heldTranslation = solution.tail<3>(3);
			const Eigen::Vector3d residual =
				constants.segment<3>(k * 3) + referenceRotations[static_cast<size_t>(k)] * heldTranslation - translation;
			return residual.norm();
		};

		Eigen::VectorXd initialWeights = Eigen::VectorXd::Ones(sampleCount);
		Eigen::VectorXd currentSolution;
		double currentCondition = std::numeric_limits<double>::infinity();
		if (!solveWeighted(initialWeights, currentSolution, currentCondition))
			return false;

		// 确定性子集 RANSAC 初估：3 个样本构成 9x6 满秩系统，抗单帧/多帧高杠杆飞点。
		Eigen::VectorXd ransacSolution;
		bool haveRansacSolution = false;
		double bestTruncatedResidual = std::numeric_limits<double>::infinity();
		if (sampleCount >= 3)
		{
			std::mt19937 rng(0x7A31C9E5u);
			const int maxIterations = 64;
			const double coarseThreshold = std::max(options.positionOutlierMinMeters * 2.0, 0.02);
			for (int iteration = 0; iteration < maxIterations; ++iteration)
			{
				const int i0 = static_cast<int>(rng() % static_cast<uint32_t>(sampleCount));
				const int i1 = static_cast<int>(rng() % static_cast<uint32_t>(sampleCount));
				const int i2 = static_cast<int>(rng() % static_cast<uint32_t>(sampleCount));
				if (i0 == i1 || i0 == i2 || i1 == i2)
					continue;

				Eigen::MatrixXd subsetCoefficients(9, 6);
				Eigen::VectorXd subsetConstants(9);
				const int subsetIndices[3] = { i0, i1, i2 };
				for (int s = 0; s < 3; ++s)
				{
					subsetCoefficients.block<3, 6>(s * 3, 0) = coefficients.block<3, 6>(subsetIndices[s] * 3, 0);
					subsetConstants.segment<3>(s * 3) = constants.segment<3>(subsetIndices[s] * 3);
				}
				Eigen::JacobiSVD<Eigen::MatrixXd> subsetSvd(subsetCoefficients, Eigen::ComputeThinU | Eigen::ComputeThinV);
				const Eigen::VectorXd singularValues = subsetSvd.singularValues();
				if (singularValues.size() != 6 || singularValues(0) <= 0.0 ||
					singularValues(5) <= singularValues(0) * 1.0e-8)
				{
					continue;
				}
				const Eigen::VectorXd candidate = subsetSvd.solve(subsetConstants);
				if (!candidate.allFinite())
					continue;

				double truncatedResidual = 0.0;
				for (int k = 0; k < sampleCount; ++k)
					truncatedResidual += std::min(residualNorm(k, candidate), coarseThreshold);
				if (truncatedResidual < bestTruncatedResidual)
				{
					bestTruncatedResidual = truncatedResidual;
					ransacSolution = candidate;
					haveRansacSolution = true;
				}
			}
		}

		if (haveRansacSolution)
		{
			currentSolution = ransacSolution;
			currentCondition = std::numeric_limits<double>::infinity();
		}

		// Cauchy IRLS：从 RANSAC 初值出发，高杠杆飞点被二次降权。
		for (int iteration = 0; iteration < 5; ++iteration)
		{
			std::vector<double> residualNorms(sampleCount, 0.0);
			for (int k = 0; k < sampleCount; ++k)
				residualNorms[static_cast<size_t>(k)] = residualNorm(k, currentSolution);
			const double threshold = RobustUpperThreshold(
				residualNorms, options.positionOutlierMinMeters, options.robustSigmaMultiplier);

			Eigen::VectorXd weights(sampleCount);
			for (int k = 0; k < sampleCount; ++k)
			{
				const double residual = residualNorms[static_cast<size_t>(k)];
				if (residual <= threshold)
				{
					weights(k) = 1.0;
				}
				else
				{
					const double ratio = threshold / std::max(residual, 1.0e-12);
					weights(k) = ratio * ratio;
				}
			}

			Eigen::VectorXd nextSolution;
			double nextCondition = std::numeric_limits<double>::infinity();
			if (!solveWeighted(weights, nextSolution, nextCondition))
				break;
			const double change = (nextSolution - currentSolution).norm();
			currentSolution = nextSolution;
			currentCondition = nextCondition;
			if (change < 1.0e-10)
				break;
		}

		if (!currentSolution.allFinite())
			return false;
		translationOut = currentSolution.head<3>(3);
		heldOffsetTranslationOut = currentSolution.tail<3>(3);
		conditionOut = currentCondition;
		return IsFiniteVector(translationOut) && IsFiniteVector(heldOffsetTranslationOut);
	}

	void ComputeCoverage(
		const std::vector<CalibrationSample> &samples,
		const std::vector<int> &inlierIndices,
		Eigen::Vector3d &eigenvaluesOut,
		double &secondAxisRmsOut,
		double &ratioOut)
	{
		eigenvaluesOut = Eigen::Vector3d::Zero();
		secondAxisRmsOut = 0.0;
		ratioOut = 0.0;
		if (inlierIndices.size() < 3)
			return;

		std::vector<Eigen::Quaterniond> orientations;
		orientations.reserve(inlierIndices.size());
		for (size_t i = 0; i < inlierIndices.size(); ++i)
			orientations.push_back(NormalizeQuaternion(samples[inlierIndices[i]].reference.rotation));

		const Eigen::Quaterniond mean = AverageQuaternions(orientations);
		Eigen::Matrix3d covariance = Eigen::Matrix3d::Zero();
		for (size_t i = 0; i < orientations.size(); ++i)
		{
			Eigen::Quaterniond delta = NormalizeQuaternion(mean.conjugate() * orientations[i]);
			if (delta.w() < 0.0)
				delta.coeffs() *= -1.0;
			const Eigen::Vector3d vector = delta.vec();
			const double norm = vector.norm();
			Eigen::Vector3d rotationVector = Eigen::Vector3d::Zero();
			if (norm > 1.0e-12)
			{
				const double angle = 2.0 * std::atan2(norm, std::max(0.0, delta.w()));
				rotationVector = (angle / norm) * vector;
			}
			covariance += rotationVector * rotationVector.transpose();
		}
		covariance /= static_cast<double>(orientations.size());

		Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> solver(covariance);
		Eigen::Vector3d values = solver.eigenvalues();
		// SelfAdjointEigenSolver 返回升序，这里按降序保存便于判断主/次轴。
		std::sort(values.data(), values.data() + 3, std::greater<double>());
		eigenvaluesOut = Eigen::Vector3d(
			std::max(0.0, values(0)),
			std::max(0.0, values(1)),
			std::max(0.0, values(2)));
		secondAxisRmsOut = std::sqrt(eigenvaluesOut(1));
		ratioOut = eigenvaluesOut(0) > 1.0e-15 ? eigenvaluesOut(1) / eigenvaluesOut(0) : 0.0;
	}

	RotationSolve InitialRotationRansac(
		const std::vector<PairObservation> &pairs,
		const CalibrationOptions &options,
		std::vector<int> &moderateInlierIndices)
	{
		moderateInlierIndices.clear();
		if (pairs.size() < 2)
			return RotationSolve();

		std::mt19937 rng(0x5C4C1B23u);
		std::vector<int> scoreIndices;
		scoreIndices.reserve(pairs.size());
		for (size_t i = 0; i < pairs.size(); ++i)
			scoreIndices.push_back(static_cast<int>(i));
		if (static_cast<int>(scoreIndices.size()) > options.ransacScorePairLimit)
		{
			std::shuffle(scoreIndices.begin(), scoreIndices.end(), rng);
			scoreIndices.resize(static_cast<size_t>(options.ransacScorePairLimit));
		}

		RotationSolve best;
		double bestScore = -1.0;
		for (int iteration = 0; iteration < options.ransacMaxIterations; ++iteration)
		{
			const size_t firstIndex = static_cast<size_t>(rng() % pairs.size());
			const size_t secondIndex = static_cast<size_t>(rng() % pairs.size());
			if (firstIndex == secondIndex)
				continue;
			const PairObservation &p0 = pairs[firstIndex];
			const PairObservation &p1 = pairs[secondIndex];
			const double norm0 = p0.tgtVec.norm();
			const double norm1 = p1.tgtVec.norm();
			if (norm0 < 1.0e-9 || norm1 < 1.0e-9)
				continue;
			if (p0.tgtVec.cross(p1.tgtVec).norm() < 0.15 * norm0 * norm1)
				continue;

			Eigen::Matrix3d cross = Eigen::Matrix3d::Zero();
			cross += p0.refVec * p0.tgtVec.transpose();
			cross += p1.refVec * p1.tgtVec.transpose();
			if (cross.norm() < 1.0e-12)
				continue;

			Eigen::JacobiSVD<Eigen::Matrix3d> svd(cross, Eigen::ComputeFullU | Eigen::ComputeFullV);
			Eigen::Matrix3d diagonal = Eigen::Matrix3d::Identity();
			if ((svd.matrixU() * svd.matrixV().transpose()).determinant() < 0.0)
				diagonal(2, 2) = -1.0;
			const Eigen::Matrix3d rotationMatrix = svd.matrixU() * diagonal * svd.matrixV().transpose();
			if (!rotationMatrix.allFinite())
				continue;
			Eigen::Quaterniond candidate(rotationMatrix);
			candidate = NormalizeQuaternion(candidate);
			if (!IsFiniteQuaternion(candidate))
				continue;

			int inlierCount = 0;
			double score = 0.0;
			for (size_t k = 0; k < scoreIndices.size(); ++k)
			{
				const PairObservation &pair = pairs[static_cast<size_t>(scoreIndices[k])];
				const Eigen::Vector3d refUnit = pair.refVec.normalized();
				const Eigen::Vector3d targetRotated = (rotationMatrix * pair.tgtVec).normalized();
				const double cosine = std::max(-1.0, std::min(1.0, refUnit.dot(targetRotated)));
				const double error = std::acos(cosine);
				if (error <= options.ransacInlierAngleRad)
				{
					++inlierCount;
					score += (1.0 - error / options.ransacInlierAngleRad) * pair.tgtVec.squaredNorm();
				}
			}
			if (inlierCount > 0 && score > bestScore)
			{
				bestScore = score;
				best.valid = true;
				best.rotation = candidate;
			}
		}

		if (!best.valid)
			return RotationSolve();

		// 收集所有中等角度 pair 中的内点做一次最小二乘精化。
		const Eigen::Matrix3d bestMatrix = QuaternionToMatrix(best.rotation);
		std::vector<double> weights(pairs.size(), 0.0);
		for (size_t i = 0; i < pairs.size(); ++i)
		{
			const Eigen::Vector3d refUnit = pairs[i].refVec.normalized();
			const Eigen::Vector3d targetRotated = (bestMatrix * pairs[i].tgtVec).normalized();
			const double cosine = std::max(-1.0, std::min(1.0, refUnit.dot(targetRotated)));
			if (std::acos(cosine) <= options.ransacInlierAngleRad)
			{
				weights[i] = 1.0;
				moderateInlierIndices.push_back(static_cast<int>(i));
			}
		}
		if (moderateInlierIndices.size() >= 2)
		{
			const RotationSolve refined = SolveRotationFromWeightedVectors(pairs, weights);
			if (refined.valid)
				best = refined;
		}
		return best;
	}

	struct CalibrationParameters
	{
		Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
		Eigen::Vector3d translation = Eigen::Vector3d::Zero();
		Eigen::Quaterniond heldRotation = Eigen::Quaterniond::Identity();
		Eigen::Vector3d heldTranslation = Eigen::Vector3d::Zero();
	};

	Eigen::Quaterniond QuaternionFromRotationVector(const Eigen::Vector3d &rotationVector)
	{
		const double angle = rotationVector.norm();
		if (angle < 1.0e-12)
			return Eigen::Quaterniond::Identity();
		return NormalizeQuaternion(Eigen::Quaterniond(Eigen::AngleAxisd(angle, rotationVector / angle)));
	}

	CalibrationParameters ApplyParameterDelta(
		const CalibrationParameters &parameters,
		const Eigen::Matrix<double, 12, 1> &delta)
	{
		CalibrationParameters result = parameters;
		result.rotation = NormalizeQuaternion(
			parameters.rotation * QuaternionFromRotationVector(delta.segment<3>(0)));
		result.translation = parameters.translation + delta.segment<3>(3);
		result.heldRotation = NormalizeQuaternion(
			parameters.heldRotation * QuaternionFromRotationVector(delta.segment<3>(6)));
		result.heldTranslation = parameters.heldTranslation + delta.segment<3>(9);
		return result;
	}

	// 归一化残差布局：每个内点 6 维，前 3 维为方向残差(2*vec(q_err)/sigmaRot)，
	// 后 3 维为位置残差/sigmaPos。
	Eigen::VectorXd ComputeResidualVector(
		const std::vector<CalibrationSample> &samples,
		const std::vector<int> &inlierIndices,
		double scale,
		const CalibrationParameters &parameters,
		double sigmaRot,
		double sigmaPos)
	{
		Eigen::VectorXd residuals(static_cast<int>(inlierIndices.size()) * 6);
		const Eigen::Matrix3d calibrationMatrix = QuaternionToMatrix(parameters.rotation);
		const Eigen::Matrix3d heldMatrix = QuaternionToMatrix(parameters.heldRotation);
		const double safeRot = std::max(sigmaRot, 1.0e-12);
		const double safePos = std::max(sigmaPos, 1.0e-12);

		for (size_t k = 0; k < inlierIndices.size(); ++k)
		{
			const CalibrationSample &sample = samples[inlierIndices[k]];
			const Eigen::Matrix3d refMatrix = QuaternionToMatrix(sample.reference.rotation);
			const Eigen::Matrix3d targetMatrix = QuaternionToMatrix(sample.target.rotation);

			const Eigen::Quaterniond refHeld(refMatrix * heldMatrix);
			const Eigen::Quaterniond rotatedTarget(calibrationMatrix * targetMatrix);
			Eigen::Quaterniond error = refHeld.conjugate() * rotatedTarget;
			const double norm = error.norm();
			if (norm > 1.0e-12)
				error.coeffs() /= norm;
			else
				error = Eigen::Quaterniond::Identity();
			if (error.w() < 0.0)
				error.coeffs() *= -1.0;

			const int row = static_cast<int>(k) * 6;
			residuals.segment<3>(row) = (2.0 * error.vec()) / safeRot;

			const Eigen::Vector3d predicted = calibrationMatrix * (scale * sample.target.position) + parameters.translation;
			const Eigen::Vector3d actual = sample.reference.position + refMatrix * parameters.heldTranslation;
			residuals.segment<3>(row + 3) = (actual - predicted) / safePos;
		}
		return residuals;
	}

	double ComputeRobustLoss(const Eigen::VectorXd &residuals, double huberDelta)
	{
		double loss = 0.0;
		const int samples = static_cast<int>(residuals.size() / 6);
		for (int i = 0; i < samples; ++i)
		{
			const double rotationNorm = residuals.segment<3>(i * 6).norm();
			const double positionNorm = residuals.segment<3>(i * 6 + 3).norm();
			const double norms[2] = { rotationNorm, positionNorm };
			for (int block = 0; block < 2; ++block)
			{
				const double value = norms[block];
				if (value <= huberDelta)
					loss += 0.5 * value * value;
				else
					loss += huberDelta * (value - 0.5 * huberDelta);
			}
		}
		return loss;
	}

	void ComputeResidualMetrics(
		const std::vector<CalibrationSample> &samples,
		const std::vector<int> &inlierIndices,
		double scale,
		const CalibrationParameters &parameters,
		double &rotationRmsDegOut,
		double &positionRmsMmOut)
	{
		const Eigen::Matrix3d calibrationMatrix = QuaternionToMatrix(parameters.rotation);
		const Eigen::Matrix3d heldMatrix = QuaternionToMatrix(parameters.heldRotation);
		double rotationSquaredSum = 0.0;
		double positionSquaredSum = 0.0;

		for (size_t k = 0; k < inlierIndices.size(); ++k)
		{
			const CalibrationSample &sample = samples[inlierIndices[k]];
			const Eigen::Matrix3d refMatrix = QuaternionToMatrix(sample.reference.rotation);
			const Eigen::Matrix3d targetMatrix = QuaternionToMatrix(sample.target.rotation);
			const Eigen::Quaterniond refHeld(refMatrix * heldMatrix);
			const Eigen::Quaterniond rotatedTarget(calibrationMatrix * targetMatrix);
			Eigen::Quaterniond error = refHeld.conjugate() * rotatedTarget;
			const double errorNorm = error.norm();
			if (errorNorm > 1.0e-12)
				error.coeffs() /= errorNorm;
			else
				error = Eigen::Quaterniond::Identity();
			const double angle = RotationAngleRad(error);
			rotationSquaredSum += angle * angle;

			const Eigen::Vector3d predicted = calibrationMatrix * (scale * sample.target.position) + parameters.translation;
			const Eigen::Vector3d actual = sample.reference.position + refMatrix * parameters.heldTranslation;
			const double positionError = (actual - predicted).norm();
			positionSquaredSum += positionError * positionError;
		}

		const double count = static_cast<double>(std::max<size_t>(1, inlierIndices.size()));
		rotationRmsDegOut = std::sqrt(rotationSquaredSum / count) * 180.0 / kPi;
		positionRmsMmOut = std::sqrt(positionSquaredSum / count) * 1000.0;
	}

	bool RefineCalibration(
		const std::vector<CalibrationSample> &samples,
		const std::vector<int> &inlierIndices,
		double scale,
		const CalibrationOptions &options,
		const CalibrationParameters &initialParameters,
		double initialRotationRmsDeg,
		double initialPositionRmsMm,
		CalibrationParameters &refinedParameters,
		double &refinedRotationRmsDeg,
		double &refinedPositionRmsMm)
	{
		if (inlierIndices.size() < 4 || options.refinementMaxIterations <= 0)
			return false;

		// 用初始内点残差的中位数估计两套残差尺度，避免旋转(弧度)与平移(米)量纲失衡。
		const Eigen::VectorXd rawInitial = ComputeResidualVector(
			samples, inlierIndices, scale, initialParameters, 1.0, 1.0);
		std::vector<double> rotationNorms;
		std::vector<double> positionNorms;
		rotationNorms.reserve(inlierIndices.size());
		positionNorms.reserve(inlierIndices.size());
		for (size_t i = 0; i < inlierIndices.size(); ++i)
		{
			rotationNorms.push_back(rawInitial.segment<3>(static_cast<int>(i) * 6).norm());
			positionNorms.push_back(rawInitial.segment<3>(static_cast<int>(i) * 6 + 3).norm());
		}
		const double sigmaRot = std::max(1.0e-4, Median(rotationNorms) * 1.4826);
		const double sigmaPos = std::max(1.0e-4, Median(positionNorms) * 1.4826);

		CalibrationParameters current = initialParameters;
		Eigen::VectorXd residuals = ComputeResidualVector(samples, inlierIndices, scale, current, sigmaRot, sigmaPos);
		const double initialLoss = ComputeRobustLoss(residuals, options.refinementHuberDelta);
		double currentLoss = initialLoss;
		if (!std::isfinite(initialLoss))
			return false;

		const int residualCount = static_cast<int>(residuals.size());
		const int parameterCount = 12;
		double damping = 1.0e-3;

		for (int iteration = 0; iteration < options.refinementMaxIterations; ++iteration)
		{
			Eigen::MatrixXd jacobian(residualCount, parameterCount);
			const double epsilon = 1.0e-6;
			for (int parameter = 0; parameter < parameterCount; ++parameter)
			{
				Eigen::Matrix<double, 12, 1> step = Eigen::Matrix<double, 12, 1>::Zero();
				step(parameter) = epsilon;
				const CalibrationParameters perturbed = ApplyParameterDelta(current, step);
				const Eigen::VectorXd perturbedResiduals = ComputeResidualVector(
					samples, inlierIndices, scale, perturbed, sigmaRot, sigmaPos);
				jacobian.col(parameter) = (perturbedResiduals - residuals) / epsilon;
			}
			if (!jacobian.allFinite())
				return false;

			// IRLS：对超过 Huber 阈值的残差块按 delta/norm 降权。
			Eigen::VectorXd weightedResiduals = residuals;
			Eigen::MatrixXd weightedJacobian = jacobian;
			const int sampleCount = static_cast<int>(inlierIndices.size());
			for (int i = 0; i < sampleCount; ++i)
			{
				for (int block = 0; block < 2; ++block)
				{
					const int start = i * 6 + block * 3;
					const double norm = residuals.segment<3>(start).norm();
					const double weight = (norm > options.refinementHuberDelta)
						? options.refinementHuberDelta / norm : 1.0;
					const double sqrtWeight = std::sqrt(weight);
					weightedResiduals.segment<3>(start) *= sqrtWeight;
					weightedJacobian.block<3, 12>(start, 0) *= sqrtWeight;
				}
			}

			const Eigen::Matrix<double, 12, 12> normal = weightedJacobian.transpose() * weightedJacobian;
			const Eigen::Matrix<double, 12, 1> gradient = weightedJacobian.transpose() * weightedResiduals;

			bool accepted = false;
			for (int attempt = 0; attempt < 5; ++attempt)
			{
				Eigen::Matrix<double, 12, 12> system = normal;
				for (int k = 0; k < parameterCount; ++k)
					system(k, k) += damping * std::max(normal(k, k), 1.0e-9);
				Eigen::LDLT<Eigen::Matrix<double, 12, 12> > systemSolver(system);
				if (systemSolver.info() != Eigen::Success)
				{
					damping *= 5.0;
					continue;
				}
				const Eigen::Matrix<double, 12, 1> delta = -systemSolver.solve(gradient);
				if (systemSolver.info() != Eigen::Success || !delta.allFinite())
				{
					damping *= 5.0;
					continue;
				}
				const CalibrationParameters candidate = ApplyParameterDelta(current, delta);
				const Eigen::VectorXd candidateResiduals = ComputeResidualVector(
					samples, inlierIndices, scale, candidate, sigmaRot, sigmaPos);
				const double candidateLoss = ComputeRobustLoss(candidateResiduals, options.refinementHuberDelta);
				if (std::isfinite(candidateLoss) && candidateLoss < currentLoss)
				{
					current = candidate;
					residuals = candidateResiduals;
					currentLoss = candidateLoss;
					damping = std::max(damping / 3.0, 1.0e-9);
					accepted = true;
					if (delta.norm() < options.refinementStepTolerance)
						iteration = options.refinementMaxIterations;
					break;
				}
				damping *= 5.0;
			}
			if (!accepted)
				break;
		}

		ComputeResidualMetrics(
			samples, inlierIndices, scale, current,
			refinedRotationRmsDeg, refinedPositionRmsMm);
		if (!std::isfinite(currentLoss) || !std::isfinite(refinedRotationRmsDeg) || !std::isfinite(refinedPositionRmsMm))
			return false;

		// 以鲁棒目标改善为前提，同时不显著劣化内点 RMS；否则保留闭式解。
		const double tiny = 1.0e-9;
		const bool lossImproved = currentLoss < initialLoss - tiny * std::max(1.0, initialLoss);
		const bool metricsAcceptable =
			refinedRotationRmsDeg <= initialRotationRmsDeg * 1.05 + 1.0e-4 &&
			refinedPositionRmsMm <= initialPositionRmsMm * 1.05 + 1.0e-4;
		if (!lossImproved || !metricsAcceptable)
			return false;

		refinedParameters = current;
		return true;
	}
}

bool SolveKabschRotation(const Eigen::Matrix3d &crossCovariance, Eigen::Matrix3d &rotationOut)
{
	if (!crossCovariance.allFinite() || crossCovariance.norm() < 1.0e-15)
		return false;

	Eigen::JacobiSVD<Eigen::Matrix3d> svd(crossCovariance, Eigen::ComputeFullU | Eigen::ComputeFullV);
	const Eigen::Matrix3d u = svd.matrixU();
	const Eigen::Matrix3d v = svd.matrixV();
	if (!u.allFinite() || !v.allFinite())
		return false;

	Eigen::Matrix3d diagonal = Eigen::Matrix3d::Identity();
	if ((u * v.transpose()).determinant() < 0.0)
		diagonal(2, 2) = -1.0;

	const Eigen::Matrix3d rotation = u * diagonal * v.transpose();
	if (!rotation.allFinite())
		return false;

	rotationOut = rotation;
	return true;
}

std::string CalibrationFailureToString(CalibrationFailure failure)
{
	switch (failure)
	{
	case CalibrationFailure::None:
		return "none";
	case CalibrationFailure::NotEnoughSamples:
		return "not_enough_samples";
	case CalibrationFailure::NoValidPairs:
		return "no_valid_pairs";
	case CalibrationFailure::RotationSolveFailed:
		return "rotation_solve_failed";
	case CalibrationFailure::LowCoverage:
		return "low_coverage";
	case CalibrationFailure::IllConditionedTranslation:
		return "ill_conditioned_translation";
	case CalibrationFailure::TooManyOutliers:
		return "too_many_outliers";
	case CalibrationFailure::NonFiniteResult:
		return "non_finite_result";
	case CalibrationFailure::ExcessiveResidual:
		return "excessive_residual";
	}
	return "unknown";
}

Eigen::Quaterniond NormalizeQuaternion(const Eigen::Quaterniond &q)
{
	Eigen::Quaterniond normalized = q;
	const double norm = normalized.norm();
	if (!(norm > 1.0e-15) || !std::isfinite(norm))
		return Eigen::Quaterniond::Identity();
	normalized.coeffs() /= norm;
	if (normalized.w() < 0.0 && std::abs(normalized.w()) > 1.0e-12)
		normalized.coeffs() *= -1.0;
	return normalized;
}

double RotationAngleRad(const Eigen::Quaterniond &q)
{
	const Eigen::Quaterniond normalized = NormalizeQuaternion(q);
	const double w = std::max(0.0, std::min(1.0, std::abs(normalized.w())));
	return 2.0 * std::acos(w);
}

Eigen::Quaterniond QuaternionFromEulerAngles(const Eigen::Vector3d &eulerDegrees)
{
	const Eigen::Vector3d euler = eulerDegrees * kPi / 180.0;
	const Eigen::Quaterniond rotation =
		Eigen::AngleAxisd(euler(0), Eigen::Vector3d::UnitZ()) *
		Eigen::AngleAxisd(euler(1), Eigen::Vector3d::UnitY()) *
		Eigen::AngleAxisd(euler(2), Eigen::Vector3d::UnitX());
	return NormalizeQuaternion(rotation);
}

Eigen::Vector3d EulerAnglesFromQuaternion(const Eigen::Quaterniond &rotation)
{
	const Eigen::Matrix3d matrix = QuaternionToMatrix(rotation);
	return matrix.eulerAngles(2, 1, 0) * 180.0 / kPi;
}

CalibrationSolveResult SolveCalibration(
	const std::vector<CalibrationSample> &samples,
	double scale,
	const CalibrationOptions &options)
{
	const std::chrono::steady_clock::time_point startTime = std::chrono::steady_clock::now();
	CalibrationSolveResult result;
	result.quality.inputCount = static_cast<int>(samples.size());

	if (!IsFiniteScalar(scale) || !(scale > 0.0))
	{
		result.failure = CalibrationFailure::NonFiniteResult;
		return result;
	}
	if (static_cast<int>(samples.size()) < options.minSamples)
	{
		result.failure = CalibrationFailure::NotEnoughSamples;
		return result;
	}

	for (size_t i = 0; i < samples.size(); ++i)
	{
		if (!IsFiniteScalar(samples[i].time) ||
			!IsFiniteQuaternion(samples[i].reference.rotation) ||
			!IsFiniteQuaternion(samples[i].target.rotation) ||
			!IsFiniteVector(samples[i].reference.position) ||
			!IsFiniteVector(samples[i].target.position))
		{
			result.failure = CalibrationFailure::NonFiniteResult;
			return result;
		}
	}

	// 可选算法：先估计目标轨迹的相对时间偏置并重采样对齐，再与原始求解结果做残差对比门控；
	// 估计不可靠、对齐失败或空间残差未显著改善时自动回退到原算法。
	if (options.algorithm == CalibrationAlgorithm::TimeAligned)
	{
		CalibrationOptions coreOptions = options;
		coreOptions.algorithm = CalibrationAlgorithm::Original;

		double estimatedOffset = 0.0;
		double maxGapSeconds = 0.0;
		std::vector<CalibrationSample> alignedSamples;
		const bool hasAlignedSamples =
			EstimateRelativeTimeOffset(samples, options, estimatedOffset, maxGapSeconds) &&
			BuildTimeAlignedSamples(samples, estimatedOffset, maxGapSeconds, alignedSamples) &&
			static_cast<int>(alignedSamples.size()) >= coreOptions.minSamples;

		if (hasAlignedSamples)
		{
			CalibrationSolveResult alignedResult = SolveCalibration(alignedSamples, scale, coreOptions);
			CalibrationSolveResult baselineResult = SolveCalibration(samples, scale, coreOptions);

			bool acceptAligned = alignedResult.valid;
			if (acceptAligned && baselineResult.valid)
			{
				// 若原解已有效，时间对齐必须同时显著降低旋转残差且不明显恶化位置残差。
				const bool rotationImproved =
					alignedResult.quality.rotationRmsDeg <= baselineResult.quality.rotationRmsDeg * 0.85 &&
					(baselineResult.quality.rotationRmsDeg - alignedResult.quality.rotationRmsDeg) >= 0.05;
				const double maxAllowedPositionRms = std::max(
					baselineResult.quality.positionRmsMm * 1.15,
					baselineResult.quality.positionRmsMm + 0.5);
				const bool positionSafe = alignedResult.quality.positionRmsMm <= maxAllowedPositionRms;
				acceptAligned = rotationImproved && positionSafe;
			}
			else if (acceptAligned &&
				baselineResult.failure == CalibrationFailure::ExcessiveResidual &&
				baselineResult.quality.positionRmsMm > 0.0)
			{
				// 防止旋转与位置延迟不同步时，用旋转对齐强行移动位置造成平移精度严重劣化。
				if (alignedResult.quality.positionRmsMm >
					std::max(10.0, baselineResult.quality.positionRmsMm * 2.0))
				{
					acceptAligned = false;
				}
			}

			if (acceptAligned)
			{
				alignedResult.quality.estimatedTimeOffsetMs = estimatedOffset * 1000.0;
				alignedResult.quality.temporalAligned = true;
				alignedResult.quality.solveMilliseconds = std::chrono::duration<double, std::milli>(
					std::chrono::steady_clock::now() - startTime).count();
				return alignedResult;
			}

			baselineResult.quality.estimatedTimeOffsetMs = 0.0;
			baselineResult.quality.temporalAligned = false;
			baselineResult.quality.solveMilliseconds = std::chrono::duration<double, std::milli>(
				std::chrono::steady_clock::now() - startTime).count();
			return baselineResult;
		}

		CalibrationSolveResult fallback = SolveCalibration(samples, scale, coreOptions);
		fallback.quality.estimatedTimeOffsetMs = 0.0;
		fallback.quality.temporalAligned = false;
		fallback.quality.solveMilliseconds = std::chrono::duration<double, std::milli>(
			std::chrono::steady_clock::now() - startTime).count();
		return fallback;
	}

	const std::vector<PairObservation> moderatePairs = BuildModeratePairs(samples, options);
	if (moderatePairs.size() < 2)
	{
		result.failure = CalibrationFailure::NoValidPairs;
		return result;
	}

	std::vector<int> moderateInlierIndices;
	const RotationSolve ransacRotation = InitialRotationRansac(moderatePairs, options, moderateInlierIndices);
	if (!ransacRotation.valid)
	{
		bool hasNonParallelAxes = false;
		for (size_t i = 0; i < moderatePairs.size() && !hasNonParallelAxes; ++i)
		{
			for (size_t j = i + 1; j < moderatePairs.size(); ++j)
			{
				const Eigen::Vector3d a = moderatePairs[i].tgtVec.normalized();
				const Eigen::Vector3d b = moderatePairs[j].tgtVec.normalized();
				if (a.cross(b).norm() > 1.0e-3)
				{
					hasNonParallelAxes = true;
					break;
				}
			}
		}
		result.failure = hasNonParallelAxes ? CalibrationFailure::RotationSolveFailed : CalibrationFailure::LowCoverage;
		return result;
	}

	std::vector<int> candidateIndices;
	candidateIndices.reserve(samples.size());
	for (size_t i = 0; i < samples.size(); ++i)
		candidateIndices.push_back(static_cast<int>(i));

	Eigen::Quaterniond currentRotation = ransacRotation.rotation;
	Eigen::Quaterniond heldOffsetRotation = Eigen::Quaterniond::Identity();
	int pairCount = static_cast<int>(moderatePairs.size());

	// 用 RANSAC 内点 pair 涉及的样本子集估计固定相对姿态中心，提升抗同向滑移能力。
	std::vector<char> seedMask(samples.size(), 0);
	for (size_t i = 0; i < moderateInlierIndices.size(); ++i)
	{
		const int pairIndex = moderateInlierIndices[i];
		if (pairIndex >= 0 && static_cast<size_t>(pairIndex) < moderatePairs.size())
		{
			seedMask[static_cast<size_t>(moderatePairs[pairIndex].first)] = 1;
			seedMask[static_cast<size_t>(moderatePairs[pairIndex].second)] = 1;
		}
	}
	std::vector<int> seedSamples;
	for (size_t i = 0; i < seedMask.size(); ++i)
	{
		if (seedMask[i])
			seedSamples.push_back(static_cast<int>(i));
	}
	Eigen::Quaterniond seedCenter;
	bool hasSeedCenter = false;
	if (seedSamples.size() >= 3)
	{
		Eigen::Quaterniond seedHeld;
		DetectOrientationInliers(samples, seedSamples, currentRotation, options, seedHeld);
		seedCenter = seedHeld;
		hasSeedCenter = IsFiniteQuaternion(seedCenter);
	}

	std::vector<int> orientationInliers = DetectOrientationInliers(
		samples, candidateIndices, currentRotation, options, heldOffsetRotation,
		hasSeedCenter ? &seedCenter : nullptr);
	if (orientationInliers.empty())
	{
		result.failure = CalibrationFailure::TooManyOutliers;
		return result;
	}

	// 用方向内点重新估计旋转（包含近 180 度 pair 的符号对齐）。
	const RotationSolve refinedRotation = RefineRotationWithHuber(
		samples, orientationInliers, currentRotation, options, pairCount);
	if (refinedRotation.valid)
		currentRotation = refinedRotation.rotation;

	// 重新计算一次方向内点与平均固定偏移。
	orientationInliers = DetectOrientationInliers(
		samples, candidateIndices, currentRotation, options, heldOffsetRotation,
		hasSeedCenter ? &seedCenter : nullptr);
	if (static_cast<double>(orientationInliers.size()) <
		(1.0 - options.maxOutlierFraction) * static_cast<double>(samples.size()) ||
		static_cast<int>(orientationInliers.size()) < options.minSamples)
	{
		result.failure = CalibrationFailure::TooManyOutliers;
		return result;
	}

	// 平移线性求解与位置离群剔除。
	Eigen::Vector3d translation = Eigen::Vector3d::Zero();
	Eigen::Vector3d heldOffsetTranslation = Eigen::Vector3d::Zero();
	double condition = std::numeric_limits<double>::infinity();
	if (!SolveTranslationLinear(
		samples, orientationInliers, currentRotation, scale, options,
		translation, heldOffsetTranslation, condition))
	{
		result.failure = CalibrationFailure::NonFiniteResult;
		return result;
	}

	std::vector<double> positionResiduals;
	std::vector<int> finalInliers = DetectPositionInliers(
		samples, orientationInliers, currentRotation, translation, heldOffsetTranslation,
		scale, options, positionResiduals);

	if (static_cast<double>(finalInliers.size()) <
		(1.0 - options.maxOutlierFraction) * static_cast<double>(samples.size()) ||
		static_cast<int>(finalInliers.size()) < options.minSamples)
	{
		result.failure = CalibrationFailure::TooManyOutliers;
		return result;
	}

	if (finalInliers.size() != orientationInliers.size())
	{
		// 位置离群剔除后重新求解旋转与平移，避免纯平移异常样本继续影响固定偏移。
		const RotationSolve secondRotation = RefineRotationWithHuber(
			samples, finalInliers, currentRotation, options, pairCount);
		if (secondRotation.valid)
			currentRotation = secondRotation.rotation;

		Eigen::Quaterniond secondHeldRotation;
		const std::vector<int> secondOrientationInliers = DetectOrientationInliers(
			samples, finalInliers, currentRotation, options, secondHeldRotation, nullptr);
		if (secondOrientationInliers.size() >= static_cast<size_t>(options.minSamples))
		{
			finalInliers = secondOrientationInliers;
			heldOffsetRotation = secondHeldRotation;
		}
		if (static_cast<double>(finalInliers.size()) <
			(1.0 - options.maxOutlierFraction) * static_cast<double>(samples.size()) ||
			static_cast<int>(finalInliers.size()) < options.minSamples)
		{
			result.failure = CalibrationFailure::TooManyOutliers;
			return result;
		}

		if (!SolveTranslationLinear(
			samples, finalInliers, currentRotation, scale, options,
			translation, heldOffsetTranslation, condition))
		{
			result.failure = CalibrationFailure::NonFiniteResult;
			return result;
		}
		positionResiduals.clear();
		const std::vector<int> verified = DetectPositionInliers(
			samples, finalInliers, currentRotation, translation, heldOffsetTranslation,
			scale, options, positionResiduals);
		if (verified.size() < static_cast<size_t>(options.minSamples) ||
			static_cast<double>(verified.size()) <
				(1.0 - options.maxOutlierFraction) * static_cast<double>(samples.size()))
		{
			result.failure = CalibrationFailure::TooManyOutliers;
			return result;
		}
		if (verified.size() != finalInliers.size())
		{
			finalInliers = verified;
			if (!SolveTranslationLinear(
				samples, finalInliers, currentRotation, scale, options,
				translation, heldOffsetTranslation, condition))
			{
				result.failure = CalibrationFailure::NonFiniteResult;
				return result;
			}
		}
	}

	if (!IsFiniteQuaternion(currentRotation) || !IsFiniteVector(translation))
	{
		result.failure = CalibrationFailure::NonFiniteResult;
		return result;
	}

	// 覆盖度检查（基于内点参考姿态的相对旋转分布）。
	Eigen::Vector3d coverageValues;
	double secondAxisRms = 0.0;
	double coverageRatio = 0.0;
	ComputeCoverage(samples, finalInliers, coverageValues, secondAxisRms, coverageRatio);
	result.quality.coverageEigenvalues = coverageValues;
	if (secondAxisRms < options.minCoverageSecondAxisRmsRad || coverageRatio < options.minCoverageEigenRatio)
	{
		result.failure = CalibrationFailure::LowCoverage;
		return result;
	}

	if (!(condition <= options.maxTranslationCondition) ||
		condition <= 0.0)
	{
		result.failure = CalibrationFailure::IllConditionedTranslation;
		result.quality.translationCondition = condition;
		return result;
	}

	// 最终质量指标：方向一致性与位置重投影残差。
	std::vector<Eigen::Quaterniond> heldQuats;
	heldQuats.reserve(finalInliers.size());
	for (size_t k = 0; k < finalInliers.size(); ++k)
	{
		const CalibrationSample &sample = samples[finalInliers[k]];
		heldQuats.push_back(NormalizeQuaternion(
			sample.reference.rotation.conjugate() * currentRotation * sample.target.rotation));
	}
	Eigen::Quaterniond finalHeldRotation = AverageQuaternions(heldQuats);

	CalibrationParameters currentParameters;
	currentParameters.rotation = currentRotation;
	currentParameters.translation = translation;
	currentParameters.heldRotation = finalHeldRotation;
	currentParameters.heldTranslation = heldOffsetTranslation;

	double rotationRmsDeg = 0.0;
	double positionRmsMm = 0.0;
	ComputeResidualMetrics(
		samples, finalInliers, scale, currentParameters, rotationRmsDeg, positionRmsMm);

	int refined = 0;
	if (options.enableRefinement)
	{
		CalibrationParameters refinedParameters;
		double refinedRotationRmsDeg = 0.0;
		double refinedPositionRmsMm = 0.0;
		if (RefineCalibration(
			samples, finalInliers, scale, options, currentParameters,
			rotationRmsDeg, positionRmsMm,
			refinedParameters, refinedRotationRmsDeg, refinedPositionRmsMm))
		{
			currentParameters = refinedParameters;
			rotationRmsDeg = refinedRotationRmsDeg;
			positionRmsMm = refinedPositionRmsMm;
			refined = 1;
		}
	}

	currentRotation = currentParameters.rotation;
	translation = currentParameters.translation;
	finalHeldRotation = currentParameters.heldRotation;
	heldOffsetTranslation = currentParameters.heldTranslation;

	result.quality.rotationRmsDeg = rotationRmsDeg;
	result.quality.positionRmsMm = positionRmsMm;
	result.quality.inlierCount = static_cast<int>(finalInliers.size());
	result.quality.rejectedCount = static_cast<int>(samples.size() - finalInliers.size());
	result.quality.pairCount = pairCount;
	result.quality.translationCondition = condition;
	result.quality.refined = refined;
	result.rotation = currentRotation;
	result.translation = translation;
	result.heldOffsetRotation = finalHeldRotation;
	result.heldOffsetTranslation = heldOffsetTranslation;
	result.quality.solveMilliseconds = std::chrono::duration<double, std::milli>(
		std::chrono::steady_clock::now() - startTime).count();

	if (!IsFiniteScalar(rotationRmsDeg) || !IsFiniteScalar(positionRmsMm))
	{
		result.failure = CalibrationFailure::NonFiniteResult;
		return result;
	}
	if (rotationRmsDeg > options.maxRotationRmsDeg || positionRmsMm > options.maxPositionRmsMm)
	{
		result.failure = CalibrationFailure::ExcessiveResidual;
		return result;
	}

	result.valid = true;
	result.failure = CalibrationFailure::None;
	return result;
}

CalibrationCoverage EvaluateOrientationCoverage(
	const std::vector<CalibrationSample> &samples,
	const std::vector<int> &indices)
{
	CalibrationCoverage coverage;
	ComputeCoverage(samples, indices, coverage.eigenvalues, coverage.secondAxisRms, coverage.ratio);
	return coverage;
}
