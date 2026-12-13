// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BARE_AUDIO_DEVICE_H
#define BARE_AUDIO_DEVICE_H
#include <atomic>
#include <cstdint>
#include <utility>

namespace bare_audio {
// Written by the DMA interrupt, sampled by the emulator task. Count only
// actual short DMA refills, not empty queues whose samples are already in DMA.
class DmaStats {
public:
	void Reset() { enabled = false; underruns = 0; missing = 0; }
	void Enable() { enabled.store(true, std::memory_order_relaxed); }
	void Observe(unsigned requested, unsigned queued)
	{
		if (queued < requested && enabled.load(std::memory_order_relaxed)) {
			underruns.fetch_add(1, std::memory_order_relaxed);
			missing.fetch_add(requested - queued, std::memory_order_relaxed);
		}
	}
	uint64_t Underruns() const { return underruns.load(std::memory_order_relaxed); }
	uint64_t Missing() const { return missing.load(std::memory_order_relaxed); }
private:
	std::atomic<bool> enabled {false};
	std::atomic<uint64_t> underruns {0}, missing {0};
};

template<class Device> class MonitoredDevice : public Device {
public:
	template<class... Args> MonitoredDevice(DmaStats &stats, Args&&... args)
		: Device(std::forward<Args>(args)...), stats(stats) {}
protected:
	unsigned GetChunk(int16_t *buffer, unsigned words) override
	{
		Observe(words);
		return Device::GetChunk(buffer, words);
	}
	unsigned GetChunk(uint32_t *buffer, unsigned words) override
	{
		Observe(words);
		return Device::GetChunk(buffer, words);
	}
private:
	void Observe(unsigned words)
	{
		stats.Observe(words / this->GetHWTXChannels(), this->GetQueueFramesAvail());
	}
	DmaStats &stats;
};
}
#endif
