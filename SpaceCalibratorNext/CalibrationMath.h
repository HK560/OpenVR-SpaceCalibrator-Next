#pragma once

#include <Eigen/Dense>
#include <Eigen/Geometry>

#include <string>
#include <vector>

struct CalibrationPose
{
	Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
	Eigen::Vector3d position = Eigen::Vector3d::Zero();

	CalibrationPose() { }
	CalibrationPose(const Eigen::Quaterniond &rotation, const Eigen::Vector3d &position)
		: rotation(rotation), position(position) { }
};

struct CalibrationSample
{
	CalibrationPose reference;
	CalibrationPose target;
	double time = 0.0;

	CalibrationSample() { }
	CalibrationSample(const CalibrationPose &reference, const CalibrationPose &target, double time = 0.0)
		: reference(reference), target(target), time(time) { }
};

enum class CalibrationFailure
{
	None,
	NotEnoughSamples,
	NoValidPairs,
	RotationSolveFailed,
	LowCoverage,
	IllConditionedTranslation,
	TooManyOutliers,
	NonFiniteResult,
	ExcessiveResidual,
};

std::string CalibrationFailureToString(CalibrationFailure failure);

enum class CalibrationAlgorithm
{
	Original = 0,
	TimeAligned = 1,
};

struct CalibrationQuality
{
	double rotationRmsDeg = 0.0;
	double positionRmsMm = 0.0;
	int inputCount = 0;
	int inlierCount = 0;
	int rejectedCount = 0;
	int pairCount = 0;
	int refined = 0;
	Eigen::Vector3d coverageEigenvalues = Eigen::Vector3d::Zero();
	double translationCondition = 0.0;
	double solveMilliseconds = 0.0;
	double estimatedTimeOffsetMs = 0.0;
	bool temporalAligned = false;
};

struct CalibrationSolveResult
{
	bool valid = false;
	Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
	Eigen::Vector3d translation = Eigen::Vector3d::Zero();
	Eigen::Quaterniond heldOffsetRotation = Eigen::Quaterniond::Identity();
	Eigen::Vector3d heldOffsetTranslation = Eigen::Vector3d::Zero();
	CalibrationFailure failure = CalibrationFailure::None;
	CalibrationQuality quality;
};

struct CalibrationOptions
{
	int minSamples = 12;
	double minRelativeAngleRad = 0.20;
	double maxModerateAngleRad = 2.60;
	double maxAngleMismatchRad = 0.25;

	int ransacMaxIterations = 128;
	int ransacScorePairLimit = 4096;
	double ransacInlierAngleRad = 0.12;

	double orientationOutlierMinRad = 0.06;
	double positionOutlierMinMeters = 0.012;
	double robustSigmaMultiplier = 4.0;
	double maxOutlierFraction = 0.55;

	double minCoverageSecondAxisRmsRad = 0.12;
	double minCoverageEigenRatio = 0.02;
	double maxTranslationCondition = 1.0e4;

	double maxRotationRmsDeg = 5.0;
	double maxPositionRmsMm = 50.0;

	bool enableRefinement = true;
	int refinementMaxIterations = 12;
	double refinementHuberDelta = 1.5;
	double refinementStepTolerance = 1.0e-8;

	// TimeAligned 算法：估计并校正目标设备的相对时间偏置（目标滞后为正），
	// 无法可靠估计时自动回退到原算法。
	CalibrationAlgorithm algorithm = CalibrationAlgorithm::Original;
	double maxTimeOffsetSeconds = 0.15;
	double timeOffsetCoarseStepSeconds = 0.002;
	double minTimeOffsetRotationSignal = 0.008;
	double maxTimeInterpolationGapSeconds = 0.0;
};

// 求解加权互协方差矩阵 C = sum(w_k * ref_k * tgt_k^T) 对应的最接近正交旋转矩阵（Kabsch）。
bool SolveKabschRotation(const Eigen::Matrix3d &crossCovariance, Eigen::Matrix3d &rotationOut);

// 将旋转从目标坐标映射到参考坐标：p_ref = R * p_tgt + t。
// scale 为驱动中已知的手动缩放系数，平移方程使用 R * (scale * p_tgt) + t。
CalibrationSolveResult SolveCalibration(
	const std::vector<CalibrationSample> &samples,
	double scale,
	const CalibrationOptions &options = CalibrationOptions());

struct CalibrationCoverage
{
	Eigen::Vector3d eigenvalues = Eigen::Vector3d::Zero();
	double secondAxisRms = 0.0;
	double ratio = 0.0;
};

// 对给定样本下标集合快速评估旋转覆盖度，用于求解前预检（避免低覆盖时反复跑完整求解）。
CalibrationCoverage EvaluateOrientationCoverage(
	const std::vector<CalibrationSample> &samples,
	const std::vector<int> &indices);

Eigen::Quaterniond NormalizeQuaternion(const Eigen::Quaterniond &q);
double RotationAngleRad(const Eigen::Quaterniond &q);
Eigen::Quaterniond QuaternionFromEulerAngles(const Eigen::Vector3d &eulerDegrees);
Eigen::Vector3d EulerAnglesFromQuaternion(const Eigen::Quaterniond &rotation);
