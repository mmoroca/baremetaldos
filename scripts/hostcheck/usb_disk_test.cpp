// Production FatFs, Circle disk I/O, backend, DOS command and argument parser.
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <list>
#include <map>
#include <string>
#include <vector>
#include <circle/devicenameservice.h>
#include <fatfs/ff.h>
#include "bare_usb_disk.h"
#include "bare_space.h"

class MemoryDisk : public CDevice {
public:
	std::vector<uint8_t> bytes;
	u64 position = 0;
	unsigned writes = 0, syncs = 0;
	bool failWrite = false;
	explicit MemoryDisk(const char *file) {
		std::ifstream input(file, std::ios::binary);
		assert(input); bytes.assign(std::istreambuf_iterator<char>(input), {});
	}
	int Read(void *out, size_t count) override {
		if (position > bytes.size() || count > bytes.size() - position) return -1;
		std::memcpy(out, bytes.data() + position, count); position += count; return int(count);
	}
	int Write(const void *in, size_t count) override {
		if (failWrite || position > bytes.size() || count > bytes.size() - position) return -1;
		std::memcpy(bytes.data() + position, in, count); position += count; ++writes; return int(count);
	}
	u64 Seek(u64 offset) override { return position = offset; }
	u64 GetSize() const override { return bytes.size(); }
	int IOCtl(unsigned long command, void *) override { assert(command == DEVICE_IOCTL_SYNC); ++syncs; return 0; }
};
static std::map<std::string, CDevice *> devices;
CDeviceNameService *CDeviceNameService::Get() { static CDeviceNameService service; return &service; }
CDevice *CDeviceNameService::GetDevice(const char *name, boolean) { return devices[name]; }
CDevice *CDeviceNameService::GetDevice(const char *prefix, unsigned number, boolean block) {
	return GetDevice((std::string(prefix) + std::to_string(number)).c_str(), block);
}
extern "C" {
DWORD get_fattime() { return DWORD(46u << 25 | 12u << 21 | 13u << 16); }
void *ff_memalloc(UINT size) { return std::malloc(size); }
void ff_memfree(void *ptr) { std::free(ptr); }
int ff_mutex_create(int) { return 1; }
void ff_mutex_delete(int) {}
int ff_mutex_take(int) { return 1; }
void ff_mutex_give(int) {}
}

using Bit8u = uint8_t; using Bit16u = uint16_t; using Bits = intptr_t;
constexpr unsigned DOS_FILES = 127, DOS_DRIVES = 26, CROSS_LEN = 512;
struct DOS_File { bool open = true; unsigned drive = 4; bool IsOpen() { return open; } unsigned GetDrive() { return drive; } };
static DOS_File *Files[DOS_FILES] {};
struct Cache { void SetLabel(const char *, bool, bool) {} };
class localDrive {
public:
	char basedir[CROSS_LEN] {}, info[256] {};
	Cache dirCache;
	localDrive(const char *path, unsigned, unsigned, unsigned, unsigned, unsigned) { std::strcpy(basedir, path); }
	virtual ~localDrive() = default;
	virtual bool AllocationInfo(Bit16u *, Bit8u *, Bit16u *, Bit16u *) = 0;
	virtual bool TestDir(char *) = 0;
	virtual Bits UnMount() = 0;
	const char *GetInfo() { return info; }
};
static localDrive *Drives[DOS_DRIVES] {};
static struct { struct { unsigned mediaid = 128; } tables; } dos;
static std::map<unsigned, unsigned> media;
static unsigned Real2Phys(unsigned p) { return p; }
static void mem_writeb(unsigned address, unsigned value) { media[address] = value; }
static DIR *opendir(const char *path) {
	auto *dir = new DIR;
	if (f_opendir(dir, path) == FR_OK) return dir;
	delete dir; return nullptr;
}
static int closedir(DIR *dir) { const auto result = f_closedir(dir); delete dir; return result; }
#include "../../build/usb-disk/command-line.inc"
class Program {
public:
	CommandLine *cmd;
	std::string output;
	explicit Program(CommandLine *cmd) : cmd(cmd) {}
	void WriteOut(const char *format, ...) {
		char text[1024]; va_list args; va_start(args, format);
		vsnprintf(text, sizeof text, format, args); va_end(args); output += text;
	}
};
#include "../../build/usb-disk/dos-mount.inc"

static std::string Mount(const char *command, bool handled = true) {
	CommandLine line("MOUNT", command); Program program(&line);
	assert(BareUsbDiskMountCommand(&program) == handled);
	if (std::getenv("BMDOS_TEST_VERBOSE")) std::fprintf(stderr, "%s => %s", command, program.output.c_str());
	return program.output;
}
static void Unmount(unsigned drive) { assert(Drives[drive]->UnMount() == 0); Drives[drive] = nullptr; }
static void WriteFile(const char *path, const std::string &text) {
	FIL file; UINT written = 0;
	assert(f_open(&file, path, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
	assert(f_write(&file, text.data(), UINT(text.size()), &written) == FR_OK && written == text.size());
	assert(f_close(&file) == FR_OK);
}
static void ReadFile(const char *path, const std::string &text) {
	FIL file; UINT read = 0; std::vector<char> data(text.size() + 1);
	assert(f_open(&file, path, FA_READ) == FR_OK);
	assert(f_read(&file, data.data(), UINT(data.size()), &read) == FR_OK && read == text.size());
	assert(std::string(data.data(), read) == text); assert(f_close(&file) == FR_OK);
}

int main() {
	assert(BareUsbDiskNumber(nullptr) == 0 && BareUsbDiskNumber("") == 0);
	for (const char *name : {"USB4", "USB0", "USBCD1", "USB11", "USB1:relative", "USBfiles"})
		assert(BareUsbDiskNumber(name) == 0);
	for (const char *name : {"USB", "usb1", "USB:", "USB1:/games", "usb1\\games"})
		assert(BareUsbDiskNumber(name) == 1);
	assert(BareUsbDiskNumber("uSb3:/Games") == 3);
	Mount("C /dos", false);
	assert(Mount("E USB1").find("not detected") != std::string::npos);
	assert(Mount("-usb").find("USB3: not detected") != std::string::npos);
	MemoryDisk sd("build/usb-disk/fat16.img"); devices["emmc1"] = &sd;
	FATFS sdFs {}; assert(f_mount(&sdFs, "SD:/", 1) == FR_OK);
	for (const char *file : {"fat12.img", "fat16.img", "fat32.img", "fat16-mbr.img", "fat32-mbr.img"}) {
		const auto path = std::string("build/usb-disk/") + file;
		MemoryDisk disk(path.c_str()); devices["umsd1"] = &disk;
		assert(Mount("E USB1 -t cdrom").find("Use MOUNT") != std::string::npos);
		assert(Mount("AA USB1").find("Use MOUNT") != std::string::npos);
		assert(Mount("1 USB1").find("Invalid DOS") != std::string::npos);
		assert(Mount("E USB1 -t hdd -label TEST").find("USB hard disk USB1") != std::string::npos);
		assert(Mount("E USB1").find("already mounted") != std::string::npos);
		assert(disk.writes == 0 && sd.writes == 0); // mounting never formats or creates a probe
		char empty[] = ""; assert(Drives[4]->TestDir(empty));
		Bit16u b, total, free; Bit8u s;
		assert(Drives[4]->AllocationInfo(&b, &s, &total, &free) && b == 512 && free > 0);
		FATFS *usbFs = nullptr; DWORD usbFree = 0;
		assert(f_getfree("USB:/", &usbFree, &usbFs) == FR_OK);
		TBareDosSpace expected {};
		assert(BareMapFatFsSpace(512, usbFs->csize, usbFs->n_fatent, usbFree, &expected));
		assert(b == expected.nBytesPerSector && s == expected.nSectorsPerCluster
		       && total == expected.nTotalClusters && free == expected.nFreeClusters);
		assert(f_mkdir("USB:/Games") == FR_OK);
		assert(Mount("-t hdd F USB:/Games").find("USB hard disk") != std::string::npos);
		assert(Mount("G USB1/absent").find("does not exist") != std::string::npos);
		DOS_File open; Files[0] = &open; assert(Drives[4]->UnMount() == 3); Files[0] = nullptr;
		const std::string text(10000, 'Q');
		WriteFile("USB:/Games/Test.txt", text);
		assert(f_rename("USB:/Games/Test.txt", "USB:/Games/Save.txt") == FR_OK);
		Unmount(4); // the second DOS alias retains its backing filesystem
		ReadFile("USB:/Games/Save.txt", text);
		Unmount(5);
		assert(Mount("E USB1").find("USB hard disk") != std::string::npos);
		ReadFile("USB:/Games/Save.txt", text); // persisted across unmount/remount
		assert(f_unlink("USB:/Games/Save.txt") == FR_OK);
		FATFS *fs = nullptr; DWORD count;
		assert(f_getfree("USB:/", &count, &fs) == FR_OK);
		fs->wflag = 1; disk.failWrite = true;
		assert(Drives[4]->UnMount() == 4); // retain mount after a failed flush
		disk.failWrite = false; Unmount(4);
		assert(disk.syncs > 0 && sd.writes == 0);
		devices["umsd1"] = nullptr;
		std::printf("USB FAT filesystem read/write, aliases, root navigation and safe unmount: %s passes\n", file);
	}
	MemoryDisk second("build/usb-disk/fat16.img"); devices["umsd2"] = &second;
	assert(Mount("F usb2:").find("USB hard disk USB2") != std::string::npos);
	WriteFile("USB2:/SECOND.TXT", "second disk"); Unmount(5);
	MemoryDisk bad("build/usb-disk/fat12.img"); std::fill(bad.bytes.begin(), bad.bytes.end(), 0);
	devices["umsd1"] = &bad;
	assert(Mount("E USB1").find("No FAT12") != std::string::npos && !Drives[4]);
	devices["umsd1"] = &second;
	assert(Mount("E USB1").find("USB hard disk") != std::string::npos);
	second.RemoveDevice(); devices["umsd1"] = nullptr;
	assert(!BareUsbDiskMount(1)); Unmount(4); // safely release a removed device
	assert(BareUsbDiskShutdown());
	assert(f_mount(nullptr, "SD:/", 0) == FR_OK && sd.writes == 0);
	std::puts("USB DOS mount diagnostics, missing/invalid media, disk numbering and removal pass");
}
