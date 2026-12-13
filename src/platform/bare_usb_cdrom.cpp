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

bool BareUsbCdromGetTOC (unsigned nDevice, BareUsbCdromTOC *pTOC)
{
	if (pTOC == nullptr) return false;
	*pTOC = {};
	auto *pDrive = FindOpticalDrive (nDevice);
	if (pDrive == nullptr) return false;
	u8 bytes[804] {};
	const int nLength = pDrive->ReadOpticalTOC (bytes, sizeof bytes);
	if (nLength < 20) return false;
	const unsigned nTotal = (bytes[0] << 8 | bytes[1]) + 2u;
	const unsigned nCount = bytes[3];
	if (bytes[2] != 1 || nCount < 1 || nCount > 99
	    || nTotal != 4 + (nCount + 1) * 8 || nTotal > (unsigned) nLength) return false;
	uint32_t previous = 0;
	for (unsigned i = 0; i <= nCount; ++i)
	{
		const u8 *entry = bytes + 4 + i * 8;
		const uint32_t start = uint32_t (entry[4]) << 24 | uint32_t (entry[5]) << 16
			| uint32_t (entry[6]) << 8 | entry[7];
		if (entry[2] != (i == nCount ? 0xAA : i + 1)
		    || (i != 0 && start <= previous) || start > INT32_MAX / 2048u) return false;
		if (i != 0) pTOC->tracks[i - 1].end = start;
		if (i < nCount) pTOC->tracks[i] = {i + 1, unsigned (entry[1] & 15), start, 0};
		previous = start;
	}
	pTOC->count = nCount;
	pTOC->leadout = previous;
	pTOC->generation = pDrive->GetOpticalMediaGeneration ();
	LastError = "";
	return true;
}

int BareUsbCdromLength (unsigned nDevice, unsigned *pGeneration)
{
	BareUsbCdromTOC toc;
	if (BareUsbCdromGetTOC (nDevice, &toc))
	{
		if (pGeneration != nullptr) *pGeneration = toc.generation;
		return static_cast<int> (toc.leadout * BareUsbCdromSectorSize);
	}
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

bool BareUsbCdromReadAudio (unsigned nDevice, void *pBuffer, uint32_t nLBA, unsigned nBlocks)
{
	auto *pDrive = FindOpticalDrive (nDevice);
	if (pDrive == nullptr || pBuffer == nullptr || nBlocks == 0 || nBlocks > 8) return false;
	if (!pDrive->ReadOpticalAudio (pBuffer, nLBA, nBlocks))
	{
		LastError = "USB audio sector read failed; this drive must support digital audio extraction";
		return false;
	}
	return true;
}
