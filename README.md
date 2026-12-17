# Space Calibrator Next

**English** | [简体中文](README.zh-CN.md)

Space Calibrator Next is a fork of [pushrax/OpenVR-SpaceCalibrator](https://github.com/pushrax/OpenVR-SpaceCalibrator) (MIT License). It is a SteamVR overlay application and driver add-on that aligns multiple VR tracking spaces, allowing devices from different tracking systems to be used together—for example, Oculus Touch controllers with Vive trackers.

## What's different from the original

| Area | Original OpenVR Space Calibrator | Space Calibrator Next |
| --- | --- | --- |
| Calibration solver | Original solver | Upgraded robust solver with outlier rejection, joint refinement, and coverage/condition quality gates |
| Latency handling | Not handled | Optional **Time-aligned** algorithm that estimates the relative time offset between tracking streams |
| Drift correction | Manual recalibration | **Continuous calibration** incrementally refines small drift for rigidly mounted devices |
| Interface | Original ImGui overlay | Redesigned flat UI with live speed/sample guidance, calibration metrics, and continuous-mode telemetry |
| Installer | Separate setup flow | Bilingual standalone installer (English / Simplified Chinese) bundling the app, driver, and VC++ Redistributable |
| Coexistence | — | Independent app key, driver folder, IPC pipe, and registry keys; can coexist on disk with the original (only enable one driver at a time) |

## Features

- **Better calibration algorithms**, including optional latency compensation.
- **Continuous calibration** that reduces drift over time.
- **Redesigned UI** with clear on-screen guidance.
- **Device identification** by LED blink or vibration.
- **One-click installer** with automatic SteamVR setup.
- **Bilingual** support (English / Simplified Chinese).

## Screenshots

| Space Calibration | Calibration Guidance |
| --- | --- |
| ![Space Calibration](docs/images/main-calibration.png) | ![Calibration Guidance](docs/images/calibration-guidance.png) |
| **Continuous Calibration** | **Advanced & Chaperone** |
| ![Continuous Calibration](docs/images/continuous-calibration.png) | ![Advanced & Chaperone](docs/images/advanced-chaperone.png) |

## Compatibility

- **Rift CV1 + Vive devices:** works very well with v2 (blue logo) trackers; controller wands and Index controllers work very well. V1 trackers (grey logo) have major IR interference issues.
- **Rift S, Quest, Windows MR, and other inside-out SLAM HMDs + Vive devices:** works well for limited movement (e.g., Beat Saber); extensive walking can introduce drift between systems.
- **Quest wireless streaming:** less stable and requires frequent recalibration; move slowly and use Slow/Very Slow calibration modes.
- **Non-Rift HMD + Touch controllers:** not supported, as the Oculus driver requires a Rift HMD.

See [math.pdf](math.pdf) for the mathematical details. Known limitation: with a manual `scale != 1` and a nonzero driver `vecWorldFromDriverTranslation`, manual calibration can carry a small constant translation bias; keep `scale = 1` to avoid it.

## Installation

Download the installer for the [latest release](https://github.com/HK560/OpenVR-SpaceCalibrator-Next/releases) and run it. The installer is a standalone `.exe` supporting English and Simplified Chinese. It:

- auto-detects SteamVR from OpenVR configuration, Steam registry entries, `libraryfolders.vdf`, and common fixed-drive locations;
- installs the application and copies the driver to `<SteamVR>\drivers\01spacecalibratornext`;
- lets you customize the install folder, SteamVR folder, multi-driver support, dashboard overlay registration, and desktop shortcut;
- registers the OpenVR manifest and enables `activateMultipleDrivers` once SteamVR is ready;
- refuses to modify files while `vrserver.exe` or `vrmonitor.exe` is running.

**Important:** only enable one of the two Space Calibrator drivers in SteamVR's add-on settings at a time. Profiles and settings from the original project are not migrated; recalibrate after switching. The uninstaller keeps calibration profiles and registry settings.

Silent install example:

```powershell
SpaceCalibratorNext-Setup-2.0.0.exe /S /STEAMVR="D:\SteamLibrary\steamapps\common\SteamVR" /LANG=2052 /D=C:\Program Files\Space Calibrator Next
```

- `/S` silent; `/D=<dir>` install directory (must be last); `/LANG=1033` English, `/LANG=2052` Simplified Chinese.
- `/STEAMVR=<dir>` explicit SteamVR path (exits with code `2` if auto-detection fails); `/NODESKTOP`, `/NOMANIFEST`, `/NOMULTIDRIVERS` skip the corresponding options.
- Exit code `3` means SteamVR is running; `Uninstall.exe /S` performs a silent uninstall.

## Usage

After a calibration profile exists, Space Calibrator Next runs in the background and applies it automatically whenever devices connect.

### 1. Copy chaperone/guardian bounds (first-time setup)

Use this step after changing your HMD play space or moving a sensor:

1. Start SteamVR with only devices from your HMD's tracking system powered on (for example, leave Vive trackers off for Rift).
2. Confirm your chaperone/guardian matches the real room.
3. Open **Space Calibrator Next** in the SteamVR dashboard overlay.
4. Click **Copy Chaperone Bounds to profile**.

#### Room bounds backup and restore

Copying bounds is not part of the calibration algorithm. It **backs up your SteamVR play-area bounds so they can be restored quickly after a space reset**. Copying stores three values from the current SteamVR session into the active calibration profile:

- the collision bounds geometry;
- the standing-zero pose relative to raw tracking space;
- the play-area size.

**When to back up:** during first-time setup, or after moving sensors or changing your HMD play space, once the SteamVR bounds match the real room. If you later redraw the bounds or correct the standing center and are happy with the result, copy again to overwrite the snapshot. **Do not copy while your current bounds are wrong**, or you will save the wrong bounds; fix them first.

**When to restore:**

- **Paste bounds now** (立即粘贴房间边界): after re-running room setup in SteamVR, after spatial drift, or when the HMD/tracker space relationship is disturbed and in-game boundaries are missing or misplaced, write the saved bounds, standing center, and play-area size back in one click instead of redrawing them.
- **Auto-paste bounds on geometry reset** (几何重置时自动粘贴房间边界): when enabled, applying the profile checks whether the live SteamVR bounds quad count differs from the snapshot (for example, SteamVR resets to empty bounds with a count of 0) and restores the snapshot automatically. Manual boundary tweaks do not change the quad count, so they are not overwritten.

Bounds snapshots are stored per calibration profile and are never updated automatically by calibration; they reflect only the moment you copied them.

### 2. Calibrate your devices

1. With SteamVR running, turn on your devices and open Space Calibrator Next in the dashboard overlay.
2. Select a device from the reference space on the left and a device from the target space on the right. Click **Identify selected devices** to blink or vibrate a device if you are unsure.
3. Hold the two devices together in one hand without letting them slip.
4. Click **Start Calibration**.
5. Slowly move and rotate your hand through as many orientations as possible; follow the on-screen speed and sample-quality guidance.
6. Calibration saves automatically. Turn on any remaining devices and they will be calibrated as they connect.

**Outside VR:** start SteamVR and unminimize the Space Calibrator Next window. This is required when calibrating a lone HMD with no devices in its tracking system.

### Calibration algorithms

- **Original:** default robust solver.
- **Time-aligned:** compensates for relative latency between tracking streams; falls back to Original automatically if estimation is unreliable. Move smoothly at moderate speed to get the best result.

### Continuous calibration

Disabled by default and requires an existing valid profile. Enable it only when a target device is rigidly mounted to the reference device. It incrementally refines small tracking drift without changing manual scale, and pauses while you manually calibrate or edit the profile.

## Building from source

Requirements: Visual Studio 2022 with the C++ x64 build tools (`v143` toolset), plus NSIS 3 for the installer. MinHook is vendored under `lib/MinHook`; no other external dependencies are needed.

Open `SpaceCalibratorNext.sln` to build the app and driver. To build and test the installer:

```powershell
powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1
powershell -ExecutionPolicy Bypass -File scripts\build_installer.ps1
powershell -ExecutionPolicy Bypass -File tests\installer_e2e.ps1 -InstallerPath build\installer\SpaceCalibratorNext-Setup-2.0.0.exe
```

The CI workflow (`.github\workflows\build-installer.yml`) runs on `v*` tags or `workflow_dispatch`, runs all tests, and publishes the installer to GitHub Releases.

## Community

- [Discord](https://discord.gg/m7g2Wyj)
- [Reddit](https://www.reddit.com/r/MixedVR/)
- [Upstream wiki](https://github.com/pushrax/OpenVR-SpaceCalibrator/wiki)
