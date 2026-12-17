; OpenVR Space Calibrator installer (NSIS 3 / Unicode, English + Simplified Chinese)
;
; Build through scripts/build_installer.ps1. Required compile-time defines:
;   STAGE_DIR   - folder containing app\, driver\ and vc_redist.x64.exe
;   OUT_FILE    - output installer .exe path
; Optional:
;   APP_VERSION, APP_VERSION_NUMERIC, ICON_FILE, LICENSE_FILE, VC_REDIST_MIN_BUILD
;
; Silent install switches:
;   /S /D=<install dir> /LANG=1033|2052 /STEAMVR=<SteamVR dir>
;   /NODESKTOP /NOMANIFEST /NOMULTIDRIVERS
; Silent uninstall:
;   Uninstall.exe /S

Unicode true
SetCompressor /SOLID lzma

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "nsDialogs.nsh"
!include "FileFunc.nsh"
!include "StrFunc.nsh"

${StrStr}
${StrRep}
${StrTrimNewLines}
${UnStrStr}

!ifndef STAGE_DIR
  !define STAGE_DIR "..\build\installer\stage"
!endif
!ifndef OUT_FILE
  !define OUT_FILE "..\build\installer\OpenVR-SpaceCalibrator-Setup.exe"
!endif
!ifndef ICON_FILE
  !define ICON_FILE "..\OpenVR-SpaceCalibrator\OpenVR-SpaceCalibrator.ico"
!endif
!ifndef LICENSE_FILE
  !define LICENSE_FILE "..\LICENSE"
!endif
!ifndef APP_VERSION
  !define APP_VERSION "2.0.0"
!endif
!ifndef APP_VERSION_NUMERIC
  !define APP_VERSION_NUMERIC "2.0.0.0"
!endif
!ifndef VC_REDIST_MIN_BUILD
  !define VC_REDIST_MIN_BUILD "35211"
!endif

!define APP_NAME "OpenVR Space Calibrator"
!define APP_PUBLISHER "OpenVR Space Calibrator Contributors"
!define APP_EXE "OpenVR-SpaceCalibrator.exe"
!define DRIVER_DIR "01spacecalibrator"
!define APP_REG_KEY "Software\OpenVR-SpaceCalibrator"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\OpenVRSpaceCalibrator"

!define MUI_ABORTWARNING
!define MUI_ICON "${ICON_FILE}"
!define MUI_UNICON "${ICON_FILE}"
!define MUI_LANGDLL_REGISTRY_ROOT "HKLM"
!define MUI_LANGDLL_REGISTRY_KEY "${APP_REG_KEY}"
!define MUI_LANGDLL_REGISTRY_VALUENAME "Language"

Name "${APP_NAME}"
Caption "${APP_NAME} ${APP_VERSION} Setup"
BrandingText "${APP_NAME}"
OutFile "${OUT_FILE}"
InstallDir "$PROGRAMFILES64\${APP_NAME}"
RequestExecutionLevel admin
ShowInstDetails show
ShowUninstDetails show

VIProductVersion "${APP_VERSION_NUMERIC}"
VIAddVersionKey /LANG=1033 "ProductName" "${APP_NAME}"
VIAddVersionKey /LANG=1033 "FileDescription" "${APP_NAME} Installer"
VIAddVersionKey /LANG=1033 "FileVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=1033 "CompanyName" "${APP_PUBLISHER}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "MIT License"

;--------------------------------
; MUI pages
;--------------------------------

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${LICENSE_FILE}"
!insertmacro MUI_PAGE_DIRECTORY
Page custom SteamVRPageCreate SteamVRPageLeave
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\${APP_EXE}"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "SimpChinese"
!include "languages.nsh"
!insertmacro MUI_RESERVEFILE_LANGDLL

;--------------------------------
; Variables
;--------------------------------

Var SteamVRDir
Var SteamVROverride
Var DetectedSteamVR
Var DetectedSource
Var ProbeDir
Var ProbeSource
Var SteamRoot
Var VdfFile
Var VdfHandle
Var VdfLine
Var VdfPath
Var SteamVRValid
Var SteamVRRunning
Var LangOverride
Var DesktopShortcut
Var RegisterManifest
Var EnableMultipleDrivers
Var IntegrationWarning
Var hSteamVRDirEdit
Var hSteamVRStatus
Var hBrowseButton
Var hDetectButton
Var hMultiDriversCheck
Var hManifestCheck
Var hDesktopCheck

;--------------------------------
; SteamVR discovery helpers
;--------------------------------

; Input: $SteamVRDir. Output: normalized path (no surrounding quotes, forward slashes, trailing slash).
Function NormalizeSteamVRDir
  ; Trim spaces on both ends.
  ${Do}
    StrCpy $R0 $SteamVRDir 1
    ${If} $R0 == " "
      StrCpy $SteamVRDir $SteamVRDir "" 1
    ${Else}
      ${ExitDo}
    ${EndIf}
  ${Loop}
  ${Do}
    StrCpy $R0 $SteamVRDir 1 -1
    ${If} $R0 == " "
      StrCpy $SteamVRDir $SteamVRDir -1
    ${Else}
      ${ExitDo}
    ${EndIf}
  ${Loop}
  ; Remove surrounding double quotes if the user pasted a quoted path.
  StrCpy $R0 $SteamVRDir 1
  ${If} $R0 == '"'
    StrCpy $SteamVRDir $SteamVRDir "" 1
  ${EndIf}
  StrCpy $R0 $SteamVRDir 1 -1
  ${If} $R0 == '"'
    StrCpy $SteamVRDir $SteamVRDir -1
  ${EndIf}
  ${StrRep} $SteamVRDir $SteamVRDir "/" "\"
  ${Do}
    StrLen $R0 $SteamVRDir
    ${If} $R0 <= 3
      ${ExitDo}
    ${EndIf}
    StrCpy $R1 $SteamVRDir 1 -1
    ${If} $R1 == "\"
      StrCpy $SteamVRDir $SteamVRDir -1
    ${Else}
      ${ExitDo}
    ${EndIf}
  ${Loop}
FunctionEnd

; Input: $SteamVRDir. Output: $SteamVRValid ("1" when it looks like a SteamVR install).
Function ValidateSteamVRDir
  StrCpy $SteamVRValid "0"
  ${If} $SteamVRDir == ""
    Return
  ${EndIf}
  ${If} ${FileExists} "$SteamVRDir\bin\win64\vrserver.exe"
  ${AndIf} ${FileExists} "$SteamVRDir\drivers\*.*"
    StrCpy $SteamVRValid "1"
  ${EndIf}
FunctionEnd

; Input: $ProbeDir, $ProbeSource. Sets $DetectedSteamVR when valid.
Function TryProbeSteamVRDir
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}
  ${If} $ProbeDir == ""
    Return
  ${EndIf}
  ${StrRep} $ProbeDir $ProbeDir "/" "\"
  ${Do}
    StrLen $R0 $ProbeDir
    ${If} $R0 <= 3
      ${ExitDo}
    ${EndIf}
    StrCpy $R1 $ProbeDir 1 -1
    ${If} $R1 == "\"
      StrCpy $ProbeDir $ProbeDir -1
    ${Else}
      ${ExitDo}
    ${EndIf}
  ${Loop}
  ${If} ${FileExists} "$ProbeDir\bin\win64\vrserver.exe"
  ${AndIf} ${FileExists} "$ProbeDir\drivers\*.*"
    StrCpy $DetectedSteamVR "$ProbeDir"
    StrCpy $DetectedSource $ProbeSource
  ${EndIf}
FunctionEnd

; Input: $VdfLine. Parses either a "path" "..." VDF line (new format) or a
; "1" "D:\\SteamLibrary" line (old libraryfolders.vdf format). Output: $VdfPath.
Function ParseVdfPathLine
  StrCpy $VdfPath ""
  ${StrTrimNewLines} $VdfLine $VdfLine
  ${If} $VdfLine == ""
    Return
  ${EndIf}

  ${StrStr} $R0 $VdfLine '"path"'
  ${If} $R0 != ""
    StrCpy $R0 $R0 "" 6
    ${StrStr} $R0 $R0 '"'
    ${If} $R0 == ""
      Return
    ${EndIf}
    StrCpy $R0 $R0 "" 1
    ${StrStr} $R1 $R0 '"'
    ${If} $R1 == ""
      Return
    ${EndIf}
    StrLen $R2 $R0
    StrLen $R3 $R1
    IntOp $R2 $R2 - $R3
    StrCpy $R0 $R0 $R2
    Goto vdf_path_unescape
  ${EndIf}

  ; Legacy libraryfolders.vdf: "1" "D:\\SteamLibrary" (the line may be indented).
  legacy_trim_leading:
    StrCpy $R0 $VdfLine 1
    ${If} $R0 == " "
    ${OrIf} $R0 == "$\t"
      StrCpy $VdfLine $VdfLine "" 1
      Goto legacy_trim_leading
    ${EndIf}
  StrCpy $R0 $VdfLine 1
  ${If} $R0 != '"'
    Return
  ${EndIf}
  StrCpy $R0 $VdfLine "" 1
  ${StrStr} $R1 $R0 '"'
  ${If} $R1 == ""
    Return
  ${EndIf}
  StrCpy $R0 $R1 "" 1
  ${StrStr} $R1 $R0 '"'
  ${If} $R1 == ""
    Return
  ${EndIf}
  StrCpy $R0 $R1 "" 1
  ${StrStr} $R1 $R0 '"'
  ${If} $R1 == ""
    Return
  ${EndIf}
  StrLen $R2 $R0
  StrLen $R3 $R1
  IntOp $R2 $R2 - $R3
  StrCpy $R0 $R0 $R2
  ; Ignore non-path legacy values (timestamps, IDs, etc.).
  ${StrStr} $R1 $R0 ":"
  ${If} $R1 == ""
    Return
  ${EndIf}

  vdf_path_unescape:
  ${If} $R0 == ""
    Return
  ${EndIf}
  ${StrRep} $R0 $R0 '\\' '\'
  ${StrRep} $R0 $R0 "/" "\"
  ${Do}
    StrCpy $R1 $R0 1 -1
    ${If} $R1 == "\"
      StrCpy $R0 $R0 -1
    ${Else}
      ${ExitDo}
    ${EndIf}
  ${Loop}
  StrCpy $VdfPath $R0
FunctionEnd

; Input: $VdfLine containing a JSON-ish quoted string. Output: $VdfPath.
Function ParseFirstQuotedString
  StrCpy $VdfPath ""
  ${StrTrimNewLines} $VdfLine $VdfLine
  ${StrStr} $R0 $VdfLine '"'
  ${If} $R0 == ""
    Return
  ${EndIf}
  StrCpy $R0 $R0 "" 1
  ${StrStr} $R1 $R0 '"'
  ${If} $R1 == ""
    Return
  ${EndIf}
  StrLen $R2 $R0
  StrLen $R3 $R1
  IntOp $R2 $R2 - $R3
  StrCpy $R0 $R0 $R2
  ${If} $R0 == ""
    Return
  ${EndIf}
  ${StrRep} $R0 $R0 '\\' '\'
  ${StrRep} $R0 $R0 "/" "\"
  StrCpy $VdfPath $R0
FunctionEnd

; Input: candidate Steam root/library root in $SteamRoot. Scans common paths and
; all libraries listed in libraryfolders.vdf.
Function ScanSteamRoot
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}
  ${If} $SteamRoot == ""
    Return
  ${EndIf}
  ${StrRep} $SteamRoot $SteamRoot "/" "\"
  ${Do}
    StrLen $R0 $SteamRoot
    ${If} $R0 <= 3
      ${ExitDo}
    ${EndIf}
    StrCpy $R1 $SteamRoot 1 -1
    ${If} $R1 == "\"
      StrCpy $SteamRoot $SteamRoot -1
    ${Else}
      ${ExitDo}
    ${EndIf}
  ${Loop}

  ; The root itself may already be the SteamVR folder.
  StrCpy $ProbeDir $SteamRoot
  StrCpy $ProbeSource "steam_root"
  Call TryProbeSteamVRDir
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  StrCpy $ProbeDir "$SteamRoot\steamapps\common\SteamVR"
  StrCpy $ProbeSource "steamapps"
  Call TryProbeSteamVRDir
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  StrCpy $VdfFile "$SteamRoot\steamapps\libraryfolders.vdf"
  ${IfNot} ${FileExists} "$VdfFile"
    StrCpy $VdfFile "$SteamRoot\libraryfolders.vdf"
  ${EndIf}
  ${IfNot} ${FileExists} "$VdfFile"
    Return
  ${EndIf}

  ClearErrors
  FileOpen $VdfHandle "$VdfFile" r
  ${If} $VdfHandle == ""
    Return
  ${EndIf}
  steam_root_vdf_loop:
    ClearErrors
    FileRead $VdfHandle $VdfLine
    IfErrors steam_root_vdf_done
    StrCmp $VdfLine "" steam_root_vdf_done
    Call ParseVdfPathLine
    StrCmp $VdfPath "" steam_root_vdf_loop
    StrCpy $ProbeDir "$VdfPath\steamapps\common\SteamVR"
    StrCpy $ProbeSource "library_vdf"
    Call TryProbeSteamVRDir
    StrCmp $DetectedSteamVR "" steam_root_vdf_loop steam_root_vdf_done
  steam_root_vdf_done:
    FileClose $VdfHandle
FunctionEnd

; GetDrives callback: scan common Steam locations on each fixed drive.
Function DriveScanCallback
  ${If} $DetectedSteamVR != ""
    StrCpy $0 "StopGetDrives"
    Push $0
    Return
  ${EndIf}

  StrCpy $SteamRoot "$9Steam"
  Call ScanSteamRoot
  ${If} $DetectedSteamVR == ""
    StrCpy $SteamRoot "$9SteamLibrary"
    Call ScanSteamRoot
  ${EndIf}
  ${If} $DetectedSteamVR == ""
    StrCpy $SteamRoot "$9SteamVR"
    Call ScanSteamRoot
  ${EndIf}
  ${If} $DetectedSteamVR == ""
    StrCpy $SteamRoot "$9Games\Steam"
    Call ScanSteamRoot
  ${EndIf}
  ${If} $DetectedSteamVR == ""
    StrCpy $SteamRoot "$9Program Files (x86)\Steam"
    Call ScanSteamRoot
  ${EndIf}
  ${If} $DetectedSteamVR == ""
    StrCpy $SteamRoot "$9Program Files\Steam"
    Call ScanSteamRoot
  ${EndIf}

  Push $0
FunctionEnd

; Scan %LOCALAPPDATA%\openvr\openvrpaths.vrpath for the active runtime folder.
Function ScanOpenVrPaths
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}
  StrCpy $VdfFile "$LOCALAPPDATA\openvr\openvrpaths.vrpath"
  ${IfNot} ${FileExists} "$VdfFile"
    Return
  ${EndIf}
  ClearErrors
  FileOpen $VdfHandle "$VdfFile" r
  ${If} $VdfHandle == ""
    Return
  ${EndIf}
  openvrpaths_loop:
    ClearErrors
    FileRead $VdfHandle $VdfLine
    IfErrors openvrpaths_done
    StrCmp $VdfLine "" openvrpaths_done
    Call ParseFirstQuotedString
    StrCmp $VdfPath "" openvrpaths_loop
    StrCpy $ProbeDir $VdfPath
    StrCpy $ProbeSource "openvrpaths"
    Call TryProbeSteamVRDir
    StrCmp $DetectedSteamVR "" openvrpaths_loop openvrpaths_done
  openvrpaths_done:
    FileClose $VdfHandle
FunctionEnd

; Detect SteamVR from the existing installation, active OpenVR config, Steam
; registry entries, common install paths and Steam library folders on fixed drives.
Function DetectSteamVR
  StrCpy $DetectedSteamVR ""
  StrCpy $DetectedSource ""

  ReadRegStr $ProbeDir HKLM "${APP_REG_KEY}\Driver" ""
  StrCpy $ProbeSource "existing_install"
  Call TryProbeSteamVRDir
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  ReadRegStr $SteamRoot HKCU "Software\Valve\Steam" "SteamPath"
  Call ScanSteamRoot
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  Call ScanOpenVrPaths
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  ReadRegStr $SteamRoot HKLM "SOFTWARE\WOW6432Node\Valve\Steam" "InstallPath"
  Call ScanSteamRoot
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  ReadRegStr $SteamRoot HKLM "SOFTWARE\Valve\Steam" "InstallPath"
  Call ScanSteamRoot
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  StrCpy $SteamRoot "$PROGRAMFILES32\Steam"
  Call ScanSteamRoot
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  StrCpy $SteamRoot "$PROGRAMFILES64\Steam"
  Call ScanSteamRoot
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  StrCpy $SteamRoot "$PROGRAMFILES32\SteamLibrary"
  Call ScanSteamRoot
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  StrCpy $SteamRoot "$PROGRAMFILES64\SteamLibrary"
  Call ScanSteamRoot
  ${If} $DetectedSteamVR != ""
    Return
  ${EndIf}

  ${GetDrives} "HDD" "DriveScanCallback"
FunctionEnd

; Output: $SteamVRRunning ("1" when vrserver.exe or vrmonitor.exe is running).
Function CheckSteamVRRunning
  StrCpy $SteamVRRunning "0"
  nsExec::ExecToStack '"$SYSDIR\tasklist.exe" /FI "IMAGENAME eq vrserver.exe" /NH'
  Pop $0
  Pop $1
  ${StrStr} $2 $1 "vrserver.exe"
  ${If} $2 != ""
    StrCpy $SteamVRRunning "1"
    Return
  ${EndIf}
  nsExec::ExecToStack '"$SYSDIR\tasklist.exe" /FI "IMAGENAME eq vrmonitor.exe" /NH'
  Pop $0
  Pop $1
  ${StrStr} $2 $1 "vrmonitor.exe"
  ${If} $2 != ""
    StrCpy $SteamVRRunning "1"
  ${EndIf}
FunctionEnd

;--------------------------------
; Initialization
;--------------------------------

Function .onInit
  SetRegView 64
  StrCpy $SteamVRDir ""
  StrCpy $SteamVROverride ""
  StrCpy $LangOverride ""
  StrCpy $DesktopShortcut "1"
  StrCpy $RegisterManifest "1"
  StrCpy $EnableMultipleDrivers "1"
  StrCpy $IntegrationWarning "0"
  StrCpy $SteamVRValid "0"

  ; Keep a previously chosen install folder on upgrades unless /D overrides it.
  ${If} $INSTDIR == "$PROGRAMFILES64\${APP_NAME}"
    ReadRegStr $0 HKLM "${APP_REG_KEY}\Main" ""
    ${If} $0 != ""
      StrCpy $INSTDIR $0
    ${EndIf}
  ${EndIf}

  ${GetParameters} $R0
  ${GetOptions} $R0 "/STEAMVR=" $SteamVROverride
  ${GetOptions} $R0 "/LANG=" $LangOverride
  ClearErrors
  ${GetOptions} $R0 "/NODESKTOP" $R1
  IfErrors +2
    StrCpy $DesktopShortcut "0"
  ClearErrors
  ${GetOptions} $R0 "/NOMANIFEST" $R1
  IfErrors +2
    StrCpy $RegisterManifest "0"
  ClearErrors
  ${GetOptions} $R0 "/NOMULTIDRIVERS" $R1
  IfErrors +2
    StrCpy $EnableMultipleDrivers "0"

  ${If} $LangOverride == ""
    !insertmacro MUI_LANGDLL_DISPLAY
  ${Else}
    StrCpy $LANGUAGE $LangOverride
  ${EndIf}

  Call CheckSteamVRRunning
  ${If} $SteamVRRunning == "1"
    IfSilent steamvr_running_silent
    MessageBox MB_OK|MB_ICONEXCLAMATION "$(SteamVRRunningError)"
    Abort
  steamvr_running_silent:
    SetErrorLevel 3
    Quit
  ${EndIf}

  ${If} $SteamVROverride != ""
    StrCpy $SteamVRDir $SteamVROverride
    Call NormalizeSteamVRDir
    Call ValidateSteamVRDir
  ${Else}
    Call DetectSteamVR
    StrCpy $SteamVRDir $DetectedSteamVR
    Call NormalizeSteamVRDir
    Call ValidateSteamVRDir
  ${EndIf}

  IfSilent init_silent_validate
  Goto init_done
  init_silent_validate:
    ${If} $SteamVRValid != "1"
      SetErrorLevel 2
      Quit
    ${EndIf}
  init_done:
FunctionEnd

;--------------------------------
; Custom SteamVR / options page
;--------------------------------

Function UpdateSteamVRStatus
  ${NSD_GetText} $hSteamVRDirEdit $SteamVRDir
  Call NormalizeSteamVRDir
  Call ValidateSteamVRDir
  ${If} $SteamVRValid == "1"
    ${NSD_SetText} $hSteamVRStatus "$(SteamVRValidPrefix)$SteamVRDir"
  ${Else}
    ${NSD_SetText} $hSteamVRStatus "$(SteamVRNotFound)"
  ${EndIf}
FunctionEnd

Function OnBrowseSteamVR
  ${NSD_GetText} $hSteamVRDirEdit $SteamVRDir
  Call NormalizeSteamVRDir
  nsDialogs::SelectFolderDialog "$(SelectSteamVRFolder)" "$SteamVRDir"
  Pop $0
  ${If} $0 != "error"
  ${AndIf} $0 != ""
    ${NSD_SetText} $hSteamVRDirEdit $0
    Call UpdateSteamVRStatus
  ${EndIf}
FunctionEnd

Function OnDetectSteamVR
  Call DetectSteamVR
  ${If} $DetectedSteamVR != ""
    ${NSD_SetText} $hSteamVRDirEdit $DetectedSteamVR
    Call UpdateSteamVRStatus
  ${Else}
    ${NSD_SetText} $hSteamVRStatus "$(SteamVRNotFound)"
  ${EndIf}
FunctionEnd

Function SteamVRPageCreate
  !insertmacro MUI_HEADER_TEXT "$(SteamVRPageTitle)" "$(SteamVRPageSubtitle)"
  nsDialogs::Create 1018
  Pop $0
  ${If} $0 == error
    Abort
  ${EndIf}

  ${NSD_CreateLabel} 0 0 100% 10u "$(SteamVRDirLabel)"
  Pop $0
  ${NSD_CreateText} 0 12u -60u 12u "$SteamVRDir"
  Pop $hSteamVRDirEdit
  ${NSD_CreateButton} -56u 12u 28u 12u "$(BrowseButton)"
  Pop $hBrowseButton
  ${NSD_OnClick} $hBrowseButton OnBrowseSteamVR
  ${NSD_CreateButton} -24u 12u 24u 12u "$(DetectButton)"
  Pop $hDetectButton
  ${NSD_OnClick} $hDetectButton OnDetectSteamVR

  ${NSD_CreateLabel} 0 28u 100% 20u ""
  Pop $hSteamVRStatus
  Call UpdateSteamVRStatus

  ${NSD_CreateCheckBox} 0 52u 100% 12u "$(MultiDriversCheck)"
  Pop $hMultiDriversCheck
  ${If} $EnableMultipleDrivers == "1"
    ${NSD_Check} $hMultiDriversCheck
  ${EndIf}

  ${NSD_CreateLabel} 8u 64u 92% 16u "$(MultiDriversNote)"
  Pop $0

  ${NSD_CreateCheckBox} 0 82u 100% 12u "$(ManifestCheck)"
  Pop $hManifestCheck
  ${If} $RegisterManifest == "1"
    ${NSD_Check} $hManifestCheck
  ${EndIf}

  ${NSD_CreateCheckBox} 0 96u 100% 12u "$(DesktopShortcutCheck)"
  Pop $hDesktopCheck
  ${If} $DesktopShortcut == "1"
    ${NSD_Check} $hDesktopCheck
  ${EndIf}

  nsDialogs::Show
FunctionEnd

Function SteamVRPageLeave
  ${NSD_GetText} $hSteamVRDirEdit $SteamVRDir
  Call NormalizeSteamVRDir
  Call ValidateSteamVRDir
  ${If} $SteamVRValid != "1"
    MessageBox MB_OK|MB_ICONEXCLAMATION "$(SteamVRInvalid)"
    Abort
  ${EndIf}

  ${NSD_GetState} $hMultiDriversCheck $0
  ${If} $0 == ${BST_CHECKED}
    StrCpy $EnableMultipleDrivers "1"
  ${Else}
    StrCpy $EnableMultipleDrivers "0"
  ${EndIf}
  ${NSD_GetState} $hManifestCheck $0
  ${If} $0 == ${BST_CHECKED}
    StrCpy $RegisterManifest "1"
  ${Else}
    StrCpy $RegisterManifest "0"
  ${EndIf}
  ${NSD_GetState} $hDesktopCheck $0
  ${If} $0 == ${BST_CHECKED}
    StrCpy $DesktopShortcut "1"
  ${Else}
    StrCpy $DesktopShortcut "0"
  ${EndIf}
FunctionEnd

;--------------------------------
; Installer sections
;--------------------------------

Section "OpenVR Space Calibrator" SecMain
  SectionIn RO
  SetShellVarContext all
  SetRegView 64

  ; Microsoft Visual C++ runtime (bundled for offline installs).
  InitPluginsDir
  File /oname=$PLUGINSDIR\vc_redist.x64.exe "${STAGE_DIR}\vc_redist.x64.exe"
  ReadRegDWORD $0 HKLM "SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64" "Bld"
  ${If} $0 < ${VC_REDIST_MIN_BUILD}
    DetailPrint "$(DetailInstallVCRedist)"
    nsExec::ExecToStack '"$PLUGINSDIR\vc_redist.x64.exe" /install /quiet /norestart'
    Pop $0
    Pop $1
    ${If} $0 == "3010"
      DetailPrint "Microsoft Visual C++ Redistributable requires a reboot (3010)."
    ${ElseIf} $0 != "0"
      DetailPrint "Microsoft Visual C++ Redistributable installer returned exit code $0."
    ${EndIf}
  ${Else}
    DetailPrint "Microsoft Visual C++ Redistributable is already installed."
  ${EndIf}

  ; Application files.
  SetOutPath "$INSTDIR"
  File "${STAGE_DIR}\app\OpenVR-SpaceCalibrator.exe"
  File "${STAGE_DIR}\app\openvr_api.dll"
  File "${STAGE_DIR}\app\manifest.vrmanifest"
  File "${STAGE_DIR}\app\icon.png"
  File "${STAGE_DIR}\app\LICENSE"

  ; Driver files. SteamVR loads drivers from <SteamVR>\drivers\<name>.
  SetOutPath "$SteamVRDir\drivers\${DRIVER_DIR}"
  File "${STAGE_DIR}\driver\driver.vrdrivermanifest"
  SetOutPath "$SteamVRDir\drivers\${DRIVER_DIR}\resources"
  File "${STAGE_DIR}\driver\resources\driver.vrresources"
  SetOutPath "$SteamVRDir\drivers\${DRIVER_DIR}\resources\settings"
  File "${STAGE_DIR}\driver\resources\settings\default.vrsettings"
  SetOutPath "$SteamVRDir\drivers\${DRIVER_DIR}\bin\win64"
  File "${STAGE_DIR}\driver\bin\win64\driver_01spacecalibrator.dll"

  ; Remove the obsolete pre-1.x driver folder if present.
  RMDir /r "$SteamVRDir\drivers\000spacecalibrator"

  ; Shortcuts.
  SetOutPath "$INSTDIR"
  Delete "$SMPROGRAMS\OpenVR-SpaceCalibrator.lnk"
  Delete "$DESKTOP\OpenVR-SpaceCalibrator.lnk"
  CreateShortCut "$SMPROGRAMS\OpenVR Space Calibrator.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
  ${If} $DesktopShortcut == "1"
    CreateShortCut "$DESKTOP\OpenVR Space Calibrator.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
  ${Else}
    Delete "$DESKTOP\OpenVR Space Calibrator.lnk"
  ${EndIf}

  ; Registry metadata for upgrades and Add/Remove Programs.
  WriteRegStr HKLM "${APP_REG_KEY}\Main" "" "$INSTDIR"
  WriteRegStr HKLM "${APP_REG_KEY}\Main" "Version" "${APP_VERSION}"
  WriteRegStr HKLM "${APP_REG_KEY}\Driver" "" "$SteamVRDir"
  WriteRegStr HKLM "${APP_REG_KEY}" "Language" "$LANGUAGE"

  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayName" "${APP_NAME}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayVersion" "${APP_VERSION}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "Publisher" "${APP_PUBLISHER}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\${APP_EXE}"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKLM "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINSTALL_KEY}" "NoRepair" 1

  ; Register the dashboard overlay manifest via the application's OpenVR helper.
  ${If} $RegisterManifest == "1"
    DetailPrint "$(DetailRegisterManifest)"
    nsExec::ExecToStack '"$INSTDIR\${APP_EXE}" -installmanifest'
    Pop $0
    Pop $1
    ${If} $0 != "0"
      StrCpy $IntegrationWarning "1"
      DetailPrint "Warning: could not register the VR manifest (exit code $0): $1"
    ${Else}
      DetailPrint "Registered the Space Calibrator VR manifest."
    ${EndIf}
  ${EndIf}

  ; Enable multiple drivers through the application's OpenVR settings helper.
  ${If} $EnableMultipleDrivers == "1"
    DetailPrint "$(DetailEnableMulti)"
    nsExec::ExecToStack '"$INSTDIR\${APP_EXE}" -activatemultipledrivers'
    Pop $0
    Pop $1
    ${If} $0 != "0"
      StrCpy $IntegrationWarning "1"
      DetailPrint "Warning: could not enable multiple drivers (exit code $0): $1"
    ${Else}
      DetailPrint "Enabled multiple drivers in SteamVR."
    ${EndIf}
  ${EndIf}

  ${If} $IntegrationWarning == "1"
    IfSilent +2
    MessageBox MB_OK|MB_ICONEXCLAMATION "$(IntegrationWarning)"
  ${EndIf}
SectionEnd

;--------------------------------
; Uninstaller
;--------------------------------

Function un.onInit
  SetRegView 64
  !insertmacro MUI_UNGETLANGUAGE

  StrCpy $SteamVRRunning "0"
  nsExec::ExecToStack '"$SYSDIR\tasklist.exe" /FI "IMAGENAME eq vrserver.exe" /NH'
  Pop $0
  Pop $1
  ${UnStrStr} $2 $1 "vrserver.exe"
  ${If} $2 != ""
    StrCpy $SteamVRRunning "1"
  ${Else}
    nsExec::ExecToStack '"$SYSDIR\tasklist.exe" /FI "IMAGENAME eq vrmonitor.exe" /NH'
    Pop $0
    Pop $1
    ${UnStrStr} $2 $1 "vrmonitor.exe"
    ${If} $2 != ""
      StrCpy $SteamVRRunning "1"
    ${EndIf}
  ${EndIf}

  ${If} $SteamVRRunning == "1"
    IfSilent un_running_silent
    MessageBox MB_OK|MB_ICONEXCLAMATION "$(UninstallSteamVRRunning)"
    Quit
  un_running_silent:
    SetErrorLevel 3
    Quit
  ${EndIf}
FunctionEnd

Section "Uninstall"
  SetShellVarContext all
  SetRegView 64

  ; Unregister the dashboard overlay manifest before deleting the application.
  SetOutPath "$INSTDIR"
  nsExec::ExecToStack '"$INSTDIR\${APP_EXE}" -removemanifest'
  Pop $0
  Pop $1

  ; Remove the driver from the recorded SteamVR folder.
  ReadRegStr $0 HKLM "${APP_REG_KEY}\Driver" ""
  ${If} $0 != ""
    RMDir /r "$0\drivers\${DRIVER_DIR}"
  ${EndIf}

  ; Remove application files and shortcuts.
  Delete "$INSTDIR\OpenVR-SpaceCalibrator.exe"
  Delete "$INSTDIR\openvr_api.dll"
  Delete "$INSTDIR\manifest.vrmanifest"
  Delete "$INSTDIR\icon.png"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\Uninstall.exe"
  ; Move the uninstaller's working directory out of $INSTDIR so the empty folder can be removed.
  SetOutPath "$TEMP"
  RMDir "$INSTDIR"

  Delete "$SMPROGRAMS\OpenVR Space Calibrator.lnk"
  Delete "$SMPROGRAMS\OpenVR-SpaceCalibrator.lnk"
  Delete "$DESKTOP\OpenVR Space Calibrator.lnk"
  Delete "$DESKTOP\OpenVR-SpaceCalibrator.lnk"

  DeleteRegKey HKLM "${UNINSTALL_KEY}"
  DeleteRegKey HKLM "${APP_REG_KEY}"
SectionEnd
