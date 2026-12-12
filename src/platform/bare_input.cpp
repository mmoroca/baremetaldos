//
// bare_input.cpp
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// BM-DOS - keyboard and mouse backend.
//
// Circle hands USB HID reports to us: a modifier byte plus up to six "usage
// IDs" for the keyboard, and a button mask plus relative X/Y for the mouse.
// libretro (and therefore DOSBox-core) wants RETROK_* key codes and a mouse
// position delta, so this file is mostly two lookup tables.
//
// Keys do NOT travel through input_cb at all.  DOSBox-core asks for a keyboard
// event callback instead (RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK, from
// libretro_input_init()), and pushes every press and release through it as an
// *event* - keycode, down, character, modifiers.  A frontend that keeps a key
// state array and answers input_cb(RETRO_DEVICE_KEYBOARD, k) is answering a
// question nothing asks: the answer looks perfect and no key ever reaches the
// emulated machine.  That is exactly what this port did until now, and it is
// why Caps Lock did not light up either - DOSBox only mirrors the LEDs to the
// host when it is told about a key.
//
// So the HID handler in this file calls back into bare_libretro.cpp
// (BareDeliverKey), which does two things: it keeps the state array - still
// useful, and it makes the state visible from outside - and it invokes the
// core's keyboard callback if the core installed one.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#include "bare_env.h"
#include "bare_gamepad_map.h"
#include "bare_hid_diff.h"

#include "libretro.h"

#include <circle/devicenameservice.h>
#include <circle/input/mouse.h>
#include <circle/logger.h>
#include <circle/sched/scheduler.h>
#include <circle/startup.h>
#include <circle/usb/usbgamepad.h>
#include <circle/usb/usbkeyboard.h>
#include <circle/util.h>

// snprintf, for the device names "mouse1".."mouse4".  <cstdio> is not pulled in
// by any of the Circle headers above, and circle-stdlib's newlib does provide
// it - the same one kernel.cpp uses for its own banner.
#include <cstdio>

static const char FromInput[] = "input";

namespace {

CUSBKeyboardDevice *s_pKeyboard = nullptr;

// Edge-detection & LED state for USB HID boot keyboard reports (see bare_hid_diff.h).
bare_hid::TState s_HidState {};

// Mouse state accumulated since the last poll.
int s_nMouseDX = 0;
int s_nMouseDY = 0;
u32 s_nMouseButtons = 0;

// USB HID usage ID (keyboard page 0x07) -> libretro RETROK_*.
// Only the keys a PC keyboard actually has are listed; anything else is
// ignored, which is what you want for a DOS machine.
struct TKeyMap
{
	u8 ucUsage;
	unsigned nRetroKey;
};

const TKeyMap s_KeyMap[] =
{
	// Letters, in USB HID order (a=0x04 ... z=0x1D).
	{ 0x04, RETROK_a }, { 0x05, RETROK_b }, { 0x06, RETROK_c }, { 0x07, RETROK_d },
	{ 0x08, RETROK_e }, { 0x09, RETROK_f }, { 0x0A, RETROK_g }, { 0x0B, RETROK_h },
	{ 0x0C, RETROK_i }, { 0x0D, RETROK_j }, { 0x0E, RETROK_k }, { 0x0F, RETROK_l },
	{ 0x10, RETROK_m }, { 0x11, RETROK_n }, { 0x12, RETROK_o }, { 0x13, RETROK_p },
	{ 0x14, RETROK_q }, { 0x15, RETROK_r }, { 0x16, RETROK_s }, { 0x17, RETROK_t },
	{ 0x18, RETROK_u }, { 0x19, RETROK_v }, { 0x1A, RETROK_w }, { 0x1B, RETROK_x },
	{ 0x1C, RETROK_y }, { 0x1D, RETROK_z },

	// Digits 1..9,0
	{ 0x1E, RETROK_1 }, { 0x1F, RETROK_2 }, { 0x20, RETROK_3 }, { 0x21, RETROK_4 },
	{ 0x22, RETROK_5 }, { 0x23, RETROK_6 }, { 0x24, RETROK_7 }, { 0x25, RETROK_8 },
	{ 0x26, RETROK_9 }, { 0x27, RETROK_0 },

	// Control and punctuation
	{ 0x28, RETROK_RETURN },	{ 0x29, RETROK_ESCAPE },
	{ 0x2A, RETROK_BACKSPACE },	{ 0x2B, RETROK_TAB },
	{ 0x2C, RETROK_SPACE },		{ 0x2D, RETROK_MINUS },
	{ 0x2E, RETROK_EQUALS },	{ 0x2F, RETROK_LEFTBRACKET },
	{ 0x30, RETROK_RIGHTBRACKET },	{ 0x31, RETROK_BACKSLASH },
	{ 0x33, RETROK_SEMICOLON },	{ 0x34, RETROK_QUOTE },
	{ 0x35, RETROK_BACKQUOTE },	{ 0x36, RETROK_COMMA },
	{ 0x37, RETROK_PERIOD },	{ 0x38, RETROK_SLASH },
	{ 0x32, RETROK_BACKSLASH },	// ISO non-US # / 'ç' (scancode 0x2B in DOS)
	{ 0x64, RETROK_OEM_102 },	// the extra key on ISO keyboards (< >)

	// Caps Lock.  Missing until now, and it is the one key the core maps to
	// DOS *and* mirrors to the host LEDs, so without it Caps Lock did nothing
	// at all and the LED never lit: the toggle arrives as a keyboard event,
	// never as a lock state.  (The other two locks, Num Lock and Scroll Lock,
	// are in the core's map and were already handled below.)
	{ 0x39, RETROK_CAPSLOCK },

	// Function keys
	{ 0x3A, RETROK_F1 },  { 0x3B, RETROK_F2 },  { 0x3C, RETROK_F3 },
	{ 0x3D, RETROK_F4 },  { 0x3E, RETROK_F5 },  { 0x3F, RETROK_F6 },
	{ 0x40, RETROK_F7 },  { 0x41, RETROK_F8 },  { 0x42, RETROK_F9 },
	{ 0x43, RETROK_F10 }, { 0x44, RETROK_F11 }, { 0x45, RETROK_F12 },

	// Navigation cluster
	{ 0x46, RETROK_SYSREQ },	// PrintScreen
	{ 0x47, RETROK_SCROLLOCK },	// ScrollLock
	{ 0x48, RETROK_PAUSE },
	{ 0x49, RETROK_INSERT }, { 0x4A, RETROK_HOME }, { 0x4B, RETROK_PAGEUP },
	{ 0x4C, RETROK_DELETE }, { 0x4D, RETROK_END },  { 0x4E, RETROK_PAGEDOWN },
	{ 0x4F, RETROK_RIGHT },  { 0x50, RETROK_LEFT },
	{ 0x51, RETROK_DOWN },   { 0x52, RETROK_UP },

	// Keypad
	{ 0x53, RETROK_NUMLOCK },
	{ 0x54, RETROK_KP_DIVIDE }, { 0x55, RETROK_KP_MULTIPLY },
	{ 0x56, RETROK_KP_MINUS },  { 0x57, RETROK_KP_PLUS },
	{ 0x58, RETROK_KP_ENTER },  { 0x62, RETROK_KP0 },
	{ 0x59, RETROK_KP1 }, { 0x5A, RETROK_KP2 }, { 0x5B, RETROK_KP3 },
	{ 0x5C, RETROK_KP4 }, { 0x5D, RETROK_KP5 }, { 0x5E, RETROK_KP6 },
	{ 0x5F, RETROK_KP7 }, { 0x60, RETROK_KP8 }, { 0x61, RETROK_KP9 },
	{ 0x63, RETROK_KP_PERIOD },
};

// Note on the three keys DOSBox-core *also* treats as frontend hotkeys:
// Caps Lock, Insert and F11/F12.  They are ordinary keys to DOS and they are
// delivered as such; the core's own hotkey layer runs in front of that and
// decides (see libretro_input.cpp: Ctrl+F11/Ctrl+F12 change the cycle count,
// Insert toggles the "pinhack" debug view, Ctrl+F4 swaps a disk).  Nothing on
// this side may swallow a key to implement a menu: the emulated machine gets
// every press.
unsigned UsageToRetro (u8 ucUsage)
{
	for (const auto &entry : s_KeyMap)
	{
		if (entry.ucUsage == ucUsage)
		{
			return entry.nRetroKey;
		}
	}

	return RETROK_UNKNOWN;
}

unsigned ModifierMaskToRetro (u8 ucMask)
{
	switch (ucMask)
	{
	case bare_hid::MOD_LCTRL:  return RETROK_LCTRL;
	case bare_hid::MOD_LSHIFT: return RETROK_LSHIFT;
	case bare_hid::MOD_LALT:   return RETROK_LALT;
	case bare_hid::MOD_LGUI:   return RETROK_LSUPER;
	case bare_hid::MOD_RCTRL:  return RETROK_RCTRL;
	case bare_hid::MOD_RSHIFT: return RETROK_RSHIFT;
	case bare_hid::MOD_RALT:   return RETROK_RALT;
	case bare_hid::MOD_RGUI:   return RETROK_RSUPER;
	default:                   return RETROK_UNKNOWN;
	}
}

// ---------------------------------------------------------------------------
// Caps Lock / Num Lock / Scroll Lock LEDs
// ---------------------------------------------------------------------------
//
// SetLEDs() talks to the USB stack and Circle's header forbids calling it from
// interrupt context, so KeyStatusHandler only marks s_bLEDUpdatePending and
// BareInputPoll() performs the USB write from task level.
boolean s_bLEDUpdatePending = FALSE;
u8 s_ucPendingLEDs = 0;

// Lock-free SPSC ring buffer between USB IRQ (KeyStatusHandler) and task level
// (BareInputPoll).  Calling BareDeliverKey() directly from USB interrupt
// context ran DOSBox keyboard handlers, CLogger, framebuffer updates and
// hotkeys at IRQ level.  Only the emergency Ctrl+Alt+PetSis hardware reboot
// stays in IRQ so a wedged main loop can still be reset.
struct TKeyEvent
{
	unsigned nRetroKey;
	boolean  bDown;
};

constexpr unsigned KeyQueueSize = 64;		// power of two
TKeyEvent s_KeyQueue[KeyQueueSize] = {};
unsigned s_nKeyHead = 0;			// written by KeyStatusHandler (IRQ)
unsigned s_nKeyTail = 0;			// written by BareInputPoll (task)

void EnqueueKeyEvent (unsigned nRetroKey, boolean bDown)
{
	const unsigned nHead = __atomic_load_n (&s_nKeyHead, __ATOMIC_RELAXED);
	const unsigned nNext = (nHead + 1u) & (KeyQueueSize - 1u);
	if (nNext == __atomic_load_n (&s_nKeyTail, __ATOMIC_ACQUIRE))
	{
		return;
	}

	s_KeyQueue[nHead].nRetroKey = nRetroKey;
	s_KeyQueue[nHead].bDown     = bDown;
	__atomic_store_n (&s_nKeyHead, nNext, __ATOMIC_RELEASE);
}

void DrainKeyEvents (void)
{
	unsigned nTail = __atomic_load_n (&s_nKeyTail, __ATOMIC_RELAXED);
	while (nTail != __atomic_load_n (&s_nKeyHead, __ATOMIC_ACQUIRE))
	{
		const TKeyEvent Ev = s_KeyQueue[nTail];
		nTail = (nTail + 1u) & (KeyQueueSize - 1u);
		__atomic_store_n (&s_nKeyTail, nTail, __ATOMIC_RELEASE);
		BareDeliverKey (Ev.nRetroKey, Ev.bDown);
	}
}

void FlushLEDUpdates (void)
{
	if (s_pKeyboard == nullptr
	    || !__atomic_exchange_n (&s_bLEDUpdatePending, FALSE, __ATOMIC_ACQ_REL))
	{
		return;
	}

	const u8 ucLEDs = __atomic_load_n (&s_ucPendingLEDs, __ATOMIC_RELAXED);
	s_pKeyboard->SetLEDs (ucLEDs);
}

void KeyStatusHandler (unsigned char ucModifiers, const unsigned char RawKeys[6])
{
	const bool bCtrl = (ucModifiers & (bare_hid::MOD_LCTRL | bare_hid::MOD_RCTRL)) != 0;
	const bool bAlt  = (ucModifiers & (bare_hid::MOD_LALT  | bare_hid::MOD_RALT))  != 0;

	bare_hid::ProcessReport (
		s_HidState,
		static_cast<u8> (ucModifiers),
		RawKeys,
		[] (uint8_t ucMask, bool bDown) {
			const unsigned nRetroKey = ModifierMaskToRetro (ucMask);
			if (nRetroKey != RETROK_UNKNOWN)
			{
				EnqueueKeyEvent (nRetroKey, bDown ? TRUE : FALSE);
			}
		},
		[bCtrl, bAlt] (uint8_t ucUsage, bool bDown) {
			const unsigned nRetroKey = UsageToRetro (ucUsage);
			if (nRetroKey != RETROK_UNKNOWN)
			{
				if (nRetroKey == RETROK_SYSREQ && bDown && bCtrl && bAlt)
				{
					reboot ();
				}
				EnqueueKeyEvent (nRetroKey, bDown ? TRUE : FALSE);
			}
		},
		[] (uint8_t ucLEDs) {
			__atomic_store_n (&s_ucPendingLEDs, ucLEDs, __ATOMIC_RELAXED);
			__atomic_store_n (&s_bLEDUpdatePending, TRUE, __ATOMIC_RELEASE);
		});
}

void MouseStatusHandler (unsigned nButtons, int nDisplacementX, int nDisplacementY,
			 int nWheelMove)
{
	// Circle's button bits: 1 = left, 2 = right, 4 = middle (same as DOS).
	__atomic_store_n (&s_nMouseButtons, nButtons, __ATOMIC_RELAXED);

	__atomic_fetch_add (&s_nMouseDX, nDisplacementX, __ATOMIC_RELAXED);
	__atomic_fetch_add (&s_nMouseDY, nDisplacementY, __ATOMIC_RELAXED);

	// Wheel: DOSBox's mouse emulation reads the wheel as buttons 4 and 5 in
	// the emulated mouse protocol only if int 33h's wheel API is enabled.
	// Keep it simple for the first milestone and ignore it; adding it is a
	// few lines in the input layer, not here.
	(void) nWheelMove;
}

// ---------------------------------------------------------------------------
// Gamepad
// ---------------------------------------------------------------------------
//
// Why this exists at all: DOSBox's emulated game port is off unless the
// frontend says a pad is connected, and then it reads it through libretro's
// joypad and analog devices.  Until .60 this file had no pad support and
// bare_libretro.cpp answered 0 to those two devices, so a gamepad that Circle
// detected perfectly (the log's "Product: ..." lines are Circle, not us) was
// invisible inside DOS.  Two separate faults, one symptom: "lo detecta Circle
// pero DOSBox no lo ve".
//
// Circle names gamepads "upad1", "upad2", ... and each driver class registers
// its own status handler.  The state arrives as a TGamePadState with axes in
// the pad's own units (0..255 for most, but the *pad's own* minimum/maximum
// are in the struct and must be used - a Switch Pro reports -32768..32767), a
// hat in 0..7 plus 8 for "released" (DS4: 0x08 is released, 0..7 clockwise
// from North), and a button bitmask of TGamePadButton values.
//
// The mapping is a **two-axis, two-button DOS joystick**, because that is what
// effectively every DOS game reads:
//
//   left stick / d-pad   -> axes 0 and 1 (X, Y)
//   B (bottom)           -> DOS button 1      (libretro RETRO_DEVICE_ID_JOYPAD_B)
//   A (right)            -> DOS button 2      (libretro RETRO_DEVICE_ID_JOYPAD_A)
//   right stick          -> axes 2 and 3, for the 4-axis games that exist
//   Y / X                -> buttons 3 and 4   (libretro Y and X)
//
// Which libretro bit goes where is not this file's decision: dosbox-core maps
// RETRO_DEVICE_ID_JOYPAD_B to "DOS Button 1" and _A to "Button 2" (see
// libretro_input.cpp, make2ButtonsDescArray).  So the pad's bottom face button
// ends up as button 1, which is what a player expects.
constexpr unsigned MaxPads = 2;		// DOSBox's game port has two

static_assert (bare_gamepad::RETRO_BIT_B      == RETRO_DEVICE_ID_JOYPAD_B,      "RETRO_BIT_B mismatch");
static_assert (bare_gamepad::RETRO_BIT_Y      == RETRO_DEVICE_ID_JOYPAD_Y,      "RETRO_BIT_Y mismatch");
static_assert (bare_gamepad::RETRO_BIT_SELECT == RETRO_DEVICE_ID_JOYPAD_SELECT, "RETRO_BIT_SELECT mismatch");
static_assert (bare_gamepad::RETRO_BIT_START  == RETRO_DEVICE_ID_JOYPAD_START,  "RETRO_BIT_START mismatch");
static_assert (bare_gamepad::RETRO_BIT_UP     == RETRO_DEVICE_ID_JOYPAD_UP,     "RETRO_BIT_UP mismatch");
static_assert (bare_gamepad::RETRO_BIT_DOWN   == RETRO_DEVICE_ID_JOYPAD_DOWN,   "RETRO_BIT_DOWN mismatch");
static_assert (bare_gamepad::RETRO_BIT_LEFT   == RETRO_DEVICE_ID_JOYPAD_LEFT,   "RETRO_BIT_LEFT mismatch");
static_assert (bare_gamepad::RETRO_BIT_RIGHT  == RETRO_DEVICE_ID_JOYPAD_RIGHT,  "RETRO_BIT_RIGHT mismatch");
static_assert (bare_gamepad::RETRO_BIT_A      == RETRO_DEVICE_ID_JOYPAD_A,      "RETRO_BIT_A mismatch");
static_assert (bare_gamepad::RETRO_BIT_X      == RETRO_DEVICE_ID_JOYPAD_X,      "RETRO_BIT_X mismatch");
static_assert (bare_gamepad::RETRO_BIT_L      == RETRO_DEVICE_ID_JOYPAD_L,      "RETRO_BIT_L mismatch");
static_assert (bare_gamepad::RETRO_BIT_R      == RETRO_DEVICE_ID_JOYPAD_R,      "RETRO_BIT_R mismatch");
static_assert (bare_gamepad::RETRO_BIT_L2     == RETRO_DEVICE_ID_JOYPAD_L2,     "RETRO_BIT_L2 mismatch");
static_assert (bare_gamepad::RETRO_BIT_R2     == RETRO_DEVICE_ID_JOYPAD_R2,     "RETRO_BIT_R2 mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_A     == GamePadButtonA,                "CIRCLE_BTN_A mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_B     == GamePadButtonB,                "CIRCLE_BTN_B mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_X     == GamePadButtonX,                "CIRCLE_BTN_X mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_Y     == GamePadButtonY,                "CIRCLE_BTN_Y mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_LB    == GamePadButtonLB,               "CIRCLE_BTN_LB mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_RB    == GamePadButtonRB,               "CIRCLE_BTN_RB mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_LT    == GamePadButtonLT,               "CIRCLE_BTN_LT mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_RT    == GamePadButtonRT,               "CIRCLE_BTN_RT mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_UP    == GamePadButtonUp,               "CIRCLE_BTN_UP mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_RIGHT == GamePadButtonRight,            "CIRCLE_BTN_RIGHT mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_DOWN  == GamePadButtonDown,             "CIRCLE_BTN_DOWN mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_LEFT  == GamePadButtonLeft,             "CIRCLE_BTN_LEFT mismatch");
static_assert (bare_gamepad::CIRCLE_BTN_START == GamePadButtonStart,            "CIRCLE_BTN_START mismatch");

CUSBGamePadDevice *s_pPads[MaxPads] = {};
bool s_bPadKnown[MaxPads] = {};
unsigned s_nPads = 0;

// The pad state, already in libretro's units.  Updated from Circle's USB
// interrupt/status handler and read from task level via atomic loads/stores.
u32 s_nPadButtons = 0;		// RETRO_DEVICE_ID_JOYPAD_* bits
s16 s_nPadAxis[4] = {};		// -32767..32767, in order X, Y, X2, Y2
bool s_bPadFourAxis = false;	// FALSE = 2-axis + right-stick mouse; TRUE = 4-axis
unsigned s_nPadLastInput = 0;	// for the one-time "this pad works" log

void GamePadStatusHandler (unsigned nDeviceIndex, const TGamePadState *pState)
{
	if (pState == nullptr)
	{
		return;
	}

	bare_gamepad::TInput In {};
	In.bKnown = (nDeviceIndex < MaxPads) ? __atomic_load_n (&s_bPadKnown[nDeviceIndex], __ATOMIC_RELAXED) : false;

	const unsigned nRawAxes = pState->naxes > 0 ? static_cast<unsigned> (pState->naxes) : 0u;
	In.nAxes = nRawAxes <= bare_gamepad::MAX_INPUT_AXES ? nRawAxes : bare_gamepad::MAX_INPUT_AXES;
	for (unsigned i = 0; i < In.nAxes; i++)
	{
		In.Axes[i].nValue = pState->axes[i].value;
		In.Axes[i].nMin   = pState->axes[i].minimum;
		In.Axes[i].nMax   = pState->axes[i].maximum;
	}

	In.nHats           = pState->nhats > 0 ? static_cast<unsigned> (pState->nhats) : 0u;
	In.nHat0           = In.nHats > 0 ? pState->hats[0] : -1;
	In.nButtons        = pState->nbuttons > 0 ? static_cast<unsigned> (pState->nbuttons) : 0u;
	In.nDigitalButtons = pState->buttons;

	const bool bFourAxis = __atomic_load_n (&s_bPadFourAxis, __ATOMIC_RELAXED);
	const bare_gamepad::TOutput Out = bare_gamepad::MapGamepad (In, bFourAxis);

	__atomic_store_n (&s_nPadButtons, Out.nRetroButtons, __ATOMIC_RELAXED);
	for (unsigned i = 0; i < 4; i++)
	{
		__atomic_store_n (&s_nPadAxis[i], static_cast<s16> (Out.Axis[i]), __ATOMIC_RELAXED);
	}

	// One line, the first time anything at all is pressed or moved.  This is
	// the check that separates "the pad is attached" from "the pad is
	// attached and its reports are arriving", and it costs nothing after the
	// first event.
	if (__atomic_load_n (&s_nPadLastInput, __ATOMIC_RELAXED) == 0
	    && (Out.nRetroButtons != 0 || Out.Axis[0] != 0 || Out.Axis[1] != 0
		|| Out.Axis[2] != 0 || Out.Axis[3] != 0))
	{
		__atomic_store_n (&s_nPadLastInput, 1u, __ATOMIC_RELAXED);
		CLogger::Get ()->Write (FromInput, LogNotice,
					"gamepad: input received (buttons 0x%X, L %d %d, R %d %d)",
					Out.nRetroButtons, Out.Axis[0], Out.Axis[1],
					Out.Axis[2], Out.Axis[3]);
	}
}

/// \brief Find every pad Circle has registered and attach to the new ones.
void ScanGamepads (void)
{
	for (unsigned nIndex = 1; nIndex <= MaxPads; nIndex++)
	{
		char Name[16];
		snprintf (Name, sizeof Name, "upad%u", nIndex);

		auto *pPad = static_cast<CUSBGamePadDevice *> (
			CDeviceNameService::Get ()->GetDevice (Name, FALSE));
		if (pPad == nullptr)
		{
			continue;
		}

		boolean bAlreadyAttached = FALSE;
		for (unsigned i = 0; i < s_nPads; i++)
		{
			if (s_pPads[i] == pPad)
			{
				bAlreadyAttached = TRUE;
			}
		}

		if (bAlreadyAttached || s_nPads >= MaxPads)
		{
			continue;
		}

		const bool bIsKnown = (pPad->GetProperties () & GamePadPropertyIsKnown) != 0;
		__atomic_store_n (&s_bPadKnown[nIndex - 1], bIsKnown, __ATOMIC_RELEASE);

		s_pPads[s_nPads++] = pPad;
		pPad->RegisterStatusHandler (GamePadStatusHandler);

		// As with the mice: the name and classification ("known" vs "generic HID")
		// are the diagnosis.  Log initial axis ranges too so any non-standard HID
		// descriptor is visible in dosbox.log without a serial cable.
		const TGamePadState *pInit = pPad->GetInitialState ();
		CLogger::Get ()->Write (FromInput, LogNotice,
					"USB gamepad attached as %s (%s, %d axes, %d hats, %d buttons)",
					Name,
					bIsKnown ? "known" : "generic HID",
					pInit != nullptr ? pInit->naxes : 0,
					pInit != nullptr ? pInit->nhats : 0,
					pInit != nullptr ? pInit->nbuttons : 0);
		if (pInit != nullptr && pInit->naxes > 0)
		{
			const int nShow = pInit->naxes < 4 ? pInit->naxes : 4;
			char AxisBuf[128];
			unsigned nPos = 0;
			for (int i = 0; i < nShow; i++)
			{
				const int nWritten = snprintf (
					AxisBuf + nPos, sizeof AxisBuf - nPos,
					"%sa%d=[%d..%d](%d)",
					i > 0 ? " " : "", i,
					pInit->axes[i].minimum, pInit->axes[i].maximum,
					pInit->axes[i].value);
				if (nWritten > 0 && static_cast<unsigned> (nWritten) < sizeof AxisBuf - nPos)
				{
					nPos += static_cast<unsigned> (nWritten);
				}
			}
			CLogger::Get ()->Write (FromInput, LogNotice,
						"USB gamepad %s initial axes: %s", Name, AxisBuf);
		}
	}
}

} // namespace

// ---------------------------------------------------------------------------
// More than one keyboard, more than one mouse
// ---------------------------------------------------------------------------
//
// Written because of a report that reading the code could not answer: "el raton
// inalambrico con dongle USB no funciona, pero uno con cable si, y da igual
// conectarlo antes o despues de arrancar".
//
// Until .59 this file asked Circle for exactly two devices by fixed name:
//
//     CDeviceNameService::Get ()->GetDevice ("ukbd1", FALSE)
//     CDeviceNameService::Get ()->GetDevice ("mouse1", FALSE)
//
// and Circle numbers them: the first keyboard that finishes enumerating is
// ukbd1, the second ukbd2, and likewise for mice - independently of which one
// is plugged in first, which is a detail only the USB stack knows.  So with two
// pointing devices attached, one of them is mouse2 and this port never looked
// at it.  That is a real limitation and it matches the symptom exactly: a
// wireless receiver that enumerates *after* the wired mouse gets index 2 and is
// invisible to the emulator, while the wired one works.
//
// Whether that is the whole story for a given dongle is not something this
// comment can promise: many 2.4 GHz receivers also fail the class matching that
// Circle's USB factory does (they declare no boot protocol, so Circle falls back
// to reading the HID report descriptor and only accepts them as mice if it finds
// Usage Page Generic Desktop followed by Usage Mouse - see
// lib/usb/usbdevicefactory.cpp).  If the receiver fails that test it is driven as
// a gamepad and no amount of scanning here will find a mouse.  The difference
// between the two cases is visible in the log, which is why every device that is
// found is now named there: "mouse2" means index, "no mice at all" means the USB
// stack did not classify it as a mouse.
//
// Four is the ceiling.  Circle's device factory does not impose one, but a
// DOS machine with five pointing devices is not a thing that needs to work.
constexpr unsigned MaxPointers = 4;

CMouseDevice *s_pMice[MaxPointers] = {};
unsigned s_nMice = 0;

/// \brief Look for every mouse Circle has registered and attach to the new ones.
///
/// Called from BareInputInit() and again on every poll, because USB enumeration
/// finishes asynchronously: a receiver plugged in after boot (or one that simply
/// takes longer) appears here on a later frame.  Attaching twice to the same
/// device would deliver every movement twice, so each pointer is remembered.
void ScanMice (void)
{
	for (unsigned nIndex = 1; nIndex <= MaxPointers; nIndex++)
	{
		char Name[16];
		snprintf (Name, sizeof Name, "mouse%u", nIndex);

		auto *pMouse = static_cast<CMouseDevice *> (
			CDeviceNameService::Get ()->GetDevice (Name, FALSE));
		if (pMouse == nullptr)
		{
			continue;
		}

		boolean bKnown = FALSE;
		for (unsigned i = 0; i < s_nMice; i++)
		{
			if (s_pMice[i] == pMouse)
			{
				bKnown = TRUE;
			}
		}

		if (bKnown || s_nMice >= MaxPointers)
		{
			continue;
		}

		s_pMice[s_nMice++] = pMouse;
		pMouse->RegisterStatusHandler (MouseStatusHandler);

		// The name is the point of this line, not decoration: "mouse2"
		// answers "did my dongle enumerate at all, and as what".
		CLogger::Get ()->Write (FromInput, LogNotice,
					"USB mouse attached as %s (%u buttons%s, %u total)",
					Name, pMouse->GetButtonCount (),
					pMouse->HasWheel () ? ", wheel" : "", s_nMice);
	}
}

boolean BareInputInit (void)
{
	// The devices appear asynchronously when USB enumeration finishes, so we
	// do not fail if they are not there yet: BareInputPoll retries.
	s_pKeyboard = static_cast<CUSBKeyboardDevice *> (
		CDeviceNameService::Get ()->GetDevice ("ukbd1", FALSE));
	if (s_pKeyboard != nullptr)
	{
		s_pKeyboard->RegisterKeyStatusHandlerRaw (KeyStatusHandler);
		CLogger::Get ()->Write (FromInput, LogNotice, "USB keyboard attached");
	}

	ScanMice ();
	ScanGamepads ();

	// Nothing found is not an error, but it must not be silent either: this is
	// the line that tells a "the radio mouse does nothing" report apart from
	// "it was classified as a gamepad by the USB stack".
	if (s_nMice == 0)
	{
		CLogger::Get ()->Write (FromInput, LogWarning,
					"no USB mouse found (mouse1..mouse%u): check the log above "
					"for how the device was enumerated",
					MaxPointers);
	}

	return TRUE;
}

void BareInputDeinit (void)
{
	if (s_pKeyboard != nullptr)
	{
		s_pKeyboard->UnregisterKeyStatusHandlerRaw ();
		s_pKeyboard = nullptr;
	}

	// No UnregisterStatusHandler on a CMouseDevice: Circle's CMouseDevice has
	// no such call, and the handler lives in this file, which is not going
	// away.  The pointers are dropped so that a later init does not think it is
	// already attached.
	for (unsigned i = 0; i < MaxPointers; i++)
	{
		s_pMice[i] = nullptr;
	}
	s_nMice = 0;

	// Same reasoning as the mice: CUSBGamePadDevice has no unregister call
	// that is safe to use from here, and the handler lives in this file.
	for (unsigned i = 0; i < MaxPads; i++)
	{
		s_pPads[i] = nullptr;
	}
	s_nPads = 0;
}

void BareInputPoll (void)
{
	// Late attach: USB enumeration runs in the background, so a keyboard
	// plugged in after boot shows up here on the next frame.
	if (s_pKeyboard == nullptr)
	{
		s_pKeyboard = static_cast<CUSBKeyboardDevice *> (
			CDeviceNameService::Get ()->GetDevice ("ukbd1", FALSE));
		if (s_pKeyboard != nullptr)
		{
			s_pKeyboard->RegisterKeyStatusHandlerRaw (KeyStatusHandler);
			CLogger::Get ()->Write (FromInput, LogNotice,
						"USB keyboard attached (late)");
		}
	}

	// Late attach, and late *second* attach: USB enumeration finishes in the
	// background, so a receiver that shows up after the wired mouse is picked
	// up here on a later frame instead of never.
	ScanMice ();
	ScanGamepads ();

	// Deliver queued USB keyboard events and LED writes at task level (never
	// from inside USB IRQ).
	DrainKeyEvents ();
	FlushLEDUpdates ();

	// Hand the accumulated mouse state to the core using atomic exchanges so
	// IRQ-side mouse reports arriving mid-poll are never lost.
	const int nDX = __atomic_exchange_n (&s_nMouseDX, 0, __ATOMIC_RELAXED);
	const int nDY = __atomic_exchange_n (&s_nMouseDY, 0, __ATOMIC_RELAXED);
	const u32 nButtons = __atomic_load_n (&s_nMouseButtons, __ATOMIC_RELAXED);
	BarePushMouse (nDX, nDY, nButtons);

	// Give Circle's cooperative scheduler a chance to run the USB task.  This
	// is what keeps the USB stack alive while the emulator is running: the
	// scheduler is non-preemptive, so anything that loops for a long time has
	// to yield explicitly.  Doing it once per frame is enough and costs
	// nothing measurable.
	CScheduler::Get ()->Yield ();
}

void BareInputResetLEDs (void)
{
	s_HidState.ucLEDs = 0;
	s_ucPendingLEDs = 0;
	s_bLEDUpdatePending = FALSE;
	if (s_pKeyboard != nullptr)
	{
		s_pKeyboard->SetLEDs (0);
	}
}

// ---------------------------------------------------------------------------
// What bare_libretro.cpp asks for, once per retro_run()
// ---------------------------------------------------------------------------

boolean BareInputHasGamepad (void)
{
	return s_nPads != 0;
}

unsigned BareInputGamepads (void)
{
	return s_nPads;
}

void BareInputSetGamepadFourAxis (boolean bFourAxis)
{
	__atomic_store_n (&s_bPadFourAxis, bFourAxis != FALSE, __ATOMIC_RELAXED);
}

extern "C" u32 BareJoypadBits (void)
{
	// Pure atomic read: D-pad/hat folding onto Axis[0..1] now lives inside
	// bare_gamepad::MapGamepad() so axes always return cleanly to 0 on release
	// without mutating shared state from the consumer.
	return __atomic_load_n (&s_nPadButtons, __ATOMIC_RELAXED);
}

extern "C" s16 BareJoypadAxis (unsigned nIndex, unsigned nId)
{
	// Called with the libretro index/id pair.  Only the four axes of the two
	// sticks mean anything here; everything else (triggers) is reachable as a
	// digital button and is not an axis of a DOS joystick.
	unsigned nSlot;
	switch (nIndex)
	{
	case RETRO_DEVICE_INDEX_ANALOG_LEFT:
		nSlot = nId == RETRO_DEVICE_ID_ANALOG_X ? 0 : 1;
		break;
	case RETRO_DEVICE_INDEX_ANALOG_RIGHT:
		nSlot = nId == RETRO_DEVICE_ID_ANALOG_X ? 2 : 3;
		break;
	default:
		return 0;
	}

	// Range-checked, because the sign of a bad index here would be a read out
	// of a static array in a file that has no way to recover.
	if (nSlot >= sizeof s_nPadAxis / sizeof s_nPadAxis[0])
	{
		return 0;
	}

	// s16 and not int16_t: see the note in bare_env.h - this file cannot
	// assume <cstdint>, and Circle's s16 is the same type libretro specifies.
	return __atomic_load_n (&s_nPadAxis[nSlot], __ATOMIC_RELAXED);
}
