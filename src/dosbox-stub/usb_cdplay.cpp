// SPDX-License-Identifier: GPL-3.0-or-later
// Small MSCDEX audio test player; audio is mixed through DOSBox's CDAUDIO channel.
#include "dosbox.h"
#include "programs.h"
#include "dos/cdrom.h"
#include <charconv>
#include <cctype>
#include <string>

extern bool MSCDEX_HasDrive(char driveLetter);
extern Bit8u MSCDEX_GetSubUnit(char driveLetter);

class UsbCdplay final : public Program {
public:
	void Run() override
	{
		std::string action;
		unsigned arg = 1;
		char drive = 'D';
		if (cmd->FindCommand(arg, action) && action.size() == 2 && action[1] == ':') {
			drive = char(std::toupper(static_cast<unsigned char>(action[0])));
			++arg;
		}
		if (!cmd->FindCommand(arg++, action)) action = "LIST";
		for (char &c : action) c = char(std::toupper(static_cast<unsigned char>(c)));
		if (action != "LIST" && action != "PLAY" && action != "PAUSE"
		    && action != "RESUME" && action != "STOP" && action != "STATUS") {
			WriteOut("CDPLAY [D:] LIST|PLAY track|PAUSE|RESUME|STOP|STATUS\n");
			return;
		}
		if (!MSCDEX_HasDrive(drive)) {
			WriteOut("Mount a disc first: IMGMOUNT %c USBCD1 -t cdrom\n", drive);
			return;
		}
		const unsigned sub = MSCDEX_GetSubUnit(drive);
		auto *cd = sub < 26 ? CDROM_Interface_Image::images[sub] : nullptr;
		if (!cd) { WriteOut("No image or USB CD-ROM on %c:\n", drive); return; }
		cd->InitNewMedia();
		if (action == "STOP") { cd->StopAudio(); WriteOut("Stopped.\n"); return; }
		if (action == "PAUSE" || action == "RESUME") {
			cd->PauseAudio(action == "RESUME");
			WriteOut("%s.\n", action == "RESUME" ? "Resumed" : "Paused");
			return;
		}
		if (action == "STATUS") {
			bool playing = false, paused = false;
			cd->GetAudioStatus(playing, paused);
			WriteOut("CD audio: %s\n", playing ? (paused ? "paused" : "playing") : "stopped");
			return;
		}
		int first = 0, last = 0;
		TMSF leadout {};
		if (!cd->GetAudioTracks(first, last, leadout)) { WriteOut("No ready disc.\n"); return; }
		if (action == "LIST") {
			for (int number = first; number <= last; ++number) {
				TMSF start {}; unsigned char attr = 0;
				if (cd->GetAudioTrackInfo(number, start, attr))
					WriteOut("Track %02d  %s  %02u:%02u:%02u\n", number,
						attr & 0x40 ? "data " : "audio", unsigned(start.min), unsigned(start.sec), unsigned(start.fr));
			}
			return;
		}
		std::string text;
		int track = 0;
		if (!cmd->FindCommand(arg, text)) { WriteOut("Use CDPLAY PLAY track\n"); return; }
		const auto result = std::from_chars(text.data(), text.data() + text.size(), track);
		if (result.ec != std::errc{} || result.ptr != text.data() + text.size()
		    || track < first || track > last) { WriteOut("Invalid track.\n"); return; }
		TMSF start {}, end = leadout; unsigned char attr = 0;
		if (!cd->GetAudioTrackInfo(track, start, attr) || attr & 0x40) {
			WriteOut("That is a data track. Choose an audio track.\n"); return;
		}
		if (track < last && !cd->GetAudioTrackInfo(track + 1, end, attr)) return;
		const auto lba = [](TMSF t) { return int(t.min) * 4500 + int(t.sec) * 75 + int(t.fr) - 150; };
		if (lba(start) < 0 || lba(end) <= lba(start)
		    || !cd->PlayAudioSector(lba(start), lba(end) - lba(start))) {
			WriteOut("Could not start CD audio.\n"); return;
		}
		WriteOut("Playing track %d through the CDAUDIO mixer channel.\n", track);
	}
};

static void StartUsbCdplay(Program **program) { *program = new UsbCdplay; }
void UsbCdplay_Init() { PROGRAMS_MakeFile("CDPLAY.COM", StartUsbCdplay); }
