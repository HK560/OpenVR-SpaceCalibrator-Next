[CmdletBinding()]
param(
    [string]$Configuration = "Release",
    [string]$Version = "",
    [string]$OutputDir = "",
    [string]$NsisPath = "",
    [string]$VCRedistPath = "",
    [switch]$SkipTests,
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $repoRoot "build"
$installerDir = Join-Path $buildDir "installer"
$stageDir = Join-Path $installerDir "stage"

if (-not $OutputDir) {
    $OutputDir = $installerDir
}
if (-not [System.IO.Path]::IsPathRooted($OutputDir)) {
    $OutputDir = Join-Path $repoRoot $OutputDir
}

function Resolve-DisplayVersion([string]$requested) {
    if ($requested) {
        $value = $requested.Trim()
        if ($value.StartsWith("v") -or $value.StartsWith("V")) {
            $value = $value.Substring(1)
        }
        if (-not $value) {
            throw "Version is empty."
        }
        return $value
    }

    $versionHeader = Join-Path $repoRoot "Version.h"
    $match = [regex]::Match((Get-Content -Raw -Encoding UTF8 $versionHeader), 'SPACECAL_VERSION_STRING\s+"([^"]+)"')
    if (-not $match.Success) {
        throw "Unable to read SPACECAL_VERSION_STRING from Version.h."
    }
    $value = $match.Groups[1].Value
    if ($value -notmatch '\.') {
        $value += ".0.0"
    }
    elseif ($value -match '^\d+\.\d+$') {
        $value += ".0"
    }
    return $value
}

function Convert-ToNumericVersion([string]$displayVersion) {
    $parts = @($displayVersion -split '[^0-9]+' | Where-Object { $_ -ne '' } | Select-Object -First 4)
    while ($parts.Count -lt 4) {
        $parts += "0"
    }
    $numbers = @($parts | ForEach-Object { [int]$_ })
    foreach ($number in $numbers) {
        if ($number -gt 65535) {
            throw "Version component '$number' cannot be represented in the installer version resource."
        }
    }
    return ($numbers -join '.')
}

function Find-MSBuild {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) {
        $installationPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
        if ($installationPath) {
            $candidate = Join-Path $installationPath "MSBuild\Current\Bin\MSBuild.exe"
            if (Test-Path $candidate) {
                return $candidate
            }
        }
    }
    $command = Get-Command msbuild.exe -ErrorAction SilentlyContinue
    if ($command) {
        return $command.Source
    }
    throw "Unable to locate MSBuild.exe. Install Visual Studio 2022 (or newer) with the C++ x64 build tools."
}

function Resolve-Makensis([string]$hint) {
    $candidates = @()
    if ($hint) {
        if (Test-Path $hint -PathType Leaf) {
            $candidates += (Resolve-Path $hint).Path
        }
        else {
            $candidates += (Join-Path $hint "makensis.exe")
        }
    }
    $command = Get-Command makensis.exe -ErrorAction SilentlyContinue
    if ($command) {
        $candidates += $command.Source
    }
    $candidates += @(
        (Join-Path ${env:ProgramFiles(x86)} "NSIS\makensis.exe"),
        (Join-Path $env:ProgramFiles "NSIS\makensis.exe")
    )
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path $candidate -PathType Leaf)) {
            return (Resolve-Path $candidate).Path
        }
    }
    throw "Unable to locate makensis.exe (NSIS 3). Install NSIS or pass -NsisPath <path to makensis.exe>."
}

function Resolve-VCRedist([string]$hint) {
    $cacheDir = Join-Path $buildDir "cache"
    New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null
    $cacheFile = Join-Path $cacheDir "vc_redist.x64.exe"

    if ($hint) {
        $resolvedHint = (Resolve-Path $hint).Path
        Copy-Item -Force $resolvedHint $cacheFile
    }
    if (-not (Test-Path $cacheFile) -or (Get-Item $cacheFile).Length -lt 5MB) {
        $downloadUrl = "https://aka.ms/vs/17/release/vc_redist.x64.exe"
        Write-Host "Downloading Microsoft Visual C++ Redistributable from $downloadUrl ..."
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        $tempFile = "$cacheFile.download"
        Invoke-WebRequest -Uri $downloadUrl -OutFile $tempFile -UseBasicParsing
        Move-Item -Force $tempFile $cacheFile
    }

    $signature = Get-AuthenticodeSignature $cacheFile
    if ($signature.Status -ne "Valid" -or -not $signature.SignerCertificate -or $signature.SignerCertificate.Subject -notmatch "Microsoft Corporation") {
        throw "The bundled vc_redist.x64.exe does not have a valid Microsoft Authenticode signature (status: $($signature.Status))."
    }
    return $cacheFile
}

$displayVersion = Resolve-DisplayVersion $Version
$numericVersion = Convert-ToNumericVersion $displayVersion
$installerPath = Join-Path $OutputDir "OpenVR-SpaceCalibrator-Setup-$displayVersion.exe"

Write-Host "Building OpenVR Space Calibrator installer $displayVersion ($numericVersion)"

if (-not $SkipTests) {
    Write-Host "Running unit and simulated integration tests..."
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File (Join-Path $repoRoot "tests\run_tests.ps1")
    if ($LASTEXITCODE -ne 0) {
        throw "Test run failed with exit code $LASTEXITCODE."
    }
}

if (-not $SkipBuild) {
    $msbuild = Find-MSBuild
    $commonArgs = @("/t:Rebuild", "/p:Configuration=$Configuration", "/p:Platform=x64", "/m", "/v:minimal")

    Write-Host "Building OpenVR-SpaceCalibrator ($Configuration|x64)..."
    & $msbuild (Join-Path $repoRoot "OpenVR-SpaceCalibrator\OpenVR-SpaceCalibrator.vcxproj") @commonArgs
    if ($LASTEXITCODE -ne 0) {
        throw "Application build failed with exit code $LASTEXITCODE."
    }

    Write-Host "Building OpenVR-SpaceCalibratorDriver ($Configuration|x64)..."
    & $msbuild (Join-Path $repoRoot "OpenVR-SpaceCalibratorDriver\OpenVR-SpaceCalibratorDriver.vcxproj") @commonArgs
    if ($LASTEXITCODE -ne 0) {
        throw "Driver build failed with exit code $LASTEXITCODE."
    }
}

$appExe = Join-Path $repoRoot "OpenVR-SpaceCalibrator\x64\$Configuration\OpenVR-SpaceCalibrator.exe"
$driverDll = Join-Path $repoRoot "OpenVR-SpaceCalibratorDriver\x64\$Configuration\driver_01spacecalibrator.dll"
if (-not (Test-Path $appExe)) {
    throw "Application build output was not found: $appExe"
}
if (-not (Test-Path $driverDll)) {
    throw "Driver build output was not found: $driverDll"
}

$makensis = Resolve-Makensis $NsisPath
$vcRedist = Resolve-VCRedist $VCRedistPath

# 重新生成干净的打包暂存目录，避免把上一次构建的残留文件打进安装包。
if (Test-Path $stageDir) {
    Remove-Item -Recurse -Force $stageDir
}
New-Item -ItemType Directory -Force -Path `
    (Join-Path $stageDir "app"), `
    (Join-Path $stageDir "driver\resources\settings"), `
    (Join-Path $stageDir "driver\bin\win64") | Out-Null

Copy-Item -Force $appExe (Join-Path $stageDir "app\OpenVR-SpaceCalibrator.exe")
Copy-Item -Force (Join-Path $repoRoot "lib\openvr\lib\win64\openvr_api.dll") (Join-Path $stageDir "app\openvr_api.dll")
Copy-Item -Force (Join-Path $repoRoot "OpenVR-SpaceCalibrator\manifest.vrmanifest") (Join-Path $stageDir "app\manifest.vrmanifest")
Copy-Item -Force (Join-Path $repoRoot "OpenVR-SpaceCalibrator\icon.png") (Join-Path $stageDir "app\icon.png")
Copy-Item -Force (Join-Path $repoRoot "LICENSE") (Join-Path $stageDir "app\LICENSE")

$driverSource = Join-Path $repoRoot "OpenVR-SpaceCalibratorDriver\01spacecalibrator"
Copy-Item -Force (Join-Path $driverSource "driver.vrdrivermanifest") (Join-Path $stageDir "driver\driver.vrdrivermanifest")
Copy-Item -Force (Join-Path $driverSource "resources\driver.vrresources") (Join-Path $stageDir "driver\resources\driver.vrresources")
Copy-Item -Force (Join-Path $driverSource "resources\settings\default.vrsettings") (Join-Path $stageDir "driver\resources\settings\default.vrsettings")
Copy-Item -Force $driverDll (Join-Path $stageDir "driver\bin\win64\driver_01spacecalibrator.dll")
Copy-Item -Force $vcRedist (Join-Path $stageDir "vc_redist.x64.exe")

New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
if (Test-Path $installerPath) {
    Remove-Item -Force $installerPath
}

$iconFile = Join-Path $repoRoot "OpenVR-SpaceCalibrator\OpenVR-SpaceCalibrator.ico"
$licenseFile = Join-Path $repoRoot "LICENSE"
$scriptFile = Join-Path $repoRoot "install\installer.nsi"

Write-Host "Compiling installer with NSIS: $makensis"
& $makensis /V2 `
    "/DSTAGE_DIR=$stageDir" `
    "/DOUT_FILE=$installerPath" `
    "/DAPP_VERSION=$displayVersion" `
    "/DAPP_VERSION_NUMERIC=$numericVersion" `
    "/DICON_FILE=$iconFile" `
    "/DLICENSE_FILE=$licenseFile" `
    $scriptFile
if ($LASTEXITCODE -ne 0) {
    throw "NSIS compilation failed with exit code $LASTEXITCODE."
}
if (-not (Test-Path $installerPath)) {
    throw "Installer was not produced: $installerPath"
}

$hash = (Get-FileHash -Algorithm SHA256 $installerPath).Hash.ToLowerInvariant()
$hashFile = "$installerPath.sha256"
$installerName = Split-Path -Leaf $installerPath
[System.IO.File]::WriteAllText($hashFile, "$hash  $installerName`n", (New-Object System.Text.UTF8Encoding($false)))

$sizeMB = [math]::Round((Get-Item $installerPath).Length / 1MB, 2)
Write-Host "Installer: $installerPath ($sizeMB MB)"
Write-Host "SHA256:    $hash"
Write-Host "Checksum:  $hashFile"
