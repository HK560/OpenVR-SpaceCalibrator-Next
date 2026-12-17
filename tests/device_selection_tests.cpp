#include "DeviceSelection.h"

#include <iostream>
#include <string>
#include <vector>

namespace
{
	int g_failures = 0;

	void Check(bool condition, const std::string &message)
	{
		if (!condition)
		{
			std::cerr << "FAIL: " << message << "\n";
			++g_failures;
		}
	}

	std::vector<SelectableDevice> MakeStandardDevices()
	{
		std::vector<SelectableDevice> devices;
		devices.push_back({ 0, "lighthouse", "LHR-HMD-01" });
		devices.push_back({ 1, "lighthouse", "LHR-KNUCKLES-L01" });
		devices.push_back({ 2, "lighthouse", "LHR-KNUCKLES-R01" });
		devices.push_back({ 3, "oculus", "WMHD-QUEST-L01" });
		devices.push_back({ 4, "oculus", "WMHD-QUEST-R01" });
		return devices;
	}

	void TestStartupAutoSelectsBothRememberedDevices()
	{
		const std::vector<std::string> systems = { "oculus", "lighthouse" };
		const std::vector<SelectableDevice> devices = MakeStandardDevices();
		RememberedDevicesConfig config;
		config.rememberLastDevices = true;
		config.referenceTrackingSystem = "lighthouse";
		config.referenceDeviceSerial = "LHR-KNUCKLES-R01";
		config.targetTrackingSystem = "oculus";
		config.targetDeviceSerial = "WMHD-QUEST-R01";

		SpaceSelectionState state;
		std::string refSystem;
		std::string tgtSystem;
		ResolveTrackingSystemSelection(systems, config, false, state, refSystem, tgtSystem);
		SyncDeviceColumnSelection(devices, refSystem, config.rememberLastDevices,
			config.referenceTrackingSystem, config.referenceDeviceSerial, state.reference);
		SyncDeviceColumnSelection(devices, tgtSystem, config.rememberLastDevices,
			config.targetTrackingSystem, config.targetDeviceSerial, state.target);

		Check(refSystem == "lighthouse", "startup restores remembered reference tracking system");
		Check(tgtSystem == "oculus", "startup restores remembered target tracking system");
		Check(state.reference.selectedId == 2 && state.reference.selectedSerial == "LHR-KNUCKLES-R01",
			"startup auto-selects remembered reference device");
		Check(state.target.selectedId == 4 && state.target.selectedSerial == "WMHD-QUEST-R01",
			"startup auto-selects remembered target device");
	}

	void TestMissingDeviceRemainsUnselected()
	{
		const std::vector<std::string> systems = { "lighthouse", "oculus" };
		std::vector<SelectableDevice> devices = {
			{ 0, "lighthouse", "LHR-HMD-01" },
			{ 1, "lighthouse", "LHR-KNUCKLES-L01" },
			{ 3, "oculus", "WMHD-QUEST-L01" },
		};

		// 仅找到目标设备，未找到参考设备：参考必须保持 -1，不能回退选左手柄或首个设备。
		RememberedDevicesConfig config;
		config.rememberLastDevices = true;
		config.referenceTrackingSystem = "lighthouse";
		config.referenceDeviceSerial = "LHR-TRACKER-99";
		config.targetTrackingSystem = "oculus";
		config.targetDeviceSerial = "WMHD-QUEST-L01";

		SpaceSelectionState state;
		std::string refSystem;
		std::string tgtSystem;
		ResolveTrackingSystemSelection(systems, config, false, state, refSystem, tgtSystem);
		SyncDeviceColumnSelection(devices, refSystem, config.rememberLastDevices,
			config.referenceTrackingSystem, config.referenceDeviceSerial, state.reference);
		SyncDeviceColumnSelection(devices, tgtSystem, config.rememberLastDevices,
			config.targetTrackingSystem, config.targetDeviceSerial, state.target);

		Check(state.reference.selectedId == -1, "missing remembered reference stays unselected (-1)");
		Check(state.target.selectedId == 3, "found remembered target still auto-selects");

		// 两个都没找到（且无记忆时）均保持不选。
		config.targetDeviceSerial = "WMHD-MISSING";
		state.Reset();
		refSystem.clear();
		tgtSystem.clear();
		ResolveTrackingSystemSelection(systems, config, false, state, refSystem, tgtSystem);
		SyncDeviceColumnSelection(devices, refSystem, config.rememberLastDevices,
			config.referenceTrackingSystem, config.referenceDeviceSerial, state.reference);
		SyncDeviceColumnSelection(devices, tgtSystem, config.rememberLastDevices,
			config.targetTrackingSystem, config.targetDeviceSerial, state.target);

		Check(state.reference.selectedId == -1 && state.target.selectedId == -1,
			"when neither remembered device is found both remain unselected");
	}

	void TestDisabledMemoryLeavesDevicesUnselected()
	{
		const std::vector<std::string> systems = { "oculus", "lighthouse" };
		const std::vector<SelectableDevice> devices = MakeStandardDevices();
		RememberedDevicesConfig config;
		config.rememberLastDevices = false;
		config.referenceTrackingSystem = "lighthouse";
		config.referenceDeviceSerial = "LHR-KNUCKLES-R01";
		config.targetTrackingSystem = "oculus";
		config.targetDeviceSerial = "WMHD-QUEST-R01";

		SpaceSelectionState state;
		std::string refSystem;
		std::string tgtSystem;
		ResolveTrackingSystemSelection(systems, config, false, state, refSystem, tgtSystem);
		SyncDeviceColumnSelection(devices, refSystem, config.rememberLastDevices,
			config.referenceTrackingSystem, config.referenceDeviceSerial, state.reference);
		SyncDeviceColumnSelection(devices, tgtSystem, config.rememberLastDevices,
			config.targetTrackingSystem, config.targetDeviceSerial, state.target);

		Check(refSystem == "oculus" && tgtSystem == "lighthouse",
			"disabled memory does not force remembered tracking systems");
		Check(state.reference.selectedId == -1 && state.target.selectedId == -1,
			"disabled memory keeps both device columns unselected");
	}

	void TestDelayedAppearanceAndManualSelectionBehavior()
	{
		const std::vector<std::string> systems = { "lighthouse", "oculus" };
		std::vector<SelectableDevice> devices = {
			{ 0, "lighthouse", "LHR-HMD-01" },
			{ 3, "oculus", "WMHD-QUEST-L01" },
		};
		RememberedDevicesConfig config;
		config.rememberLastDevices = true;
		config.referenceTrackingSystem = "lighthouse";
		config.referenceDeviceSerial = "LHR-KNUCKLES-L01";
		config.targetTrackingSystem = "oculus";
		config.targetDeviceSerial = "WMHD-QUEST-L01";

		SpaceSelectionState state;
		std::string refSystem;
		std::string tgtSystem;
		ResolveTrackingSystemSelection(systems, config, false, state, refSystem, tgtSystem);
		SyncDeviceColumnSelection(devices, refSystem, config.rememberLastDevices,
			config.referenceTrackingSystem, config.referenceDeviceSerial, state.reference);
		SyncDeviceColumnSelection(devices, tgtSystem, config.rememberLastDevices,
			config.targetTrackingSystem, config.targetDeviceSerial, state.target);
		Check(state.reference.selectedId == -1, "delayed device initially unselected");

		// 1. 延迟上线：动态刷新应自动选中。
		devices.push_back({ 5, "lighthouse", "LHR-KNUCKLES-L01" });
		SyncDeviceColumnSelection(devices, refSystem, config.rememberLastDevices,
			config.referenceTrackingSystem, config.referenceDeviceSerial, state.reference);
		Check(state.reference.selectedId == 5 && state.reference.selectedSerial == "LHR-KNUCKLES-L01",
			"delayed appearance auto-selects remembered device");

		// 2. 用户手动改选其他设备：动态刷新不得抢回记忆设备。
		SelectDeviceManually(state.reference, 0, "LHR-HMD-01", refSystem);
		SyncDeviceColumnSelection(devices, refSystem, config.rememberLastDevices,
			config.referenceTrackingSystem, config.referenceDeviceSerial, state.reference);
		Check(state.reference.selectedId == 0 && state.reference.selectedSerial == "LHR-HMD-01",
			"dynamic sync preserves user manual selection");

		// 3. OpenVR 重连导致 ID 变化，但 serial 相同：按 serial 保持选中。
		devices[0].id = 9;
		SyncDeviceColumnSelection(devices, refSystem, config.rememberLastDevices,
			config.referenceTrackingSystem, config.referenceDeviceSerial, state.reference);
		Check(state.reference.selectedId == 9 && state.reference.selectedSerial == "LHR-HMD-01",
			"id reassignment tracks manual device by serial");

		// 4. 手选设备断开后，允许自动回退选中仍在场的记忆设备。
		devices.erase(devices.begin());
		SyncDeviceColumnSelection(devices, refSystem, config.rememberLastDevices,
			config.referenceTrackingSystem, config.referenceDeviceSerial, state.reference);
		Check(state.reference.selectedId == 5 && state.reference.selectedSerial == "LHR-KNUCKLES-L01",
			"disconnected manual selection falls back to remembered device");
	}

	void TestManualRefreshBehavior()
	{
		const std::vector<std::string> systems = { "lighthouse", "oculus" };
		std::vector<SelectableDevice> devices = MakeStandardDevices();
		RememberedDevicesConfig config;
		config.rememberLastDevices = true;
		config.referenceTrackingSystem = "lighthouse";
		config.referenceDeviceSerial = "LHR-KNUCKLES-R01";
		config.targetTrackingSystem = "oculus";
		config.targetDeviceSerial = "WMHD-QUEST-R01";

		SpaceSelectionState state;
		std::string refSystem = "lighthouse";
		std::string tgtSystem = "oculus";
		SelectDeviceManually(state.reference, 1, "LHR-KNUCKLES-L01", refSystem);
		SelectDeviceManually(state.target, 3, "WMHD-QUEST-L01", tgtSystem);

		// 开启记忆点击刷新：重新自动选中记忆设备。
		RefreshDeviceSelections(systems, devices, config, false, state, refSystem, tgtSystem);
		Check(state.reference.selectedId == 2 && state.target.selectedId == 4,
			"manual refresh with memory enabled selects remembered devices");

		// 开启记忆点击刷新且某个设备离线：该侧清为未选 (-1)。
		devices.pop_back(); // 移除 WMHD-QUEST-R01
		RefreshDeviceSelections(systems, devices, config, false, state, refSystem, tgtSystem);
		Check(state.reference.selectedId == 2 && state.target.selectedId == -1,
			"manual refresh leaves missing remembered device unselected");

		// 关闭记忆点击刷新：保持当前有效手选，若设备已断开则清为未选且不自动选中任何设备。
		devices = MakeStandardDevices();
		config.rememberLastDevices = false;
		SelectDeviceManually(state.reference, 1, "LHR-KNUCKLES-L01", refSystem);
		SelectDeviceManually(state.target, 3, "WMHD-QUEST-L01", tgtSystem);
		RefreshDeviceSelections(systems, devices, config, false, state, refSystem, tgtSystem);
		Check(state.reference.selectedId == 1 && state.target.selectedId == 3,
			"manual refresh with memory disabled keeps existing valid selection");

		devices.erase(devices.begin() + 3); // 移除 id=3 (WMHD-QUEST-L01)
		RefreshDeviceSelections(systems, devices, config, false, state, refSystem, tgtSystem);
		Check(state.reference.selectedId == 1 && state.target.selectedId == -1,
			"manual refresh with memory disabled clears disconnected device without fallback");
	}

	void TestPreserveExistingProfileSystems()
	{
		const std::vector<std::string> systems = { "lighthouse", "oculus", "vive" };
		RememberedDevicesConfig config;
		config.rememberLastDevices = true;
		config.referenceTrackingSystem = "vive";
		config.targetTrackingSystem = "lighthouse";

		SpaceSelectionState state;
		std::string refSystem = "lighthouse";
		std::string tgtSystem = "oculus";
		ResolveTrackingSystemSelection(systems, config, true, state, refSystem, tgtSystem);
		Check(refSystem == "lighthouse" && tgtSystem == "oculus",
			"preserveExistingSystems keeps active profile tracking systems intact");
	}

	void TestManualSystemSwitchNotOverriddenByAutoSync()
	{
		const std::vector<std::string> systems = { "lighthouse", "oculus", "vive" };
		RememberedDevicesConfig config;
		config.rememberLastDevices = true;
		config.referenceTrackingSystem = "lighthouse";
		config.targetTrackingSystem = "oculus";

		SpaceSelectionState state;
		std::string refSystem = "vive";
		std::string tgtSystem = "lighthouse";
		state.manualReferenceSystem = true;
		state.manualTargetSystem = true;

		ResolveTrackingSystemSelection(systems, config, false, state, refSystem, tgtSystem);
		Check(refSystem == "vive" && tgtSystem == "lighthouse",
			"manual tracking system switches are not pulled back to remembered systems");
	}

	void TestCrossSystemSerialIsolationAndEmptySystemFallback()
	{
		const std::vector<SelectableDevice> devices = {
			{ 1, "oculus", "SHARED-SER-01" },
			{ 2, "lighthouse", "LHR-OTHER-02" },
		};

		// 记忆设备属于 lighthouse，当前查看 oculus，即使 serial 相同也不得跨空间误选。
		DeviceColumnSelectionState oculusState;
		SyncDeviceColumnSelection(devices, "oculus", true, "lighthouse", "SHARED-SER-01", oculusState);
		Check(oculusState.selectedId == -1,
			"remembered serial from another tracking system does not match current system");

		// 记忆空间名缺失（兼容空值）时，允许按当前空间序列号匹配。
		DeviceColumnSelectionState fallbackState;
		SyncDeviceColumnSelection(devices, "oculus", true, "", "SHARED-SER-01", fallbackState);
		Check(fallbackState.selectedId == 1,
			"empty remembered tracking system falls back to matching serial in active system");
	}

	void TestSameIdReplacedByDifferentDeviceClearsOrFallsBack()
	{
		// 原选中的 (id=1, serial="SER-A") 断开，新设备 (id=1, serial="SER-B") 复用了相同 id。
		std::vector<SelectableDevice> devices = {
			{ 1, "lighthouse", "SER-B" },
			{ 2, "lighthouse", "SER-REMEMBERED" },
		};
		DeviceColumnSelectionState col;
		SelectDeviceManually(col, 1, "SER-A", "lighthouse");

		SyncDeviceColumnSelection(devices, "lighthouse", true, "lighthouse", "SER-REMEMBERED", col);
		Check(col.selectedId == 2 && col.selectedSerial == "SER-REMEMBERED",
			"reused id with different serial does not keep selecting new device");

		// 关闭记忆时，被同 ID 新设备顶替应直接清空为未选 (-1)。
		SelectDeviceManually(col, 1, "SER-A", "lighthouse");
		SyncDeviceColumnSelection(devices, "lighthouse", false, "lighthouse", "SER-REMEMBERED", col);
		Check(col.selectedId == -1 && col.selectedSerial.empty(),
			"reused id with memory disabled clears selection to -1");
	}

	void TestManualRefreshPreserveSystemsDifference()
	{
		const std::vector<std::string> systems = { "lighthouse", "oculus", "vive" };
		const std::vector<SelectableDevice> devices = {
			{ 1, "lighthouse", "LHR-1" },
			{ 2, "oculus", "OCU-2" },
			{ 3, "vive", "VIV-3" },
		};
		RememberedDevicesConfig config;
		config.rememberLastDevices = true;
		config.referenceTrackingSystem = "lighthouse";
		config.referenceDeviceSerial = "LHR-1";
		config.targetTrackingSystem = "oculus";
		config.targetDeviceSerial = "OCU-2";

		// 1. 未校准（preserveExistingSystems=false）：手动切过系统后点击刷新，应恢复记忆空间与设备。
		{
			SpaceSelectionState state;
			std::string refSystem = "vive";
			std::string tgtSystem = "lighthouse";
			state.manualReferenceSystem = true;
			state.manualTargetSystem = true;
			SelectDeviceManually(state.reference, 3, "VIV-3", refSystem);

			RefreshDeviceSelections(systems, devices, config, false, state, refSystem, tgtSystem);
			Check(refSystem == "lighthouse" && tgtSystem == "oculus",
				"manual refresh without validProfile resets manual system overrides to remembered spaces");
			Check(state.reference.selectedId == 1 && state.target.selectedId == 2,
				"manual refresh selects devices in restored remembered spaces");
		}

		// 2. 已有生效配置（preserveExistingSystems=true）：点击刷新保留当前生效追踪空间。
		{
			SpaceSelectionState state;
			std::string refSystem = "vive";
			std::string tgtSystem = "lighthouse";
			state.manualReferenceSystem = true;
			state.manualTargetSystem = true;

			RefreshDeviceSelections(systems, devices, config, true, state, refSystem, tgtSystem);
			Check(refSystem == "vive" && tgtSystem == "lighthouse",
				"manual refresh with preserveExistingSystems=true keeps active tracking systems");
		}
	}

	void TestSystemChangeAndClearDeviceSelections()
	{
		const std::vector<SelectableDevice> devices = {
			{ 1, "lighthouse", "LHR-1" },
			{ 1, "oculus", "OCU-1" },
		};
		SpaceSelectionState state;
		// 模拟从 lighthouse 切到 oculus，即使新空间存在相同 id=1 也必须清掉旧选中并按新空间重算。
		state.reference.lastTrackingSystem = "lighthouse";
		state.reference.selectedId = 1;
		state.reference.selectedSerial = ""; // 故意置空以验证是 activeSystem 切换检查而非 serial 比较触发清理

		SyncDeviceColumnSelection(devices, "oculus", false, "", "", state.reference);
		Check(state.reference.selectedId == -1 && state.reference.lastTrackingSystem == "oculus",
			"switching activeSystem clears prior selection even when new system reuses same id");

		state.manualReferenceSystem = true;
		SelectDeviceManually(state.reference, 1, "OCU-1", "oculus");
		SelectDeviceManually(state.target, 1, "LHR-1", "lighthouse");
		ClearDeviceSelections(state);
		Check(state.reference.selectedId == -1 && state.reference.selectedSerial.empty() && state.reference.lastTrackingSystem.empty(),
			"ClearDeviceSelections clears reference device state");
		Check(state.target.selectedId == -1 && state.target.selectedSerial.empty() && state.target.lastTrackingSystem.empty(),
			"ClearDeviceSelections clears target device state");
		Check(state.manualReferenceSystem,
			"ClearDeviceSelections preserves manual tracking system intent flag");
	}
}

int main()
{
	TestStartupAutoSelectsBothRememberedDevices();
	TestMissingDeviceRemainsUnselected();
	TestDisabledMemoryLeavesDevicesUnselected();
	TestDelayedAppearanceAndManualSelectionBehavior();
	TestManualRefreshBehavior();
	TestPreserveExistingProfileSystems();
	TestManualSystemSwitchNotOverriddenByAutoSync();
	TestCrossSystemSerialIsolationAndEmptySystemFallback();
	TestSameIdReplacedByDifferentDeviceClearsOrFallsBack();
	TestManualRefreshPreserveSystemsDifference();
	TestSystemChangeAndClearDeviceSelections();

	if (g_failures != 0)
	{
		std::cerr << g_failures << " device selection test(s) failed\n";
		return 1;
	}
	std::cout << "All device selection tests passed\n";
	return 0;
}
