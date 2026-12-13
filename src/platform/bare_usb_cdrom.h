#ifndef BARE_USB_CDROM_H
#define BARE_USB_CDROM_H

#include <charconv>
#include <cstdint>
#include <cstring>
#include <strings.h>

// IMGMOUNT reserves usbcdN (N starts at 1) for a Circle optical drive.
inline unsigned BareUsbCdromNumber (const char *pName)
{
	if (strncasecmp (pName, "usbcd", 5) != 0)
	{
		return 0;
	}

	unsigned nDevice = 0;
	const char *pStart = pName + 5;
	const char *pEnd = pStart + std::strlen (pStart);
	const auto Result = std::from_chars (pStart, pEnd, nDevice);
	return Result.ec == std::errc {} && Result.ptr == pEnd ? nDevice : 0;
}

constexpr unsigned BareUsbCdromSectorSize = 2048;
constexpr unsigned BareUsbCdromAudioSectorSize = 2352;
struct BareUsbCdromTrack {
	unsigned number;
	unsigned control;
	uint32_t start;
	uint32_t end;
};
struct BareUsbCdromTOC {
	unsigned count = 0;
	unsigned generation = 0;
	uint32_t leadout = 0;
	BareUsbCdromTrack tracks[99] {};
};
bool BareUsbCdromGetTOC (unsigned nDevice, BareUsbCdromTOC *pTOC);
bool BareUsbCdromReadAudio (unsigned nDevice, void *pBuffer, uint32_t nLBA, unsigned nBlocks);
int BareUsbCdromLength (unsigned nDevice, unsigned *pGeneration = nullptr);
bool BareUsbCdromRead (unsigned nDevice, void *pBuffer, int nOffset, int nBytes);
const char *BareUsbCdromLastError ();

#endif
