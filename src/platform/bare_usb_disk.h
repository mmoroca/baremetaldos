// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BARE_USB_DISK_H
#define BARE_USB_DISK_H

#include <cstddef>
#include <cstring>
#include <strings.h>

constexpr unsigned BareUsbDiskCount = 3; // Circle's USB:, USB2: and USB3: volumes

// USB1 (or USB:) names the first disk; an optional directory stays on it.
inline unsigned BareUsbDiskNumber(const char *path, const char **directory = nullptr)
{
	if (!path || strncasecmp(path, "USB", 3)) return 0;
	const char *tail = path + 3;
	unsigned number = 1;
	if (*tail >= '1' && *tail <= '3') number = unsigned(*tail++ - '0');
	if (*tail == ':') ++tail;
	else if (*tail && *tail != '/' && *tail != '\\') return 0;
	if (*tail && *tail != '/' && *tail != '\\') return 0;
	while (*tail == '/' || *tail == '\\') ++tail;
	if (directory) *directory = tail;
	return number;
}

inline const char *BareUsbDiskRoot(unsigned number)
{
	static const char *const roots[] = {"USB:/", "USB2:/", "USB3:/"};
	return number && number <= BareUsbDiskCount ? roots[number - 1] : nullptr;
}

bool BareUsbDiskMount(unsigned number);
bool BareUsbDiskPresent(unsigned number);
void BareUsbDiskRetain(unsigned number);
bool BareUsbDiskRelease(unsigned number);
bool BareUsbDiskShutdown();
const char *BareUsbDiskLastError();

class Program;
bool BareUsbDiskMountCommand(Program *program);

#endif
