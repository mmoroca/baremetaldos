//
// bare_net.h
//
// BM-DOS - the parts of the network that can be decided *before* there is a
// network: which device, which address, and how to say it in the log.
//
// ---------------------------------------------------------------------------
// Why this file exists, and what is deliberately not in it
// ---------------------------------------------------------------------------
//
// circle-stdlib already has the class that brings the network up:
// `CStdlibAppNetwork` (circle-stdlib/include/circle_stdlib_app.h), whose
// Initialize() is the base's `InitializeNoWaitForActivate()` followed by
//
//     while (!mNet.IsRunning ())  mScheduler.Yield ();   // unbounded
//
// That loop is right for a sample whose whole job is the network.  It is wrong
// here, because this port owns the screen: a card with the cable unplugged, a
// wrong WLAN password or a switched-off router would stand on a blank screen for
// ever, and a Pi that never reaches DOS looks like a dead Pi.  So kernel.cpp
// starts with `CStdlibAppStdio::Initialize()` - the base class with no network in
// it at all - and brings the network up itself: device, addresses, one
// `mNet.Initialize (FALSE)` and a bounded wait written where it happens.  Three
// seconds, one constant, and a line in the log whether it worked or not.
//
// (It used to say `InitializeNoWaitForActivate()`, and that sentence cost a round:
// that method does start the network.  See the block in kernel.cpp.)
//
// What is in this file is what could be written without the real Circle headers
// in front of it - and, more to the point, what could then be *compiled and
// run* on the host (`make check-net`, scripts/hostcheck/net_test.cpp):
//
//   * the choice of device (Ethernet or WLAN),
//   * the three addresses, in the form CNetSubSystem wants them,
//   * the sentence the boot log gets out of them.
//
// What is not here: the wait, the `CNetSubSystem` object, the `mNet.Process()`
// calls.  Those need the real circle-stdlib and Circle headers, which are not in
// this repository (third_party/ is fetched by scripts/setup.sh), so a file that
// contained them could not be checked here at all - see the block above
// `class CKernel` in src/kernel.h for that reasoning in full.
//
// ---------------------------------------------------------------------------
// Who keeps the network running after the boot
// ---------------------------------------------------------------------------
//
// Nobody in this port, and that is on purpose.  `CNetSubSystem::Initialize()`
// ends with `new CNetTask (this)` (Circle, lib/net/netsubsystem.cpp), and
// CNetTask is a CTask - a task of Circle's cooperative scheduler - whose Run() is
//
//     while (1) { m_pNetSubSystem->Process (); CScheduler::Get ()->Yield (); }
//
// The port already runs a scheduler on purpose: the one CStdlibAppNetwork has,
// which exists so that libc++'s std::thread (and therefore
// DOSBox-core's own emulator thread) has somewhere to live, and the frame loop
// yields to it every frame (bare_thread.cpp).  A CTask runs when somebody yields,
// so CNetTask gets its slices out of the frame loop without a line of code here.
// Calling `mNet.Process()` from the frame loop as well would process DHCP and ARP
// twice per frame from two places, which is why it is not done.
//
#pragma once

#include <circle/types.h>
#include "boot_config.h"

// ---------------------------------------------------------------------------
// Which device: Ethernet or WLAN
// ---------------------------------------------------------------------------
//
// Chosen by the user: **automatically, by the presence of the WLAN settings
// file**, so that nothing else has to be configured and the card says what it is.
//
//   wpa_supplicant.conf in the root of the card  ->  WLAN
//   no such file                                ->  Ethernet
//
// The rule is one line and it has one consequence worth writing down, because it
// is the kind of thing that looks like a bug: a wpa_supplicant.conf left over
// from a previous use makes the port try WLAN even with a cable plugged in.
// Deleting the file is how you say "Ethernet", and the boot log says which device
// was chosen, so the question answers itself in one line.
//
// Where the file itself gets read: by `CWPASupplicant::Initialize()`, from
// CSTDLIBAPP_WLAN_CONFIG_FILE ("SD:/wpa_supplicant.conf").  Here it is only
// looked for, with fopen(), which is a call FatFs answers on a mounted card.
//
// The macro exists so that `make check-net` can point the question at a file of
// its own.  The shipped value is the real path, **with the same spelling the
// supplicant uses**: circle-stdlib hands CWPASupplicant
// CSTDLIBAPP_WLAN_CONFIG_FILE, which is "SD:/wpa_supplicant.conf", and hostap's
// config reader opens exactly that string (config_file.c, f_open under __circle__).
// Asking about a relative "wpa_supplicant.conf" would be asking about a different
// question: FatFs would resolve it against the current drive and directory, and a
// disagreement between "the port thinks there is no settings file" and "the
// supplicant reads one" is the kind of bug that looks like a WLAN driver failure.
#ifndef BOOT_CONFIG_NET_WLAN_CONF
#define BOOT_CONFIG_NET_WLAN_CONF	"SD:/wpa_supplicant.conf"
#endif

// (There was a BARE_NET_WLAN_FIRMWARE here, "SD:/firmware/", and nothing used it:
// circle-stdlib builds CBcm4343Device from CSTDLIBAPP_WLAN_FIRMWARE_PATH and this
// port does not override that, so the macro was a second copy of somebody else's
// constant - the kind that drifts.  Where those files go is a question about
// circle-stdlib, and README.md answers it.)

/// \brief Which device to use, from what is on the card.
/// \return One value of Circle's TNetDeviceType (include/circle/netdevice.h:
///         Ethernet = 0, WLAN = 1, Any = 2).
///
///   wpa_supplicant.conf in the root of the card  ->  WLAN
///   no such file                                ->  Ethernet
///
/// It used to return a *list* - the suggested device and `NetDeviceTypeAny`
/// behind it as a fallback - and the fallback was removed in .84, because a failed
/// mNet.Initialize() is not a "try the other one" signal: it has already re-entered
/// the device layer, and on a Pi 4 the second pass halts the board on
/// `assert (!m_bInterruptConnected)` (lib/bcm54213.cpp:670).  A function that
/// returns a list nobody may walk is a lie in its signature.
///
/// The value is an `int` and not Circle's enum because this header is compiled on
/// the host, where that enum does not exist; the numbers are Circle's own, which is
/// where any drift would show up first.
int BareNetDevice (void);

/// \brief The address to hand to CNetSubSystem, or 0 for DHCP.
///
/// This is the whole of "DHCP by default, a fixed address if one is given", and
/// it is one expression because it is one rule.  Circle's own constructor is
///
///     m_bUseDHCP (pIPAddress == 0 ? TRUE : FALSE)
///
/// so a null pointer **is** DHCP: there is no second flag to pass and therefore
/// no state in which two flags disagree.  boot.conf follows the same shape - an
/// `ip =` line is the switch - so the two halves agree by construction.
const u8 *BareNetIPAddress (const TBootConfig *pConfig);

/// \brief Same rule for the netmask: 0 when boot.conf did not set one.
const u8 *BareNetNetMask (const TBootConfig *pConfig);

/// \brief Same rule for the gateway: 0 when boot.conf did not set one.
const u8 *BareNetGateway (const TBootConfig *pConfig);

/// \brief How long the boot waits for an **Ethernet** network, in milliseconds.
///
/// 3000.  The two ways of getting this wrong are both visible:
///
///   * too short, and a DHCP server that takes a moment longer leaves a board
///     that prints "not up" at every boot while working fine two seconds later;
///   * too long, and a card with the cable unplugged stands on a blank screen
///     for that long at every boot before DOS appears.
///
/// Three seconds is roughly where a working DHCP setup has answered (a home
/// router grants a lease in tens of milliseconds) and a broken one clearly has
/// not.  It is one constant, and running out of it is not fatal: Circle's own
/// network task keeps trying, DOS starts, and IPX says there is no network when
/// it is asked.
///
/// WLAN does not use this number: see BARE_NET_JOIN_WAIT_MS below, which exists
/// because the .85 board measured 19 s for an association.  Until .85b this
/// constant was documented as "the wait for the network" and used for both, which
/// is how the board reported "no network" four seconds before it tried to
/// associate.
#define BARE_NET_WAIT_MS		3000

/// \brief How long the boot waits for a **WLAN** that is still joining, in ms.
///
/// 20000, and this number is from the .85 board log rather than from a wish: on
/// that card the association completed between 12 and 16 s after
/// mNet.Initialize() (three attempts, two access points with one BSSID, each
/// attempt about 6 s), and a DHCP lease cannot even be asked for before it.  With
/// the old 3 s bound the port printed "DHCP not up" at 6.9 s and then DOS started
/// with no network, while the supplicant joined the network at 19 s - the "IPX will
/// report no network" line was true and useless.
///
/// Why a second constant and not a bigger BARE_NET_WAIT_MS: an Ethernet link is up
/// in tens of milliseconds, and a card with the cable unplugged must not sit on a
/// blank screen for twenty seconds.  The bound is chosen by the device that is
/// being brought up, which is the only thing that knows the cost.
///
/// It is a ceiling, not a wait: the loop leaves the moment mNet.IsRunning() is
/// true.  A WLAN that is not there costs this once, at boot, and the log says so.
///
/// **Raised to 30000 in .89, and the reason is .88's log, not a preference.**  The
/// loop never leaves early on WLAN for a reason that has nothing to do with this
/// number: its link test asked a device whose `IsLinkUp()` was FALSE by
/// construction (see kernel.cpp, `RegisterConnectedProvider`, and
/// netgate_test.cpp), so every WLAN boot spent the *whole* ceiling here.  .88 spent
/// exactly 20.00 s and came out with "no link yet" 60 ms after an association that
/// had already happened.
///
/// With the provider registered the loop can leave the moment the supplicant
/// says it is connected - and .88 shows when that is on this card: the first
/// association began at 7.55 s and the final one completed at 23.82 s, i.e. ~16 s
/// in, after a disassociation at 16.22 s put the BSSID on hostap's 10 s ignore
/// list.  A ceiling of 20 s would have ended the wait ~3.8 s before the link
/// existed, so the number has to be above that first-association-plus-retry path.
///
/// 30 s is that, with room: the cost of the ceiling is paid only when the network
/// never comes up, and the old number was being paid *every* WLAN boot anyway.
#define BARE_NET_JOIN_WAIT_MS		30000

/// \brief How long the boot keeps waiting, once the link is up, for a DHCP lease.
///
/// 2000 ms.  Before .86c the wait ended the moment the link appeared, and on
/// WLAN that is the instant the association succeeds - while Circle creates its
/// DHCP client only *after* that, in CNetSubSystem::Process().  The .86 board log
/// shows the cost of an edge-triggered end exactly:
///
///     23.73 s   wpa: Associated with cc:2d:21:47:e0:91
///     23.88 s   net: DHCP not up after boot wait; ...; no link yet
///
/// 150 ms of waiting, and a sentence that was already false: the medium WAS up;
/// what had not happened was a DHCP exchange Circle had not been given time to
/// start.
///
/// Two seconds and not more: a DHCP server that has not answered in two seconds
/// is not going to answer in the next one, Circle keeps asking after the boot has
/// moved on, and every millisecond spent here is a millisecond of black screen
/// before DOS.  It is spent only by a device whose link came up during the boot,
/// so Ethernet (link in tens of ms) still costs at most 3 s in total - this is
/// not a second 20 s wait.
#define BARE_NET_DHCP_GRACE_MS	2000

/// \brief Is this a device type the retry loop may call mNet.Initialize() for
/// again after a failed attempt?
///
/// **No.**  Once mNet.Initialize() has failed, trying again is not free: it
/// re-enters CNetDeviceLayer::Initialize(), which re-runs the hardware init of
/// whatever device it finds.  On a Pi 4 that ends in
///
///     assert (!m_bInterruptConnected);          (lib/bcm54213.cpp:670)
///
/// halt()ing the board - the red line .83f printed.  The retry is only safe when
/// the failure happened *before* that point ("Net device not available", i.e. no
/// device of that type registered at all), and that is not something this function
/// can know.
///
/// It is here, and it is compiled and tested on the host, because the alternative
/// is a decision buried in an `if` inside the boot.  `.84` removed the retry that
/// the .83 header argued for: see check-net's case "un solo intento".
#define BARE_NET_MAX_ATTEMPTS		1

/// \brief The line the boot log gets, given the settings and what happened.
/// \param pConfig  Settings from boot.conf (read for net=/ip=, to word it).
/// \param nState   One of the BARE_NET_* values below.
/// \param pAddress The four bytes the stack ended up with, or 0 when there is
///                 nothing to show.  Read with CIPAddress::CopyTo(), never
///                 invented: a line that says 0.0.0.0 because nobody looked is
///                 the one mistake this function exists to make impossible.
/// \return A static buffer, formatted.  One caller, one thread (the boot), so
///         there is no locking and there does not need to be.
///
/// The wording is built here, and not in kernel.cpp, so that `make check-net`
/// can compare it: a log line that says the wrong address is worse than no line,
/// and this is the only part of the network that can be compared against an
/// expected string on the host.
#define BARE_NET_OFF		0	///< net = off in boot.conf
#define BARE_NET_READY		1	///< running, address below
#define BARE_NET_NOT_READY	2	///< the wait ran out

const char *BareNetDescribe (const TBootConfig *pConfig, unsigned nState,
			     const u8 *pAddress);
