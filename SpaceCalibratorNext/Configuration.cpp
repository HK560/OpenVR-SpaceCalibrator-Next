#include "stdafx.h"
#include "Configuration.h"
#include "CalibrationProfile.h"
#include "Localization.h"

#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace
{
	CalibrationProfileData MakeProfileData(const CalibrationContext &ctx)
	{
		CalibrationProfileData data;
		data.valid = ctx.validProfile;
		data.referenceTrackingSystem = ctx.referenceTrackingSystem;
		data.targetTrackingSystem = ctx.targetTrackingSystem;
		data.rotation = ctx.calibratedRotationQuaternion;
		data.translationCm = ctx.calibratedTranslation;
		data.scale = ctx.calibratedScale;
		data.calibrationSpeed = static_cast<int>(ctx.calibrationSpeed);

		data.chaperone.valid = ctx.chaperone.valid;
		data.chaperone.autoApply = ctx.chaperone.autoApply;
		data.chaperone.playSpaceSize.resize(2);
		data.chaperone.playSpaceSize[0] = ctx.chaperone.playSpaceSize.v[0];
		data.chaperone.playSpaceSize[1] = ctx.chaperone.playSpaceSize.v[1];
		data.chaperone.standingCenter.resize(12);
		std::memcpy(data.chaperone.standingCenter.data(), ctx.chaperone.standingCenter.m, 12 * sizeof(float));
		if (!ctx.chaperone.geometry.empty())
		{
			const size_t floatCount = ctx.chaperone.geometry.size() * sizeof(vr::HmdQuad_t) / sizeof(float);
			data.chaperone.geometry.resize(floatCount);
			std::memcpy(data.chaperone.geometry.data(), ctx.chaperone.geometry.data(), floatCount * sizeof(float));
		}
		return data;
	}

	CalibrationProfileSettings MakeSettings(const CalibrationContext &ctx)
	{
		CalibrationProfileSettings settings;
		settings.continuousCalibration = ctx.continuousCalibration;
		settings.referenceDeviceSerial = ctx.continuousReferenceSerial;
		settings.targetDeviceSerial = ctx.continuousTargetSerial;
		settings.calibrationAlgorithm = ctx.calibrationAlgorithm;
		settings.language = NormalizeLanguagePreference(ctx.languagePreference);
		settings.rememberLastDevices = ctx.rememberLastDevices;
		settings.lastReferenceTrackingSystem = ctx.lastReferenceTrackingSystem;
		settings.lastReferenceDeviceSerial = ctx.lastReferenceDeviceSerial;
		settings.lastTargetTrackingSystem = ctx.lastTargetTrackingSystem;
		settings.lastTargetDeviceSerial = ctx.lastTargetDeviceSerial;
		return settings;
	}

	void ApplySettings(CalibrationContext &ctx, const CalibrationProfileSettings &settings)
	{
		ctx.continuousCalibration = settings.continuousCalibration;
		ctx.continuousReferenceSerial = settings.referenceDeviceSerial;
		ctx.continuousTargetSerial = settings.targetDeviceSerial;
		ctx.calibrationAlgorithm = settings.calibrationAlgorithm;
		ctx.languagePreference = NormalizeLanguagePreference(settings.language);
		ctx.rememberLastDevices = settings.rememberLastDevices;
		ctx.lastReferenceTrackingSystem = settings.lastReferenceTrackingSystem;
		ctx.lastReferenceDeviceSerial = settings.lastReferenceDeviceSerial;
		ctx.lastTargetTrackingSystem = settings.lastTargetTrackingSystem;
		ctx.lastTargetDeviceSerial = settings.lastTargetDeviceSerial;
		SetLanguagePreference(ctx.languagePreference);
	}

	void ApplyProfile(CalibrationContext &ctx, const CalibrationProfileData &data)
	{
		ctx.referenceTrackingSystem = data.referenceTrackingSystem;
		ctx.targetTrackingSystem = data.targetTrackingSystem;
		SetCalibrationRotation(ctx, data.rotation);
		ctx.calibratedTranslation = data.translationCm;
		ctx.calibratedScale = data.scale >= 0.01 ? data.scale : 1.0;
		const int clampedSpeed = data.calibrationSpeed < 0 ? 0 : (data.calibrationSpeed > 2 ? 2 : data.calibrationSpeed);
		ctx.calibrationSpeed = static_cast<CalibrationContext::Speed>(clampedSpeed);

		if (data.chaperone.valid)
		{
			ctx.chaperone.valid = true;
			ctx.chaperone.autoApply = data.chaperone.autoApply;
			if (data.chaperone.playSpaceSize.size() == 2)
			{
				ctx.chaperone.playSpaceSize.v[0] = data.chaperone.playSpaceSize[0];
				ctx.chaperone.playSpaceSize.v[1] = data.chaperone.playSpaceSize[1];
			}
			if (data.chaperone.standingCenter.size() == 12)
				std::memcpy(ctx.chaperone.standingCenter.m, data.chaperone.standingCenter.data(), 12 * sizeof(float));
			if (!data.chaperone.geometry.empty())
			{
				const size_t quadCount = data.chaperone.geometry.size() / (sizeof(vr::HmdQuad_t) / sizeof(float));
				ctx.chaperone.geometry.resize(quadCount);
				std::memcpy(ctx.chaperone.geometry.data(), data.chaperone.geometry.data(), quadCount * sizeof(vr::HmdQuad_t));
			}
		}
		ctx.validProfile = true;
	}

	void LogRegistryResult(LSTATUS result)
	{
		char *message = nullptr;
		FormatMessageA(
			FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER,
			nullptr, result, LANG_USER_DEFAULT, reinterpret_cast<LPSTR>(&message), 0, nullptr);
		std::cerr << "Opening registry key: " << (message ? message : "") << std::endl;
		if (message)
			LocalFree(message);
	}

	const char *RegistryKey = "Software\\SpaceCalibratorNext";

	std::string ReadRegistryKey()
	{
		DWORD size = 0;
		auto result = RegGetValueA(HKEY_CURRENT_USER_LOCAL_SETTINGS, RegistryKey, "Config", RRF_RT_REG_SZ, 0, 0, &size);
		if (result != ERROR_SUCCESS)
		{
			LogRegistryResult(result);
			return "";
		}

		std::string str;
		str.resize(size);

		result = RegGetValueA(HKEY_CURRENT_USER_LOCAL_SETTINGS, RegistryKey, "Config", RRF_RT_REG_SZ, 0, &str[0], &size);
		if (result != ERROR_SUCCESS)
		{
			LogRegistryResult(result);
			return "";
		}

		str.resize(size > 0 ? size - 1 : 0);
		return str;
	}

	void WriteRegistryKey(const std::string &str)
	{
		HKEY hkey;
		auto result = RegCreateKeyExA(HKEY_CURRENT_USER_LOCAL_SETTINGS, RegistryKey, 0, REG_NONE, 0, KEY_ALL_ACCESS, 0, &hkey, 0);
		if (result != ERROR_SUCCESS)
		{
			LogRegistryResult(result);
			return;
		}

		const DWORD size = static_cast<DWORD>(str.size() + 1);
		result = RegSetValueExA(hkey, "Config", 0, REG_SZ, reinterpret_cast<const BYTE*>(str.c_str()), size);
		if (result != ERROR_SUCCESS)
			LogRegistryResult(result);

		RegCloseKey(hkey);
	}
}

void LoadProfile(CalibrationContext &ctx)
{
	ctx.validProfile = false;

	const std::string str = ReadRegistryKey();
	CalibrationProfileData profile;
	CalibrationProfileSettings settings;
	std::string error;

	if (str.empty())
	{
		std::cout << "Profile is empty" << std::endl;
		ctx.Clear();
		ApplySettings(ctx, CalibrationProfileSettings());
		return;
	}

	std::stringstream stream(str);
	const bool parsed = DeserializeProfiles(stream, profile, settings, &error);

	ctx.Clear();
	ApplySettings(ctx, settings);

	if (!parsed)
	{
		std::cerr << "Error loading profile: " << error << std::endl;
		return;
	}

	if (profile.valid)
	{
		ApplyProfile(ctx, profile);
		std::cout << "Loaded profile" << std::endl;
	}
	else
	{
		std::cout << "Loaded settings without a valid calibration profile" << std::endl;
	}
}

void SaveProfile(CalibrationContext &ctx)
{
	std::cout << "Saving profile to registry" << std::endl;

	const CalibrationProfileData profile = MakeProfileData(ctx);
	const CalibrationProfileSettings settings = MakeSettings(ctx);
	std::stringstream stream;
	std::string error;
	if (!SerializeProfiles(profile, settings, stream, &error))
	{
		std::cerr << "Error serializing profile: " << error << std::endl;
		return;
	}
	WriteRegistryKey(stream.str());
}

std::string LoadSavedLanguagePreference()
{
	const std::string str = ReadRegistryKey();
	if (str.empty())
		return "auto";

	CalibrationProfileData profile;
	CalibrationProfileSettings settings;
	std::stringstream stream(str);
	if (!DeserializeProfiles(stream, profile, settings))
		return "auto";
	return NormalizeLanguagePreference(settings.language);
}
