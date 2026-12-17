#pragma once

#include "Calibration.h"

#include <string>

void LoadProfile(CalibrationContext &ctx);
void SaveProfile(CalibrationContext &ctx);
std::string LoadSavedLanguagePreference();
