//
// kernel.cpp
//
// BM-DOS - the Circle application around the DOSBox core.
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// Boot order matters and is worth spelling out, because three of these steps
// are not obvious:
//
//  1. Circle brings up interrupts, screen, serial, logger, EMMC/FatFs, USB and
//     the newlib console (all of that is CStdlibAppStdio::Initialize()).
//     FatFs must be mounted before the core starts: DOSBox opens files through
//     stdio and expects "/" to be the card.
//  2. We allocate our own 32bpp frame buffer and never look at Circle's text
//     screen again.  Circle's CScreenDevice stays alive underneath (its buffer
//     is a different allocation) but nothing writes to it after this point.
//  3. Audio is started at the rate DOSBox will mix at.  The rate has to be
//     fixed *before* the core runs, because the mixer is initialised from
//     dosbox.conf inside retro_load_game().
//  4. Input handlers are registered before the core runs, so the very first
//     frame already sees keystrokes.
//  5. Only then does the core boot DOS.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#include "kernel.h"
#include "platform/bare_ne2000.h"

#include <cstdarg>
#include <cstdio>
#include "platform/bare_env.h"
#include "platform/bare_net.h"
#include "platform/bare_sdlnet.h"
#include "platform/bare_storage.h"

#include <circle/logger.h>
#include <circle/timer.h>
#include <circle/util.h>
#include <circle/startup.h>


// /boot.conf: the port's own settings, parsed in its own header so that the
// host can test it (make check-bootconf).  Included before anything reads
// BOOT_CONFIG or the display defaults, which is right below.
#include "platform/boot_config.h"

// The mixer rate DOSBox is configured for.  Keep this in sync with
// [mixer] rate= in sd/dosbox.conf; a mismatch is audible as pitch shift.
static constexpr unsigned MixerRate = 44100;

// Constructor: the three members that have a value before Initialize() runs.
//
//   mScheduler     is a CScheduler member, and *constructing* it is the whole
//                  point (see kernel.h): it sets the static instance pointer
//                  that libc++'s std::thread and bare_input.cpp both need, so it
//                  has to happen before anything else is constructed.  Being a
//                  member gives exactly that, with no call to make.
//   m_nStatusLine  which line of the status overlay the next Report() goes to.
//   m_bDisplayOwned FALSE until BareVideoInit() has succeeded, so that Report()
//                  knows whether it has a screen to write to.
//
// The base class ("dosbox") is what names the kernel in the Circle log.
CKernel::CKernel (void)
:	CStdlibAppStdio ("dosbox"),
	m_pWLAN (nullptr),
	m_pNet (nullptr),
	m_pWPASupplicant (nullptr),
	m_bNetStatic (FALSE),
	m_bNetLoggedUp (FALSE),
	m_nBootLogLevel (2),
	m_bReportForced (FALSE),
	m_nStatusLine (0),
	m_bDisplayOwned (FALSE),
	m_bRebootAfterSetup (FALSE)
{
}

CKernel::~CKernel (void)
{
}

void CKernel::Cleanup (void)
{
	// ---------------------------------------------------------------------
	// Flush the card before anything else
	// ---------------------------------------------------------------------
	//
	// This is the answer to "para apagar el sistema basta con desconectar la
	// corriente? es seguro?", and it runs on every path out of Run(): the core
	// asking to exit, the Ctrl+F9 key, and the STALL watchdog giving up.
	//
	// No, cutting the power is not safe, and the reason is worth one paragraph
	// because it is not obvious on a machine that has no visible disk activity:
	//
	//   * FAT keeps a second copy of its allocation table and updates it out of
	//     order with respect to the data, so a power cut in the wrong
	//     millisecond leaves a file that exists with garbage in it, or space
	//     that is allocated to nobody;
	//   * the SD card is worse than the filesystem: it acknowledges a write into
	//     its own cache and programs the flash later, so "the write returned" is
	//     not "the write is on the card".  Pulling power during that window can
	//     lose the sector and, on a cheap card, the mapping table with it;
	//   * there is no fsck.  A desktop repairs the card on the next boot; here
	//     the next boot is DOS and it will just see a damaged save file.
	//
	// What is actually exposed per session is small, because this port does not
	// hold the card open: dosbox.conf is read once, a save is written when the
	// game writes it, and the screenshot path is explicit.  So the risk is "the
	// last save is corrupt", not "the card is dead" - but a corrupt save is
	// still the thing a person would mind losing.
	//
	// The flush is attempted unconditionally, and its *result* is logged rather
	// than acted on: a failing flush must not stop the shutdown, it has to be
	// visible.  See bare_storage.h - the first attempt at this called sync(),
	// which does not exist here, and the board build found it at the link step
	// after the whole cross build had run.
	//
	// main.cpp calls this once Run() has returned.  The stages that hold
	// hardware are torn down at the *end of Run()*, in this same order, and
	// deliberately not here:
	//
	//   * they have to run before Run() returns, because a halt at any point
	//     inside Run() is a legitimate way for this port to end;
	//   * BareVideoDeinit() is not called from either place: it deletes the
	//     frame buffer, and that blanks the display.  The status lines on it
	//     are the only account of what happened, and halt() leaves them where
	//     they are.
	//
	// So there is nothing left for this function to undo, and it exists
	// because the base class declares it virtual - an override that is
	// declared and never defined is an undefined reference at link time, which
	// is exactly how .46 failed to build.
	//
	// The flush itself, last, so that everything else has stopped writing.
	//
	// Not sync(): POSIX sync() does not exist in circle-stdlib and the .59 build
	// died at the link step on exactly that.  What does exist, and what was
	// checked in the sources rather than assumed, is FatFs's f_sync() on a file
	// object - which is what issues CTRL_SYNC, which in Circle's diskio.cpp
	// becomes IOCtl(DEVICE_IOCTL_SYNC) on the SD card driver.  The sequence and
	// its failure modes live in bare_storage.h, where check-storage can run them
	// on the host; this is only the call and the log line.
	// Close the log file BEFORE flushing FatFs/SD so its final buffered bytes
	// are closed and synced to the card together with any DOS save files.
	BareLogClose ();

	{
		const bare_storage::TReport Report = bare_storage::Flush ();
		const bare_storage::TResult Result = Report.Result;

		const boolean bFlushed = Result == bare_storage::TResult::Flushed
					 || Result == bare_storage::TResult::NothingToDo;

		// Two lines when it failed, one when it worked.  The first is the
		// verdict; the second is the card's own reason, and it exists because
		// .65f printed "FLUSH FAILED ... (see the log)" and then put nothing
		// in the log: the FRESULT had been thrown away.  A message that sends
		// the reader to a place with no answer costs a round trip through a
		// screenshot, which is exactly what happened.
		CLogger::Get ()->Write (GetKernelName (),
				bFlushed ? LogNotice : LogWarning,
				"card: %s", bare_storage::Describe (Result));

		if (!bFlushed)
		{
			CLogger::Get ()->Write (GetKernelName (), LogWarning,
					"card: %s (%s)",
					bare_storage::Explain (Report),
					bare_storage::ResultNameOf (Report));
		}

		// On the panel too, and this is the *end* of the Ctrl+F9 message: the
		// frame loop wrote "flushing the card, then halt" when the key was
		// pressed, and the answer to that is here.  Without it the key press
		// has a message and no outcome, which is barely better than the silent
		// silent shutdown.  Same wording as the log line, so that a
		// photo of the screen and a serial log can be compared line for line.
		//
		// .65e: the line is not allowed to say "power can be cut" and then have
		// something else happen.  The audio device and the USB host are handed
		// back after this function returns, and a card that is only unmounted
		// afterwards is a card that can still be written to while somebody is
		// reaching for the plug.  So the *good* news comes last, after the two
		// teardowns below - and if the flush failed, the bad news replaces it
		// rather than sharing the screen with it.  A single line that can only
		// hold one sentence forces the choice, which is the point.
		BareVideoFooterSetVisible (TRUE);
		//
		// .65g: the failure line names the reason instead of pointing at a log
		// that has to be read on another machine.  It is still one sentence,
		// for the reason above, but the sentence is now the whole answer.
		BareVideoFooter (0, bFlushed
			? "DONE - the card is flushed, it is safe to cut the power"
			: bare_storage::FooterFailure (Report));
	}

	CStdlibAppStdio::Cleanup ();
}

// Defined by the Makefile (APP_DEFINES).  The fallback keeps a stale object
// file from breaking a build that was configured without it.
#ifndef DOSBOX_SNAPSHOT
#define DOSBOX_SNAPSHOT "unknown"
#endif

void CKernel::Report (const char *pFormat, ...)
{
	char Buffer[160];

	va_list Args;
	va_start (Args, pFormat);
	vsnprintf (Buffer, sizeof Buffer, pFormat, Args);
	va_end (Args);

	// Always the console: that is what ends up on the serial port for
	// anyone watching with a cable, and it is the log that survives a hang.
	CLogger::Get ()->Write (GetKernelName (), LogNotice, "%s", Buffer);

	if (!m_bDisplayOwned)
	{
		return;
	}

	if (m_bReportForced)
	{
		BareVideoStatusPrintForced (Buffer);
		return;
	}

	if (m_nBootLogLevel == 0)
	{
		return;
	}

	BareVideoStatusPrint (Buffer);
}

const char *CKernel::PickContent (void) const
{
	// If there is a dosbox.conf, hand *that* to the core: dosbox-core then
	// boots into its own shell with our [autoexec] section doing the mounting
	// (that is what the shipped sd/dosbox.conf does).  If there is not, fall
	// back to mounting the games directory directly, which also works and is
	// the fastest way to try a new game.
	// This probe is only about "is there a config to hand to the core", so the
	// Circle volume name is fine here: newlib's fopen resolves it.
	FILE *pFile = fopen (DOSBOX_CONFIG, "r");
	if (pFile != nullptr)
	{
		fclose (pFile);

		// Handed to the core, so it has to be the spelling the core can
		// canonicalise.  See the comment in kernel.h.
		return DOSBOX_CONFIG_ABS;
	}

	// No config: let the core mount the games directory as C:.
	return DOSBOX_GAME_DIR_ABS;
}

const char *CKernel::NetPanelText (void) const
{
	if (BareNe2000Active ()) return BareNe2000Status ();
	if (m_pNet == nullptr)
	{
		return BareNetPanel (FALSE, FALSE, FALSE, nullptr);
	}

	if (m_pNet->IsRunning ())
	{
		u8 Address[4];
		m_pNet->GetConfig ()->GetIPAddress ()->CopyTo (Address);
		return BareNetPanel (TRUE, TRUE, TRUE, Address);
	}

	return BareNetPanel (TRUE, FALSE, m_pNet->GetNetDeviceLayer ()->IsRunning (),
			     nullptr, m_bNetStatic);
}

boolean CKernel::Initialize (void)
{
	if (!CStdlibAppStdio::Initialize ())
	{
		return FALSE;
	}

	// --- the clock, before anything measures time -------------------------
	// Everything below is timed: the governor's transition delays, the frame
	// pacer, the watchdog, the audio staleness counter.  Until .57 the clock
	// they all used was the raw physical counter treated as microseconds,
	// which is 54 times too fine on a Pi 4 and is why the emulator ran flat
	// out (see bare_time.cpp).  It is measured here, once, against Circle's
	// own 1 MHz clock, so that no other file has to know about CNTFRQ.
	BareTimeCalibrate ();

	// NO banner here.  It used to print the version block twice: once through
	// Banner() on Circle's console (printf + logger, both of which end up on that
	// screen) and then again through Report() as soon as the frame buffer
	// existed.  Two different screens, the same three lines, and the photo of the
	// boot shows exactly that - "BM-DOS 2026-11-09.73 - DOSBox on baremetal
	// Raspberry Pi" printed twice, once by each.  The version block is printed
	// once, below, after BareVideoInit, where it lands on the screen that stays.

	// --- the port's own settings ------------------------------------------
	// Read before the frame buffer exists, because the display mode, log file
	// and network config are in this file.
	TBootConfig Config;
	ReadBootConfig (&Config);

	// Mirror Circle's logger to SD:/dosbox.log when logging is enabled.
	// boot_log = off means NO log at all (neither screen nor SD file), even if
	// log_file keeps its default SD:/dosbox.log.
	if (Config.bHaveLogFile && strcmp (Config.BootLog, "off") != 0)
	{
		BareLogOpen (Config.LogFile);
	}

	if (Config.Warning[0] != '\0')
	{
		Report ("%s", Config.Warning);
	}

	// --- the network (Phase 1: dynamic init after SD: mount) ---------------
	//
	// Circle's CNetDeviceLayer fixes m_DeviceType in its constructor and has no
	// setter.  Constructing CNetSubSystem here - after ReadBootConfig() and
	// BareNetDevice() - passes the actual device (WLAN or Ethernet) and the
	// actual IPv4 settings from boot.conf straight into CNetSubSystem, so WLAN
	// EAPOL frames reach CWPASupplicant through CLinkLayer instead of being
	// routed to an unplugged Ethernet device.
	if (Config.bNetOff)
	{
		Report ("%s", BareNetDescribe (&Config, BARE_NET_OFF, nullptr));
	}
	else if (BareNe2000Requested ())
	{
		Report ("NE2000: %s", BareNe2000NetworkInit ()
			? BareNe2000Status ()
			: "network device unavailable");
	}
	else
	{
		const int nDevice = BareNetDevice ();
		const TNetDeviceType Device = nDevice == BARE_NET_DEVICE_WLAN
					      ? NetDeviceTypeWLAN
					      : NetDeviceTypeEthernet;
		boolean bDeviceReady = TRUE;

		if (Device == NetDeviceTypeWLAN)
		{
			m_pWLAN = new CBcm4343Device (BOOT_CONFIG_NET_WLAN_FIRMWARE);
			if (m_pWLAN != nullptr && m_pWLAN->Initialize ())
			{
				Report ("net: device WLAN");
			}
			else
			{
				Report ("net: WLAN device did not start; no network this boot");
				delete m_pWLAN;
				m_pWLAN = nullptr;
				bDeviceReady = FALSE;
			}
		}
		else
		{
			Report ("net: device Ethernet");
		}

		boolean bNetUp = FALSE;
		if (bDeviceReady)
		{
			m_pNet = new CNetSubSystem (
				BareNetIPAddress (&Config),
				BareNetNetMask (&Config),
				BareNetGateway (&Config),
				nullptr,
				DEFAULT_HOSTNAME,
				Device);

			if (m_pNet != nullptr && m_pNet->Initialize (FALSE))
			{
				bNetUp = TRUE;
			}
			else
			{
				Report ("net: stack failed to initialise; no network this boot");
				delete m_pNet;
				m_pNet = nullptr;
			}
		}

		if (bNetUp && Device == NetDeviceTypeWLAN)
		{
			m_pWPASupplicant = new CWPASupplicant (BOOT_CONFIG_NET_WLAN_CONF);
			if (m_pWPASupplicant == nullptr || !m_pWPASupplicant->Initialize ())
			{
				Report ("net: wpa_supplicant failed to initialise");
			}
		}

		if (bNetUp)
		{
			m_bNetStatic = Config.bHaveIP ? TRUE : FALSE;
			CGlueNetworkInit (*m_pNet);
			BareSDLNetAttach (m_pNet);

			// Non-blocking bring-up: kick CNetTask + wpa_supplicant briefly
			// (<= BARE_NET_KICK_MS) so wpa_supplicant finishes reading and
			// closing SD:/wpa_supplicant.conf (~70 ms on Pi 4) before
			// retro_load_game() touches FatFs, without stalling boot for 8+ s
			// waiting for Wi-Fi scan/association or DHCP.  The frame loop
			// yields every frame so link + DHCP complete in the background,
			// and both dosbox.log and the PetSis status panel report the IP
			// as soon as it comes up.
			const u64 nStartMicros = BareMicros ();
			const u64 nKickMicros = static_cast<u64> (BARE_NET_KICK_MS) * 1000ULL;

			do
			{
				CScheduler::Get ()->Yield ();
				if (m_pNet->IsRunning ())
				{
					break;
				}
			}
			while (BareMicros () - nStartMicros < nKickMicros);

			if (m_pNet->IsRunning ())
			{
				u8 Address[4];
				m_pNet->GetConfig ()->GetIPAddress ()->CopyTo (Address);
				BareSDLNetSetLocalAddress (Address);
				m_bNetLoggedUp = TRUE;
				Report ("%s", BareNetDescribe (&Config, BARE_NET_READY, Address));
			}
			else
			{
				Report ("%s", BareNetDescribe (&Config, BARE_NET_STARTING, nullptr));
			}
		}

		BareLogFlush ();
	}

	// --- how much of this boot goes on the screen --------------------------
	//
	// Read from boot.conf (boot_log = auto|quiet|off) and applied ONCE, here,
	// because it decides how much of what follows is drawn.  2 = all, 1 = the
	// port's own lines and nothing from the core, 0 = nothing at all.
	//
	// The core's log is routed to BareVideoStatusPrint() by bare_time.cpp, which
	// is why this needs a level and not a switch: the port's own progress lines
	// are the ones you need when something fails, and the core's config dump
	// ("Variable dosbox::machine updated to ...") is the one that fills the
	// screen with forty lines nobody reads twice.
	m_nBootLogLevel = 2;
	if (strcmp (Config.BootLog, "quiet") == 0)
	{
		m_nBootLogLevel = 1;
	}
	else if (strcmp (Config.BootLog, "off") == 0)
	{
		m_nBootLogLevel = 0;
	}

	// And told to both the core's log path and the video status overlay, so
	// boot_log = off silences direct BareVideoStatusPrint() debug lines (such
	// as fb:, core: entering retro_load_game, switchThread timeout) as well.
	BareLogSetDisplayLevel (m_nBootLogLevel);
	BareVideoStatusSetMuted (m_nBootLogLevel == 0 ? TRUE : FALSE);

	// --- cmdline.txt has the last word on the display mode ------------------
	//
	// Two frame buffers exist before this function reaches BareVideoInit:
	// Circle's console (CScreenDevice, created by CStdlibAppStdio::Initialize()
	// a few lines above, sized from cmdline.txt's width= / height= or from the
	// maximum the firmware reports when those are absent) and the one this port
	// is about to create.  The console's buffer is built first and is not ours
	// to resize: asking the firmware for a *different* geometry now is a mode
	// change at run time, Circle's own doc/cmdline.txt warns that the firmware
	// may refuse it, and when it half-succeeds the display ends up scanning
	// memory the console wrote text into, in the console's own palette.  That
	// is the garbage of docs/PORTING.md row 86.
	//
	// So the console wins, always, and the port follows it.  boot.conf's
	// "display =" is what scripts/make-sd.sh and scripts/update-sd.sh write into
	// cmdline.txt when the card is built; once the card exists, cmdline.txt is
	// the file the firmware and Circle actually read, and a boot.conf edited
	// afterwards cannot move the mode on its own.  Saying so on the status
	// overlay - and carrying on - is the honest behaviour: the board boots, at
	// the mode the card was built for, and the line tells you which file to
	// edit.  Refusing to boot over it, as this check used to, left the machine
	// dead because of a cosmetic disagreement between two text files.
	//
	// mScreen is the console CStdlibAppScreen already created, and it is
	// protected, which is exactly what a derived class is for.  GetFrameBuffer()
	// hands back the CBcmFrameBuffer that CScreenDevice::Initialize() built from
	// cmdline.txt's width= / height=.
	boolean bDisplayMismatch = FALSE;
	boolean bMismatchFromConf = FALSE;
	unsigned nMismatchReqW = 0;
	unsigned nMismatchReqH = 0;
	{
		CBcmFrameBuffer *pConsoleFB = mScreen.GetFrameBuffer ();

		if (pConsoleFB != nullptr && pConsoleFB->GetWidth () != 0)
		{
			const unsigned nConsoleWidth  = pConsoleFB->GetWidth ();
			const unsigned nConsoleHeight = pConsoleFB->GetHeight ();

			if (   nConsoleWidth  != Config.nWidth
			    || nConsoleHeight != Config.nHeight)
			{
				bDisplayMismatch = TRUE;
				bMismatchFromConf = Config.bHaveDisplay ? TRUE : FALSE;
				nMismatchReqW = Config.nWidth;
				nMismatchReqH = Config.nHeight;

				CLogger::Get ()->Write (GetKernelName (), LogWarning,
							"Display from cmdline.txt %ux%u (config asked %ux%u)",
							nConsoleWidth, nConsoleHeight,
							Config.nWidth, Config.nHeight);
			}

			// The port follows the console, whatever the file said.
			Config.nWidth  = nConsoleWidth;
			Config.nHeight = nConsoleHeight;
			Config.bHaveDisplay = TRUE;

			Report ("display: %ux%u from cmdline.txt",
				Config.nWidth, Config.nHeight);
		}
		// No console object found: nothing can be compared, and the mode from
		// boot.conf (or the default) is the best guess left.
	}

	// --- video ------------------------------------------------------------
	// The screen logger works up to this point.  BareVideoInit switches the
	// display over to our own frame buffer, which is why the status overlay
	// starts immediately afterwards: without it the next failure would be a
	// silent black screen.
	if (!BareVideoInit (Config.nWidth, Config.nHeight))
	{
		CLogger::Get ()->Write (GetKernelName (), LogError,
					"Cannot initialise the display");
		return FALSE;
	}

	m_bDisplayOwned = TRUE;
	BareLogDetachConsole ();
	m_nStatusLine = 0;
	BareVideoStatusReset ();
	{
		char Header0[96];
		snprintf (Header0, sizeof Header0,
			  "BM-DOS %s - DOSBox on baremetal Raspberry Pi", DOSBOX_SNAPSHOT);
		const char *const Header1 = "by @mmoroca & arena.ai 2026";
		CLogger::Get ()->Write (GetKernelName (), LogNotice, "%s", Header0);
		CLogger::Get ()->Write (GetKernelName (), LogNotice, "%s", Header1);
		// Always show the BM-DOS welcome box during boot, even when
		// boot_log = off, and pin it explicitly so internal debug prints can
		// never take its two slots.
		BareVideoStatusSetHeader (Header0, Header1);
	}
	if (bDisplayMismatch)
	{
		// Printed *after* BareVideoInit() owns the framebuffer so the warning
		// actually stays visible on screen even when boot_log = off.
		m_bReportForced = TRUE;
		Report ("display: %s has %ux%u, cmdline.txt gives %ux%u",
			bMismatchFromConf ? "boot.conf" : "the default",
			nMismatchReqW, nMismatchReqH,
			Config.nWidth, Config.nHeight);
		Report ("display: using cmdline.txt; to change it, edit width=%u height=%u there",
			Config.nWidth, Config.nHeight);
		if (Config.nWidth < nMismatchReqW || Config.nHeight < nMismatchReqH)
		{
			Report ("if it is smaller than you asked, overscan: disable_overscan=1");
		}
		m_bReportForced = FALSE;
	}
	Report ("Display %ux%u", Config.nWidth, Config.nHeight);

	// --- scheduler ---------------------------------------------------------
	// The member is constructed at that point (before Initialize() runs at
	// all), and that is the entire job: CScheduler's constructor sets the
	// static instance pointer, there is no Initialize() to call.  Reported here
	// because "is there a scheduler" is the difference between std::thread
	// working and the emulator dying with no message - see kernel.h.
	Report ("scheduler: %s", CScheduler::IsActive () != 0 ? "present" : "MISSING");

	// Clock first, then everything else: without this the SoC never leaves its
	// low rate (see bare_sysinfo.cpp), and every measurement afterwards - the
	// frame rate, the temperature - would be taken at the wrong speed.
	// A ceiling from boot.conf goes in before the governor picks its levels, so
	// that "cpu_max_mhz=1500" means what it says.
	BareSysInfoSetCPUMax (Config.nCPUMaxMHz);
	BareSysInfoSetPerformance ();

	// --- audio ------------------------------------------------------------
	Report ("audio: initialising (%u Hz)", MixerRate);
	if (!BareAudioInit (MixerRate, &mInterrupt))
	{
		Report ("FAIL: cannot initialise audio");
		return FALSE;
	}

	Report ("audio: ok");

	// --- input ------------------------------------------------------------
	Report ("input: initialising");
	if (!BareInputInit ())
	{
		Report ("FAIL: cannot initialise input");
		return FALSE;
	}

	Report ("input: ok");

	// --- optional BIOS Setup window (F2 / DEL at boot) --------------------
	// Shown below the BM-DOS welcome box even when boot_log = off so a user
	// can always reach Setup before dosbox-core starts.  If the user saves
	// changes, Initialize() returns TRUE with m_bRebootAfterSetup armed so
	// Run() -> Cleanup() flushes SD and reboots cleanly.  If they exit with
	// ESC without saving, the welcome box is restored and DOS boots directly.
	{
		constexpr unsigned KeyDelete = 127u;	// RETROK_DELETE
		constexpr unsigned KeyF2     = 283u;	// RETROK_F2
		constexpr unsigned KeyF5     = 286u;	// RETROK_F5

		BareVideoStatusPrintForced ("Press F2 or DEL to enter Setup...");
		BareInputSetUIMode (TRUE);

		boolean bEnterSetup = FALSE;
		const u64 nDeadline = BareMicros () + 1800000ULL;
		while (BareMicros () < nDeadline)
		{
			BareInputPoll ();

			unsigned nKey = 0;
			u8 ucMods = 0;
			boolean bDown = FALSE;
			while (BareInputPopUIKey (&nKey, &ucMods, &bDown))
			{
				if (bDown && nKey == KeyF5 && (ucMods & BARE_UI_MOD_CTRL) != 0)
				{
					BareVideoScreenshot ();
					continue;
				}
				if (bDown && (nKey == KeyF2 || nKey == KeyDelete))
				{
					bEnterSetup = TRUE;
					break;
				}
			}
			if (bEnterSetup)
			{
				break;
			}
			CScheduler::Get ()->MsSleep (15);
		}

		BareInputSetUIMode (FALSE);

		if (bEnterSetup)
		{
			const boolean bSaved = BareSetupRun (BareSysInfoBoardName (),
							     DOSBOX_SNAPSHOT, FALSE);
			if (bSaved)
			{
				// If the user switched boot_log to off in Setup, discard this
				// aborted boot's new dosbox.log (leaving any rotated .bak from
				// the previous boot intact and no empty/stale dosbox.log).
				TBootConfig NewCfg;
				ReadBootConfig (&NewCfg);
				if (!NewCfg.bHaveLogFile || strcmp (NewCfg.BootLog, "off") == 0)
				{
					BareLogDiscard ();
				}
				m_bRebootAfterSetup = TRUE;
				return TRUE;
			}

			// User exited Setup without saving: restore clean boot screen
			// and continue straight into DOS without rebooting.
			BareVideoFill (0x00000000);
			BareVideoStatusReset ();
			{
				char Header0[96];
				snprintf (Header0, sizeof Header0,
					  "BM-DOS %s - DOSBox on baremetal Raspberry Pi",
					  DOSBOX_SNAPSHOT);
				BareVideoStatusSetHeader (Header0, "by @mmoroca & arena.ai 2026");
			}
		}

		// Show immediate feedback once the Setup key window ends so the user
		// sees BM-DOS is loading (especially noticeable when loading a large
		// SoundFont .sf2 or when boot_log = off).
		BareVideoStatusPrintForced ("Starting BM-DOS...");
	}

	// Sync physical keyboard lock LEDs to off so they match DOSBox's clean
	// startup state (startup_state_capslock/numlock = false) even if the user
	// tapped Caps/Num Lock inside BM-DOS Setup before continuing to DOS.
	BareInputResetLEDs ();

	// --- report what we found --------------------------------------------
	const char *pContent = PickContent ();
	Report ("content: %s", pContent);

	// --- the core ---------------------------------------------------------
	Report ("core: init");
	if (!BareCoreInit ())
	{
		Report ("FAIL: DOSBox core did not initialise");
		return FALSE;
	}

	Report ("core: init ok");

	// Every frame boundary inside DOSBox comes back to us here.
	BareCoreSetFrameHook (FrameHook, this);

	// What the core is about to do, asked of the filesystem directly.  fopen()
	// is newlib -> FatFs; std::filesystem::canonical() is libc++ on top of it.
	// retro_load_game() uses the second one first, and fails silently when it
	// throws, so both answers are worth having on screen.
	Report ("%s", BareProbeFile (pContent));
	// The first two are for opendir(), which needs the volume name the same
	// way fopen() does; the last two are the exact strings the core will be
	// given, so they have to work through std::filesystem as well.
	Report ("%s", BareProbeDir ("SD:/dos"));
	Report ("%s", BareProbeDir ("SD:/dosbox"));
	Report ("%s", BareProbeDir ("/dosbox"));
	Report ("%s", BareProbeDir ("/dos"));

	Report ("core: load %s", pContent);
	// Flush buffered boot lines BEFORE retro_load_game() starts reading the
	// SoundFont and dosbox.conf, so the 16 KiB RAM buffer starts empty for the
	// entire core-load phase.
	BareLogFlush ();
	if (!BareCoreLoadGame (pContent))
	{
		Report ("FAIL: cannot load %s", pContent);
		return FALSE;
	}

	Report ("core: load ok");

	// ---------------------------------------------------------------------
	// .65e: the rate at the DOS prompt, and the 1800 MHz nobody asked for
	// ---------------------------------------------------------------------
	//
	// The observed behaviour: the board starts at 600 MHz, jumps to 1500 almost
	// at once and then to 1800 - on the DOS text screen, which needs nothing.
	//
	// It was not the text screen being expensive; it was the pacer running at
	// its sanity ceiling.  dosbox-core announces its rate through
	// SET_SYSTEM_AV_INFO, and only *when the rate changes* - and at boot it
	// never changes, because there is no mode change between "no mode" and
	// "text".  So BareVideoRefreshMilliHz() stayed 0, kernel.cpp fell back to
	// 1000000/nMaxHz (240 Hz, the ceiling that exists to stop a bogus fps from
	// dividing by zero), and:
	//
	//   * the governor asked for a 4.2 ms frame budget on a screen that needs
	//     14.3, so every frame was an overrun and it escalated to 1800;
	//   * the panel could not print a denominator either, which is why the
	//     panel over the prompt says "pace 30 Hz" and nothing else.
	//
	// libretro has the function for exactly this: retro_get_system_av_info()
	// can be called at any time and fills in what the core knows right now.
	// Asking once, after the load (the mode exists by then) and before the
	// frame loop starts, turns "not announced" into the real number without
	// waiting for a mode change that a machine sitting at a prompt will never
	// produce.
	{
		const unsigned nMilliHz = BareCorePollRefreshMilliHz ();

		if (nMilliHz != 0)
		{
			Report ("core: mode refreshes at %u.%03u Hz",
				nMilliHz / 1000, nMilliHz % 1000);
		}
		else
		{
			// Not fatal - the frame loop keeps its ceiling and the panel keeps
			// saying "pace N Hz" - but it has to be findable, because it is the
			// difference between a governor that works and one that pins the
			// board at 1800 MHz on a DOS prompt.
			Report ("WARN: the core did not report a rate; pacing at the ceiling");
		}
	}

	Report ("first frame...");
	BareLogFlush ();

	// Only reached when the load worked; on the failing path the probe lines
	// above are the ones that matter.

	// ---------------------------------------------------------------------
	// The shortcut card, on screen, once
	// ---------------------------------------------------------------------
	//
	// Until .59 the only thing this port ever said about its own keys was
	// "Ctrl+F1 is not available yet", which is true and useless: it names the
	// one thing that does not work while hiding everything that does.  The
	// question worth answering is which of DOSBox's advertised keys exist here - because a DOSBox core on a desktop
	// proposes Ctrl+F1 for its mapper, Ctrl+F9 for shutdown and Ctrl+F12 for
	// cycles, and two of those three do not exist here:
	//
	//   Ctrl+F1  opens DOSBox's mapper, a GUI.  A libretro build has no mapper
	//            GUI at all (it is compiled out with the rest of the SDL frontend
	//            and the mapper lives in the core's own menu), so pressing it
	//            does nothing.  Settings come from dosbox/dosbox.conf.
	//   Ctrl+F9  closes the window.  There is no window; the machine is the
	//            board.  It is listed because DOSBox lists it, and pressing it
	//            does nothing.
	//   Ctrl+F5  screenshot, and it IS ours: F5 goes through to DOS untouched
	//            and only the Ctrl combination is taken (bare_libretro.cpp).
	//   Ctrl+F11 / Ctrl+F12  cycles, handled by the core, and the steps are set
	//            to 2000 in dosbox.conf because DOSBox's defaults (10 and 20)
	//            would need four hundred presses to cross the table.
	//   Insert   DOSBox's "pinhack" view.  Core option, off by default.
	//
	// And the four keys that are this port's own, not DOSBox's:
	//
	//   PetSis            show / hide the status panel
	//   Ctrl+Alt+PetSis   reboot the BOARD (not the emulated machine)
	//   Ctrl+F9           shut down safely (see the note below)
	//
	// Ctrl+F9 was Alt+F12 in a draft, and the draft was wrong: DOSBox's own
	// help calls Alt+F12 turbo, so the key would have meant two things.  Three
	// comment blocks went on saying Alt+F12 for a round after the key had
	// changed, which is worse than a bug - the code was right and the only
	// written record of it was wrong.
	//
	// Ctrl+F9 exists because cutting the power to stop the system is not safe,
	// and the reason is worth stating once, here, where it will be read.
	//
	// FAT (the filesystem on the card) keeps a region it updates out of order
	// with the data, and the SD card itself lies about when a write has landed -
	// it acknowledges into a cache and flushes later.  Pulling power can
	// therefore leave dosbox.conf, the mounts, or a game's save file half
	// written.  Nothing on this port holds the card open between writes, so the
	// exposure is one write, not a whole session... but one write is enough to
	// lose a save, and there is no fsck on a bare metal Pi to fix it afterwards.
	// Ctrl+F9 stops the emulator, hands the audio device back, flushes the card and
	// unmounts the volumes, and then halts the SoC with a message on screen.  At
	// that point cutting the power is safe.
	// Report() and not Banner(), and that is the whole point: this runs after
	// BareVideoInit, so the status overlay owns the screen and Report() writes
	// there (plus the log).  Banner() writes to Circle's console - a different
	// frame buffer that nothing is scanning any more - so these nine lines were
	// being drawn into memory nobody could see, at coordinates that do not match
	// the overlay's, which is the tangle at the bottom of the boot screen.
	Report ("DOS booting.");
	Report ("  PetSis           show/hide the status panel");
	Report ("  Ctrl+Alt+PetSis  reboot the board");
	Report ("  Ctrl+F9          shut down safely, then you may cut power");
	Report ("  Alt+Pause        pause / resume the emulated machine");
	Report ("  Ctrl+F5          screenshot");
	Report ("  Ctrl+F11 / F12   emulated cycles (2000 per press)");
	Report ("  Alt+F12 is NOT implemented: dosbox's own help calls it turbo.");
	Report ("  Settings live in dosbox/dosbox.conf on the card.");

	return TRUE;
}

void CKernel::FrameHook (void *pParam)
{
	auto *pThis = static_cast<CKernel *> (pParam);

	(void) pThis;

	// The core hands control back here once per emulated frame.  Everything
	// that has to happen between frames belongs here rather than in a
	// separate task, so that this port has no scheduling assumptions to get
	// wrong later:
	//
	//   * USB is pumped by bare_input.cpp through the core's input poll
	//     callback, which runs earlier in the same frame.
	//   * Circle's cooperative scheduler is yielded there too.
	//   * Presentation happened synchronously in the video callback.
	//
	// So there is genuinely nothing to do at this instant.  It stays as the
	// hook (a) because a later milestone will put the frame pacing here and
	// (b) so the call site exists and is exercised from day one.
}

namespace {

// What the panel's "pace" field shows, measured once a second by the frame
// loop and read by BuildPanel().  Four numbers, because "va rápido" and "va
// lento" are different faults and one number cannot tell them apart:
//
//   s_PacePresented  frames per second that actually reached the screen
//   s_PaceAsked      frames per second the *loop* asked the core for
//   s_PaceDrives     frame boundaries the emulator produced on its own
//   s_PaceWant       the rate the core announced for the mode (uncapped)
//   s_PaceBudgetHz   the rate the pacer is actually using (capped at 60)
//
// The interesting reading is PacePresented against PaceWant.  If the mode is
// 70 Hz and the display is getting 50, the machine is running 40 % slow even
// though every frame it does produce is on time - and that is invisible in
// every other number the port has.
static unsigned s_PacePresented = 0;
static unsigned s_PaceAsked = 0;
static unsigned s_PaceDrives = 0;
// Boundaries per second: how often the EMULATED MACHINE advanced, as opposed to
// how many pictures reached the screen.  The two are the same number on a
// healthy machine, and the difference between them is the whole question
// "va acelerado" asks.  See the note on s_nBoundaries in bare_thread.cpp.
static unsigned s_PaceBounds = 0;
static unsigned s_PaceWant = 0;
static unsigned s_PaceBudgetHz = 0;
// FALSE until the core has announced a rate.  The panel then prints "pace 31 Hz"
// instead of "pace 31/240": 240 was the internal sanity ceiling and nothing the
// core ever asked for, and showing it as a denominator made a healthy boot look
// like a machine failing to reach 240 frames a second.
static unsigned s_PaceRateKnown = 0;


// Percent of the wall-clock second actually spent waiting for the next frame.
//
// This is the number that answers "va acelerado" directly, and the port did not
// have it.  In a machine that is being paced properly, the frame loop *waits*
// for most of every second and retro_run() costs the rest: 40-90 %.  A loop that
// is not pacing - because its slot has already passed when it looks - waits 0 %
// and calls the emulator as fast as it can, and `pace` does not show it: the
// presented count is produced inside the core, so it can read a plausible 38/70
// while the machine runs at twice its own speed.  This field exists for exactly
// that case: a machine running fast under a healthy-looking pace line.
static unsigned s_PaceWaited = 0;

// Frames the core presented as "the same picture again" in the same second.
// This is the honest answer to "does it have frame skipping": the core's own
// [render] frameskip is 0 and stays 0, but dosbox-core still hands us a null
// buffer when it has nothing new, and the panel never said so.  A value near
// the presented count means the emulator is only producing half the pictures
// its own mode refreshes at - which looks exactly like judder, not like speed.
static unsigned s_PaceDuped = 0;

// Samples of audio discarded in the same second.  A *rate*, not a total, and
// that is the .59 answer to "es normal que salgan drops constantes al iniciar
// sin hacer nada": in a queue that runs near full, the tail of almost every
// batch does not fit, so the total grows for ever and says nothing at all.  The
// rate says everything: a few dozen samples a second out of 44100 is 0.05 % and
// inaudible, while thousands a second is a real problem.
static unsigned s_PaceDropped = 0;

// How long one retro_run() took, averaged over the same second, in tenths of a
// millisecond.  This is the number that explains a low "pace R/W": the panel
// says the emulator is producing R frames a second when its mode asks for W, and
// this says *why* - if a frame costs 33 ms of host time, 30 frames a second is
// exactly what the interpreter can do and no amount of clock or cycles will
// change it.  Written down because two rounds went into the clock before anyone
// measured the thing the clock is supposed to make short enough.
static unsigned s_PaceCallMicros = 0;
static unsigned s_PaceMicrosPublished = 0;	// 0 until the first second is measured

/// \brief The one status line, bottom-left, drawn on top of the emulator.
///
/// Everything that can be measured cheaply and read at a glance, in one line,
/// because the panel must not compete with the game for attention or screen
/// space.  In order: how fast the machine is really running, on how many cores
/// and at what temperature, whether the firmware is slowing it down, and
/// whether the sound device is consuming what it is given.
///
/// What is deliberately NOT here any more: the key counters.  They did their
/// job - they proved the USB path worked - and once typing works they are just
/// four numbers nobody reads.
///
/// What is also not here: a figure per ARM core.  It was tried
/// (PROPTAG_GET_CLOCK_RATE_MEASURED with CLOCK_ID_ARM, which is documented to
/// return one word per core) and the firmware answered nothing, which is why
/// the panel read "core?" on the board.  There is also nothing to show: a Pi 4
/// has one clock tree for all four cores.  So the panel says how many cores
/// there are and at what rate the domain runs.
///
/// The "free" audio number is the honest test of the sound path: it is the
/// room left in the device queue, asked of the device itself.  Stuck at 0 with
/// drops climbing means the device is not taking data; oscillating near the
/// queue size means it is.
///
/// \return A pointer to a static buffer.  Not reentrant, and not meant to be:
///\t   it is called once per second from the frame loop.
const char *BuildPanel (unsigned nMode, const char *pNetPanel)
{
	static char Panel[256];

	unsigned nArmMHz = 0;
	unsigned nVpuMHz = 0;
	unsigned nCelsius = 0;
	BareSysInfoGet (&nArmMHz, &nVpuMHz, &nCelsius);
	(void) nVpuMHz;	// read for completeness; the panel shows the ARM domain

	const unsigned nFirmware = BareSysInfoFirmwareMode ();
	const char *pThrottle = "";
	if (nFirmware & 0x08)
	{
		pThrottle = " SOFT-TEMP-LIMIT";
	}
	else if ((nFirmware & 0x04) != 0 || (nFirmware & 0x02) != 0)
	{
		pThrottle = " THROTTLED";
	}
	else if ((nFirmware & 0x01) != 0)
	{
		pThrottle = " UNDER-VOLTAGE";
	}

	unsigned nFree = 0;
	unsigned nSize = 0;
	u64 nQueued = 0;
	u64 nDropped = 0;
	u64 nSinceWrite = 0;
	const unsigned bHasAudio = BareAudioQueueFrames (&nFree, &nSize);
	BareAudioStats (&nQueued, &nDropped, &nSinceWrite);

	const unsigned nWant = s_PaceWant != 0 ? s_PaceWant : s_PaceBudgetHz;
	const char *pNet = (pNetPanel != nullptr) ? pNetPanel : "";
	// In compact modes (1 & 2, designed to fit 640x480 = 79 chars), always keep
	// the network/IP field when networking is active ("  net ...", "  net DHCP...",
	// "  net 192.168.x.x"), and omit "  net off" to save 9 columns.
	const char *pNetCompact = (strcmp (pNet, "  net off") == 0) ? "" : pNet;

	// Mode 1: Basic (fits 640x480 comfortably, ~52-68 chars).
	if (nMode == 1u)
	{
		char PaceShort[28] = "";
		if (BareCorePaused ())
		{
			snprintf (PaceShort, sizeof PaceShort, "  PAUSED");
		}
		else if (s_PaceRateKnown && nWant != 0 && s_PaceMicrosPublished != 0)
		{
			snprintf (PaceShort, sizeof PaceShort, "  pace %u/%u",
				  s_PacePresented, nWant);
		}
		else if (s_PacePresented != 0)
		{
			snprintf (PaceShort, sizeof PaceShort, "  pace %u Hz",
				  s_PacePresented);
		}

		snprintf (Panel, sizeof Panel, "%s  %u MHz  %uC%s%s%s",
			  BareSysInfoBoardName (), nArmMHz, nCelsius,
			  pThrottle, PaceShort, pNetCompact);
		return Panel;
	}

	// Mode 2: Perf + Audio + Net (fits 640x480, ~66-78 chars even with full IPv4).
	if (nMode == 2u)
	{
		char GovShort[24];
		if (BareCorePaused ())
		{
			snprintf (GovShort, sizeof GovShort, "PAUSED");
		}
		else
		{
			const char *pFullGov = BareSysInfoGovernorState ();
			const char *pOver = strstr (pFullGov, " over");
			size_t nLen = pOver != nullptr
				? static_cast<size_t> (pOver - pFullGov)
				: strlen (pFullGov);
			if (nLen >= sizeof GovShort)
			{
				nLen = sizeof GovShort - 1u;
			}
			memcpy (GovShort, pFullGov, nLen);
			GovShort[nLen] = '\0';
		}

		if (bHasAudio)
		{
			snprintf (Panel, sizeof Panel,
				  "%s w%u%% bd%u dup%u fr %uus %s %u/%u d%u%s",
				  GovShort, s_PaceWaited, s_PaceBounds, s_PaceDuped,
				  s_PaceCallMicros, BareAudioDeviceName (),
				  nFree, nSize, s_PaceDropped, pNetCompact);
		}
		else
		{
			snprintf (Panel, sizeof Panel,
				  "%s w%u%% bd%u dup%u fr %uus no audio%s",
				  GovShort, s_PaceWaited, s_PaceBounds, s_PaceDuped,
				  s_PaceCallMicros, pNetCompact);
		}
		return Panel;
	}

	// Mode 3: Full single-line diagnostic (for 1280x720+).
	char Pace[40] = "";
	{
		if (s_PaceRateKnown && nWant != 0 && s_PaceMicrosPublished != 0)
		{
			snprintf (Pace, sizeof Pace, "  pace %u/%u w%u%% bd%u dup %u%s",
				  s_PacePresented, nWant,
				  s_PaceWaited,
				  s_PaceBounds,
				  s_PaceDuped,
				  s_PaceDrives != 0 ? " +" : "");
		}
		else if (s_PacePresented != 0)
		{
			snprintf (Pace, sizeof Pace, "  pace %u Hz", s_PacePresented);
		}
	}

	const char *pGovernor = BareCorePaused () ? "PAUSED"
						 : BareSysInfoGovernorState ();

	if (bHasAudio)
	{
		snprintf (Panel, sizeof Panel,
			  "%s  %u cores  %u MHz  %uC%s  %s%s  fr %uus  %s %u/%u  drop %u%s",
			  BareSysInfoBoardName (), BareSysInfoCores (),
			  nArmMHz, nCelsius, pThrottle, pGovernor, Pace,
			  s_PaceCallMicros,
			  BareAudioDeviceName (), nFree, nSize, s_PaceDropped,
			  pNet);
	}
	else
	{
		snprintf (Panel, sizeof Panel,
			  "%s  %u cores  %u MHz  %uC%s  no audio  %s%s",
			  BareSysInfoBoardName (), BareSysInfoCores (),
			  nArmMHz, nCelsius, pThrottle, Pace,
			  pNet);
	}

	return Panel;
}

} // namespace

CStdlibApp::TShutdownMode CKernel::Run (void)
{
	if (m_bRebootAfterSetup)
	{
		BareInputDeinit ();
		BareAudioDeinit ();
		return ShutdownReboot;
	}

	// From here on DOSBox owns the frame loop.  retro_run() runs one emulated
	// frame and returns; the video and audio callbacks present its output.
	// We call it in a loop and stop when the core asks to (E_Exit, or "exit"
	// typed at the DOS prompt).
	u64 nFrames = 0;

	// Watchdog state.  The emulator stopping silently is the failure mode this
	// port keeps running into, so the frame loop keeps its own account of what
	// it can *measure*, not of what it has drawn: frames presented, audio
	// queued and dropped, and how long retro_run itself took.  It reports at
	// most once a second, so a stall cannot flood the display.
	//
	// Ten seconds, not two.  Two was chosen saying "far above any legitimate
	// gap (one frame is 16 ms)", and that sentence was wrong about which gaps
	// are legitimate: the shell's own commands (COPY, IMGMOUNT, DELTREE...) are
	// host code that DOSBox runs inside the emulated INT 2Eh (dosbox-core
	// shell.cpp, INT2E_Handler), so the emulated CPU executes nothing until they
	// finish and no frame boundary happens in between.  A COPY that took four
	// seconds therefore took the screen away for the last two of them, printed
	// four lines about a "stall" that was not one, and gave the picture back -
	// a flicker that says nothing and cannot even be read.  Ten seconds leaves
	// ordinary copies alone and is still impossible to miss when the emulator
	// really has died, because that one never resumes.  It is one constant if
	// this ever needs to be different.
	const u64 nStallMicros = 10000000;
	u64 nLastReportMicros = 0;
	u64 nMaxCallMicros = 0;

	// One core call that takes hundreds of milliseconds is a host command, not a
	// slow frame: the shell's own commands (COPY, IMGMOUNT, DELTREE...) run
	// inside the emulated INT 2Eh, so a whole copy is one retro_run() and no
	// emulated time passes while it does (AGENTS.md, "STALL").  Printing it well
	// below the watchdog's ten seconds is what turns "copying is slow" into a
	// number, which is the only clock a copy has: DOS's own clock does not move.
	//
	// 250 ms is fifteen frames' worth; anything under that is the machine being
	// itself.  At most one line a second, because a log that floods is a log
	// nobody reads.
	const u64 nSlowCallMicros = 250000;
	u64 nLastSlowReportMicros = 0;
	u64 nLastPanelMicros = 0;

	// Real time.  This loop is what paces the emulator: the audio path no
	// longer blocks (it drops instead), so an unpaced loop would run DOS as
	// fast as the interpreter can, which looks like a very fast clock and a
	// twitchy keyboard.
	//
	// How fast, exactly: with RUN_SYNC - the libretro "external timing" mode,
	// which is the core's default and the recommended one - the core returns
	// from retro_run() once per *emulated* frame.  A text mode refreshes at
	// 70 Hz and a 320x200 game at 70 Hz too, so the loop is asked for 70
	// frames per second, not 60.  Pacing that at 60 runs the machine 17 %
	// fast, and no amount of "cycles" fixes it: cycles say how much work fits
	// into an emulated frame, not how many frames happen per second.  That is
	// exactly the report - "when the resolution goes down it all seems to go
	// faster and the clock cycles do not fix it".
	//
	// So the target is the rate the core announced (BareVideoRefreshMilliHz,
	// fed from SET_SYSTEM_AV_INFO).
	//
	// Measured from the start of the *first* call so that overtime carries
	// over; re-anchored if the loop falls more than 200 ms behind.
	//
	// ---------------------------------------------------------------------
	// The .57 correction: when this loop cannot sleep, it says so
	// ---------------------------------------------------------------------
	// Until .56 every constant in this block was written in microseconds and
	// compared against a counter that was not one (see bare_time.cpp: Circle's
	// GetClockTicks64() is the 54 MHz physical counter).  The consequence was
	// that "how far behind am I" was always huge, the wait was always skipped,
	// and the emulator ran as fast as the interpreter could be driven - which
	// is exactly the report: *everything* fast, video and audio, and no number
	// of cycles fixes it, because cycles were never the limit.
	//
	// The clock is fixed, but the lesson is worth keeping in the code: a pacer
	// that silently does not pace looks identical to an emulator that is
	// "too fast".  So the loop now counts how many frames it *could not* slow
	// down, and reports that once a second while it is happening.  Frame
	// budget overruns are normal and expected on a Pi 4 without a JIT; what is
	// not normal is never sleeping at all.  Those are different sentences and
	// the panel should not leave which one is happening to be guessed.
	//
	// ---------------------------------------------------------------------
	// .58: the 60 Hz cap was itself a speed error, and it is gone
	// ---------------------------------------------------------------------
	//
	// Until .57 this line said "capped at 60", on the reasoning that a Pi 4
	// without a JIT cannot hold 70 Hz in a game, so pretending to would only
	// make the audio skip.  That reasoning is wrong in one specific way, and
	// the error is easy to get the sign of wrong, so it is written out here:
	//
	//   In RUN_SYNC (the core's default, core_timing = "external") the core
	//   returns from retro_run() once per *emulated* frame, and one emulated
	//   frame is 1/70 s of emulated time in a 70 Hz mode.  The number of
	//   retro_run() calls per real second is therefore the emulated clock:
	//
	//       calling it 60 times a second -> 60/70 = 86 % speed  (slow)
	//       calling it 70 times a second -> 70/70 = 100 % speed
	//
	//   Pacing a 70 Hz mode at 60 does not protect the picture; it makes the
	//   emulated machine run 14 % slow, and it does so *silently*, because
	//   nothing is over budget and nothing complains.  The cap cannot help
	//   when the host is too slow either: if a frame takes 30 ms, the loop is
	//   simply late, does not sleep, and the machine runs at whatever the
	//   interpreter can drive - which is 43 % speed, and that is the honest
	//   limit, not something a cap improves.
	//
	// So the target is the announced rate, full stop.  What is left is a
	// *sanity* ceiling, for the case where the core announces something
	// absurd (a division by a bogus fps would otherwise produce a 0 us budget
	// and a divide by zero later): 240 Hz is above every mode DOSBox can
	// produce (VGA text tops out at 70) and below anything that would make
	// the arithmetic misbehave.
	const unsigned nMaxHz = 240;
	u64 nFrameMicros = 1000000 / nMaxHz;
	unsigned nPacingMilliHz = 0;		// what the current nFrameMicros means

	// Whether the core has announced a rate yet.  It has not, until the first
	// SET_SYSTEM_AV_INFO or the first retrofit of it, and until then the
	// numbers above are placeholders - which is exactly why the panel must not
	// print them.  It did: on the board, the first second of a boot read
	// "pace 31/240", where 240 is this ceiling and not a rate anybody asked
	// for.  A status field that shows an invented number once is a status field
	// whose numbers have to be doubted every time.
	boolean bRateKnown = FALSE;

	// The rate every frame is paced to, as the core announced it.  Kept apart
	// from nFrameMicros (microseconds per frame) because the panel wants the
	// rate in Hz, and because the 1/rate rounding is lossy: a 59.923 Hz mode
	// is 16688 us per frame, and dividing that back gives 59. The panel shows
	// the announced number, not the arithmetic that came out of it.
	unsigned nCoreHz = 0;

	// The last full second the pacer was watched over, for the panel.
	u64 nRefStart = BareMicros ();
	u64 nFrameIndex = 0;

	u64 nPacePresentedStart = BareVideoFramesPresented ();
	u64 nPaceDupedStart = BareVideoDuplicatePresents ();
	u64 nPaceDroppedStart = BareAudioDroppedSamples ();
	u64 nPaceCallMicros = 0;		// sum of retro_run() durations this window
	u64 nPaceYieldMicros = 0;		// sum of end-of-frame network yield durations
	u64 nWaitMicros = 0;			// sum of the time this loop spent waiting
	u64 nPaceMicrosStart = nRefStart;

	// Published once per second and read by BuildPanel() (which lives above
	// this function, hence s_Pace* at file scope - see its declaration).
	unsigned nPaceFrames = 0;		// frames the LOOP asked for
	unsigned nPaceDrives = 0;		// frames the emulator drove by itself
	unsigned nPaceBounds = 0;		// frame boundaries the EMULATED MACHINE reached
	unsigned nPaceBoundsStart = 0;
	u64 nLastChangedForGovernor = BareVideoFramesChanged ();		// ...at the start of this one-second window

	// Track panel mode and pause state transitions so PetSis and Alt+Pause
	// redraw immediately even while paused.
	unsigned nLastPanelMode = 0u;
	boolean bWasPaused = FALSE;

	// Pacer health, reported once a second while it is bad and once when it
	// recovers.  nLateFrames counts frames whose slot had already passed;
	// nZeroWaits counts frames where the wait was not even a microsecond, and
	// a whole second of those is the signature of this bug and of nothing else.
	u64 nLateFrames = 0;
	u64 nZeroWaitFrames = 0;
	u64 nPacerWindowFrames = 0;
	constexpr u64 PacerWindowMicros = 1000000;
	u64 nPacerWindowStart = nRefStart;
	boolean bPacerComplained = FALSE;

	while (!BareCoreWantsExit ())
	{
		// Alt+Pause: do not run the emulator at all.  Everything else in
		// this loop measures how long a frame took and how it compares to
		// its budget; none of that means anything while the machine is
		// stopped, so the whole block is skipped rather than fed zeros -
		// zeros would look like a perfect governor condition and walk the
		// clock down, which is right, but they would also look like a
		// stall to the watchdog, which is not.
		if (BareCorePaused ())
		{
			// Drain queued USB keyboard events at task level while paused so
			// Alt+Pause (resume), PetSis, Ctrl+F5, Ctrl+F9 and Ctrl+Alt+Del
			// all keep working cleanly.
			BareInputPoll ();

			if (BareTakeScreenshotRequest ())
			{
				(void) BareVideoScreenshot ();
			}

			// Refresh the PetSis panel immediately on entering pause, on
			// mode toggle, or once per second so "PAUSED" is visible.
			if (BareVideoFramesPresented () != 0)
			{
				const unsigned nPanelMode = BareVideoFooterMode ();
				const u64 nPauseTickNow = BareMicros ();
				if (!bWasPaused || nPanelMode != nLastPanelMode
				    || (nPanelMode != 0u && nPauseTickNow - nLastPanelMicros > 1000000))
				{
					nLastPanelMode = nPanelMode;
					if (nPanelMode != 0u)
					{
						nLastPanelMicros = nPauseTickNow;
						BareSysInfoRefresh ();
						BareVideoFooter (0, BuildPanel (nPanelMode, NetPanelText ()));
					}
				}
			}
			bWasPaused = TRUE;

			const u64 nPauseEnd = BareMicros () + 20000ULL;
			BareThreadYieldOthers (64, 19000);
			const u64 nPauseNow = BareMicros ();
			if (nPauseNow < nPauseEnd)
			{
				CTimer::SimpleusDelay (static_cast<unsigned> (nPauseEnd - nPauseNow));
			}

			// Re-anchor the pacer on resume: the machine did not run
			// during the pause, so the frame index must not bill it for
			// the wall-clock time that passed.
			nRefStart = BareMicros ();
			nFrameIndex = 0;

			continue;
		}

		// Coming back from pause: force an immediate panel refresh so the
		// "PAUSED" indicator clears without waiting up to 1 s.
		const boolean bJustResumed = bWasPaused;
		bWasPaused = FALSE;

		// --- the slot for this call, paid *before* the call -------------------
		// See the long note further down: the wait used to sit after
		// retro_run(), which is only a pacer while retro_run() returns once per
		// emulated frame.  Paying it up front makes "one call per frame" true
		// even when the core presents several frames inside one call.
		nFrameIndex++;
		{
			const u64 nDue = nRefStart + nFrameIndex * nFrameMicros;
			const u64 nSlotNow = BareMicros ();
			if (nDue > nSlotNow)
			{
				const u64 nWait = nDue - nSlotNow;
				if (nWait < 1000)
				{
					nZeroWaitFrames++;
				}
				// Spend spare pacer time yielding to Circle's background tasks
				// (wifireader, CNetTask, wpa_supplicant) while holding the
				// emulator task parked, then busy-wait only the final sub-ms.
				if (nWait > 500)
				{
					BareThreadYieldOthers (64, static_cast<unsigned> (nWait - 300));
				}
				const u64 nAfterYield = BareMicros ();
				if (nDue > nAfterYield)
				{
					CTimer::SimpleusDelay (static_cast<unsigned> (nDue - nAfterYield));
				}
				nWaitMicros += nWait;
			}
			else
			{
				nLateFrames++;
				nZeroWaitFrames++;

				// Far behind: the frame budget just changed, or the core is
				// simply not keeping up.  Re-anchor so the lag does not
				// accumulate for ever.
				if (nSlotNow - nDue > 200000)
				{
					nRefStart = nSlotNow;
					nFrameIndex = 0;
				}
			}
		}

		const u64 nCallStart = BareMicros ();
		BareCoreRunFrame ();
		const u64 nCallMicros = BareMicros () - nCallStart;

		// One "now" for everything below that compares against the window.  Read
		// here, after the call, so the numbers the panel shows describe the frame
		// that has just happened rather than the one being waited for.
		const u64 nNow = BareMicros ();
		if (nCallMicros > nMaxCallMicros)
		{
			nMaxCallMicros = nCallMicros;
		}

		if (nCallMicros > nSlowCallMicros && nNow - nLastSlowReportMicros > 1000000)
		{
			nLastSlowReportMicros = nNow;
			Report ("HOST: one core call took %llu ms", nCallMicros / 1000);
		}

		nFrames++;

		// Ten frames is enough to prove the core is producing video: if the
		// screen shows this line, the frame loop has run and the black screen
		// is upstream of it (mode change, blank frame, wrong page).
		if (nFrames == 10)
		{
			Report ("core: 10 frames done");
		}

		// Pacing.  Sleep only the remaining part of the frame; if the frame
		// took longer than that (the interpreter is slow at 640x400), there is
		// nothing to wait for and the index re-anchors so the lag does not
		// accumulate for ever.
		// Has the core told us a different rate?  Cheap enough to ask every
		// frame (one load), and it is the only way to notice a game switching
		// from a 70 Hz text screen to a 59.9 Hz VGA mode without a callback
		// into this file.
		{
			const unsigned nMilliHz = BareVideoRefreshMilliHz ();
			if (nMilliHz != nPacingMilliHz)
			{
				nPacingMilliHz = nMilliHz;

				if (nMilliHz != 0)
				{
					// Compute frame budget directly from millihertz so
					// 59.923 Hz -> 16688 us and 70.086 Hz -> 14268 us
					// instead of truncating/rounding to integer Hz first.
					unsigned nClamped = nMilliHz;
					if (nClamped < 1000u)
					{
						nClamped = 1000u;
					}
					if (nClamped > nMaxHz * 1000u)
					{
						nClamped = nMaxHz * 1000u;
					}
					nFrameMicros = (1000000000ULL + nClamped / 2u) / nClamped;
				}
				else
				{
					nFrameMicros = 1000000 / nMaxHz;
				}

				// The announced rate, as announced.  The panel shows it as
				// the denominator of "pace R/W": a mode that asks for 70 and
				// gets 70 reads "pace 70/70", and one that asks for 70 and
				// gets 50 reads "pace 50/70", which is the sentence the
				// user needs.  Before .58 the W was the *budget* (60), so a
				// slow 70 Hz mode read "50/60" and looked healthy.
				nCoreHz = nMilliHz != 0 ? (nMilliHz + 500) / 1000 : 0;
				bRateKnown = nCoreHz != 0;

				// Re-anchor: the frame budget just changed, and keeping the
				// old index would credit or bill the past frames at the new
				// rate.
				nRefStart = BareMicros ();
				nFrameIndex = 0;

				Report ("pacing: %u Hz from the core, running at %u us/frame",
					(nMilliHz + 500) / 1000,
					static_cast<unsigned> (nFrameMicros));
			}
		}

		// ------------------------------------------------------------------
		// .65f: and why the slot is paid up front
		// ------------------------------------------------------------------
		//
		// The order above is the whole fix, so it is stated once: the wait is
		// at the top of the iteration, before retro_run().
		//
		// It used to be here, after the call, and that is only a pace-maker
		// while retro_run() *returns* once per emulated frame.  In the other
		// case - the common one on this port, a game whose blitter draws faster
		// than its own video mode - the core keeps emulating and never comes
		// back, and the video callback inside it presents frame after frame
		// while this loop sits asleep in the middle of one iteration.  The only
		// thing still metering anything was bare_thread.cpp's drive wait, which
		// is capped at one budget and only runs on emulator-driven boundaries:
		// so the machine ran at its own pace *plus* whatever it could steal.
		// That is "la acción y el sonido van acelerados" with a perfectly
		// plausible `pace` reading on screen.
		//
		// Paying the slot before the call makes "one call per frame" true for
		// every call, whether the previous one presented one picture, twelve, or
		// none.  The bookkeeping below - and the governor, the panel and the
		// watchdog - now runs *inside* the slot it just waited for, so none of
		// it is charged to the emulator's budget either.  Where it used to be is
		// exactly how the drift existed.

		// What the panel shows as "pace": frames the loop asked for, frames
		// the emulator drove on its own, and frames actually presented, all
		// over the same wall-clock second.  Measured here because this is the
		// only place that sees all three.
		nPaceFrames++;
		nPaceDrives += BareThreadTrueDrivesSinceReport ();
		nPaceBounds += BareThreadBoundariesSinceReport ();
		nPaceCallMicros += static_cast<unsigned> (nCallMicros);

		// Pacer health, once a second.  Two different sentences on purpose:
		// "over budget" is the interpreter being slow, "no wait at all" is
		// the pacer not working, and conflating them is how .56 spent a round
		// looking at the wrong thing.
		nPacerWindowFrames++;
		if (nNow - nPacerWindowStart >= PacerWindowMicros)
		{
			const u64 nPerFrame = (nNow - nPacerWindowStart) / nPacerWindowFrames;
			const unsigned nAvgCallUs = nPaceFrames != 0
				? static_cast<unsigned> (nPaceCallMicros / nPaceFrames)
				: 0;
			const unsigned nAvgYieldUs = nPaceFrames != 0
				? static_cast<unsigned> (nPaceYieldMicros / nPaceFrames)
				: 0;
			unsigned nVidScaleUs = 0;
			unsigned nVidBlitUs = 0;
			BareVideoTimingTake (&nVidScaleUs, &nVidBlitUs);

			static unsigned s_nOkPaceSeconds = 0;
			const bool bOverBudget = nPerFrame >= nFrameMicros;
			const bool bPacerBroken = (nZeroWaitFrames * 2 >= nPacerWindowFrames)
						  && (nPerFrame * 10 < nFrameMicros * 8);
			const bool bGovIdle = strstr (BareSysInfoGovernorState (), " idle") != nullptr;

			if (bPacerBroken)
			{
				Report ("pace: %llu/%llu frames never waited, %llu us/frame"
					" (budget %u, call %u yld %u vid %u+%uus) - pacer running fast",
					(unsigned long long) nZeroWaitFrames,
					(unsigned long long) nPacerWindowFrames,
					(unsigned long long) nPerFrame,
					static_cast<unsigned> (nFrameMicros),
					nAvgCallUs, nAvgYieldUs,
					nVidScaleUs, nVidBlitUs);
				bPacerComplained = TRUE;
				s_nOkPaceSeconds = 0;
			}
			else if (nZeroWaitFrames * 2 >= nPacerWindowFrames && bOverBudget && !bGovIdle)
			{
				// Host frame legitimately took longer than budget while active
				// (not idling at 600 MHz on a still DOS prompt): report on entry
				// and at most every 10 s instead of flooding once per second.
				if (!bPacerComplained || ++s_nOkPaceSeconds >= 10)
				{
					Report ("pace: over budget, %llu us/frame"
						" (budget %u, call %u yld %u vid %u+%uus)",
						(unsigned long long) nPerFrame,
						static_cast<unsigned> (nFrameMicros),
						nAvgCallUs, nAvgYieldUs,
						nVidScaleUs, nVidBlitUs);
					bPacerComplained = TRUE;
					s_nOkPaceSeconds = 0;
				}
			}
			else if (bPacerComplained)
			{
				Report ("pace: back to %llu us/frame, %llu late of %llu"
					" (call %u yld %u vid %u+%uus)",
					(unsigned long long) nPerFrame,
					(unsigned long long) nLateFrames,
					(unsigned long long) nPacerWindowFrames,
					nAvgCallUs, nAvgYieldUs,
					nVidScaleUs, nVidBlitUs);
				bPacerComplained = FALSE;
				s_nOkPaceSeconds = 0;
			}
			else if (++s_nOkPaceSeconds >= 10)
			{
				const unsigned nWaitPct = nNow > nPaceMicrosStart
					? static_cast<unsigned> (nWaitMicros * 100 / (nNow - nPaceMicrosStart))
					: 0;
				Report ("pace: %s %llu us/frame, %llu fps"
					" (call %u yld %u vid %u+%uus, wait %u%%)",
					bGovIdle ? "idle" : "ok",
					(unsigned long long) nPerFrame,
					(unsigned long long) nPacerWindowFrames,
					nAvgCallUs, nAvgYieldUs,
					nVidScaleUs, nVidBlitUs, nWaitPct);
				s_nOkPaceSeconds = 0;
			}

			// The rates, for the panel.  Presented counts what actually
			// reached the screen; asked counts what the loop requested;
			// drives is what the emulator did without asking.  The three
			// together are the only honest answer to "is it running at its
			// own speed".
			const u64 nPresented = BareVideoFramesPresented ();
			const u64 nDuped = BareVideoDuplicatePresents ();
			if (nPaceMicrosStart != 0 && nNow > nPaceMicrosStart)
			{
				s_PacePresented = static_cast<unsigned> (
					(nPresented - nPacePresentedStart) * 1000000
					/ (nNow - nPaceMicrosStart));
				s_PaceDuped = static_cast<unsigned> (
					(nDuped - nPaceDupedStart) * 1000000
					/ (nNow - nPaceMicrosStart));

				// Drop rate: this second's samples, extrapolated to a
				// second when the window is not exactly one.
				const u64 nDropped = BareAudioDroppedSamples ();
				s_PaceDropped = static_cast<unsigned> (
					(nDropped - nPaceDroppedStart) * 1000000
					/ (nNow - nPaceMicrosStart));
				nPaceDroppedStart = nDropped;
			}
			s_PaceAsked = nPaceFrames;
			s_PaceDrives = nPaceDrives;
			if (nNow > nPaceMicrosStart)
			{
				s_PaceBounds = static_cast<unsigned> (
					(nPaceBounds - nPaceBoundsStart) * 1000000
					/ (nNow - nPaceMicrosStart));
			}
			s_PaceWant = nCoreHz;
			s_PaceRateKnown = bRateKnown ? 1 : 0;

			// What fraction of the second the loop spent *waiting* for its own
			// next frame.  The other side of the coin - how long the emulator
			// took - is `fr` below, and between the two of them a person can
			// tell "the machine is metered" from "the machine is running flat
			// out and something else is producing the pictures".
			if (nNow > nPaceMicrosStart)
			{
				s_PaceWaited = static_cast<unsigned> (
					nWaitMicros * 100 / (nNow - nPaceMicrosStart));
			}

			s_PaceBudgetHz = static_cast<unsigned> (1000000 / nFrameMicros);
			s_PaceMicrosPublished = 1;
			s_PaceCallMicros = nPaceFrames != 0
					 ? static_cast<unsigned> (nPaceCallMicros / nPaceFrames)
					 : 0;

			nPacePresentedStart = nPresented;
			nPaceDupedStart = nDuped;
			nPaceMicrosStart = nNow;
			nWaitMicros = 0;
			nPaceFrames = 0;
			nPaceDrives = 0;
			nPaceBoundsStart = nPaceBounds;
			nPaceCallMicros = 0;
			nPaceYieldMicros = 0;

			nPacerWindowStart = nNow;
			nPacerWindowFrames = 0;
			nZeroWaitFrames = 0;
			nLateFrames = 0;
		}

		// The watchdog is evaluated BEFORE the sleep of this frame, so a long
		// wait cannot itself look like a stall: what it measures is the gap
		// since the last frame the core presented, against two seconds.
		//
		// Screenshots are taken here, not in the keyboard callback where the
		// request arrives.  Writing a BMP to the card blocks for tens of
		// milliseconds - sometimes much longer - and the keyboard callback
		// runs inside the emulator's own call chain, so doing it there stops
		// the emulator and starves the sound device.  Here, the emulator is
		// between frames and has already returned.
		// The clock governor.  It wants two numbers and they are different
		// questions:
		//
		//   nCallMicros    how long the emulated frame took
		//   nFrameMicros   how long it was *allowed* to take
		//
		// Until .57 only the first was passed and the governor compared it
		// against a hard-coded 16.6 ms.  That is right for a 60 Hz mode and
		// wrong for everything else: a DOS text screen is 70 Hz (14.3 ms), so
		// a perfectly paced 70 Hz machine looked like a permanent overrun and
		// the governor climbed to the top level and stayed there.  Passing the
		// budget makes "is this frame late" a question about the mode that is
		// actually running.
		// .65e: and only with a rate the core has actually announced.  Until
		// then nFrameMicros is the sanity ceiling's 1/240 s, which is not a
		// budget anything can be measured against - see the note in
		// BareSysInfoGovernorTick().  Passing 0 says "no measurement" instead of
		// handing the governor a number the port invented.
		// The third argument is the one .65g added, and it is what makes a
		// prompt look like a prompt: whether this frame's picture differs
		// from the last one.  The frame count alone could not say it - a text
		// screen presents seventy identical frames a second - so the board
		// reported itself busy, at 1800 MHz, doing nothing.
		const u64 nChangedNow = BareVideoFramesChanged ();
		const boolean bFrameChanged = nChangedNow != nLastChangedForGovernor;
		nLastChangedForGovernor = nChangedNow;

		BareSysInfoGovernorTick (static_cast<unsigned> (nCallMicros),
					 bRateKnown
						? static_cast<unsigned> (nFrameMicros)
						: 0,
					 bFrameChanged);

		// Does the emulator have something on screen?  A DOS prompt presents no
		// frames, so there is nothing to be slow at and the board belongs at
		// 600 MHz.  "Recently presented" is the cheap test: the counter only
		// moves from the video callback, and one second of silence is the line.
		//
		// The two seconds are not the same thing: the panel is redrawn once a
		// second, the text mode refreshes at 70 Hz but the core only hands back
		// a *frame* when it has one, and a prompt that just scrolled hands back
		// a few and then stops.
		{
			static u64 nLastPresentedFrames = 0;
			static u64 nLastPresentedMicros = 0;
			const u64 nPresented = BareVideoFramesPresented ();
			if (nPresented != nLastPresentedFrames)
			{
					nLastPresentedFrames = nPresented;
				nLastPresentedMicros = BareMicros ();
			}

			BareSysInfoSetCLIActivity (BareMicros () - nLastPresentedMicros > 1000000);
		}

		if (BareTakeScreenshotRequest ())
		{
			// BareVideoScreenshot() writes the line itself, to the same
			// logger and through the same path, so a failure is visible on
			// screen and not only here.
			(void) BareVideoScreenshot ();
		}

		// Cooperative slice for Circle's network/WLAN tasks (wifireader,
		// CNetTask, wpa_supplicant).  Circle's Plan 9 compatibility layer
		// (p9proc.cpp:97-114) calls Yield() inside every qlock() and
		// qunlock(), so BCM43456 ether4330.c needs 18 Yield() round-trips
		// per RX packet (12 in intwait + 6 in wlreadpkt) and 5 per TX
		// packet (txstart).  .89 dropped this slice from 16 to 2 rounds
		// once DHCP came up, which capped wifireader below Doom's 35 Hz
		// lockstep packet rate (~805 yields/s).  64 rounds capped at 2 ms
		// drains up to 3 full packets per frame and costs ~0.2 ms when
		// idle (wpa_supplicant and netphy sleep; wifireader checks one
		// MMIO register and yields).
		if (m_pNet != nullptr || BareNe2000Active ())
		{
			const u64 nYieldStart = BareMicros ();
			BareThreadYieldOthers (64, 2000);
			nPaceYieldMicros += BareMicros () - nYieldStart;
		}

		// Background network completion: once link + DHCP finish during normal
		// emulation, sync the local IP into BareSDLNet, record it once in the
		// log, and refresh the PetSis panel immediately if it is on screen.
		boolean bNetJustCameUp = FALSE;
		if (m_pNet != nullptr && !m_bNetLoggedUp && m_pNet->IsRunning ())
		{
			u8 Address[4];
			m_pNet->GetConfig ()->GetIPAddress ()->CopyTo (Address);
			BareSDLNetSetLocalAddress (Address);
			m_bNetLoggedUp = TRUE;
			bNetJustCameUp = TRUE;

			CLogger::Get ()->Write (GetKernelName (), LogNotice,
						"net: %s %u.%u.%u.%u up",
						m_bNetStatic ? "fixed" : "DHCP",
						static_cast<unsigned> (Address[0]),
						static_cast<unsigned> (Address[1]),
						static_cast<unsigned> (Address[2]),
						static_cast<unsigned> (Address[3]));
		}

		// Deferred log flush: runs here between frames, never from inside
		// CLogger::Write(), so logging can never re-enter FatFs / CEMMCDevice.
		BareLogTick ();

		// The status line, once a second, in the unused strip at the bottom of
		// the display.  Hidden by default; PetSis toggles it (bare_libretro.cpp)
		// and BareVideoFooter() itself returns early while it is hidden, so
		// this costs a clock read and nothing else.
		//
		// It does NOT take the screen away from the emulator - that is the
		// watchdog's job, and only when the emulator has actually stopped.
		// The panel: only the *text* is decided here, once a second.
		//
		// The drawing is not this file's job and this is not where it happens.
		// BareVideoPresent() repaints every line slot on every frame, from the
		// text stored in the slot - which is the only way a line that sits on
		// top of the picture survives a game that rewrites its frame buffer
		// every frame.  Doing it here as well would be a second write of the
		// same pixels per frame, for nothing.
		//
		// So the split is: this loop decides what the panel *says* (and asks
		// the firmware for the temperature at most once a second, because that
		// call is not free), and bare_video.cpp decides when it is *drawn*.
		if (BareVideoFramesPresented () != 0)
		{
			// Cycling the panel with PetSis (0 -> 1 -> 2 -> 3 -> 0) redraws
			// immediately on every mode transition so the user never waits
			// for the next one-second tick.
			const unsigned nPanelMode = BareVideoFooterMode ();
			if (nPanelMode != nLastPanelMode)
			{
				nLastPanelMode = nPanelMode;
				if (nPanelMode != 0u)
				{
					nLastPanelMicros = BareMicros ();
					BareSysInfoRefresh ();
					BareVideoFooter (0, BuildPanel (nPanelMode, NetPanelText ()));
				}
			}

			if (nPanelMode != 0u
			    && (bJustResumed || bNetJustCameUp
				|| BareMicros () - nLastPanelMicros > 1000000))
			{
				nLastPanelMicros = BareMicros ();
				BareSysInfoRefresh ();

				BareVideoFooter (0, BuildPanel (nPanelMode, NetPanelText ()));
			}
		}

		const u64 nSinceCore = BareThreadMicrosSinceHandBack ();
		if (nSinceCore > nStallMicros && BareMicros () - nLastReportMicros > 1000000)
		{
			nLastReportMicros = BareMicros ();

			u64 nQueued = 0;
			u64 nDropped = 0;
			u64 nSinceWrite = 0;
			BareAudioStats (&nQueued, &nDropped, &nSinceWrite);

			const unsigned nHandBacks = BareThreadHandBacksSinceReport ();
			const unsigned nYields = BareThreadEmulatorYields ();
			// Use the pacer's already-accumulated boundary/drive totals:
			// BareThread*SinceReport() were already drained per frame above.
			const unsigned nDrives = s_PaceDrives;
			const unsigned nBounds = s_PaceBounds;

			// The emulator has the screen but is not painting it.  Take the
			// display back: a frozen picture explains nothing (forced past
			// boot_log = off so a genuine stall is always visible).
			BareVideoStatusEnable ();
			m_bReportForced = TRUE;
			Report ("STALL: core silent %llu ms, %u hand-backs",
				nSinceCore / 1000, nHandBacks);
			Report ("STALL: %llu calls, %llu frames, %llu dup, %u yields",
				nFrames, BareVideoFramesPresented (),
				BareVideoDuplicatePresents (), nYields);
			Report ("STALL: %u boundaries/s of which %u self-driven", nBounds, nDrives);
			Report ("STALL: max %llu ms, driving %s, %u self-driven, audio %llu/%llu q/d",
				nMaxCallMicros / 1000,
				BareThreadEmulatorDriving () ? "yes" : "no",
				nDrives,
				nQueued, nDropped);
			m_bReportForced = FALSE;
		}
	}

	// The panel is about to outlive its own data: from here on nothing in this
	// file updates it, so the last text has to be *true for ever*.  Saying
	// "flushing the card" and then going quiet is what left a user watching a
	// frozen screen and guessing; the wording below says what is happening now
	// and, crucially, which of the two possible endings each line is.
	BareVideoFooterSetVisible (TRUE);
	BareVideoFooter (0, "shutting down: stopping the emulator, do NOT cut power yet");

	BareAudioDrain ();

	BareCoreDeinit ();

	if (BareCoreWantsSetup ())
	{
		// Entered from DOS via Ctrl+F1: run BM-DOS Setup while video and USB
		// input are still live, then reboot cleanly (dosbox-core holds static
		// state across the process and cannot safely be re-initialised twice).
		BareSetupRun (BareSysInfoBoardName (), DOSBOX_SNAPSHOT, TRUE);

		BareInputDeinit ();
		BareAudioDeinit ();
		return ShutdownReboot;
	}

	BareInputDeinit ();
	BareAudioDeinit ();

	// Nothing else is written to the panel from here: Cleanup() runs after this
	// function returns and it is the one that flushes the card, so *it* owns the
	// last sentence.  Saying "done" here was the .65e mistake in draft form - it
	// would have been true about the teardown and false about the card.
	BareVideoFooter (0, "emulator stopped: flushing the card");

	// Not BareVideoDeinit(): see CKernel::Cleanup().

	return BareCoreWantsReboot () ? ShutdownReboot : ShutdownHalt;
}
