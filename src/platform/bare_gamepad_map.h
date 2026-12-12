//
// bare_gamepad_map.h
//
// Pure-C++ USB gamepad mapping and dosbox.conf [joystick] mode parser.
//
// Why this lives in a standalone header (no Circle, no libretro.h):
//   1. `make check-input` can exhaustively unit-test known gamepads (Xbox,
//      PlayStation, Switch), generic HID gamepads (SNES 2-axis/10-button pads),
//      hat-only pads, deadzone/centering math, 2-axis vs 4-axis mode, and the
//      dosbox.conf [joystick] parser on the host in milliseconds.
//   2. `bare_input.cpp` previously used Circle's `GamePadButtonA..Left` bit
//      masks unconditionally, even on generic HID pads (`GetProperties() &
//      GamePadPropertyIsKnown == 0`), where Circle exposes raw buttons starting
//      at BIT(0) and puts the D-pad on axes[0..1] or hats[0].  It also mutated
//      `s_nPadAxis[0..1]` inside `BareJoypadBits()` without clearing on release.
//
// This file is original to BM-DOS unless stated otherwise, and is distributed
// under the GNU General Public License version 3.  The binary it is part of
// links Circle and DOSBox-core (both GPL), so GPL-3.0 is what it inherits.
// See LICENSE in the repository root.
//
#pragma once

#include <cstdint>
#include <cstring>

namespace bare_gamepad {

// Libretro RETRO_DEVICE_ID_JOYPAD_* bit positions (verified against
// third_party/dosbox-core/libretro/deps/common/include/libretro.h:188-203).
constexpr unsigned RETRO_BIT_B      = 0;
constexpr unsigned RETRO_BIT_Y      = 1;
constexpr unsigned RETRO_BIT_SELECT = 2;
constexpr unsigned RETRO_BIT_START  = 3;
constexpr unsigned RETRO_BIT_UP     = 4;
constexpr unsigned RETRO_BIT_DOWN   = 5;
constexpr unsigned RETRO_BIT_LEFT   = 6;
constexpr unsigned RETRO_BIT_RIGHT  = 7;
constexpr unsigned RETRO_BIT_A      = 8;
constexpr unsigned RETRO_BIT_X      = 9;
constexpr unsigned RETRO_BIT_L      = 10;
constexpr unsigned RETRO_BIT_R      = 11;
constexpr unsigned RETRO_BIT_L2     = 12;
constexpr unsigned RETRO_BIT_R2     = 13;
constexpr unsigned RETRO_BIT_L3     = 14;
constexpr unsigned RETRO_BIT_R3     = 15;

// Circle known-gamepad digital button masks (verified against
// third_party/circle-stdlib/libs/circle/include/circle/usb/usbgamepad.h:44-87).
// Only meaningful when `TInput::bKnown == true` (`GamePadPropertyIsKnown`).
constexpr uint32_t CIRCLE_BTN_LT     = 1u << 3;
constexpr uint32_t CIRCLE_BTN_RT     = 1u << 4;
constexpr uint32_t CIRCLE_BTN_LB     = 1u << 5;
constexpr uint32_t CIRCLE_BTN_RB     = 1u << 6;
constexpr uint32_t CIRCLE_BTN_Y      = 1u << 7;
constexpr uint32_t CIRCLE_BTN_B      = 1u << 8;
constexpr uint32_t CIRCLE_BTN_A      = 1u << 9;
constexpr uint32_t CIRCLE_BTN_X      = 1u << 10;
constexpr uint32_t CIRCLE_BTN_SELECT = 1u << 11;
constexpr uint32_t CIRCLE_BTN_L3     = 1u << 12;
constexpr uint32_t CIRCLE_BTN_R3     = 1u << 13;
constexpr uint32_t CIRCLE_BTN_START  = 1u << 14;
constexpr uint32_t CIRCLE_BTN_UP     = 1u << 15;
constexpr uint32_t CIRCLE_BTN_RIGHT  = 1u << 16;
constexpr uint32_t CIRCLE_BTN_DOWN   = 1u << 17;
constexpr uint32_t CIRCLE_BTN_LEFT   = 1u << 18;

constexpr int16_t AXIS_DEADZONE = 2000;
constexpr int16_t AXIS_FULL     = 32767;

constexpr unsigned MAX_INPUT_AXES = 6;

struct TAxis
{
	int32_t nValue;
	int32_t nMin;
	int32_t nMax;
};

struct TInput
{
	bool     bKnown;
	unsigned nAxes;
	TAxis    Axes[MAX_INPUT_AXES];
	unsigned nHats;
	int32_t  nHat0;
	unsigned nButtons;
	uint32_t nDigitalButtons;
};

struct TOutput
{
	uint32_t nRetroButtons;
	int16_t  Axis[4];		// [0]=LeftX, [1]=LeftY, [2]=RightX, [3]=RightY
};

/// \brief Scale one raw axis from [nMin, nMax] onto [-32767, 32767] with
///        symmetric center and deadzone.
inline int16_t ScaleAxis (int32_t nValue, int32_t nMin, int32_t nMax)
{
	if (nMax <= nMin)
	{
		return 0;
	}

	const int64_t nSpan = static_cast<int64_t> (nMax) - static_cast<int64_t> (nMin);
	const int64_t nNum  = 2LL * static_cast<int64_t> (nValue)
			    - (static_cast<int64_t> (nMin) + static_cast<int64_t> (nMax));

	int64_t nScaled = (nNum * static_cast<int64_t> (AXIS_FULL)) / nSpan;
	if (nScaled > AXIS_FULL)
	{
		nScaled = AXIS_FULL;
	}
	else if (nScaled < -AXIS_FULL)
	{
		nScaled = -AXIS_FULL;
	}

	if (nScaled > -AXIS_DEADZONE && nScaled < AXIS_DEADZONE)
	{
		return 0;
	}

	return static_cast<int16_t> (nScaled);
}

/// \brief Decode a standard USB HID 8-way hat switch (0=N, 1=NE, ..., 7=NW;
///        anything outside 0..7 is centered) into X/Y digital directions.
inline void DecodeHat (int32_t nHat, int16_t &rX, int16_t &rY)
{
	rX = 0;
	rY = 0;

	switch (nHat)
	{
	case 0: rY = -AXIS_FULL; break;				// N
	case 1: rX =  AXIS_FULL; rY = -AXIS_FULL; break;	// NE
	case 2: rX =  AXIS_FULL; break;				// E
	case 3: rX =  AXIS_FULL; rY =  AXIS_FULL; break;	// SE
	case 4: rY =  AXIS_FULL; break;				// S
	case 5: rX = -AXIS_FULL; rY =  AXIS_FULL; break;	// SW
	case 6: rX = -AXIS_FULL; break;				// W
	case 7: rX = -AXIS_FULL; rY = -AXIS_FULL; break;	// NW
	default: break;						// centered
	}
}

/// \brief Map one Circle gamepad report into libretro buttons + 4 analog axes.
///
/// The frontend announces `RETRO_DEVICE_JOYSTICK` to dosbox-core, which always
/// reads DOS joystick axes from `RETRO_DEVICE_ANALOG`:
///   - In 2-axis mode (`bFourAxisMode == false`, `joystick_force_2axis=true`):
///       * Left stick + D-pad/hat -> Axis[0..1] (DOS axes 1 & 2)
///       * Face buttons -> RETRO_BIT_B (DOS btn 1), RETRO_BIT_A (DOS btn 2)
///       * Right stick -> Axis[2..3] (dosbox-core emulated mouse movement)
///       * RB/LB -> RETRO_BIT_R/L (emulated mouse left/right click)
///       * RT/LT -> RETRO_BIT_R2/L2 (emulated mouse slow/fast)
///   - In 4-axis mode (`bFourAxisMode == true`, `joystick_force_2axis=false`):
///       * Left stick + D-pad/hat -> Axis[0..1] (DOS axes 1 & 2)
///       * Right stick -> Axis[2..3] (DOS axes 3 & 4)
///       * Face buttons -> RETRO_BIT_B/A/Y/X (DOS buttons 1..4)
///       * D-pad and shoulder/trigger bits are deliberately suppressed from
///         `nRetroButtons` so dosbox-core's `use_dpad_mouse_emulation` and
///         `addMouseEmulationButtons` cannot hijack the mouse in 4-axis mode.
///   - `RETRO_BIT_SELECT` is never emitted (virtual keyboard is disabled).
inline TOutput MapGamepad (const TInput &In, bool bFourAxisMode)
{
	TOutput Out {};

	// 1. Analog axes.
	const unsigned nAxes = In.nAxes <= MAX_INPUT_AXES ? In.nAxes : MAX_INPUT_AXES;
	if (nAxes >= 1)
	{
		Out.Axis[0] = ScaleAxis (In.Axes[0].nValue, In.Axes[0].nMin, In.Axes[0].nMax);
	}
	if (nAxes >= 2)
	{
		Out.Axis[1] = ScaleAxis (In.Axes[1].nValue, In.Axes[1].nMin, In.Axes[1].nMax);
	}
	if (nAxes >= 3)
	{
		Out.Axis[2] = ScaleAxis (In.Axes[2].nValue, In.Axes[2].nMin, In.Axes[2].nMax);
	}
	if (nAxes >= 4)
	{
		Out.Axis[3] = ScaleAxis (In.Axes[3].nValue, In.Axes[3].nMin, In.Axes[3].nMax);
	}

	// 2. Digital D-pad & hat folding onto left stick axes when left stick is centered.
	int16_t nDpadX = 0;
	int16_t nDpadY = 0;

	if (In.bKnown)
	{
		if (In.nDigitalButtons & CIRCLE_BTN_LEFT)
		{
			nDpadX = -AXIS_FULL;
		}
		else if (In.nDigitalButtons & CIRCLE_BTN_RIGHT)
		{
			nDpadX = AXIS_FULL;
		}

		if (In.nDigitalButtons & CIRCLE_BTN_UP)
		{
			nDpadY = -AXIS_FULL;
		}
		else if (In.nDigitalButtons & CIRCLE_BTN_DOWN)
		{
			nDpadY = AXIS_FULL;
		}
	}

	if (nDpadX == 0 && nDpadY == 0 && In.nHats > 0)
	{
		DecodeHat (In.nHat0, nDpadX, nDpadY);
	}

	if (Out.Axis[0] == 0 && nDpadX != 0)
	{
		Out.Axis[0] = nDpadX;
	}
	if (Out.Axis[1] == 0 && nDpadY != 0)
	{
		Out.Axis[1] = nDpadY;
	}

	// 3. Buttons.
	uint32_t nButtons = 0;
	const uint32_t nRaw = In.nDigitalButtons;

	if (In.bKnown)
	{
		// Circle's known-pad layout: A is bottom (Xbox A / PS Cross), B is right
		// (Xbox B / PS Circle), X is left (Xbox X / PS Square), Y is top.
		// dosbox-core maps RETRO_BIT_B -> DOS Btn 1, RETRO_BIT_A -> DOS Btn 2,
		// RETRO_BIT_Y -> DOS Btn 3, RETRO_BIT_X -> DOS Btn 4.
		if (nRaw & CIRCLE_BTN_A)
		{
			nButtons |= 1u << RETRO_BIT_B;
		}
		if (nRaw & CIRCLE_BTN_B)
		{
			nButtons |= 1u << RETRO_BIT_A;
		}
		if (bFourAxisMode)
		{
			if (nRaw & CIRCLE_BTN_X)
			{
				nButtons |= 1u << RETRO_BIT_Y;
			}
			if (nRaw & CIRCLE_BTN_Y)
			{
				nButtons |= 1u << RETRO_BIT_X;
			}
		}
		else
		{
			// 2-axis mode: shoulder/trigger buttons drive dosbox-core's
			// emulated mouse clicks and speed modifiers.
			if (nRaw & CIRCLE_BTN_LB)
			{
				nButtons |= 1u << RETRO_BIT_L;
			}
			if (nRaw & CIRCLE_BTN_RB)
			{
				nButtons |= 1u << RETRO_BIT_R;
			}
			if (nRaw & CIRCLE_BTN_LT)
			{
				nButtons |= 1u << RETRO_BIT_L2;
			}
			if (nRaw & CIRCLE_BTN_RT)
			{
				nButtons |= 1u << RETRO_BIT_R2;
			}
		}

		if (nRaw & CIRCLE_BTN_START)
		{
			nButtons |= 1u << RETRO_BIT_START;
		}
	}
	else
	{
		// Generic USB HID gamepad (`CUSBGamePadStandardDevice`): Circle exposes
		// raw HID buttons starting at BIT(0).
		if (bFourAxisMode)
		{
			if (nRaw & (1u << 0)) nButtons |= 1u << RETRO_BIT_B;
			if (nRaw & (1u << 1)) nButtons |= 1u << RETRO_BIT_A;
			if (nRaw & (1u << 2)) nButtons |= 1u << RETRO_BIT_Y;
			if (nRaw & (1u << 3)) nButtons |= 1u << RETRO_BIT_X;
		}
		else
		{
			// 2-axis mode: pair the 4 face buttons across DOS Btn 1 & Btn 2 so
			// both common USB SNES layouts (DragonRise X/A/B/Y and iBuffalo
			// A/B/X/Y) always expose natural primary/secondary fire buttons.
			if (nRaw & ((1u << 0) | (1u << 2)))
			{
				nButtons |= 1u << RETRO_BIT_B;
			}
			if (nRaw & ((1u << 1) | (1u << 3)))
			{
				nButtons |= 1u << RETRO_BIT_A;
			}
			if (nRaw & (1u << 4))
			{
				nButtons |= 1u << RETRO_BIT_L;
			}
			if (nRaw & (1u << 5))
			{
				nButtons |= 1u << RETRO_BIT_R;
			}
			// Only map BIT(6)/BIT(7) to L2/R2 on pads with >= 12 buttons; on
			// 8- and 10-button SNES pads those bits are often Select/Start.
			if (In.nButtons >= 12)
			{
				if (nRaw & (1u << 6)) nButtons |= 1u << RETRO_BIT_L2;
				if (nRaw & (1u << 7)) nButtons |= 1u << RETRO_BIT_R2;
			}
		}
	}

	Out.nRetroButtons = nButtons;
	return Out;
}

// ---------------------------------------------------------------------------
// dosbox.conf [joystick] joysticktype= parser
// ---------------------------------------------------------------------------

enum class EJoystickMode
{
	None,		///< joysticktype=none|false -> do not expose port 0 to DOS
	TwoAxis,	///< joysticktype=auto|2axis (default) -> 2 axes/2 buttons + right-stick mouse
	FourAxis,	///< joysticktype=4axis|4axis_2|fcs|ch -> 4 axes/4 buttons, no mouse emulation
};

inline bool EqualsIgnoreCaseAscii (const char *pA, const char *pB)
{
	if (pA == nullptr || pB == nullptr)
	{
		return false;
	}
	while (*pA != '\0' && *pB != '\0')
	{
		char cA = *pA++;
		char cB = *pB++;
		if (cA >= 'A' && cA <= 'Z') cA = static_cast<char> (cA - 'A' + 'a');
		if (cB >= 'A' && cB <= 'Z') cB = static_cast<char> (cB - 'A' + 'a');
		if (cA != cB)
		{
			return false;
		}
	}
	return *pA == '\0' && *pB == '\0';
}

inline EJoystickMode ClassifyJoystickType (const char *pValue)
{
	if (pValue == nullptr || *pValue == '\0')
	{
		return EJoystickMode::TwoAxis;
	}
	if (EqualsIgnoreCaseAscii (pValue, "none") || EqualsIgnoreCaseAscii (pValue, "false"))
	{
		return EJoystickMode::None;
	}
	if (EqualsIgnoreCaseAscii (pValue, "4axis")
	    || EqualsIgnoreCaseAscii (pValue, "4axis_2")
	    || EqualsIgnoreCaseAscii (pValue, "fcs")
	    || EqualsIgnoreCaseAscii (pValue, "ch"))
	{
		return EJoystickMode::FourAxis;
	}
	return EJoystickMode::TwoAxis;
}

/// \brief Feed one line of dosbox.conf into the [joystick] section tracker.
inline void ParseJoystickConfLine (bool &rInJoystickSection, const char *pLine,
				   EJoystickMode &rMode)
{
	if (pLine == nullptr)
	{
		return;
	}

	// Skip leading spaces/tabs.
	const char *p = pLine;
	while (*p == ' ' || *p == '\t')
	{
		p++;
	}

	if (*p == '\0' || *p == '#' || *p == ';' || *p == '\r' || *p == '\n')
	{
		return;
	}

	// Section header: [name]
	if (*p == '[')
	{
		p++;
		while (*p == ' ' || *p == '\t') p++;
		const char *pStart = p;
		while (*p != '\0' && *p != ']' && *p != '\r' && *p != '\n') p++;
		const char *pEnd = p;
		while (pEnd > pStart && (pEnd[-1] == ' ' || pEnd[-1] == '\t')) pEnd--;

		char Section[32];
		const size_t nLen = static_cast<size_t> (pEnd - pStart);
		if (nLen < sizeof Section)
		{
			std::memcpy (Section, pStart, nLen);
			Section[nLen] = '\0';
			rInJoystickSection = EqualsIgnoreCaseAscii (Section, "joystick");
		}
		else
		{
			rInJoystickSection = false;
		}
		return;
	}

	if (!rInJoystickSection)
	{
		return;
	}

	// key = value
	const char *pEq = std::strchr (p, '=');
	if (pEq == nullptr)
	{
		return;
	}

	const char *pKeyEnd = pEq;
	while (pKeyEnd > p && (pKeyEnd[-1] == ' ' || pKeyEnd[-1] == '\t')) pKeyEnd--;

	char Key[32];
	const size_t nKeyLen = static_cast<size_t> (pKeyEnd - p);
	if (nKeyLen == 0 || nKeyLen >= sizeof Key)
	{
		return;
	}
	std::memcpy (Key, p, nKeyLen);
	Key[nKeyLen] = '\0';
	if (!EqualsIgnoreCaseAscii (Key, "joysticktype"))
	{
		return;
	}

	const char *pVal = pEq + 1;
	while (*pVal == ' ' || *pVal == '\t') pVal++;

	const char *pValEnd = pVal;
	while (*pValEnd != '\0' && *pValEnd != '\r' && *pValEnd != '\n'
	       && *pValEnd != '#' && *pValEnd != ';')
	{
		pValEnd++;
	}
	while (pValEnd > pVal && (pValEnd[-1] == ' ' || pValEnd[-1] == '\t')) pValEnd--;

	char Value[32];
	const size_t nValLen = static_cast<size_t> (pValEnd - pVal);
	if (nValLen >= sizeof Value)
	{
		return;
	}
	std::memcpy (Value, pVal, nValLen);
	Value[nValLen] = '\0';

	rMode = ClassifyJoystickType (Value);
}

/// \brief Parse a full dosbox.conf text buffer (used by host unit tests).
inline EJoystickMode ParseJoystickConf (const char *pConfText)
{
	EJoystickMode Mode = EJoystickMode::TwoAxis;
	if (pConfText == nullptr)
	{
		return Mode;
	}

	bool bInJoystick = false;
	const char *p = pConfText;
	while (*p != '\0')
	{
		const char *pNl = std::strchr (p, '\n');
		const size_t nLen = pNl != nullptr
				    ? static_cast<size_t> (pNl - p)
				    : std::strlen (p);
		char Line[256];
		const size_t nCopy = nLen < sizeof Line - 1 ? nLen : sizeof Line - 1;
		std::memcpy (Line, p, nCopy);
		Line[nCopy] = '\0';

		ParseJoystickConfLine (bInJoystick, Line, Mode);

		if (pNl == nullptr)
		{
			break;
		}
		p = pNl + 1;
	}

	return Mode;
}

} // namespace bare_gamepad
