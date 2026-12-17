; Localized strings for the installer and uninstaller (UTF-8 with BOM required by NSIS).
; Note: keep this file saved as UTF-8 with BOM so NSIS Unicode parses the Chinese text.

LangString SteamVRPageTitle ${LANG_ENGLISH} "SteamVR Integration"
LangString SteamVRPageTitle ${LANG_SIMPCHINESE} "SteamVR 集成"

LangString SteamVRPageSubtitle ${LANG_ENGLISH} "Choose the SteamVR installation folder and optional integration settings."
LangString SteamVRPageSubtitle ${LANG_SIMPCHINESE} "选择 SteamVR 安装目录和可选的集成设置。"

LangString SteamVRDirLabel ${LANG_ENGLISH} "SteamVR folder:"
LangString SteamVRDirLabel ${LANG_SIMPCHINESE} "SteamVR 目录："

LangString BrowseButton ${LANG_ENGLISH} "Browse..."
LangString BrowseButton ${LANG_SIMPCHINESE} "浏览..."

LangString DetectButton ${LANG_ENGLISH} "Auto-detect"
LangString DetectButton ${LANG_SIMPCHINESE} "自动检测"

LangString SelectSteamVRFolder ${LANG_ENGLISH} "Select the SteamVR installation folder"
LangString SelectSteamVRFolder ${LANG_SIMPCHINESE} "选择 SteamVR 安装目录"

LangString SteamVRValidPrefix ${LANG_ENGLISH} "Valid SteamVR folder: "
LangString SteamVRValidPrefix ${LANG_SIMPCHINESE} "SteamVR 目录有效："

LangString SteamVRNotFound ${LANG_ENGLISH} "SteamVR was not detected automatically. Select the folder that contains bin\win64\vrserver.exe, or click Auto-detect."
LangString SteamVRNotFound ${LANG_SIMPCHINESE} "未能自动检测到 SteamVR。请选择包含 bin\win64\vrserver.exe 的安装目录，或点击“自动检测”。"

LangString SteamVRInvalid ${LANG_ENGLISH} "The selected folder does not look like a SteamVR installation.$\r$\n$\r$\nMake sure it contains bin\win64\vrserver.exe and the drivers folder, then try again."
LangString SteamVRInvalid ${LANG_SIMPCHINESE} "所选目录不是有效的 SteamVR 安装目录。$\r$\n$\r$\n请确认该目录包含 bin\win64\vrserver.exe 和 drivers 文件夹，然后重试。"

LangString MultiDriversCheck ${LANG_ENGLISH} "Enable multiple drivers in SteamVR (recommended)"
LangString MultiDriversCheck ${LANG_SIMPCHINESE} "在 SteamVR 中启用多驱动（推荐）"

LangString MultiDriversNote ${LANG_ENGLISH} "Required for the Space Calibrator Next driver to load together with your headset driver."
LangString MultiDriversNote ${LANG_SIMPCHINESE} "Space Calibrator Next 驱动需要此项才能与头显驱动同时加载。"

LangString ManifestCheck ${LANG_ENGLISH} "Register the Space Calibrator Next dashboard overlay with SteamVR"
LangString ManifestCheck ${LANG_SIMPCHINESE} "向 SteamVR 注册 Space Calibrator Next 面板应用"

LangString DesktopShortcutCheck ${LANG_ENGLISH} "Create a desktop shortcut"
LangString DesktopShortcutCheck ${LANG_SIMPCHINESE} "创建桌面快捷方式"

LangString SteamVRRunningError ${LANG_ENGLISH} "SteamVR appears to be running (vrserver.exe or vrmonitor.exe).$\r$\nPlease close SteamVR and run the installer again."
LangString SteamVRRunningError ${LANG_SIMPCHINESE} "检测到 SteamVR 正在运行（vrserver.exe 或 vrmonitor.exe）。$\r$\n请先关闭 SteamVR，然后重新运行安装程序。"

LangString UninstallSteamVRRunning ${LANG_ENGLISH} "SteamVR appears to be running (vrserver.exe or vrmonitor.exe).$\r$\nPlease close SteamVR before uninstalling."
LangString UninstallSteamVRRunning ${LANG_SIMPCHINESE} "检测到 SteamVR 正在运行（vrserver.exe 或 vrmonitor.exe）。$\r$\n请先关闭 SteamVR 再卸载。"

LangString DetailInstallVCRedist ${LANG_ENGLISH} "Installing Microsoft Visual C++ Redistributable..."
LangString DetailInstallVCRedist ${LANG_SIMPCHINESE} "正在安装 Microsoft Visual C++ 运行库..."

LangString DetailEnableMulti ${LANG_ENGLISH} "Enabling multiple drivers in SteamVR..."
LangString DetailEnableMulti ${LANG_SIMPCHINESE} "正在启用 SteamVR 多驱动..."

LangString DetailRegisterManifest ${LANG_ENGLISH} "Registering the Space Calibrator Next overlay with SteamVR..."
LangString DetailRegisterManifest ${LANG_SIMPCHINESE} "正在向 SteamVR 注册 Space Calibrator Next 面板应用..."

LangString IntegrationWarning ${LANG_ENGLISH} "Space Calibrator Next was installed and its driver files were copied to SteamVR, but one or more optional SteamVR integration steps could not be completed because the OpenVR runtime was not ready.$\r$\n$\r$\nStart SteamVR once, then launch Space Calibrator Next from the Start menu or SteamVR and make sure multiple drivers are enabled in SteamVR settings if needed."
LangString IntegrationWarning ${LANG_SIMPCHINESE} "Space Calibrator Next 已安装，驱动文件也已复制到 SteamVR；但由于 OpenVR 运行时尚未就绪，部分可选的 SteamVR 集成步骤未能完成。$\r$\n$\r$\n请先启动一次 SteamVR，然后从开始菜单或 SteamVR 面板启动 Space Calibrator Next，并在需要时确认 SteamVR 设置中已启用多驱动。"
