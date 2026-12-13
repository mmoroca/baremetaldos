// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BARE_AUDIO_ACTIVITY_H
#define BARE_AUDIO_ACTIVITY_H
#include <cstdint>

namespace bare_audio {
class PcmActivity {
public:
	void Observe(const int16_t *samples, unsigned frames, uint64_t now)
	{
		for (unsigned i = 0; i < frames * 2; ++i) {
			if (samples[i] >= 16 || samples[i] <= -16) {
				lastSignal = now;
				seen = true;
				break;
			}
		}
	}
	bool Recent(uint64_t now) const { return seen && now - lastSignal < 1500000; }
private:
	uint64_t lastSignal = 0;
	bool seen = false;
};
}
#endif
