#pragma once

#include <string>
#include <vector>

struct SelectableDevice
{
	int id = -1;
	std::string trackingSystem;
	std::string serial;
};

struct RememberedDevicesConfig
{
	bool rememberLastDevices = true;
	std::string referenceTrackingSystem;
	std::string referenceDeviceSerial;
	std::string targetTrackingSystem;
	std::string targetDeviceSerial;
};

struct DeviceColumnSelectionState
{
	int selectedId = -1;
	std::string selectedSerial;
	std::string lastTrackingSystem;
};

struct SpaceSelectionState
{
	bool manualReferenceSystem = false;
	bool manualTargetSystem = false;
	DeviceColumnSelectionState reference;
	DeviceColumnSelectionState target;

	void Reset()
	{
		manualReferenceSystem = false;
		manualTargetSystem = false;
		reference = DeviceColumnSelectionState();
		target = DeviceColumnSelectionState();
	}
};

// 解析当前应选中的参考与目标追踪空间；在未手动覆盖且未保护已有配置时优先恢复记忆空间。
void ResolveTrackingSystemSelection(
	const std::vector<std::string> &trackingSystems,
	const RememberedDevicesConfig &config,
	bool preserveExistingSystems,
	SpaceSelectionState &selectionState,
	std::string &referenceTrackingSystem,
	std::string &targetTrackingSystem);

// 同步单侧设备列表选中状态：支持按 serial 追踪重连设备，开启记忆时自动匹配上次设备，未找到保持未选（-1）。
void SyncDeviceColumnSelection(
	const std::vector<SelectableDevice> &devices,
	const std::string &activeSystem,
	bool rememberLastDevices,
	const std::string &rememberedSystem,
	const std::string &rememberedSerial,
	DeviceColumnSelectionState &columnState);

// 记录用户显式点击选中的设备，避免后续动态刷新抢占用户手动选择。
void SelectDeviceManually(
	DeviceColumnSelectionState &columnState,
	int deviceId,
	const std::string &serial,
	const std::string &activeSystem);

// 手动触发刷新设备列表时重新解析追踪空间与双侧设备选中状态。
void RefreshDeviceSelections(
	const std::vector<std::string> &trackingSystems,
	const std::vector<SelectableDevice> &devices,
	const RememberedDevicesConfig &config,
	bool preserveExistingSystems,
	SpaceSelectionState &selectionState,
	std::string &referenceTrackingSystem,
	std::string &targetTrackingSystem);

// 仅清空双侧设备选中状态及所属空间缓存（保留手动切换追踪空间的意图标记）。
void ClearDeviceSelections(SpaceSelectionState &selectionState);
