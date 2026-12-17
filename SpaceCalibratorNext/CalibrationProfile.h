#pragma once

#include "CalibrationMath.h"

#include <Eigen/Core>
#include <Eigen/Geometry>

#include <istream>
#include <ostream>
#include <string>
#include <vector>

struct CalibrationChaperoneData
{
	bool valid = false;
	bool autoApply = true;
	std::vector<float> playSpaceSize; // 2 floats
	std::vector<float> standingCenter; // 12 floats
	std::vector<float> geometry; // 12 floats per quad
};

struct CalibrationProfileData
{
	bool valid = false;
	std::string referenceTrackingSystem;
	std::string targetTrackingSystem;
	Eigen::Quaterniond rotation = Eigen::Quaterniond::Identity();
	Eigen::Vector3d translationCm = Eigen::Vector3d::Zero();
	double scale = 1.0;
	int calibrationSpeed = 0;
	CalibrationChaperoneData chaperone;
};

struct CalibrationProfileSettings
{
	bool continuousCalibration = false;
	std::string referenceDeviceSerial;
	std::string targetDeviceSerial;
	CalibrationAlgorithm calibrationAlgorithm = CalibrationAlgorithm::Original;
	std::string language = "auto";
	bool rememberLastDevices = true;
	std::string lastReferenceTrackingSystem;
	std::string lastReferenceDeviceSerial;
	std::string lastTargetTrackingSystem;
	std::string lastTargetDeviceSerial;
};

// 序列化根数组：有效 profile 时输出 [profile, settings]；清除校准后输出 [settings]。
bool SerializeProfiles(
	const CalibrationProfileData &profile,
	const CalibrationProfileSettings &settings,
	std::ostream &out,
	std::string *error = nullptr);

// 支持旧版仅 Euler profile、新版四元数 profile 与 settings-only 文档。
bool DeserializeProfiles(
	std::istream &in,
	CalibrationProfileData &profile,
	CalibrationProfileSettings &settings,
	std::string *error = nullptr);
