//
// boot_config.h
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
//
// This file is original to BM-DOS unless stated otherwise, and is distributed
// under the GNU General Public License version 3.  The binary it is part of
// links Circle and DOSBox-core (both GPL), so GPL-3.0 is what it inherits.
// See LICENSE in the repository root.
//
// BM-DOS - the port's own settings file, /boot.conf on the card.
//
// This is a header with the whole implementation in it, and that deserves an
// explanation, because a header with code is normally a mistake.
//
// The problem it solves: the display mode has to be known before the frame
// buffer is created, which is inside CKernel::Initialize(); and the only file
// file meant to be edited after flashing a card is this one.  That puts the
// parser in kernel.cpp - the one file the host cannot compile (circle_stdlib_app.h
// and the entire kernel come with it).  The parser has no business being
// untestable, so it lives here: no Circle, no CStdlibApp, no iostream, only
// <cstdio>, <cstdarg> and <cstring>.  scripts/hostcheck/bootconf_test.cpp
// includes this header directly and feeds it the files people actually write.
//
// Which is also why version 1 of this arrangement was wrong in a way only a
// board build could show: the functions below were `void Trim (char *)` and
// friends, i.e. *external definitions in a header*.  That links only while
// exactly one translation unit includes the file, and until .83 that was true by
// luck (kernel.cpp, and nobody else).  .83 needs TBootConfig in kernel.h - for
// the member that keeps the settings - so main.cpp includes it, and bare_net.h
// includes it too, and the linker said so four times:
//
//     multiple definition of `Trim(char*)'
//     multiple definition of `BootConfigWarn(TBootConfig*, char const*, ...)'
//     multiple definition of `ParseIPv4(char const*, unsigned char*)'
//     multiple definition of `ReadBootConfig(TBootConfig*)'
//
// Every function here is now `static inline`: the header stays a header, every
// unit gets its own copy, and `make check-bootconf` still compiles it directly.
// Anything added from now on is `static inline` too.
//
// If you are about to #include this from a second translation unit: don't.  It
// has non-inline functions on purpose (static would mean a copy per unit and a
// -Wunused-function the moment one unit does not use it).  kernel.cpp is its
// only client.
//
// The format is deliberately dull: one "key = value" per line, '#' comments,
// anything unknown ignored but reported.  A config parser that can fail is a
// way to make a bare metal board unbootable from a text editor.
//
#ifndef BM_DOS_BOOT_CONFIG_H
#define BM_DOS_BOOT_CONFIG_H
//
// This file is original to BM-DOS unless stated otherwise, and is distributed
// under the GNU General Public License version 3.  The binary it is part of
// links Circle and DOSBox-core (both GPL), so GPL-3.0 is what it inherits.
// See LICENSE in the repository root.

#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cstddef>

// Where the file lives.  "SD:" because newlib's fopen() goes through Circle's
// FatFs glue, which needs the volume name to know which drive (bare_fs.cpp
// explains the two spellings).
//
// Overridable on purpose, and only for one caller: scripts/hostcheck/
// bootconf_test.cpp compiles with -DBOOT_CONFIG='"boot.conf"' so that the
// fixture files land in its working directory instead of a path that does not
// exist on the host.  The firmware build never defines it, so on the board this
// is always the line below.
#ifndef BOOT_CONFIG
#define BOOT_CONFIG		"SD:/boot.conf"
#endif

// Display mode we ask the firmware for, unless boot.conf says otherwise.
//
// Why this is a choice at all: every frame the emulator produces is converted
// from its own palette and copied into this buffer, so the cost of a frame is
// proportional to the number of pixels here, not to the size of the DOS screen.
// At 1920x1080 that copy is 2 million pixels per frame - 124 MB/s at 60 Hz - and
// on a Pi 4 with no JIT it is the single largest fixed cost of the port.  At
// 1280x720 it is 0.9 million pixels per frame.
//
// 1280x720 is the default because it is the mode a 1080p panel scales *exactly*
// - one output pixel becomes 1.5, and the firmware's scaler does that without
// the blur of a non-integer ratio - and because DOS graphics are 320x200 and
// 640x480, which want a multiple of 320 wide more than they want 1080 lines of
// vertical resolution.
//
// Change it in /boot.conf on the card (see sd/boot.conf), not here: recompiling
// to try another mode is a five-minute round trip, and this is a setting people
// should try and keep.
static constexpr unsigned DefaultDisplayWidth = 1280;
static constexpr unsigned DefaultDisplayHeight = 720;

// The largest mode this port will accept from the config file.  Not a display
// limit - it is a sanity limit on a file that a user can edit by hand, so that
// "display=99999x99999" cannot make the firmware fail in a confusing way.
static constexpr unsigned MaxDisplayWidth = 1920;
static constexpr unsigned MaxDisplayHeight = 1080;

// ---------------------------------------------------------------------------
// The parser
// ---------------------------------------------------------------------------
//
// Why this file exists at all, and why it is not dosbox.conf: dosbox.conf is
// parsed by DOSBox, so by the time DOSBox reads it the frame buffer already
// exists and the display mode has already been asked for.  A display mode has
// to be known *before* video initialisation, which is the second thing this
// kernel does.  So the port has its own four-line file, read with fopen() as
// soon as Circle has mounted the card.
//
// The format is deliberately dull: one "key = value" per line, '#' comments,
// anything unknown ignored and *reported*.  A config parser that can fail is a
// way to make a bare metal board unbootable from a text editor.
struct TBootConfig
{
	// bool, not Circle's boolean: this header has to compile on the host (see
	// the top of the file), and boolean/TRUE/FALSE only exist in Circle.  The
	// caller converts, which is whoever asked the question.

	unsigned nWidth;
	unsigned nHeight;
	bool bHaveDisplay;			// true = the file chose the mode
	unsigned nCPUMaxMHz;		// 0 = let the firmware decide
	char Mode[16];			// "auto", "performance", "powersave"

	// How much of the boot writes to the screen once the port owns it:
	//
	//   "auto"  everything, which is what a boot you have to debug needs
	//   "quiet" the version block and the panel, nothing from the core
	//   "off"   nothing at all: straight to the picture
	//
	// "quiet" is the useful one.  The core's own messages are what fills the
	// screen at boot (forty of them, "Variable dosbox::machine updated to ..."),
	// and their only purpose is to tell you that a config file was read.  Nobody
	// reads that twice.  "off" also hides the version block, so it is for a
	// card that is finished, not for one being worked on.
	char BootLog[8];		// "auto", "quiet", "off"

	// What the file said that could not be used.  ReadBootConfig is a plain
	// function on purpose (it runs before anything else exists and has no
	// business touching the kernel), so it cannot call CKernel::Report();
	// it collects the complaint and the caller prints it, through Report(),
	// so the line also reaches the frame buffer's status overlay.
	// ---------------------------------------------------------------------
	// Red.  The kernel reads every field below: device and addresses before
	// mNet.Initialize(), the log file right after this function returns.  (This
	// note used to say "none of this is read by the kernel yet" - true in the
	// round the parser landed, false since .84.)
	//
	// Four keys, all optional, all in this file because this is the file that
	// lives on the card and is meant to be edited:
	//
	//   net = dhcp | off          (default: dhcp)
	//   ip = a.b.c.d              fija; si aparece, no se usa DHCP
	//   netmask = a.b.c.d         solo tiene sentido con ip
	//   gateway = a.b.c.d         solo tiene sentido con ip
	//
	// DHCP is the default because it is the one that works on a network you
	// did not configure, and because Circle takes it when it is given no
	// address at all.  Writing an ip= line switches to the fixed address: it
	// is not a separate switch, so the two cannot disagree.
	//
	// The addresses are kept as four bytes, not as a 32-bit number, because
	// that is what Circle's CNetSubSystem constructor takes (const u8 *) and
	// keeping them in the file's own form means no byte order to get wrong.
	// bHaveIP is the switch; the other two are only copied when it is set.
	bool bHaveIP;
	unsigned char IPAddress[4];
	bool bHaveNetMask;
	unsigned char NetMask[4];
	bool bHaveGateway;
	unsigned char Gateway[4];
	bool bNetOff;			// net = off

	// The boot log, in a file as well as on the screen (.85).
	//
	// Why the log needs a file at all is in bare_env.h (BareLogOpen); why it is a
	// setting and not always-on is here: an SD card write is not free on a machine
	// that is emulating a 486, and a card used for games does not necessarily want
	// a text file per session.  So:
	//
	//   log_file = off        no file, screen only (what .84 did)
	//   log_file = SD:/x.log  that path; the file starts empty at every boot
	//
	// Default on, because the first network test must not need a serial cable, and
	// because "the log is only on the screen" is what makes a bug report say "it
	// hung" and nothing else.
	//
	// 64 bytes: enough for a path on a FAT card, and a bound so a typo cannot make
	// a 3000-character filename appear in a 96-byte warning.
	bool bHaveLogFile;
	char LogFile[64];

	// The clock governor (.85b).  Same shape, same reason: an option that was
	// argued about on a board while the hardware was already there and not used.
	//
	//   governor = auto    the existing policy (three levels, temperature veto)
	//   governor = fixed   one level only, the top one, which in this port is
	//                      also what ClockThrottle() asks the firmware for - i.e.
	//                      "do not let the clock move while I measure something"
	//
	// Why it exists at all: the .85 board log shows the emulator running a 43-38
	// fps DOS screen while the governor's own policy has three levels and a
	// 2-second escalation.  Whether the clock is the cause cannot be answered from
	// a log where the clock is moving, so the ability to hold it still is part of
	// the measurement, not a feature.
	char Governor[8];			// "auto" | "fixed"

	// Where the boot log keeps how long each of the slow parts took, .85b.
	//
	//   boot_timing = on   two lines at the end of the boot: the time to the
	//                      network, and the time to the first frame.  On the .85
	//                      board the first frame took 8.0 s and 5.95 s of that was
	//                      the 7.4 MB SoundFont being read from the SD card at
	//                      1.2 MB/s - a number nobody had, and the reason "DOS
	//                      takes ages to appear" had no answer.
	//   boot_timing = off  nothing.  The lines cost two clocks and no I/O.
	bool bBootTiming;

	char Warning[96];
};

// ---------------------------------------------------------------------------
// static inline, and it is not a style choice (.83)
// ---------------------------------------------------------------------------
//
// This header defines functions.  It has done since .65 and it worked until this
// round for one reason and not by design: only ONE translation unit included it
// (kernel.cpp).  .83 is the round where that stopped being true - kernel.h has to
// name TBootConfig for the member that keeps the file's settings, so main.cpp
// includes it too, and bare_net.h includes it for the same type, so bare_net.cpp
// does as well.  Three objects defining Trim(), BootConfigWarn(), ParseIPv4() and
// ReadBootConfig(), and a link that says so:
//
//     multiple definition of `Trim(char*)'
//     build/src/kernel.o: first defined here (build/src/main.o)
//
// `static inline` is the fix that keeps the header a header: every translation
// unit gets its own copy, the linker has nothing to merge, and the compiler is
// free to inline or not.  The alternative - move the bodies to a .cpp - was
// rejected for one reason: `make check-bootconf` compiles this header *directly*
// into a small program with no extra object file, and that is the property that
// makes the parser testable at all.
//
// ---------------------------------------------------------------------------
// Trim
// ---------------------------------------------------------------------------
static inline void Trim (char *p)
{
	// Leading and trailing spaces, in place.  Written out because strtok() on a
	// const string and strdup() on a bare metal board are both traps.
	char *pStart = p;
	while (*pStart == ' ' || *pStart == '\t')
	{
		pStart++;
	}

	if (pStart != p)
	{
		memmove (p, pStart, strlen (pStart) + 1);
	}

	size_t n = strlen (p);
	while (n != 0 && (p[n - 1] == ' ' || p[n - 1] == '\t' || p[n - 1] == '\r'
			  || p[n - 1] == '\n'))
	{
		p[--n] = '\0';
	}
}

// One complaint per file is enough: the first one is the one to fix, and the
// buffer is 96 bytes because Report's own line buffer is 160 and the overlay
// truncates anyway.  Kept dumb on purpose.
static inline void BootConfigWarn (TBootConfig *pConfig, const char *pFormat, ...)
{
	if (pConfig->Warning[0] != '\0')
	{
		return;			// keep the first
	}

	va_list Args;
	va_start (Args, pFormat);
	vsnprintf (pConfig->Warning, sizeof pConfig->Warning, pFormat, Args);
	va_end (Args);
}

// "a.b.c.d" -> four bytes.  Written out instead of inet_aton()/inet_pton(),
// and for the usual reason on this board: those live in whichever libc is
// linked, and a settings parser that only works with one of them is a trap.
//
// Strict on purpose: exactly four decimal fields, 0..255, no spaces inside, no
// leading '+' or '-', and nothing after the fourth field.  A typo has to fail
// here, in a line of log you can read, and not turn into 0.0.0.0 later.
//
// Returns true only when the whole string was an address.
static inline bool ParseIPv4 (const char *pText, unsigned char pOut[4])
{
	unsigned nField = 0;
	const char *p = pText;

	while (nField < 4)
	{
		if (*p < '0' || *p > '9')
		{
			return false;			// empty field or not a digit
		}

		unsigned nValue = 0;
		unsigned nDigits = 0;
		while (*p >= '0' && *p <= '9')
		{
			nValue = nValue * 10 + (*p - '0');
			nDigits++;
			p++;

			if (nDigits > 3 || nValue > 255)
			{
				return false;
			}
		}

		pOut[nField++] = (unsigned char) nValue;

		if (nField == 4)
		{
			break;
		}

		if (*p != '.')
		{
			return false;
		}
		p++;
	}

	return *p == '\0';		// nothing after the last field
}

static inline void ReadBootConfig (TBootConfig *pConfig)
{
	pConfig->nWidth = DefaultDisplayWidth;
	pConfig->nHeight = DefaultDisplayHeight;
	pConfig->bHaveDisplay = false;
	pConfig->nCPUMaxMHz = 0;
	strcpy (pConfig->Mode, "auto");
	strcpy (pConfig->BootLog, "auto");
	pConfig->bHaveIP = false;
	pConfig->bHaveNetMask = false;
	pConfig->bHaveGateway = false;
	pConfig->bNetOff = false;

	pConfig->bHaveLogFile = true;
	strcpy (pConfig->LogFile, "SD:/dosbox.log");

	strcpy (pConfig->Governor, "auto");
	pConfig->bBootTiming = true;

	memset (pConfig->IPAddress, 0, sizeof pConfig->IPAddress);
	memset (pConfig->NetMask, 0, sizeof pConfig->NetMask);
	memset (pConfig->Gateway, 0, sizeof pConfig->Gateway);
	pConfig->Warning[0] = '\0';

	FILE *pFile = fopen (BOOT_CONFIG, "r");
	if (pFile == nullptr)
	{
		return;
	}

	char Line[128];
	while (fgets (Line, sizeof Line, pFile) != nullptr)
	{
		char *pHash = strchr (Line, '#');
		if (pHash != nullptr)
		{
			*pHash = '\0';
		}

		Trim (Line);
		if (*Line == '\0')
		{
			continue;
		}

		char *pEquals = strchr (Line, '=');
		if (pEquals == nullptr)
		{
			continue;
		}

		*pEquals = '\0';
		char *pKey = Line;
		char *pValue = pEquals + 1;
		Trim (pKey);
		Trim (pValue);

		if (strcmp (pKey, "display") == 0)
		{
			unsigned nW = 0;
			unsigned nH = 0;
			// "WIDTHxHEIGHT", the way xrandr and every monitor OSD writes it.
			// A capital X is accepted because it is the obvious way to get it
			// wrong, and sscanf's literal match is case sensitive.  The buffer
			// is ours (it is the line read from the file), so in place is fine.
			for (char *p = pValue; *p != '\0'; p++)
			{
				if (*p == 'X')
				{
					*p = 'x';
				}
			}

			if (sscanf (pValue, "%ux%u", &nW, &nH) != 2)
			{
				BootConfigWarn (pConfig, "boot.conf: cannot read \"%s\" as WxH", pValue);
			}
			else if (nW < 320 || nH < 200
				 || nW > MaxDisplayWidth || nH > MaxDisplayHeight)
			{
				// Say so instead of ignoring it: a typo in the one file the
				// user edits has to be findable from the log, and the panel
				// cannot show a line before there is a frame buffer.
				BootConfigWarn (pConfig, "boot.conf: %ux%u out of range (320x200..%ux%u)",
					nW, nH, MaxDisplayWidth, MaxDisplayHeight);
			}
			else
			{
				pConfig->nWidth = nW;
				pConfig->nHeight = nH;
				pConfig->bHaveDisplay = true;
			}
		}
		else if (strcmp (pKey, "cpu_max_mhz") == 0)
		{
			unsigned n = 0;
			if (sscanf (pValue, "%u", &n) != 1)
			{
				BootConfigWarn (pConfig, "boot.conf: cannot read \"%s\" as a frequency", pValue);
			}
			else if (n != 0 && (n < 600 || n > 2400))
			{
				BootConfigWarn (pConfig, "boot.conf: %u MHz out of range (0 or 600..2400),"
					" using the firmware's ceiling", n);
			}
			else
			{
				// 0 means "no ceiling": the governor builds its levels from
				// whatever the firmware says the maximum is.
				pConfig->nCPUMaxMHz = n;
			}
		}
		else if (strcmp (pKey, "boot_log") == 0)
		{
			if (   strcmp (pValue, "auto") == 0
			    || strcmp (pValue, "quiet") == 0
			    || strcmp (pValue, "off") == 0)
			{
				strcpy (pConfig->BootLog, pValue);
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: unknown boot_log \"%s\""
					" (auto|quiet|off)", pValue);
			}
		}
		else if (strcmp (pKey, "mode") == 0)
		{
			if (   strcmp (pValue, "auto") == 0
			    || strcmp (pValue, "performance") == 0
			    || strcmp (pValue, "powersave") == 0)
			{
				strcpy (pConfig->Mode, pValue);
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: unknown mode \"%s\""
					" (auto|performance|powersave)", pValue);
			}
		}
		else if (strcmp (pKey, "net") == 0)
		{
			if (strcmp (pValue, "dhcp") == 0)
			{
				pConfig->bNetOff = false;
			}
			else if (strcmp (pValue, "off") == 0)
			{
				pConfig->bNetOff = true;
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: unknown net \"%s\" (dhcp|off)", pValue);
			}
		}
		else if (strcmp (pKey, "governor") == 0)
		{
			if (strcmp (pValue, "auto") == 0 || strcmp (pValue, "fixed") == 0)
			{
				strcpy (pConfig->Governor, pValue);
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: unknown governor \"%s\""
					" (auto|fixed)", pValue);
			}
		}
		else if (strcmp (pKey, "boot_timing") == 0)
		{
			if (strcmp (pValue, "on") == 0)
			{
				pConfig->bBootTiming = true;
			}
			else if (strcmp (pValue, "off") == 0)
			{
				pConfig->bBootTiming = false;
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: unknown boot_timing \"%s\""
					" (on|off)", pValue);
			}
		}
		else if (strcmp (pKey, "log_file") == 0)
		{
			if (strcmp (pValue, "off") == 0)
			{
				pConfig->bHaveLogFile = false;
			}
			else if (strlen (pValue) >= sizeof pConfig->LogFile)
			{
				BootConfigWarn (pConfig, "boot.conf: log_file path too long (max %u)",
						(unsigned) (sizeof pConfig->LogFile - 1));
			}
			else
			{
				pConfig->bHaveLogFile = true;
				strcpy (pConfig->LogFile, pValue);
			}
		}
		else if (strcmp (pKey, "ip") == 0)
		{
			if (ParseIPv4 (pValue, pConfig->IPAddress))
			{
				pConfig->bHaveIP = true;
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: cannot read \"%s\" as an address (a.b.c.d)", pValue);
			}
		}
		else if (strcmp (pKey, "netmask") == 0)
		{
			if (ParseIPv4 (pValue, pConfig->NetMask))
			{
				pConfig->bHaveNetMask = true;
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: cannot read \"%s\" as an address (a.b.c.d)", pValue);
			}
		}
		else if (strcmp (pKey, "gateway") == 0)
		{
			if (ParseIPv4 (pValue, pConfig->Gateway))
			{
				pConfig->bHaveGateway = true;
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: cannot read \"%s\" as an address (a.b.c.d)", pValue);
			}
		}
		else
		{
			// Not an error, and not silent either: a misspelt key would
			// otherwise look exactly like a setting that does nothing.
			BootConfigWarn (pConfig, "boot.conf: unknown key \"%s\" ignored", pKey);
		}
	}

	fclose (pFile);

	// "mode" is parsed so that the file does not have to change shape when it
	// starts doing something, but honouring it means overriding the governor,
	// and that is deliberately not in this round.
	if (strcmp (pConfig->Mode, "auto") != 0)
	{
		BootConfigWarn (pConfig, "boot.conf: mode=%s parsed but not applied yet", pConfig->Mode);
	}

	// No warning for the network keys any more: .83 starts the network, so `ip =`
	// and `net =` do something, and a line saying "not applied yet" would now be
	// the false one.  What is still worth a word is a key that cannot be used:
	// netmask and gateway mean nothing without an address to go with them, and
	// the person who wrote them wants to know before they look for the router.
	if (!pConfig->bHaveIP && (pConfig->bHaveNetMask || pConfig->bHaveGateway))
	{
		BootConfigWarn (pConfig,
				"boot.conf: netmask/gateway need an ip = ; using DHCP");
	}
}


#endif
