// Run MOUNT's real path probe against a FatFs-like root stat failure.
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#define __circle__ 1
static bool failRoot = false;
extern "C" int stat(const char *path, struct stat *info) noexcept {
	if (failRoot && std::strcmp(path, "/") == 0) {
		errno = ENOENT;
		return -1;
	}
	return fstatat(AT_FDCWD, path, info, 0);
}
#include "../../build/mount-directory.inc"
int main() {
	struct stat info {};
	assert(StatMountPath("/", &info) && S_ISDIR(info.st_mode));
	failRoot = true;
	assert(stat("/", &info) == -1 && errno == ENOENT);
	assert(StatMountPath("/", &info) && S_ISDIR(info.st_mode));
	assert(StatMountPath("scripts/hostcheck", &info) && S_ISDIR(info.st_mode));
	assert(StatMountPath(__FILE__, &info) && S_ISREG(info.st_mode) && info.st_size > 0);
	assert(!StatMountPath("build/no-such-directory-for-mount-check", &info));
	assert(!StatMountPath("scripts/hostcheck/mount_directory_test.cpp/child", &info));
	std::puts("MOUNT: FatFs root fallback, ordinary directories, files and invalid paths pass");
}
