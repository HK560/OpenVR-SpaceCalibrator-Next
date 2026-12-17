# Space Calibrator Next

> Forked from [pushrax/OpenVR-SpaceCalibrator](https://github.com/pushrax/OpenVR-SpaceCalibrator) (preserving the original MIT License). Key improvements include an upgraded calibration solver with optional time-aligned latency compensation, continuous drift-refinement calibration, a redesigned flat UI, and a bilingual standalone installer.

This helps you use tracked VR devices from one company with any other. It aligns multiple tracking systems with a quick calibration step. It may not work for your setup, but there are many cases that work to a degree, and some work very well.

- Rift CV1 x Vive devices: works very well with the v2 (blue logo) trackers, v1 trackers (grey logo, not in production) have major interference issues in the IR spectrum, controller wands (both gen) and Index controllers work very well.
- Rift S, Quest, Windows MR, other SLAM inside-out tracked HMDs x Vive devices: works very well when you aren't moving around the room far (e.g. Beat Saber) but a lot of walking around causes a nontrivial amount of drift between systems. Your results may vary depending on your space. It's possible some of this can be fixed in software with a better calibration algorithm.
- Quest wireless streaming is particularly bad right now and requires frequent recalibration, but it does work for a short time until one of many factors causes it to drift. With wireless devices, moving slowly when calibrating and using the Slow or Very Slow calibration modes is effective at reducing the initial error.
- Any non-Rift HMD x Touch controllers: does not work, the Oculus driver requires the HMD is a Rift. It's theoretically possible to work around this in software but as far as I know it hasn't been done as it would require a fair amount of reverse engineering effort.

There is a community of a few thousand on [**Discord**](https://discord.gg/m7g2Wyj) and a newer community on [**Reddit**](https://www.reddit.com/r/MixedVR/). You may find the answer to your question in [the **wiki**](https://github.com/pushrax/OpenVR-SpaceCalibrator/wiki).

A quick video of how this works using an old version (~v0.3) is available at https://www.youtube.com/watch?v=W3TnQd9JMl4. The user interface has been upgraded since then; the calibration is now done via a SteamVR dashboard menu, and there's much more configurability.

### Install

Before following the directions below, download and run the installer for the [latest release](https://github.com/HK560/OpenVR-SpaceCalibrator-Next/releases). This will automatically set up SteamVR for use with multiple tracking systems (`activateMultipleDrivers: true`). There are many guides that say you need to edit the SteamVR config manually. You do not.

### Usage

Once Space Calibrator Next has a calibration, it works in the background to keep your devices configured correctly. Since v0.8, everything aside from creating the calibration is automated.

### Calibration

As part of first time setup, or when you make a change to your space (e.g. move a sensor), and occasionally as the calibration drifts over time (consumer VR tracking isn't perfectly stable), you'll need to run a calibration:

1. Copy the chaperone/guardian bounds from your HMD's play space. This doesn't need to be run if your HMD's play space hasn't changed since last time you copied it. __Example:__ if you're using the Rift with Vive trackers and you bump a Vive lighthouse, or if the calibration has just drifted a little, you likely don't need to run this step, but if you bump an Oculus sensor you will (after running Oculus guardian setup again).
    1. Run SteamVR, with only devices from your HMD's tracking system powered on. __Example:__ for Rift with Vive trackers, don't turn on the trackers yet.
    2. Confirm your chaperone/guardian is set up with the walls in the right place. If you change it later, you need to run step again.
    3. Open Space Calibrator Next in the SteamVR dashboard overlay.
    4. Click `Copy Chaperone Bounds to profile`

2. Calibrate devices.
    1. Open SteamVR if you haven't already. Turn on some or all your devices.
    2. Open Space Calibrator Next in the SteamVR dashboard overlay.
    3. Select one device from the reference space on the left and one device from the target space on the right. If you turned on multiple devices from one space and can't tell which one is selected, click "Identify selected devices" to blink an LED or vibrate it. __Example:__ for Rift with Vive trackers, you'll see the Touch controllers on the left, and Vive trackers on the right. __Pro tip:__ if you turn on just one Vive tracker, you don't have to figure out which one is selected.
    4. Hold these two devices in one hand, like they're glued together. If they slip, calibration won't work as well.
    5. Click `Start Calibration`
    6. Move and rotate your hand around slowly a few times, like you're calibrating the compass on your phone. You want to sample as many orientations as possible.
    7. Done! A profile will be saved automatically. If you haven't already, turn on all your devices. Space Calibrator Next will automatically apply the calibration to devices as they turn on.

### Calibration outside VR

You can calibrate without using the dashboard overlay by unminimizing Space Calibrator Next after opening SteamVR (it starts minimized). This is required if you're calibrating for a lone HMD without any devices in its tracking system.

### Installer

Prebuilt installers are attached to [GitHub releases](https://github.com/HK560/OpenVR-SpaceCalibrator-Next/releases). The installer is a single standalone `.exe` (English and Simplified Chinese) that bundles the application, the SteamVR driver and the Microsoft Visual C++ Redistributable. Space Calibrator Next uses its own SteamVR application key (`hk560.SpaceCalibratorNext`), driver folder (`drivers\01spacecalibratornext`), IPC pipe and registry keys, so it can coexist on disk with the original OpenVR Space Calibrator. **Important:** only enable one of the two drivers in SteamVR's add-on settings at a time—enabling both simultaneously will cause MinHook conflicts or double pose transformations. Settings and calibration profiles from older installations are not migrated; recalibrate after switching.

When you run it, it:

- automatically detects SteamVR (existing OpenVR runtime configuration, Steam registry entries, Steam library folders including all libraries listed in `libraryfolders.vdf`, and common locations on fixed drives);
- installs the application and copies the driver to `<SteamVR>\drivers\01spacecalibratornext`;
- offers a configuration page where you can change the install folder, edit or browse for the SteamVR folder, run auto-detection again, toggle enabling multiple drivers, toggle registering the dashboard overlay and toggle the desktop shortcut;
- registers the OpenVR manifest and enables `activateMultipleDrivers` through the installed application when SteamVR is ready (a warning is shown if the runtime is not ready yet);
- refuses to modify files while `vrserver.exe` or `vrmonitor.exe` is running.

The uninstaller removes the application, shortcuts and only the `drivers\01spacecalibratornext` folder. Calibration profiles and settings in the registry are kept.

Silent install switches (for deployment scripts):

```powershell
SpaceCalibratorNext-Setup-2.0.0.exe /S /STEAMVR="D:\SteamLibrary\steamapps\common\SteamVR" /LANG=2052 /D=C:\Program Files\Space Calibrator Next
```

- `/S` silent, `/D=<dir>` install folder (must be last), `/LANG=1033` English or `/LANG=2052` Simplified Chinese
- `/STEAMVR=<dir>` explicit SteamVR folder; otherwise auto-detection is used and the installer exits with code `2` if SteamVR is not found
- `/NODESKTOP`, `/NOMANIFEST`, `/NOMULTIDRIVERS` skip the corresponding options
- Exit code `3` means SteamVR (`vrserver.exe` or `vrmonitor.exe`) is running; `Uninstall.exe /S` silently uninstalls

### Building the installer

Prerequisites: Visual Studio 2022 with the C++ x64 build tools (`v143` toolset) and NSIS 3. The first build downloads the official Microsoft `vc_redist.x64.exe` into `build/cache` and verifies its Authenticode signature; it is then embedded in the installer.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_installer.ps1
```

Pass `-NsisPath <path\to\makensis.exe>` if NSIS is not in a standard location and `-Version 2.0.0` to override the version read from `Version.h`. The script runs the tests, builds both projects, stages the files, compiles the installer and writes `build\installer\SpaceCalibratorNext-Setup-<version>.exe` plus a `.sha256` file. Use `-SkipTests` or `-SkipBuild` to reuse existing results.

Installer end-to-end tests (silent install/uninstall, SteamVR auto-detection via Steam registry + new and legacy `libraryfolders.vdf` + `openvrpaths.vrpath`, custom directories, upgrade behavior, shortcuts, invalid paths, running-SteamVR guard) can be run against a built installer:

```powershell
powershell -ExecutionPolicy Bypass -File tests\installer_e2e.ps1 -InstallerPath build\installer\SpaceCalibratorNext-Setup-2.0.0.exe
```

The test temporarily uses mock SteamVR folders and restores the tester's Steam registry and `openvrpaths.vrpath` afterwards. Do not run it while a real Space Calibrator Next installation exists.

### GitHub Actions

The workflow `.github\workflows\build-installer.yml` runs on `windows-2022` when a `v*` tag is pushed (and can be started manually with `workflow_dispatch`). It installs NSIS, runs the C++ tests, builds both projects and the installer, runs the installer end-to-end test, uploads the installer and SHA256 as workflow artifacts, and for tags creates a GitHub Release with both files attached.

### Compiling your own build

Open `SpaceCalibratorNext.sln` in Visual Studio 2022 (v143 toolset) and build. MinHook is vendored under `lib/MinHook` and compiled directly into the driver, so no prebuilt hooking library is needed. There are no other external dependencies beyond the bundled `lib` files.

### The math

See [math.pdf](math.pdf) for details.
If you have some ideas for how to improve the calibration process, let me know!

The current implementation uses quaternion relative-rotation vector alignment with robust outlier rejection, a known-scale augmented translation solve, joint refinement, coverage/condition quality gates, and a single-stage sample collection. Calibration metrics (rotation/position residuals and inlier counts) are shown in the UI and written to the progress log.

Two calibration algorithms can be selected in the UI (the selection is persisted in profile settings):
- **Original**: the default solver described above.
- **Time-aligned (latency compensation)**: estimates the constant relative time offset between the reference and target tracking streams from rotation-trajectory consistency, interpolates the target pose to the aligned timestamps, and then runs the original solver. If the trajectory lacks enough excitation or the estimate is unreliable, it safely falls back to the original algorithm. This improves one-shot calibration for devices with higher pose latency (for example inside-out controllers), but drawing the figure-8 too fast still increases prediction and filtering errors, so move smoothly and at a moderate speed. The progress log and UI also show the estimated offset when this algorithm is applied.

### Continuous calibration

Continuous calibration is disabled by default and requires an existing valid calibration profile. Enable it in the UI only when a target device is rigidly mounted to the reference device; it refines small tracking drift incrementally and keeps the manual scale unchanged. Manual calibration and profile editing temporarily suspend continuous updates. Device bindings use device serial numbers and pause with a warning if the bound devices are missing.

### Tests

Pure math/profile/session/continuous-calibration tests plus controller integration tests with a simulated two-space VR environment (including driver-side transform composition) can be built and run from a Visual Studio developer environment:

```powershell
powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1
```

The script locates the installed Visual Studio C++ toolchain automatically and does not read or write the Windows registry. It builds three test executables: `calibration_math_tests.exe`, `calibration_feature_tests.exe`, and `calibration_integration_tests.exe`. When validating the app with real VR hardware, back up the `Config` value under `HKCU\Software\Classes\Local Settings\Software\SpaceCalibratorNext` (written via `HKEY_CURRENT_USER_LOCAL_SETTINGS`) before testing profile save/clear behavior.

Known limitation: the driver applies the manual `scale` to device positions before its world-from-driver translation; with `scale != 1` and a nonzero driver `vecWorldFromDriverTranslation`, manual calibration can carry a small constant translation bias. Continuous incremental updates remain exact for any scale. Keeping `scale = 1` avoids this limitation.
