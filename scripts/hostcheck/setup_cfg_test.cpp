// setup_cfg_test.cpp - host tests for src/platform/bare_setup_cfg.h
//
// Exercises parsing, diffing, non-destructive saving (boot.conf, cmdline.txt,
// config.txt, dosbox.conf, wpa_supplicant.conf), SoundFont/firmware scanning,
// per-board optimized defaults and ES/US key-to-ASCII mapping in a temporary
// directory seeded from the real sd/ templates.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <vector>

#include "bare_setup_cfg.h"

static unsigned s_nFailures = 0;

static void Expect (bool bCond, const char *pWhat)
{
	if (!bCond)
	{
		std::printf ("  FALLO  %s\n", pWhat);
		s_nFailures++;
	}
	else
	{
		std::printf ("  ok     %s\n", pWhat);
	}
}

static bool CopyFile (const char *pSrc, const char *pDst)
{
	std::vector<std::string> Lines;
	if (!bare_setup::ReadFileLines (pSrc, Lines))
	{
		return false;
	}
	return bare_setup::WriteFileLines (pDst, Lines);
}

static bool FileContains (const char *pPath, const char *pNeedle)
{
	std::vector<std::string> Lines;
	if (!bare_setup::ReadFileLines (pPath, Lines))
	{
		return false;
	}
	for (const std::string &L : Lines)
	{
		if (L.find (pNeedle) != std::string::npos)
		{
			return true;
		}
	}
	return false;
}

int main (int argc, char **argv)
{
	const std::string SdDir = (argc >= 2) ? argv[1] : "sd";
	const std::string Tmp = "build/setup_test_sd";

	mkdir ("build", 0755);
	mkdir (Tmp.c_str (), 0755);
	mkdir ((Tmp + "/dosbox").c_str (), 0755);
	mkdir ((Tmp + "/dosbox/system").c_str (), 0755);
	mkdir ((Tmp + "/dosbox/system/soundfonts").c_str (), 0755);
	mkdir ((Tmp + "/firmware").c_str (), 0755);

	const std::string BootPath    = Tmp + "/boot.conf";
	const std::string CmdlinePath = Tmp + "/cmdline.txt";
	const std::string ConfigPath  = Tmp + "/config.txt";
	const std::string DosboxPath  = Tmp + "/dosbox/dosbox.conf";
	const std::string WpaPath     = Tmp + "/wpa_supplicant.conf";
	const std::string WpaDisPath  = Tmp + "/wpa_supplicant.conf.disabled";
	const std::string SfDir       = Tmp + "/dosbox/system/soundfonts";
	const std::string FwDir       = Tmp + "/firmware";

	std::remove (WpaPath.c_str ());
	std::remove (WpaDisPath.c_str ());

	Expect (CopyFile ((SdDir + "/boot.conf").c_str (), BootPath.c_str ()),
		"copy real sd/boot.conf");
	Expect (CopyFile ((SdDir + "/cmdline.txt").c_str (), CmdlinePath.c_str ()),
		"copy real sd/cmdline.txt");
	Expect (CopyFile ((SdDir + "/config.txt").c_str (), ConfigPath.c_str ()),
		"copy real sd/config.txt");
	Expect (CopyFile ((SdDir + "/dosbox.conf").c_str (), DosboxPath.c_str ()),
		"copy real sd/dosbox.conf");

	// Seed two SoundFonts and a WLAN firmware blob
	{
		std::vector<std::string> Dummy = { "x" };
		bare_setup::WriteFileLines ((SfDir + "/Roland.SF2").c_str (), Dummy);
		bare_setup::WriteFileLines ((SfDir + "/GeneralUser-GS.sf2").c_str (), Dummy);
		bare_setup::WriteFileLines ((SfDir + "/readme.txt").c_str (), Dummy);
		bare_setup::WriteFileLines ((FwDir + "/brcmfmac43455-sdio.bin").c_str (), Dummy);
	}

	const bare_setup::TPaths Paths {
		BootPath.c_str (),
		CmdlinePath.c_str (),
		ConfigPath.c_str (),
		DosboxPath.c_str (),
		WpaPath.c_str (),
		WpaDisPath.c_str (),
		SfDir.c_str (),
		FwDir.c_str (),
	};

	// 1. Load real templates
	std::printf ("carga desde plantillas sd/\n");
	bare_setup::TConfig Orig;
	std::vector<std::string> SoundFonts;
	bool bHasWifiFw = false;
	bare_setup::LoadAll (Paths, Orig, SoundFonts, bHasWifiFw);

	Expect (Orig.nWidth == 1280 && Orig.nHeight == 720, "resolution 1280x720");
	Expect (Orig.bDisableOverscan == true, "disable_overscan=1");
	Expect (Orig.nBootLog == 0, "boot_log=off");
	Expect (Orig.Keymap == "es", "keymap=es");
	Expect (Orig.nCPUMaxMHz == 0, "cpu_max_mhz=0");
	Expect (Orig.nSocMaxTemp == 75, "socmaxtemp=75");
	Expect (Orig.CpuCore == "dynamic", "core=dynamic");
	Expect (Orig.nCpuCycles == 24000, "cycles=fixed 24000");
	Expect (Orig.nCycleStep == 2000, "cycleup=2000");
	Expect (Orig.nMemSizeMB == 16, "memsize=16");
	Expect (Orig.Machine == "svga_s3", "machine=svga_s3");
	Expect (Orig.Joystick == "auto", "joysticktype=auto");
	Expect (Orig.SbType == "sb16", "sbtype=sb16");
	Expect (Orig.nSbBase == 0x220 && Orig.nSbIrq == 7 && Orig.nSbDma == 1 && Orig.nSbHdma == 5,
		"SB resources A220 I7 D1 H5 loaded from sd/dosbox.conf");
	Expect (Orig.bPcSpeaker == true, "pcspeaker=true");
	Expect (Orig.bGus == false, "gus=false");
	Expect (Orig.nGusBase == 0x240 && Orig.nGusIrq == 5 && Orig.nGusDma == 3,
		"GUS default resources A240 I5 D3");
	Expect (Orig.SoundFont.empty (), "MIDI disabled by default");
	Expect (Orig.nNetMode == bare_setup::NET_MODE_DHCP, "net=dhcp");
	Expect (Orig.bWifi == false, "Ethernet by default");
	Expect (Orig.bIpx == true, "ipx=true");
	Expect (Orig.bCallAutoexecBat == false, "CALL C:\\AUTOEXEC.BAT off by default");
	Expect (Orig.AutoexecLines.size () == 3, "3 active lines in [autoexec]");
	Expect (SoundFonts.size () == 2 && SoundFonts[0] == "GeneralUser-GS.sf2"
		&& SoundFonts[1] == "Roland.SF2",
		"SoundFont scan filters .sf2 case-insensitively and sorts");
	Expect (bHasWifiFw == true, "Wi-Fi firmware blob detected");
	Expect (!bare_setup::ComputeDiff (Orig, Orig).Any (), "no diff when untouched");

	// 2. Edit every subsystem, save, reload and verify non-destructive preservation
	std::printf ("edicion y guardado no destructivo\n");
	bare_setup::TConfig Cur = Orig;
	Cur.nWidth = 640;
	Cur.nHeight = 480;
	Cur.bDisableOverscan = false;
	Cur.nBootLog = 1; // quiet
	Cur.Keymap = "fr";
	bare_setup::SyncKeymapInAutoexec (Cur);
	Cur.nCPUMaxMHz = 1500;
	Cur.nSocMaxTemp = 70;

	Cur.CpuCore = "auto";
	Cur.nCpuCycles = 18000;
	Cur.nCycleStep = 1000;
	Cur.nMemSizeMB = 32;
	Cur.bXms = true;
	Cur.bEms = false;
	Cur.bUmb = true;

	Cur.Machine = "vgaonly";
	Cur.Joystick = "2axis";
	Cur.SbType = "sbpro2";
	Cur.bPcSpeaker = false;
	Cur.bGus = true;
	Cur.TandySound = "off";
	Cur.SoundFont = "GeneralUser-GS.sf2";

	Cur.nNetMode = bare_setup::NET_MODE_STATIC;
	Cur.IP = "192.168.1.99";
	Cur.Netmask = "255.255.255.0";
	Cur.Gateway = "192.168.1.1";
	Cur.bWifi = true;
	Cur.WifiCountry = "ES";
	Cur.WifiSsid = "RetroLAN";
	Cur.WifiPsk = "Secret123!";
	Cur.bIpx = false;

	bare_setup::SyncCallAutoexecBat (Cur, true);

	std::string Summary;
	Expect (bare_setup::SaveModified (Paths, Orig, Cur, Summary), "SaveModified succeeds");
	Expect (Summary.find ("config.txt") != std::string::npos
		&& Summary.find ("cmdline.txt") != std::string::npos
		&& Summary.find ("boot.conf") != std::string::npos
		&& Summary.find ("dosbox.conf") != std::string::npos
		&& Summary.find ("wpa_supplicant.conf") != std::string::npos,
		"all 5 modified files reported in summary");

	// Verify cmdline.txt stayed strictly single-line and kept loglevel/usbpowerdelay
	{
		std::vector<std::string> CL;
		bare_setup::ReadFileLines (CmdlinePath.c_str (), CL);
		Expect (CL.size () == 1, "cmdline.txt has strictly 1 line");
		Expect (CL[0].find ("loglevel=4") != std::string::npos
			&& CL[0].find ("usbpowerdelay=500") != std::string::npos
			&& CL[0].find ("width=640") != std::string::npos
			&& CL[0].find ("height=480") != std::string::npos
			&& CL[0].find ("keymap=fr") != std::string::npos
			&& CL[0].find ("socmaxtemp=70") != std::string::npos,
			"cmdline.txt updated target tokens and preserved existing tokens");
	}

	// Verify config.txt kept [pi4] and armstub intact and put disable_overscan=0 before [pi02]
	{
		std::vector<std::string> CF;
		bare_setup::ReadFileLines (ConfigPath.c_str (), CF);
		int nDisLine = -1, nPi02Line = -1;
		for (size_t i = 0; i < CF.size (); i++)
		{
			if (CF[i] == "disable_overscan=0") nDisLine = static_cast<int> (i);
			if (CF[i] == "[pi02]")             nPi02Line = static_cast<int> (i);
		}
		Expect (nDisLine >= 0 && nPi02Line > nDisLine,
			"disable_overscan=0 sits before [pi02]");
		Expect (FileContains (ConfigPath.c_str (), "armstub=armstub8-rpi4.bin"),
			"config.txt preserved [pi4] armstub");
	}

	// Verify dosbox.conf preserved [mixer] rate=44100 and comments
	Expect (FileContains (DosboxPath.c_str (), "rate=44100"),
		"dosbox.conf preserved [mixer] rate=44100");
	Expect (FileContains (DosboxPath.c_str (), "# Mount the SD card as C: and boot."),
		"dosbox.conf preserved [autoexec] leading comments");
	Expect (FileContains (DosboxPath.c_str (), "KEYB fr 850"),
		"dosbox.conf synced KEYB fr 850");
	Expect (FileContains (DosboxPath.c_str (), "IF EXIST C:\\AUTOEXEC.BAT CALL C:\\AUTOEXEC.BAT"),
		"dosbox.conf added CALL C:\\AUTOEXEC.BAT");

	// Reload and verify round-trip equality
	bare_setup::TConfig Reloaded;
	bare_setup::LoadAll (Paths, Reloaded, SoundFonts, bHasWifiFw);
	Expect (!bare_setup::ComputeDiff (Cur, Reloaded).Any (),
		"round-trip LoadAll matches saved config with zero diff");

	// 3. Switch back from Static IP + Wi-Fi to DHCP + Ethernet (credentials preserved in .disabled)
	std::printf ("transiciones Static->DHCP y Wi-Fi->Ethernet\n");
	bare_setup::TConfig Cur2 = Reloaded;
	Cur2.nNetMode = bare_setup::NET_MODE_DHCP;
	Cur2.bWifi = false;
	Cur2.SoundFont.clear ();
	Cur2.Keymap = "us";
	bare_setup::SyncKeymapInAutoexec (Cur2);
	bare_setup::SyncCallAutoexecBat (Cur2, false);

	Expect (bare_setup::SaveModified (Paths, Reloaded, Cur2, Summary), "SaveModified #2 succeeds");
	Expect (!bare_setup::FileExists (WpaPath.c_str ())
		&& bare_setup::FileExists (WpaDisPath.c_str ()),
		"switching to Ethernet renamed wpa_supplicant.conf to .disabled");

	bare_setup::TConfig Reloaded2;
	bare_setup::LoadAll (Paths, Reloaded2, SoundFonts, bHasWifiFw);
	Expect (Reloaded2.nNetMode == bare_setup::NET_MODE_DHCP,
		"DHCP active again after commenting out static ip=");
	Expect (Reloaded2.bWifi == false && Reloaded2.WifiSsid == "RetroLAN",
		"Wi-Fi off, previous SSID still remembered from .disabled");
	Expect (Reloaded2.SoundFont.empty (), "MIDI disabled again cleanly");
	Expect (!FileContains (DosboxPath.c_str (), "KEYB "),
		"US keymap removed KEYB line from [autoexec]");
	Expect (Reloaded2.bCallAutoexecBat == false, "CALL C:\\AUTOEXEC.BAT removed cleanly");

	bare_setup::TConfig UsbMidi = Reloaded2;
	UsbMidi.SoundFont = "usb";
	Expect (bare_setup::SaveModified (Paths, Reloaded2, UsbMidi, Summary),
		"USB MIDI can be selected with Setup");
	Expect (FileContains (DosboxPath.c_str (), "mpu401=intelligent")
		&& FileContains (DosboxPath.c_str (), "midiconfig=usb"),
		"Setup enables MPU-401 and selects USB MIDI");
	bare_setup::TConfig ReloadedUsb;
	bare_setup::LoadAll (Paths, ReloadedUsb, SoundFonts, bHasWifiFw);
	Expect (!bare_setup::ComputeDiff (UsbMidi, ReloadedUsb).Any (),
		"USB MIDI settings survive a save and reload");

	// 4. Per-board optimized defaults
	std::printf ("valores optimizados por placa\n");
	bare_setup::TConfig Def = Reloaded2;
	Def.WifiSsid = "KeepMe";
	Def.Keymap = "es";
	bare_setup::ApplyOptimizedDefaults (Def, "Pi 3B+");
	Expect (Def.nWidth == 640 && Def.nHeight == 480 && Def.nCpuCycles == 16000
		&& Def.WifiSsid == "KeepMe" && Def.Keymap == "es",
		"Pi 3 defaults: 640x480 + 16000 cycles, keeps Wi-Fi/Keymap");

	bare_setup::ApplyOptimizedDefaults (Def, "Pi 400");
	Expect (Def.nWidth == 1280 && Def.nHeight == 720 && Def.nCpuCycles == 24000,
		"Pi 400 defaults: 1280x720 + 24000 cycles");

	bare_setup::ApplyOptimizedDefaults (Def, "Pi 5");
	Expect (Def.nWidth == 1280 && Def.nHeight == 720 && Def.nCpuCycles == 40000,
		"Pi 5 defaults: 1280x720 + 40000 cycles");

	bare_setup::ApplyOptimizedDefaults (Def, "CM5");
	Expect (Def.nWidth == 1280 && Def.nHeight == 720 && Def.nCpuCycles == 40000,
		"CM5 defaults match Pi 5: 1280x720 + 40000 cycles");

	// 4b. Edge cases: loglevel<3 auto-promotion on boot_log!=off, WPA with #/"/\,
	//     empty static gateway, and cycles=max preservation.
	std::printf ("casos limite (loglevel, WPA con #/\", gateway vacio, cycles=max)\n");
	{
		// Seed cmdline with loglevel=2 and dosbox.conf with cycles=max
		bare_setup::WriteFileLines (CmdlinePath.c_str (),
			{ "loglevel=2 logdev=tty1 keymap=es width=640 height=480 socmaxtemp=75" });
		std::vector<std::string> Dbx;
		bare_setup::ReadFileLines (DosboxPath.c_str (), Dbx);
		for (std::string &L : Dbx)
		{
			if (L.find ("cycles=") == 0)
			{
				L = "cycles=max";
			}
		}
		bare_setup::WriteFileLines (DosboxPath.c_str (), Dbx);

		bare_setup::TConfig EdgeOrig;
		bare_setup::LoadAll (Paths, EdgeOrig, SoundFonts, bHasWifiFw);
		Expect (EdgeOrig.nCmdlineLogLevel == 2, "loaded loglevel=2 from cmdline.txt");
		Expect (EdgeOrig.CpuCyclesRaw == "max", "preserved cycles=max on load");

		bare_setup::TConfig EdgeCur = EdgeOrig;
		EdgeCur.nBootLog = 2; // auto -> must promote loglevel=2 to loglevel=4
		EdgeCur.nNetMode = bare_setup::NET_MODE_STATIC;
		EdgeCur.IP = "10.0.0.5";
		EdgeCur.Netmask = "255.255.255.0";
		EdgeCur.Gateway.clear ();
		EdgeCur.bWifi = true;
		EdgeCur.WifiSsid = "My#Net\"1";
		EdgeCur.WifiPsk = "P@ss#\"\\word";
		EdgeCur.bIpx = !EdgeOrig.bIpx; // trigger dosbox.conf save while keeping cycles=max

		std::string EdgeSum;
		Expect (bare_setup::SaveModified (Paths, EdgeOrig, EdgeCur, EdgeSum),
			"SaveModified edge cases succeeds");
		Expect (FileContains (CmdlinePath.c_str (), "loglevel=4"),
			"boot_log=auto promoted cmdline.txt loglevel=2 -> loglevel=4");
		Expect (FileContains (DosboxPath.c_str (), "cycles=max"),
			"cycles=max preserved across dosbox.conf save");

		bare_setup::TConfig EdgeReload;
		bare_setup::LoadAll (Paths, EdgeReload, SoundFonts, bHasWifiFw);
		Expect (EdgeReload.WifiSsid == "My#Net\"1" && EdgeReload.WifiPsk == "P@ss#\"\\word",
			"WPA SSID/PSK with #, \" and \\ round-trips intact");
		Expect (EdgeReload.nNetMode == bare_setup::NET_MODE_STATIC && EdgeReload.Gateway.empty (),
			"Static IP with empty gateway round-trips cleanly");
		Expect (EdgeReload.CpuCyclesRaw == "max",
			"cycles=max still intact after reload");

		// Switching boot_log back from auto (loglevel=4) to off must demote
		// cmdline.txt to loglevel=0 even when no other cmdline token changed.
		bare_setup::TConfig EdgeOff = EdgeReload;
		EdgeOff.nBootLog = 0;
		std::string OffSum;
		Expect (bare_setup::SaveModified (Paths, EdgeReload, EdgeOff, OffSum),
			"SaveModified boot_log auto -> off succeeds");
		Expect (OffSum.find ("cmdline.txt") != std::string::npos
			&& FileContains (CmdlinePath.c_str (), "loglevel=0"),
			"boot_log=off demoted cmdline.txt loglevel=4 -> loglevel=0");
	}

	// 5. Validators & keymap-to-ASCII
	std::printf ("validadores y mapa de teclado ES/US\n");
	Expect (bare_setup::IsValidIPv4 ("192.168.1.50") && !bare_setup::IsValidIPv4 ("192.168.1.256")
		&& !bare_setup::IsValidIPv4 ("1.2.3"),
		"IPv4 validator");
	Expect (bare_setup::IsValidCountry ("ES") && !bare_setup::IsValidCountry ("E1"),
		"country validator");
	Expect (bare_setup::MapRetroKeyToChar ('.', true, false, false, "es") == ':',
		"ES Shift+. -> ':'");
	Expect (bare_setup::MapRetroKeyToChar ('`', false, true, false, "es") == '\\',
		"ES AltGr+` -> '\\'");
	Expect (bare_setup::MapRetroKeyToChar ('7', true, false, false, "es") == '/',
		"ES Shift+7 -> '/'");
	Expect (bare_setup::MapRetroKeyToChar ('/', false, false, false, "es") == '-',
		"ES / -> '-'");
	Expect (bare_setup::MapRetroKeyToChar ('/', true, false, false, "es") == '_',
		"ES Shift+/ -> '_'");
	Expect (bare_setup::MapRetroKeyToChar ('2', false, true, false, "es") == '@',
		"ES AltGr+2 -> '@'");
	Expect (bare_setup::MapRetroKeyToChar (';', true, false, false, "us") == ':',
		"US Shift+; -> ':'");
	Expect (bare_setup::MapRetroKeyToChar ('\\', false, false, false, "us") == '\\',
		"US \\ -> '\\'");
	Expect (bare_setup::MapRetroKeyToChar ('a', false, false, true, "es") == 'A',
		"CapsLock turns 'a' into 'A'");

	std::printf ("\n");
	if (s_nFailures != 0)
	{
		std::printf ("%u fallos\n", s_nFailures);
		return 1;
	}
	std::printf ("0 fallos\n");
	return 0;
}
