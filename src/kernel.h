//
// kernel.h
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// BM-DOS - the Circle application around the DOSBox core.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#ifndef _kernel_h
#define _kernel_h

#include <circle_stdlib_app.h>
#include <circle/sched/scheduler.h>
#include <circle/types.h>

// circle_stdlib_app.h uses strcmp() in an inline method but does not include
// <cstring> itself; with libc++ the transitive includes usually cover it, with
// other configurations they do not.  Cheap insurance, and it documents why the
// include is here.
#include <cstring>

// boot.conf's parser, needed by the member that keeps what the file said (see
// `TBootConfig mConfig` below).  It is a header of the port's own, it needs
// nothing from Circle, and it is the file `make check-bootconf` compiles.
#include "platform/boot_config.h"

// Where the emulator looks for things on the SD card.  One place, so the
// kernel and the core cannot disagree.
//
// Two spellings, and which one is used depends on who is asking:
//
//   DOSBOX_*      with the volume name.  newlib's fopen()/opendir() go through
//                 Circle's FatFs glue, which needs "SD:" to know which drive.
//   DOSBOX_*_ABS  without it.  std::filesystem (libc++ over newlib) has no idea
//                 what a volume name is: a path starting with "SD:/" is a
//                 relative path whose first component is a directory called
//                 "SD:", and std::filesystem::canonical() on it throws or
//                 resolves to nonsense.  dosbox-core canonicalises the path it
//                 is given before doing anything else, so the path handed to
//                 retro_load_game() must be the absolute one.
#define DOSBOX_ROOT		"SD:"
#define DOSBOX_CONFIG		"SD:/dosbox/dosbox.conf"
#define DOSBOX_GAME_DIR		"SD:/dos"

#define DOSBOX_CONFIG_ABS	"/dosbox/dosbox.conf"
#define DOSBOX_GAME_DIR_ABS	"/dos"

// ---------------------------------------------------------------------------
// CKernel - what the rest of the port is attached to
// ---------------------------------------------------------------------------
//
// This class is the whole application in the Circle sense: Circle's startup code
// constructs it (which initialises the hardware, see the constructor in
// kernel.cpp), calls Initialize() once and Run() once, and halts or reboots when
// Run() returns.
//
// The three things worth knowing before reading the implementation:
//
//  * Initialize() is where BM-DOS decides its own shape: it takes the frame
//    buffer first, so that every later message can be *seen*, and only then
//    starts the emulator.  Order matters here and the comments say why.
//
//  * Run() is the emulator's frame loop.  It calls retro_run() in a loop, paces
//    it to 60 Hz, and runs the watchdog and the status panel between frames.
//    Everything that has to happen "while DOS is running" happens there, in
//    one place, on the emulator's own thread of control - which is what makes
//    this port free of scheduling assumptions (see bare_thread.cpp).
//
//  * Nothing here touches DOSBox directly: this class talks to the bare_*
//    platform functions declared in platform/bare_env.h, which are the layer
//    that knows about DOSBox.  Keeping the boundary there is what lets the
//    platform layer be read on its own.
// ---------------------------------------------------------------------------
// .83: the base class brings the network, and the port brings the waiting
// ---------------------------------------------------------------------------
//
// IPX is UDP inside, and UDP has to come from somewhere.  circle-stdlib has one
// class that brings the network up, `CStdlibAppNetwork`
// (circle-stdlib/include/circle_stdlib_app.h), and this port inherits from it
// instead of owning an equivalent by hand: it is the same chain one step further
// along, CStdlibAppNetwork -> CStdlibAppStdio -> CStdlibAppScreen -> CStdlibApp,
// so everything the port already did keeps working and only the network is new.
//
// What it adds:
//
//   CNetSubSystem mNet         the stack.  boot.conf's net=/ip=/netmask=/gateway=
//                              are applied to its CNetConfig just before
//                              Initialize() (see kernel.cpp; the network needs
//                              boot.conf, so it starts after the base class).
//   CBcm4343Device mWLAN       the Pi's own WLAN chip (Pi 3/4/5/Zero W).
//   CWPASupplicant mWPASupplicant
//                              reads wpa_supplicant.conf from the card.
//   CScheduler mScheduler      Circle's cooperative scheduler, inherited and NOT
//                              declared here - it has a history (below).
//
// The order the base class needs is the one its own Initialize() uses; the
// unbounded wait that comes with it is replaced by a bounded one, because this
// port owns the screen (bare_net.h says why):
//
//   1. CStdlibAppNetwork::InitializeNoWaitForActivate ()   <- screen, USB, FatFs,
//      stdio, and the network *object*; does not wait
//   2. boot.conf is read here, because it is on the card the line above mounted
//   3. mNet.GetConfig()->SetIPAddress/SetNetMask/SetDefaultGateway(), from it
//   4. mNet.Initialize (FALSE)  and a bounded wait on mNet.IsRunning ()
//   5. CGlueNetworkInit (mNet)  (the base class does it in its own Initialize,
//      which this port does not call - see kernel.cpp)
//
// And what is NOT done, on purpose: `mNet.Process()` from the frame loop.
// Circle's CNetSubSystem::Initialize() ends with `new CNetTask (this)`, a CTask
// whose Run() loops on Process() and yields.  The frame loop yields to the
// scheduler every frame, so the network task gets its slices by itself; calling
// Process() as well would run DHCP and ARP twice per frame.
//
// ---------------------------------------------------------------------------
// The scheduler, and the mistake this round made with it
// ---------------------------------------------------------------------------
//
// `.83` first shipped with a `CScheduler mScheduler` declared in this class,
// carried over from CStdlibAppStdio, which has none.  That was wrong, and it is
// wrong in the worst way: Circle's CScheduler constructor is
//
//     assert (s_pThis == 0);
//     s_pThis = this;
//
// so a second instance aborts the board *before the first line of the boot*.  And
// there WAS a second one, because CStdlibAppNetwork declares
//
//     protected: CScheduler mScheduler;
//
// by itself.  Two consequences, both worth remembering:
//
//   * Derived members are constructed BEFORE the base subobject, so the derived
//     `mScheduler` is the one that sets s_pThis first and the base's constructor
//     is the one that asserts.  The abort came from the base class, not from
//     this one.
//   * It did not look like a bug in the source: Circle's assert in a bare-metal
//     build ends in halt(), and a Pi that never lights its screen after the
//     rainbow looks like a dead card or a wrong kernel name in config.txt.
//
// So this class declares no scheduler of its own.  It inherits one from
// CStdlibAppNetwork, which is the one CScheduler::Get() returns and the one
// bare_input.cpp and libc++'s std::thread already use.
//
// (The .54 note that used to live here - "CStdlibAppStdio has no scheduler, so
// Get() returned null and CTask's constructor dereferenced it" - was correct at
// the time and stopped being relevant at .83, when the base class changed.)
//
class CKernel : public CStdlibAppNetwork
{
public:
	CKernel (void);
	~CKernel (void);

	virtual bool Initialize (void) override;
	virtual TShutdownMode Run (void) override;
	virtual void Cleanup (void) override;

private:

	/// \brief Everything boot.conf said, read once at the start of Initialize().
	///
	/// It is a member and not a local because two different stages need it at two
	/// different moments: the network, which is started while the base class's
	/// Initialize() has only just returned, and the display, which is created a
	/// little later.  Reading the file twice would be two chances to read it
	/// differently, and the values cannot change during a session.
	///
	/// Nothing writes to it after ReadBootConfig() returns.
	TBootConfig mConfig;

	/// \brief How much of the boot is written to the screen once the port owns
	///	   it: 2 = everything, 1 = this port's lines only (boot.conf
	///	   boot_log=quiet), 0 = nothing (boot_log=off).  Decided once, from
	///	   boot.conf, before the display is created.
	unsigned m_nBootLogLevel;

	/// \brief Set while a message must be shown even with boot_log = off.
	///	   Used by the display-mismatch check: a boot that stops with nothing
	///	   on screen looks like a dead card.
	boolean m_bReportForced;

	/// \brief Decide what to boot: the .conf if present, otherwise the game
	///	   directory.  Returns a static string, or nullptr when there is
	///	   nothing to boot.
	const char *PickContent (void) const;

	/// \brief Frame hook: called by the core at every frame boundary.
	static void FrameHook (void *pParam);

	/// \brief Report progress.  Goes to the console *and* to the frame
	///\t   buffer once the frame buffer exists.
	///
	/// Two destinations on purpose, and the duplication is not laziness:
	///
	///   * Circle's logger goes to the serial port and to the firmware's
	///     console, which is what you read from a terminal when the display is
	///     the thing that is broken;
	///   * the frame buffer is what a Pi with an HDMI cable shows.
	///
	/// The second one only exists after BareVideoInit(), which is why the
	/// lines before it are console-only and why the frame buffer is taken as
	/// early as possible.
	///
	/// The screen logger is not enough on its own: Circle's logger writes
	/// through the firmware's console, and the moment CBcmFrameBuffer is
	/// initialised the display stops scanning that buffer out.  Everything
	/// logged after BareVideoInit would be invisible, which is exactly the
	/// window where the interesting failures are.
	void Report (const char *pFormat, ...);

	/// \brief Lines of status text written so far.
	unsigned m_nStatusLine;

	/// \brief Set once nothing more can be shown on screen.
	boolean m_bDisplayOwned;
};

#endif
