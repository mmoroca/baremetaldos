// input_test.cpp - host tests for src/platform/bare_hid_diff.h
//
// Verifies USB HID boot-keyboard edge detection, modifier ordering, lock-key
// LED toggling (Caps/Num/Scroll Lock) and rollover handling.

#include <cstdio>
#include <cstdint>
#include <vector>

#include "bare_hid_diff.h"

static unsigned s_nFailures = 0;

static void Expect (bool bCond, const char *pWhat)
{
	if (!bCond)
	{
		std::printf ("  FALLO  %s\n", pWhat);
		s_nFailures++;
	}
	else
	{
		std::printf ("  ok     %s\n", pWhat);
	}
}

struct TEvent
{
	bool bIsMod;
	uint8_t ucCode;
	bool bDown;
};

int main (void)
{
	bare_hid::TState State {};
	std::vector<TEvent> Events;
	std::vector<uint8_t> LedHistory;

	auto Feed = [&] (uint8_t ucMods, const uint8_t Keys[6]) {
		bare_hid::ProcessReport (
			State, ucMods, Keys,
			[&] (uint8_t ucMask, bool bDown) {
				Events.push_back (TEvent { true, ucMask, bDown });
			},
			[&] (uint8_t ucUsage, bool bDown) {
				Events.push_back (TEvent { false, ucUsage, bDown });
			},
			[&] (uint8_t ucLEDs) {
				LedHistory.push_back (ucLEDs);
			});
	};

	const uint8_t Empty[6] = { 0, 0, 0, 0, 0, 0 };

	// 1. CapsLock tap + held while another key changes: LED must toggle ONCE.
	std::printf ("CapsLock / NumLock bordes y LEDs\n");
	{
		const uint8_t CapsOnly[6] = { bare_hid::USAGE_CAPSLOCK, 0, 0, 0, 0, 0 };
		const uint8_t CapsPlusA[6] = { bare_hid::USAGE_CAPSLOCK, 0x04, 0, 0, 0, 0 };
		Feed (0, CapsOnly);
		Feed (0, CapsPlusA);
		Feed (0, CapsOnly);
		Feed (0, Empty);

		Expect (LedHistory.size () == 1 && LedHistory[0] == bare_hid::LED_CAPSLOCK,
			"CapsLock toggled LED exactly once despite concurrent key press/release");

		unsigned nCapsDown = 0, nCapsUp = 0;
		for (const auto &E : Events)
		{
			if (!E.bIsMod && E.ucCode == bare_hid::USAGE_CAPSLOCK)
			{
				if (E.bDown) nCapsDown++;
				else         nCapsUp++;
			}
		}
		Expect (nCapsDown == 1 && nCapsUp == 1,
			"CapsLock emitted exactly 1 make and 1 break (no duplicate presses)");
	}

	// 2. NumLock toggle ON then OFF.
	{
		Events.clear ();
		LedHistory.clear ();
		const uint8_t NumOnly[6] = { bare_hid::USAGE_NUMLOCK, 0, 0, 0, 0, 0 };
		Feed (0, NumOnly);
		Feed (0, Empty);
		Feed (0, NumOnly);
		Feed (0, Empty);

		Expect (LedHistory.size () == 2
			&& LedHistory[0] == (bare_hid::LED_CAPSLOCK | bare_hid::LED_NUMLOCK)
			&& LedHistory[1] == bare_hid::LED_CAPSLOCK,
			"NumLock toggles on and off without disturbing CapsLock LED");
	}

	// 3. Modifier + key arriving in the SAME HID report: modifier MUST come first.
	std::printf ("orden de modificadores y rollover\n");
	{
		Events.clear ();
		const uint8_t KeyA[6] = { 0x04, 0, 0, 0, 0, 0 };
		Feed (bare_hid::MOD_LSHIFT, KeyA);

		Expect (Events.size () == 2
			&& Events[0].bIsMod && Events[0].ucCode == bare_hid::MOD_LSHIFT && Events[0].bDown
			&& !Events[1].bIsMod && Events[1].ucCode == 0x04 && Events[1].bDown,
			"Shift arriving with 'a' in one report is delivered BEFORE 'a'");

		// Rollover report must NOT spuriously release held 'a'.
		Events.clear ();
		const uint8_t Rollover[6] = { 0x01, 0x01, 0x01, 0x01, 0x01, 0x01 };
		Feed (bare_hid::MOD_LSHIFT, Rollover);
		Expect (Events.empty (), "HID rollover report does not release held keys");

		// Now release Shift and 'a'.
		Feed (0, Empty);
		Expect (Events.size () == 2
			&& Events[0].bIsMod && !Events[0].bDown
			&& !Events[1].bIsMod && Events[1].ucCode == 0x04 && !Events[1].bDown,
			"clean release after rollover");
	}

	// 4. Duplicate usage in the same HID report must emit 1 press and 1 release.
	std::printf ("duplicados en un mismo reporte HID\n");
	{
		Events.clear ();
		const uint8_t DupA[6] = { 0x04, 0x04, 0, 0, 0, 0 };
		Feed (0, DupA);
		Expect (Events.size () == 1
			&& !Events[0].bIsMod && Events[0].ucCode == 0x04 && Events[0].bDown,
			"duplicate usage in one report emits exactly 1 press");

		Events.clear ();
		Feed (0, Empty);
		Expect (Events.size () == 1
			&& !Events[0].bIsMod && Events[0].ucCode == 0x04 && !Events[0].bDown,
			"releasing duplicate usage emits exactly 1 release");
	}

	std::printf ("\n");
	if (s_nFailures != 0)
	{
		std::printf ("%u fallos\n", s_nFailures);
		return 1;
	}
	std::printf ("0 fallos\n");
	return 0;
}
