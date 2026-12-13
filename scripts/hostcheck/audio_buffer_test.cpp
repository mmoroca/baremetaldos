#include <cassert>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <vector>
#include "../../src/platform/bare_audio_buffer.h"

struct Hardware {
	unsigned capacity = 5292, maxWrite = 100000;
	std::deque<int16_t> queued;
	std::vector<int16_t> played;
	unsigned Frames() const { return unsigned(queued.size()/2); }
	int Write(const int16_t *samples, unsigned bytes) {
		const unsigned n = std::min(bytes/4, std::min(capacity-Frames(), maxWrite));
		queued.insert(queued.end(), samples, samples+n*2);
		return int(n*4);
	}
	void Consume(unsigned n) {
		while (n-- && !queued.empty()) {
			played.push_back(queued.front()); queued.pop_front();
			played.push_back(queued.front()); queued.pop_front();
		}
	}
};
int main() {
	bare_audio::BufferedOutput output;
	output.Reset(44100);
	Hardware hw;
	auto write = [&](const int16_t *p, unsigned bytes) { return hw.Write(p, bytes); };
	std::vector<int16_t> expected;
	unsigned generated = 0;
	// 10 ms emulator batches, with occasional 40 ms production delays.
	for (unsigned call = 0; call < 200; ++call) {
		unsigned frames = 441;
		if (call % 20 == 19) frames = 1764;
		if (output.Written()) assert(hw.Frames() >= frames); // no gap during the delay
		hw.Consume(frames);
		std::vector<int16_t> pcm(frames*2);
		for (unsigned i = 0; i < frames; ++i) {
			pcm[i*2] = int16_t((generated+i)%30000); pcm[i*2+1] = -pcm[i*2];
		}
		generated += frames;
		expected.insert(expected.end(), pcm.begin(), pcm.end());
		output.Queue(pcm.data(), frames, write);
		if (generated < 3528) assert(hw.Frames() == 0); // genuine startup prebuffer
	}
	assert(output.Dropped() == 0);
	while (output.Pending() || hw.Frames()) {
		hw.Consume(441);
		output.Pump(write);
	}
	assert(hw.played == expected);
	// Full/partial device writes preserve every frame in order, never wait.
	output.Reset(44100); hw = {};
	hw.capacity = 1000; hw.maxWrite = 317;
	std::vector<int16_t> pcm(10000);
	for (unsigned i = 0; i < pcm.size(); ++i) pcm[i] = int16_t(i);
	output.Queue(pcm.data(), 5000, write);
	assert(hw.Frames() == 1000 && output.Pending() == 4000);
	while (output.Pending() || hw.Frames()) {
		hw.Consume(250); output.Pump(write);
	}
	assert(hw.played == pcm && output.Dropped() == 0);
	// Even an empty queue must accept the next small batch immediately: data
	// may still be playing from DMA. Re-priming here creates periodic gaps.
	const int16_t next[2] = {123, -123};
	output.Queue(next, 1, write);
	assert(hw.Frames() == 1 && output.Pending() == 0);
	assert(hw.queued.front() == 123);
	// A permanently full device stays bounded.
	output.Reset(44100); hw = {}; hw.maxWrite = 0;
	pcm.assign(40000, 1);
	output.Queue(pcm.data(), 20000, write);
	assert(output.Pending() == bare_audio::BufferedOutput::Capacity);
	assert(output.Dropped() == 20000 - bare_audio::BufferedOutput::Capacity);
	std::puts("Audio buffer: prefill, jitter, partial writes, ordering, recovery and bounded overflow pass");
}
