#include "CalibrationProfile.h"
#include "CalibrationMath.h"
#include "Localization.h"

#include <picojson.h>

#include <cmath>
#include <sstream>

namespace
{
	// picojson 对右值 set<T> 的模板声明与特化不一致（MSVC 下会链接失败），统一用左值辅助写入。
	void SetNumber(picojson::object &object, const char *key, double value)
	{
		object[key].set<double>(value);
	}

	void SetBool(picojson::object &object, const char *key, bool value)
	{
		object[key].set<bool>(value);
	}

	void SetString(picojson::object &object, const char *key, const std::string &value)
	{
		object[key].set<std::string>(value);
	}

	bool GetString(
		const picojson::object &object,
		const char *key,
		std::string &value)
	{
		const picojson::object::const_iterator it = object.find(key);
		if (it == object.end() || !it->second.is<std::string>())
			return false;
		value = it->second.get<std::string>();
		return true;
	}

	bool GetDouble(
		const picojson::object &object,
		const char *key,
		double &value)
	{
		const picojson::object::const_iterator it = object.find(key);
		if (it == object.end() || !it->second.is<double>())
			return false;
		const double parsed = it->second.get<double>();
		if (!std::isfinite(parsed))
			return false;
		value = parsed;
		return true;
	}

	bool GetBool(
		const picojson::object &object,
		const char *key,
		bool &value)
	{
		const picojson::object::const_iterator it = object.find(key);
		if (it == object.end() || !it->second.is<bool>())
			return false;
		value = it->second.get<bool>();
		return true;
	}

	bool ReadFloatArray(
		const picojson::value &value,
		size_t expectedCount,
		std::vector<float> &output)
	{
		if (!value.is<picojson::array>())
			return false;
		const picojson::array &array = value.get<picojson::array>();
		if (expectedCount != 0 && array.size() != expectedCount)
			return false;
		output.clear();
		output.reserve(array.size());
		for (size_t i = 0; i < array.size(); ++i)
		{
			if (!array[i].is<double>())
				return false;
			const double number = array[i].get<double>();
			if (!std::isfinite(number))
				return false;
			output.push_back(static_cast<float>(number));
		}
		return true;
	}

	picojson::array FloatArray(const std::vector<float> &values)
	{
		picojson::array array;
		for (size_t i = 0; i < values.size(); ++i)
			array.push_back(picojson::value(static_cast<double>(values[i])));
		return array;
	}

	bool ParseQuaternion(const picojson::object &object, Eigen::Quaterniond &rotation)
	{
		const picojson::object::const_iterator it = object.find("rotation_quaternion");
		if (it == object.end() || !it->second.is<picojson::array>())
			return false;
		const picojson::array &array = it->second.get<picojson::array>();
		if (array.size() != 4)
			return false;
		double components[4] = { 0.0, 0.0, 0.0, 0.0 };
		for (size_t i = 0; i < 4; ++i)
		{
			if (!array[i].is<double>())
				return false;
			components[i] = array[i].get<double>();
			if (!std::isfinite(components[i]))
				return false;
		}
		const double normSquared =
			components[0] * components[0] + components[1] * components[1] +
			components[2] * components[2] + components[3] * components[3];
		if (normSquared < 1.0e-10 || !std::isfinite(normSquared))
			return false;
		Eigen::Quaterniond parsed(components[0], components[1], components[2], components[3]);
		parsed.coeffs().normalize();
		rotation = parsed;
		return true;
	}

	bool ParseChaperone(const picojson::object &object, CalibrationChaperoneData &chaperone)
	{
		const picojson::object::const_iterator it = object.find("chaperone");
		if (it == object.end() || !it->second.is<picojson::object>())
			return true;

		const picojson::object &source = it->second.get<picojson::object>();
		CalibrationChaperoneData parsed;
		GetBool(source, "auto_apply", parsed.autoApply);

		const picojson::object::const_iterator playSpaceIt = source.find("play_space_size");
		const picojson::object::const_iterator standingIt = source.find("standing_center");
		const picojson::object::const_iterator geometryIt = source.find("geometry");
		if (playSpaceIt == source.end() || standingIt == source.end() || geometryIt == source.end())
			return true;
		if (!ReadFloatArray(playSpaceIt->second, 2, parsed.playSpaceSize))
			return true;
		if (!ReadFloatArray(standingIt->second, 12, parsed.standingCenter))
			return true;
		if (!ReadFloatArray(geometryIt->second, 0, parsed.geometry))
			return true;
		if (!parsed.geometry.empty() && parsed.geometry.size() % 12 == 0)
			parsed.valid = true;
		else
			return true;

		chaperone = parsed;
		return true;
	}

	bool ParseProfileObject(
		const picojson::object &object,
		CalibrationProfileData &profile,
		std::string &error)
	{
		CalibrationProfileData parsed;

		if (!GetString(object, "reference_tracking_system", parsed.referenceTrackingSystem) ||
			!GetString(object, "target_tracking_system", parsed.targetTrackingSystem))
		{
			error = "missing tracking system fields";
			return false;
		}

		double x = 0.0;
		double y = 0.0;
		double z = 0.0;
		if (!GetDouble(object, "x", x) ||
			!GetDouble(object, "y", y) ||
			!GetDouble(object, "z", z))
		{
			error = "missing or invalid translation fields";
			return false;
		}
		parsed.translationCm = Eigen::Vector3d(x, y, z);

		parsed.scale = 1.0;
		double scale = 1.0;
		if (GetDouble(object, "scale", scale) && scale > 0.0)
			parsed.scale = scale;

		double speed = 0.0;
		if (GetDouble(object, "calibration_speed", speed))
			parsed.calibrationSpeed = static_cast<int>(speed);

		parsed.valid = true;
		bool explicitValid = true;
		if (GetBool(object, "valid", explicitValid))
			parsed.valid = explicitValid;

		Eigen::Quaterniond quaternion;
		if (ParseQuaternion(object, quaternion))
		{
			parsed.rotation = quaternion;
		}
		else
		{
			double roll = 0.0;
			double yaw = 0.0;
			double pitch = 0.0;
			if (!GetDouble(object, "roll", roll) ||
				!GetDouble(object, "yaw", yaw) ||
				!GetDouble(object, "pitch", pitch))
			{
				error = "missing or invalid euler fields";
				return false;
			}
			parsed.rotation = QuaternionFromEulerAngles(Eigen::Vector3d(roll, yaw, pitch));
		}

		ParseChaperone(object, parsed.chaperone);
		profile = parsed;
		return true;
	}

	bool ParseSettingsObject(const picojson::object &object, CalibrationProfileSettings &settings)
	{
		bool continuous = settings.continuousCalibration;
		if (GetBool(object, "continuous_calibration", continuous))
			settings.continuousCalibration = continuous;
		std::string serial;
		if (GetString(object, "reference_device_serial", serial))
			settings.referenceDeviceSerial = serial;
		if (GetString(object, "target_device_serial", serial))
			settings.targetDeviceSerial = serial;
		std::string algorithm;
		if (GetString(object, "calibration_algorithm", algorithm))
		{
			settings.calibrationAlgorithm = (algorithm == "time_aligned")
				? CalibrationAlgorithm::TimeAligned
				: CalibrationAlgorithm::Original;
		}
		std::string language;
		if (GetString(object, "language", language))
			settings.language = NormalizeLanguagePreference(language);
		bool rememberLastDevices = settings.rememberLastDevices;
		if (GetBool(object, "remember_last_devices", rememberLastDevices))
			settings.rememberLastDevices = rememberLastDevices;
		std::string value;
		if (GetString(object, "last_reference_tracking_system", value))
			settings.lastReferenceTrackingSystem = value;
		if (GetString(object, "last_reference_device_serial", value))
			settings.lastReferenceDeviceSerial = value;
		if (GetString(object, "last_target_tracking_system", value))
			settings.lastTargetTrackingSystem = value;
		if (GetString(object, "last_target_device_serial", value))
			settings.lastTargetDeviceSerial = value;
		return true;
	}
}

bool SerializeProfiles(
	const CalibrationProfileData &profile,
	const CalibrationProfileSettings &settings,
	std::ostream &out,
	std::string *error)
{
	try
	{
		picojson::array entries;

		if (profile.valid)
		{
			const bool finiteRotation =
				profile.rotation.coeffs().allFinite() && profile.rotation.norm() > 1.0e-9;
			const Eigen::Quaterniond normalized = NormalizeQuaternion(profile.rotation);
			const bool finiteTranslation =
				std::isfinite(profile.translationCm(0)) && std::isfinite(profile.translationCm(1)) &&
				std::isfinite(profile.translationCm(2));
			if (!finiteRotation || !finiteTranslation || !std::isfinite(profile.scale) || profile.scale <= 0.0)
			{
				if (error)
					*error = "profile contains non-finite or invalid values";
				return false;
			}

			picojson::object profileObject;
			SetString(profileObject, "reference_tracking_system", profile.referenceTrackingSystem);
			SetString(profileObject, "target_tracking_system", profile.targetTrackingSystem);

			const Eigen::Vector3d euler = EulerAnglesFromQuaternion(profile.rotation);
			SetNumber(profileObject, "roll", euler(0));
			SetNumber(profileObject, "yaw", euler(1));
			SetNumber(profileObject, "pitch", euler(2));
			SetNumber(profileObject, "x", profile.translationCm(0));
			SetNumber(profileObject, "y", profile.translationCm(1));
			SetNumber(profileObject, "z", profile.translationCm(2));
			SetNumber(profileObject, "scale", profile.scale);
			SetNumber(profileObject, "calibration_speed", static_cast<double>(profile.calibrationSpeed));
			SetBool(profileObject, "valid", true);

			picojson::array quaternionArray;
			quaternionArray.push_back(picojson::value(normalized.w()));
			quaternionArray.push_back(picojson::value(normalized.x()));
			quaternionArray.push_back(picojson::value(normalized.y()));
			quaternionArray.push_back(picojson::value(normalized.z()));
			profileObject["rotation_quaternion"].set<picojson::array>(quaternionArray);

			if (profile.chaperone.valid)
			{
				picojson::object chaperone;
				SetBool(chaperone, "auto_apply", profile.chaperone.autoApply);
				chaperone["play_space_size"].set<picojson::array>(FloatArray(profile.chaperone.playSpaceSize));
				chaperone["standing_center"].set<picojson::array>(FloatArray(profile.chaperone.standingCenter));
				chaperone["geometry"].set<picojson::array>(FloatArray(profile.chaperone.geometry));
				profileObject["chaperone"].set<picojson::object>(chaperone);
			}

			picojson::value profileValue;
			profileValue.set<picojson::object>(profileObject);
			entries.push_back(profileValue);
		}

		picojson::object settingsObject;
		SetString(settingsObject, "type", "settings");
		SetBool(settingsObject, "continuous_calibration", settings.continuousCalibration);
		SetString(settingsObject, "reference_device_serial", settings.referenceDeviceSerial);
		SetString(settingsObject, "target_device_serial", settings.targetDeviceSerial);
		SetString(settingsObject, "calibration_algorithm",
			settings.calibrationAlgorithm == CalibrationAlgorithm::TimeAligned ? "time_aligned" : "original");
		SetString(settingsObject, "language", NormalizeLanguagePreference(settings.language));
		SetBool(settingsObject, "remember_last_devices", settings.rememberLastDevices);
		SetString(settingsObject, "last_reference_tracking_system", settings.lastReferenceTrackingSystem);
		SetString(settingsObject, "last_reference_device_serial", settings.lastReferenceDeviceSerial);
		SetString(settingsObject, "last_target_tracking_system", settings.lastTargetTrackingSystem);
		SetString(settingsObject, "last_target_device_serial", settings.lastTargetDeviceSerial);
		picojson::value settingsValue;
		settingsValue.set<picojson::object>(settingsObject);
		entries.push_back(settingsValue);

		picojson::value root;
		root.set<picojson::array>(entries);
		out << root.serialize(true);
		return true;
	}
	catch (const std::exception &exception)
	{
		if (error)
			*error = exception.what();
		return false;
	}
}

bool DeserializeProfiles(
	std::istream &in,
	CalibrationProfileData &profile,
	CalibrationProfileSettings &settings,
	std::string *error)
{
	profile = CalibrationProfileData();
	settings = CalibrationProfileSettings();

	picojson::value root;
	const std::string parseError = picojson::parse(root, in);
	if (!parseError.empty())
	{
		if (error)
			*error = parseError;
		return false;
	}
	if (!root.is<picojson::array>())
	{
		if (error)
			*error = "profile document is not an array";
		return false;
	}

	const picojson::array &entries = root.get<picojson::array>();
	bool profileFound = false;
	bool profileValid = false;
	std::string profileError;

	for (size_t i = 0; i < entries.size(); ++i)
	{
		if (!entries[i].is<picojson::object>())
			continue;
		const picojson::object &object = entries[i].get<picojson::object>();

		std::string type;
		if (GetString(object, "type", type) && type == "settings")
		{
			ParseSettingsObject(object, settings);
			continue;
		}

		if (profileFound)
			continue;

		CalibrationProfileData parsed;
		if (ParseProfileObject(object, parsed, profileError))
		{
			profileFound = true;
			profileValid = parsed.valid;
			if (profileValid)
				profile = parsed;
		}
	}

	if (!profileFound || !profileValid)
	{
		profile = CalibrationProfileData();
		profile.valid = false;
	}
	if (!profileFound && !profileError.empty() && error)
		*error = profileError;
	return true;
}
