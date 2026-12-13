#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <fstream>
#include <string>
#include <vector>

#include <circle/devicenameservice.h>
#include <circle/usb/usbmassdevice.h>
#include "../../src/platform/bare_usb_cdrom.cpp"

static CDeviceNameService service;
static CUSBBulkOnlyMassStorageDevice drive;
static bool connected = true;
static unsigned capacity = 360000;
static unsigned failLBA = std::numeric_limits<unsigned>::max ();
static std::vector<unsigned char> tocBytes;

CDeviceNameService *CDeviceNameService::Get () { return &service; }
CDevice *CDeviceNameService::GetDevice (const char *name, unsigned index, boolean block)
{
	assert (std::strcmp (name, "usbcd") == 0 && block);
	return connected && index == 1 ? &drive : nullptr;
}
unsigned CUSBBulkOnlyMassStorageDevice::GetOpticalBlockCount () { return capacity; }
unsigned CUSBBulkOnlyMassStorageDevice::GetOpticalMediaGeneration () { return 7; }
int CUSBBulkOnlyMassStorageDevice::ReadOpticalTOC (void *buffer, unsigned size) {
	if (tocBytes.empty ()) return -1;
	assert (tocBytes.size () <= size);
	std::memcpy (buffer, tocBytes.data (), tocBytes.size ());
	return static_cast<int> (tocBytes.size ());
}
boolean CUSBBulkOnlyMassStorageDevice::ReadOpticalAudio (void *buffer, u32, unsigned blocks) {
	auto *bytes = static_cast<unsigned char *> (buffer);
	for (unsigned i = 0; i < blocks * 2352; i += 4) {
		bytes[i] = 0x34; bytes[i+1] = 0x12; bytes[i+2] = 0xCC; bytes[i+3] = 0xED;
	}
	return true;
}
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
	connected = true;
	tocBytes.assign (28, 0);
	tocBytes[1] = 26; tocBytes[2] = 1; tocBytes[3] = 2;
	tocBytes[5] = 0x14; tocBytes[6] = 1; // data track at LBA 0
	tocBytes[13] = 0x10; tocBytes[14] = 2; tocBytes[19] = 10;
	tocBytes[21] = 0x10; tocBytes[22] = 0xAA; tocBytes[27] = 20;
	BareUsbCdromTOC toc;
	assert (BareUsbCdromGetTOC (1, &toc));
	assert (toc.count == 2 && toc.leadout == 20 && toc.generation == 7);
	assert (toc.tracks[0].control == 4 && toc.tracks[0].end == 10);
	assert (toc.tracks[1].control == 0 && toc.tracks[1].start == 10);
	assert (BareUsbCdromLength (1) == 20 * 2048);
	tocBytes[27] = 10; // overlapping/empty final track is malformed
	assert (!BareUsbCdromGetTOC (1, &toc));
	tocBytes[27] = 20; tocBytes[1] = 34; // truncated response
	assert (!BareUsbCdromGetTOC (1, &toc));
	tocBytes.clear ();
	std::vector<unsigned char> audio (2352);
	assert (BareUsbCdromReadAudio (1, audio.data (), 10, 1));
	assert (audio[0] == 0x34 && audio[1] == 0x12 && audio[2] == 0xCC && audio[3] == 0xED);
	assert (!BareUsbCdromReadAudio (1, audio.data (), 0, 9));
	// Captured standard-format TOC from the user's USBODE Quake disc.
	std::ifstream fixture ("scripts/hostcheck/fixtures/usbode-quake-toc.txt");
	assert (fixture);
	std::string value;
	while (fixture >> value) tocBytes.push_back (static_cast<unsigned char> (std::stoul (value, nullptr, 16)));
	assert (BareUsbCdromGetTOC (1, &toc));
	assert (toc.count == 11 && toc.leadout == 278036);
	assert (toc.tracks[0].control & 4);
	assert (toc.tracks[1].number == 2 && toc.tracks[1].start == 12695 && toc.tracks[1].end == 35840);
	assert (!(toc.tracks[1].control & 4));
	std::puts ("USB CD-ROM read and failure checks passed");
}
