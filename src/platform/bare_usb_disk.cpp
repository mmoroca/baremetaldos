// SPDX-License-Identifier: GPL-3.0-or-later
// FatFs owns partition discovery and FAT12/16/32 access, independently of SD:.
#include "bare_usb_disk.h"
#include <circle/device.h>
#include <circle/devicenameservice.h>
#include <fatfs/ff.h>
#include <cstdio>

namespace {
struct Volume {
	FATFS fs {};
	CDevice *device = nullptr;
	CDevice::TRegistrationHandle removal = nullptr;
	unsigned users = 0;
	bool mounted = false;
};
Volume volumes[BareUsbDiskCount];
const char *error = "";

void Removed(CDevice *, void *context)
{
	// Removal may happen outside the emulator task; do not enter FatFs here.
	auto &volume = *static_cast<Volume *>(context);
	volume.device = nullptr;
	volume.removal = nullptr;
}

void Forget(unsigned number)
{
	auto &volume = volumes[number - 1];
	f_mount(nullptr, BareUsbDiskRoot(number), 0);
	if (volume.device && volume.removal)
		volume.device->UnregisterRemovedHandler(volume.removal);
	volume = {};
}

bool Sync(unsigned number)
{
	if (f_syncfs(BareUsbDiskRoot(number)) == FR_OK) return true;
	error = "USB filesystem flush failed; keep the drive connected and retry";
	return false;
}
}

bool BareUsbDiskMount(unsigned number)
{
	if (!BareUsbDiskRoot(number)) { error = "Use USB1, USB2 or USB3"; return false; }
	auto &volume = volumes[number - 1];
	auto *device = CDeviceNameService::Get()->GetDevice("umsd", number, true);
	if (volume.mounted && volume.device && volume.device == device) return true;
	if (volume.users) {
		error = "USB drive was removed; unmount its DOS drives before mounting a replacement";
		return false;
	}
	if (volume.mounted) Forget(number);
	if (!device) { error = "USB disk was not detected; connect it before boot"; return false; }
	volume.device = device;
	volume.removal = device->RegisterRemovedHandler(Removed, &volume);
	const FRESULT result = f_mount(&volume.fs, BareUsbDiskRoot(number), 1);
	if (result != FR_OK) {
		Forget(number);
		error = result == FR_NO_FILESYSTEM
			? "No FAT12, FAT16 or FAT32 filesystem found on this USB disk"
			: "Could not read the USB disk or its FAT filesystem";
		return false;
	}
	volume.mounted = true;
	error = "";
	return true;
}

bool BareUsbDiskPresent(unsigned number)
{
	return BareUsbDiskRoot(number)
		&& CDeviceNameService::Get()->GetDevice("umsd", number, true) != nullptr;
}

void BareUsbDiskRetain(unsigned number)
{
	if (BareUsbDiskRoot(number)) ++volumes[number - 1].users;
}

bool BareUsbDiskRelease(unsigned number)
{
	if (!BareUsbDiskRoot(number)) return false;
	auto &volume = volumes[number - 1];
	if (!volume.mounted) return true;
	if (volume.users > 1) { --volume.users; return true; }
	// A removed device can be detached logically, but cannot be flushed.
	if (volume.device && !Sync(number)) return false;
	Forget(number);
	return true;
}

bool BareUsbDiskShutdown()
{
	bool ok = std::fflush(nullptr) == 0;
	for (unsigned number = 1; number <= BareUsbDiskCount; ++number) {
		if (!volumes[number - 1].mounted) continue;
		if (!volumes[number - 1].device || !Sync(number)) ok = false;
		Forget(number);
	}
	return ok;
}

const char *BareUsbDiskLastError() { return error; }
