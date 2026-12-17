# Space Calibrator Next

[English](README.md) | **简体中文**

Space Calibrator Next 是基于 [pushrax/OpenVR-SpaceCalibrator](https://github.com/pushrax/OpenVR-SpaceCalibrator) 派生的项目（MIT 许可协议）。它是一款 SteamVR 叠加层应用与驱动插件，用于对齐多个 VR 追踪空间，让不同追踪系统的设备能够协同使用——例如将 Oculus Touch 控制器与 Vive 追踪器混用。

## 相比原项目的改造点

| 方面 | 原版 OpenVR Space Calibrator | Space Calibrator Next |
| --- | --- | --- |
| 校准求解器 | 原始求解器 | 升级版稳健求解器，支持离群点剔除、联合优化以及覆盖度/条件数质量门槛 |
| 延迟处理 | 未处理 | 可选的 **Time-aligned** 算法，估计追踪数据流之间的相对时间偏移并补偿 |
| 漂移修正 | 需要手动重新校准 | **持续校准**可为刚性固定的设备逐步修正轻微漂移 |
| 界面 | 原版 ImGui 叠加层 | 重新设计的扁平化界面，提供实时速度/采样引导、校准指标和持续校准遥测 |
| 安装程序 | 传统安装流程 | 双语独立安装程序（英语/简体中文），内置应用、驱动和 VC++ 运行库 |
| 共存能力 | — | 独立的应用键、驱动目录、IPC 管道和注册表键，可与原版在磁盘上共存（同一时间只能启用一个驱动） |

## 功能特点

- **更好的校准算法**，可选延迟补偿。
- **持续校准**，随时间推移自动减小漂移。
- **重新设计的界面**，提供清晰的实时引导。
- **设备识别**：支持 LED 闪烁或振动提示。
- **安装包一键安装**，自动配置 SteamVR。
- **双语支持**（英语 / 简体中文）。

## 界面截图

| 空间校准 | 校准引导 |
| --- | --- |
| ![空间校准](docs/images/main-calibration.png) | ![校准引导](docs/images/calibration-guidance.png) |
| **持续校准** | **高级设置与边界** |
| ![持续校准](docs/images/continuous-calibration.png) | ![高级设置与边界](docs/images/advanced-chaperone.png) |

## 兼容性

- **Rift CV1 + Vive 设备：** 搭配 v2（蓝色标志）追踪器效果很好；控制器手柄和 Index 控制器表现良好。v1 追踪器（灰色标志）存在严重红外干扰问题。
- **Rift S、Quest、Windows MR 等内向外 SLAM 头显 + Vive 设备：** 在移动范围较小的玩法中效果良好（如《Beat Saber》）；大量走动会在系统间引入漂移。
- **Quest 无线串流：** 稳定性较差，需要频繁重新校准；请缓慢移动并使用 Slow/Very Slow 校准模式。
- **非 Rift 头显 + Touch 控制器：** 不支持，因为 Oculus 驱动要求使用 Rift 头显。

数学原理详见 [math.pdf](math.pdf)。已知限制：当手动设置 `scale != 1` 且驱动的 `vecWorldFromDriverTranslation` 非零时，手动校准可能带有轻微恒定平移偏差；保持 `scale = 1` 可避免此问题。

## 如何安装

前往 [GitHub Releases](https://github.com/HK560/OpenVR-SpaceCalibrator-Next/releases) 下载最新版安装程序并运行。安装程序为独立 `.exe`，支持英语和简体中文，会：

- 根据 OpenVR 配置、Steam 注册表、`libraryfolders.vdf` 及常见固定磁盘路径自动检测 SteamVR；
- 安装应用程序，并将驱动复制到 `<SteamVR>\drivers\01spacecalibratornext`；
- 允许自定义安装目录、SteamVR 目录、多驱动支持、仪表盘叠加层注册和桌面快捷方式；
- 在 SteamVR 就绪后注册 OpenVR 清单并启用 `activateMultipleDrivers`；
- 当 `vrserver.exe` 或 `vrmonitor.exe` 正在运行时拒绝修改文件。

**重要：** 同一时间只能在 SteamVR 的插件设置中启用原版或本项目的其中一个驱动。原项目的配置和校准数据不会迁移；切换后请重新校准。卸载程序会保留校准配置和注册表设置。

静默安装示例：

```powershell
SpaceCalibratorNext-Setup-2.0.0.exe /S /STEAMVR="D:\SteamLibrary\steamapps\common\SteamVR" /LANG=2052 /D=C:\Program Files\Space Calibrator Next
```

- `/S` 静默安装；`/D=<dir>` 指定安装目录（必须为最后一个参数）；`/LANG=1033` 英语，`/LANG=2052` 简体中文。
- `/STEAMVR=<dir>` 显式指定 SteamVR 路径（自动检测失败时安装程序以代码 `2` 退出）；`/NODESKTOP`、`/NOMANIFEST`、`/NOMULTIDRIVERS` 跳过对应选项。
- 退出代码 `3` 表示 SteamVR 正在运行；`Uninstall.exe /S` 执行静默卸载。

## 如何使用

创建校准配置后，Space Calibrator Next 会在后台运行，并在设备连接时自动应用配置。

### 1. 复制 chaperone/guardian 边界（首次设置）

在更改头显游玩空间或移动传感器后，需要执行此步骤：

1. 启动 SteamVR，仅开启头显所属追踪系统的设备（例如使用 Rift 时先不要开启 Vive 追踪器）。
2. 确认 chaperone/guardian 与真实房间对齐。
3. 在 SteamVR 仪表盘叠加层中打开 **Space Calibrator Next**。
4. 点击 **复制当前房间边界到配置**（Copy Chaperone Bounds to profile）。

#### 房间边界备份与恢复

“复制房间边界”不是校准算法的一部分，它的作用是**备份 SteamVR 的游玩区域边界，以便在空间重置后快速恢复**。执行复制时会把当前 SteamVR 的三项数据存入当前校准配置：

- 房间碰撞边界几何（Collision Bounds）；
- 站立中心相对 Raw Tracking 空间的位姿（Standing Zero）；
- 游玩区域尺寸（Play Area Size）。

**何时备份：** 首次设置、移动传感器或更换头显游玩空间后，确认 SteamVR 边界与真实房间对齐时复制一次；之后手动重画边界或校正站立中心并确认满意后，可再次复制覆盖快照。**如果当前边界本身是错的，不要复制**，否则会把错误边界保存下来，应先修正再复制。

**何时恢复：**

- **立即粘贴房间边界**：在 SteamVR 重新设置房间、空间漂移或头显与追踪器空间关系打乱后，游戏内安全边界丢失或错位时，一键写回已保存的边界、站立中心和游玩区域，无需重新画边界。
- **几何重置时自动粘贴房间边界**：开启后，在应用配置时若检测到 SteamVR 实时边界的四边形数量与快照不一致（例如 SteamVR 重置为空白边界，数量变为 0），会自动恢复快照；手动微调边界不会改变四边形数量，因此不会被误覆盖。

边界快照按校准配置单独保存，且不会随校准自动更新，只反映复制那一刻的状态。

### 2. 校准设备

1. 保持 SteamVR 运行，开启设备，并在仪表盘叠加层中打开 Space Calibrator Next。
2. 在左侧参考空间选择一个设备，在右侧目标空间选择一个设备。如果不确定选中的是哪个设备，点击 **Identify selected devices** 让其闪烁或振动。
3. 将两个设备握在同一只手中，避免相对滑动。
4. 点击 **Start Calibration**。
5. 缓慢移动并旋转手部，尽量覆盖更多朝向，并参考界面上的速度与采样质量提示。
6. 校准完成后会自动保存。开启其余设备后，它们连接时会自动应用校准。

**在 VR 外使用：** 启动 SteamVR 后取消最小化 Space Calibrator Next 窗口即可。如果要校准没有同追踪系统设备的单独头显，必须使用这种方式。

### 校准算法

- **Original：** 默认的稳健求解器。
- **Time-aligned：** 补偿追踪数据流之间的相对延迟；估计不可靠时会自动回退到 Original。以中等速度平滑移动可获得最佳效果。

### 持续校准

默认关闭，且需要已有有效校准配置。仅当目标设备刚性固定在参考设备上时才建议启用。它会逐步修正轻微追踪漂移而不改变手动缩放值；手动校准或编辑配置期间会自动暂停。

## 从源码构建

环境要求：Visual Studio 2022（C++ x64 生成工具，`v143` 工具集），构建安装程序还需要 NSIS 3。MinHook 已内置于 `lib/MinHook`，无其他外部依赖。

打开 `SpaceCalibratorNext.sln` 即可构建应用和驱动。构建并测试安装程序：

```powershell
powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1
powershell -ExecutionPolicy Bypass -File scripts\build_installer.ps1
powershell -ExecutionPolicy Bypass -File tests\installer_e2e.ps1 -InstallerPath build\installer\SpaceCalibratorNext-Setup-2.0.0.exe
```

CI 工作流（`.github\workflows\build-installer.yml`）会在推送 `v*` 标签或手动触发 `workflow_dispatch` 时运行全部测试，并将安装程序发布至 GitHub Releases。

## 社区

- [Discord](https://discord.gg/m7g2Wyj)
- [Reddit](https://www.reddit.com/r/MixedVR/)
- [上游 Wiki](https://github.com/pushrax/OpenVR-SpaceCalibrator/wiki)
