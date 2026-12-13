#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
circle="${CIRCLEHOME:-third_party/circle-stdlib/libs/circle}"
mkdir -p build/usb-disk/include/circle
ln -sfn "$(cd "$circle/addon/fatfs" && pwd)" build/usb-disk/include/fatfs
cat > build/usb-disk/include/circle/types.h <<'EOF'
#pragma once
#include <cstdint>
using u8 = uint8_t; using u64 = uint64_t; using uintptr = uintptr_t;
using boolean = bool;
constexpr bool TRUE = true;
EOF
cat > build/usb-disk/include/circle/util.h <<'EOF'
#pragma once
#include <cstring>
EOF
cat > build/usb-disk/include/circle/device.h <<'EOF'
#pragma once
#include <circle/types.h>
#include <cstddef>
#include <memory>
#include <vector>
class CDevice {
public:
 using Handler = void(CDevice *, void *);
 struct Registration { Handler *handler; void *context; bool active = true; };
 using TRegistrationHandle = void *;
 std::vector<std::unique_ptr<Registration>> registrations;
 virtual ~CDevice() { RemoveDevice(); }
 virtual int Read(void *, size_t) = 0;
 virtual int Write(const void *, size_t) = 0;
 virtual u64 Seek(u64) = 0;
 virtual u64 GetSize() const = 0;
 virtual int IOCtl(unsigned long, void *) = 0;
 virtual bool RemoveDevice() {
  for (auto i = registrations.rbegin(); i != registrations.rend(); ++i)
   if ((*i)->active) { (*i)->active = false; (*i)->handler(this, (*i)->context); }
  return true;
 }
 TRegistrationHandle RegisterRemovedHandler(Handler *handler, void *context) {
  registrations.push_back(std::make_unique<Registration>(Registration{handler, context}));
  return registrations.back().get();
 }
 void UnregisterRemovedHandler(TRegistrationHandle handle) { static_cast<Registration *>(handle)->active = false; }
};
#define DEVICE_IOCTL_SYNC 0x10001U
EOF
cat > build/usb-disk/include/circle/devicenameservice.h <<'EOF'
#pragma once
#include <circle/device.h>
class CDeviceNameService {
public:
 static CDeviceNameService *Get();
 CDevice *GetDevice(const char *, boolean);
 CDevice *GetDevice(const char *, unsigned, boolean);
};
EOF
python3 scripts/hostcheck/gen-usb-disk.py
cc -std=c99 -O1 -c "$circle/addon/fatfs/ff.c" -o build/usb-disk/ff.o
cc -std=c99 -O1 -c "$circle/addon/fatfs/ffunicode.c" -o build/usb-disk/ffunicode.o
"${HOST_CXX:-g++}" -std=gnu++23 -O1 -Wall -Wextra -Werror -Wno-unused-parameter \
 -Ibuild/usb-disk/include -Isrc/platform \
 scripts/hostcheck/usb_disk_test.cpp src/platform/bare_usb_disk.cpp \
 src/platform/bare_freespace.cpp "$circle/addon/fatfs/diskio.cpp" \
 build/usb-disk/ff.o build/usb-disk/ffunicode.o -o build/usb_disk_test
./build/usb_disk_test
