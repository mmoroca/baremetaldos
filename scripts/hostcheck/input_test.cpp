// input_test.cpp - host tests for src/platform/bare_hid_diff.h
//
// Verifies USB HID boot-keyboard edge detection, modifier ordering, lock-key
// LED toggling (Caps/Num/Scroll Lock) and rollover handling.

#include <cstdio>
#include <cstdint>
#include <vector>

#include "bare_gamepad_map.h"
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

	// 5. Gamepad axis scaling & hat decoding (bare_gamepad_map.h).
	std::printf ("gamepad: escalado de ejes y hat\n");
	{
		using namespace bare_gamepad;
		Expect (ScaleAxis (127, 0, 255) == 0 && ScaleAxis (128, 0, 255) == 0,
			"[0..255] center values 127 and 128 sit cleanly at 0");
		Expect (ScaleAxis (0, 0, 255) == -AXIS_FULL && ScaleAxis (255, 0, 255) == AXIS_FULL,
			"[0..255] extremes map to -32767 / +32767");
		Expect (ScaleAxis (0, -32768, 32767) == 0
			&& ScaleAxis (-32768, -32768, 32767) == -AXIS_FULL
			&& ScaleAxis (32767, -32768, 32767) == AXIS_FULL,
			"signed 16-bit axis maps symmetrically");
		Expect (ScaleAxis (130, 0, 255) == 0 && ScaleAxis (125, 0, 255) == 0,
			"small center drift stays inside +/-2000 deadzone");
		Expect (ScaleAxis (0, 0, 2) == -AXIS_FULL && ScaleAxis (1, 0, 2) == 0
			&& ScaleAxis (2, 0, 2) == AXIS_FULL,
			"3-state digital axis [0..2] maps cleanly");
		Expect (ScaleAxis (5, 10, 10) == 0 && ScaleAxis (5, 20, 10) == 0,
			"invalid axis range returns 0 safely");

		int16_t hx = 0, hy = 0;
		DecodeHat (0, hx, hy);
		Expect (hx == 0 && hy == -AXIS_FULL, "hat 0 (N) -> (0, -32767)");
		DecodeHat (3, hx, hy);
		Expect (hx == AXIS_FULL && hy == AXIS_FULL, "hat 3 (SE) -> (+32767, +32767)");
		DecodeHat (6, hx, hy);
		Expect (hx == -AXIS_FULL && hy == 0, "hat 6 (W) -> (-32767, 0)");
		DecodeHat (8, hx, hy);
		Expect (hx == 0 && hy == 0, "hat 8 (center) -> (0, 0)");
	}

	// 6. Known gamepad (Xbox 6 axes, 19 buttons) in 2-axis and 4-axis modes.
	std::printf ("gamepad: mando conocido (Xbox) 2-axis y 4-axis\n");
	{
		using namespace bare_gamepad;
		TInput Xbox {};
		Xbox.bKnown = true;
		Xbox.nAxes = 6;
		for (unsigned i = 0; i < 4; i++)
		{
			Xbox.Axes[i] = { 128, 0, 255 };
		}
		Xbox.Axes[4] = { 0, 0, 255 };
		Xbox.Axes[5] = { 0, 0, 255 };
		Xbox.nButtons = 19;

		// Left stick deflected + A + RB + Select (Select must never fire).
		Xbox.Axes[0].nValue = 0;
		Xbox.Axes[1].nValue = 255;
		Xbox.Axes[2].nValue = 255;
		Xbox.nDigitalButtons = CIRCLE_BTN_A | CIRCLE_BTN_RB | CIRCLE_BTN_LT | CIRCLE_BTN_SELECT;

		const TOutput Out2 = MapGamepad (Xbox, false);
		Expect (Out2.Axis[0] == -AXIS_FULL && Out2.Axis[1] == AXIS_FULL,
			"Xbox 2-axis: left stick drives Axis[0..1]");
		Expect (Out2.Axis[2] == AXIS_FULL && Out2.Axis[3] == 0,
			"Xbox 2-axis: right stick drives Axis[2..3] for emulated mouse");
		Expect ((Out2.nRetroButtons & (1u << RETRO_BIT_B)) != 0
			&& (Out2.nRetroButtons & (1u << RETRO_BIT_R)) != 0
			&& (Out2.nRetroButtons & (1u << RETRO_BIT_L2)) != 0,
			"Xbox 2-axis: A->DOS Btn1, RB->mouse left, LT->mouse fast");
		Expect ((Out2.nRetroButtons & (1u << RETRO_BIT_SELECT)) == 0,
			"Xbox 2-axis: Select never emits RETRO_BIT_SELECT");

		// D-pad up while left stick is centered, then release -> must return to 0.
		Xbox.Axes[0].nValue = 128;
		Xbox.Axes[1].nValue = 128;
		Xbox.nDigitalButtons = CIRCLE_BTN_UP | CIRCLE_BTN_LEFT;
		const TOutput OutDpad = MapGamepad (Xbox, false);
		Expect (OutDpad.Axis[0] == -AXIS_FULL && OutDpad.Axis[1] == -AXIS_FULL,
			"Xbox D-pad folds onto left stick when centered");
		Xbox.nDigitalButtons = 0;
		const TOutput OutRel = MapGamepad (Xbox, false);
		Expect (OutRel.Axis[0] == 0 && OutRel.Axis[1] == 0,
			"Xbox D-pad release returns Axis[0..1] cleanly to 0");

		// 4-axis mode: A/B/X/Y -> 4 buttons, D-pad & shoulders do NOT leak to mouse emu.
		Xbox.nDigitalButtons = CIRCLE_BTN_A | CIRCLE_BTN_B | CIRCLE_BTN_X | CIRCLE_BTN_Y
				     | CIRCLE_BTN_UP | CIRCLE_BTN_LB | CIRCLE_BTN_RB
				     | CIRCLE_BTN_LT | CIRCLE_BTN_RT | CIRCLE_BTN_SELECT;
		const TOutput Out4 = MapGamepad (Xbox, true);
		const uint32_t nFourBtns = (1u << RETRO_BIT_B) | (1u << RETRO_BIT_A)
					 | (1u << RETRO_BIT_Y) | (1u << RETRO_BIT_X);
		const uint32_t nForbidden = (1u << RETRO_BIT_UP) | (1u << RETRO_BIT_DOWN)
					  | (1u << RETRO_BIT_LEFT) | (1u << RETRO_BIT_RIGHT)
					  | (1u << RETRO_BIT_L) | (1u << RETRO_BIT_R)
					  | (1u << RETRO_BIT_L2) | (1u << RETRO_BIT_R2)
					  | (1u << RETRO_BIT_SELECT);
		Expect ((Out4.nRetroButtons & nFourBtns) == nFourBtns,
			"Xbox 4-axis: A/B/X/Y map to DOS buttons 1..4");
		Expect ((Out4.nRetroButtons & nForbidden) == 0,
			"Xbox 4-axis: D-pad/shoulders/triggers/Select suppressed from mouse emu");
		Expect (Out4.Axis[1] == -AXIS_FULL && Out4.Axis[2] == AXIS_FULL,
			"Xbox 4-axis: D-pad still drives Axis[1] and right stick drives Axis[2]");
	}

	// 7. Generic HID gamepad (SNES 2 axes, 0 hats, 10 buttons).
	std::printf ("gamepad: mando HID generico (SNES 2 axes, 10 buttons)\n");
	{
		using namespace bare_gamepad;
		TInput Snes {};
		Snes.bKnown = false;
		Snes.nAxes = 2;
		Snes.Axes[0] = { 0, 0, 255 };
		Snes.Axes[1] = { 255, 0, 255 };
		Snes.nButtons = 10;

		// DragonRise-style B (BIT(2)) + R (BIT(5)) + Select/Start (BIT(6..9)).
		Snes.nDigitalButtons = (1u << 2) | (1u << 5) | (1u << 6) | (1u << 8) | (1u << 9);
		const TOutput Out2 = MapGamepad (Snes, false);
		Expect (Out2.Axis[0] == -AXIS_FULL && Out2.Axis[1] == AXIS_FULL,
			"SNES HID: axes[0..1] drive Axis[0..1]");
		Expect ((Out2.nRetroButtons & (1u << RETRO_BIT_B)) != 0
			&& (Out2.nRetroButtons & (1u << RETRO_BIT_R)) != 0,
			"SNES HID 2-axis: BIT(2)->Btn1, BIT(5)->R mouse click");
		Expect ((Out2.nRetroButtons & ((1u << RETRO_BIT_L2) | (1u << RETRO_BIT_R2)
					       | (1u << RETRO_BIT_SELECT))) == 0,
			"SNES 10-button HID: BIT(6..9) do not trigger phantom L2/R2/Select");

		// 4-axis mode on generic HID: BIT(0..3) -> B/A/Y/X, BIT(4..5) suppressed.
		Snes.nDigitalButtons = (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3)
				     | (1u << 4) | (1u << 5);
		const TOutput Out4 = MapGamepad (Snes, true);
		Expect (Out4.nRetroButtons == ((1u << RETRO_BIT_B) | (1u << RETRO_BIT_A)
					       | (1u << RETRO_BIT_Y) | (1u << RETRO_BIT_X)),
			"SNES HID 4-axis: BIT(0..3) map to 4 DOS buttons without mouse buttons");

		// Hat-only generic HID with 12 buttons.
		TInput HatPad {};
		HatPad.bKnown = false;
		HatPad.nHats = 1;
		HatPad.nHat0 = 2; // East
		HatPad.nButtons = 12;
		HatPad.nDigitalButtons = (1u << 6) | (1u << 7);
		const TOutput OutHat = MapGamepad (HatPad, false);
		Expect (OutHat.Axis[0] == AXIS_FULL && OutHat.Axis[1] == 0
			&& (OutHat.nRetroButtons & ((1u << RETRO_BIT_L2) | (1u << RETRO_BIT_R2)))
			   == ((1u << RETRO_BIT_L2) | (1u << RETRO_BIT_R2)),
			"12-button hat-only HID: hat drives Axis[0] and BIT(6..7) map to L2/R2");
	}

	// 8. dosbox.conf [joystick] parser.
	std::printf ("gamepad: parser de [joystick] en dosbox.conf\n");
	{
		using namespace bare_gamepad;
		Expect (ParseJoystickConf ("[cpu]\ncore=dynamic\n") == EJoystickMode::TwoAxis,
			"missing [joystick] defaults to TwoAxis");
		Expect (ParseJoystickConf ("[joystick]\njoysticktype=auto\n") == EJoystickMode::TwoAxis,
			"joysticktype=auto -> TwoAxis");
		Expect (ParseJoystickConf ("[joystick]\njoysticktype = 2axis # comment\n")
			== EJoystickMode::TwoAxis,
			"joysticktype=2axis with spaces and comment -> TwoAxis");
		Expect (ParseJoystickConf ("[joystick]\njoysticktype=4axis\n") == EJoystickMode::FourAxis,
			"joysticktype=4axis -> FourAxis");
		Expect (ParseJoystickConf ("[JOYSTICK]\nJoystickType=FCS\n") == EJoystickMode::FourAxis,
			"case-insensitive [JOYSTICK] FCS -> FourAxis");
		Expect (ParseJoystickConf ("[joystick]\njoysticktype=none\n") == EJoystickMode::None,
			"joysticktype=none -> None");
		Expect (ParseJoystickConf ("[joystick]\njoysticktype=false\n") == EJoystickMode::None,
			"joysticktype=false -> None");
		Expect (ParseJoystickConf ("[dos]\njoysticktype=none\n[joystick]\njoysticktype=4axis\n")
			== EJoystickMode::FourAxis,
			"joysticktype outside [joystick] is ignored");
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
