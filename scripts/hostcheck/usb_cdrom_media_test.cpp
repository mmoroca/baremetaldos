#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
using std::vector;
#define __circle__ 1

static int length = 2048 * 360000;
static unsigned generation = 1;
static unsigned reloads = 0;
unsigned BareUsbCdromNumber(const char *path) { return std::strcmp(path, "usbcd1") == 0; }
int BareUsbCdromLength(unsigned, unsigned *out) { *out = generation; return length; }
static bool MSCDEX_GetVolumeName(unsigned, char *out) { std::strcpy(out, "NEW_DISC"); return true; }
static void Set_Label(const char *in, char *out, bool) { std::strcpy(out, in); }
struct isoDrive {
	char fileName[32] = "usbcd1", discLabel[32] = "OLD_DISC";
	char driveLetter = 'D';
	unsigned subUnit = 0, usbMediaGeneration = 0;
	bool usbMediaReady = false, dataCD = true;
	unsigned nextFreeDirIterator = 0;
	struct Entry { bool valid = true; } sectorHashEntries[8], dirIterators[8];
	int UpdateMscdex(char, const char *, unsigned &) { ++reloads; return 0; }
	bool loadImage() { dataCD = true; return true; }
	bool RefreshUsbMedia();
};

struct TMSF { unsigned char min, sec, fr; };
#define FRAMES_TO_MSF(f, m, s, r) do { *(m) = (f)/4500; *(s) = ((f)/75)%60; *(r) = (f)%75; } while (0)
class CDROM_Interface_Image {
public:
	struct Track { int number, start; };
	std::vector<Track> tracks;
	unsigned usbDevice = 1, usbGeneration = 0;
	static CDROM_Interface_Image *images[26];
	bool HasDataTrack() { return true; }
	void InitNewMedia();
	bool GetMediaTrayStatus(bool &, bool &, bool &);
	bool GetAudioTracks(int &, int &, TMSF &);
	int GetTrack(int);
	void ClearTracks() { tracks.clear(); }
	bool SetDevice(char *, int) {
		usbGeneration = generation;
		tracks = {{1, 0}, {2, length / 2048}};
		return true;
	}
};
#include "../../build/usb-cdrom-image.inc"
CDROM_Interface_Image *CDROM_Interface_Image::images[26] {};
#include "../../build/usb-cdrom-refresh.inc"
int main() {
	isoDrive drive;
	assert(drive.RefreshUsbMedia() && reloads == 1);
	assert(!drive.sectorHashEntries[0].valid && !drive.dirIterators[0].valid);
	assert(std::strcmp(drive.discLabel, "NEW_DISC") == 0);
	assert(drive.RefreshUsbMedia() && reloads == 1);
	drive.sectorHashEntries[0].valid = drive.dirIterators[0].valid = true;
	++generation; // replacement disc with exactly the same capacity
	assert(drive.RefreshUsbMedia() && reloads == 2);
	assert(!drive.sectorHashEntries[0].valid && !drive.dirIterators[0].valid);
	length = -1;
	assert(!drive.RefreshUsbMedia() && !drive.dataCD && !drive.usbMediaReady);
	length = 2048 * 360000;
	assert(drive.RefreshUsbMedia() && reloads == 3);
	std::strcpy(drive.fileName, "game.iso");
	assert(drive.RefreshUsbMedia() && reloads == 3);
	CDROM_Interface_Image image;
	int first, last;
	TMSF leadout;
	assert(image.GetTrack(16) == -1 && !image.GetAudioTracks(first, last, leadout));
	bool present, changed, open;
	assert(image.GetMediaTrayStatus(present, changed, open) && present && changed && !open);
	assert(image.GetTrack(16) == 1 && image.GetAudioTracks(first, last, leadout));
	++generation;
	assert(image.GetMediaTrayStatus(present, changed, open) && present && changed);
	length = -1; ++generation;
	assert(image.GetMediaTrayStatus(present, changed, open) && !present && changed && open);
	assert(image.GetTrack(16) == -1 && !image.GetAudioTracks(first, last, leadout));
	length = 2048 * 360000; ++generation;
	assert(image.GetMediaTrayStatus(present, changed, open) && present && changed);
	std::puts("USB CD-ROM cache invalidation, same-size swaps, empty tray and reload checks passed");
}
