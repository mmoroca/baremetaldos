#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build
python3 - <<'PY'
import os
from pathlib import Path
root = Path(os.environ.get('DOSBOX_DIR', 'third_party/dosbox-core'))
source = (root / 'src/hardware/mixer.cpp').read_text()
start = source.index('MIXER_CallBack(void *')
end = source.index('\n}', start) + 2
clip_start = source.index('static INLINE Bit16s MIXER_CLIP(')
clip_end = source.index('\n}', clip_start) + 2
def function(name):
    start = source.index(name)
    return source[start:source.index('\n}', start) + 2]
Path('build/audio-clock-mixer.inc').write_text(source[clip_start:clip_end] + '\nvoid ' + source[start:end] + '\n' + function('static void CircleSubmitAudio(') + '\n' + function('static void MIXER_Mix(void)') + '\n')
PY
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/audio_clock_test scripts/hostcheck/audio_clock_test.cpp
./build/audio_clock_test
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/audio_activity_test scripts/hostcheck/audio_activity_test.cpp
./build/audio_activity_test
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/audio_buffer_test scripts/hostcheck/audio_buffer_test.cpp
./build/audio_buffer_test
"${HOST_CXX:-g++}" -std=gnu++23 -O0 -Wall -Wextra -Werror \
    -o build/audio_device_test scripts/hostcheck/audio_device_test.cpp
./build/audio_device_test
