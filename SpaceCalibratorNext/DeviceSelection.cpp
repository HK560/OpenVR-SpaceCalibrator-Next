#include "DeviceSelection.h"

#include <algorithm>

namespace
{
	bool ContainsString(const std::vector<std::string> &items, const std::string &value)
	{
		return !value.empty() && std::find(items.begin(), items.end(), value) != items.end();
	}

	const SelectableDevice *FindDeviceByIdAndOptionalSerial(
		const std::vector<SelectableDevice> &devices,
		const std::string &activeSystem,
		int id,
		const std::string &serial)
	{
		if (id == -1)
			return nullptr;
		for (size_t i = 0; i < devices.size(); ++i)
		{
			const SelectableDevice &device = devices[i];
			if (device.trackingSystem == activeSystem && device.id == id)
			{
				if (serial.empty() || device.serial == serial)
					return &device;
			}
		}
		return nullptr;
	}

	const SelectableDevice *FindDeviceBySerial(
		const std::vector<SelectableDevice> &devices,
		const std::string &activeSystem,
		const std::string &serial)
	{
		if (serial.empty())
			return nullptr;
		for (size_t i = 0; i < devices.size(); ++i)
		{
			const SelectableDevice &device = devices[i];
			if (device.trackingSystem == activeSystem && device.serial == serial)
				return &device;
		}
		return nullptr;
	}

	void ClearColumnDevice(DeviceColumnSelectionState &columnState)
	{
		columnState.selectedId = -1;
		columnState.selectedSerial.clear();
	}
}

void ResolveTrackingSystemSelection(
	const std::vector<std::string> &trackingSystems,
	const RememberedDevicesConfig &config,
	bool preserveExistingSystems,
	SpaceSelectionState &selectionState,
	std::string &referenceTrackingSystem,
	std::string &targetTrackingSystem)
{
	if (trackingSystems.empty())
		return;

	const bool canOverrideRef =
		config.rememberLastDevices &&
		!selectionState.manualReferenceSystem &&
		(!preserveExistingSystems || referenceTrackingSystem.empty());

	if (canOverrideRef && ContainsString(trackingSystems, config.referenceTrackingSystem))
	{
		referenceTrackingSystem = config.referenceTrackingSystem;
	}
	else if (!ContainsString(trackingSystems, referenceTrackingSystem))
	{
		std::string fallback;
		if (referenceTrackingSystem.empty())
		{
			for (size_t i = 0; i < trackingSystems.size(); ++i)
			{
				if (trackingSystems[i] != targetTrackingSystem)
				{
					fallback = trackingSystems[i];
					break;
				}
			}
		}
		if (fallback.empty())
			fallback = trackingSystems[0];
		referenceTrackingSystem = fallback;
	}

	if (referenceTrackingSystem == targetTrackingSystem)
		targetTrackingSystem.clear();

	std::vector<std::string> targetSystems;
	for (size_t i = 0; i < trackingSystems.size(); ++i)
	{
		if (trackingSystems[i] != referenceTrackingSystem)
			targetSystems.push_back(trackingSystems[i]);
	}

	if (targetSystems.empty())
		return;

	const bool canOverrideTarget =
		config.rememberLastDevices &&
		!selectionState.manualTargetSystem &&
		(!preserveExistingSystems || targetTrackingSystem.empty());

	if (canOverrideTarget && ContainsString(targetSystems, config.targetTrackingSystem))
	{
		targetTrackingSystem = config.targetTrackingSystem;
	}
	else if (!ContainsString(targetSystems, targetTrackingSystem))
	{
		targetTrackingSystem = targetSystems[0];
	}
}

void SyncDeviceColumnSelection(
	const std::vector<SelectableDevice> &devices,
	const std::string &activeSystem,
	bool rememberLastDevices,
	const std::string &rememberedSystem,
	const std::string &rememberedSerial,
	DeviceColumnSelectionState &columnState)
{
	if (activeSystem.empty())
	{
		columnState.lastTrackingSystem.clear();
		ClearColumnDevice(columnState);
		return;
	}

	if (activeSystem != columnState.lastTrackingSystem)
	{
		columnState.lastTrackingSystem = activeSystem;
		ClearColumnDevice(columnState);
	}

	if (columnState.selectedId != -1)
	{
		const SelectableDevice *matched = FindDeviceByIdAndOptionalSerial(
			devices, activeSystem, columnState.selectedId, columnState.selectedSerial);
		if (!matched && !columnState.selectedSerial.empty())
		{
			// 兼容 OpenVR 设备重连后 ID 变化：按序列号重新定位同一设备。
			matched = FindDeviceBySerial(devices, activeSystem, columnState.selectedSerial);
		}

		if (matched)
		{
			columnState.selectedId = matched->id;
			columnState.selectedSerial = matched->serial;
			return;
		}

		ClearColumnDevice(columnState);
	}

	if (rememberLastDevices &&
		!rememberedSerial.empty() &&
		(rememberedSystem.empty() || rememberedSystem == activeSystem))
	{
		const SelectableDevice *remembered = FindDeviceBySerial(devices, activeSystem, rememberedSerial);
		if (remembered)
		{
			columnState.selectedId = remembered->id;
			columnState.selectedSerial = remembered->serial;
		}
	}
}

void SelectDeviceManually(
	DeviceColumnSelectionState &columnState,
	int deviceId,
	const std::string &serial,
	const std::string &activeSystem)
{
	columnState.selectedId = deviceId;
	columnState.selectedSerial = serial;
	columnState.lastTrackingSystem = activeSystem;
}

void RefreshDeviceSelections(
	const std::vector<std::string> &trackingSystems,
	const std::vector<SelectableDevice> &devices,
	const RememberedDevicesConfig &config,
	bool preserveExistingSystems,
	SpaceSelectionState &selectionState,
	std::string &referenceTrackingSystem,
	std::string &targetTrackingSystem)
{
	if (config.rememberLastDevices)
	{
		ClearColumnDevice(selectionState.reference);
		ClearColumnDevice(selectionState.target);
		if (!preserveExistingSystems)
		{
			selectionState.manualReferenceSystem = false;
			selectionState.manualTargetSystem = false;
		}
	}

	ResolveTrackingSystemSelection(
		trackingSystems,
		config,
		preserveExistingSystems,
		selectionState,
		referenceTrackingSystem,
		targetTrackingSystem);

	SyncDeviceColumnSelection(
		devices,
		referenceTrackingSystem,
		config.rememberLastDevices,
		config.referenceTrackingSystem,
		config.referenceDeviceSerial,
		selectionState.reference);

	SyncDeviceColumnSelection(
		devices,
		targetTrackingSystem,
		config.rememberLastDevices,
		config.targetTrackingSystem,
		config.targetDeviceSerial,
		selectionState.target);
}

void ClearDeviceSelections(SpaceSelectionState &selectionState)
{
	ClearColumnDevice(selectionState.reference);
	selectionState.reference.lastTrackingSystem.clear();
	ClearColumnDevice(selectionState.target);
	selectionState.target.lastTrackingSystem.clear();
}
