//
// bare_hid_diff.h
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// BM-DOS - pure USB HID boot-keyboard report differ (edge detection, modifier
// ordering, rollover guard, lock-key LED tracking).
//
// Why this is a Circle-free header:
//   The old KeyStatusHandler() in bare_input.cpp had three subtle bugs that
//   survived on hardware until tested together:
//     1. The press loop never checked whether a usage was already in
//        s_LastKeys[], so holding one key while pressing/releasing another
//        re-delivered the held key and double-toggled Caps/Num/Scroll LEDs.
//     2. Modifiers were delivered *after* the key array, so a single HID
//        report carrying both Shift/Ctrl and a key delivered the key with
//        stale modifiers.
//     3. Rollover error reports (0x01 in all 6 slots) falsely released every
//        held key.
//   Keeping the report differ free of Circle lets `make check-input` verify
//   every sequence deterministically on the host.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#ifndef BARE_HID_DIFF_H
#define BARE_HID_DIFF_H

#include <cstdint>

namespace bare_hid
{

// USB HID boot-protocol modifier bits (HID 1.11 section 8.3).
constexpr uint8_t MOD_LCTRL  = 0x01;
constexpr uint8_t MOD_LSHIFT = 0x02;
constexpr uint8_t MOD_LALT   = 0x04;
constexpr uint8_t MOD_LGUI   = 0x08;
constexpr uint8_t MOD_RCTRL  = 0x10;
constexpr uint8_t MOD_RSHIFT = 0x20;
constexpr uint8_t MOD_RALT   = 0x40;
constexpr uint8_t MOD_RGUI   = 0x80;

// USB HID keyboard LED bits (SetLEDs argument in Circle).
constexpr uint8_t LED_NUMLOCK    = 0x01;
constexpr uint8_t LED_CAPSLOCK   = 0x02;
constexpr uint8_t LED_SCROLLLOCK = 0x04;

// USB HID keyboard page 0x07 usage IDs for the three lock keys.
constexpr uint8_t USAGE_CAPSLOCK   = 0x39;
constexpr uint8_t USAGE_SCROLLLOCK = 0x47;
constexpr uint8_t USAGE_NUMLOCK    = 0x53;

// Usages 0x00..0x03 are reserved (NoEvent, ErrorRollOver, POSTFail, ErrorUndefined).
constexpr uint8_t USAGE_FIRST_KEY = 0x04;
constexpr uint8_t USAGE_ROLLOVER  = 0x01;

struct TState
{
	uint8_t ucModifiers = 0;
	uint8_t LastKeys[6] = { 0, 0, 0, 0, 0, 0 };
	uint8_t ucLEDs = 0;
};

inline bool ContainsUsage (const uint8_t Keys[6], uint8_t ucUsage)
{
	for (unsigned i = 0; i < 6; i++)
	{
		if (Keys[i] == ucUsage)
		{
			return true;
		}
	}
	return false;
}

/// \brief Process one 7-byte USB HID boot keyboard report (modifiers + 6 keys).
///
/// Emits strictly state *transitions* in deterministic order:
///   1. Changed modifier bits (so keys in the same report see fresh modifiers).
///   2. Released keys (in Previous but absent from RawKeys).
///   3. Newly pressed keys (in RawKeys but absent from Previous), plus LED
///      toggle notifications strictly on the rising edge of lock keys.
///
/// Rollover error reports (RawKeys[0] == 0x01) are ignored so held keys stay
/// down instead of being spuriously released.
template <typename TModCb, typename TKeyCb, typename TLedCb>
inline void ProcessReport (TState &State, uint8_t ucModifiers, const uint8_t RawKeys[6],
			   TModCb &&OnModifier, TKeyCb &&OnKey, TLedCb &&OnLedChange)
{
	// 1. Modifier transitions first (always valid even if key array rolled over).
	const uint8_t ucChangedMods = static_cast<uint8_t> (State.ucModifiers ^ ucModifiers);
	if (ucChangedMods != 0)
	{
		for (unsigned nBit = 0; nBit < 8; nBit++)
		{
			const uint8_t ucMask = static_cast<uint8_t> (1u << nBit);
			if ((ucChangedMods & ucMask) != 0)
			{
				OnModifier (ucMask, (ucModifiers & ucMask) != 0);
			}
		}
		State.ucModifiers = ucModifiers;
	}

	// USB HID phantom/rollover report: keep LastKeys[] intact.
	if (RawKeys[0] == USAGE_ROLLOVER)
	{
		return;
	}

	// 2. Releases: usages that were down in LastKeys[] and are no longer down.
	for (unsigned i = 0; i < 6; i++)
	{
		const uint8_t ucOld = State.LastKeys[i];
		if (ucOld < USAGE_FIRST_KEY)
		{
			continue;
		}
		if (!ContainsUsage (RawKeys, ucOld))
		{
			OnKey (ucOld, false);
		}
	}

	// 3. Presses: usages that are newly down (not present in LastKeys[]).
	uint8_t ucNewLEDs = State.ucLEDs;
	for (unsigned i = 0; i < 6; i++)
	{
		const uint8_t ucNew = RawKeys[i];
		if (ucNew < USAGE_FIRST_KEY)
		{
			continue;
		}
		// Deduplicate within the same report too (defensive against buggy keyboards).
		bool bDupInReport = false;
		for (unsigned k = 0; k < i; k++)
		{
			if (RawKeys[k] == ucNew)
			{
				bDupInReport = true;
				break;
			}
		}
		if (bDupInReport || ContainsUsage (State.LastKeys, ucNew))
		{
			continue;
		}

		OnKey (ucNew, true);

		if (ucNew == USAGE_CAPSLOCK)
		{
			ucNewLEDs ^= LED_CAPSLOCK;
		}
		else if (ucNew == USAGE_NUMLOCK)
		{
			ucNewLEDs ^= LED_NUMLOCK;
		}
		else if (ucNew == USAGE_SCROLLLOCK)
		{
			ucNewLEDs ^= LED_SCROLLLOCK;
		}
	}

	if (ucNewLEDs != State.ucLEDs)
	{
		State.ucLEDs = ucNewLEDs;
		OnLedChange (State.ucLEDs);
	}

	// Store deduplicated valid usages in LastKeys[] so a buggy keyboard
	// reporting the same usage in two slots never emits two release events.
	unsigned nOut = 0;
	for (unsigned i = 0; i < 6; i++)
	{
		const uint8_t ucKey = RawKeys[i];
		if (ucKey < USAGE_FIRST_KEY)
		{
			continue;
		}
		bool bSeen = false;
		for (unsigned k = 0; k < nOut; k++)
		{
			if (State.LastKeys[k] == ucKey)
			{
				bSeen = true;
				break;
			}
		}
		if (!bSeen)
		{
			State.LastKeys[nOut++] = ucKey;
		}
	}
	while (nOut < 6)
	{
		State.LastKeys[nOut++] = 0;
	}
}

} // namespace bare_hid

#endif
