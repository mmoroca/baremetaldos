#ifndef BARE_USB_CDROM_H
#define BARE_USB_CDROM_H

#include <charconv>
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
int BareUsbCdromLength (unsigned nDevice, unsigned *pGeneration = nullptr);
bool BareUsbCdromRead (unsigned nDevice, void *pBuffer, int nOffset, int nBytes);
const char *BareUsbCdromLastError ();

#endif
