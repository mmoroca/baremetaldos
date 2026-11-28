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
// If you include this from more than one translation unit, every helper below
// is `static inline` so linking never sees duplicate definitions.
//
// The format is deliberately dull: one "key = value" per line, '#' comments,
// anything unknown ignored but reported.  A config parser that can fail is a
// way to make a bare metal board unbootable from a text editor.
//
#ifndef BM_DOS_BOOT_CONFIG_H
#define BM_DOS_BOOT_CONFIG_H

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

	// Mirror of CLogger into a file on the SD card (default "SD:/dosbox.log").
	// log_file = off sets bHaveLogFile = false and leaves logging screen-only.
	bool bHaveLogFile;
	char LogFile[64];

	// Network settings (for Circle's stack and IPX).
	//   net = dhcp | off   (default dhcp: bNetOff = false)
	//   ip = A.B.C.D       presence of an IP switches from DHCP to fixed IP
	//   netmask / gateway  optional, meaningful only with ip
	bool bNetOff;
	bool bHaveIP;
	unsigned char IPAddress[4];
	bool bHaveNetMask;
	unsigned char NetMask[4];
	bool bHaveGateway;
	unsigned char Gateway[4];

	// What the file said that could not be used.  ReadBootConfig is a plain
	// function on purpose (it runs before anything else exists and has no
	// business touching the kernel), so it cannot call CKernel::Report();
	// it collects the complaint and the caller prints it, through Report(),
	// so the line also reaches the frame buffer's status overlay.
	char Warning[96];
};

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

// Strict dotted-quad IPv4 parser: four decimal octets 0..255, no sign, no
// whitespace, no trailing characters.  Written by hand so we do not depend on
// inet_aton() (absent on bare metal / different across hosts).
static inline bool ParseIPv4 (const char *pText, unsigned char Out[4])
{
	if (pText == nullptr || *pText == '\0')
	{
		return false;
	}

	const char *p = pText;
	for (unsigned i = 0; i < 4; i++)
	{
		if (*p < '0' || *p > '9')
		{
			return false;
		}

		unsigned nVal = 0;
		unsigned nDigits = 0;
		while (*p >= '0' && *p <= '9')
		{
			nVal = nVal * 10u + static_cast<unsigned> (*p - '0');
			nDigits++;
			if (nVal > 255u || nDigits > 3u)
			{
				return false;
			}
			p++;
		}

		Out[i] = static_cast<unsigned char> (nVal);

		if (i < 3)
		{
			if (*p != '.')
			{
				return false;
			}
			p++;
		}
	}

	return *p == '\0';
}

static inline void ReadBootConfig (TBootConfig *pConfig)
{
	pConfig->nWidth = DefaultDisplayWidth;
	pConfig->nHeight = DefaultDisplayHeight;
	pConfig->bHaveDisplay = false;
	pConfig->nCPUMaxMHz = 0;
	strcpy (pConfig->Mode, "auto");
	strcpy (pConfig->BootLog, "auto");
	pConfig->bHaveLogFile = true;
	strcpy (pConfig->LogFile, "SD:/dosbox.log");
	pConfig->bNetOff = false;
	pConfig->bHaveIP = false;
	memset (pConfig->IPAddress, 0, sizeof pConfig->IPAddress);
	pConfig->bHaveNetMask = false;
	memset (pConfig->NetMask, 0, sizeof pConfig->NetMask);
	pConfig->bHaveGateway = false;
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
		else if (strcmp (pKey, "log_file") == 0)
		{
			if (strcmp (pValue, "off") == 0)
			{
				pConfig->bHaveLogFile = false;
				pConfig->LogFile[0] = '\0';
			}
			else if (pValue[0] == '\0' || strlen (pValue) >= sizeof pConfig->LogFile)
			{
				BootConfigWarn (pConfig, "boot.conf: invalid log_file \"%s\"", pValue);
			}
			else
			{
				pConfig->bHaveLogFile = true;
				strcpy (pConfig->LogFile, pValue);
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
		else if (strcmp (pKey, "ip") == 0)
		{
			unsigned char Addr[4];
			if (ParseIPv4 (pValue, Addr))
			{
				memcpy (pConfig->IPAddress, Addr, sizeof Addr);
				pConfig->bHaveIP = true;
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: cannot read ip \"%s\"", pValue);
			}
		}
		else if (strcmp (pKey, "netmask") == 0)
		{
			unsigned char Addr[4];
			if (ParseIPv4 (pValue, Addr))
			{
				memcpy (pConfig->NetMask, Addr, sizeof Addr);
				pConfig->bHaveNetMask = true;
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: cannot read netmask \"%s\"", pValue);
			}
		}
		else if (strcmp (pKey, "gateway") == 0)
		{
			unsigned char Addr[4];
			if (ParseIPv4 (pValue, Addr))
			{
				memcpy (pConfig->Gateway, Addr, sizeof Addr);
				pConfig->bHaveGateway = true;
			}
			else
			{
				BootConfigWarn (pConfig, "boot.conf: cannot read gateway \"%s\"", pValue);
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
}


#endif
