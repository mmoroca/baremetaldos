//
// bare_time.cpp
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// BM-DOS - time and logging glue.
//
// The whole port measures time through BareMicros(), and until .57 that
// function was lying by a factor of 54.  Everything that decides *when* things
// happen was therefore 54 times too impatient or 54 times too patient:
//
//   * the frame loop's pacer compared a 54 MHz counter against a 16.6 ms
//     budget written in microseconds, concluded it was always late, and never
//     slept - so the only thing limiting the speed of the emulated machine was
//     how fast the interpreter happened to be  ("se nota todo acelerado ...
//     cuando el procesador va mas libre");
//   * the stall watchdog fired after 2 seconds of a counter that advances 54
//     times faster than it thinks;
//   * the clock governor was fed a frame duration 54 times too large, so it
//     saw a permanent overrun and pinned itself;
//   * bare_audio's "micros since the last successful write" was 54 times too
//     large, which is exactly the instrument one would look at to decide
//     whether the sound device is being starved.
//
// The cause is a subtle one and it is worth writing down, because the code that
// had it looked right.  Circle's CTimer has two counters:
//
//   GetClockTicks()   1 MHz, converted internally with CLOCKHZ / CNTFRQ
//   GetClockTicks64() the raw physical counter, *not* converted
//
// On a desktop CPU the two are the same thing.  On a Pi 4 the physical counter
// runs at CNTFRQ_EL0 = 54 MHz, so GetClockTicks64() returns 54 ticks per
// microsecond while its name and its 1 MHz sibling suggest otherwise.  Using it
// directly as a microsecond value - which is what this file did, and what
// Circle's own GetClockTicks() documentation invites - is wrong by CNTFRQ/1e6.
//
// So the raw counter stays (it is still the best time source here: no device
// access, monotonic, safe from any core), and it is converted to microseconds
// by a factor measured at start-up rather than assumed.  The factor is measured
// against GetClockTicks(), which is the same piece of hardware already divided
// to exactly 1 MHz by Circle - so the calibration does not trust a second
// assumption, it checks one against the other.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#include "bare_env.h"

#include <circle/logger.h>
#include <circle/timer.h>
#include <circle/device.h>

#include "bare_logtee.h"

// Defined by the Makefile (APP_DEFINES), the same string `make version` prints.
// The fallback keeps a stale object file from breaking a build configured
// without it - the same arrangement DOSBOX_SNAPSHOT has in kernel.cpp.
#ifndef BARE_LOG_BUILD
#define BARE_LOG_BUILD "unknown"
#endif

#include <cstddef>
#include <cstdio>
#include <cstring>

static const char FromTime[] = "time";
static const char FromCore[] = "core";

namespace {

// Raw physical-counter ticks per microsecond.  0 = not measured yet.
//
// Written once (see BareTimeCalibrate) and read by every BareMicros() call.
// A plain u64 and not an atomic: the value only ever goes 0 -> measured, both
// sides compute the same number, and a reader that sees 0 falls back to the
// uncalibrated path below for one call.  A lock here would be a lock taken
// thousands of times per second for a variable that changes once.
u64 s_nTicksPerMicro = 0;

// How many microseconds one 32-bit rollover of GetClockTicks() covers.  Only
// used while measuring; the wrap is handled in Calibrate().
constexpr u64 CalibrationMicros = 20000;	// 20 ms

/// \brief Measure the physical counter against Circle's microsecond clock.
///
/// Why not read CNTFRQ_EL0 and divide by it: that would be a second assumption
/// stacked on the one that was already wrong.  This measures the *ratio between
/// the two counters Circle hands out*, which is exactly the quantity BareMicros
/// needs, and it stays correct whatever the firmware set CNTFRQ to.
///
/// 20 ms is chosen so that the measurement is good to about one part in 20000
/// even though each of the two reads is a couple of instructions apart: at
/// 54 MHz that is ~1.08 M counter ticks against 20000 microsecond ticks.
u64 MeasureTicksPerMicro (void)
{
	// Sample both counters as close together as possible, twice.
	const u64 nRaw1 = CTimer::GetClockTicks64 ();
	const unsigned nUs1 = CTimer::GetClockTicks ();

	// CTimer::SimpleusDelay() is safe here, and it is worth writing down why,
	// because .85b recorded the opposite and was wrong.  Circle's timer.cpp:
	//
	//     SimpleusDelay (u):   nTicks = u * (CLOCKHZ / 1000000) + 1;
	//                          while (GetClockTicks () - start < nTicks)
	//
	// and GetClockTicks() on AArch64 with USE_PHYSICAL_COUNTER - which
	// include/circle/sysconfig.h:171 defines, and lib/timer.cpp:29 makes
	// mandatory on a Pi 4 - returns
	//
	//      (unsigned) (nCNTPCT * CLOCKHZ / nCNTFRQ)
	//
	// i.e. *already scaled to CLOCKHZ*, not raw counter ticks.  So both sides of
	// that comparison are in CLOCKHZ units and the wait is the length it says.
	// The mistake is easy to make: nCNTPCT * CLOCKHZ / nCNTFRQ looks like a raw
	// read with a stray multiply, and reading only the first half of the line
	// gives "54x too long" - a convincing diagnosis with nothing behind it, made
	// here and retracted here.
	//
	// The corollary is that on this port the calibration below CANNOT disagree:
	// GetClockTicks64() and GetClockTicks() are the same counter with the same
	// scaling, so the ratio is 1 by construction.  The board reports
	// "clock counter: 1 ticks per microsecond (1 MHz)", which is correct and is
	// not evidence that the ratio was measured - on AArch32 or a
	// non-physical-counter build it would be a real measurement.  It stays
	// because it costs 20 ms once and it is the line that would catch a firmware
	// whose CNTFRQ disagrees with the counter.
	CTimer::SimpleusDelay (static_cast<unsigned> (CalibrationMicros));

	const u64 nRaw2 = CTimer::GetClockTicks64 ();
	const unsigned nUs2 = CTimer::GetClockTicks ();

	// The microsecond counter is 32 bit and wraps every 71 minutes; the
	// subtraction is done in unsigned 32-bit arithmetic on purpose so that a
	// wrap in the middle of the measurement does not turn into a 4-billion
	// microsecond interval.
	const unsigned nElapsedUs = nUs2 - nUs1;
	if (nElapsedUs < CalibrationMicros / 2)
	{
		// Too short to divide by, or the clock moved backwards.  Not worth
		// a second attempt: the caller falls back and says so.
		return 0;
	}

	const u64 nElapsedRaw = nRaw2 - nRaw1;
	if (nElapsedRaw == 0)
	{
		return 0;
	}

	// Rounded to the nearest integer.  One microsecond of resolution is all
	// any caller here needs - the finest thing measured is a 14 ms frame.
	const u64 nRatio = (nElapsedRaw + nElapsedUs / 2) / nElapsedUs;

	return nRatio != 0 ? nRatio : 1;
}

} // namespace

void BareTimeCalibrate (void)
{
	s_nTicksPerMicro = MeasureTicksPerMicro ();

	if (s_nTicksPerMicro == 0)
	{
		// The measurement failed.  Treating the raw counter as microseconds
		// is the behaviour of every build before .57: wrong by CNTFRQ/1e6 on
		// a Pi 4, but at least self-consistent and no worse than it was.
		s_nTicksPerMicro = 1;
		CLogger::Get ()->Write (FromTime, LogWarning,
			"cannot measure the clock counter: using raw ticks as microseconds");
		return;
	}

	// This line is the answer to a question that has cost several rounds:
	// if it says 54, every timing constant in the port used to be 54 times
	// off, and the pacer never slept.  If it says 1, the counter really is a
	// microsecond clock and the speed problem is somewhere else.
	CLogger::Get ()->Write (FromTime, LogNotice,
		"clock counter: %llu ticks per microsecond (%llu MHz)%s",
		(unsigned long long) s_nTicksPerMicro,
		(unsigned long long) s_nTicksPerMicro,
		s_nTicksPerMicro == 1 ? "" : " - measured, not assumed");
}

u64 BareMicros (void)
{
	// CTimer::GetClockTicks64() reads the CPU's physical counter register:
	// no device access, no lock, monotonic, and valid from any core.  It is
	// the only time source safe to use once presentation moves to core 1.
	//
	// Divided, not returned raw: see the file header.  A 64-bit divide per
	// call is about thirty cycles, and this is called a couple of dozen times
	// per frame, so it is nothing next to an emulated frame.
	const u64 nRaw = CTimer::GetClockTicks64 ();

	const u64 nTicksPerMicro = s_nTicksPerMicro;
	if (nTicksPerMicro <= 1)
	{
		return nRaw;
	}

	return nRaw / nTicksPerMicro;
}

// How much of this boot is drawn on the screen.  2 until the kernel says
// otherwise, which is what a boot being debugged wants.  A plain static and not
// an atomic: it is written once, before the emulator thread exists.
static unsigned s_nDisplayLevel = 2;

void BareLogSetDisplayLevel (unsigned nLevel)
{
	s_nDisplayLevel = nLevel > 2 ? 2 : nLevel;
}

boolean BareLogDisplayEnabled (void)
{
	// Level 1 still shows this port's own progress, and that does not come
	// through BareLog at all - it comes from CKernel::Report().  So anything
	// that arrives here IS the core speaking, and "enabled" means level 2.
	return s_nDisplayLevel >= 2 ? TRUE : FALSE;
}

void BareLog (int nLevel, const char *pText)
{
	if (pText == nullptr)
	{
		return;
	}

	TLogSeverity severity;
	switch (nLevel)
	{
	case 1:	 severity = LogDebug;	break;
	case 2:	 severity = LogNotice;	break;
	case 3:	 severity = LogWarning;	break;
	default: severity = LogError;	break;
	}

	// DOSBox's own format strings can be long and contain '%': pass them as
	// an argument rather than as a format.
	CLogger::Get ()->Write (FromCore, severity, "%s", pText);

	// Once CLogger's target is the port's own (.85, when a log file is being
	// kept), that target paints the line - and it applied the same boot_log=
	// level and repeat rules on the way.  Painting it here as well would be the
	// same sentence twice whenever the de-duplication table happened to be full,
	// so the rest of this function is the log_file=off path only.
	if (BareLogOwnsPainting ())
	{
		return;
	}

	// One class of error is not worth a line on the display: dosbox-core logs
	// an error per core option when the frontend does not answer
	// RETRO_ENVIRONMENT_GET_VARIABLE.  This port answers five of them from
	// .58 on (bare_coreopts.h) and still leaves the other ~35 to the core's
	// own defaults, on purpose - there is no option UI and the real settings
	// come from dosbox.conf, which the core parses itself.  So the remaining
	// identical "using the default" lines are suppressed here; they cost more
	// than they explain.
	if (strncmp (pText, "RETRO_ENVIRONMENT_GET_VARIABLE", 30) == 0)
	{
		return;
	}

	// boot_log=quiet / off in boot.conf.  The kernel reads the file and publishes
	// the level here exactly once, before the display exists; until then the
	// default is "show everything", which is the right default for the first
	// moments of a boot you might have to debug.  Note that this suppresses the
	// DISPLAY, never the log: CLogger has already been written to two lines
	// above, so the message still reaches tty1 and the serial port.
	if (!BareLogDisplayEnabled ())
	{
		return;
	}

	// Everything else, but not stacked without limit.
	//
	// A message written here is painted in the status column and remembered in
	// a per-line slot (bare_video.cpp), and the slots are repainted on top of
	// the picture once the emulator takes the screen.  So this function is the
	// only writer of "what happened" that can quietly fill the whole screen -
	// and then the thing it is meant to explain is off the bottom of it.  The
	// .61 boot had one harmless core warning per frame boundary from
	// update_gfx_mode() ("SET_SYSTEM_AV_INFO failed.", from a frontend that
	// does not implement the extension - see BareEnvironment), which is a
	// screenful of the same sentence and no diagnosis.
	//
	// So: identical text is not repeated.  THE ONE RULE THAT MATTERS - the
	// release latch.  Any *different* message, at any level, releases the
	// suppression, so a later repeat of the first one is shown again.  Without
	// that, an early warning would silence the same warning for ever, which is
	// the failure mode a "print once" filter always has and this port has
	// already been bitten by once.
	{
		constexpr size_t MaxKeys = 8;

		static char Key[MaxKeys][96];
		static unsigned nKeys = 0;
		static const char *pLast = nullptr;

		if (pLast != nullptr && strcmp (pLast, pText) == 0)
		{
			return;
		}

		bool bKnown = false;
		for (unsigned i = 0; i < nKeys; i++)
		{
			if (strcmp (Key[i], pText) == 0)
			{
				bKnown = true;
				break;
			}
		}

		if (bKnown)
		{
			// Seen before in this run and nothing new since: the screen
			// already says it.
			return;
		}

		if (nKeys < MaxKeys)
		{
			// A bounded copy, and deliberately cut at 95 characters: two lines
			// that differ only past that compare equal, which is fine for a
			// screen that cannot show the rest anyway.  memcpy + an explicit
			// terminator instead of `strncpy (dst, src, sizeof - 1)`, which is
			// correct but which every compiler must warn about because it
			// cannot see the terminator on the next line.  .90: that warning
			// was real and is gone.
			const size_t nLength = strlen (pText);
			const size_t nCopy = nLength < sizeof Key[0] - 1 ? nLength : sizeof Key[0] - 1;
			memcpy (Key[nKeys], pText, nCopy);
			Key[nKeys][nCopy] = '\0';
			nKeys++;
		}

		pLast = Key[nKeys - 1];
	}

	BareVideoStatusPrint (pText);
}

// ---------------------------------------------------------------------------
// The log's second destination: a file on the card (.85, bare_env.h explains why)
// ---------------------------------------------------------------------------
//
// Shape, and it is deliberately shallow:
//
//   CLogger  ->  CBareLogTarget::Write()   the port's own CDevice
//                   |
//                   +-- paints the line, exactly as .68 did (MaybeLogLine)
//                   +-- CBareLogFile::Write()  buffer, 4 KB, flushed at 3/4 or 2 s
//                                 |
//                                 +-- CBareLogFileDevice::Write()  fwrite to FILE*
//
// So there is one place that sees every line (the target), one place that decides
// what is painted (MaybeLogLine, which is the old body of BareLog() unchanged) and
// one place that decides what is kept (CBareLogFile, host-tested by
// `make check-logtee`).  Before .85 the target was never touched: Report() painted
// its own lines and BareLog() painted the core's, and Circle's own messages
// ("genet: MAC address is ...") reached only tty1 - which is why the first network
// test needed a serial cable.
//
// boot_log= keeps its meaning and does not gain one: it decides what is painted.
// The file gets everything, including on a card with boot_log = off, because "do
// not cover the game with text" and "do not keep the record" are different
// requests and .84 only had the first.

namespace {

class CBareLogFileDevice : public CDevice, public TBareLogFileSink
{
public:
	CBareLogFileDevice (void) : m_pFile (nullptr) {}

	~CBareLogFileDevice (void) override
	{
		Close ();
	}

	boolean Open (const char *pPath)
	{
		Close ();

		m_pFile = fopen (pPath, "w");
		if (m_pFile == nullptr)
		{
			return FALSE;
		}

		// Unbuffered on purpose: the buffer that matters is CBareLogFile's.
		// Two layers would turn "flushed to the file" into "flushed to a buffer",
		// which is precisely the lie this feature must not tell.
		setvbuf (m_pFile, nullptr, _IONBF, 0);

		return TRUE;
	}

	void Close (void)
	{
		if (m_pFile != nullptr)
		{
			fclose (m_pFile);
			m_pFile = nullptr;
		}
	}

	int Write (const void *pBuffer, size_t nCount) override
	{
		if (m_pFile == nullptr)
		{
			return -1;
		}

		return (int) fwrite (pBuffer, 1, nCount, m_pFile);
	}

private:
	FILE *m_pFile;
};

// File objects with static storage duration, not new: the log outlives
// everything and a failed allocation here would be a failed allocation during
// logging, i.e. the worst possible moment.  A card with log_file = off never
// touches them.
CBareLogFileDevice s_LogFileDevice;
CBareLogFile s_LogFile (&s_LogFileDevice);
boolean s_bLogFileOpen = FALSE;

CDevice *s_pPreviousTarget = nullptr;
boolean s_bTargetInstalled = FALSE;
CLogger *s_pLogger = nullptr;

// The whole of what the screen gets, and it is the body BareLog() had before
// .85: the boot_log= level, the repeat suppression, and nothing else.
void PaintLine (const char *pText)
{
	if (pText == nullptr || pText[0] == '\0')
	{
		return;
	}

	// boot_log=quiet / off in boot.conf.  This suppresses the DISPLAY, never
	// the file: the line has already been written to CLogger, and the target
	// below keeps it whatever this decides.
	if (!BareLogDisplayEnabled ())
	{
		return;
	}

	// Not stacked without limit: identical text is painted once, and any
	// different line releases the suppression so a later repeat is shown
	// again.  (Long version, with the .61 incident that caused it, in the
	// round where this was written; the rule is the important part.)
	{
		constexpr size_t MaxKeys = 8;

		static char Key[MaxKeys][96];
		static unsigned nKeys = 0;
		static const char *pLast = nullptr;

		if (pLast != nullptr && strcmp (pLast, pText) == 0)
		{
			return;
		}

		bool bKnown = false;
		for (unsigned i = 0; i < nKeys; i++)
		{
			if (strcmp (Key[i], pText) == 0)
			{
				bKnown = true;
				break;
			}
		}

		if (bKnown)
		{
			return;
		}

		if (nKeys < MaxKeys)
		{
			// A bounded copy, and deliberately cut at 95 characters: two lines
			// that differ only past that compare equal, which is fine for a
			// screen that cannot show the rest anyway.  memcpy + an explicit
			// terminator instead of `strncpy (dst, src, sizeof - 1)`, which is
			// correct but which every compiler must warn about because it
			// cannot see the terminator on the next line.  .90: that warning
			// was real and is gone.
			const size_t nLength = strlen (pText);
			const size_t nCopy = nLength < sizeof Key[0] - 1 ? nLength : sizeof Key[0] - 1;
			memcpy (Key[nKeys], pText, nCopy);
			Key[nKeys][nCopy] = '\0';
			nKeys++;
		}

		pLast = Key[nKeys - 1];
	}

	BareVideoStatusPrint (pText);
}

class CBareLogTarget : public CDevice
{
public:
	int Write (const void *pBuffer, size_t nCount) override
	{
		if (pBuffer == nullptr || nCount == 0)
		{
			return (int) nCount;
		}

		// Screen: a line longer than this is cut here and reaches the file
		// whole, because the file is written from pBuffer below.  256 is
		// STATUS_LINE_CHARS and then some; the screen cannot hold more anyway.
		char Line[256];
		const size_t nLength = nCount < sizeof Line - 1 ? nCount : sizeof Line - 1;
		memcpy (Line, pBuffer, nLength);
		Line[nLength] = '\0';
		PaintLine (Line);

		// File: buffered, and a no-op when log_file = off.
		if (s_bLogFileOpen)
		{
			s_LogFile.Write (pBuffer, nCount, (u32) (BareMicros () / 1000));
		}

		return (int) nCount;
	}
};

CBareLogTarget s_LogTarget;

} // namespace

boolean BareLogOwnsPainting (void)
{
	return s_bTargetInstalled;
}

void BareLogOpen (const char *pPath)
{
	if (pPath == nullptr || pPath[0] == '\0' || s_bLogFileOpen)
	{
		return;
	}

	// The target becomes the port's before the file is even tried, so that a card
	// whose log file cannot be opened keeps the .68 behaviour (the screen paints
	// Circle's lines as well) instead of losing them altogether.
	CLogger *const pLogger = CLogger::Get ();
	if (s_pLogger == nullptr)
	{
		CDevice *const pTarget = pLogger->GetTarget ();
		if (pTarget != &s_LogTarget)
		{
			s_pPreviousTarget = pTarget;
			pLogger->SetNewTarget (&s_LogTarget);
		}

		s_pLogger = pLogger;
	}

	s_bTargetInstalled = TRUE;

	if (!s_LogFileDevice.Open (pPath))
	{
		// One line, on the screen and on tty1: a card that asked for a log and
		// did not get one has to hear about it.  The boot goes on.
		pLogger->Write ("log", LogWarning,
			"cannot write %s; the log stays on the screen only", pPath);
		return;
	}

	s_bLogFileOpen = TRUE;

	// Self-describing: a log that does not say which build produced it is a log
	// about nothing.  BARE_LOG_BUILD is the Makefile's version string, the same
	// one "make version" prints, so a log and a bug report can be matched up
	// without asking.
	pLogger->Write ("log", LogNotice, "%s opened (BM-DOS %s)", pPath,
		BARE_LOG_BUILD);
}

void BareLogClose (void)
{
	if (!s_bLogFileOpen)
	{
		return;
	}

	s_LogFile.FlushNow ();
	s_LogFileDevice.Close ();
	s_bLogFileOpen = FALSE;

	s_bTargetInstalled = FALSE;

	// And the target goes back to what it was, so that anything logged after
	// this (the shutdown lines, Circle's own) does not land nowhere.
	if (s_pLogger != nullptr)
	{
		s_pLogger->SetNewTarget (s_pPreviousTarget);
		s_pLogger = nullptr;
		s_pPreviousTarget = nullptr;
	}
}
