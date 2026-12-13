// Production SetDevice, track reader and mixer callback, with a synthetic disc.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cctype>
#include <cstring>
#include <memory>
#include <vector>
#include "bare_usb_cdrom.h"
using std::vector;
using Bit8u = uint8_t;
using Bit16u = uint16_t;
using Bit16s = int16_t;
using Bits = intptr_t;
using Bitu = uintptr_t;
#define __circle__ 1
constexpr int COOKED_SECTOR_SIZE = 2048, RAW_SECTOR_SIZE = 2352;
constexpr int MAX_LINE_LENGTH = 1024, STDOUT = 1;
static void DOS_WriteFile(int, Bit8u *, Bit16u *) {}
struct NullLog { template<typename... Args> void operator()(Args...) {} };
#define LOG(a,b) NullLog()
static void SDL_mutexP(void *) {}
static void SDL_mutexV(void *) {}
static void SDL_DestroyMutex(void *) {}
struct TMSF { Bit8u min, sec, fr; };
struct TCtrl { Bit8u out[4], vol[4]; };
#define FRAMES_TO_MSF(f,m,s,r) do { *(m)=(f)/4500; *(s)=((f)/75)%60; *(r)=(f)%75; } while (0)
struct MixerChannel {
	std::vector<Bit16s> samples;
	unsigned silence = 0;
	void AddSilence() { ++silence; }
	void Enable(bool) {}
	void AddSamples_s16(unsigned n, const Bit16s *p) { samples.insert(samples.end(), p, p + n*2); }
};
static BareUsbCdromTOC toc;
static unsigned reads = 0, lastLBA = 0, lastCount = 0;
static bool readFailure = false;
bool BareUsbCdromGetTOC(unsigned, BareUsbCdromTOC *out) { *out = toc; return toc.count != 0; }
int BareUsbCdromLength(unsigned, unsigned *generation) { *generation = toc.generation; return toc.leadout*2048; }
bool BareUsbCdromRead(unsigned, void *p, int, int count) { std::memset(p, 0, count); return true; }
bool BareUsbCdromReadAudio(unsigned, void *p, uint32_t lba, unsigned count) {
	++reads; lastLBA = lba; lastCount = count;
	if (readFailure) return false;
	auto *bytes = static_cast<uint8_t *>(p);
	for (unsigned i = 0; i < count*2352; i += 4) {
		bytes[i] = 0x34; bytes[i+1] = 0x12; bytes[i+2] = 0xCC; bytes[i+3] = 0xED;
	}
	return true;
}
const char *BareUsbCdromLastError() { return ""; }
class CDROM_Interface_Image {
public:
	static int refCount;
	CDROM_Interface_Image() { ++refCount; }
	~CDROM_Interface_Image();
	struct TrackFile {
		virtual bool read(Bit8u *, int, int) = 0;
		virtual int getLength() = 0;
		virtual ~TrackFile() = default;
	};
	struct Track { int number, attr, start, length, skip, sectorSize; bool mode2; TrackFile *file; };
	std::vector<Track> tracks;
	using track_it = std::vector<Track>::iterator;
	unsigned usbDevice = 0, usbGeneration = 0;
	static CDROM_Interface_Image *images[26];
	struct imagePlayer {
		CDROM_Interface_Image *cd = nullptr;
		MixerChannel *channel = nullptr;
		void *mutex = nullptr;
		Bit8u buffer[8192] {};
		int bufLen = 0, currFrame = 0, targetFrame = 0;
		bool isPlaying = false, isPaused = false, ctrlUsed = false;
		TCtrl ctrlData {};
	};
	static imagePlayer player;
	bool SetDevice(char *, int);
	void InitNewMedia();
	bool LoadCueSheet(char *) { return false; }
	bool LoadIsoFile(char *) { return false; }
	bool CanReadPVD(TrackFile *, int, bool) { return false; }
	bool PlayAudioSector(unsigned long, unsigned long);
	bool PauseAudio(bool);
	bool StopAudio();
	bool GetAudioStatus(bool &, bool &);
	bool GetAudioTracks(int &, int &, TMSF &);
	bool GetAudioTrackInfo(int, TMSF &, unsigned char &);
	int GetTrack(int);
	bool ReadSector(Bit8u *, bool, unsigned long);
	static void CDAudioCallBack(Bitu);
	void ChannelControl(TCtrl);
	void ClearTracks();
	bool HasDataTrack();
};
CDROM_Interface_Image::imagePlayer CDROM_Interface_Image::player;
int CDROM_Interface_Image::refCount = 0;
CDROM_Interface_Image *CDROM_Interface_Image::images[26] {};
#include "../../build/usb-cdrom-audio.inc"
struct CommandLine {
	std::vector<std::string> arguments;
	bool FindCommand(unsigned n, std::string &text) {
		if (n == 0 || n > arguments.size()) return false;
		text = arguments[n-1]; return true;
	}
};
struct Program {
	CommandLine *cmd = nullptr;
	std::string output;
	virtual ~Program() = default;
	virtual void Run() = 0;
	void WriteOut(const char *format, ...) {
		char text[1024]; va_list args; va_start(args, format);
		vsnprintf(text, sizeof text, format, args); va_end(args); output += text;
	}
};
static bool mounted = true;
bool MSCDEX_HasDrive(char drive) { return mounted && drive == 'D'; }
Bit8u MSCDEX_GetSubUnit(char) { return 0; }
static void (*factory)(Program **) = nullptr;
void PROGRAMS_MakeFile(const char *name, void (*create)(Program **)) {
	assert(std::strcmp(name, "CDPLAY.COM") == 0); factory = create;
}
#include "../../build/usb-cdplay.inc"
int main() {
	toc.count = 2; toc.leadout = 12; toc.generation = 1;
	toc.tracks[0] = {1, 4, 0, 4}; toc.tracks[1] = {2, 0, 4, 12};
	MixerChannel channel;
	CDROM_Interface_Image cd;
	cd.player.channel = &channel;
	char path[] = "usbcd1";
	assert(cd.SetDevice(path, 0));
	assert(cd.HasDataTrack());
	int first, last; TMSF leadout;
	assert(cd.GetAudioTracks(first, last, leadout) && first == 1 && last == 2);
	TMSF start; unsigned char attr;
	assert(cd.GetAudioTrackInfo(2, start, attr) && attr == 0);
	assert(cd.PlayAudioSector(0, 4) && !cd.player.isPlaying); // data track rejected
	assert(cd.PlayAudioSector(4, 8) && cd.player.isPlaying);
	cd.CDAudioCallBack(588); // one sector = 588 stereo frames
	assert(reads == 1 && lastLBA == 4 && lastCount == 8); // contiguous prefetch
	assert(channel.samples.size() == 1176 && channel.samples[0] == 0x1234 && channel.samples[1] == -4660);
	cd.CDAudioCallBack(588);
	assert(reads == 1); // next sector comes from the same raw USB read
	cd.PauseAudio(false); cd.CDAudioCallBack(588);
	assert(channel.silence == 1 && cd.player.currFrame == 6);
	cd.PauseAudio(true); cd.CDAudioCallBack(588);
	assert(cd.player.currFrame == 7);
	cd.StopAudio(); assert(!cd.player.isPlaying);
	cd.PlayAudioSector(11, 99); // clamp to lead-out and drain exactly one frame
	assert(cd.player.targetFrame == 12);
	cd.CDAudioCallBack(588); cd.CDAudioCallBack(588);
	assert(!cd.player.isPlaying);
	cd.PlayAudioSector(4, 8); cd.ClearTracks(); // swap stops playback before deleting tracks
	assert(!cd.player.isPlaying && cd.GetTrack(4) == -1);
	toc.count = 1; toc.tracks[0] = {1, 0, 0, 12}; ++toc.generation;
	assert(cd.SetDevice(path, 0)); // pure audio disc, no ISO volume required
	assert(!cd.HasDataTrack());
	cd.PlayAudioSector(0, 12); readFailure = true; cd.CDAudioCallBack(588);
	assert(!cd.player.isPlaying); // read failure produces silence and stops safely
	cd.ClearTracks();
	toc.count = 2; toc.tracks[0] = {1, 4, 0, 4}; toc.tracks[1] = {2, 0, 4, 12};
	++toc.generation; readFailure = false;
	assert(cd.SetDevice(path, 0));
	CDROM_Interface_Image::images[0] = &cd;
	UsbCdplay_Init(); assert(factory);
	auto command = [&](std::vector<std::string> arguments) {
		Program *program = nullptr; factory(&program);
		CommandLine cli {std::move(arguments)};
		program->cmd = &cli; program->Run();
		const std::string output = program->output; delete program; return output;
	};
	assert(command({"LIST"}).find("Track 02  audio") != std::string::npos);
	assert(command({"PLAY", "2"}).find("Playing track 2") != std::string::npos);
	assert(cd.player.isPlaying && cd.player.currFrame == 4 && cd.player.targetFrame == 12);
	assert(command({"PLAY", "1"}).find("data track") != std::string::npos);
	assert(command({"PLAY", "bad"}).find("Invalid track") != std::string::npos);
	command({"D:", "PAUSE"}); assert(cd.player.isPaused);
	assert(command({"STATUS"}).find("paused") != std::string::npos);
	command({"RESUME"}); assert(!cd.player.isPaused);
	command({"STOP"}); assert(!cd.player.isPlaying);
	mounted = false;
	assert(command({"LIST"}).find("IMGMOUNT") != std::string::npos);
	cd.ClearTracks();
	auto *replacement = new CDROM_Interface_Image;
	assert(replacement->SetDevice(path, 0));
	replacement->PlayAudioSector(4, 8);
	delete replacement; // mounted drive replacement/destruction during playback
	assert(!cd.player.isPlaying && cd.player.cd == nullptr);
	cd.CDAudioCallBack(588);
	std::puts("USB CD audio track 2, PCM order, prefetch, pause/resume, lead-out and media-stop checks passed");
}
