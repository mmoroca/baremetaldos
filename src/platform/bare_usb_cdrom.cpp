#include "bare_usb_cdrom.h"

#include <circle/devicenameservice.h>
#include <circle/usb/usbmassdevice.h>

#include <algorithm>
#include <limits>

namespace {
const char *LastError = "";

CUSBBulkOnlyMassStorageDevice *FindOpticalDrive (unsigned nDevice)
{
	return static_cast<CUSBBulkOnlyMassStorageDevice *> (
		CDeviceNameService::Get ()->GetDevice ("usbcd", nDevice, TRUE));
}

} // namespace

int BareUsbCdromLength (unsigned nDevice, unsigned *pGeneration)
{
	auto *pDrive = FindOpticalDrive (nDevice);
	LastError = pDrive == nullptr ? "USB optical drive was not detected at boot" : "";
	const unsigned nBlocks = pDrive != nullptr ? pDrive->GetOpticalBlockCount () : 0;
	if (pGeneration != nullptr)
		*pGeneration = pDrive != nullptr ? pDrive->GetOpticalMediaGeneration () : 0;
	if (nBlocks == 0 || nBlocks > std::numeric_limits<int>::max () / BareUsbCdromSectorSize)
	{
		if (pDrive != nullptr)
			LastError = nBlocks == 0 ? "USB drive is not ready or has no 2048-byte data disc"
				: "USB disc exceeds the supported size";
		return -1;
	}
	return static_cast<int> (nBlocks * BareUsbCdromSectorSize);
}

bool BareUsbCdromRead (unsigned nDevice, void *pBuffer, int nOffset, int nBytes)
{
	if (nOffset < 0 || nBytes <= 0 || pBuffer == nullptr
	    || nOffset % static_cast<int> (BareUsbCdromSectorSize) != 0
	    || nBytes % static_cast<int> (BareUsbCdromSectorSize) != 0)
	{
		return false;
	}

	auto *pDrive = FindOpticalDrive (nDevice);
	if (pDrive == nullptr)
	{
		LastError = "USB optical drive was not detected at boot";
		return false;
	}

	auto *pDest = static_cast<u8 *> (pBuffer);
	unsigned nLBA = static_cast<unsigned> (nOffset) / BareUsbCdromSectorSize;
	unsigned nBlocks = static_cast<unsigned> (nBytes) / BareUsbCdromSectorSize;
	while (nBlocks != 0)
	{
		// Keep each synchronous bulk transfer within the host's limits.
		const unsigned nChunk = std::min (nBlocks, 16u);
		if (!pDrive->ReadOpticalBlocks (pDest, nLBA, nChunk))
		{
			LastError = "USB sector read failed; retry mounting after the drive is ready";
			return false;
		}
		nLBA += nChunk;
		nBlocks -= nChunk;
		pDest += nChunk * BareUsbCdromSectorSize;
	}
	LastError = "";
	return true;
}

const char *BareUsbCdromLastError ()
{
	return LastError;
}
