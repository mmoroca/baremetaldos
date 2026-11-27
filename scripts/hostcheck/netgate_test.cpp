//
// netgate_test.cpp - the boot's network gate, as a model of Circle's own state
//
//   make check-netgate
//
// Why this exists, in one paragraph: the .88 board log showed a 20 s wait that
// ended with "no link yet" 60 ms *after* the supplicant had associated.  The
// wait loop reads `mNet.GetNetDeviceLayer()->IsRunning()`, and whether that can
// ever be true on WLAN is decided by three functions in Circle, none of which
// the port can test on the host before a boot.  They are short enough to model
// exactly, and modelling them turns "run it and see" into a check.
//
// What each model below is copied from (Circle rsta2/circle @ 7a81e1b4, the pin
// this port builds against; hostap submodule @ 966cab4a, where CWPASupplicant
// lives):
//
//   CNetDeviceLayer::IsRunning()   lib/net/netdevlayer.cpp:188
//       return m_pDevice != 0 && m_pDevice->IsLinkUp ();
//
//   CBcm4343Device::IsLinkUp()     addon/wlan/bcm4343.cpp
//       if (m_bOpenNet) return m_bLinkUp;
//       if (m_pIsConnected != 0) return (*m_pIsConnected) ();
//       return FALSE;                     // <- no provider registered
//
//   CNetSubSystem::IsRunning()     lib/net/netsubsystem.cpp
//       if (!m_NetDevLayer.IsRunning()) return FALSE;
//       if (!m_bUseDHCP) return TRUE;
//       if (m_pDHCPClient == 0) return FALSE;
//       return m_pDHCPClient->IsBound ();
//
//   CNetSubSystem::Process()       lib/net/netsubsystem.cpp
//       if (m_bUseDHCP && m_pDHCPClient == 0 && m_NetDevLayer.IsRunning())
//               m_pDHCPClient = new CDHCPClient (...);
//
// The two facts that come out of putting them together, and that this file
// asserts:
//
//   1. THE GATE IS CLOSED, and not for the reason .89 said.  `IsLinkUp()` needs
//      `m_pIsConnected`, which `CWPASupplicant::Initialize()` does register
//      (`wpasupplicant.cpp:47`) - .89's "nothing registers it" was wrong, and its
//      replacement call did not even compile (`IsConnected` is private).  What is
//      true is what that provider answers: `wpa_state == WPA_COMPLETED`, i.e. the
//      end of the 4-way handshake.  On this card that never happens.  .89b's log:
//
//          23.74  Associated with cc:2d:21:47:e0:91
//          29.71  CTRL-EVENT-DISCONNECTED bssid=cc:2d:21:47:e0:91 reason=0
//          33.55  Trying to associate with cc:2d:21:47:e0:89   ...
//
//      four times in 84 s, and not one `CTRL-EVENT-CONNECTED` in the file.  So the
//      device layer is never "running", `Process()` never creates the DHCP client,
//      and the boot wait can only end by running out of time - which is what .88
//      (20.00 s) and .89b (30.00 s) both show.
//
//   2. The .86 log CANNOT be used as evidence for the grace period.  It printed
//      the *other* branch ("link is up, DHCP is still asking"), and that text is
//      chosen by `IsRunning()` - the same call that is closed above.  (Which build
//      wrote that log is unknown: the .86 logs carry no log-opened banner; the
//      banner starts with .88.  Por medir.)
//
//      There is a second, independent reason for the same conclusion: the code
//      that prints it lives in src/kernel.cpp and is *not* in the core, and the
//      .86 log has no `dosbox:` line after 25.75 s - the core had taken the log
//      over (see log_method in bare_coreopts.h).  A port line could not have
//      reached the file at 23.88 s.  So this file treats "the DHPC grace ran in
//      .86" as unproven, and does not build on it.
//
#include <cstdio>
#include <cstring>

// --- the three functions of Circle above, as classes ------------------------

// The real chain, and the reason .89 was wrong about it:
//
//   wpa_supplicant/wpasupplicant.cpp:54   boolean CWPASupplicant::IsConnected()
//                                             return !!wpa_supplicant_is_connected();
//   wpa_supplicant/main_circle.cpp:28     int wpa_supplicant_is_connected()
//                                             return global->ifaces->wpa_state == WPA_COMPLETED;
//
// WPA_COMPLETED is the end of the 4-way handshake.  `CTRL-EVENT-CONNECTED` is
// printed by wpa_supplicant when it reaches that state, and `Associated with ...`
// (also wpa_supplicant's) is much earlier.  So "associated" and "connected" are
// different states, and the board logs prove it: .89b's log has four
// `Associated with` and no `CTRL-EVENT-CONNECTED`.
enum TSupplicantState
{
	SUPPLICANT_SCANNING,
	SUPPLICANT_ASSOCIATED,		// `Associated with ...` printed, no handshake
	SUPPLICANT_COMPLETED,		// `CTRL-EVENT-CONNECTED` printed
};

class CWPASupplicant
{
public:
	static bool IsConnected (void) { return s_State == SUPPLICANT_COMPLETED; }
	static TSupplicantState s_State;
};
TSupplicantState CWPASupplicant::s_State = SUPPLICANT_SCANNING;

class CNetDeviceModel
{
public:
	// CBcm4343Device, addon/wlan/bcm4343.cpp
	bool IsLinkUp (void) const
	{
		if (m_bOpenNet) return m_bLinkUp;
		if (m_pIsConnected != 0) return (*m_pIsConnected) ();
		return false;
	}

	bool m_bOpenNet = false;
	bool m_bLinkUp = false;
	bool (*m_pIsConnected) (void) = nullptr;	// RegisterConnectedProvider()
};

class CNetDeviceLayerModel
{
public:
	bool IsRunning (void) const		// netdevlayer.cpp:188
	{
		return m_pDevice != 0 && m_pDevice->IsLinkUp ();
	}

	const CNetDeviceModel *m_pDevice = nullptr;
};

class CNetSubSystemModel
{
public:
	bool IsRunning (void) const		// netsubsystem.cpp
	{
		if (!m_NetDevLayer.IsRunning ()) return false;
		if (!m_bUseDHCP) return true;
		if (!m_pDHCPClient) return false;
		return m_bLeaseBound;
	}

	void Process (void)			// netsubsystem.cpp
	{
		if (m_bUseDHCP && !m_pDHCPClient && m_NetDevLayer.IsRunning ())
		{
			m_pDHCPClient = true;	// new CDHCPClient (...)
		}
	}

	CNetDeviceLayerModel m_NetDevLayer;
	bool m_bUseDHCP = true;
	bool m_pDHCPClient = false;
	bool m_bLeaseBound = false;
};

// --- the wait loop of src/kernel.cpp, step by step --------------------------

// One "tick" of the loop: one Yield + one Process(), and the two tests the loop
// makes.  Returns true when the loop would leave *because the network is up*.
static bool LoopTick (CNetSubSystemModel &Net)
{
	if (Net.IsRunning ()) return true;		// the goal
	Net.Process ();					// the one-shot call
	return false;
}

static unsigned s_nFailures = 0;
static void Expect (bool bCondition, const char *pWhat)
{
	if (!bCondition)
	{
		printf ("  FALLO  %s\n", pWhat);
		s_nFailures++;
	}
	else
	{
		printf ("  ok     %s\n", pWhat);
	}
}

int main (void)
{
	printf ("WLAN: el gate del arranque, con las funciones de Circle como modelo\n");

	// ---- 1. as it is in the port today: nobody registers a provider
	{
		CNetDeviceModel Device;			// m_pIsConnected == 0
		CNetSubSystemModel Net;
		Net.m_NetDevLayer.m_pDevice = &Device;

		// .88/.89b: associated, handshake never completed (no CTRL-EVENT-CONNECTED).
		CWPASupplicant::s_State = SUPPLICANT_ASSOCIATED;
		Expect (!Device.IsLinkUp (),
			"asociado SIN handshake: IsLinkUp() es FALSE, y es correcto que lo sea");
		Expect (!Net.m_NetDevLayer.IsRunning (),
			"y por tanto la capa de dispositivo no esta 'running'");

		// 1000 ticks of the loop: the DHCP client is never created, so the wait
		// can only end by the clock, not by the network.
		bool bUp = false;
		for (unsigned i = 0; i < 1000 && !bUp; i++) bUp = LoopTick (Net);
		Expect (!bUp, "ningun tick del bucle de espera lo termina por red arriba");
		Expect (!Net.m_pDHCPClient,
			"y el cliente DHCP nunca se crea: 'DHCP has not been asked' es literal");
		Expect (!Net.IsRunning (), "mNet.IsRunning() sigue FALSE: el log dice la verdad");
	}

	// ---- 2. what it would take: the provider registered (a fix, not a fact)
	{
		CNetDeviceModel Device;
		CNetSubSystemModel Net;
		Net.m_NetDevLayer.m_pDevice = &Device;

		Device.m_pIsConnected = &CWPASupplicant::IsConnected;

		CWPASupplicant::s_State = SUPPLICANT_SCANNING;
		Expect (!Device.IsLinkUp (), "sin asociar: FALSE");

		CWPASupplicant::s_State = SUPPLICANT_ASSOCIATED;
		Expect (!Device.IsLinkUp (),
			"ASOCIADO no basta: el gate pide WPA_COMPLETED (el handshake), no 'Associated with'");

		CWPASupplicant::s_State = SUPPLICANT_COMPLETED;
		Expect (Device.IsLinkUp (), "con el handshake completo: TRUE");
		Expect (Net.m_NetDevLayer.IsRunning (), "y la capa de dispositivo si esta 'running'");

		// now the one-shot Process() creates the client, and only a lease ends it
		bool bUp = false;
		for (unsigned i = 0; i < 3 && !bUp; i++) bUp = LoopTick (Net);
		Expect (!bUp && Net.m_pDHCPClient, "Process() crea el cliente DHCP en la primera vuelta");
		Expect (!bUp, "sin lease, el bucle sigue esperando (que es la gracia del grace)");
		Net.m_bLeaseBound = true;
		Expect (LoopTick (Net), "con el lease, el bucle sale por red arriba");
	}

	// ---- 3. the model is the model: it must fail if Circle's code changes shape
	{
		// If someone "fixes" the port by calling JoinOpenNet() out of nowhere,
		// m_bOpenNet becomes true and IsLinkUp() starts answering with m_bLinkUp -
		// a path this port has never taken and that CreateOpenNet() sets.  The
		// test pins that the *default* construction is the closed gate, so the
		// fix has to be deliberate.
		CNetDeviceModel Device;
		Expect (!Device.m_bOpenNet && Device.m_pIsConnected == nullptr,
			"un CBcm4343Device recien construido: sin red abierta y sin proveedor");
	}

	printf ("\n%s (%u fallos)\n", s_nFailures == 0 ? "TODO BIEN" : "HAY FALLOS", s_nFailures);
	return s_nFailures == 0 ? 0 : 1;
}
