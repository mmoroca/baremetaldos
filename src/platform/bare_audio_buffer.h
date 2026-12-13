// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BARE_AUDIO_BUFFER_H
#define BARE_AUDIO_BUFFER_H
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace bare_audio {
class BufferedOutput {
public:
	static constexpr unsigned Capacity = 16384;
	void Reset(unsigned rate) { head = count = 0; target = rate * 80 / 1000; primed = false; written = dropped = 0; }
	// Priming is only for startup. An empty Circle queue may still have DMA
	// buffers playing; never withhold fresh samples while collecting a refill.
	template<class Write> void Pump(Write write) { Flush(write); }
	template<class Write> void Queue(const int16_t *samples, unsigned frames, Write write)
	{
		Pump(write);
		while (frames) {
			const unsigned tail = (head + count) % Capacity;
			const unsigned copy = std::min(frames, std::min(Capacity - count, Capacity - tail));
			if (copy == 0) { dropped += frames; return; }
			std::memcpy(data + tail*2, samples, copy*4);
			count += copy; samples += copy*2; frames -= copy;
			Flush(write);
		}
	}
	unsigned Pending() const { return count; }
	uint64_t Written() const { return written; }
	uint64_t Dropped() const { return dropped; }
private:
	template<class Write> void Flush(Write write)
	{
		if (!primed) {
			if (count < target) return;
			primed = true;
		}
		while (count) {
			const unsigned contiguous = std::min(count, Capacity - head);
			const int bytes = write(data + head*2, contiguous*4);
			if (bytes <= 0) break;
			const unsigned accepted = std::min(contiguous, unsigned(bytes)/4);
			if (accepted == 0) break;
			head = (head + accepted) % Capacity;
			count -= accepted;
			written += accepted;
		}
	}
	int16_t data[Capacity*2] {};
	unsigned head = 0, count = 0, target = 3528;
	bool primed = false;
	uint64_t written = 0, dropped = 0;
};
}
#endif
