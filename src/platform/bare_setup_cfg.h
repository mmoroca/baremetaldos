//
// bare_setup_cfg.h
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// BM-DOS - pure C++ configuration reader, non-destructive writer and keyboard
// text mapper for the BIOS Setup utility.
//
// Why this lives in a header free of Circle dependencies:
//   The Setup utility modifies five real boot/emulation files on the SD card
//   (config.txt, cmdline.txt, boot.conf, dosbox.conf and wpa_supplicant.conf).
//   A silent typo here can break HDMI, overscan, Wi-Fi or C: mounting on the
//   next boot.  Keeping all parsing, validation, non-destructive rewriting and
//   key-to-character mapping in standard C++ lets `make check-setup` test every
//   code path on the host in milliseconds before building for AArch64.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#ifndef BARE_SETUP_CFG_H
#define BARE_SETUP_CFG_H

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <string>
#include <vector>

namespace bare_setup
{

// ---------------------------------------------------------------------------
// Option tables
// ---------------------------------------------------------------------------

struct TResolution
{
	unsigned nWidth;
	unsigned nHeight;
	const char *pLabel;
};

constexpr TResolution RESOLUTIONS[] =
{
	{  640,  480, "640x480"   },
	{  800,  600, "800x600"   },
	{ 1024,  768, "1024x768"  },
	{ 1280,  720, "1280x720"  },
	{ 1920, 1080, "1920x1080" },
};
constexpr unsigned RESOLUTION_COUNT = sizeof RESOLUTIONS / sizeof RESOLUTIONS[0];

constexpr const char *BOOT_LOGS[] = { "off", "quiet", "auto" };
constexpr unsigned BOOT_LOG_COUNT = sizeof BOOT_LOGS / sizeof BOOT_LOGS[0];

// Circle provides keymap_{de,dv,es,fr,it,uk,us}.h (no Portuguese keymap).
constexpr const char *KEYMAPS[] = { "es", "us", "uk", "de", "fr", "it" };
constexpr unsigned KEYMAP_COUNT = sizeof KEYMAPS / sizeof KEYMAPS[0];

constexpr unsigned CPU_MAX_OPTIONS[] = { 0, 1200, 1500, 1800, 2000 };
constexpr unsigned CPU_MAX_COUNT = sizeof CPU_MAX_OPTIONS / sizeof CPU_MAX_OPTIONS[0];

// Circle rejects socmaxtemp > 78 and silently falls back to 60 C.
constexpr unsigned SOC_TEMP_OPTIONS[] = { 65, 70, 75, 78 };
constexpr unsigned SOC_TEMP_COUNT = sizeof SOC_TEMP_OPTIONS / sizeof SOC_TEMP_OPTIONS[0];

constexpr const char *CPU_CORES[] = { "dynamic", "auto", "normal" };
constexpr unsigned CPU_CORE_COUNT = sizeof CPU_CORES / sizeof CPU_CORES[0];

constexpr unsigned CYCLES_MIN  = 6000;
constexpr unsigned CYCLES_MAX  = 60000;
constexpr unsigned CYCLES_STEP = 2000;

constexpr unsigned CYCLE_STEPS[] = { 500, 1000, 2000, 5000 };
constexpr unsigned CYCLE_STEP_COUNT = sizeof CYCLE_STEPS / sizeof CYCLE_STEPS[0];

// DOSBox clamps memsize to MAX_MEMORY - 1 = 63 MB (hardware/memory.cpp:561).
constexpr unsigned MEM_SIZES[] = { 4, 8, 16, 32, 63 };
constexpr unsigned MEM_SIZE_COUNT = sizeof MEM_SIZES / sizeof MEM_SIZES[0];

constexpr const char *MACHINES[] =
{
	"svga_s3", "vgaonly", "ega", "cga", "tandy", "hercules",
	"vesa_nolfb", "vesa_oldvbe"
};
constexpr unsigned MACHINE_COUNT = sizeof MACHINES / sizeof MACHINES[0];

constexpr const char *JOYSTICKS[] = { "none", "auto", "2axis", "4axis" };
constexpr unsigned JOYSTICK_COUNT = sizeof JOYSTICKS / sizeof JOYSTICKS[0];

constexpr const char *SB_TYPES[] = { "sb16", "sbpro2", "sbpro1", "sb2", "sb1", "none" };
constexpr unsigned SB_TYPE_COUNT = sizeof SB_TYPES / sizeof SB_TYPES[0];

constexpr const char *TANDY_SOUNDS[] = { "off", "auto", "on" };
constexpr unsigned TANDY_SOUND_COUNT = sizeof TANDY_SOUNDS / sizeof TANDY_SOUNDS[0];

constexpr const char *NET_MODES[] = { "DHCP", "Static IP", "Off" };
constexpr unsigned NET_MODE_COUNT = sizeof NET_MODES / sizeof NET_MODES[0];

constexpr unsigned NET_MODE_DHCP   = 0;
constexpr unsigned NET_MODE_STATIC = 1;
constexpr unsigned NET_MODE_OFF    = 2;

constexpr unsigned MAX_AUTOEXEC_LINES = 32;
constexpr unsigned MAX_AUTOEXEC_LEN   = 76;

constexpr const char *CALL_AUTOEXEC_LINE = "IF EXIST C:\\AUTOEXEC.BAT CALL C:\\AUTOEXEC.BAT";

// ---------------------------------------------------------------------------
// File paths (injectable for host tests)
// ---------------------------------------------------------------------------

struct TPaths
{
	const char *pBootConf;
	const char *pCmdline;
	const char *pConfigTxt;
	const char *pDosboxConf;
	const char *pWpaConf;
	const char *pWpaDisabled;
	const char *pSoundfontsDir;
	const char *pFirmwareDir;
};

inline TPaths DefaultSDPaths (void)
{
	return TPaths {
		"SD:/boot.conf",
		"SD:/cmdline.txt",
		"SD:/config.txt",
		"SD:/dosbox/dosbox.conf",
		"SD:/wpa_supplicant.conf",
		"SD:/wpa_supplicant.conf.disabled",
		"SD:/dosbox/system/soundfonts",
		"SD:/firmware",
	};
}

// ---------------------------------------------------------------------------
// Configuration model
// ---------------------------------------------------------------------------

struct TConfig
{
	// System
	unsigned nWidth = 1280;
	unsigned nHeight = 720;
	bool bDisableOverscan = true;
	unsigned nBootLog = 0;		// 0=off, 1=quiet, 2=auto
	unsigned nCmdlineLogLevel = 4;	// loglevel= read from cmdline.txt
	std::string Keymap = "es";
	unsigned nCPUMaxMHz = 0;
	unsigned nSocMaxTemp = 75;

	// Hardware (CPU & Memory)
	std::string CpuCore = "dynamic";
	unsigned nCpuCycles = 24000;
	std::string CpuCyclesRaw;	// non-empty preserves "max"/"auto"/etc. verbatim
	unsigned nCycleStep = 2000;
	unsigned nMemSizeMB = 16;
	bool bXms = true;
	bool bEms = true;
	bool bUmb = true;

	// Video / Audio / Joystick
	std::string Machine = "svga_s3";
	std::string Joystick = "auto";
	std::string SbType = "sb16";
	// Read-only hardware resources loaded from dosbox.conf (displayed in Setup
	// so users know what to pick in DOS game SETUP.EXE; never overwritten here).
	unsigned nSbBase = 0x220;
	unsigned nSbIrq  = 7;
	unsigned nSbDma  = 1;
	unsigned nSbHdma = 5;
	bool bPcSpeaker = true;
	bool bGus = false;
	unsigned nGusBase = 0x240;
	unsigned nGusIrq  = 5;
	unsigned nGusDma  = 3;
	std::string TandySound = "auto";
	std::string SoundFont;		// .sf2 name, "usb", or empty for Disabled

	// Network
	unsigned nNetMode = NET_MODE_DHCP;
	std::string IP = "192.168.1.50";
	std::string Netmask = "255.255.255.0";
	std::string Gateway = "192.168.1.1";
	bool bWifi = false;
	std::string WifiCountry = "ES";
	std::string WifiSsid;
	std::string WifiPsk;
	bool bIpx = true;

	// Autoexec
	bool bCallAutoexecBat = false;
	std::vector<std::string> AutoexecLines;
};

struct TDiff
{
	bool bBootConf = false;
	bool bCmdline = false;
	bool bConfigTxt = false;
	bool bDosboxConf = false;
	bool bAutoexec = false;
	bool bWpa = false;

	bool Any (void) const
	{
		return bBootConf || bCmdline || bConfigTxt || bDosboxConf || bAutoexec || bWpa;
	}
};

// ---------------------------------------------------------------------------
// Small string & validation helpers
// ---------------------------------------------------------------------------

inline std::string TrimCopy (const std::string &s)
{
	size_t nStart = 0;
	while (nStart < s.size () && std::isspace (static_cast<unsigned char> (s[nStart])))
	{
		nStart++;
	}
	size_t nEnd = s.size ();
	while (nEnd > nStart && std::isspace (static_cast<unsigned char> (s[nEnd - 1])))
	{
		nEnd--;
	}
	return s.substr (nStart, nEnd - nStart);
}

inline std::string ToLowerCopy (const std::string &s)
{
	std::string Out = s;
	for (char &c : Out)
	{
		c = static_cast<char> (std::tolower (static_cast<unsigned char> (c)));
	}
	return Out;
}

inline std::string ToUpperCopy (const std::string &s)
{
	std::string Out = s;
	for (char &c : Out)
	{
		c = static_cast<char> (std::toupper (static_cast<unsigned char> (c)));
	}
	return Out;
}

inline bool EqualsIgnoreCase (const std::string &a, const std::string &b)
{
	if (a.size () != b.size ())
	{
		return false;
	}
	for (size_t i = 0; i < a.size (); i++)
	{
		if (std::tolower (static_cast<unsigned char> (a[i]))
		    != std::tolower (static_cast<unsigned char> (b[i])))
		{
			return false;
		}
	}
	return true;
}

inline bool StartsWithIgnoreCase (const std::string &s, const char *pPrefix)
{
	const size_t nLen = std::strlen (pPrefix);
	if (s.size () < nLen)
	{
		return false;
	}
	for (size_t i = 0; i < nLen; i++)
	{
		if (std::tolower (static_cast<unsigned char> (s[i]))
		    != std::tolower (static_cast<unsigned char> (pPrefix[i])))
		{
			return false;
		}
	}
	return true;
}

inline bool EndsWithIgnoreCase (const std::string &s, const char *pSuffix)
{
	const size_t nLen = std::strlen (pSuffix);
	if (s.size () < nLen)
	{
		return false;
	}
	const size_t nOff = s.size () - nLen;
	for (size_t i = 0; i < nLen; i++)
	{
		if (std::tolower (static_cast<unsigned char> (s[nOff + i]))
		    != std::tolower (static_cast<unsigned char> (pSuffix[i])))
		{
			return false;
		}
	}
	return true;
}

inline bool ParseBoolValue (const std::string &Val, bool bDefault)
{
	const std::string Low = ToLowerCopy (TrimCopy (Val));
	if (Low == "true" || Low == "1" || Low == "yes" || Low == "on")
	{
		return true;
	}
	if (Low == "false" || Low == "0" || Low == "no" || Low == "off")
	{
		return false;
	}
	return bDefault;
}

inline bool IsValidIPv4 (const std::string &Str)
{
	const char *p = Str.c_str ();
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

inline bool IsValidCountry (const std::string &Str)
{
	return Str.size () == 2
	       && std::isalpha (static_cast<unsigned char> (Str[0]))
	       && std::isalpha (static_cast<unsigned char> (Str[1]));
}

inline bool ReadFileLines (const char *pPath, std::vector<std::string> &Lines)
{
	Lines.clear ();
	if (pPath == nullptr)
	{
		return false;
	}
	FILE *pFile = std::fopen (pPath, "r");
	if (pFile == nullptr)
	{
		return false;
	}

	std::string Cur;
	char Buf[256];
	while (std::fgets (Buf, sizeof Buf, pFile) != nullptr)
	{
		Cur += Buf;
		if (!Cur.empty () && Cur.back () == '\n')
		{
			Cur.pop_back ();
			if (!Cur.empty () && Cur.back () == '\r')
			{
				Cur.pop_back ();
			}
			Lines.push_back (Cur);
			Cur.clear ();
		}
	}
	if (!Cur.empty ())
	{
		if (Cur.back () == '\r')
		{
			Cur.pop_back ();
		}
		Lines.push_back (Cur);
	}
	std::fclose (pFile);
	return true;
}

inline bool WriteFileLines (const char *pPath, const std::vector<std::string> &Lines)
{
	if (pPath == nullptr)
	{
		return false;
	}
	FILE *pFile = std::fopen (pPath, "w");
	if (pFile == nullptr)
	{
		return false;
	}
	for (const std::string &Line : Lines)
	{
		if (std::fwrite (Line.data (), 1, Line.size (), pFile) != Line.size ()
		    || std::fputc ('\n', pFile) == EOF)
		{
			std::fclose (pFile);
			return false;
		}
	}
	return std::fclose (pFile) == 0;
}

inline bool FileExists (const char *pPath)
{
	if (pPath == nullptr)
	{
		return false;
	}
	FILE *pFile = std::fopen (pPath, "r");
	if (pFile == nullptr)
	{
		return false;
	}
	std::fclose (pFile);
	return true;
}

// ---------------------------------------------------------------------------
// Autoexec synchronization helpers
// ---------------------------------------------------------------------------

inline bool IsKeybLine (const std::string &Line)
{
	const std::string T = TrimCopy (Line);
	return StartsWithIgnoreCase (T, "keyb ") || EqualsIgnoreCase (T, "keyb");
}

inline bool IsCallAutoexecLine (const std::string &Line)
{
	const std::string T = ToUpperCopy (TrimCopy (Line));
	return T.find ("AUTOEXEC.BAT") != std::string::npos
	       && T.find ("CALL") != std::string::npos;
}

inline void SyncKeymapInAutoexec (TConfig &Cfg)
{
	const bool bUseKeyb = !EqualsIgnoreCase (Cfg.Keymap, "us");
	const std::string WantLine = bUseKeyb ? ("KEYB " + ToLowerCopy (Cfg.Keymap) + " 850") : "";

	for (size_t i = 0; i < Cfg.AutoexecLines.size (); i++)
	{
		if (IsKeybLine (Cfg.AutoexecLines[i]))
		{
			if (bUseKeyb)
			{
				Cfg.AutoexecLines[i] = WantLine;
			}
			else
			{
				Cfg.AutoexecLines.erase (Cfg.AutoexecLines.begin ()
							 + static_cast<ptrdiff_t> (i));
			}
			return;
		}
	}

	if (bUseKeyb && Cfg.AutoexecLines.size () < MAX_AUTOEXEC_LINES)
	{
		// Place KEYB before any CALL C:\AUTOEXEC.BAT line so user batch
		// commands run with the chosen keyboard layout already active.
		size_t nInsert = Cfg.AutoexecLines.size ();
		for (size_t i = 0; i < Cfg.AutoexecLines.size (); i++)
		{
			if (IsCallAutoexecLine (Cfg.AutoexecLines[i]))
			{
				nInsert = i;
				break;
			}
		}
		Cfg.AutoexecLines.insert (Cfg.AutoexecLines.begin ()
					  + static_cast<ptrdiff_t> (nInsert),
					  WantLine);
	}
}

inline void SyncCallAutoexecBat (TConfig &Cfg, bool bEnable)
{
	Cfg.bCallAutoexecBat = bEnable;
	for (size_t i = 0; i < Cfg.AutoexecLines.size (); )
	{
		if (IsCallAutoexecLine (Cfg.AutoexecLines[i]))
		{
			if (bEnable)
			{
				Cfg.AutoexecLines[i] = CALL_AUTOEXEC_LINE;
				return;
			}
			Cfg.AutoexecLines.erase (Cfg.AutoexecLines.begin ()
						 + static_cast<ptrdiff_t> (i));
		}
		else
		{
			i++;
		}
	}
	if (bEnable && Cfg.AutoexecLines.size () < MAX_AUTOEXEC_LINES)
	{
		Cfg.AutoexecLines.push_back (CALL_AUTOEXEC_LINE);
	}
}

// ---------------------------------------------------------------------------
// Scanning helpers (SoundFonts & WLAN firmware)
// ---------------------------------------------------------------------------

inline void ScanSoundFonts (const char *pDir, std::vector<std::string> &Out)
{
	Out.clear ();
	if (pDir == nullptr)
	{
		return;
	}
	DIR *pD = opendir (pDir);
	if (pD == nullptr)
	{
		return;
	}
	struct dirent *pEnt;
	while ((pEnt = readdir (pD)) != nullptr)
	{
		const std::string Name = pEnt->d_name;
		if (Name.empty () || Name[0] == '.')
		{
			continue;
		}
		if (EndsWithIgnoreCase (Name, ".sf2"))
		{
			Out.push_back (Name);
		}
	}
	closedir (pD);

	// Simple insertion sort so the order is deterministic without <algorithm>.
	for (size_t i = 1; i < Out.size (); i++)
	{
		std::string Key = Out[i];
		size_t j = i;
		while (j > 0 && ToLowerCopy (Key) < ToLowerCopy (Out[j - 1]))
		{
			Out[j] = Out[j - 1];
			j--;
		}
		Out[j] = Key;
	}
}

inline bool HasWifiFirmware (const char *pDir)
{
	if (pDir == nullptr)
	{
		return false;
	}
	DIR *pD = opendir (pDir);
	if (pD == nullptr)
	{
		return false;
	}
	bool bFound = false;
	struct dirent *pEnt;
	while ((pEnt = readdir (pD)) != nullptr)
	{
		const std::string Name = pEnt->d_name;
		if (StartsWithIgnoreCase (Name, "brcmfmac") && EndsWithIgnoreCase (Name, ".bin"))
		{
			bFound = true;
			break;
		}
	}
	closedir (pD);
	return bFound;
}

// ---------------------------------------------------------------------------
// Loaders
// ---------------------------------------------------------------------------

inline std::string EscapeWpaValue (const std::string &Val)
{
	std::string Out;
	Out.reserve (Val.size ());
	for (char c : Val)
	{
		if (c == '\\' || c == '"')
		{
			Out += '\\';
		}
		Out += c;
	}
	return Out;
}

inline void ParseWpaFile (const char *pPath, std::string &Country,
			  std::string &Ssid, std::string &Psk)
{
	std::vector<std::string> Lines;
	if (!ReadFileLines (pPath, Lines))
	{
		return;
	}

	// Strip '#' comments ONLY outside double quotes (respecting \" and \\)
	// so Wi-Fi SSIDs and passwords containing '#' are never truncated.
	auto StripCommentQuoteAware = [] (const std::string &Raw) -> std::string {
		bool bInQuotes = false;
		bool bEsc = false;
		for (size_t i = 0; i < Raw.size (); i++)
		{
			const char c = Raw[i];
			if (bEsc)
			{
				bEsc = false;
				continue;
			}
			if (c == '\\' && bInQuotes)
			{
				bEsc = true;
				continue;
			}
			if (c == '"')
			{
				bInQuotes = !bInQuotes;
				continue;
			}
			if (c == '#' && !bInQuotes)
			{
				return Raw.substr (0, i);
			}
		}
		return Raw;
	};

	auto UnquoteWpa = [] (const std::string &Val) -> std::string {
		const std::string T = TrimCopy (Val);
		if (T.size () < 2 || T.front () != '"' || T.back () != '"')
		{
			return T;
		}
		std::string Out;
		Out.reserve (T.size () - 2);
		bool bEsc = false;
		for (size_t i = 1; i + 1 < T.size (); i++)
		{
			const char c = T[i];
			if (bEsc)
			{
				Out += c;
				bEsc = false;
			}
			else if (c == '\\')
			{
				bEsc = true;
			}
			else
			{
				Out += c;
			}
		}
		if (bEsc)
		{
			Out += '\\';
		}
		return Out;
	};

	for (const std::string &Raw : Lines)
	{
		const std::string Line = TrimCopy (StripCommentQuoteAware (Raw));
		const size_t nEq = Line.find ('=');
		if (nEq == std::string::npos)
		{
			continue;
		}
		const std::string Key = ToLowerCopy (TrimCopy (Line.substr (0, nEq)));
		const std::string Val = TrimCopy (Line.substr (nEq + 1));
		if (Key == "country" && IsValidCountry (Val))
		{
			Country = ToUpperCopy (Val);
		}
		else if (Key == "ssid")
		{
			Ssid = UnquoteWpa (Val);
		}
		else if (Key == "psk")
		{
			Psk = UnquoteWpa (Val);
		}
	}
}

inline void LoadAll (const TPaths &Paths, TConfig &Cfg,
		     std::vector<std::string> &SoundFonts,
		     bool &bHasWifiFw)
{
	Cfg = TConfig {};
	ScanSoundFonts (Paths.pSoundfontsDir, SoundFonts);
	bHasWifiFw = HasWifiFirmware (Paths.pFirmwareDir);

	// 1. boot.conf
	{
		std::vector<std::string> Lines;
		bool bNetOff = false;
		bool bHaveIP = false;
		bool bHaveGateway = false;
		if (ReadFileLines (Paths.pBootConf, Lines))
		{
			for (const std::string &Raw : Lines)
			{
				std::string Line = Raw;
				const size_t nHash = Line.find ('#');
				if (nHash != std::string::npos)
				{
					Line.erase (nHash);
				}
				Line = TrimCopy (Line);
				const size_t nEq = Line.find ('=');
				if (nEq == std::string::npos)
				{
					continue;
				}
				const std::string Key = ToLowerCopy (TrimCopy (Line.substr (0, nEq)));
				const std::string Val = TrimCopy (Line.substr (nEq + 1));

				if (Key == "display")
				{
					unsigned nW = 0, nH = 0;
					std::string Low = ToLowerCopy (Val);
					if (std::sscanf (Low.c_str (), "%ux%u", &nW, &nH) == 2
					    && nW >= 320 && nH >= 200)
					{
						Cfg.nWidth = nW;
						Cfg.nHeight = nH;
					}
				}
				else if (Key == "boot_log")
				{
					const std::string Low = ToLowerCopy (Val);
					if (Low == "off")        Cfg.nBootLog = 0;
					else if (Low == "quiet") Cfg.nBootLog = 1;
					else if (Low == "auto")  Cfg.nBootLog = 2;
				}
				else if (Key == "cpu_max_mhz")
				{
					unsigned n = 0;
					if (std::sscanf (Val.c_str (), "%u", &n) == 1)
					{
						Cfg.nCPUMaxMHz = n;
					}
				}
				else if (Key == "net")
				{
					bNetOff = EqualsIgnoreCase (Val, "off");
				}
				else if (Key == "ip" && IsValidIPv4 (Val))
				{
					Cfg.IP = Val;
					bHaveIP = true;
				}
				else if (Key == "netmask" && IsValidIPv4 (Val))
				{
					Cfg.Netmask = Val;
				}
				else if (Key == "gateway" && IsValidIPv4 (Val))
				{
					Cfg.Gateway = Val;
					bHaveGateway = true;
				}
			}
		}
		if (bNetOff)      Cfg.nNetMode = NET_MODE_OFF;
		else if (bHaveIP)
		{
			Cfg.nNetMode = NET_MODE_STATIC;
			if (!bHaveGateway)
			{
				Cfg.Gateway.clear ();
			}
		}
		else              Cfg.nNetMode = NET_MODE_DHCP;
	}

	// 2. cmdline.txt (width=/height= take precedence over boot.conf, matching kernel.cpp)
	{
		std::vector<std::string> Lines;
		if (ReadFileLines (Paths.pCmdline, Lines) && !Lines.empty ())
		{
			const std::string &Line = Lines[0];
			size_t nPos = 0;
			unsigned nCmdW = 0, nCmdH = 0;
			while (nPos < Line.size ())
			{
				while (nPos < Line.size ()
				       && std::isspace (static_cast<unsigned char> (Line[nPos])))
				{
					nPos++;
				}
				size_t nEnd = nPos;
				while (nEnd < Line.size ()
				       && !std::isspace (static_cast<unsigned char> (Line[nEnd])))
				{
					nEnd++;
				}
				if (nEnd > nPos)
				{
					const std::string Tok = Line.substr (nPos, nEnd - nPos);
					const size_t nEq = Tok.find ('=');
					if (nEq != std::string::npos)
					{
						const std::string Key = Tok.substr (0, nEq);
						const std::string Val = Tok.substr (nEq + 1);
						if (Key == "width")
						{
							unsigned v = 0;
							if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v >= 320)
							{
								nCmdW = v;
							}
						}
						else if (Key == "height")
						{
							unsigned v = 0;
							if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v >= 200)
							{
								nCmdH = v;
							}
						}
						else if (Key == "keymap" && !Val.empty () && Val.size () <= 4)
						{
							Cfg.Keymap = ToLowerCopy (Val);
						}
						else if (Key == "loglevel")
						{
							unsigned v = 4;
							if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v <= 4)
							{
								Cfg.nCmdlineLogLevel = v;
							}
						}
						else if (Key == "socmaxtemp")
						{
							unsigned v = 0;
							if (std::sscanf (Val.c_str (), "%u", &v) == 1
							    && v >= 60 && v <= 78)
							{
								Cfg.nSocMaxTemp = v;
							}
						}
					}
				}
				nPos = nEnd;
			}
			if (nCmdW >= 320 && nCmdH >= 200)
			{
				Cfg.nWidth = nCmdW;
				Cfg.nHeight = nCmdH;
			}
		}
	}

	// 3. config.txt (only global section before first [pi*] header)
	{
		std::vector<std::string> Lines;
		Cfg.bDisableOverscan = false;
		if (ReadFileLines (Paths.pConfigTxt, Lines))
		{
			for (const std::string &Raw : Lines)
			{
				std::string Line = Raw;
				const size_t nHash = Line.find ('#');
				if (nHash != std::string::npos)
				{
					Line.erase (nHash);
				}
				Line = TrimCopy (Line);
				if (Line.empty ())
				{
					continue;
				}
				if (Line.front () == '[')
				{
					break;
				}
				const size_t nEq = Line.find ('=');
				if (nEq != std::string::npos)
				{
					const std::string Key = ToLowerCopy (TrimCopy (Line.substr (0, nEq)));
					const std::string Val = TrimCopy (Line.substr (nEq + 1));
					if (Key == "disable_overscan")
					{
						Cfg.bDisableOverscan = ParseBoolValue (Val, false);
					}
				}
			}
		}
	}

	// 4. dosbox.conf
	{
		std::vector<std::string> Lines;
		std::string Mpu401 = "none";
		std::string MidiConfig;
		if (ReadFileLines (Paths.pDosboxConf, Lines))
		{
			std::string Section;
			for (const std::string &Raw : Lines)
			{
				const std::string Trimmed = TrimCopy (Raw);
				if (Trimmed.empty () || Trimmed[0] == '#')
				{
					continue;
				}
				if (Trimmed.front () == '[' && Trimmed.back () == ']')
				{
					Section = ToLowerCopy (TrimCopy (Trimmed.substr (1, Trimmed.size () - 2)));
					continue;
				}
				if (Section == "autoexec")
				{
					if (Cfg.AutoexecLines.size () < MAX_AUTOEXEC_LINES)
					{
						Cfg.AutoexecLines.push_back (Trimmed);
					}
					if (IsCallAutoexecLine (Trimmed))
					{
						Cfg.bCallAutoexecBat = true;
					}
					continue;
				}

				std::string Line = Trimmed;
				const size_t nEq = Line.find ('=');
				if (nEq == std::string::npos)
				{
					continue;
				}
				const std::string Key = ToLowerCopy (TrimCopy (Line.substr (0, nEq)));
				const std::string Val = TrimCopy (Line.substr (nEq + 1));

				if (Section == "dosbox")
				{
					if (Key == "memsize")
					{
						unsigned v = 0;
						if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v >= 1 && v <= 64)
						{
							Cfg.nMemSizeMB = v > 63 ? 63 : v;
						}
					}
					else if (Key == "machine" && !Val.empty ())
					{
						Cfg.Machine = ToLowerCopy (Val);
					}
				}
				else if (Section == "cpu")
				{
					if (Key == "core" && !Val.empty ())
					{
						Cfg.CpuCore = ToLowerCopy (Val);
					}
					else if (Key == "cycles")
					{
						unsigned v = 0;
						const std::string Low = ToLowerCopy (Val);
						if (std::sscanf (Low.c_str (), "fixed %u", &v) == 1
						    || std::sscanf (Low.c_str (), "%u", &v) == 1)
						{
							if (v >= 1000 && v <= 100000)
							{
								Cfg.nCpuCycles = v;
								Cfg.CpuCyclesRaw.clear ();
							}
						}
						else if (!Val.empty ())
						{
							// Preserve non-numeric modes like "max" or "auto" verbatim.
							Cfg.CpuCyclesRaw = Val;
						}
					}
					else if (Key == "cycleup")
					{
						unsigned v = 0;
						if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v >= 100)
						{
							Cfg.nCycleStep = v;
						}
					}
				}
				else if (Section == "dos")
				{
					if (Key == "xms")      Cfg.bXms = ParseBoolValue (Val, true);
					else if (Key == "ems") Cfg.bEms = ParseBoolValue (Val, true);
					else if (Key == "umb") Cfg.bUmb = ParseBoolValue (Val, true);
				}
				else if (Section == "joystick")
				{
					if (Key == "joysticktype" && !Val.empty ())
					{
						Cfg.Joystick = ToLowerCopy (Val);
					}
				}
				else if (Section == "sblaster")
				{
					if (Key == "sbtype" && !Val.empty ())
					{
						Cfg.SbType = ToLowerCopy (Val);
					}
					else if (Key == "sbbase")
					{
						unsigned v = 0;
						if (std::sscanf (Val.c_str (), "%x", &v) == 1 && v >= 0x200 && v <= 0x3FF)
						{
							Cfg.nSbBase = v;
						}
					}
					else if (Key == "irq")
					{
						unsigned v = 0;
						if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v <= 15)
						{
							Cfg.nSbIrq = v;
						}
					}
					else if (Key == "dma")
					{
						unsigned v = 0;
						if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v <= 7)
						{
							Cfg.nSbDma = v;
						}
					}
					else if (Key == "hdma")
					{
						unsigned v = 0;
						if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v <= 7)
						{
							Cfg.nSbHdma = v;
						}
					}
				}
				else if (Section == "speaker")
				{
					if (Key == "pcspeaker")
					{
						Cfg.bPcSpeaker = ParseBoolValue (Val, true);
					}
					else if (Key == "tandy" && !Val.empty ())
					{
						Cfg.TandySound = ToLowerCopy (Val);
					}
				}
				else if (Section == "gus")
				{
					if (Key == "gus")
					{
						Cfg.bGus = ParseBoolValue (Val, false);
					}
					else if (Key == "gusbase")
					{
						unsigned v = 0;
						if (std::sscanf (Val.c_str (), "%x", &v) == 1 && v >= 0x200 && v <= 0x3FF)
						{
							Cfg.nGusBase = v;
						}
					}
					else if (Key == "gusirq")
					{
						unsigned v = 0;
						if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v <= 15)
						{
							Cfg.nGusIrq = v;
						}
					}
					else if (Key == "gusdma")
					{
						unsigned v = 0;
						if (std::sscanf (Val.c_str (), "%u", &v) == 1 && v <= 7)
						{
							Cfg.nGusDma = v;
						}
					}
				}
				else if (Section == "midi")
				{
					if (Key == "mpu401")
					{
						Mpu401 = ToLowerCopy (Val);
					}
					else if (Key == "midiconfig")
					{
						MidiConfig = Val;
					}
				}
				else if (Section == "ipx")
				{
					if (Key == "ipx")
					{
						Cfg.bIpx = ParseBoolValue (Val, true);
					}
				}
			}
		}

		if (Mpu401 != "none" && !MidiConfig.empty ())
		{
			// Keep the USB setting canonical, or match the SoundFont list by basename.
			const size_t nSlash = MidiConfig.find_last_of ("/\\");
			Cfg.SoundFont = ToLowerCopy (MidiConfig) == "usb" ? "usb"
					: (nSlash != std::string::npos)
					? MidiConfig.substr (nSlash + 1)
					: MidiConfig;
		}
		else
		{
			Cfg.SoundFont.clear ();
		}
	}

	// 5. wpa_supplicant.conf (active or .disabled backup)
	if (FileExists (Paths.pWpaConf))
	{
		Cfg.bWifi = true;
		ParseWpaFile (Paths.pWpaConf, Cfg.WifiCountry, Cfg.WifiSsid, Cfg.WifiPsk);
	}
	else
	{
		Cfg.bWifi = false;
		if (FileExists (Paths.pWpaDisabled))
		{
			ParseWpaFile (Paths.pWpaDisabled, Cfg.WifiCountry, Cfg.WifiSsid, Cfg.WifiPsk);
		}
	}
}

// ---------------------------------------------------------------------------
// Diff computation (only rewrite files whose keys actually changed)
// ---------------------------------------------------------------------------

inline TDiff ComputeDiff (const TConfig &A, const TConfig &B)
{
	TDiff D {};

	D.bBootConf = (A.nWidth != B.nWidth || A.nHeight != B.nHeight
		       || A.nBootLog != B.nBootLog
		       || A.nCPUMaxMHz != B.nCPUMaxMHz
		       || A.nNetMode != B.nNetMode
		       || (B.nNetMode == NET_MODE_STATIC
			   && (A.IP != B.IP || A.Netmask != B.Netmask || A.Gateway != B.Gateway)));

	// Keep cmdline.txt's Circle loglevel in sync with boot_log:
	//   - boot_log = off        -> loglevel=0 (silent Circle boot; panics still show)
	//   - boot_log = quiet|auto -> promote loglevel < 3 to loglevel=4 so Circle
	//     and BM-DOS LogNotice lines reach screen and SD:/dosbox.log.
	const bool bNeedLogLevelSync =
		(B.nBootLog == 0 && B.nCmdlineLogLevel != 0)
		|| (B.nBootLog != 0 && B.nCmdlineLogLevel < 3);

	D.bCmdline = (A.nWidth != B.nWidth || A.nHeight != B.nHeight
		      || !EqualsIgnoreCase (A.Keymap, B.Keymap)
		      || A.nSocMaxTemp != B.nSocMaxTemp
		      || bNeedLogLevelSync);

	D.bConfigTxt = (A.bDisableOverscan != B.bDisableOverscan);

	D.bAutoexec = (A.bCallAutoexecBat != B.bCallAutoexecBat
		       || A.AutoexecLines != B.AutoexecLines);

	D.bDosboxConf = (D.bAutoexec
			 || A.CpuCore != B.CpuCore
			 || A.nCpuCycles != B.nCpuCycles
			 || A.CpuCyclesRaw != B.CpuCyclesRaw
			 || A.nCycleStep != B.nCycleStep
			 || A.nMemSizeMB != B.nMemSizeMB
			 || A.bXms != B.bXms || A.bEms != B.bEms || A.bUmb != B.bUmb
			 || A.Machine != B.Machine
			 || A.Joystick != B.Joystick
			 || A.SbType != B.SbType
			 || A.bPcSpeaker != B.bPcSpeaker
			 || A.bGus != B.bGus
			 || A.TandySound != B.TandySound
			 || A.SoundFont != B.SoundFont
			 || A.bIpx != B.bIpx);

	D.bWpa = (A.bWifi != B.bWifi
		  || (B.bWifi && (A.WifiCountry != B.WifiCountry
				  || A.WifiSsid != B.WifiSsid
				  || A.WifiPsk != B.WifiPsk)));

	return D;
}

// ---------------------------------------------------------------------------
// Non-destructive writers
// ---------------------------------------------------------------------------

inline bool SaveConfigTxt (const char *pPath, bool bDisableOverscan)
{
	std::vector<std::string> Lines;
	ReadFileLines (pPath, Lines);

	const std::string NewLine = bDisableOverscan ? "disable_overscan=1" : "disable_overscan=0";
	bool bUpdated = false;
	size_t nFirstSection = Lines.size ();

	for (size_t i = 0; i < Lines.size (); i++)
	{
		std::string Active = Lines[i];
		const size_t nHash = Active.find ('#');
		if (nHash != std::string::npos)
		{
			Active.erase (nHash);
		}
		Active = TrimCopy (Active);
		if (Active.empty ())
		{
			continue;
		}
		if (Active.front () == '[')
		{
			nFirstSection = i;
			break;
		}
		const size_t nEq = Active.find ('=');
		if (nEq != std::string::npos)
		{
			const std::string Key = ToLowerCopy (TrimCopy (Active.substr (0, nEq)));
			if (Key == "disable_overscan")
			{
				Lines[i] = NewLine;
				bUpdated = true;
				break;
			}
		}
	}

	if (!bUpdated)
	{
		Lines.insert (Lines.begin () + static_cast<ptrdiff_t> (nFirstSection), NewLine);
	}

	return WriteFileLines (pPath, Lines);
}

inline bool SaveCmdlineTxt (const char *pPath, unsigned nWidth, unsigned nHeight,
			    const std::string &Keymap, unsigned nSocMaxTemp,
			    unsigned nBootLog = 0)
{
	std::vector<std::string> Lines;
	ReadFileLines (pPath, Lines);

	std::vector<std::string> Tokens;
	if (!Lines.empty ())
	{
		const std::string &Line = Lines[0];
		size_t nPos = 0;
		while (nPos < Line.size ())
		{
			while (nPos < Line.size ()
			       && std::isspace (static_cast<unsigned char> (Line[nPos])))
			{
				nPos++;
			}
			size_t nEnd = nPos;
			while (nEnd < Line.size ()
			       && !std::isspace (static_cast<unsigned char> (Line[nEnd])))
			{
				nEnd++;
			}
			if (nEnd > nPos)
			{
				Tokens.push_back (Line.substr (nPos, nEnd - nPos));
			}
			nPos = nEnd;
		}
	}

	char BufW[32], BufH[32], BufT[32];
	std::snprintf (BufW, sizeof BufW, "width=%u", nWidth);
	std::snprintf (BufH, sizeof BufH, "height=%u", nHeight);
	std::snprintf (BufT, sizeof BufT, "socmaxtemp=%u", nSocMaxTemp);
	const std::string TokKm = "keymap=" + ToLowerCopy (Keymap);

	auto SetToken = [&] (const char *pPrefix, const std::string &NewTok) {
		const size_t nLen = std::strlen (pPrefix);
		for (std::string &Tok : Tokens)
		{
			if (Tok.size () >= nLen && Tok.compare (0, nLen, pPrefix) == 0)
			{
				Tok = NewTok;
				return;
			}
		}
		Tokens.push_back (NewTok);
	};

	// Synchronise Circle's cmdline.txt loglevel with boot_log:
	//   - boot_log = off (0): set loglevel=0 so Circle does not print boot lines
	//     to tty1 before BM-DOS draws the welcome box (LogPanic still prints).
	//   - boot_log = quiet|auto (1|2): ensure loglevel >= 3 by promoting < 3 (or
	//     missing) to loglevel=4 so SD:/dosbox.log receives all Notice/Debug lines.
	if (nBootLog == 0)
	{
		SetToken ("loglevel=", "loglevel=0");
	}
	else
	{
		bool bFoundLL = false;
		for (std::string &Tok : Tokens)
		{
			if (Tok.size () >= 9 && Tok.compare (0, 9, "loglevel=") == 0)
			{
				bFoundLL = true;
				unsigned nCurLL = 4;
				if (std::sscanf (Tok.c_str () + 9, "%u", &nCurLL) == 1 && nCurLL < 3)
				{
					Tok = "loglevel=4";
				}
				break;
			}
		}
		if (!bFoundLL)
		{
			Tokens.push_back ("loglevel=4");
		}
	}

	SetToken ("keymap=", TokKm);
	SetToken ("width=", BufW);
	SetToken ("height=", BufH);
	SetToken ("socmaxtemp=", BufT);

	std::string Out;
	for (size_t i = 0; i < Tokens.size (); i++)
	{
		if (i > 0)
		{
			Out += ' ';
		}
		Out += Tokens[i];
	}

	std::vector<std::string> SingleLine;
	SingleLine.push_back (Out);
	return WriteFileLines (pPath, SingleLine);
}

inline bool SaveBootConf (const char *pPath, const TConfig &Cfg)
{
	std::vector<std::string> Lines;
	ReadFileLines (pPath, Lines);

	char BufDisp[32], BufCpu[32];
	std::snprintf (BufDisp, sizeof BufDisp, "%ux%u", Cfg.nWidth, Cfg.nHeight);
	std::snprintf (BufCpu, sizeof BufCpu, "%u", Cfg.nCPUMaxMHz);
	const char *pBootLog = (Cfg.nBootLog < BOOT_LOG_COUNT) ? BOOT_LOGS[Cfg.nBootLog] : "off";
	const char *pNet = (Cfg.nNetMode == NET_MODE_OFF) ? "off" : "dhcp";

	bool bDoneDisp = false, bDoneLog = false, bDoneCpu = false, bDoneNet = false;
	bool bDoneIP = false, bDoneMask = false, bDoneGw = false;

	for (std::string &Raw : Lines)
	{
		std::string Active = Raw;
		const size_t nHash = Active.find ('#');
		if (nHash != std::string::npos)
		{
			Active.erase (nHash);
		}
		Active = TrimCopy (Active);
		const size_t nEq = Active.find ('=');
		if (nEq == std::string::npos)
		{
			continue;
		}
		const std::string Key = ToLowerCopy (TrimCopy (Active.substr (0, nEq)));
		if (Key == "display")
		{
			Raw = std::string ("display = ") + BufDisp;
			bDoneDisp = true;
		}
		else if (Key == "boot_log")
		{
			Raw = std::string ("boot_log = ") + pBootLog;
			bDoneLog = true;
		}
		else if (Key == "cpu_max_mhz")
		{
			Raw = std::string ("cpu_max_mhz = ") + BufCpu;
			bDoneCpu = true;
		}
		else if (Key == "net")
		{
			Raw = std::string ("net = ") + pNet;
			bDoneNet = true;
		}
		else if (Key == "ip")
		{
			if (Cfg.nNetMode == NET_MODE_STATIC)
			{
				Raw = "ip = " + Cfg.IP;
				bDoneIP = true;
			}
			else
			{
				Raw = "# " + TrimCopy (Raw);
			}
		}
		else if (Key == "netmask")
		{
			if (Cfg.nNetMode == NET_MODE_STATIC)
			{
				Raw = "netmask = " + Cfg.Netmask;
				bDoneMask = true;
			}
			else
			{
				Raw = "# " + TrimCopy (Raw);
			}
		}
		else if (Key == "gateway")
		{
			if (Cfg.nNetMode == NET_MODE_STATIC && !Cfg.Gateway.empty ())
			{
				Raw = "gateway = " + Cfg.Gateway;
				bDoneGw = true;
			}
			else
			{
				Raw = "# " + TrimCopy (Raw);
			}
		}
	}

	if (!bDoneDisp) Lines.push_back (std::string ("display = ") + BufDisp);
	if (!bDoneLog)  Lines.push_back (std::string ("boot_log = ") + pBootLog);
	if (!bDoneNet)  Lines.push_back (std::string ("net = ") + pNet);
	if (Cfg.nNetMode == NET_MODE_STATIC)
	{
		if (!bDoneIP)   Lines.push_back ("ip = " + Cfg.IP);
		if (!bDoneMask) Lines.push_back ("netmask = " + Cfg.Netmask);
		if (!bDoneGw && !Cfg.Gateway.empty ())
		{
			Lines.push_back ("gateway = " + Cfg.Gateway);
		}
	}
	if (!bDoneCpu)  Lines.push_back (std::string ("cpu_max_mhz = ") + BufCpu);

	return WriteFileLines (pPath, Lines);
}

inline bool SaveDosboxConf (const char *pPath, const TConfig &Cfg, bool bRewriteAutoexec)
{
	std::vector<std::string> Lines;
	ReadFileLines (pPath, Lines);

	struct TIniKV
	{
		const char *pSection;
		const char *pKey;
		std::string Value;
		bool bCommentOut;
		bool bWritten;
	};

	char BufMem[16], BufCyc[32], BufStep[16];
	std::snprintf (BufMem, sizeof BufMem, "%u", Cfg.nMemSizeMB);
	std::snprintf (BufCyc, sizeof BufCyc, "fixed %u", Cfg.nCpuCycles);
	std::snprintf (BufStep, sizeof BufStep, "%u", Cfg.nCycleStep);

	const std::string CyclesVal = Cfg.CpuCyclesRaw.empty ()
				    ? std::string (BufCyc)
				    : Cfg.CpuCyclesRaw;
	const bool bHaveMidi = !Cfg.SoundFont.empty ();

	std::vector<TIniKV> Entries = {
		{ "dosbox",   "memsize",      BufMem,                             false, false },
		{ "dosbox",   "machine",      Cfg.Machine,                        false, false },
		{ "cpu",      "core",         Cfg.CpuCore,                        false, false },
		{ "cpu",      "cycles",       CyclesVal,                          false, false },
		{ "cpu",      "cycleup",      BufStep,                            false, false },
		{ "cpu",      "cycledown",    BufStep,                            false, false },
		{ "dos",      "xms",          Cfg.bXms ? "true" : "false",        false, false },
		{ "dos",      "ems",          Cfg.bEms ? "true" : "false",        false, false },
		{ "dos",      "umb",          Cfg.bUmb ? "true" : "false",        false, false },
		{ "sblaster", "sbtype",       Cfg.SbType,                         false, false },
		{ "gus",      "gus",          Cfg.bGus ? "true" : "false",        false, false },
		{ "speaker",  "pcspeaker",    Cfg.bPcSpeaker ? "true" : "false",  false, false },
		{ "speaker",  "tandy",        Cfg.TandySound,                     false, false },
		{ "midi",     "mpu401",       bHaveMidi ? "intelligent" : "none", false, false },
		{ "midi",     "midiconfig",   Cfg.SoundFont,                      !bHaveMidi, false },
		{ "joystick", "joysticktype", Cfg.Joystick,                       false, false },
		{ "ipx",      "ipx",          Cfg.bIpx ? "true" : "false",        false, false },
	};

	// First pass: update keys in place inside existing sections, and remember
	// the last line index of every section we saw.
	struct TSecPos { std::string Name; size_t nEndIdx; };
	std::vector<TSecPos> SecPositions;

	auto TouchSectionEnd = [&] (const std::string &Sec, size_t nIdx) {
		for (TSecPos &SP : SecPositions)
		{
			if (SP.Name == Sec)
			{
				SP.nEndIdx = nIdx;
				return;
			}
		}
		SecPositions.push_back (TSecPos { Sec, nIdx });
	};

	std::string CurSec;
	size_t nAutoexecHeader = Lines.size ();

	for (size_t i = 0; i < Lines.size (); i++)
	{
		const std::string Trimmed = TrimCopy (Lines[i]);
		if (Trimmed.size () >= 2 && Trimmed.front () == '[' && Trimmed.back () == ']')
		{
			CurSec = ToLowerCopy (TrimCopy (Trimmed.substr (1, Trimmed.size () - 2)));
			TouchSectionEnd (CurSec, i);
			if (CurSec == "autoexec")
			{
				nAutoexecHeader = i;
			}
			continue;
		}

		if (!CurSec.empty () && !Trimmed.empty ())
		{
			TouchSectionEnd (CurSec, i);
		}

		if (CurSec.empty () || CurSec == "autoexec" || Trimmed.empty () || Trimmed[0] == '#')
		{
			continue;
		}

		const size_t nEq = Trimmed.find ('=');
		if (nEq == std::string::npos)
		{
			continue;
		}
		const std::string Key = ToLowerCopy (TrimCopy (Trimmed.substr (0, nEq)));
		for (TIniKV &E : Entries)
		{
			if (CurSec == E.pSection && Key == E.pKey)
			{
				if (E.bCommentOut)
				{
					Lines[i] = "# " + Trimmed;
				}
				else
				{
					Lines[i] = std::string (E.pKey) + "=" + E.Value;
				}
				E.bWritten = true;
				break;
			}
		}
	}

	// Second pass: rebuild output, inserting missing keys at the end of their
	// existing section and creating any missing sections right before [autoexec].
	std::vector<std::string> Out;
	Out.reserve (Lines.size () + 32);

	std::string ScanSec;
	bool bInsertedMissingSections = false;

	auto AppendMissingSections = [&] () {
		if (bInsertedMissingSections)
		{
			return;
		}
		bInsertedMissingSections = true;

		for (size_t i = 0; i < Entries.size (); i++)
		{
			if (Entries[i].bWritten || Entries[i].bCommentOut)
			{
				continue;
			}
			const std::string WantSec = Entries[i].pSection;
			bool bSecExists = false;
			for (const TSecPos &SP : SecPositions)
			{
				if (SP.Name == WantSec)
				{
					bSecExists = true;
					break;
				}
			}
			if (bSecExists)
			{
				continue;
			}
			if (!Out.empty () && !Out.back ().empty ())
			{
				Out.push_back ("");
			}
			Out.push_back ("[" + WantSec + "]");
			for (size_t j = i; j < Entries.size (); j++)
			{
				if (!Entries[j].bWritten && !Entries[j].bCommentOut
				    && WantSec == Entries[j].pSection)
				{
					Out.push_back (std::string (Entries[j].pKey) + "=" + Entries[j].Value);
					Entries[j].bWritten = true;
				}
			}
			Out.push_back ("");
		}
	};

	auto FlushSectionMissingKeys = [&] (const std::string &Sec) {
		if (Sec.empty () || Sec == "autoexec")
		{
			return;
		}
		for (TIniKV &E : Entries)
		{
			if (!E.bWritten && !E.bCommentOut && Sec == E.pSection)
			{
				Out.push_back (std::string (E.pKey) + "=" + E.Value);
				E.bWritten = true;
			}
		}
	};

	for (size_t i = 0; i < Lines.size (); i++)
	{
		if (i == nAutoexecHeader)
		{
			FlushSectionMissingKeys (ScanSec);
			AppendMissingSections ();

			if (!bRewriteAutoexec)
			{
				for (size_t k = i; k < Lines.size (); k++)
				{
					Out.push_back (Lines[k]);
				}
				break;
			}

			// Keep the [autoexec] header and any leading comment lines.
			Out.push_back (Lines[i]);
			size_t k = i + 1;
			while (k < Lines.size ())
			{
				const std::string T = TrimCopy (Lines[k]);
				if (T.empty () || T[0] == '#')
				{
					Out.push_back (Lines[k]);
					k++;
				}
				else
				{
					break;
				}
			}
			for (const std::string &Cmd : Cfg.AutoexecLines)
			{
				const std::string T = TrimCopy (Cmd);
				if (!T.empty ())
				{
					Out.push_back (T);
				}
			}
			break;
		}

		const std::string Trimmed = TrimCopy (Lines[i]);
		if (Trimmed.size () >= 2 && Trimmed.front () == '[' && Trimmed.back () == ']')
		{
			FlushSectionMissingKeys (ScanSec);
			ScanSec = ToLowerCopy (TrimCopy (Trimmed.substr (1, Trimmed.size () - 2)));
		}
		Out.push_back (Lines[i]);
	}

	if (nAutoexecHeader == Lines.size ())
	{
		FlushSectionMissingKeys (ScanSec);
		AppendMissingSections ();
		if (bRewriteAutoexec && !Cfg.AutoexecLines.empty ())
		{
			if (!Out.empty () && !Out.back ().empty ())
			{
				Out.push_back ("");
			}
			Out.push_back ("[autoexec]");
			for (const std::string &Cmd : Cfg.AutoexecLines)
			{
				const std::string T = TrimCopy (Cmd);
				if (!T.empty ())
				{
					Out.push_back (T);
				}
			}
		}
	}

	return WriteFileLines (pPath, Out);
}

inline bool SaveWpaSupplicant (const char *pWpaPath, const char *pDisabledPath,
			       bool bWifi, const std::string &Country,
			       const std::string &Ssid, const std::string &Psk)
{
	if (!bWifi)
	{
		if (FileExists (pWpaPath))
		{
			// FatFs f_rename returns FR_EXIST if destination already exists.
			std::remove (pDisabledPath);
			if (std::rename (pWpaPath, pDisabledPath) != 0)
			{
				return std::remove (pWpaPath) == 0;
			}
		}
		return true;
	}

	const std::string CC = IsValidCountry (Country) ? ToUpperCopy (Country) : "ES";
	std::vector<std::string> Lines;
	Lines.push_back ("# wpa_supplicant.conf - generated by BM-DOS Setup");
	Lines.push_back ("country=" + CC);
	Lines.push_back ("network={");
	Lines.push_back ("    ssid=\"" + EscapeWpaValue (Ssid) + "\"");
	if (Psk.empty ())
	{
		Lines.push_back ("    key_mgmt=NONE");
	}
	else
	{
		Lines.push_back ("    psk=\"" + EscapeWpaValue (Psk) + "\"");
	}
	Lines.push_back ("}");

	if (!WriteFileLines (pWpaPath, Lines))
	{
		return false;
	}
	std::remove (pDisabledPath);
	return true;
}

inline bool SaveModified (const TPaths &Paths, const TConfig &Orig,
			  const TConfig &Cur, std::string &SavedSummary)
{
	const TDiff D = ComputeDiff (Orig, Cur);
	SavedSummary.clear ();
	bool bAllOk = true;

	auto Note = [&] (const char *pName, bool bOk) {
		if (!bOk)
		{
			bAllOk = false;
			return;
		}
		if (!SavedSummary.empty ())
		{
			SavedSummary += ", ";
		}
		SavedSummary += pName;
	};

	if (D.bConfigTxt)
	{
		Note ("config.txt", SaveConfigTxt (Paths.pConfigTxt, Cur.bDisableOverscan));
	}
	if (D.bCmdline)
	{
		Note ("cmdline.txt", SaveCmdlineTxt (Paths.pCmdline, Cur.nWidth, Cur.nHeight,
						     Cur.Keymap, Cur.nSocMaxTemp, Cur.nBootLog));
	}
	if (D.bBootConf)
	{
		Note ("boot.conf", SaveBootConf (Paths.pBootConf, Cur));
	}
	if (D.bDosboxConf)
	{
		Note ("dosbox.conf", SaveDosboxConf (Paths.pDosboxConf, Cur, D.bAutoexec));
	}
	if (D.bWpa)
	{
		Note ("wpa_supplicant.conf",
		      SaveWpaSupplicant (Paths.pWpaConf, Paths.pWpaDisabled,
					 Cur.bWifi, Cur.WifiCountry, Cur.WifiSsid, Cur.WifiPsk));
	}

	return bAllOk;
}

// ---------------------------------------------------------------------------
// Optimized defaults per Raspberry Pi board (keeps user Network / Keymap / Autoexec)
// ---------------------------------------------------------------------------

inline void ApplyOptimizedDefaults (TConfig &Cfg, const char *pBoardName)
{
	const std::string Board = pBoardName != nullptr ? ToLowerCopy (pBoardName) : "";

	if (Board.find ("pi 3") != std::string::npos
	    || Board.find ("zero 2") != std::string::npos
	    || Board.find ("pi 2") != std::string::npos)
	{
		Cfg.nWidth = 640;
		Cfg.nHeight = 480;
		Cfg.nCpuCycles = 16000;
	}
	else if (Board.find ("pi 5") != std::string::npos
		 || Board.find ("cm5") != std::string::npos)
	{
		// Pi 5 / Pi 500 / CM5 / CM5L
		Cfg.nWidth = 1280;
		Cfg.nHeight = 720;
		Cfg.nCpuCycles = 40000;
	}
	else
	{
		// Pi 4B / Pi 400 / CM4
		Cfg.nWidth = 1280;
		Cfg.nHeight = 720;
		Cfg.nCpuCycles = 24000;
	}

	Cfg.bDisableOverscan = true;
	Cfg.nBootLog = 0;		// off
	Cfg.nCPUMaxMHz = 0;		// Auto
	Cfg.nSocMaxTemp = 75;

	Cfg.CpuCore = "dynamic";
	Cfg.CpuCyclesRaw.clear ();
	Cfg.nCycleStep = 2000;
	Cfg.nMemSizeMB = 16;
	Cfg.bXms = true;
	Cfg.bEms = true;
	Cfg.bUmb = true;

	Cfg.Machine = "svga_s3";
	Cfg.Joystick = "auto";
	Cfg.SbType = "sb16";
	Cfg.bPcSpeaker = true;
	Cfg.bGus = false;
	Cfg.TandySound = "auto";
	Cfg.SoundFont.clear ();
	Cfg.bIpx = true;
}

// ---------------------------------------------------------------------------
// USB HID / RETROK -> printable ASCII mapper for text fields (SSID/PSK/IP/Autoexec)
// ---------------------------------------------------------------------------
// Matches libretro.h RETROK_* numeric values (ASCII for printable keys,
// 256..270 for keypad, 323 for RETROK_OEM_102).

inline char MapRetroKeyToChar (unsigned nRetroKey, bool bShift, bool bAltGr,
			       bool bCapsLock, const std::string &Keymap)
{
	// Letters a..z
	if (nRetroKey >= 'a' && nRetroKey <= 'z')
	{
		const bool bUpper = bShift ^ bCapsLock;
		return static_cast<char> (bUpper ? (nRetroKey - 'a' + 'A') : nRetroKey);
	}

	// Space
	if (nRetroKey == ' ')
	{
		return ' ';
	}

	// Numeric keypad (always available for IPs, cycles, paths)
	if (nRetroKey >= 256 && nRetroKey <= 265)
	{
		return static_cast<char> ('0' + (nRetroKey - 256));
	}
	switch (nRetroKey)
	{
	case 266: return '.';	// RETROK_KP_PERIOD
	case 267: return '/';	// RETROK_KP_DIVIDE
	case 268: return '*';	// RETROK_KP_MULTIPLY
	case 269: return '-';	// RETROK_KP_MINUS
	case 270: return '+';	// RETROK_KP_PLUS
	default: break;
	}

	const bool bIsES = EqualsIgnoreCase (Keymap, "es");

	if (bIsES)
	{
		if (bAltGr)
		{
			switch (nRetroKey)
			{
			case '`': return '\\';	// AltGr + º
			case '1': return '|';
			case '2': return '@';
			case '3': return '#';
			case '4': return '~';
			case '[': return '[';	// AltGr + `
			case ']': return ']';	// AltGr + +
			case '\'': return '{';	// AltGr + ´
			case '\\': return '}';	// AltGr + ç
			default:  return '\0';
			}
		}

		if (nRetroKey >= '0' && nRetroKey <= '9')
		{
			if (!bShift)
			{
				return static_cast<char> (nRetroKey);
			}
			static const char ShiftedES[10] = {
				'=', '!', '"', '\0', '$', '%', '&', '/', '(', ')'
			};
			return ShiftedES[nRetroKey - '0'];
		}

		switch (nRetroKey)
		{
		case '-':  return bShift ? '?' : '\'';
		case '=':  return bShift ? '\0' : '\0';
		case '[':  return bShift ? '^' : '`';
		case ']':  return bShift ? '*' : '+';
		case ';':  return '\0';			// Ñ (non-ASCII)
		case '\'': return '\0';
		case '`':  return bShift ? '\\' : '\\';	// easy fallback for '\' in DOS paths
		case '\\': return '\0';
		case ',':  return bShift ? ';' : ',';
		case '.':  return bShift ? ':' : '.';
		case '/':  return bShift ? '_' : '-';
		case 323:  return bShift ? '>' : '<';	// RETROK_OEM_102
		default:   return '\0';
		}
	}

	// Default: US ANSI layout
	if (nRetroKey >= '0' && nRetroKey <= '9')
	{
		if (!bShift)
		{
			return static_cast<char> (nRetroKey);
		}
		static const char ShiftedUS[10] = {
			')', '!', '@', '#', '$', '%', '^', '&', '*', '('
		};
		return ShiftedUS[nRetroKey - '0'];
	}

	switch (nRetroKey)
	{
	case '-':  return bShift ? '_' : '-';
	case '=':  return bShift ? '+' : '=';
	case '[':  return bShift ? '{' : '[';
	case ']':  return bShift ? '}' : ']';
	case '\\': return bShift ? '|' : '\\';
	case ';':  return bShift ? ':' : ';';
	case '\'': return bShift ? '"' : '\'';
	case '`':  return bShift ? '~' : '`';
	case ',':  return bShift ? '<' : ',';
	case '.':  return bShift ? '>' : '.';
	case '/':  return bShift ? '?' : '/';
	case 323:  return bShift ? '|' : '\\';	// RETROK_OEM_102
	default:   return '\0';
	}
}

} // namespace bare_setup

#endif
