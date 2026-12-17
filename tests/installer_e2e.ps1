[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [string]$InstallerPath,
    [string]$TestRoot = ""
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
if (-not [System.IO.Path]::IsPathRooted($InstallerPath)) {
    $InstallerPath = Join-Path $repoRoot $InstallerPath
}
$InstallerPath = (Resolve-Path $InstallerPath).Path
if (-not $TestRoot) {
    $TestRoot = Join-Path $env:TEMP "spacecal-installer-e2e"
}
$TestRoot = [System.IO.Path]::GetFullPath($TestRoot)
$StageDir = Join-Path $repoRoot "build\installer\stage"

$script:Passed = 0
$script:Failed = 0

function Assert-True {
    param([bool]$Condition, [string]$Message)
    if ($Condition) {
        $script:Passed++
        Write-Host "  [PASS] $Message"
    }
    else {
        $script:Failed++
        Write-Host "  [FAIL] $Message" -ForegroundColor Red
    }
}

function Assert-Equal {
    param($Actual, $Expected, [string]$Message)
    if ($Actual -eq $Expected) {
        $script:Passed++
        Write-Host "  [PASS] $Message"
    }
    else {
        $script:Failed++
        Write-Host "  [FAIL] $Message (expected '$Expected', got '$Actual')" -ForegroundColor Red
    }
}

function Test-IsAdmin {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

# Run a command through a small .cmd wrapper. The wrapper records the exit code
# to a file and is elevated with RunAs when the current process is not elevated.
function Invoke-ElevatedCommand {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string]$Arguments = "",
        [int]$TimeoutSeconds = 240
    )

    $id = [guid]::NewGuid().ToString("N")
    $cmdFile = Join-Path $env:TEMP "spacecal_e2e_$id.cmd"
    $exitFile = Join-Path $env:TEMP "spacecal_e2e_$id.exit"
    $logFile = Join-Path $env:TEMP "spacecal_e2e_$id.log"

    $commandLine = '"' + $FilePath + '"'
    if ($Arguments) {
        $commandLine += " " + $Arguments
    }
    $content = "@echo off`r`n$commandLine > `"$logFile`" 2>&1`r`n> `"$exitFile`" echo %ERRORLEVEL%`r`n"
    [System.IO.File]::WriteAllText($cmdFile, $content, [System.Text.Encoding]::ASCII)

    $startParams = @{
        FilePath = $cmdFile
        PassThru = $true
        WindowStyle = "Hidden"
    }
    if (-not (Test-IsAdmin)) {
        $startParams.Verb = "RunAs"
    }

    try {
        $process = Start-Process @startParams
        if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
            if (Test-IsAdmin) {
                Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
            }
            else {
                $killCmd = Join-Path $env:TEMP "spacecal_e2e_kill_$id.cmd"
                [System.IO.File]::WriteAllText($killCmd, "@echo off`r`ntaskkill /F /T /PID $($process.Id) >nul 2>&1`r`n", [System.Text.Encoding]::ASCII)
                Start-Process -FilePath $killCmd -Verb RunAs -Wait -WindowStyle Hidden -ErrorAction SilentlyContinue
                Remove-Item -Force $killCmd -ErrorAction SilentlyContinue
            }
            throw "Timed out after $TimeoutSeconds seconds running: $FilePath $Arguments"
        }

        $exitText = ""
        if (Test-Path $exitFile) {
            $exitText = (Get-Content -Raw $exitFile).Trim()
        }
        $logText = ""
        if (Test-Path $logFile) {
            $logText = Get-Content -Raw $logFile
        }
        if ($exitText -notmatch '^-?\d+$') {
            throw "No exit code was recorded for: $FilePath $Arguments`n$logText"
        }
        return [pscustomobject]@{
            ExitCode = [int]$exitText
            Output = $logText
        }
    }
    finally {
        Remove-Item -Force $cmdFile, $exitFile, $logFile -ErrorAction SilentlyContinue
    }
}

function Wait-ForCondition {
    param([scriptblock]$Condition, [int]$TimeoutSeconds = 20)
    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        if (& $Condition) {
            return $true
        }
        Start-Sleep -Milliseconds 200
    }
    return $false
}

function New-MockSteamVR {
    param([Parameter(Mandatory = $true)][string]$Path)
    New-Item -ItemType Directory -Force -Path (Join-Path $Path "bin\win64"), (Join-Path $Path "drivers") | Out-Null
    Set-Content -Path (Join-Path $Path "bin\win64\vrserver.exe") -Value "mock vrserver" -Encoding ASCII
    Set-Content -Path (Join-Path $Path "bin\win64\vrpathreg.exe") -Value "mock vrpathreg" -Encoding ASCII
    return $Path
}

function Get-RegistryDefaultValue {
    param([string]$Path)
    $item = Get-ItemProperty -Path $Path -ErrorAction SilentlyContinue
    if (-not $item) {
        return $null
    }
    return $item.'(default)'
}

function Remove-TestRegistry {
    $isAdmin = Test-IsAdmin
    $keys = @(
        "HKLM\SOFTWARE\OpenVR-SpaceCalibrator",
        "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\OpenVRSpaceCalibrator"
    )
    foreach ($key in $keys) {
        if ($isAdmin) {
            Remove-Item -Path ("Registry::" + $key) -Recurse -Force -ErrorAction SilentlyContinue
        }
        else {
            Invoke-ElevatedCommand "C:\Windows\System32\reg.exe" "delete `"$key`" /f" | Out-Null
        }
    }
}

function Get-ShortcutPaths {
    return @{
        StartMenu = Join-Path ([Environment]::GetFolderPath("CommonPrograms")) "OpenVR Space Calibrator.lnk"
        Desktop = Join-Path ([Environment]::GetFolderPath("CommonDesktopDirectory")) "OpenVR Space Calibrator.lnk"
    }
}

function Test-InstalledFileSet {
    param([string]$InstallDir, [string]$SteamVRDir, [string]$Label)
    $appFiles = @("OpenVR-SpaceCalibrator.exe", "openvr_api.dll", "manifest.vrmanifest", "icon.png", "LICENSE", "Uninstall.exe")
    foreach ($file in $appFiles) {
        $path = Join-Path $InstallDir $file
        Assert-True (Test-Path $path -PathType Leaf) "$Label app file exists: $file"
    }
    $driverFiles = @(
        "driver.vrdrivermanifest",
        "resources\driver.vrresources",
        "resources\settings\default.vrsettings",
        "bin\win64\driver_01spacecalibrator.dll"
    )
    foreach ($file in $driverFiles) {
        $path = Join-Path (Join-Path $SteamVRDir "drivers\01spacecalibrator") $file
        Assert-True (Test-Path $path -PathType Leaf) "$Label driver file exists: $file"
    }

    $builtExe = Join-Path $StageDir "app\OpenVR-SpaceCalibrator.exe"
    $builtDll = Join-Path $StageDir "driver\bin\win64\driver_01spacecalibrator.dll"
    if (Test-Path $builtExe) {
        $installedExe = Join-Path $InstallDir "OpenVR-SpaceCalibrator.exe"
        Assert-True (Test-Path $installedExe -PathType Leaf) "$Label installed exe exists for hash comparison"
        if (Test-Path $installedExe -PathType Leaf) {
            Assert-Equal (Get-FileHash $installedExe).Hash (Get-FileHash $builtExe).Hash "$Label installed exe matches build output"
        }
    }
    if (Test-Path $builtDll) {
        $installedDll = Join-Path $SteamVRDir "drivers\01spacecalibrator\bin\win64\driver_01spacecalibrator.dll"
        Assert-True (Test-Path $installedDll -PathType Leaf) "$Label installed driver exists for hash comparison"
        if (Test-Path $installedDll -PathType Leaf) {
            Assert-Equal (Get-FileHash $installedDll).Hash (Get-FileHash $builtDll).Hash "$Label installed driver matches build output"
        }
    }
}

$installerHash = (Get-FileHash $InstallerPath).Hash
Write-Host "Installer E2E test"
Write-Host "  Installer: $InstallerPath"
Write-Host "  SHA256:    $installerHash"
Write-Host "  Test root: $TestRoot"
Write-Host "  Elevated:  $(Test-IsAdmin)"

# Never touch a real existing installation outside the test root.
$existingMain = Get-RegistryDefaultValue "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator\Main"
if ($existingMain -and -not ($existingMain.StartsWith($TestRoot, [System.StringComparison]::OrdinalIgnoreCase))) {
    throw "A real OpenVR Space Calibrator installation was found at '$existingMain'. Uninstall it before running the installer E2E test."
}

# Save the user's Steam registry values so the auto-detection test can restore them.
$steamRegPath = "HKCU:\Software\Valve\Steam"
$hadSteamKey = Test-Path $steamRegPath
$hadSteamPath = $false
$originalSteamPath = $null
$originalSteamPathKind = "String"
if ($hadSteamKey) {
    $steamKey = Get-Item $steamRegPath
    if ($steamKey.GetValueNames() -contains "SteamPath") {
        $hadSteamPath = $true
        $originalSteamPath = $steamKey.GetValue("SteamPath", $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        $originalSteamPathKind = $steamKey.GetValueKind("SteamPath").ToString()
    }
}

# Back up openvrpaths.vrpath as well; it is restored after the test.
$openVrDir = Join-Path $env:LOCALAPPDATA "openvr"
$openVrPathsFile = Join-Path $openVrDir "openvrpaths.vrpath"
$backupOpenVrPaths = $null
$hadOpenVrPaths = Test-Path $openVrPathsFile
if ($hadOpenVrPaths) {
    $backupOpenVrPaths = [System.IO.File]::ReadAllBytes($openVrPathsFile)
}

# The installer's OpenVR helper calls use the machine's active openvrpaths.vrpath.
# Hide it during the test so helpers cannot start a real SteamVR runtime.
if ($hadOpenVrPaths) {
    Remove-Item -Force $openVrPathsFile -ErrorAction SilentlyContinue
}

try {
    # Clean leftovers from a previously interrupted test run inside the test root.
    if ($existingMain -and (Test-Path (Join-Path $existingMain "Uninstall.exe"))) {
        Invoke-ElevatedCommand (Join-Path $existingMain "Uninstall.exe") "/S" | Out-Null
        Wait-ForCondition { -not (Test-Path "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator") } | Out-Null
    }
    Remove-TestRegistry
    if (Test-Path $TestRoot) {
        Remove-Item -Recurse -Force $TestRoot -ErrorAction SilentlyContinue
    }
    New-Item -ItemType Directory -Force -Path $TestRoot | Out-Null

    # ---------------------------------------------------------------
    Write-Host "`nTest 1: silent install with explicit SteamVR path (zh-CN, custom options)"
    # ---------------------------------------------------------------
    $vr1 = New-MockSteamVR (Join-Path $TestRoot "SteamVR Mock 1")
    $inst1 = Join-Path $TestRoot "Install Dir 1"
    $result = Invoke-ElevatedCommand $InstallerPath "/S /STEAMVR=`"$vr1`" /NODESKTOP /LANG=2052 /D=$inst1"
    Assert-Equal $result.ExitCode 0 "installer exits 0"
    if ($result.ExitCode -ne 0) { Write-Host $result.Output }

    Test-InstalledFileSet $inst1 $vr1 "explicit install"
    $mainKey = Get-ItemProperty "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator\Main" -ErrorAction SilentlyContinue
    $driverKey = Get-RegistryDefaultValue "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator\Driver"
    $appKey = Get-ItemProperty "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator" -ErrorAction SilentlyContinue
    $uninstallKey = Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\OpenVRSpaceCalibrator" -ErrorAction SilentlyContinue
    Assert-Equal $mainKey.'(default)' $inst1 "Main registry points to custom install dir"
    Assert-Equal $driverKey $vr1 "Driver registry points to explicit SteamVR dir"
    Assert-Equal $appKey.Language 2052 "language 2052 (Simplified Chinese) is recorded"
    Assert-True ($mainKey.Version -match '^\d+\.\d+') "Main registry version is populated ($($mainKey.Version))"
    Assert-Equal $uninstallKey.DisplayName "OpenVR Space Calibrator" "uninstall entry DisplayName"
    Assert-Equal $uninstallKey.InstallLocation $inst1 "uninstall entry InstallLocation"
    Assert-True ($uninstallKey.UninstallString -like "*$inst1\Uninstall.exe*") "uninstall entry UninstallString"
    Assert-True ($uninstallKey.QuietUninstallString -like "*/S*") "uninstall entry QuietUninstallString"

    $shortcuts = Get-ShortcutPaths
    Assert-True (Test-Path $shortcuts.StartMenu -PathType Leaf) "Start menu shortcut created"
    Assert-True (-not (Test-Path $shortcuts.Desktop)) "/NODESKTOP skips desktop shortcut"

    # ---------------------------------------------------------------
    Write-Host "`nTest 2: silent uninstall"
    # ---------------------------------------------------------------
    $result = Invoke-ElevatedCommand (Join-Path $inst1 "Uninstall.exe") "/S"
    Assert-Equal $result.ExitCode 0 "uninstaller exits 0"
    Assert-True (Wait-ForCondition { -not (Test-Path "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator") -and -not (Test-Path $inst1) }) "uninstall finished (registry and install directory removed)"
    Assert-True (-not (Test-Path "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\OpenVRSpaceCalibrator")) "uninstall registry key removed"
    Assert-True (-not (Test-Path $inst1)) "install directory removed"
    Assert-True (-not (Test-Path (Join-Path $vr1 "drivers\01spacecalibrator"))) "driver folder removed from SteamVR"
    Assert-True (Test-Path (Join-Path $vr1 "drivers") -PathType Container) "SteamVR drivers folder itself is preserved"
    Assert-True (-not (Test-Path $shortcuts.StartMenu)) "Start menu shortcut removed"
    Assert-True (-not (Test-Path $shortcuts.Desktop)) "Desktop shortcut absent"

    # ---------------------------------------------------------------
    Write-Host "`nTest 3: auto-detect SteamVR via registry + libraryfolders.vdf (en-US, default options)"
    # ---------------------------------------------------------------
    $steamRoot = Join-Path $TestRoot "Steam Root"
    $steamLib = Join-Path $TestRoot "Steam Library"
    $vr3 = New-MockSteamVR (Join-Path $steamLib "steamapps\common\SteamVR")
    $vrInRoot = New-MockSteamVR (Join-Path $steamRoot "steamapps\common\SteamVR")
    New-Item -ItemType Directory -Force -Path (Join-Path $steamRoot "steamapps") | Out-Null
    $steamRootEscaped = $steamRoot.Replace("\", "\\")
    $steamLibEscaped = $steamLib.Replace("\", "\\")
    $vdf = @"
"libraryfolders"
{
    "0"
    {
        "path"        "$steamRootEscaped"
        "label"        ""
    }
    "1"
    {
        "path"        "$steamLibEscaped"
    }
}
"@
    [System.IO.File]::WriteAllText((Join-Path $steamRoot "steamapps\libraryfolders.vdf"), $vdf, [System.Text.Encoding]::ASCII)

    Remove-Item $vrInRoot -Recurse -Force
    New-Item -ItemType Directory -Force -Path $steamRegPath | Out-Null
    # Steam commonly stores forward slashes in SteamPath; verify normalization too.
    Set-ItemProperty -Path $steamRegPath -Name SteamPath -Value $steamRoot.Replace("\", "/")

    $inst3 = Join-Path $TestRoot "Install Dir 3"
    $result = Invoke-ElevatedCommand $InstallerPath "/S /LANG=1033 /D=$inst3"
    Assert-Equal $result.ExitCode 0 "installer exits 0 with auto-detected SteamVR"
    if ($result.ExitCode -ne 0) { Write-Host $result.Output }
    Assert-Equal (Get-RegistryDefaultValue "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator\Driver") $vr3 "SteamVR detected through SteamPath + libraryfolders.vdf"
    Assert-Equal (Get-RegistryDefaultValue "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator\Main") $inst3 "Main registry points to install dir"
    Assert-Equal (Get-ItemProperty "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator").Language 1033 "language 1033 (English) is recorded"
    Test-InstalledFileSet $inst3 $vr3 "auto-detected install"

    $shortcuts = Get-ShortcutPaths
    Assert-True (Test-Path $shortcuts.Desktop -PathType Leaf) "desktop shortcut created by default"
    Assert-True (Test-Path $shortcuts.StartMenu -PathType Leaf) "Start menu shortcut created"

    Write-Host "`nTest 4: reinstall without /D keeps custom install dir and applies changed options"
    $result = Invoke-ElevatedCommand $InstallerPath "/S /STEAMVR=`"$vr3`" /NODESKTOP /NOMANIFEST /NOMULTIDRIVERS /LANG=1033"
    Assert-Equal $result.ExitCode 0 "upgrade installer exits 0"
    if ($result.ExitCode -ne 0) { Write-Host $result.Output }
    Assert-Equal (Get-RegistryDefaultValue "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator\Main") $inst3 "upgrade keeps previous custom install dir"
    Assert-True (-not (Test-Path $shortcuts.Desktop)) "/NODESKTOP removes desktop shortcut on upgrade"
    Test-InstalledFileSet $inst3 $vr3 "upgraded install"

    $result = Invoke-ElevatedCommand (Join-Path $inst3 "Uninstall.exe") "/S"
    Assert-Equal $result.ExitCode 0 "uninstaller exits 0 after auto-detected install"
    Assert-True (Wait-ForCondition { -not (Test-Path "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator") -and -not (Test-Path $inst3) }) "uninstall finished"
    Assert-True (Test-Path $vr3) "detected SteamVR mock is still present"
    Assert-True (-not (Test-Path (Join-Path $vr3 "drivers\01spacecalibrator"))) "driver folder removed from auto-detected SteamVR"
    Assert-True (-not (Test-Path $inst3)) "install directory removed"
    Assert-True (-not (Test-Path $shortcuts.StartMenu)) "Start menu shortcut removed"

    # ---------------------------------------------------------------
    Write-Host "`nTest 5: legacy libraryfolders.vdf format and openvrpaths fallback"
    # ---------------------------------------------------------------
    $steamLegacyLib = Join-Path $TestRoot "Steam Legacy Library"
    $vrLegacy = New-MockSteamVR (Join-Path $steamLegacyLib "steamapps\common\SteamVR")
    $oldVdf = @"
"LibraryFolders"
{
    "TimeNextStatsReport"    "0"
    "ContentStatsID"         "-1"
    "1"                      "$($steamLegacyLib.Replace('\', '\\'))"
}
"@
    [System.IO.File]::WriteAllText((Join-Path $steamRoot "steamapps\libraryfolders.vdf"), $oldVdf, [System.Text.Encoding]::ASCII)
    $inst5 = Join-Path $TestRoot "Install Dir 5"
    $result = Invoke-ElevatedCommand $InstallerPath "/S /LANG=1033 /NODESKTOP /D=$inst5"
    Assert-Equal $result.ExitCode 0 "installer exits 0 with legacy VDF"
    if ($result.ExitCode -ne 0) { Write-Host $result.Output }
    Assert-Equal (Get-RegistryDefaultValue "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator\Driver") $vrLegacy "SteamVR detected through legacy libraryfolders.vdf"
    Test-InstalledFileSet $inst5 $vrLegacy "legacy VDF install"
    $result = Invoke-ElevatedCommand (Join-Path $inst5 "Uninstall.exe") "/S"
    Assert-Equal $result.ExitCode 0 "uninstaller exits 0 for legacy VDF install"
    Assert-True (Wait-ForCondition { -not (Test-Path "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator") -and -not (Test-Path $inst5) }) "uninstall finished"
    Assert-True (-not (Test-Path (Join-Path $vrLegacy "drivers\01spacecalibrator"))) "legacy VDF driver folder removed"

    # openvrpaths fallback: remove SteamPath and put the runtime path in openvrpaths.vrpath.
    Remove-ItemProperty -Path $steamRegPath -Name SteamPath -ErrorAction SilentlyContinue
    $vrOpenVr = New-MockSteamVR (Join-Path $TestRoot "OpenVR Paths Runtime\SteamVR")
    New-Item -ItemType Directory -Force -Path $openVrDir | Out-Null
    $openVrJson = @"
{
    "config": [
        "C:\\Program Files (x86)\\Steam\\config"
    ],
    "runtime": [
        "$($vrOpenVr.Replace('\', '\\'))"
    ],
    "version": 1
}
"@
    [System.IO.File]::WriteAllText($openVrPathsFile, $openVrJson, [System.Text.Encoding]::UTF8)
    $inst6 = Join-Path $TestRoot "Install Dir 6"
    $result = Invoke-ElevatedCommand $InstallerPath "/S /LANG=1033 /NODESKTOP /D=$inst6"
    Assert-Equal $result.ExitCode 0 "installer exits 0 with openvrpaths.vrpath"
    if ($result.ExitCode -ne 0) { Write-Host $result.Output }
    Assert-Equal (Get-RegistryDefaultValue "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator\Driver") $vrOpenVr "SteamVR detected through openvrpaths.vrpath"
    $result = Invoke-ElevatedCommand (Join-Path $inst6 "Uninstall.exe") "/S"
    Assert-Equal $result.ExitCode 0 "uninstaller exits 0 for openvrpaths install"
    Assert-True (Wait-ForCondition { -not (Test-Path "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator") -and -not (Test-Path $inst6) }) "uninstall finished"
    Assert-True (-not (Test-Path (Join-Path $vrOpenVr "drivers\01spacecalibrator"))) "openvrpaths driver folder removed"

    # ---------------------------------------------------------------
    Write-Host "`nTest 6: invalid SteamVR path fails silently with exit code 2"
    # ---------------------------------------------------------------
    $instInvalid = Join-Path $TestRoot "Invalid Install"
    $badVr = Join-Path $TestRoot "Not SteamVR"
    New-Item -ItemType Directory -Force -Path $badVr | Out-Null
    $result = Invoke-ElevatedCommand $InstallerPath "/S /STEAMVR=`"$badVr`" /D=$instInvalid"
    Assert-Equal $result.ExitCode 2 "invalid /STEAMVR path exits with code 2"
    Assert-True (-not (Test-Path $instInvalid)) "nothing installed on invalid path"
    Assert-True (-not (Test-Path "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator")) "no registry written on invalid path"

    # ---------------------------------------------------------------
    Write-Host "`nTest 7: running vrserver.exe blocks install with exit code 3"
    # ---------------------------------------------------------------
    $fakeVrServer = Join-Path $TestRoot "vrserver.exe"
    Copy-Item "C:\Windows\System32\ping.exe" $fakeVrServer
    $fakeProcess = Start-Process -FilePath $fakeVrServer -ArgumentList "-n", "120", "127.0.0.1" -WindowStyle Hidden -PassThru
    try {
        Start-Sleep -Milliseconds 700
        $vr3Path = $vr3
        # Recreate a valid mock runtime for this check.
        New-MockSteamVR (Join-Path $TestRoot "SteamVR Running Test") | Out-Null
        $result = Invoke-ElevatedCommand $InstallerPath "/S /STEAMVR=`"$(Join-Path $TestRoot 'SteamVR Running Test')`" /D=$instInvalid"
        Assert-Equal $result.ExitCode 3 "running vrserver.exe causes exit code 3"
        Assert-True (-not (Test-Path $instInvalid)) "no files installed while SteamVR is running"
    }
    finally {
        Stop-Process -Id $fakeProcess.Id -Force -ErrorAction SilentlyContinue
    }
}
finally {
    Write-Host "`nCleaning up test environment..."
    $mainValue = Get-RegistryDefaultValue "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator\Main"
    if ($mainValue -and $mainValue.StartsWith($TestRoot, [System.StringComparison]::OrdinalIgnoreCase)) {
        $uninstaller = Join-Path $mainValue "Uninstall.exe"
        if (Test-Path $uninstaller) {
            try { Invoke-ElevatedCommand $uninstaller "/S" | Out-Null } catch { }
            Wait-ForCondition { -not (Test-Path "HKLM:\SOFTWARE\OpenVR-SpaceCalibrator") } | Out-Null
        }
    }
    Remove-TestRegistry
    foreach ($linkPath in (Get-ShortcutPaths).Values) {
        if (Test-Path $linkPath) {
            try { Remove-Item -Force $linkPath -ErrorAction SilentlyContinue } catch { }
        }
    }

    # Restore HKCU SteamPath.
    if ($hadSteamKey) {
        if ($hadSteamPath) {
            if (-not (Test-Path $steamRegPath)) { New-Item -Force -Path $steamRegPath | Out-Null }
            if ($originalSteamPathKind -eq "ExpandString") {
                New-ItemProperty -Path $steamRegPath -Name SteamPath -Value $originalSteamPath -PropertyType ExpandString -Force | Out-Null
            }
            else {
                New-ItemProperty -Path $steamRegPath -Name SteamPath -Value $originalSteamPath -PropertyType String -Force | Out-Null
            }
        }
        else {
            Remove-ItemProperty -Path $steamRegPath -Name SteamPath -ErrorAction SilentlyContinue
        }
    }
    elseif (Test-Path $steamRegPath) {
        Remove-Item -Path $steamRegPath -Recurse -Force -ErrorAction SilentlyContinue
    }

    # Restore openvrpaths.vrpath.
    if ($hadOpenVrPaths) {
        New-Item -ItemType Directory -Force -Path $openVrDir | Out-Null
        [System.IO.File]::WriteAllBytes($openVrPathsFile, $backupOpenVrPaths)
    }
    elseif (Test-Path $openVrPathsFile) {
        Remove-Item -Force $openVrPathsFile -ErrorAction SilentlyContinue
    }

    if (Test-Path $TestRoot) {
        Remove-Item -Recurse -Force $TestRoot -ErrorAction SilentlyContinue
    }
}

Write-Host "`nInstaller E2E result: $($script:Passed) passed, $($script:Failed) failed"
if ($script:Failed -ne 0) {
    exit 1
}
