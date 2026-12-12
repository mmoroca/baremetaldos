#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

#include <circle/devicenameservice.h>
#include <circle/usb/usbmassdevice.h>
#include "../../src/platform/bare_usb_cdrom.cpp"

static CDeviceNameService service;
static CUSBBulkOnlyMassStorageDevice drive;
static bool connected = true;
static unsigned capacity = 360000;
static unsigned failLBA = std::numeric_limits<unsigned>::max ();

CDeviceNameService *CDeviceNameService::Get () { return &service; }
CDevice *CDeviceNameService::GetDevice (const char *name, unsigned index, boolean block)
{
	assert (std::strcmp (name, "usbcd") == 0 && block);
	return connected && index == 1 ? &drive : nullptr;
}
unsigned CUSBBulkOnlyMassStorageDevice::GetOpticalBlockCount () { return capacity; }
unsigned CUSBBulkOnlyMassStorageDevice::GetOpticalMediaGeneration () { return 7; }
boolean CUSBBulkOnlyMassStorageDevice::ReadOpticalBlocks (void *buffer, u32 lba, unsigned blocks)
{
	assert (blocks > 0 && blocks <= 16);
	if (lba >= failLBA) return FALSE;
	auto *bytes = static_cast<unsigned char *> (buffer);
	for (unsigned i = 0; i < blocks * 2048; i++)
		bytes[i] = static_cast<unsigned char> (((lba * 2048u + i) * 13u + 7u) % 251u);
	return TRUE;
}

int main ()
{
	assert (BareUsbCdromNumber ("USBCD1") == 1);
	assert (BareUsbCdromNumber ("usbcd12") == 12);
	for (const char *name : {"", "usbcd", "usbcd0", "usbcd-1", "usbcd1.iso", "usbcd999999999999"})
		assert (BareUsbCdromNumber (name) == 0);
	assert (BareUsbCdromLength (1) == 360000 * 2048);
	assert (std::strlen (BareUsbCdromLastError ()) == 0);
	unsigned generation = 0;
	assert (BareUsbCdromLength (1, &generation) > 0 && generation == 7);
	assert (BareUsbCdromLength (2) == -1);
	assert (std::strstr (BareUsbCdromLastError (), "not detected"));
	capacity = 0;
	assert (BareUsbCdromLength (1) == -1);
	assert (std::strstr (BareUsbCdromLastError (), "not ready"));
	capacity = std::numeric_limits<unsigned>::max ();
	assert (BareUsbCdromLength (1) == -1);
	capacity = 360000;

	std::vector<unsigned char> data (35 * 2048 + 2, 0xA5);
	assert (BareUsbCdromRead (1, data.data () + 1, 21 * 2048, 35 * 2048));
	assert (data.front () == 0xA5 && data.back () == 0xA5);
	for (unsigned i = 0; i < 35 * 2048; i++)
		assert (data[i + 1] == ((21 * 2048u + i) * 13u + 7u) % 251u);
	failLBA = 37;
	assert (!BareUsbCdromRead (1, data.data () + 1, 21 * 2048, 35 * 2048));
	assert (!BareUsbCdromRead (1, data.data (), -2048, 2048));
	assert (!BareUsbCdromRead (1, data.data (), 1, 2048));
	assert (!BareUsbCdromRead (1, data.data (), 0, 2047));
	assert (!BareUsbCdromRead (1, nullptr, 0, 2048));
	connected = false;
	assert (!BareUsbCdromRead (1, data.data (), 0, 2048));
	std::puts ("USB CD-ROM read and failure checks passed");
}
