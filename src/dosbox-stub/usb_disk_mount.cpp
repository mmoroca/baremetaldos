// SPDX-License-Identifier: GPL-3.0-or-later
#include "dosbox.h"
#include "dos_inc.h"
#include "dos/drives.h"
#include "cross.h"
#include "programs.h"
#include "bare_usb_disk.h"
#include "bare_space.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <dirent.h>
#include <string>

class UsbDiskDrive final : public localDrive {
public:
	UsbDiskDrive(unsigned disk, unsigned letter, const char *path)
		: localDrive(path, 512, 32, 32765, 16000, 0xF8), disk(disk), letter(letter)
	{
		BareUsbDiskRetain(disk);
		std::snprintf(info, sizeof info, "USB hard disk USB%u (%s)", disk, path);
	}
	~UsbDiskDrive() override
	{
		if (!released) (void)BareUsbDiskRelease(disk);
	}
	bool AllocationInfo(Bit16u *bytes, Bit8u *sectors, Bit16u *total, Bit16u *free) override
	{
		unsigned b = 0, s = 0, t = 0, f = 0;
		if (!bare_storage_dos_space_for_path(basedir, &b, &s, &t, &f)) return false;
		*bytes = Bit16u(b); *sectors = Bit8u(s); *total = Bit16u(t); *free = Bit16u(f);
		return true;
	}
	bool TestDir(char *dir) override
	{
		std::string path = std::string(basedir) + dir;
		std::replace(path.begin(), path.end(), '\\', '/');
		// f_stat has no directory entry for a FAT volume root.
		DIR *handle = opendir(path.c_str());
		if (!handle) return false;
		closedir(handle);
		return true;
	}
	Bits UnMount() override
	{
		for (unsigned i = 0; i < DOS_FILES; ++i)
			if (Files[i] && Files[i]->IsOpen() && Files[i]->GetDrive() == letter) return 3;
		if (!BareUsbDiskRelease(disk)) return 4;
		released = true;
		delete this;
		return 0;
	}
private:
	unsigned disk, letter;
	bool released = false;
};

bool BareUsbDiskMountCommand(Program *program)
{
	auto *cmd = program->cmd;
	if (cmd->FindExist("-usb", false)) {
		if (cmd->GetCount() != 1) {
			program->WriteOut("Use MOUNT -usb to list USB disks.\n"); return true;
		}
		for (unsigned n = 1; n <= BareUsbDiskCount; ++n)
			program->WriteOut("USB%u: %s\n", n,
				BareUsbDiskPresent(n) ? "detected" : "not detected");
		return true;
	}
	std::vector<std::string> arguments;
	cmd->FillVector(arguments);
	std::vector<const char *> argv = {"MOUNT"};
	for (const auto &argument : arguments) argv.push_back(argument.c_str());
	CommandLine parsed(int(argv.size()), argv.data());
	cmd = &parsed;
	std::string type = "hdd", label;
	cmd->FindString("-t", type, true);
	cmd->FindString("-label", label, true);
	std::string path, drive;
	if (!cmd->FindCommand(2, path)) return false;
	const char *directory = nullptr;
	const unsigned number = BareUsbDiskNumber(path.c_str(), &directory);
	if (!number) return false; // ordinary directory/image mounts keep their behavior
	if (type != "hdd" && type != "dir") {
		program->WriteOut("Use MOUNT drive USB1 [-t hdd] for a USB FAT disk.\n"); return true;
	}
	if (cmd->GetCount() != 2 || !cmd->FindCommand(1, drive) || drive.empty() || drive.size() > 2
	    || (drive.size() == 2 && drive[1] != ':')) {
		program->WriteOut("Use MOUNT drive USB1 [-t hdd] [-label name].\n"); return true;
	}
	const int letter = std::toupper(static_cast<unsigned char>(drive[0])) - 'A';
	if (letter < 0 || unsigned(letter) >= DOS_DRIVES) {
		program->WriteOut("Invalid DOS drive letter.\n"); return true;
	}
	if (Drives[letter]) {
		program->WriteOut("Drive %c is already mounted.\n", 'A' + letter); return true;
	}
	std::string root = std::string(BareUsbDiskRoot(number)) + directory;
	std::replace(root.begin(), root.end(), '\\', '/');
	if (root.back() != '/') root += '/';
	if (root.size() >= CROSS_LEN) {
		program->WriteOut("USB directory path is too long.\n"); return true;
	}
	if (!BareUsbDiskMount(number)) {
		program->WriteOut("%s.\n", BareUsbDiskLastError()); return true;
	}
	DIR *handle = opendir(root.c_str());
	if (!handle) {
		program->WriteOut("USB directory does not exist: %s\n", root.c_str()); return true;
	}
	closedir(handle);
	auto *mounted = new UsbDiskDrive(number, unsigned(letter), root.c_str());
	if (label.empty()) label = std::string(1, char('A' + letter)) + "_DRIVE";
	mounted->dirCache.SetLabel(label.c_str(), false, false);
	Drives[letter] = mounted;
	mem_writeb(Real2Phys(dos.tables.mediaid) + letter * 9, 0xF8);
	program->WriteOut("Drive %c is mounted as %s\n", 'A' + letter, mounted->GetInfo());
	return true;
}
