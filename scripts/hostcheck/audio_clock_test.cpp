// Exercise the real mixer callback under the libretro drain-all contract.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>
#define SDL_LockAudio()
#define SDL_UnlockAudio()
constexpr unsigned TICK_MASK = (1u << 24) - 1;
#define __circle__ 1
using Bit16s = int16_t;
using Uint8 = uint8_t;
using Bitu = uintptr_t;
using Bits = intptr_t;
using Bit64u = uint64_t;
#define INLINE inline
constexpr int MAX_AUDIO = 32767, MIN_AUDIO = -32768;
static Bit64u s_CircleClippedSamples = 0;
constexpr unsigned MIXER_BUFSIZE = 16384, MIXER_BUFMASK = MIXER_BUFSIZE-1;
constexpr unsigned MIXER_SSIZE = 4, MIXER_VOLSHIFT = 13, TICK_SHIFT = 24;
constexpr unsigned INDEX_SHIFT_LOCAL = 14;
struct MixerChannel { Bitu done = 0; MixerChannel *next = nullptr; };
struct {
	Bitu freq = 44100, done = 0, needed = 0, min_needed = 882, max_needed = 4096;
	Bitu tick_add = (uint64_t(44100) << TICK_SHIFT)/1000, pos = 0, tick_counter = 0;
	int work[MIXER_BUFSIZE][2] {};
	MixerChannel *channels = nullptr;
} mixer;
static bool irqImportant = false;
[[maybe_unused]] static bool Mixer_irq_important() { return irqImportant; }
static Bitu calc_tickadd(Bitu rate) { return (uint64_t(rate) << TICK_SHIFT)/1000; }
static uint64_t produced = 0;
static std::vector<Bit16s> submitted;
static void BareAudioQueue(const Bit16s *pcm, unsigned frames) {
	submitted.insert(submitted.end(), pcm, pcm + frames*2);
}
static void MIXER_MixData(Bitu needed) {
	for (Bitu i = mixer.done; i < needed; ++i) {
		const auto pos = (mixer.pos + i) & MIXER_BUFMASK;
		mixer.work[pos][0] = int(produced++ % 30000) << MIXER_VOLSHIFT;
		mixer.work[pos][1] = -mixer.work[pos][0];
	}
	mixer.done = needed;
}
#ifndef AUDIO_MIXER_INCLUDE
#define AUDIO_MIXER_INCLUDE "../../build/audio-clock-mixer.inc"
#endif
#include AUDIO_MIXER_INCLUDE

int main() {
	assert(MIXER_CLIP(32767) == 32767 && MIXER_CLIP(-32768) == -32768);
	assert(s_CircleClippedSamples == 0);
	assert(MIXER_CLIP(40000) == 32767 && MIXER_CLIP(-40000) == -32768);
	assert(s_CircleClippedSamples == 2);
	s_CircleClippedSamples = 0;
	for (unsigned frequency : {44100u, 48000u}) {
		mixer.freq = frequency;
		mixer.min_needed = frequency/50;
		mixer.tick_add = calc_tickadd(frequency);
		uint64_t total = 0, remainder = 0;
		unsigned occupied = 0, discarded = 0;
		// 20 seconds of 10 ms emulator frames, with a 120 ms hardware queue.
		for (unsigned frame = 0; frame < 2000; ++frame) {
			const uint64_t ticks = remainder + uint64_t(mixer.tick_add) * 10;
			const unsigned generated = unsigned(ticks >> TICK_SHIFT);
			remainder = ticks & ((1u << TICK_SHIFT)-1);
			mixer.done = generated;
			mixer.needed = generated + 44;
			for (unsigned i = 0; i < generated; ++i) {
				const unsigned index = (mixer.pos + i) & MIXER_BUFMASK;
				mixer.work[index][0] = int((total + i) % 30000) * (1 << MIXER_VOLSHIFT);
				mixer.work[index][1] = -mixer.work[index][0];
			}
			std::vector<Bit16s> pcm(generated*2);
			MIXER_CallBack(nullptr, reinterpret_cast<Uint8 *>(pcm.data()), generated*4);
			assert(mixer.done == 0);
			assert(mixer.tick_add == calc_tickadd(frequency));
			for (unsigned i = 0; i < generated; ++i) {
				assert(pcm[i*2] == int((total+i)%30000));
				assert(pcm[i*2+1] == -int((total+i)%30000));
			}
			total += generated;
			const unsigned consumed = frequency/100;
			occupied = occupied > consumed ? occupied - consumed : 0;
			const unsigned capacity = frequency*120/1000;
			if (occupied + generated > capacity) discarded += occupied + generated-capacity;
			occupied = occupied + generated > capacity ? capacity : occupied + generated;
		}
		assert(total <= uint64_t(frequency)*20 && total + 2 >= uint64_t(frequency)*20);
		assert(discarded == 0);
	}
	assert(s_CircleClippedSamples == 0);
	for (unsigned frequency : {44100u, 48000u}) {
		mixer = {};
		mixer.freq = frequency;
		mixer.tick_add = calc_tickadd(frequency);
		produced = 0;
		submitted.clear();
		unsigned lastSubmission = 0;
		// No frontend/video upload for two seconds. Real mixer ticks must
		// continue submitting in <=11 ms chunks, retaining the final tail.
		for (unsigned tick = 0; tick < 2000; ++tick) {
			const auto oldSize = submitted.size();
			MIXER_Mix();
			if (submitted.size() != oldSize) lastSubmission = tick;
			assert(tick - lastSubmission <= 11);
			assert(mixer.done < frequency/100);
		}
		assert(submitted.size()/2 + mixer.done == produced);
		assert(produced >= frequency*2 - frequency/1000 - 1 && produced <= frequency*2);
		// The frontend drains only the final tail, without repeating samples.
		std::vector<Bit16s> tail(mixer.done*2);
		MIXER_CallBack(nullptr, reinterpret_cast<Uint8 *>(tail.data()), int(tail.size()*2));
		submitted.insert(submitted.end(), tail.begin(), tail.end());
		assert(submitted.size()/2 == produced && mixer.done == 0);
		for (size_t i = 0; i < submitted.size()/2; ++i) {
			assert(submitted[i*2] == int(i%30000));
			assert(submitted[i*2+1] == -int(i%30000));
		}
	}
	mixer.done = 0;
	std::vector<Bit16s> empty(20, 1234);
	MIXER_CallBack(nullptr, reinterpret_cast<Uint8 *>(empty.data()), 40);
	for (auto sample : empty) assert(sample == 0);
	MIXER_CallBack(nullptr, nullptr, 0);
	irqImportant = true;
	mixer.done = mixer.needed = 10;
	MIXER_CallBack(nullptr, reinterpret_cast<Uint8 *>(empty.data()), 40);
	assert(mixer.done == 0 && mixer.tick_add == calc_tickadd(mixer.freq));
	std::puts("Audio clock: PCM continuity, 44.1/48 kHz rates, subframe submission and final tail pass");
}
