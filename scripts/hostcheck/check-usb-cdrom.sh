#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build/usb-cdrom/circle/usb
cat > build/usb-cdrom/circle/devicenameservice.h <<'EOF'
#pragma once
#include <cstdint>
using u8 = uint8_t;
using u32 = uint32_t;
using boolean = bool;
constexpr boolean TRUE = true;
constexpr boolean FALSE = false;
class CDevice {};
class CDeviceNameService {
public:
	static CDeviceNameService *Get ();
	CDevice *GetDevice (const char *, unsigned, boolean);
};
EOF
cat > build/usb-cdrom/circle/usb/usbmassdevice.h <<'EOF'
#pragma once
#include <circle/devicenameservice.h>
class CUSBBulkOnlyMassStorageDevice : public CDevice {
public:
	unsigned GetOpticalBlockCount ();
	unsigned GetOpticalMediaGeneration ();
	int ReadOpticalTOC (void *, unsigned);
	boolean ReadOpticalAudio (void *, u32, unsigned);
	boolean ReadOpticalBlocks (void *, u32, unsigned);
};
EOF
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Wpedantic -Werror \
    -Ibuild/usb-cdrom -o build/usb_cdrom_test scripts/hostcheck/usb_cdrom_test.cpp
./build/usb_cdrom_test
python3 scripts/hostcheck/gen-usb-cdrom-media.py
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/usb_cdrom_transport_test scripts/hostcheck/usb_cdrom_transport_test.cpp
./build/usb_cdrom_transport_test
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/usb_cdrom_media_test scripts/hostcheck/usb_cdrom_media_test.cpp
./build/usb_cdrom_media_test
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -Isrc/platform -o build/usb_cdrom_audio_test scripts/hostcheck/usb_cdrom_audio_test.cpp
./build/usb_cdrom_audio_test
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/mount_directory_test scripts/hostcheck/mount_directory_test.cpp
./build/mount_directory_test
