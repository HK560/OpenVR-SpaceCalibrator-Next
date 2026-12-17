Param()

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
Set-Location $repoRoot

$vcvars = $null
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
if (Test-Path $vswhere) {
    $installPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
    if ($installPath) {
        $candidate = Join-Path $installPath "VC\Auxiliary\Build\vcvarsall.bat"
        if (Test-Path $candidate) { $vcvars = $candidate }
    }
}
if (-not $vcvars) {
    $candidates = @(
        "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvarsall.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat",
        "E:\VisualStudio2026\VC\Auxiliary\Build\vcvarsall.bat"
    )
    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) { $vcvars = $candidate; break }
    }
}
if (-not $vcvars) {
    throw "Unable to locate vcvarsall.bat. Install Visual Studio C++ build tools first."
}

$buildDir = Join-Path $PSScriptRoot "build"
if (-not (Test-Path $buildDir)) {
    New-Item -ItemType Directory -Path $buildDir | Out-Null
}

function Build-And-Run([string]$name, [string[]]$sources) {
    $sourceArgs = ($sources | ForEach-Object { "`"$_`"" }) -join " "
    $exePath = Join-Path $buildDir $name
    $objDir = Join-Path $buildDir ($name + "_obj")
    if (-not (Test-Path $objDir)) { New-Item -ItemType Directory -Path $objDir | Out-Null }
    $clCommand = "`"$vcvars`" x64 >nul && cl /nologo /std:c++14 /EHsc /utf-8 /W3 /O2 /MT /Ilib /Ilib\Eigen /ISpaceCalibratorNext /Fo:`"$objDir\\`" /Fe:`"$exePath`" $sourceArgs"
    Write-Host "Compiling $name..."
    & cmd.exe /c $clCommand
    if ($LASTEXITCODE -ne 0) {
        throw "Compilation failed for $name with exit code $LASTEXITCODE"
    }
    Write-Host "Running $name..."
    & $exePath
    if ($LASTEXITCODE -ne 0) {
        throw "Tests failed for $name with exit code $LASTEXITCODE"
    }
}

$mathSources = @(
    "SpaceCalibratorNext\CalibrationMath.cpp",
    "SpaceCalibratorNext\TemporalAlignment.cpp",
    "tests\calibration_math_tests.cpp"
)
Build-And-Run "calibration_math_tests.exe" $mathSources

if (Test-Path "SpaceCalibratorNext\Localization.cpp") {
    $localizationSources = @(
        "SpaceCalibratorNext\Localization.cpp",
        "tests\localization_tests.cpp"
    )
    Build-And-Run "localization_tests.exe" $localizationSources
}

if (Test-Path "SpaceCalibratorNext\CalibrationProfile.cpp") {
    $featureSources = @(
        "SpaceCalibratorNext\CalibrationMath.cpp",
        "SpaceCalibratorNext\TemporalAlignment.cpp",
        "SpaceCalibratorNext\Localization.cpp",
        "SpaceCalibratorNext\CalibrationProfile.cpp",
        "SpaceCalibratorNext\CalibrationSession.cpp",
        "SpaceCalibratorNext\ContinuousCalibration.cpp",
        "tests\profile_session_tests.cpp"
    )
    Build-And-Run "calibration_feature_tests.exe" $featureSources
}

if (Test-Path "SpaceCalibratorNext\CalibrationController.cpp") {
    $integrationSources = @(
        "SpaceCalibratorNext\CalibrationMath.cpp",
        "SpaceCalibratorNext\TemporalAlignment.cpp",
        "SpaceCalibratorNext\Localization.cpp",
        "SpaceCalibratorNext\CalibrationProfile.cpp",
        "SpaceCalibratorNext\CalibrationSession.cpp",
        "SpaceCalibratorNext\ContinuousCalibration.cpp",
        "SpaceCalibratorNext\CalibrationController.cpp",
        "tests\calibration_integration_tests.cpp"
    )
    Build-And-Run "calibration_integration_tests.exe" $integrationSources
}

if (Test-Path "SpaceCalibratorNext\DeviceSelection.cpp") {
    $selectionSources = @(
        "SpaceCalibratorNext\DeviceSelection.cpp",
        "tests\device_selection_tests.cpp"
    )
    Build-And-Run "device_selection_tests.exe" $selectionSources
}

Write-Host "All tests passed."
