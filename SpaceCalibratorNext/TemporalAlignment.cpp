#include "TemporalAlignment.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
	const double kTimeTolerance = 1.0e-9;

	double MedianValue(std::vector<double> values)
	{
		if (values.empty())
			return 0.0;
		std::sort(values.begin(), values.end());
		const size_t middle = values.size() / 2;
		if (values.size() % 2 == 0)
			return 0.5 * (values[middle - 1] + values[middle]);
		return values[middle];
	}

	CalibrationPose InterpolateBetweenSamples(
		const CalibrationSample &first,
		const CalibrationSample &second,
		double alpha)
	{
		Eigen::Quaterniond q0 = NormalizeQuaternion(first.target.rotation);
		Eigen::Quaterniond q1 = NormalizeQuaternion(second.target.rotation);
		if (q0.dot(q1) < 0.0)
			q1.coeffs() *= -1.0;
		CalibrationPose pose;
		pose.rotation = NormalizeQuaternion(q0.slerp(alpha, q1));
		pose.position = (1.0 - alpha) * first.target.position + alpha * second.target.position;
		return pose;
	}

	bool InterpolateAtCursor(
		const std::vector<CalibrationSample> &samples,
		double queryTime,
		double maxGapSeconds,
		size_t &cursor,
		CalibrationPose &poseOut)
	{
		const size_t count = samples.size();
		if (count == 0 || !std::isfinite(queryTime))
			return false;

		while (cursor < count && samples[cursor].time < queryTime)
			++cursor;

		if (cursor < count && std::abs(samples[cursor].time - queryTime) <= kTimeTolerance)
		{
			poseOut = samples[cursor].target;
			return true;
		}
		if (cursor > 0 && std::abs(samples[cursor - 1].time - queryTime) <= kTimeTolerance)
		{
			poseOut = samples[cursor - 1].target;
			return true;
		}
		if (cursor == 0 || cursor == count)
			return false;

		const CalibrationSample &first = samples[cursor - 1];
		const CalibrationSample &second = samples[cursor];
		const double deltaTime = second.time - first.time;
		if (!std::isfinite(deltaTime) || !(deltaTime > 1.0e-12) || deltaTime > maxGapSeconds)
			return false;

		const double alpha = (queryTime - first.time) / deltaTime;
		if (!std::isfinite(alpha) || alpha < 0.0 || alpha > 1.0)
			return false;

		poseOut = InterpolateBetweenSamples(first, second, alpha);
		return true;
	}

	Eigen::Vector3d RelativeRotationVector(
		const Eigen::Quaterniond &first,
		const Eigen::Quaterniond &second)
	{
		Eigen::Quaterniond delta = NormalizeQuaternion(first * second.conjugate());
		if (delta.w() < 0.0)
			delta.coeffs() *= -1.0;
		return delta.vec();
	}

	struct TemporalPair
	{
		int first = 0;
		int second = 0;
		Eigen::Vector3d refVec = Eigen::Vector3d::Zero();
	};

	// 复用工作缓冲，避免在粗+细近两百次时间偏移代价评估中反复分配堆内存。
	struct TemporalEvalWorkspace
	{
		std::vector<CalibrationPose> shiftedTargets;
		std::vector<char> validSamples;
		std::vector<Eigen::Vector3d> refVectors;
		std::vector<Eigen::Vector3d> tgtVectors;
		std::vector<char> usedPairs;
		std::vector<double> weights;

		void Prepare(size_t sampleCount, size_t pairCount)
		{
			shiftedTargets.resize(sampleCount);
			validSamples.assign(sampleCount, 0);
			refVectors.resize(pairCount);
			tgtVectors.resize(pairCount);
			usedPairs.assign(pairCount, 0);
			weights.assign(pairCount, 1.0);
		}
	};

	bool SolveRotationFromCorrespondences(
		const std::vector<Eigen::Vector3d> &refVectors,
		const std::vector<Eigen::Vector3d> &tgtVectors,
		const std::vector<double> &weights,
		const std::vector<char> &used,
		Eigen::Matrix3d &rotationOut)
	{
		Eigen::Matrix3d cross = Eigen::Matrix3d::Zero();
		for (size_t k = 0; k < refVectors.size(); ++k)
		{
			if (!used[k] || !(weights[k] > 0.0) || !std::isfinite(weights[k]))
				continue;
			cross += weights[k] * (refVectors[k] * tgtVectors[k].transpose());
		}
		return SolveKabschRotation(cross, rotationOut);
	}

	// 给定相对时间偏置 tau，在公共时间窗样本对上计算参考/目标相对旋转一致性代价。
	bool EvaluateTimeOffsetCost(
		const std::vector<CalibrationSample> &samples,
		const std::vector<TemporalPair> &pairs,
		double tau,
		double maxGapSeconds,
		TemporalEvalWorkspace &workspace,
		double &scoreOut)
	{
		scoreOut = 0.0;
		if (pairs.empty())
			return false;

		const size_t sampleCount = samples.size();
		const size_t pairCount = pairs.size();
		workspace.Prepare(sampleCount, pairCount);

		// samples[i].time 严格递增，因此 queryTime = samples[i].time + tau 也单调递增，可用双指针 O(N) 插值。
		size_t cursor = 0;
		for (size_t i = 0; i < sampleCount; ++i)
		{
			CalibrationPose pose;
			if (InterpolateAtCursor(samples, samples[i].time + tau, maxGapSeconds, cursor, pose))
			{
				workspace.shiftedTargets[i] = pose;
				workspace.validSamples[i] = 1;
			}
		}

		int validPairCount = 0;
		for (size_t k = 0; k < pairCount; ++k)
		{
			const TemporalPair &pair = pairs[k];
			if (!workspace.validSamples[static_cast<size_t>(pair.first)] ||
				!workspace.validSamples[static_cast<size_t>(pair.second)])
			{
				continue;
			}
			workspace.refVectors[k] = pair.refVec;
			workspace.tgtVectors[k] = RelativeRotationVector(
				workspace.shiftedTargets[static_cast<size_t>(pair.first)].rotation,
				workspace.shiftedTargets[static_cast<size_t>(pair.second)].rotation);
			workspace.usedPairs[k] = 1;
			++validPairCount;
		}

		const int minValidPairs = std::max(6, static_cast<int>((pairCount * 7) / 10));
		if (validPairCount < minValidPairs)
			return false;

		Eigen::Matrix3d rotation = Eigen::Matrix3d::Identity();
		if (!SolveRotationFromCorrespondences(
			workspace.refVectors, workspace.tgtVectors, workspace.weights, workspace.usedPairs, rotation))
		{
			return false;
		}

		// 一次鲁棒重加权，避免少量滑移/飞点主导旋转对齐估计。
		for (size_t k = 0; k < pairCount; ++k)
		{
			if (!workspace.usedPairs[k])
				continue;
			const double relativeError =
				(workspace.refVectors[k] - rotation * workspace.tgtVectors[k]).norm() /
				std::max(workspace.refVectors[k].norm(), 0.01);
			if (relativeError > 0.5)
				workspace.weights[k] = 0.5 / relativeError;
		}
		Eigen::Matrix3d robustRotation = rotation;
		if (SolveRotationFromCorrespondences(
			workspace.refVectors, workspace.tgtVectors, workspace.weights, workspace.usedPairs, robustRotation))
		{
			rotation = robustRotation;
		}

		double sum = 0.0;
		for (size_t k = 0; k < pairCount; ++k)
		{
			if (!workspace.usedPairs[k])
				continue;
			const double relativeError =
				(workspace.refVectors[k] - rotation * workspace.tgtVectors[k]).norm() /
				std::max(workspace.refVectors[k].norm(), 0.01);
			const double capped = std::min(relativeError, 0.75);
			sum += capped * capped;
		}
		scoreOut = sum / static_cast<double>(validPairCount);
		return std::isfinite(scoreOut);
	}
}

bool EstimateRelativeTimeOffset(
	const std::vector<CalibrationSample> &samples,
	const CalibrationOptions &options,
	double &tauOut,
	double &maxGapOut)
{
	tauOut = 0.0;
	maxGapOut = 0.0;

	const size_t count = samples.size();
	if (count < 8 || !std::isfinite(options.maxTimeOffsetSeconds) || !(options.maxTimeOffsetSeconds > 0.0))
		return false;

	for (size_t i = 0; i < count; ++i)
	{
		if (!std::isfinite(samples[i].time))
			return false;
		if (i > 0 && !(samples[i].time > samples[i - 1].time + kTimeTolerance))
			return false;
	}

	const double maxTau = options.maxTimeOffsetSeconds;
	const double span = samples.back().time - samples.front().time;
	if (!std::isfinite(span) || span < 2.0 * maxTau + 0.2)
		return false;

	std::vector<double> steps;
	steps.reserve(count - 1);
	for (size_t i = 1; i < count; ++i)
		steps.push_back(samples[i].time - samples[i - 1].time);
	const double medianStep = MedianValue(steps);
	if (!std::isfinite(medianStep) || !(medianStep > 1.0e-6))
		return false;

	const double maxGapSeconds =
		(options.maxTimeInterpolationGapSeconds > 0.0 && std::isfinite(options.maxTimeInterpolationGapSeconds))
		? options.maxTimeInterpolationGapSeconds
		: std::max(0.08, 4.0 * medianStep);
	maxGapOut = maxGapSeconds;

	// 只在所有候选 tau in [-maxTau, +maxTau] 都覆盖的公共时间窗内采样，消除边界裁切偏差。
	const double windowStart = samples.front().time + maxTau - kTimeTolerance;
	const double windowEnd = samples.back().time - maxTau + kTimeTolerance;
	if (!(windowEnd > windowStart + 0.05))
		return false;

	const double targetDt = std::max(0.033, medianStep);
	const double maxPairDt = std::max(2.5 * targetDt, maxGapSeconds);

	std::vector<TemporalPair> pairs;
	pairs.reserve(count);
	for (size_t i = 0; i + 1 < count; ++i)
	{
		if (samples[i].time < windowStart)
			continue;
		if (samples[i].time > windowEnd)
			break;

		for (size_t j = i + 1; j < count; ++j)
		{
			if ((samples[j].time - samples[j - 1].time) > maxGapSeconds || samples[j].time > windowEnd)
				break;

			const double dt = samples[j].time - samples[i].time;
			if (dt > maxPairDt)
				break;
			if (dt < targetDt - 0.25 * medianStep)
				continue;

			Eigen::Quaterniond refDelta = NormalizeQuaternion(
				samples[i].reference.rotation * samples[j].reference.rotation.conjugate());
			const double refAngle = RotationAngleRad(refDelta);
			if (std::isfinite(refAngle) && refAngle <= options.maxModerateAngleRad)
			{
				if (refDelta.w() < 0.0)
					refDelta.coeffs() *= -1.0;
				const Eigen::Vector3d refVec = refDelta.vec();
				if (refVec.norm() > 1.0e-7)
				{
					TemporalPair pair;
					pair.first = static_cast<int>(i);
					pair.second = static_cast<int>(j);
					pair.refVec = refVec;
					pairs.push_back(pair);
				}
			}
			break;
		}
	}
	if (pairs.size() < 8)
		return false;

	double meanRefNorm = 0.0;
	for (size_t k = 0; k < pairs.size(); ++k)
		meanRefNorm += pairs[k].refVec.norm();
	meanRefNorm /= static_cast<double>(pairs.size());
	if (meanRefNorm < options.minTimeOffsetRotationSignal)
		return false;

	const double nominalStep = std::max(0.0005, options.timeOffsetCoarseStepSeconds);
	const int halfSteps = std::max(2, static_cast<int>(std::ceil(maxTau / nominalStep)));
	const double coarseStep = maxTau / static_cast<double>(halfSteps);

	std::vector<double> scores(static_cast<size_t>(2 * halfSteps + 1), std::numeric_limits<double>::infinity());
	std::vector<double> validScores;
	validScores.reserve(scores.size());

	TemporalEvalWorkspace workspace;
	int bestIndex = -1;
	double bestScore = std::numeric_limits<double>::infinity();
	for (int k = -halfSteps; k <= halfSteps; ++k)
	{
		const double tau = static_cast<double>(k) * coarseStep;
		double score = 0.0;
		const size_t index = static_cast<size_t>(k + halfSteps);
		if (EvaluateTimeOffsetCost(samples, pairs, tau, maxGapSeconds, workspace, score))
		{
			scores[index] = score;
			validScores.push_back(score);
			if (score < bestScore)
			{
				bestScore = score;
				bestIndex = static_cast<int>(index);
			}
		}
	}

	if (bestIndex < 0 || validScores.size() < scores.size() / 2)
		return false;
	// 最小值落在搜索边界通常意味着时间偏置超出可信范围或轨迹激励不足，安全回退。
	if (bestIndex == 0 || bestIndex == static_cast<int>(scores.size() - 1))
		return false;

	const double zeroScore = scores[static_cast<size_t>(halfSteps)];
	if (!std::isfinite(zeroScore) || !std::isfinite(bestScore))
		return false;
	const double medianScore = MedianValue(validScores);
	if (!(medianScore > 0.0) || bestScore > 0.8 * medianScore)
		return false;

	// 相对改善需显著超过纯观测噪声在半帧 SLERP 插值下约 25% 的理论平滑收益，防止零延迟误触发。
	const double improvement = zeroScore - bestScore;
	if (improvement < 0.30 * std::max(zeroScore, 1.0e-12))
		return false;

	const double coarseBestTau = static_cast<double>(bestIndex - halfSteps) * coarseStep;
	const double fineRange = std::min(coarseStep, maxTau);
	const int fineHalfSteps = 20;
	const double fineStep = fineRange / static_cast<double>(fineHalfSteps);
	double fineBestTau = coarseBestTau;
	double fineBestScore = bestScore;
	for (int k = -fineHalfSteps; k <= fineHalfSteps; ++k)
	{
		if (k == 0)
			continue;
		const double tau = std::max(-maxTau, std::min(maxTau, coarseBestTau + static_cast<double>(k) * fineStep));
		double score = 0.0;
		if (!EvaluateTimeOffsetCost(samples, pairs, tau, maxGapSeconds, workspace, score))
			continue;
		if (score < fineBestScore)
		{
			fineBestScore = score;
			fineBestTau = tau;
		}
	}

	const double minMeaningfulOffset = std::max(0.004, 0.6 * medianStep);
	if (!std::isfinite(fineBestTau) ||
		std::abs(fineBestTau) > maxTau ||
		std::abs(fineBestTau) < minMeaningfulOffset ||
		!(fineBestScore < zeroScore * 0.70))
	{
		return false;
	}

	tauOut = fineBestTau;
	return true;
}

bool BuildTimeAlignedSamples(
	const std::vector<CalibrationSample> &samples,
	double tau,
	double maxGapSeconds,
	std::vector<CalibrationSample> &alignedOut)
{
	alignedOut.clear();
	if (samples.empty() || !std::isfinite(tau) || !std::isfinite(maxGapSeconds) || !(maxGapSeconds > 0.0))
		return false;

	alignedOut.reserve(samples.size());
	size_t cursor = 0;
	for (size_t i = 0; i < samples.size(); ++i)
	{
		CalibrationPose alignedTarget;
		if (!InterpolateAtCursor(samples, samples[i].time + tau, maxGapSeconds, cursor, alignedTarget))
			continue;
		alignedOut.push_back(CalibrationSample(samples[i].reference, alignedTarget, samples[i].time));
	}
	return !alignedOut.empty();
}
