//
// net_test.cpp - host tests for src/platform/bare_net.{h,cpp}
//
//   make check-net
//
#include <cstdio>
#include <cstring>

#define BOOT_CONFIG_NET_WLAN_CONF	"wpa_supplicant.conf"
#include "../../src/platform/bare_net.cpp"

namespace {

unsigned s_nErrors = 0;

void Check (bool bOk, const char *pWhat)
{
	if (bOk)
	{
		printf ("  ok   %s\n", pWhat);
	}
	else
	{
		printf ("  FALLA %s\n", pWhat);
		s_nErrors++;
	}
}

} // namespace

int main (void)
{
	printf ("check-net: network device selection and address policy\n");

	// 1. Device selection from card file presence.
	remove (BOOT_CONFIG_NET_WLAN_CONF);
	Check (BareNetDevice () == BARE_NET_DEVICE_ETHERNET,
	       "sin wpa_supplicant.conf -> Ethernet");

	{
		FILE *pFile = fopen (BOOT_CONFIG_NET_WLAN_CONF, "w");
		if (pFile != nullptr)
		{
			fputs ("country=ES\n", pFile);
			fclose (pFile);
		}
	}
	Check (BareNetDevice () == BARE_NET_DEVICE_WLAN,
	       "con wpa_supplicant.conf -> WLAN");
	remove (BOOT_CONFIG_NET_WLAN_CONF);

	// 2. DHCP mode: all three address pointers must be null.
	TBootConfig Cfg;
	memset (&Cfg, 0, sizeof Cfg);
	Check (BareNetIPAddress (&Cfg) == nullptr, "DHCP -> IP nula");
	Check (BareNetNetMask (&Cfg) == nullptr, "DHCP -> netmask nula");
	Check (BareNetGateway (&Cfg) == nullptr, "DHCP -> gateway nulo");

	// 3. Static IP without explicit netmask: must fall back to 255.255.255.0
	//    (never null, because CNetSubSystem calls SetNetMask unconditionally).
	Cfg.bHaveIP = true;
	Cfg.IPAddress[0] = 192; Cfg.IPAddress[1] = 168;
	Cfg.IPAddress[2] = 1;   Cfg.IPAddress[3] = 50;
	const u8 *pMask = BareNetNetMask (&Cfg);
	Check (BareNetIPAddress (&Cfg) == Cfg.IPAddress, "IP fija devuelve direccion");
	Check (pMask != nullptr && pMask[0] == 255 && pMask[1] == 255 && pMask[2] == 255 && pMask[3] == 0,
	       "IP fija sin netmask usa 255.255.255.0 por defecto");
	Check (BareNetGateway (&Cfg) == nullptr, "IP fija sin gateway devuelve nulo");

	// 4. Static IP with explicit netmask and gateway.
	Cfg.bHaveNetMask = true;
	Cfg.NetMask[0] = 255; Cfg.NetMask[1] = 255; Cfg.NetMask[2] = 0; Cfg.NetMask[3] = 0;
	Cfg.bHaveGateway = true;
	Cfg.Gateway[0] = 192; Cfg.Gateway[1] = 168; Cfg.Gateway[2] = 1; Cfg.Gateway[3] = 1;
	Check (BareNetNetMask (&Cfg) == Cfg.NetMask, "IP fija con netmask usa la del fichero");
	Check (BareNetGateway (&Cfg) == Cfg.Gateway, "IP fija con gateway usa el del fichero");

	// 5. Log line formatting.
	const u8 Addr[4] = { 192, 168, 1, 77 };
	TBootConfig DhcpCfg;
	memset (&DhcpCfg, 0, sizeof DhcpCfg);

	Check (strcmp (BareNetDescribe (&DhcpCfg, BARE_NET_OFF, nullptr),
		       "net: off (net = off in boot.conf)") == 0,
	       "describe net = off");
	Check (strcmp (BareNetDescribe (&DhcpCfg, BARE_NET_READY, Addr),
		       "net: DHCP 192.168.1.77 up") == 0,
	       "describe DHCP up");
	Check (strcmp (BareNetDescribe (&Cfg, BARE_NET_READY, Addr),
		       "net: fixed 192.168.1.77 up") == 0,
	       "describe fixed up");
	Check (strcmp (BareNetDescribe (&DhcpCfg, BARE_NET_NOT_READY, nullptr),
		       "net: DHCP not up after boot wait") == 0,
	       "describe DHCP not up");
	Check (strcmp (BareNetDescribe (&Cfg, BARE_NET_NOT_READY, nullptr),
		       "net: fixed not up after boot wait") == 0,
	       "describe fixed not up");
	Check (strcmp (BareNetDescribe (&DhcpCfg, BARE_NET_STARTING, nullptr),
		       "net: DHCP starting in background") == 0,
	       "describe DHCP starting in background");
	Check (strcmp (BareNetDescribe (&Cfg, BARE_NET_STARTING, nullptr),
		       "net: fixed starting in background") == 0,
	       "describe fixed starting in background");

	// 6. PetSis status panel network field formatting.
	Check (strcmp (BareNetPanel (FALSE, FALSE, FALSE, nullptr), "  net off") == 0,
	       "panel net off");
	Check (strcmp (BareNetPanel (TRUE, FALSE, FALSE, nullptr), "  net ...") == 0,
	       "panel net connecting (no link)");
	Check (strcmp (BareNetPanel (TRUE, FALSE, TRUE, nullptr), "  net DHCP...") == 0,
	       "panel net link up waiting DHCP");
	Check (strcmp (BareNetPanel (TRUE, FALSE, TRUE, nullptr, TRUE), "  net ...") == 0,
	       "panel net static IP bringing link up does not say DHCP");
	Check (strcmp (BareNetPanel (TRUE, TRUE, TRUE, Addr), "  net 192.168.1.77") == 0,
	       "panel net connected with IPv4");
	Check (strcmp (BareNetPanel (TRUE, TRUE, TRUE, nullptr), "  net DHCP...") == 0,
	       "panel net running without address falls back safely");

	printf ("\n%u fallos\n", s_nErrors);
	return s_nErrors == 0 ? 0 : 1;
}
