#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
core="${DOSBOX_DIR:-$PWD/third_party/dosbox-core}"
sh scripts/hostcheck/setup.sh > /dev/null
mkdir -p build
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -g -ffunction-sections -fdata-sections \
    -I src/platform -I scripts/hostcheck -I "$core/include" \
    -I "$core/libretro/src/fakesdl/SDL" \
    -o build/ne2000_test scripts/hostcheck/ne2000_test.cpp -Wl,--gc-sections
./build/ne2000_test
python3 scripts/hostcheck/gen-ne2000-link.py
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/ne2000_link_test scripts/hostcheck/ne2000_link_test.cpp
./build/ne2000_link_test
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/ne2000_subsystem_test scripts/hostcheck/ne2000_subsystem_test.cpp
./build/ne2000_subsystem_test
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/ne2000_backend_test scripts/hostcheck/ne2000_backend_test.cpp
./build/ne2000_backend_test
