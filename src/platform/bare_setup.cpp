//
// bare_setup.cpp
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// BM-DOS - AMI Aptio-inspired BIOS Setup utility.
//
// Runs directly on Circle's framebuffer (through BareVideoPresentGrid) and USB
// keyboard (through BareInputSetUIMode / BareInputPopUIKey) either at boot
// (F2 / DEL before dosbox-core starts) or after leaving DOS via Ctrl+F1.
//
// All configuration parsing, validation, non-destructive saving and ES/US
// key-to-ASCII translation live in bare_setup_cfg.h so they are verified on
// the host by `make check-setup`.  This file owns only the interactive 80x28
// screen layout, modal dialogs and event loop.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#include "bare_env.h"
#include "bare_setup_cfg.h"

#include "libretro.h"

#include <circle/logger.h>
#include <circle/sched/scheduler.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static const char FromSetup[] = "setup";

namespace {

using namespace bare_setup;

// ---------------------------------------------------------------------------
// 80x28 character cell canvas and AMI Aptio palette
// ---------------------------------------------------------------------------

constexpr unsigned COLS = 80;
constexpr unsigned ROWS = 28;
constexpr unsigned DIV_X = 52;		// vertical split between options and help

constexpr u32 COL_BLUE      = 0x000000AA;	// classic AMI blue
constexpr u32 COL_GREY      = 0x00B8B8B8;	// classic AMI light grey body
constexpr u32 COL_WHITE     = 0x00FFFFFF;	// active selection / bright text
constexpr u32 COL_LTGREY    = 0x00DCDCDC;	// bar text on blue
constexpr u32 COL_BLACK     = 0x00000000;	// section headings
constexpr u32 COL_DISABLED  = 0x00686868;	// inactive option text
constexpr u32 COL_RED       = 0x00990000;	// unsaved indicator / error on grey
constexpr u32 COL_YELLOW    = 0x00FFFF55;	// highlight / warning on blue modal

struct TCanvas
{
	u8  Chars[COLS * ROWS];
	u32 Fg[COLS * ROWS];
	u32 Bg[COLS * ROWS];

	void Clear (u32 nFg, u32 nBg)
	{
		for (unsigned i = 0; i < COLS * ROWS; i++)
		{
			Chars[i] = ' ';
			Fg[i] = nFg;
			Bg[i] = nBg;
		}
	}

	void Put (unsigned x, unsigned y, u8 ch, u32 nFg, u32 nBg)
	{
		if (x < COLS && y < ROWS)
		{
			const unsigned idx = y * COLS + x;
			Chars[idx] = ch;
			Fg[idx] = nFg;
			Bg[idx] = nBg;
		}
	}

	void Fill (unsigned x, unsigned y, unsigned w, unsigned h, u8 ch, u32 nFg, u32 nBg)
	{
		for (unsigned j = 0; j < h && y + j < ROWS; j++)
		{
			for (unsigned i = 0; i < w && x + i < COLS; i++)
			{
				Put (x + i, y + j, ch, nFg, nBg);
			}
		}
	}

	void Text (unsigned x, unsigned y, const char *pStr, u32 nFg, u32 nBg,
		   unsigned nMaxW = COLS)
	{
		if (pStr == nullptr || y >= ROWS)
		{
			return;
		}
		for (unsigned i = 0; pStr[i] != '\0' && i < nMaxW && x + i < COLS; i++)
		{
			Put (x + i, y, static_cast<u8> (pStr[i]), nFg, nBg);
		}
	}

	void TextCentered (unsigned x, unsigned y, unsigned w, const char *pStr,
			   u32 nFg, u32 nBg)
	{
		if (pStr == nullptr)
		{
			return;
		}
		const size_t nLen = std::strlen (pStr);
		const unsigned nStart = (nLen < w) ? (x + (w - static_cast<unsigned> (nLen)) / 2u) : x;
		Text (nStart, y, pStr, nFg, nBg, w);
	}

	void Box (unsigned x, unsigned y, unsigned w, unsigned h, u32 nFg, u32 nBg)
	{
		if (w < 2 || h < 2)
		{
			return;
		}
		Fill (x, y, w, h, ' ', nFg, nBg);
		Put (x, y, 0xDA, nFg, nBg);
		Put (x + w - 1, y, 0xBF, nFg, nBg);
		Put (x, y + h - 1, 0xC0, nFg, nBg);
		Put (x + w - 1, y + h - 1, 0xD9, nFg, nBg);
		for (unsigned i = 1; i + 1 < w; i++)
		{
			Put (x + i, y, 0xC4, nFg, nBg);
			Put (x + i, y + h - 1, 0xC4, nFg, nBg);
		}
		for (unsigned j = 1; j + 1 < h; j++)
		{
			Put (x, y + j, 0xB3, nFg, nBg);
			Put (x + w - 1, y + j, 0xB3, nFg, nBg);
		}
	}

	void TextWrapped (unsigned x, unsigned y, unsigned w, unsigned maxRows,
			  const char *pStr, u32 nFg, u32 nBg)
	{
		if (pStr == nullptr || w == 0 || maxRows == 0)
		{
			return;
		}
		unsigned nRow = 0;
		const char *p = pStr;
		while (*p != '\0' && nRow < maxRows)
		{
			if (*p == '\n')
			{
				nRow++;
				p++;
				continue;
			}
			while (*p == ' ')
			{
				p++;
			}
			if (*p == '\0')
			{
				break;
			}

			// Find longest segment <= w breaking at space or newline.
			unsigned nLen = 0;
			unsigned nLastSpace = 0;
			while (p[nLen] != '\0' && p[nLen] != '\n' && nLen <= w)
			{
				if (p[nLen] == ' ')
				{
					nLastSpace = nLen;
				}
				nLen++;
			}

			unsigned nTake = nLen;
			if (p[nLen] != '\0' && p[nLen] != '\n' && nLen > w)
			{
				nTake = (nLastSpace > 0) ? nLastSpace : w;
			}
			else if (nTake > w)
			{
				nTake = w;
			}

			for (unsigned i = 0; i < nTake; i++)
			{
				Put (x + i, y + nRow, static_cast<u8> (p[i]), nFg, nBg);
			}

			p += nTake;
			if (*p == '\n')
			{
				p++;
			}
			nRow++;
		}
	}
};

// ---------------------------------------------------------------------------
// Tabs & items model
// ---------------------------------------------------------------------------

enum ETab
{
	TAB_SYSTEM = 0,
	TAB_HARDWARE,
	TAB_VIDEO_AUDIO,
	TAB_NETWORK,
	TAB_AUTOEXEC,
	TAB_SAVE_EXIT,
	TAB_COUNT
};

constexpr const char *TAB_NAMES[TAB_COUNT] =
{
	"System", "Hardware", "Video/Audio", "Network", "Autoexec", "Save & Exit"
};

enum EItemKind
{
	ITEM_HEADER = 0,
	ITEM_INFO,
	ITEM_ENUM,
	ITEM_BOOL,
	ITEM_CYCLES,
	ITEM_TEXT,
	ITEM_ACTION,
	ITEM_AUTOEXEC_LINE,
	ITEM_AUTOEXEC_ADD,
};

enum EItemId
{
	ID_NONE = 0,
	// System
	ID_RESOLUTION,
	ID_OVERSCAN,
	ID_BOOT_LOG,
	ID_KEYMAP,
	ID_CPU_MAX,
	ID_SOC_TEMP,
	// Hardware
	ID_CPU_CORE,
	ID_CPU_CYCLES,
	ID_CYCLE_STEP,
	ID_MEMSIZE,
	ID_XMS,
	ID_EMS,
	ID_UMB,
	// Video/Audio
	ID_MACHINE,
	ID_JOYSTICK,
	ID_SBTYPE,
	ID_PCSPEAKER,
	ID_GUS,
	ID_TANDY_SOUND,
	ID_SOUNDFONT,
	// Network
	ID_NET_MODE,
	ID_NET_IP,
	ID_NET_MASK,
	ID_NET_GW,
	ID_NET_IFACE,
	ID_WIFI_COUNTRY,
	ID_WIFI_SSID,
	ID_WIFI_PSK,
	ID_IPX,
	// Autoexec
	ID_CALL_AUTOEXEC_BAT,
	ID_AUTOEXEC_CMD,
	ID_AUTOEXEC_NEW,
	// Save & Exit
	ID_ACT_SAVE_REBOOT,
	ID_ACT_DISCARD_EXIT,
	ID_ACT_DEFAULTS,
};

struct TMenuItem
{
	EItemKind Kind;
	EItemId Id;
	std::string Label;
	std::string Value;
	std::string Help;
	bool bEnabled;
	unsigned nAutoexecIdx;
};

struct TSetupState
{
	TPaths Paths;
	TConfig Orig;
	TConfig Cur;
	std::vector<std::string> SoundFonts;
	bool bHasWifiFw = false;

	std::string BoardName;
	std::string Snapshot;
	bool bFromDOS = false;

	unsigned nTab = TAB_SYSTEM;
	unsigned nSel = 0;		// index in current tab's built item list
	unsigned nScroll = 0;		// vertical scroll offset for Autoexec list

	bool bDone = false;
	bool bSaved = false;
};

// ---------------------------------------------------------------------------
// Value formatting & option cycling helpers
// ---------------------------------------------------------------------------

static std::string FormatResolution (unsigned nW, unsigned nH)
{
	char Buf[24];
	std::snprintf (Buf, sizeof Buf, "%ux%u", nW, nH);
	return Buf;
}

static std::string FormatCPUMax (unsigned nMHz)
{
	if (nMHz == 0)
	{
		return "Auto";
	}
	char Buf[24];
	std::snprintf (Buf, sizeof Buf, "%u MHz", nMHz);
	return Buf;
}

static std::string FormatUnsigned (unsigned nVal, const char *pSuffix = "")
{
	char Buf[32];
	std::snprintf (Buf, sizeof Buf, "%u%s", nVal, pSuffix);
	return Buf;
}

static std::string MaskPassword (const std::string &Psk)
{
	if (Psk.empty ())
	{
		return "(open)";
	}
	std::string Stars (Psk.size () > 12 ? 12 : Psk.size (), '*');
	return Stars;
}

template <size_t N>
static unsigned FindStringIndex (const char *const (&Arr)[N], const std::string &Val)
{
	for (size_t i = 0; i < N; i++)
	{
		if (EqualsIgnoreCase (Val, Arr[i]))
		{
			return static_cast<unsigned> (i);
		}
	}
	return 0;
}

template <size_t N>
static unsigned FindUnsignedIndex (const unsigned (&Arr)[N], unsigned nVal)
{
	for (size_t i = 0; i < N; i++)
	{
		if (Arr[i] == nVal)
		{
			return static_cast<unsigned> (i);
		}
	}
	return 0;
}

static unsigned FindResolutionIndex (unsigned nW, unsigned nH)
{
	for (unsigned i = 0; i < RESOLUTION_COUNT; i++)
	{
		if (RESOLUTIONS[i].nWidth == nW && RESOLUTIONS[i].nHeight == nH)
		{
			return i;
		}
	}
	return 3; // 1280x720
}

static std::vector<TMenuItem> BuildTabItems (const TSetupState &S)
{
	std::vector<TMenuItem> Items;
	const TConfig &C = S.Cur;

	auto AddHeader = [&] (const char *pTitle) {
		Items.push_back (TMenuItem { ITEM_HEADER, ID_NONE, pTitle, "", "", false, 0 });
	};
	auto AddItem = [&] (EItemKind Kind, EItemId Id, const std::string &Label,
			    const std::string &Val, const std::string &Help,
			    bool bEnabled = true, unsigned nIdx = 0) {
		Items.push_back (TMenuItem { Kind, Id, Label, Val, Help, bEnabled, nIdx });
	};

	switch (S.nTab)
	{
	case TAB_SYSTEM:
		AddHeader ("Display & Boot Configuration");
		AddItem (ITEM_ENUM, ID_RESOLUTION, "Display Resolution",
			 FormatResolution (C.nWidth, C.nHeight),
			 "Framebuffer resolution. Updates both boot.conf and cmdline.txt.\n\n"
			 "Recommended:\n640x480 on Pi 3\n1280x720 on Pi 4/5.");
		AddItem (ITEM_BOOL, ID_OVERSCAN, "Disable Overscan",
			 C.bDisableOverscan ? "Enabled" : "Disabled",
			 "Sets disable_overscan=1 in config.txt so the picture fills the full HDMI screen without black borders.");
		AddItem (ITEM_ENUM, ID_BOOT_LOG, "Boot Log",
			 BOOT_LOGS[C.nBootLog < BOOT_LOG_COUNT ? C.nBootLog : 0],
			 "off: clean boot, no SD log file.\n"
			 "quiet: port progress + SD:/dosbox.log.\n"
			 "auto: full verbose boot + SD log.");
		AddItem (ITEM_ENUM, ID_KEYMAP, "Keyboard Layout",
			 C.Keymap,
			 "Physical keyboard layout. Updates keymap= in cmdline.txt and KEYB in [autoexec].");
		AddHeader ("Clock & Thermal Governor");
		AddItem (ITEM_ENUM, ID_CPU_MAX, "CPU Max Clock",
			 FormatCPUMax (C.nCPUMaxMHz),
			 "Upper ceiling for the ARM clock governor (boot.conf). Auto uses the board's full firmware speed.");
		AddItem (ITEM_ENUM, ID_SOC_TEMP, "Thermal Limit",
			 FormatUnsigned (C.nSocMaxTemp, " C"),
			 "SoC temperature limit in cmdline.txt (socmaxtemp). Capped at 78 C because Circle rejects >78 C.");
		break;

	case TAB_HARDWARE:
		AddHeader ("Emulated CPU (dosbox.conf)");
		AddItem (ITEM_ENUM, ID_CPU_CORE, "CPU Core",
			 C.CpuCore,
			 "dynamic: ARM64 JIT recompiler (fastest).\n"
			 "auto: JIT in protected mode only.\n"
			 "normal: portable interpreter.");
		AddItem (ITEM_CYCLES, ID_CPU_CYCLES, "CPU Cycles",
			 C.CpuCyclesRaw.empty () ? FormatUnsigned (C.nCpuCycles) : C.CpuCyclesRaw,
			 "Fixed emulated speed (+/- in steps of 2000; preserves custom max/auto until stepped).\n\n"
			 "Pi 3: 14000-20000\nPi 4/400: 24000\nPi 5: 36000-60000.");
		AddItem (ITEM_ENUM, ID_CYCLE_STEP, "Cycle Step (F11/F12)",
			 FormatUnsigned (C.nCycleStep),
			 "Step size when adjusting CPU cycles live inside DOS with Ctrl+F11 / Ctrl+F12.");
		AddHeader ("System Memory (dosbox.conf)");
		AddItem (ITEM_ENUM, ID_MEMSIZE, "Memory Size",
			 FormatUnsigned (C.nMemSizeMB, " MB"),
			 "Total RAM available to DOS games. 16 MB is the classic sweet spot for 386/486 games.");
		AddItem (ITEM_BOOL, ID_XMS, "XMS Memory",
			 C.bXms ? "Enabled" : "Disabled",
			 "Extended Memory Specification (HIMEM). Required by most 386/486 games.");
		AddItem (ITEM_BOOL, ID_EMS, "EMS Memory",
			 C.bEms ? "Enabled" : "Disabled",
			 "Expanded Memory Specification. Disable only for games that conflict with EMS.");
		AddItem (ITEM_BOOL, ID_UMB, "UMB Memory",
			 C.bUmb ? "Enabled" : "Disabled",
			 "Upper Memory Blocks (640 KB - 1 MB area).");
		break;

	case TAB_VIDEO_AUDIO:
		AddHeader ("Video & Input (dosbox.conf)");
		AddItem (ITEM_ENUM, ID_MACHINE, "Video Card",
			 C.Machine,
			 "Emulated graphics adapter.\n"
			 "svga_s3: default SVGA/VESA.\n"
			 "vgaonly/ega/cga/tandy/hercules: older adapters.");
		AddItem (ITEM_ENUM, ID_JOYSTICK, "Joystick",
			 C.Joystick,
			 "DOS game port mode in [joystick] of dosbox.conf:\n"
			 "auto / 2axis: 2 axes + 2 buttons (left stick & D-pad), right stick + RB/LB emulate mouse.\n"
			 "4axis: 4 axes + 4 buttons (A/B/X/Y), mouse emulation disabled.\n"
			 "none: disable emulated game port.");
		AddHeader ("Sound & MIDI (dosbox.conf)");
		AddItem (ITEM_ENUM, ID_SBTYPE, "Sound Blaster",
			 C.SbType,
			 "Sound Blaster card model. sb16 covers SB1/SB2/SBPro.\n\n"
			 "Port/IRQ/DMA shown below are read-only; edit /dosbox/dosbox.conf to change them.");
		{
			char Res[32];
			if (EqualsIgnoreCase (C.SbType, "none"))
			{
				std::snprintf (Res, sizeof Res, "(disabled)");
			}
			else
			{
				std::snprintf (Res, sizeof Res, "A%X I%u D%u H%u",
					       C.nSbBase, C.nSbIrq, C.nSbDma, C.nSbHdma);
			}
			AddItem (ITEM_INFO, ID_NONE, "  SB Port/IRQ/DMA", Res, "", false);
		}
		AddItem (ITEM_BOOL, ID_PCSPEAKER, "PC Speaker",
			 C.bPcSpeaker ? "Enabled" : "Disabled",
			 "Classic internal PC speaker beeps and effects.");
		AddItem (ITEM_BOOL, ID_GUS, "Gravis Ultrasound",
			 C.bGus ? "Enabled" : "Disabled",
			 "Gravis Ultrasound wavetable card. Uses slightly more CPU when enabled.\n\n"
			 "Port/IRQ/DMA shown below are read-only; edit /dosbox/dosbox.conf to change them.");
		{
			char Res[32];
			if (!C.bGus)
			{
				std::snprintf (Res, sizeof Res, "(disabled)");
			}
			else
			{
				std::snprintf (Res, sizeof Res, "A%X I%u D%u",
					       C.nGusBase, C.nGusIrq, C.nGusDma);
			}
			AddItem (ITEM_INFO, ID_NONE, "  GUS Port/IRQ/DMA", Res, "", false);
		}
		AddItem (ITEM_ENUM, ID_TANDY_SOUND, "Tandy Sound",
			 C.TandySound,
			 "Tandy 3-voice sound chip (auto enables it only with machine=tandy).");
		{
			const std::string SfVal = C.SoundFont.empty () ? "Disabled"
				: C.SoundFont == "usb" ? "USB MIDI" : C.SoundFont;
			std::string SfHelp = "Connect a USB MIDI synth or adapter before boot, or choose"
				" a SoundFont (.sf2) from /dosbox/system/soundfonts/.\n";
			if (S.SoundFonts.empty ())
			{
				SfHelp += "\nNo .sf2 files found on SD card.";
			}
			else
			{
				SfHelp += "\nFound " + FormatUnsigned (static_cast<unsigned> (S.SoundFonts.size ()))
					  + " SoundFont file(s).";
			}
			AddItem (ITEM_ENUM, ID_SOUNDFONT, "MIDI Output", SfVal, SfHelp);
		}
		break;

	case TAB_NETWORK:
		AddHeader ("TCP/IP Configuration (boot.conf)");
		AddItem (ITEM_ENUM, ID_NET_MODE, "Network Mode",
			 NET_MODES[C.nNetMode < NET_MODE_COUNT ? C.nNetMode : 0],
			 "DHCP: get IP from router.\nStatic IP: manual IPv4.\nOff: disable network stack.");
		AddItem (ITEM_TEXT, ID_NET_IP, "Static IP Address", C.IP,
			 "IPv4 address for this Raspberry Pi (only used when Network Mode is Static IP).",
			 C.nNetMode == NET_MODE_STATIC);
		AddItem (ITEM_TEXT, ID_NET_MASK, "Subnet Mask", C.Netmask,
			 "IPv4 subnet mask (typically 255.255.255.0).",
			 C.nNetMode == NET_MODE_STATIC);
		AddItem (ITEM_TEXT, ID_NET_GW, "Default Gateway", C.Gateway,
			 "Router IPv4 address (optional for local LAN IPX).",
			 C.nNetMode == NET_MODE_STATIC);
		AddHeader ("Interface & IPX");
		{
			std::string IfHelp = "Ethernet uses the RJ45 port. Wi-Fi creates /wpa_supplicant.conf on the SD card.";
			if (!S.bHasWifiFw)
			{
				IfHelp += "\n\nWARNING: No brcmfmac*.bin blobs found in /firmware/!";
			}
			AddItem (ITEM_BOOL, ID_NET_IFACE, "Interface",
				 C.bWifi ? "Wi-Fi" : "Ethernet",
				 IfHelp, C.nNetMode != NET_MODE_OFF);
		}
		AddItem (ITEM_TEXT, ID_WIFI_COUNTRY, "Wi-Fi Country", C.WifiCountry,
			 "Two-letter regulatory country code (e.g. ES, US, GB, DE). Required by Circle WLAN.",
			 C.nNetMode != NET_MODE_OFF && C.bWifi);
		AddItem (ITEM_TEXT, ID_WIFI_SSID, "Wi-Fi SSID",
			 C.WifiSsid.empty () ? "(not set)" : C.WifiSsid,
			 "Wireless network name (case-sensitive).",
			 C.nNetMode != NET_MODE_OFF && C.bWifi);
		AddItem (ITEM_TEXT, ID_WIFI_PSK, "Wi-Fi Password",
			 MaskPassword (C.WifiPsk),
			 "WPA/WPA2 passphrase. Leave empty for an open network.",
			 C.nNetMode != NET_MODE_OFF && C.bWifi);
		AddItem (ITEM_BOOL, ID_IPX, "IPX Tunneling",
			 C.bIpx ? "Enabled" : "Disabled",
			 "Enable IPXNET over UDP (port 213) for multiplayer DOS games such as DOOM.");
		break;

	case TAB_AUTOEXEC:
		AddHeader ("DOS Startup Commands ([autoexec])");
		AddItem (ITEM_BOOL, ID_CALL_AUTOEXEC_BAT, "Run C:\\AUTOEXEC.BAT",
			 C.bCallAutoexecBat ? "Enabled" : "Disabled",
			 "Adds 'IF EXIST C:\\AUTOEXEC.BAT CALL C:\\AUTOEXEC.BAT' so a batch file in /dos/ runs at boot.");
		for (unsigned i = 0; i < C.AutoexecLines.size (); i++)
		{
			std::string Help = "Enter: edit command\nDel: remove line\n+/-: move line up/down";
			if (StartsWithIgnoreCase (TrimCopy (C.AutoexecLines[i]), "mount c"))
			{
				Help += "\n\nNOTE: Removing MOUNT C leaves DOS without a C: drive.";
			}
			AddItem (ITEM_AUTOEXEC_LINE, ID_AUTOEXEC_CMD, C.AutoexecLines[i], "", Help, true, i);
		}
		if (C.AutoexecLines.size () < MAX_AUTOEXEC_LINES)
		{
			AddItem (ITEM_AUTOEXEC_ADD, ID_AUTOEXEC_NEW, "< Add new command line >", "",
				 "Press Enter to append a new command to [autoexec] in dosbox.conf.");
		}
		break;

	case TAB_SAVE_EXIT:
		AddHeader ("Save & Exit Options");
		AddItem (ITEM_ACTION, ID_ACT_SAVE_REBOOT, "Save Changes and Reboot", "",
			 "Write all modified settings to the SD card, flush buffers and reboot the Raspberry Pi.");
		AddItem (ITEM_ACTION, ID_ACT_DISCARD_EXIT,
			 S.bFromDOS ? "Discard Changes and Restart DOS" : "Discard Changes and Boot DOS",
			 "",
			 S.bFromDOS
			 ? "Exit Setup without saving and reboot back into BM-DOS."
			 : "Exit Setup without saving and continue booting straight into DOS.");
		AddHeader ("Defaults");
		AddItem (ITEM_ACTION, ID_ACT_DEFAULTS, "Load Optimized Defaults", "",
			 "Restore safe, board-tuned defaults for " + S.BoardName
			 + ".\n\nKeeps your Network, Wi-Fi, Keyboard Layout and Autoexec intact.");
		break;

	default:
		break;
	}

	return Items;
}

static bool IsSelectable (const TMenuItem &Item)
{
	return Item.Kind != ITEM_HEADER && Item.Kind != ITEM_INFO && Item.bEnabled;
}

static void EnsureValidSelection (TSetupState &S, const std::vector<TMenuItem> &Items)
{
	if (Items.empty ())
	{
		S.nSel = 0;
		return;
	}
	if (S.nSel < Items.size () && IsSelectable (Items[S.nSel]))
	{
		return;
	}
	for (unsigned i = 0; i < Items.size (); i++)
	{
		if (IsSelectable (Items[i]))
		{
			S.nSel = i;
			return;
		}
	}
	S.nSel = 0;
}

static void MoveSelection (TSetupState &S, const std::vector<TMenuItem> &Items, int nDir)
{
	if (Items.empty ())
	{
		return;
	}
	const int nCount = static_cast<int> (Items.size ());
	int nPos = static_cast<int> (S.nSel);
	for (int step = 0; step < nCount; step++)
	{
		nPos = (nPos + nDir + nCount) % nCount;
		if (IsSelectable (Items[static_cast<size_t> (nPos)]))
		{
			S.nSel = static_cast<unsigned> (nPos);
			return;
		}
	}
}

// ---------------------------------------------------------------------------
// Base screen rendering (AMI Aptio 80x28 layout)
// ---------------------------------------------------------------------------

static void RenderMainScreen (TCanvas &C, TSetupState &S,
			      const std::vector<TMenuItem> &Items)
{
	C.Clear (COL_BLUE, COL_GREY);

	// Row 0: top AMI blue title bar
	C.Fill (0, 0, COLS, 1, ' ', COL_LTGREY, COL_BLUE);
	C.TextCentered (0, 0, COLS, "BM-DOS Setup Utility", COL_LTGREY, COL_BLUE);

	// Row 1: tab bar
	C.Fill (0, 1, COLS, 1, ' ', COL_LTGREY, COL_BLUE);
	unsigned nTabX = 2;
	for (unsigned t = 0; t < TAB_COUNT; t++)
	{
		const bool bAct = (t == S.nTab);
		const unsigned nLen = static_cast<unsigned> (std::strlen (TAB_NAMES[t]));
		const u32 nFg = bAct ? COL_BLUE : COL_LTGREY;
		const u32 nBg = bAct ? COL_GREY : COL_BLUE;
		C.Fill (nTabX, 1, nLen + 2u, 1, ' ', nFg, nBg);
		C.Text (nTabX + 1u, 1, TAB_NAMES[t], nFg, nBg);
		nTabX += nLen + 3u;
	}

	// Main outer border (rows 2..26) + vertical split at DIV_X
	C.Box (0, 2, COLS, 25, COL_BLUE, COL_GREY);
	C.Put (DIV_X, 2, 0xC2, COL_BLUE, COL_GREY);		// ┬
	C.Put (DIV_X, 26, 0xC1, COL_BLUE, COL_GREY);		// ┴
	for (unsigned y = 3; y <= 25; y++)
	{
		C.Put (DIV_X, y, 0xB3, COL_BLUE, COL_GREY);	// │
	}

	// Horizontal divider inside right pane (row 16)
	C.Put (DIV_X, 16, 0xC3, COL_BLUE, COL_GREY);		// ├
	C.Put (COLS - 1, 16, 0xB4, COL_BLUE, COL_GREY);		// ┤
	for (unsigned x = DIV_X + 1; x < COLS - 1; x++)
	{
		C.Put (x, 16, 0xC4, COL_BLUE, COL_GREY);	// ─
	}

	// Left pane items (rows 4..24 -> 21 visible rows)
	constexpr unsigned ViewTop = 4;
	constexpr unsigned ViewRows = 21;

	if (S.nSel < S.nScroll)
	{
		S.nScroll = S.nSel;
	}
	else if (S.nSel >= S.nScroll + ViewRows)
	{
		S.nScroll = S.nSel - ViewRows + 1u;
	}

	for (unsigned v = 0; v < ViewRows && S.nScroll + v < Items.size (); v++)
	{
		const unsigned idx = S.nScroll + v;
		const TMenuItem &It = Items[idx];
		const unsigned y = ViewTop + v;
		const bool bSel = (idx == S.nSel && IsSelectable (It));

		if (It.Kind == ITEM_HEADER)
		{
			C.Text (2, y, It.Label.c_str (), COL_BLACK, COL_GREY, DIV_X - 3u);
			continue;
		}
		if (It.Kind == ITEM_INFO)
		{
			C.Text (3, y, It.Label.c_str (), COL_DISABLED, COL_GREY, 25u);
			C.Text (29, y, It.Value.c_str (), COL_BLACK, COL_GREY, 22u);
			continue;
		}

		const u32 nFg = !It.bEnabled ? COL_DISABLED : (bSel ? COL_WHITE : COL_BLUE);
		const u32 nBg = bSel ? COL_BLUE : COL_GREY;

		if (bSel)
		{
			C.Fill (1, y, DIV_X - 1u, 1, ' ', nFg, nBg);
			C.Put (1, y, 0x10, nFg, nBg); // ►
		}

		if (It.Kind == ITEM_AUTOEXEC_LINE || It.Kind == ITEM_AUTOEXEC_ADD
		    || It.Kind == ITEM_ACTION)
		{
			C.Text (3, y, It.Label.c_str (), nFg, nBg, DIV_X - 4u);
		}
		else
		{
			C.Text (3, y, It.Label.c_str (), nFg, nBg, 25u);
			std::string ValDisp = "[" + It.Value + "]";
			if (ValDisp.size () > 21u)
			{
				ValDisp = "[" + It.Value.substr (0, 17u) + "..]";
			}
			C.Text (29, y, ValDisp.c_str (), nFg, nBg, 22u);
		}
	}

	// Scroll indicators if Autoexec overflows
	if (S.nScroll > 0)
	{
		C.Put (DIV_X - 1u, ViewTop, 0x18, COL_BLUE, COL_GREY); // ↑
	}
	if (S.nScroll + ViewRows < Items.size ())
	{
		C.Put (DIV_X - 1u, ViewTop + ViewRows - 1u, 0x19, COL_BLUE, COL_GREY); // ↓
	}

	// Right pane top (rows 3..15): contextual help
	if (S.nSel < Items.size ())
	{
		C.TextWrapped (DIV_X + 2u, 3, COLS - DIV_X - 4u, 13,
			       Items[S.nSel].Help.c_str (), COL_BLUE, COL_GREY);
	}

	// Right pane bottom (rows 17..25): key legend (AMI style with arrows)
	const unsigned kx = DIV_X + 2u;
	C.Text (kx, 17, "\x1B\x1A: Select Screen", COL_BLUE, COL_GREY);
	C.Text (kx, 18, "\x18\x19: Select Item",   COL_BLUE, COL_GREY);
	C.Text (kx, 19, "Enter: Select / Edit",    COL_BLUE, COL_GREY);
	C.Text (kx, 20, "+/-: Change Opt.",        COL_BLUE, COL_GREY);
	if (S.nTab == TAB_AUTOEXEC)
	{
		C.Text (kx, 21, "Del: Delete Line", COL_BLUE, COL_GREY);
	}
	else
	{
		C.Text (kx, 21, "Space: Next Option", COL_BLUE, COL_GREY);
	}
	C.Text (kx, 22, "F9: Optimized Defaults",  COL_BLUE, COL_GREY);
	C.Text (kx, 23, "F10: Save & Reboot",      COL_BLUE, COL_GREY);
	C.Text (kx, 24, "ESC: Exit",               COL_BLUE, COL_GREY);

	if (ComputeDiff (S.Orig, S.Cur).Any ())
	{
		C.Text (kx, 25, "* Unsaved changes", COL_RED, COL_GREY);
	}

	// Row 27: bottom AMI blue footer
	C.Fill (0, 27, COLS, 1, ' ', COL_LTGREY, COL_BLUE);
	char Footer[80];
	std::snprintf (Footer, sizeof Footer, "BM-DOS %s  |  %s  |  @mmoroca 2026",
		       S.Snapshot.c_str (), S.BoardName.c_str ());
	C.TextCentered (0, 27, COLS, Footer, COL_LTGREY, COL_BLUE);
}

static void PresentCanvas (const TCanvas &C)
{
	BareVideoPresentGrid (C.Chars, C.Fg, C.Bg, COLS, ROWS);
}

// ---------------------------------------------------------------------------
// Polling & key repeat loop
// ---------------------------------------------------------------------------

struct TKeyRepeat
{
	unsigned nHeldKey = 0;
	u8 ucHeldMods = 0;
	u64 nNextRepeatUs = 0;
};

static bool IsRepeatableKey (unsigned nKey)
{
	switch (nKey)
	{
	case RETROK_UP:
	case RETROK_DOWN:
	case RETROK_LEFT:
	case RETROK_RIGHT:
	case RETROK_BACKSPACE:
	case RETROK_DELETE:
	case RETROK_KP_PLUS:
	case RETROK_KP_MINUS:
	case RETROK_EQUALS:
	case RETROK_MINUS:
	case RETROK_RIGHTBRACKET:
	case RETROK_SLASH:
		return true;
	default:
		return false;
	}
}

static bool WaitUIKey (TKeyRepeat &Rep, unsigned &nKeyOut, u8 &ucModsOut)
{
	for (;;)
	{
		BareInputPoll ();

		unsigned nKey = 0;
		u8 ucMods = 0;
		boolean bDown = FALSE;
		if (BareInputPopUIKey (&nKey, &ucMods, &bDown))
		{
			if (bDown)
			{
				// Ctrl+F5 captures the current Setup screen (including any
				// open modal dialog) directly from the framebuffer to
				// SD:/DOSBOX/SHOTnnnn.BMP without disturbing the UI.
				if (nKey == RETROK_F5 && (ucMods & BARE_UI_MOD_CTRL) != 0)
				{
					BareVideoScreenshot ();
					continue;
				}
				if (IsRepeatableKey (nKey))
				{
					Rep.nHeldKey = nKey;
					Rep.ucHeldMods = ucMods;
					Rep.nNextRepeatUs = BareMicros () + 420000ULL;
				}
				nKeyOut = nKey;
				ucModsOut = ucMods;
				return true;
			}
			else if (nKey == Rep.nHeldKey)
			{
				Rep.nHeldKey = 0;
			}
			continue;
		}

		if (Rep.nHeldKey != 0 && BareMicros () >= Rep.nNextRepeatUs)
		{
			Rep.nNextRepeatUs = BareMicros () + 60000ULL;
			nKeyOut = Rep.nHeldKey;
			ucModsOut = Rep.ucHeldMods;
			return true;
		}

		CScheduler::Get ()->MsSleep (10);
	}
}

static bool IsPlusKey (unsigned nKey, u8 ucMods, const std::string &Keymap)
{
	if (nKey == RETROK_KP_PLUS || nKey == RETROK_EQUALS)
	{
		return true;
	}
	if (EqualsIgnoreCase (Keymap, "es") && nKey == RETROK_RIGHTBRACKET
	    && (ucMods & BARE_UI_MOD_SHIFT) == 0)
	{
		return true;
	}
	return false;
}

static bool IsMinusKey (unsigned nKey, u8 ucMods, const std::string &Keymap)
{
	if (nKey == RETROK_KP_MINUS || nKey == RETROK_MINUS)
	{
		return true;
	}
	if (EqualsIgnoreCase (Keymap, "es") && nKey == RETROK_SLASH
	    && (ucMods & BARE_UI_MOD_SHIFT) == 0)
	{
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// Modal dialogs (Confirm, Choice List, Text Editor, Notice)
// ---------------------------------------------------------------------------

static bool RunConfirmDialog (const TCanvas &Base, TKeyRepeat &Rep,
			      const char *pTitle, const char *pMessage,
			      bool bDefaultYes = true)
{
	Rep = TKeyRepeat {};
	bool bYes = bDefaultYes;
	constexpr unsigned W = 50;
	constexpr unsigned H = 9;
	const unsigned X = (COLS - W) / 2u;
	const unsigned Y = (ROWS - H) / 2u;

	for (;;)
	{
		TCanvas C = Base;
		C.Box (X, Y, W, H, COL_WHITE, COL_BLUE);
		C.TextCentered (X + 1, Y + 1, W - 2, pTitle, COL_YELLOW, COL_BLUE);
		C.TextWrapped (X + 2, Y + 3, W - 4, 3, pMessage, COL_WHITE, COL_BLUE);

		const u32 yFg = bYes ? COL_BLUE : COL_WHITE;
		const u32 yBg = bYes ? COL_GREY : COL_BLUE;
		const u32 nFg = !bYes ? COL_BLUE : COL_WHITE;
		const u32 nBg = !bYes ? COL_GREY : COL_BLUE;
		C.Text (X + W / 2u - 11u, Y + H - 2u, " [ Yes ] ", yFg, yBg);
		C.Text (X + W / 2u + 2u,  Y + H - 2u, " [ No ]  ", nFg, nBg);
		PresentCanvas (C);

		unsigned nKey = 0;
		u8 ucMods = 0;
		WaitUIKey (Rep, nKey, ucMods);

		if (nKey == RETROK_LEFT || nKey == RETROK_RIGHT || nKey == RETROK_TAB)
		{
			bYes = !bYes;
		}
		else if (nKey == RETROK_y)
		{
			Rep = TKeyRepeat {};
			return true;
		}
		else if (nKey == RETROK_n || nKey == RETROK_ESCAPE)
		{
			Rep = TKeyRepeat {};
			return false;
		}
		else if (nKey == RETROK_RETURN || nKey == RETROK_KP_ENTER || nKey == RETROK_SPACE)
		{
			Rep = TKeyRepeat {};
			return bYes;
		}
	}
}

static int RunChoiceDialog (const TCanvas &Base, TKeyRepeat &Rep,
			    const char *pTitle, const std::vector<std::string> &Options,
			    unsigned nCurrent)
{
	Rep = TKeyRepeat {};
	if (Options.empty ())
	{
		return -1;
	}
	unsigned nSel = nCurrent < Options.size () ? nCurrent : 0;
	const unsigned nVis = Options.size () > 10 ? 10u : static_cast<unsigned> (Options.size ());
	unsigned nW = static_cast<unsigned> (std::strlen (pTitle)) + 6u;
	for (const std::string &O : Options)
	{
		if (O.size () + 6u > nW)
		{
			nW = static_cast<unsigned> (O.size ()) + 6u;
		}
	}
	if (nW < 28u) nW = 28u;
	if (nW > 56u) nW = 56u;
	const unsigned nH = nVis + 4u;
	const unsigned X = (COLS - nW) / 2u;
	const unsigned Y = (ROWS - nH) / 2u;
	unsigned nScroll = 0;

	for (;;)
	{
		if (nSel < nScroll) nScroll = nSel;
		if (nSel >= nScroll + nVis) nScroll = nSel - nVis + 1u;

		TCanvas C = Base;
		C.Box (X, Y, nW, nH, COL_WHITE, COL_BLUE);
		C.TextCentered (X + 1, Y + 1, nW - 2, pTitle, COL_YELLOW, COL_BLUE);

		for (unsigned i = 0; i < nVis; i++)
		{
			const unsigned idx = nScroll + i;
			const bool bCur = (idx == nSel);
			const u32 nFg = bCur ? COL_BLUE : COL_WHITE;
			const u32 nBg = bCur ? COL_GREY : COL_BLUE;
			C.Fill (X + 2, Y + 2 + i, nW - 4, 1, ' ', nFg, nBg);
			C.Text (X + 3, Y + 2 + i, Options[idx].c_str (), nFg, nBg, nW - 6u);
		}
		PresentCanvas (C);

		unsigned nKey = 0;
		u8 ucMods = 0;
		WaitUIKey (Rep, nKey, ucMods);

		if (nKey == RETROK_UP)
		{
			nSel = (nSel == 0) ? (static_cast<unsigned> (Options.size ()) - 1u) : (nSel - 1u);
		}
		else if (nKey == RETROK_DOWN)
		{
			nSel = (nSel + 1u) % static_cast<unsigned> (Options.size ());
		}
		else if (nKey == RETROK_RETURN || nKey == RETROK_KP_ENTER)
		{
			Rep = TKeyRepeat {};
			return static_cast<int> (nSel);
		}
		else if (nKey == RETROK_ESCAPE)
		{
			Rep = TKeyRepeat {};
			return -1;
		}
	}
}

enum ETextValidate
{
	VAL_ANY = 0,
	VAL_IPV4,
	VAL_IPV4_OPT,
	VAL_COUNTRY,
};

static bool RunTextDialog (const TCanvas &Base, TKeyRepeat &Rep,
			   const char *pTitle, std::string &Value,
			   unsigned nMaxLen, const std::string &Keymap,
			   ETextValidate Validate)
{
	Rep = TKeyRepeat {};
	std::string Buf = Value;
	if (Buf.size () > nMaxLen)
	{
		Buf.resize (nMaxLen);
	}
	unsigned nCursor = static_cast<unsigned> (Buf.size ());
	std::string ErrorMsg;

	constexpr unsigned W = 62;
	constexpr unsigned H = 9;
	constexpr unsigned FieldW = W - 6;
	const unsigned X = (COLS - W) / 2u;
	const unsigned Y = (ROWS - H) / 2u;

	for (;;)
	{
		unsigned nViewOff = 0;
		if (nCursor >= FieldW)
		{
			nViewOff = nCursor - FieldW + 1u;
		}

		TCanvas C = Base;
		C.Box (X, Y, W, H, COL_WHITE, COL_BLUE);
		C.TextCentered (X + 1, Y + 1, W - 2, pTitle, COL_YELLOW, COL_BLUE);

		// Editable input field
		C.Fill (X + 3, Y + 3, FieldW, 1, ' ', COL_BLACK, COL_GREY);
		for (unsigned i = 0; i < FieldW; i++)
		{
			const unsigned pos = nViewOff + i;
			const char ch = (pos < Buf.size ()) ? Buf[pos] : ' ';
			const bool bAtCur = (pos == nCursor);
			C.Put (X + 3 + i, Y + 3, static_cast<u8> (ch),
			       bAtCur ? COL_WHITE : COL_BLACK,
			       bAtCur ? COL_BLACK : COL_GREY);
		}

		if (!ErrorMsg.empty ())
		{
			C.TextCentered (X + 1, Y + 5, W - 2, ErrorMsg.c_str (), COL_YELLOW, COL_BLUE);
		}
		else
		{
			C.TextCentered (X + 1, Y + 5, W - 2,
					"Enter: Accept    ESC: Cancel", COL_LTGREY, COL_BLUE);
		}
		{
			char Hint[48];
			std::snprintf (Hint, sizeof Hint, "Keyboard layout: %s", Keymap.c_str ());
			C.TextCentered (X + 1, Y + 6, W - 2, Hint, COL_LTGREY, COL_BLUE);
		}
		PresentCanvas (C);

		unsigned nKey = 0;
		u8 ucMods = 0;
		WaitUIKey (Rep, nKey, ucMods);
		ErrorMsg.clear ();

		if (nKey == RETROK_ESCAPE)
		{
			Rep = TKeyRepeat {};
			return false;
		}
		if (nKey == RETROK_RETURN || nKey == RETROK_KP_ENTER)
		{
			const std::string Trimmed = TrimCopy (Buf);
			if (Validate == VAL_IPV4 && !IsValidIPv4 (Trimmed))
			{
				ErrorMsg = "Invalid IPv4 address (example: 192.168.1.50)";
				continue;
			}
			if (Validate == VAL_IPV4_OPT && !Trimmed.empty () && !IsValidIPv4 (Trimmed))
			{
				ErrorMsg = "Leave empty or enter IPv4 (example: 192.168.1.1)";
				continue;
			}
			if (Validate == VAL_COUNTRY && !IsValidCountry (Trimmed))
			{
				ErrorMsg = "Enter a 2-letter country code (example: ES, US)";
				continue;
			}
			Value = (Validate == VAL_COUNTRY) ? ToUpperCopy (Trimmed)
			      : ((Validate == VAL_IPV4 || Validate == VAL_IPV4_OPT) ? Trimmed : Buf);
			Rep = TKeyRepeat {};
			return true;
		}
		if (nKey == RETROK_LEFT)
		{
			if (nCursor > 0) nCursor--;
		}
		else if (nKey == RETROK_RIGHT)
		{
			if (nCursor < Buf.size ()) nCursor++;
		}
		else if (nKey == RETROK_HOME)
		{
			nCursor = 0;
		}
		else if (nKey == RETROK_END)
		{
			nCursor = static_cast<unsigned> (Buf.size ());
		}
		else if (nKey == RETROK_BACKSPACE)
		{
			if (nCursor > 0)
			{
				Buf.erase (nCursor - 1u, 1u);
				nCursor--;
			}
		}
		else if (nKey == RETROK_DELETE)
		{
			if (nCursor < Buf.size ())
			{
				Buf.erase (nCursor, 1u);
			}
		}
		else if ((ucMods & BARE_UI_MOD_CTRL) == 0 && (ucMods & BARE_UI_MOD_ALT) == 0)
		{
			const char ch = MapRetroKeyToChar (
				nKey,
				(ucMods & BARE_UI_MOD_SHIFT) != 0,
				(ucMods & BARE_UI_MOD_ALTGR) != 0,
				(ucMods & BARE_UI_MOD_CAPS) != 0,
				Keymap);
			if (ch >= 0x20 && ch <= 0x7E && Buf.size () < nMaxLen)
			{
				Buf.insert (Buf.begin () + static_cast<ptrdiff_t> (nCursor), ch);
				nCursor++;
			}
		}
	}
}

static void ShowNotice (const TCanvas &Base, const char *pTitle,
			const char *pMsg, unsigned nMillis)
{
	constexpr unsigned W = 56;
	constexpr unsigned H = 7;
	const unsigned X = (COLS - W) / 2u;
	const unsigned Y = (ROWS - H) / 2u;

	TCanvas C = Base;
	C.Box (X, Y, W, H, COL_WHITE, COL_BLUE);
	C.TextCentered (X + 1, Y + 1, W - 2, pTitle, COL_YELLOW, COL_BLUE);
	C.TextWrapped (X + 2, Y + 3, W - 4, 2, pMsg, COL_WHITE, COL_BLUE);
	PresentCanvas (C);

	if (nMillis > 0)
	{
		CScheduler::Get ()->MsSleep (nMillis);
	}
}

// ---------------------------------------------------------------------------
// Item stepping / activation
// ---------------------------------------------------------------------------

static void StepItem (TSetupState &S, const TMenuItem &It, int nDir)
{
	TConfig &C = S.Cur;

	auto CycleIdx = [] (unsigned nIdx, unsigned nCount, int d) -> unsigned {
		return static_cast<unsigned> (
			(static_cast<int> (nIdx) + d + static_cast<int> (nCount))
			% static_cast<int> (nCount));
	};

	switch (It.Id)
	{
	case ID_RESOLUTION:
	{
		const unsigned idx = CycleIdx (FindResolutionIndex (C.nWidth, C.nHeight),
					       RESOLUTION_COUNT, nDir);
		C.nWidth = RESOLUTIONS[idx].nWidth;
		C.nHeight = RESOLUTIONS[idx].nHeight;
		break;
	}
	case ID_OVERSCAN:
		C.bDisableOverscan = !C.bDisableOverscan;
		break;
	case ID_BOOT_LOG:
		C.nBootLog = CycleIdx (C.nBootLog, BOOT_LOG_COUNT, nDir);
		break;
	case ID_KEYMAP:
	{
		const unsigned idx = CycleIdx (FindStringIndex (KEYMAPS, C.Keymap), KEYMAP_COUNT, nDir);
		C.Keymap = KEYMAPS[idx];
		SyncKeymapInAutoexec (C);
		break;
	}
	case ID_CPU_MAX:
	{
		const unsigned idx = CycleIdx (FindUnsignedIndex (CPU_MAX_OPTIONS, C.nCPUMaxMHz),
					       CPU_MAX_COUNT, nDir);
		C.nCPUMaxMHz = CPU_MAX_OPTIONS[idx];
		break;
	}
	case ID_SOC_TEMP:
	{
		const unsigned idx = CycleIdx (FindUnsignedIndex (SOC_TEMP_OPTIONS, C.nSocMaxTemp),
					       SOC_TEMP_COUNT, nDir);
		C.nSocMaxTemp = SOC_TEMP_OPTIONS[idx];
		break;
	}
	case ID_CPU_CORE:
	{
		const unsigned idx = CycleIdx (FindStringIndex (CPU_CORES, C.CpuCore),
					       CPU_CORE_COUNT, nDir);
		C.CpuCore = CPU_CORES[idx];
		break;
	}
	case ID_CPU_CYCLES:
	{
		int nNext = static_cast<int> (C.nCpuCycles) + nDir * static_cast<int> (CYCLES_STEP);
		if (nNext < static_cast<int> (CYCLES_MIN)) nNext = static_cast<int> (CYCLES_MIN);
		if (nNext > static_cast<int> (CYCLES_MAX)) nNext = static_cast<int> (CYCLES_MAX);
		C.nCpuCycles = static_cast<unsigned> (nNext);
		C.CpuCyclesRaw.clear ();
		break;
	}
	case ID_CYCLE_STEP:
	{
		const unsigned idx = CycleIdx (FindUnsignedIndex (CYCLE_STEPS, C.nCycleStep),
					       CYCLE_STEP_COUNT, nDir);
		C.nCycleStep = CYCLE_STEPS[idx];
		break;
	}
	case ID_MEMSIZE:
	{
		const unsigned idx = CycleIdx (FindUnsignedIndex (MEM_SIZES, C.nMemSizeMB),
					       MEM_SIZE_COUNT, nDir);
		C.nMemSizeMB = MEM_SIZES[idx];
		break;
	}
	case ID_XMS: C.bXms = !C.bXms; break;
	case ID_EMS: C.bEms = !C.bEms; break;
	case ID_UMB: C.bUmb = !C.bUmb; break;

	case ID_MACHINE:
	{
		const unsigned idx = CycleIdx (FindStringIndex (MACHINES, C.Machine),
					       MACHINE_COUNT, nDir);
		C.Machine = MACHINES[idx];
		break;
	}
	case ID_JOYSTICK:
	{
		const unsigned idx = CycleIdx (FindStringIndex (JOYSTICKS, C.Joystick),
					       JOYSTICK_COUNT, nDir);
		C.Joystick = JOYSTICKS[idx];
		break;
	}
	case ID_SBTYPE:
	{
		const unsigned idx = CycleIdx (FindStringIndex (SB_TYPES, C.SbType),
					       SB_TYPE_COUNT, nDir);
		C.SbType = SB_TYPES[idx];
		break;
	}
	case ID_PCSPEAKER: C.bPcSpeaker = !C.bPcSpeaker; break;
	case ID_GUS:       C.bGus = !C.bGus; break;
	case ID_TANDY_SOUND:
	{
		const unsigned idx = CycleIdx (FindStringIndex (TANDY_SOUNDS, C.TandySound),
					       TANDY_SOUND_COUNT, nDir);
		C.TandySound = TANDY_SOUNDS[idx];
		break;
	}
	case ID_SOUNDFONT:
	{
		std::vector<std::string> List;
		List.push_back ("");
		List.push_back ("usb");
		for (const std::string &F : S.SoundFonts)
		{
			List.push_back (F);
		}
		unsigned nCur = 0;
		for (unsigned i = 0; i < List.size (); i++)
		{
			if (EqualsIgnoreCase (List[i], C.SoundFont))
			{
				nCur = i;
				break;
			}
		}
		const unsigned nNext = CycleIdx (nCur, static_cast<unsigned> (List.size ()), nDir);
		C.SoundFont = List[nNext];
		break;
	}
	case ID_NET_MODE:
		C.nNetMode = CycleIdx (C.nNetMode, NET_MODE_COUNT, nDir);
		break;
	case ID_NET_IFACE:
		C.bWifi = !C.bWifi;
		break;
	case ID_IPX:
		C.bIpx = !C.bIpx;
		break;
	case ID_CALL_AUTOEXEC_BAT:
		SyncCallAutoexecBat (C, !C.bCallAutoexecBat);
		break;
	case ID_AUTOEXEC_CMD:
	{
		const unsigned idx = It.nAutoexecIdx;
		if (nDir < 0 && idx > 0 && idx < C.AutoexecLines.size ())
		{
			std::swap (C.AutoexecLines[idx], C.AutoexecLines[idx - 1u]);
			if (S.nSel > 0) S.nSel--;
		}
		else if (nDir > 0 && idx + 1u < C.AutoexecLines.size ())
		{
			std::swap (C.AutoexecLines[idx], C.AutoexecLines[idx + 1u]);
			S.nSel++;
		}
		break;
	}
	default:
		break;
	}
}

static void DoSaveAndReboot (const TCanvas &Base, TKeyRepeat &Rep, TSetupState &S)
{
	const TDiff D = ComputeDiff (S.Orig, S.Cur);
	if (!D.Any ())
	{
		ShowNotice (Base, "Save & Reboot",
			    "No changes were made. Press ESC to exit.", 1100);
		return;
	}

	if (S.Cur.nNetMode != NET_MODE_OFF && S.Cur.bWifi && S.Cur.WifiSsid.empty ())
	{
		ShowNotice (Base, "Wi-Fi Configuration Incomplete",
			    "Please set a Wi-Fi SSID (or switch Interface to Ethernet) before saving.",
			    1800);
		return;
	}

	if (!RunConfirmDialog (Base, Rep, "Save Configuration and Reboot?",
			       "Write modified settings to the SD card and reboot the Raspberry Pi?"))
	{
		return;
	}

	ShowNotice (Base, "Saving Configuration", "Writing modified files to SD card...", 0);

	std::string Summary;
	const bool bOk = SaveModified (S.Paths, S.Orig, S.Cur, Summary);
	if (bOk)
	{
		CLogger::Get ()->Write (FromSetup, LogNotice,
					"saved: %s", Summary.c_str ());
		const std::string Msg = "Saved: " + Summary + "\nFlushing SD card and rebooting...";
		ShowNotice (Base, "Configuration Saved", Msg.c_str (), 1200);
		S.bSaved = true;
		S.bDone = true;
	}
	else
	{
		CLogger::Get ()->Write (FromSetup, LogError, "failed to save one or more files");
		ShowNotice (Base, "Save Error",
			    "Failed to write one or more files on the SD card. Check card write protection.",
			    2000);
	}
}

static void DoLoadDefaults (const TCanvas &Base, TKeyRepeat &Rep, TSetupState &S)
{
	const std::string Msg = "Load optimized defaults for " + S.BoardName
			      + "?\n(Network, Wi-Fi, Keymap and Autoexec are kept.)";
	if (RunConfirmDialog (Base, Rep, "Load Optimized Defaults?", Msg.c_str ()))
	{
		ApplyOptimizedDefaults (S.Cur, S.BoardName.c_str ());
	}
}

static void DoDiscardAndExit (const TCanvas &Base, TKeyRepeat &Rep, TSetupState &S)
{
	if (ComputeDiff (S.Orig, S.Cur).Any ())
	{
		if (!RunConfirmDialog (Base, Rep, "Discard Changes and Exit?",
				       "You have unsaved changes. Quit without saving?", false))
		{
			return;
		}
	}
	S.bSaved = false;
	S.bDone = true;
}

static void ActivateItem (const TCanvas &Base, TKeyRepeat &Rep,
			  TSetupState &S, const TMenuItem &It)
{
	TConfig &C = S.Cur;

	if (It.Kind == ITEM_BOOL)
	{
		StepItem (S, It, 1);
		return;
	}

	if (It.Kind == ITEM_ACTION)
	{
		if (It.Id == ID_ACT_SAVE_REBOOT)      DoSaveAndReboot (Base, Rep, S);
		else if (It.Id == ID_ACT_DISCARD_EXIT) DoDiscardAndExit (Base, Rep, S);
		else if (It.Id == ID_ACT_DEFAULTS)     DoLoadDefaults (Base, Rep, S);
		return;
	}

	if (It.Kind == ITEM_TEXT)
	{
		if (It.Id == ID_NET_IP)
		{
			RunTextDialog (Base, Rep, "Static IP Address", C.IP, 15, C.Keymap, VAL_IPV4);
		}
		else if (It.Id == ID_NET_MASK)
		{
			RunTextDialog (Base, Rep, "Subnet Mask", C.Netmask, 15, C.Keymap, VAL_IPV4);
		}
		else if (It.Id == ID_NET_GW)
		{
			RunTextDialog (Base, Rep, "Default Gateway (optional)", C.Gateway, 15, C.Keymap, VAL_IPV4_OPT);
		}
		else if (It.Id == ID_WIFI_COUNTRY)
		{
			RunTextDialog (Base, Rep, "Wi-Fi Country Code (2 letters)",
				       C.WifiCountry, 2, C.Keymap, VAL_COUNTRY);
		}
		else if (It.Id == ID_WIFI_SSID)
		{
			RunTextDialog (Base, Rep, "Wi-Fi Network Name (SSID)",
				       C.WifiSsid, 63, C.Keymap, VAL_ANY);
		}
		else if (It.Id == ID_WIFI_PSK)
		{
			RunTextDialog (Base, Rep, "Wi-Fi Password (leave empty if open)",
				       C.WifiPsk, 63, C.Keymap, VAL_ANY);
		}
		return;
	}

	if (It.Kind == ITEM_AUTOEXEC_LINE && It.nAutoexecIdx < C.AutoexecLines.size ())
	{
		std::string Line = C.AutoexecLines[It.nAutoexecIdx];
		if (RunTextDialog (Base, Rep, "Edit Autoexec Command", Line,
				   MAX_AUTOEXEC_LEN, C.Keymap, VAL_ANY))
		{
			const std::string T = TrimCopy (Line);
			if (T.empty ())
			{
				C.AutoexecLines.erase (C.AutoexecLines.begin ()
						       + static_cast<ptrdiff_t> (It.nAutoexecIdx));
			}
			else
			{
				C.AutoexecLines[It.nAutoexecIdx] = T;
			}
			C.bCallAutoexecBat = false;
			for (const std::string &L : C.AutoexecLines)
			{
				if (IsCallAutoexecLine (L))
				{
					C.bCallAutoexecBat = true;
				}
			}
		}
		return;
	}

	if (It.Kind == ITEM_AUTOEXEC_ADD && C.AutoexecLines.size () < MAX_AUTOEXEC_LINES)
	{
		std::string Line;
		if (RunTextDialog (Base, Rep, "Add Autoexec Command", Line,
				   MAX_AUTOEXEC_LEN, C.Keymap, VAL_ANY))
		{
			const std::string T = TrimCopy (Line);
			if (!T.empty ())
			{
				C.AutoexecLines.push_back (T);
				if (IsCallAutoexecLine (T))
				{
					C.bCallAutoexecBat = true;
				}
			}
		}
		return;
	}

	// Choice popup for ENUM and CYCLES items
	std::vector<std::string> Opts;
	unsigned nCur = 0;

	switch (It.Id)
	{
	case ID_RESOLUTION:
		for (unsigned i = 0; i < RESOLUTION_COUNT; i++) Opts.push_back (RESOLUTIONS[i].pLabel);
		nCur = FindResolutionIndex (C.nWidth, C.nHeight);
		break;
	case ID_BOOT_LOG:
		for (unsigned i = 0; i < BOOT_LOG_COUNT; i++) Opts.push_back (BOOT_LOGS[i]);
		nCur = C.nBootLog;
		break;
	case ID_KEYMAP:
		for (unsigned i = 0; i < KEYMAP_COUNT; i++) Opts.push_back (KEYMAPS[i]);
		nCur = FindStringIndex (KEYMAPS, C.Keymap);
		break;
	case ID_CPU_MAX:
		for (unsigned i = 0; i < CPU_MAX_COUNT; i++) Opts.push_back (FormatCPUMax (CPU_MAX_OPTIONS[i]));
		nCur = FindUnsignedIndex (CPU_MAX_OPTIONS, C.nCPUMaxMHz);
		break;
	case ID_SOC_TEMP:
		for (unsigned i = 0; i < SOC_TEMP_COUNT; i++) Opts.push_back (FormatUnsigned (SOC_TEMP_OPTIONS[i], " C"));
		nCur = FindUnsignedIndex (SOC_TEMP_OPTIONS, C.nSocMaxTemp);
		break;
	case ID_CPU_CORE:
		for (unsigned i = 0; i < CPU_CORE_COUNT; i++) Opts.push_back (CPU_CORES[i]);
		nCur = FindStringIndex (CPU_CORES, C.CpuCore);
		break;
	case ID_CPU_CYCLES:
	{
		unsigned idx = 0;
		for (unsigned cyc = CYCLES_MIN; cyc <= CYCLES_MAX; cyc += CYCLES_STEP, idx++)
		{
			Opts.push_back (FormatUnsigned (cyc));
			if (cyc == C.nCpuCycles) nCur = idx;
		}
		break;
	}
	case ID_CYCLE_STEP:
		for (unsigned i = 0; i < CYCLE_STEP_COUNT; i++) Opts.push_back (FormatUnsigned (CYCLE_STEPS[i]));
		nCur = FindUnsignedIndex (CYCLE_STEPS, C.nCycleStep);
		break;
	case ID_MEMSIZE:
		for (unsigned i = 0; i < MEM_SIZE_COUNT; i++) Opts.push_back (FormatUnsigned (MEM_SIZES[i], " MB"));
		nCur = FindUnsignedIndex (MEM_SIZES, C.nMemSizeMB);
		break;
	case ID_MACHINE:
		for (unsigned i = 0; i < MACHINE_COUNT; i++) Opts.push_back (MACHINES[i]);
		nCur = FindStringIndex (MACHINES, C.Machine);
		break;
	case ID_JOYSTICK:
		for (unsigned i = 0; i < JOYSTICK_COUNT; i++) Opts.push_back (JOYSTICKS[i]);
		nCur = FindStringIndex (JOYSTICKS, C.Joystick);
		break;
	case ID_SBTYPE:
		for (unsigned i = 0; i < SB_TYPE_COUNT; i++) Opts.push_back (SB_TYPES[i]);
		nCur = FindStringIndex (SB_TYPES, C.SbType);
		break;
	case ID_TANDY_SOUND:
		for (unsigned i = 0; i < TANDY_SOUND_COUNT; i++) Opts.push_back (TANDY_SOUNDS[i]);
		nCur = FindStringIndex (TANDY_SOUNDS, C.TandySound);
		break;
	case ID_SOUNDFONT:
		Opts.push_back ("Disabled");
		Opts.push_back ("USB MIDI");
		nCur = C.SoundFont == "usb" ? 1u : 0u;
		for (unsigned i = 0; i < S.SoundFonts.size (); i++)
		{
			Opts.push_back (S.SoundFonts[i]);
			if (EqualsIgnoreCase (S.SoundFonts[i], C.SoundFont))
			{
				nCur = i + 2u;
			}
		}
		break;
	case ID_NET_MODE:
		for (unsigned i = 0; i < NET_MODE_COUNT; i++) Opts.push_back (NET_MODES[i]);
		nCur = C.nNetMode;
		break;
	default:
		return;
	}

	const int nPick = RunChoiceDialog (Base, Rep, It.Label.c_str (), Opts, nCur);
	if (nPick < 0)
	{
		return;
	}
	const unsigned uPick = static_cast<unsigned> (nPick);

	switch (It.Id)
	{
	case ID_RESOLUTION:
		C.nWidth = RESOLUTIONS[uPick].nWidth;
		C.nHeight = RESOLUTIONS[uPick].nHeight;
		break;
	case ID_BOOT_LOG:    C.nBootLog = uPick; break;
	case ID_KEYMAP:
		C.Keymap = KEYMAPS[uPick];
		SyncKeymapInAutoexec (C);
		break;
	case ID_CPU_MAX:     C.nCPUMaxMHz = CPU_MAX_OPTIONS[uPick]; break;
	case ID_SOC_TEMP:    C.nSocMaxTemp = SOC_TEMP_OPTIONS[uPick]; break;
	case ID_CPU_CORE:    C.CpuCore = CPU_CORES[uPick]; break;
	case ID_CPU_CYCLES:  C.nCpuCycles = CYCLES_MIN + uPick * CYCLES_STEP; break;
	case ID_CYCLE_STEP:  C.nCycleStep = CYCLE_STEPS[uPick]; break;
	case ID_MEMSIZE:     C.nMemSizeMB = MEM_SIZES[uPick]; break;
	case ID_MACHINE:     C.Machine = MACHINES[uPick]; break;
	case ID_JOYSTICK:    C.Joystick = JOYSTICKS[uPick]; break;
	case ID_SBTYPE:      C.SbType = SB_TYPES[uPick]; break;
	case ID_TANDY_SOUND: C.TandySound = TANDY_SOUNDS[uPick]; break;
	case ID_SOUNDFONT:
		C.SoundFont = uPick == 0 ? "" : uPick == 1 ? "usb" : S.SoundFonts[uPick - 2u];
		break;
	case ID_NET_MODE:    C.nNetMode = uPick; break;
	default: break;
	}
}

} // namespace

// ---------------------------------------------------------------------------
// Public entry point
// ---------------------------------------------------------------------------

boolean BareSetupRun (const char *pBoardName, const char *pSnapshot,
		      boolean bFromDOS)
{
	CLogger::Get ()->Write (FromSetup, LogNotice, "entering BM-DOS Setup");

	TSetupState State;
	State.Paths = DefaultSDPaths ();
	State.BoardName = (pBoardName != nullptr && pBoardName[0] != '\0') ? pBoardName : "Raspberry Pi";
	State.Snapshot = (pSnapshot != nullptr && pSnapshot[0] != '\0') ? pSnapshot : "";
	State.bFromDOS = (bFromDOS != FALSE);

	LoadAll (State.Paths, State.Orig, State.SoundFonts, State.bHasWifiFw);
	State.Cur = State.Orig;

	BareInputSetUIMode (TRUE);

	TCanvas Canvas;
	TKeyRepeat Repeat;

	while (!State.bDone)
	{
		std::vector<TMenuItem> Items = BuildTabItems (State);
		EnsureValidSelection (State, Items);
		RenderMainScreen (Canvas, State, Items);
		PresentCanvas (Canvas);

		unsigned nKey = 0;
		u8 ucMods = 0;
		WaitUIKey (Repeat, nKey, ucMods);

		if (nKey == RETROK_LEFT)
		{
			State.nTab = (State.nTab == 0) ? (TAB_COUNT - 1u) : (State.nTab - 1u);
			State.nSel = 0;
			State.nScroll = 0;
		}
		else if (nKey == RETROK_RIGHT)
		{
			State.nTab = (State.nTab + 1u) % TAB_COUNT;
			State.nSel = 0;
			State.nScroll = 0;
		}
		else if (nKey == RETROK_UP)
		{
			MoveSelection (State, Items, -1);
		}
		else if (nKey == RETROK_DOWN)
		{
			MoveSelection (State, Items, 1);
		}
		else if (nKey == RETROK_F9)
		{
			DoLoadDefaults (Canvas, Repeat, State);
		}
		else if (nKey == RETROK_F10)
		{
			DoSaveAndReboot (Canvas, Repeat, State);
		}
		else if (nKey == RETROK_ESCAPE)
		{
			DoDiscardAndExit (Canvas, Repeat, State);
		}
		else if (nKey == RETROK_RETURN || nKey == RETROK_KP_ENTER)
		{
			if (State.nSel < Items.size () && IsSelectable (Items[State.nSel]))
			{
				ActivateItem (Canvas, Repeat, State, Items[State.nSel]);
			}
		}
		else if (nKey == RETROK_SPACE || IsPlusKey (nKey, ucMods, State.Cur.Keymap))
		{
			if (State.nSel < Items.size () && IsSelectable (Items[State.nSel]))
			{
				StepItem (State, Items[State.nSel], 1);
			}
		}
		else if (IsMinusKey (nKey, ucMods, State.Cur.Keymap))
		{
			if (State.nSel < Items.size () && IsSelectable (Items[State.nSel]))
			{
				StepItem (State, Items[State.nSel], -1);
			}
		}
		else if (nKey == RETROK_DELETE && State.nTab == TAB_AUTOEXEC)
		{
			if (State.nSel < Items.size ()
			    && Items[State.nSel].Kind == ITEM_AUTOEXEC_LINE
			    && Items[State.nSel].nAutoexecIdx < State.Cur.AutoexecLines.size ())
			{
				const unsigned idx = Items[State.nSel].nAutoexecIdx;
				State.Cur.AutoexecLines.erase (State.Cur.AutoexecLines.begin ()
							       + static_cast<ptrdiff_t> (idx));
				State.Cur.bCallAutoexecBat = false;
				for (const std::string &L : State.Cur.AutoexecLines)
				{
					if (IsCallAutoexecLine (L))
					{
						State.Cur.bCallAutoexecBat = true;
					}
				}
			}
		}
	}

	BareInputSetUIMode (FALSE);

	CLogger::Get ()->Write (FromSetup, LogNotice,
				"leaving BM-DOS Setup (saved=%s)",
				State.bSaved ? "yes" : "no");

	return State.bSaved ? TRUE : FALSE;
}
