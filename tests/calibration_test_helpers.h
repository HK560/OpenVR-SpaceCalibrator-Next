#pragma once

#include "CalibrationMath.h"

#include <cmath>

namespace test_helpers
{
	inline CalibrationPose MakeFigureEightPose(double t, double periodSeconds = 1.8)
	{
		const double pi = 3.14159265358979323846;
		const double w = 2.0 * pi / periodSeconds;
		const Eigen::Vector3d eulerDegrees(
			30.0 * std::sin(w * t),
			42.0 * std::sin(w * t + 0.7),
			24.0 * std::sin(2.0 * w * t + 0.3));
		const Eigen::Vector3d position(
			0.24 * std::sin(w * t),
			0.12 * std::sin(2.0 * w * t),
			0.08 * std::cos(w * t) + 0.05 * std::sin(3.0 * w * t));
		return CalibrationPose(QuaternionFromEulerAngles(eulerDegrees), position);
	}
}
