//
// bare_audio.cpp
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// BM-DOS - audio backend.
//
// DOSBox-core mixes its own audio (SB, Adlib, PC speaker, and optionally
// MT-32) and hands us finished 16-bit signed stereo blocks through the
// libretro audio batch callback.  We push those into a Circle sound device.
//
// Audio submission never waits for the cooperative emulator task. An 80 ms
// prebuffer absorbs short USB/SD delays, and partial hardware writes retain
// their tails in a bounded software FIFO. The mixer uses the hardware rate.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#include "bare_env.h"
#include "bare_audio_activity.h"
#include "bare_audio_buffer.h"
#include "bare_audio_device.h"

#include <circle/interrupt.h>
#include <circle/logger.h>
#include <circle/sound/hdmisoundbasedevice.h>
#include <circle/sound/i2ssoundbasedevice.h>
#include <circle/sound/pwmsoundbasedevice.h>
#include <circle/sound/soundbasedevice.h>
#include <circle/timer.h>
#include <circle/util.h>

static const char FromAudio[] = "audio";

namespace {

CSoundBaseDevice *s_pSound = nullptr;

// Which device won, by the name given in the list below.  Reported in the boot
// log and printed in the status panel: "there is no sound" has three very
// different causes (no device started, HDMI with a silent display, jack with
// nothing plugged in) and this is the number that tells them apart.
const char *s_pDeviceName = "none";

// Audio traffic, kept so the frame loop can *prove* the queue drains instead of
// guessing.  s_nDroppedFrames is the interesting one: non-zero means the device
// is not keeping up, which is audible but harmless now that queueing never
// blocks - and it is also the number that would justify a bigger queue or a
// mixer rate that matches the device.
u64 s_nQueuedFrames = 0;
u64 s_nDroppedFrames = 0;
u64 s_nLastDrainMicros = 0;
bare_audio::PcmActivity s_Activity;
bare_audio::BufferedOutput s_Output;
bare_audio::DmaStats s_DmaStats;
u64 s_nLastInputMicros = 0;
u64 s_nMaxInputGapMicros = 0;

// How much audio we let Circle queue ahead, in milliseconds.  Too small and
// a long emulated frame underruns (clicks); too large and the sound lags the
// picture.  120 ms is a compromise that survives the slow interpreter core.
constexpr unsigned QueueMsecs = 120;

// HDMI needs chunk sizes that are a multiple of 384 words (stereo samples).
constexpr unsigned ChunkSize = 384 * 8;

// Stop DMA asynchronously and wait (bounded) until IsActive() clears before
// deleting the device.  Circle's CDMASoundBuffers destructor asserts that the
// DMA state is neither Running nor Cancelled, so calling delete right after
// Cancel() panics on PWM/I2S (and active HDMI) right before SD card flush.
void StopAndDeleteDevice (CSoundBaseDevice *pDevice, const char *pName)
{
	if (pDevice == nullptr)
	{
		return;
	}

	pDevice->Cancel ();

	const u64 nDeadline = BareMicros () + 250000ULL;
	while (pDevice->IsActive () && BareMicros () < nDeadline)
	{
		CTimer::SimpleMsDelay (1);
	}

	if (!pDevice->IsActive ())
	{
		delete pDevice;
	}
	else
	{
		CLogger::Get ()->Write (FromAudio, LogWarning,
					"%s: still active after cancel, skipping delete",
					pName);
	}
}

// Take the first device that can actually be started, not the first that can
// be constructed.  An HDMI device on a display with no audio path constructs
// happily and then never leaves silence, so the test has to be Start().
void TryDevice (CSoundBaseDevice *pDevice, const char *pName)
{
	if (pDevice == nullptr)
	{
		return;
	}

	if (s_pSound != nullptr)
	{
		delete pDevice;
		return;
	}

	if (!pDevice->AllocateQueue (QueueMsecs))
	{
		CLogger::Get ()->Write (FromAudio, LogWarning,
					"%s: cannot allocate queue", pName);
		delete pDevice;
		return;
	}

	pDevice->SetWriteFormat (SoundFormatSigned16, 2);

	if (!pDevice->Start ())
	{
		CLogger::Get ()->Write (FromAudio, LogWarning,
					"%s: cannot start", pName);
		StopAndDeleteDevice (pDevice, pName);
		return;
	}

	s_pSound = pDevice;
	s_pDeviceName = pName;

	CLogger::Get ()->Write (FromAudio, LogNotice, "Using %s", pName);
}

} // namespace

boolean BareAudioInit (unsigned nSampleRate, CInterruptSystem *pInterrupt)
{
	s_pSound = nullptr;
	s_Activity = {};
	s_Output.Reset (nSampleRate);
	s_DmaStats.Reset ();
	s_nLastInputMicros = s_nMaxInputGapMicros = 0;
	s_nQueuedFrames = s_nDroppedFrames = s_nLastDrainMicros = 0;

	// Device priority, and it is a decision rather than a default: HDMI first
	// (it is what the board is plugged into nine times out of ten), then the
	// 3.5 mm jack through PWM, then I2S.  PWM before I2S because PWM is what
	// the jack physically is on a Pi 4 and because it needs no configuration;
	// I2S is only useful with a HAT or an external DAC, so it goes last.
	//
	// Choosing by "which one constructs without throwing" has a hole in it, and
	// it is worth knowing exactly how big: on a Pi 4, the PWM device constructs
	// fine whether or not anything is plugged into the jack, and the HDMI
	// device constructs fine whether or not the display has speakers - but
	// its Start() is honest.  Circle's CHDMISoundBaseDevice::Start() checks the
	// RAM packet config register and fails (with the log line "Requires HDMI
	// display with audio support") when the display does not announce audio.
	// So the list is tried in order and the *first device that actually
	// starts* wins: a constructor is not a device, a Start() is.
	//
	// What this cannot detect: an HDMI display that announces audio and has no
	// speakers (quite common on monitors - they pass the audio through to
	// nothing).  If that is your setup, sound is being sent and not heard.
	// To force the jack instead, move the PWM line above the HDMI line and
	// rebuild; there is no runtime setting for it because there is nothing to
	// query.
	// Construct each fallback device lazily only if earlier ones failed:
	// CPWMSoundBaseDevice and CI2SSoundBaseDevice configure GPIO pins and
	// clocks in their constructors, so creating them when HDMI already won
	// touches hardware we do not intend to use.
#if BARE_AUDIO_DEVICE == 1
	// Forced from the Makefile: make AUDIO_DEVICE=pwm.  There is no runtime
	// switch because there is nothing to query: a display can announce audio
	// it cannot play, and a jack can be empty.
	TryDevice (new bare_audio::MonitoredDevice<CPWMSoundBaseDevice> (s_DmaStats, pInterrupt, nSampleRate, ChunkSize),
		   "PWM (jack, forced)");
	if (s_pSound == nullptr)
	{
		TryDevice (new bare_audio::MonitoredDevice<CHDMISoundBaseDevice> (s_DmaStats, pInterrupt, nSampleRate, ChunkSize), "HDMI");
	}
	if (s_pSound == nullptr)
	{
		TryDevice (new bare_audio::MonitoredDevice<CI2SSoundBaseDevice> (s_DmaStats, pInterrupt, nSampleRate, ChunkSize, FALSE), "I2S");
	}
#else
	TryDevice (new bare_audio::MonitoredDevice<CHDMISoundBaseDevice> (s_DmaStats, pInterrupt, nSampleRate, ChunkSize),
		   "HDMI");
	if (s_pSound == nullptr)
	{
		TryDevice (new bare_audio::MonitoredDevice<CPWMSoundBaseDevice> (s_DmaStats, pInterrupt, nSampleRate, ChunkSize),
			   "PWM (jack)");
	}
	if (s_pSound == nullptr)
	{
		TryDevice (new bare_audio::MonitoredDevice<CI2SSoundBaseDevice> (s_DmaStats, pInterrupt, nSampleRate, ChunkSize, FALSE), "I2S");
	}
#endif

	if (s_pSound == nullptr)
	{
		CLogger::Get ()->Write (FromAudio, LogWarning,
					"No sound device could be started, running muted");
		return TRUE;		// audio is not required to boot DOS
	}

	CLogger::Get ()->Write (FromAudio, LogNotice,
				"%u Hz, %u ms queue, %u frames per chunk",
				nSampleRate, QueueMsecs, s_pSound->GetQueueSizeFrames ());

	return TRUE;
}

void BareAudioDeinit (void)
{
	if (s_pSound != nullptr)
	{
		StopAndDeleteDevice (s_pSound, s_pDeviceName);
		s_pSound = nullptr;
	}
}

namespace {
int WriteBufferedAudio (const int16_t *samples, unsigned bytes)
{
	const int result = s_pSound->Write (samples, bytes);
	if (result > 0) {
		s_nLastDrainMicros = BareMicros ();
		s_DmaStats.Enable ();
	}
	return result;
}
}

void BareAudioPump (void)
{
	if (s_pSound == nullptr) return;
	s_Output.Pump (WriteBufferedAudio);
	s_nQueuedFrames = s_Output.Written ();
}

void BareAudioQueue (const s16 *pFrames, unsigned nFrames)
{
	if (s_pSound == nullptr || pFrames == nullptr || nFrames == 0) {
		s_nDroppedFrames += static_cast<u64> (nFrames) * 2;
		return;
	}
	const u64 now = BareMicros ();
	s_Activity.Observe (pFrames, nFrames, now);
	if (s_nLastInputMicros != 0 && now - s_nLastInputMicros > s_nMaxInputGapMicros)
		s_nMaxInputGapMicros = now - s_nLastInputMicros;
	s_nLastInputMicros = now;
	s_Output.Queue (pFrames, nFrames, WriteBufferedAudio);
	s_nQueuedFrames = s_Output.Written ();
}

void BareAudioBufferStats (unsigned *pPendingFrames, u64 *pUnderruns, u64 *pMissingFrames, u64 *pMaxGapMicros)
{
	if (pPendingFrames) *pPendingFrames = s_Output.Pending ();
	if (pUnderruns) *pUnderruns = s_DmaStats.Underruns ();
	if (pMissingFrames) *pMissingFrames = s_DmaStats.Missing ();
	if (pMaxGapMicros) *pMaxGapMicros = s_nMaxInputGapMicros;
}

void BareAudioDrain (void)
{
	// Nothing to do any more.  This used to wait (bounded, but still waiting)
	// for the queue to empty at shutdown.  Since queueing never blocks, the
	// only thing a wait here can achieve is delaying the shutdown; the device
	// keeps playing what it already has while it is being deleted.
}

unsigned BareAudioQueueFrames (unsigned *pFree, unsigned *pSize)
{
	if (s_pSound == nullptr)
	{
		return 0;
	}

	const unsigned nSize = s_pSound->GetQueueSizeFrames ();
	// Circle's GetQueueFramesAvail() returns frames currently *queued* (occupied
	// for playback), not free slots — invert against queue size to report free.
	const unsigned nQueued = s_pSound->GetQueueFramesAvail ();

	if (pFree != nullptr)
	{
		*pFree = nSize > nQueued ? nSize - nQueued : 0;
	}

	if (pSize != nullptr)
	{
		*pSize = nSize;
	}

	return 1;
}

const char *BareAudioDeviceName (void)
{
	return s_pDeviceName;
}

boolean BareAudioRecentActivity (void)
{
	return s_Activity.Recent (BareMicros ());
}

u64 BareAudioDroppedSamples (void)
{
	return s_nDroppedFrames + s_Output.Dropped () * 2;
}

void BareAudioStats (u64 *pQueuedFrames, u64 *pDroppedFrames, u64 *pMicrosSinceWrite)
{
	if (pQueuedFrames != nullptr)
	{
		*pQueuedFrames = s_nQueuedFrames;
	}

	if (pDroppedFrames != nullptr)
	{
		*pDroppedFrames = BareAudioDroppedSamples ();
	}

	if (pMicrosSinceWrite != nullptr)
	{
		*pMicrosSinceWrite = s_nLastDrainMicros == 0
			? 0 : BareMicros () - s_nLastDrainMicros;
	}
}
