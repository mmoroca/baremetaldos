//
// net_test.cpp
//
// BM-DOS - src/platform/bare_net.cpp, on the host, with the files a card can
// actually have.  A table, like bootconf_test.cpp: adding a case is one line.
//
// Why it exists: the network cannot be exercised here (no board, no cable, no
// circle-stdlib in the checkout, third_party/ is fetched by scripts/setup.sh).
// What *can* be exercised is the part that decides - which device, which
// address - and that part is exactly the part where a mistake costs a boot on
// the user's board and a round trip through a photograph of a screen.
//
// What this proves:
//   * wpa_supplicant.conf present -> WLAN tried first, absent -> Ethernet tried
//     first, and in both cases Circle's NetDeviceTypeAny as the fallback (so a
//     card that is wrong about itself still gets a network);
//   * `ip =` -> the four bytes are handed to Circle, byte for byte, in the order
//     written; no `ip =` -> a null pointer, which is what Circle reads as "use
//     DHCP";
//   * netmask and gateway are optional and independently optional;
//   * the log line says the right thing in all three states, including the
//     address DHCP handed out and the two different "not up" cases.
//
// What it cannot prove, and says so: that Circle accepts these values. That is
// the cross build's job, and the first boot's.
//
//   make check-net
//
#include <cstdio>
#include <cstring>
#include <cstdlib>

// The file this asks about.  Relative, because the Makefile target runs this
// with build/net as the working directory - the same trick bootconf_test uses
// for BOOT_CONFIG, and for the same reason: the code under test has no
// parameter for "which file", and giving it one just for the test would be a
// second code path.
#define BOOT_CONFIG_NET_WLAN_CONF	"wpa_supplicant.conf"

#include "../../src/platform/bare_net.cpp"

static unsigned Errors = 0;

static void Check (bool bOk, const char *pName, const char *pWhat,
		   const char *pGot = nullptr, const char *pWant = nullptr)
{
	if (bOk)
	{
		printf ("  ok    %-46s %s\n", pName, pWhat);
		return;
	}

	Errors++;
	printf ("  FALLA %-46s %s", pName, pWhat);
	if (pGot != nullptr)
	{
		printf (" (leido \"%s\", esperado \"%s\")", pGot,
			pWant != nullptr ? pWant : "");
	}
	printf ("\n");
}

// boot.conf, as the parser would leave it in memory.  Built by hand rather than
// by calling ReadBootConfig(), because what is under test here is the use of the
// fields, not their parsing - that is check-bootconf's table.
static TBootConfig MakeConfig (bool bNetOff, const char *pIP,
			       const char *pNetMask, const char *pGateway)
{
	TBootConfig Config;
	memset (&Config, 0, sizeof Config);

	Config.bNetOff = bNetOff;
	Config.nWidth = 1280;
	Config.nHeight = 720;
	strcpy (Config.Mode, "auto");
	strcpy (Config.BootLog, "auto");

	struct TField { bool *pbHave; unsigned char *pOut; const char *pText; };

	const TField Fields[] =
	{
		{ &Config.bHaveIP,      Config.IPAddress, pIP      },
		{ &Config.bHaveNetMask, Config.NetMask,   pNetMask },
		{ &Config.bHaveGateway, Config.Gateway,   pGateway },
	};

	for (unsigned i = 0; i < sizeof Fields / sizeof Fields[0]; i++)
	{
		if (Fields[i].pText == nullptr)
		{
			continue;
		}

		unsigned nValue[4];
		if (sscanf (Fields[i].pText, "%u.%u.%u.%u",
			    &nValue[0], &nValue[1], &nValue[2], &nValue[3]) != 4)
		{
			printf ("  FALLA (tabla del test) no puedo leer \"%s\"\n",
				Fields[i].pText);
			Errors++;
			continue;
		}

		for (unsigned j = 0; j < 4; j++)
		{
			Fields[i].pOut[j] = (unsigned char) nValue[j];
		}
		*Fields[i].pbHave = true;
	}

	return Config;
}

static const char *IPv4Text (const u8 *pAddress)
{
	static char Buffer[32];

	if (pAddress == nullptr)
	{
		return "(null)";
	}

	snprintf (Buffer, sizeof Buffer, "%u.%u.%u.%u",
		  pAddress[0], pAddress[1], pAddress[2], pAddress[3]);

	return Buffer;
}

static void Touch (const char *pPath, bool bCreate)
{
	remove (pPath);
	if (!bCreate)
	{
		return;
	}

	FILE *pFile = fopen (pPath, "w");
	if (pFile == nullptr)
	{
		printf ("  FALLA no puedo escribir %s\n", pPath);
		Errors++;
		return;
	}
	fputs ("ssid=\"casa\"\npsk=\"secreto\"\n", pFile);
	fclose (pFile);
}

int main (void)
{
	printf ("red: eleccion de dispositivo, direcciones y linea de log\n");

	// --- which device ----------------------------------------------------
	//
	// The whole rule, both ways, and the second case is the interesting one: a
	// leftover wpa_supplicant.conf wins over a cable.  Documented in bare_net.h,
	// and here is the test that says the code does what the header claims.
	Touch (BOOT_CONFIG_NET_WLAN_CONF, false);
	{
		Check (BareNetDevice () == 0,
		       "sin wpa_supplicant.conf", "Ethernet (0)",
		       "0", "1");
	}

	Touch (BOOT_CONFIG_NET_WLAN_CONF, true);
	{
		Check (BareNetDevice () == 1,
		       "con wpa_supplicant.conf", "WLAN (1), y nada de reserva",
		       "1", "2");
	}
	Touch (BOOT_CONFIG_NET_WLAN_CONF, false);

	// --- addresses -------------------------------------------------------
	//
	// DHCP is a null pointer and nothing else.  This is the one place where the
	// port's behaviour and Circle's constructor have to agree, and the test pins
	// it: if somebody "improves" this to pass a 0.0.0.0 buffer, DHCP silently
	// becomes a fixed address of 0.0.0.0 and the board never gets a lease.
	{
		const TBootConfig Config = MakeConfig (false, nullptr, nullptr, nullptr);

		Check (BareNetIPAddress (&Config) == nullptr, "sin ip =",
		       "puntero nulo (DHCP)");
		Check (BareNetNetMask (&Config) == nullptr, "sin netmask =",
		       "puntero nulo");
		Check (BareNetGateway (&Config) == nullptr, "sin gateway =",
		       "puntero nulo");
	}

	{
		const TBootConfig Config = MakeConfig (false, "192.168.1.50",
						       "255.255.255.0", "192.168.1.1");

		Check (strcmp (IPv4Text (BareNetIPAddress (&Config)), "192.168.1.50") == 0,
		       "ip = 192.168.1.50", "cuatro bytes, en orden",
		       IPv4Text (BareNetIPAddress (&Config)), "192.168.1.50");
		Check (strcmp (IPv4Text (BareNetNetMask (&Config)), "255.255.255.0") == 0,
		       "netmask", "llega tal cual",
		       IPv4Text (BareNetNetMask (&Config)), "255.255.255.0");
		Check (strcmp (IPv4Text (BareNetGateway (&Config)), "192.168.1.1") == 0,
		       "gateway", "llega tal cual",
		       IPv4Text (BareNetGateway (&Config)), "192.168.1.1");
	}

	// Only the ip: the other two stay null, which is what makes them optional
	// rather than "optional if you also write 0.0.0.0".
	{
		const TBootConfig Config = MakeConfig (false, "10.0.0.2", nullptr, nullptr);

		Check (   BareNetIPAddress (&Config) != nullptr
		       && BareNetNetMask (&Config) == nullptr
		       && BareNetGateway (&Config) == nullptr,
		       "solo ip =", "netmask y gateway siguen nulos");
	}

	// An address that is all zeros is still an address the file *set*, and it is
	// passed through as such.  This is deliberate and worth a case: 0.0.0.0 is
	// what Circle treats as "null", so a person who writes it gets DHCP by
	// Circle's own rule.  The port does not second-guess it, and `net = dhcp`
	// is the documented way to say it.
	{
		const TBootConfig Config = MakeConfig (false, "0.0.0.0", nullptr, nullptr);

		Check (BareNetIPAddress (&Config) != nullptr, "ip = 0.0.0.0",
		       "se pasa como se escribio (Circle lo lee como nulo)");
	}

	// --- the log line ----------------------------------------------------
	//
	// Three states, and the strings matter: they are what a user photographs.
	{
		const TBootConfig Config = MakeConfig (false, nullptr, nullptr, nullptr);
		const u8 Address[4] = { 192, 168, 1, 77 };

		Check (strcmp (BareNetDescribe (&Config, BARE_NET_READY, Address),
			       "net: DHCP 192.168.1.77 up") == 0,
		       "DHCP con direccion", "la dice",
		       BareNetDescribe (&Config, BARE_NET_READY, Address),
		       "net: DHCP 192.168.1.77 up");
	}

	{
		const TBootConfig Config = MakeConfig (false, "192.168.1.50", nullptr, nullptr);
		const u8 Address[4] = { 192, 168, 1, 50 };

		Check (strcmp (BareNetDescribe (&Config, BARE_NET_READY, Address),
			       "net: fixed 192.168.1.50 up") == 0,
		       "IP fija arriba", "la dice",
		       BareNetDescribe (&Config, BARE_NET_READY, Address),
		       "net: fixed 192.168.1.50 up");
	}

	{
		const TBootConfig Config = MakeConfig (false, nullptr, nullptr, nullptr);

		Check (strstr (BareNetDescribe (&Config, BARE_NET_NOT_READY, nullptr),
			       "DHCP not up") != nullptr,
		       "DHCP que no llega", "lo dice", 
		       BareNetDescribe (&Config, BARE_NET_NOT_READY, nullptr),
		       "DHCP not up");
	}

	{
		const TBootConfig Config = MakeConfig (true, "192.168.1.50", nullptr, nullptr);

		const char *pLine = BareNetDescribe (&Config, BARE_NET_OFF, nullptr);
		Check (   strstr (pLine, "off") != nullptr
		       && strstr (pLine, "net = off") != nullptr,
		       "net = off", "es una decision, no un fallo", pLine,
		       "net: off (net = off in boot.conf)");
	}

	// A "ready" line with no address must not print 0.0.0.0: that would be a
	// lie with a plausible look to it.  It falls through to the "not up" wording
	// instead.
	{
		const TBootConfig Config = MakeConfig (false, nullptr, nullptr, nullptr);

		Check (strstr (BareNetDescribe (&Config, BARE_NET_READY, nullptr),
			       "not up") != nullptr,
		       "ready sin direccion", "no inventa 0.0.0.0",
		       BareNetDescribe (&Config, BARE_NET_READY, nullptr), "not up");
	}

	// --- how many attempts -------------------------------------------------
	//
	// One.  .83 allowed two (the suggested device and Circle's Any as a fallback)
	// and the second attempt is what a Pi 4 cannot survive if the first one got as
	// far as connecting the Ethernet interrupt: CBcm54213Device::Initialize()
	// asserts that it has not.  The constant is here, compiled, so that "how many
	// times may the network be started" is a number in a test and not a detail of
	// an `if` in the boot.
	{
		Check (BARE_NET_MAX_ATTEMPTS == 1,
		       "intentos de red", "uno solo: reintentar no es seguro (bcm54213.cpp:670)",
		       nullptr, nullptr);
	}

	// --- the two waits ------------------------------------------------------
	//
	// .85's board log: mNet.Initialize() at 3.9 s, WLAN associated at 19.4 s,
	// "DHCP not up" printed at 6.9 s.  One bound for both devices was the bug: an
	// Ethernet link is up in milliseconds and a WLAN association measured 12-16 s
	// on that card.  Two constants, and the invariant worth checking is the
	// ordering - the device that takes longer gets the longer bound, and the short
	// one stays short (a cable-less Ethernet card must not sit 20 s on a blank
	// screen).
	{
		char Buffer[160];
		snprintf (Buffer, sizeof Buffer, "%u ms WLAN / %u ms Ethernet",
			  BARE_NET_JOIN_WAIT_MS, BARE_NET_WAIT_MS);

		Check (BARE_NET_JOIN_WAIT_MS > BARE_NET_WAIT_MS, "dos esperas",
		       "WLAN espera mas que Ethernet", Buffer, "WLAN > Ethernet");

		// Pinned numbers, so a change has to be a decision and not a slip.  The
		// Ethernet one is unchanged since .85.  The WLAN one was 20 s (chosen from
		// .85's association times) and is 30 s since .89, for the reason written
		// in bare_net.h: .88 measured the *last* association of a retry chain at
		// 23.82 s, and 20 s would have ended the wait before the link existed -
		// which nobody noticed until .89 made the link test able to succeed.
		Check (BARE_NET_JOIN_WAIT_MS == 30000 && BARE_NET_WAIT_MS == 3000,
		       "dos esperas", "30 s / 3 s, el de .88 medido contra su propio log",
		       Buffer, "30000 ms WLAN / 3000 ms Ethernet");

		// Three waits now, and the third is the one .86 added.  With DHCP the end
		// of the wait is not an edge: the medium comes up (link) and the lease
		// comes later.  The grace has to be long enough for a DHCP exchange -
		// request, offer, request, ack, and on a radio that has just joined -
		// and short enough not to be a second wait of its own.  Both ends are
		// stated so that a future edit has to argue with a number.
		Check (BARE_NET_DHCP_GRACE_MS >= 1000 && BARE_NET_DHCP_GRACE_MS <= 5000,
		       "gracia DHCP", "2 s: ni menos de un intercambio ni otra espera",
		       "BARE_NET_DHCP_GRACE_MS", "entre 1000 y 5000 ms");

		// And it must be a *grace*, not a bound: the whole point is that it is
		// spent after the link, inside the other two, so it can never be longer
		// than the shortest of them (an Ethernet boot would then wait longer
		// than its own bound allows).
		Check (BARE_NET_DHCP_GRACE_MS < BARE_NET_WAIT_MS,
		       "gracia DHCP", "cabe dentro de la espera corta",
		       "gracia < 3000 ms", "si");
	}

	remove (BOOT_CONFIG_NET_WLAN_CONF);

	printf ("\n%s (%u fallos)\n", Errors == 0 ? "TODO BIEN" : "HAY FALLOS", Errors);

	return Errors == 0 ? 0 : 1;
}
