#pragma once

#include "CalibrationMath.h"

#include <vector>

// 估计参考与目标轨迹之间的恒定相对时间偏置 tau（秒，目标滞后参考为正），
// 同时输出基于轨迹采样间隔推导的最大合法插值时间间隔 maxGapOut。
// 当轨迹存在非有限值、采样跨度不足、旋转激励不足或未检测到显著偏置时返回 false。
bool EstimateRelativeTimeOffset(
	const std::vector<CalibrationSample> &samples,
	const CalibrationOptions &options,
	double &tauOut,
	double &maxGapOut);

// 按给定的时间偏置 tau 对目标位姿序列重采样（旋转 SLERP、位置线性插值）并与参考时间戳对齐。
// 若目标区间跨度大于 maxGapSeconds 或落在样本时间范围外，则跳过对应样本以防跨断层插值。
bool BuildTimeAlignedSamples(
	const std::vector<CalibrationSample> &samples,
	double tau,
	double maxGapSeconds,
	std::vector<CalibrationSample> &alignedOut);
