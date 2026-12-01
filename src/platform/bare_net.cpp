//
// bare_net.cpp
//
// BM-DOS - host-testable network configuration helpers.
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#include "bare_net.h"

#include <cstdio>

namespace {

// Fallback /24 netmask used only when boot.conf provides `ip =` without `netmask =`.
constexpr u8 DefaultStaticNetMask[4] = { 255, 255, 255, 0 };

} // namespace

int BareNetDevice (void)
{
	FILE *pFile = fopen (BOOT_CONFIG_NET_WLAN_CONF, "r");
	if (pFile != nullptr)
	{
		fclose (pFile);
		return BARE_NET_DEVICE_WLAN;
	}

	return BARE_NET_DEVICE_ETHERNET;
}

const u8 *BareNetIPAddress (const TBootConfig *pConfig)
{
	if (pConfig == nullptr || !pConfig->bHaveIP)
	{
		return nullptr;
	}

	return pConfig->IPAddress;
}

const u8 *BareNetNetMask (const TBootConfig *pConfig)
{
	if (pConfig == nullptr || !pConfig->bHaveIP)
	{
		return nullptr;
	}

	return pConfig->bHaveNetMask ? pConfig->NetMask : DefaultStaticNetMask;
}

const u8 *BareNetGateway (const TBootConfig *pConfig)
{
	if (pConfig == nullptr || !pConfig->bHaveIP || !pConfig->bHaveGateway)
	{
		return nullptr;
	}

	return pConfig->Gateway;
}

const char *BareNetDescribe (const TBootConfig *pConfig, unsigned nState,
			     const u8 *pAddress)
{
	static char Buffer[128];

	if (nState == BARE_NET_OFF)
	{
		snprintf (Buffer, sizeof Buffer, "net: off (net = off in boot.conf)");
		return Buffer;
	}

	const bool bStatic = pConfig != nullptr && pConfig->bHaveIP;
	const char *pMode = bStatic ? "fixed" : "DHCP";

	if (nState == BARE_NET_READY && pAddress != nullptr)
	{
		snprintf (Buffer, sizeof Buffer, "net: %s %u.%u.%u.%u up",
			  pMode,
			  static_cast<unsigned> (pAddress[0]),
			  static_cast<unsigned> (pAddress[1]),
			  static_cast<unsigned> (pAddress[2]),
			  static_cast<unsigned> (pAddress[3]));
		return Buffer;
	}

	if (nState == BARE_NET_STARTING)
	{
		snprintf (Buffer, sizeof Buffer, "net: %s starting in background", pMode);
		return Buffer;
	}

	snprintf (Buffer, sizeof Buffer, "net: %s not up after boot wait", pMode);
	return Buffer;
}

const char *BareNetPanel (boolean bEnabled, boolean bRunning, boolean bLinkUp,
			  const u8 *pAddress, boolean bStatic)
{
	static char Buffer[32];

	if (!bEnabled)
	{
		return "  net off";
	}

	if (bRunning && pAddress != nullptr)
	{
		snprintf (Buffer, sizeof Buffer, "  net %u.%u.%u.%u",
			  static_cast<unsigned> (pAddress[0]),
			  static_cast<unsigned> (pAddress[1]),
			  static_cast<unsigned> (pAddress[2]),
			  static_cast<unsigned> (pAddress[3]));
		return Buffer;
	}

	if (bLinkUp && !bStatic)
	{
		return "  net DHCP...";
	}

	return "  net ...";
}
