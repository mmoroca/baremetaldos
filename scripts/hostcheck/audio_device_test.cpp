#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>
#include "../../src/platform/bare_audio_device.h"

class FakeDevice {
public:
	explicit FakeDevice(unsigned channels) : channels(channels) {}
	virtual ~FakeDevice() = default;
	unsigned queued = 0;
	unsigned GetHWTXChannels() const { return channels; }
	unsigned GetQueueFramesAvail() const { return queued; }
	template<class T> void Refill(T *buffer, unsigned words) { GetChunk(buffer, words); }
protected:
	virtual unsigned GetChunk(int16_t *buffer, unsigned words) { return Consume(buffer, words); }
	virtual unsigned GetChunk(uint32_t *buffer, unsigned words) { return Consume(buffer, words); }
private:
	template<class T> unsigned Consume(T *buffer, unsigned words) {
		std::fill(buffer, buffer + words, T(0));
		queued -= std::min(queued, words/channels);
		return words;
	}
	unsigned channels;
};
int main() {
	bare_audio::DmaStats stats;
	bare_audio::MonitoredDevice<FakeDevice> device(stats, 2u);
	std::vector<uint32_t> hdmi(3072);
	std::vector<int16_t> pcm(3072);
	device.Refill(hdmi.data(), hdmi.size());
	assert(stats.Underruns() == 0); // silent DMA before the first input
	stats.Enable();
	device.queued = 1536;
	device.Refill(hdmi.data(), hdmi.size());
	assert(device.queued == 0 && stats.Underruns() == 0); // all audio now in DMA
	device.queued = 1536;
	device.Refill(pcm.data(), pcm.size());
	assert(stats.Underruns() == 0);
	device.queued = 500;
	device.Refill(hdmi.data(), hdmi.size());
	assert(stats.Underruns() == 1 && stats.Missing() == 1036);
	device.Refill(pcm.data(), pcm.size());
	assert(stats.Underruns() == 2 && stats.Missing() == 2572);
	stats.Reset();
	device.Refill(hdmi.data(), hdmi.size());
	assert(stats.Underruns() == 0 && stats.Missing() == 0);
	std::puts("Audio DMA diagnostics: actual short refills, both sample widths, startup and empty-queue distinction pass");
}
