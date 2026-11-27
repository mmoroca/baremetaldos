//
// bare_net.cpp
//
// BM-DOS - the network decisions that do not need a network.  See bare_net.h for
// why each of them is here instead of in kernel.cpp.
//
// This file is compiled twice, on purpose and by two different targets:
//
//   * the cross build, as part of the image;
//   * the host build, by `make check-net` (scripts/hostcheck/net_test.cpp), which
//     includes it **textually** after #defining BOOT_CONFIG_NET_WLAN_CONF, which
//     is the only way to answer a question about a file on a card without a card.
//
// So: no Circle here beyond <circle/types.h> for the u8/boolean types, no
// logger, no scheduler.  Everything this file has to say, it says by returning a
// string, and the caller writes it.
//
#include "bare_net.h"

#include <stdio.h>
#include <string.h>

// Circle's TNetDeviceType (include/circle/netdevice.h), repeated here as numbers
// because the host build has no Circle.
#define BARE_NET_ETHERNET	0
#define BARE_NET_WLAN		1

int BareNetDevice (void)
{
	// Is there a WLAN settings file?  That is the whole question, and it is asked
	// with fopen() because FatFs answers it on a mounted card and stat() is not
	// something this port depends on anywhere else.
	//
	// One open, one close: the same path the supplicant opens a few milliseconds
	// later, and a handle left on it would be a surprise in somebody else's code.
	FILE *pFile = fopen (BOOT_CONFIG_NET_WLAN_CONF, "r");
	const bool bHaveWlanConf = pFile != 0;
	if (pFile != 0)
	{
		fclose (pFile);
	}

	return bHaveWlanConf ? BARE_NET_WLAN : BARE_NET_ETHERNET;
}

const u8 *BareNetIPAddress (const TBootConfig *pConfig)
{
	return pConfig->bHaveIP ? pConfig->IPAddress : 0;
}

const u8 *BareNetNetMask (const TBootConfig *pConfig)
{
	return pConfig->bHaveNetMask ? pConfig->NetMask : 0;
}

const u8 *BareNetGateway (const TBootConfig *pConfig)
{
	return pConfig->bHaveGateway ? pConfig->Gateway : 0;
}

const char *BareNetDescribe (const TBootConfig *pConfig, unsigned nState,
			     const u8 *pAddress)
{
	// One buffer, because there is one caller at one moment of the boot.  Reused
	// rather than allocated so that this file has no failure path to document.
	static char Buffer[128];

	if (nState == BARE_NET_OFF)
	{
		// net = off is a decision, not a failure, and the line says so: the two
		// would otherwise read the same in a log, and only one of them is
		// something to fix.
		snprintf (Buffer, sizeof Buffer, "net: off (net = off in boot.conf)");

		return Buffer;
	}

	const char *pMode = pConfig->bHaveIP ? "fixed" : "DHCP";

	if (nState == BARE_NET_READY && pAddress != 0)
	{
		if (pConfig->bHaveIP)
		{
			// The address is the one written in the file, so printing it is not
			// news.  What *is* news is that it took: the link came up and it is
			// in use.  A fixed address that is wrong for the network (a network
			// does not answer ARP for it) still gets this line, and that is
			// correct - it is configured, not verified.
			snprintf (Buffer, sizeof Buffer,
				  "net: %s %u.%u.%u.%u up",
				  pMode, pAddress[0], pAddress[1], pAddress[2], pAddress[3]);
		}
		else
		{
			// ...whereas with DHCP the address is the news.
			snprintf (Buffer, sizeof Buffer,
				  "net: DHCP %u.%u.%u.%u up",
				  pAddress[0], pAddress[1], pAddress[2], pAddress[3]);
		}

		return Buffer;
	}

	// Not ready: the wait ran out.  Say what was being waited for, because the
	// two cases have different things to look at - a cable or a router for
	// DHCP, the address itself for a fixed one - and say that the boot goes on,
	// because the next question is always "and now what".
	snprintf (Buffer, sizeof Buffer,
		  "net: %s not up after boot wait; IPX will report no network", pMode);

	return Buffer;
}
