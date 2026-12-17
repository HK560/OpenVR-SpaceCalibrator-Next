#pragma once

#ifdef SPACECALIBRATORNEXTDRIVER_EXPORTS
#define SPACECALIBRATORNEXTDRIVER_API extern "C" __declspec(dllexport)
#else
#define SPACECALIBRATORNEXTDRIVER_API extern "C" __declspec(dllimport)
#endif
