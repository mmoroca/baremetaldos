//
// bare_video.cpp
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// BM-DOS - video backend.
//
// Takes the XRGB8888 frames DOSBox-core produces and puts them on the HDMI
// display through Circle's frame buffer.
//
// Design notes that matter for later:
//
//  * The frame buffer is allocated once and never resized.  Re-allocating it
//    from inside a running emulator is possible in Circle but slow (the
//    firmware has to renegotiate the mode) and it invalidates pointers the
//    GPU holds.  We allocate a fixed mode (see BareVideoInit) and scale every
//    DOSBox frame into it.  DOSBox's native modes are small (320x200 ...
//    800x600), so the scale is nearest-neighbour with letterboxing, which
//    costs a fraction of what the CPU emulation costs.
//
//  * 320x200 and 640x400 get the classic 5:6 vertical stretch so text does
//    not look squashed, the same correction DOSBox applies by default.
//
//  * Presentation runs on core 0 in this milestone.  Moving it to core 1
//    (as pc-286-bare-metal, pi-mame and ZXMetalCircle do) only touches this
//    file, so the interface is kept free of core assumptions.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#include "bare_env.h"

#include <circle/bcmframebuffer.h>
#include <circle/chargenerator.h>
#include <circle/logger.h>
#include <circle/memory.h>
#include <circle/synchronize.h>
#include <circle/util.h>

#include <cstdint>
#include <cstdio>

static const char FromVideo[] = "video";

namespace {

CBcmFrameBuffer *s_pFrameBuffer = nullptr;

unsigned s_nModeWidth = 0;
unsigned s_nModeHeight = 0;

// Destination geometry for the current source size.
unsigned s_nSrcWidth = 0;
unsigned s_nSrcHeight = 0;
unsigned s_nDstWidth = 0;
unsigned s_nDstHeight = 0;
unsigned s_nDstX = 0;
unsigned s_nDstY = 0;

// Presents left before the boot text is wiped from underneath the picture (see
// BareVideoPresent).  Zero means "nothing to do", which is the normal case.
unsigned s_nWipeAfterPresents = 0;

// How many frames have reached the screen since the port started.  Used only
// for the heartbeat above.
unsigned s_nPresentedSinceStart = 0;

u32 *s_pRowBuffer = nullptr;
u32 *s_pRowBuffer2 = nullptr;		// second row, for vertical interpolation
unsigned s_nRowBufferPixels = 0;

// Precomputed horizontal box-filter tables, rebuilt only when (nSrcW, nDstW)
// changes.  Recomputing fixed-point spans and 48-bit reciprocals inside
// ResampleRowBox() for every source row of every frame cost ~4.7 ms/frame in
// 320x200 (Doom) and ~9.1 ms/frame in 640x400 (DOS text) on a Pi 400 at
// 640x480.  For all practical DOS aspect scales (any upscale -> <= 2 taps;
// downscales up to 2x -> <= 3 taps), the indices and 8-bit weights (sum 256)
// are constant across all rows and fit in L1 D-cache (~2-5 KB).  Extreme
// downscales (> 2x) fall back to ResampleRowBox().
enum EHorizMode
{
	HorizBox = 0,
	HorizIdentity,
	Horiz2Tap,
	Horiz3Tap
};

struct THoriz2Tap
{
	u16 nIdx0;
	u8  nDelta;	// 0 (single tap) or 1 (blend with nIdx0 + 1, always in bounds)
	u8  nW1;	// 0..255; weight of nIdx0 is 256 - nW1
};

struct THoriz3Tap
{
	u16 nIdx0;
	u8  nD1;	// 0 or 1, always in bounds
	u8  nD2;	// 0, 1, or 2, always in bounds
	u16 nW0;	// 0..256
	u8  nW1;	// 0..255
	u8  nW2;	// 0..255; nW0 + nW1 + nW2 == 256 always
};

EHorizMode s_eHorizMode = HorizBox;
unsigned s_nHorizSrcW = 0;
unsigned s_nHorizDstW = 0;
THoriz2Tap *s_pHoriz2 = nullptr;
THoriz3Tap *s_pHoriz3 = nullptr;
unsigned s_nHoriz2Cap = 0;
unsigned s_nHoriz3Cap = 0;

// Two cached staging buffers in HEAP_LOW (< 1 GB, 64-byte aligned) for
// asynchronous double-buffered CBcmFrameBuffer::SetArea() blits.
// Circle maps VideoCore's HDMI framebuffer above m_nMemSize as ATTRINDX_DEVICE
// (Device-nGnRE: non-gathering, no write-combining), so composing into cached
// Normal RAM and blitting with SetArea() (2D DMA on Pi 3/4, memcpy on Pi 5)
// avoids per-pixel device writes.  Double buffering lets the ~3.35 ms 2D DMA
// overlap with DOSBox emulation and scaling of the next frame.  If HEAP_LOW
// only fits one buffer above LowHeapGuardBytes (Pi 3 headroom), we keep 1
// buffer and wait for its completion callback before returning.
void *s_pScaledRaw[2] = { nullptr, nullptr };
u32 *s_pScaledBuf[2] = { nullptr, nullptr };
unsigned s_nScaledBufCount = 0;		// 0 (direct FB), 1 (sync), or 2 (async)
unsigned s_nScaledPixels = 0;
unsigned s_nWriteBuf = 0;
boolean s_bScaledAllocFailed = FALSE;
volatile u32 s_nDMABusy = 0;

static void OnDMAComplete (void *)
{
	__atomic_store_n (&s_nDMABusy, 0u, __ATOMIC_RELEASE);
}

static void WaitForDMA (void)
{
	while (__atomic_load_n (&s_nDMABusy, __ATOMIC_ACQUIRE) != 0u)
	{
		// Spin until the previous frame's DMA IRQ clears s_nDMABusy.
	}
}

static void FreeScaledBuffers (void)
{
	WaitForDMA ();
	for (unsigned i = 0; i < 2u; i++)
	{
		if (s_pScaledRaw[i] != nullptr)
		{
			CMemorySystem::HeapFree (s_pScaledRaw[i]);
			s_pScaledRaw[i] = nullptr;
			s_pScaledBuf[i] = nullptr;
		}
	}
	s_nScaledBufCount = 0;
	s_nScaledPixels = 0;
	s_nWriteBuf = 0;
}

// Per-window presentation timing (microseconds): CPU scaling vs SetArea blit.
u64 s_nScaleMicros = 0;
u64 s_nBlitMicros = 0;
unsigned s_nTimedPresents = 0;

CCharGenerator s_Font;

// Status text geometry.  Top-left corner, one font height per line, with a
// one-line gap from the edge.  Fixed, so the position does not depend on the
// source mode DOSBox happens to be in.
const unsigned STATUS_X = 8;
const unsigned STATUS_TOP = 8;
const unsigned PanelMargin = 8;	// gap between the status line and the screen edge
// No cap: the display is 1080 lines at 16+2 pixels per line, so there is room
// for sixty.  The old cap of 24 was a guess that turned out to be exactly the
// number of lines the boot needs, which is why the interesting part - what
// happens after "core: load" - was being written and thrown away.
const unsigned STATUS_MAX_LINES = 60;

// True once the text on screen has scrolled: after that the top line is no
// longer "BM-DOS <snapshot>", so it is no longer safe to wipe the screen.
bool s_bStatusScrolled = false;

// Cleared as soon as the emulator has something of its own to show.  The status
// column lives in the top-left corner and DOSBox's 640x400 output is scaled and
// centred right on top of it, so from the first real frame onwards the status
// text would be covering the C: prompt it exists to explain.  Up to then it is
// the only thing on screen and worth every line.
bool s_bStatusEnabled = true;

// Frame accounting, so the frame loop can tell "the emulator is working" from
// "the emulator has stopped".  BareMicros() is the CPU's counter register: no
// device access, safe from any task.
u64 s_nFramesPresented = 0;
u64 s_nDuplicatePresents = 0;
u64 s_nLastFrameMicros = 0;

// .65g: how many of the presented frames were DIFFERENT from the one before.
//
// This is the number the governor needed and did not have.  "Nothing has been
// presented for a second" cannot mean "the machine is idle" on a DOS prompt,
// because a prompt presents seventy frames a second of the same picture - so
// the governor never saw a quiet machine, stayed busy, and walked to 1800 MHz
// on a screen doing nothing.  A frame that is identical to the last one is an
// emulator that is running and not producing; that is what idle looks like
// from here, and it is cheap to compute: a hash of every 64th word while the
// mirror is being written anyway, which is the copy this function already does.
u64 s_nFramesChanged = 0;
u64 s_nLastFrameHash = 0;
boolean s_bLastFrameHashValid = FALSE;

// Line cursor for BareVideoStatusPrint().  Owned here rather than by the
// caller so that the kernel's own progress lines and the core's log messages
// (which arrive through BareLog) share one column and cannot overlap.
unsigned s_nStatusCursor = 0;

// The top two lines after BareVideoStatusReset() ("BM-DOS ..." and
// "by @mmoroca ...") stay pinned at the top of the screen inside a 4-row
// single-line MS-DOS box (rows 0..3); every subsequent status line flows
// through the scrolling region below it (rows 4 .. nLines-1).
constexpr unsigned HEADER_TEXT_LINES = 2;
constexpr unsigned HEADER_BOX_LINES  = HEADER_TEXT_LINES + 2;
constexpr size_t   STATUS_LINE_CHARS = 128;

bool     s_bHeaderArmed = false;
unsigned s_nPinnedCount = 0;
char     s_PinnedLines[HEADER_TEXT_LINES][STATUS_LINE_CHARS];

unsigned s_nScrollCount = 0;
char     s_ScrollLines[STATUS_MAX_LINES][STATUS_LINE_CHARS];

// The status line.  Off by default: it is a diagnostic, and a diagnostic drawn
// over the picture is something you turn on when you want it.  The PetSis key
// toggles it (see bare_libretro.cpp for the key, kernel.cpp for the drawing).
boolean s_bFooterVisible = FALSE;
unsigned s_nFooterMode = 0;	// 0 = hidden, 1 = basic, 2 = perf+audio, 3 = full
bool s_bStatusMuted = false;

// One slot per line of the top-right corner, each remembering the rectangle it
// drew last time so that it can erase exactly that.  Two slots are in use:
//
//   0  the status panel (diagnostic, toggled with PetSis, persistent)
//   1  a message from the core ("CPU speed: fixed 23880 cycles", transient)
//
// They share the mechanism on purpose.  Before this, the panel was drawn
// bottom-left and the core's message was drawn bottom-left by another function
// that had no way to erase itself - so they landed on top of each other and the
// loser stayed on screen for ever.  DOSBox does not draw that message: it comes
// through RETRO_ENVIRONMENT_SET_MESSAGE, i.e. to this file, which is exactly
// why it can be moved and erased.
struct TLineSlot
{
	unsigned nX;
	unsigned nY;
	unsigned nWidth;
	unsigned nHeight;

	// The text as it was last given.  Kept here, not in the caller, because
	// the present path repaints the slots once per frame: the panel is one
	// line that changes every second, but the *repaint* has to happen every
	// frame or a game that redraws its screen would wipe it.  256 bytes fits
	// the full panel line including the trailing network/IP status field.
	char Text[256];
};

constexpr unsigned MaxSlots = 2;
TLineSlot s_Slots[MaxSlots] = {};

// ---------------------------------------------------------------------------
// The mirror: the source frame, kept exactly as the core handed it over
// ---------------------------------------------------------------------------
//
// Why a copy of the source is needed at all, and why this is the fix for two
// different problems at once:
//
//   * The status lines are drawn *on top of* the picture.  DOS never repaints
//     the corner they live in, so when a line moves, grows, shrinks or is
//     erased, the pixels underneath it are simply gone - the only thing that
//     could restore them is the next frame, and that frame does not include
//     the region the line covered.  That is the dirt the panel leaves behind.
//   * When the picture is scaled, only part of the frame buffer belongs to the
//     emulator: the letterbox bars around it do not.  Repainting the whole
//     bars for every frame is pure cost.
//
// With the source frame kept, the present path only has to recompute the
// regions that are *visible*: the destination rectangle and any line slot that
// is currently drawn.  Everything else in the frame buffer is either correct
// already or about to be overwritten.  A skipped present (the core says
// "nothing changed") still repaints those regions, which is what makes a line
// erase properly even when the emulator is not drawing.
//
// The buffer is a handful of MB at 640x400 and 2 MB at 1920x1080 - see the
// per-frame cost table in README.  It is allocated once, when the source
// geometry first changes, and never grows again.
// The aspect ratio the core reports (retro_system_av_info::geometry), and
// whether it has said anything yet.  0 = nothing heard, use the built-in rule.
// The rate the core says it is running at, in millihertz (16666 = 59.994 Hz,
// 14285 = 70.007 Hz).  Zero until the core says something; the frame loop then
// paces at 60, which is what it always did.
unsigned s_nCoreRefreshMHz = 0;		// what the rest of the port paces against

unsigned s_nCoreAspectX = 0;
unsigned s_nCoreAspectY = 0;
boolean s_bAspectFromCore = FALSE;


u32 *FrameBufferWords (void)
{
	return reinterpret_cast<u32 *> (
		static_cast<uintptr_t> (s_pFrameBuffer->GetBuffer ()));
}

// Integer scale that fits the current mode, regardless of source size.
unsigned MaxIntegerScale (unsigned nSrcWidth, unsigned nSrcHeight, unsigned nYStretchNum,
			  unsigned nYStretchDen)
{
	const unsigned nEffHeight = nSrcHeight * nYStretchNum / nYStretchDen;
	unsigned nScaleX = s_nModeWidth / nSrcWidth;
	unsigned nScaleY = nEffHeight ? s_nModeHeight / nEffHeight : 0;

	unsigned nScale = nScaleX < nScaleY ? nScaleX : nScaleY;

	return nScale ? nScale : 1;
}

void ComputeDestination (unsigned nSrcWidth, unsigned nSrcHeight)
{
	if (nSrcWidth == s_nSrcWidth && nSrcHeight == s_nSrcHeight)
	{
		return;
	}

	s_nSrcWidth = nSrcWidth;
	s_nSrcHeight = nSrcHeight;

	// Remember the previous destination rectangle *before* the block extracted
	// by scripts/hostcheck/gen-scaling.py so the host test does not inherit
	// unused locals, while ComputeDestination() can still detect a shrink/shift
	// and wipe the newly exposed margins below.
	const unsigned nPrevX = s_nDstX;
	const unsigned nPrevY = s_nDstY;
	const unsigned nPrevW = s_nDstWidth;
	const unsigned nPrevH = s_nDstHeight;

	// Vertical stretch, in twentieths of a pixel so that the two values the
	// core uses come out exact: 320x200 is a 4:3 picture in square pixels and
	// needs 6/5 = 1.2x vertically; everything else is 1:1.  The core overrides
	// this through its own aspect_ratio, which wins when it says something
	// (BareVideoSetSourceAspect), because the core is the one that knows what
	// the VGA is doing; this is the fallback for when it says nothing.
	const boolean bStretch = (nSrcHeight == 200 || nSrcHeight == 400)
				 && !s_bAspectFromCore;
	const unsigned nStretchNum = bStretch ? 6 : 5;
	const unsigned nStretchDen = bStretch ? 5 : 5;

	// The destination rectangle: the largest 4:3 picture the mode can hold,
	// centred.  Computed as one decision instead of two independent clamps,
	// because the failure mode of two clamps is a picture squashed on one
	// axis - which is what 720x400 gave on a 16:9 mode: 1440x800, a ratio of
	// 1.80, i.e. a text screen stretched a third too wide.
	//
	// Aspect first, size second:
	//
	//   1. take the usable height (the whole mode height: the status panel is
	//      painted *over* the picture now, not in a strip reserved below it);
	//   2. work out the width that height implies for a 4:3 picture;
	//   3. if that width does not fit, derive the height from the width.
	//
	// Integer scaling is kept where it is exact, because a DOS picture at an
	// exact multiple has square pixels and no resampling at all; only when it
	// is not exact is the picture fitted fractionally, which costs one
	// interpolated copy but keeps the shape right.
	// -----------------------------------------------------------------
	// The strip at the bottom belongs to the port, not to the emulator
	// -----------------------------------------------------------------
	//
	// .57: this is what the flicker was.  The panel is drawn on top of the
	// picture once a second, but the picture is *rescanned over it on every
	// frame* - the destination rectangle reaches the bottom of the mode, so
	// the text was overwritten 60 times a second and repainted once, i.e. it
	// was visible for one frame in sixty.  Erasing it first and drawing the
	// picture on top is not a fix; it is the same flicker with more work.
	//
	// So the picture gets the mode *minus* one line slot, and the strip that
	// is left is never written by the emulator.  Three consequences worth
	// naming:
	//
	//   * the panel costs nothing per frame (it is not repainted at all any
	//     more - see BareVideoPresent), which also removes the "repaint the
	//     slot into the emulator's fresh frame" gamble;
	//   * a message from the core (slot 1) is stable for the same reason;
	//   * the picture is the same size whether the panel is shown or not, so
	//     toggling it does not resize the screen and does not leave dirt.
	//
	// The lost 18 pixels come out of the letterbox, not out of the picture:
	// 4:3 in a 16:9 mode already wastes 25 % of the width, and the rectangle
	// is recomputed from what is left.
	const unsigned nSlotHeight = s_Font.GetCharHeight () + 2;
	const unsigned nReserved = nSlotHeight * MaxSlots;
	const unsigned nAvailW = s_nModeWidth;
	const unsigned nAvailH = s_nModeHeight > nReserved
			       ? s_nModeHeight - nReserved : s_nModeHeight;

	// Aspect the picture should have on screen, from the source: the core's
	// own aspect_ratio when it has said anything (it knows what the VGA is
	// doing), otherwise 4:3 - which is what every mode that matters here
	// already declares (retro_system_av_info::geometry.aspect_ratio for
	// 320x200, 640x480 and the text modes is 4/3 in dosbox-core).
	//
	// Note what is deliberately NOT done after this: the 6/5 vertical stretch
	// of 320x200 is not applied to the destination size.  It is already part
	// of the aspect, and applying it twice is how a picture ends up a fifth
	// taller than it should be.  The stretch stays where it belongs, in the
	// scaler's source height (see the nStretchNum use below), so that the
	// sampling grid matches the pixels and the *shape* comes out 4:3.
	unsigned nAspectNum = 4;
	unsigned nAspectDen = 3;
	if (s_bAspectFromCore)
	{
		nAspectNum = s_nCoreAspectX;
		nAspectDen = s_nCoreAspectY;
	}

	// The largest rectangle with that aspect which fits the mode.
	unsigned nFitW = nAvailH * nAspectNum / nAspectDen;
	unsigned nFitH = nAvailH;
	if (nFitW > nAvailW)
	{
		nFitW = nAvailW;
		nFitH = nAvailW * nAspectDen / nAspectNum;
	}

	// Integer scale where one reaches close to that rectangle, fractional
	// otherwise.
	//
	// An exact multiple has square pixels and no resampling: a 320x200 picture
	// at 4x looks like a DOS monitor.  But "the largest
	// integer scale that fits" wastes the mode badly - 640x400 on 1280x720 is
	// 640x480, a third of the screen - so the rule is the largest integer
	// scale whose rectangle fills at least 85 % of the area the aspect allows.
	// 85 % is where the border stops being noticeable; below that, the picture
	// is fitted fractionally, which costs one interpolated copy and keeps the
	// shape exact.
	//
	// The candidate rectangles come from the source's *grid* - width times an
	// integer, height times the same integer - and the aspect of each one is
	// checked before it is accepted, so a source whose grid is not 4:3 cannot
	// sneak a wrong shape in through the integer path.
	const unsigned nAreaAllowed = nFitW * nFitH;

	unsigned nDstW = 0;
	unsigned nDstH = 0;
	for (unsigned nScale = MaxIntegerScale (nSrcWidth, nSrcHeight,
						nStretchNum, nStretchDen);
	     nScale >= 1; nScale--)
	{
		// The source is sampled over a grid nStretchNum/nStretchDen taller,
		// so the destination is that much taller as well: 320x200 at 3x is
		// 960x720, and 960/720 = 4/3 with no further stretching.
		const unsigned nW = nSrcWidth * nScale;
		const unsigned nH = nSrcHeight * nScale;

		if (nW > nFitW || nH > nFitH)
		{
			continue;
		}

		// Aspect of this candidate, against the one wanted.  1/40 of the
		// ratio is the tolerance: 960x720 (exact) passes, 1280x800 (1.6
		// against 1.333) does not.
		const unsigned nDiff = nW * nAspectDen > nH * nAspectNum
					 ? nW * nAspectDen - nH * nAspectNum
					 : nH * nAspectNum - nW * nAspectDen;
		if (nDiff * 40 > nH * nAspectNum)
		{
			continue;
		}

		if (nW * nH * 100 >= nAreaAllowed * 85)
		{
			nDstW = nW;
			nDstH = nH;
			break;
		}

		if (nScale == 1)
		{
			break;
		}
	}

	if (nDstW != 0)
	{
		s_nDstWidth = nDstW;
		s_nDstHeight = nDstH;
	}
	else
	{
		// Fractional fit: the largest rectangle the aspect allows.  Exact
		// shape, no wasted border, one interpolated copy per frame.
		s_nDstWidth = nFitW;
		s_nDstHeight = nFitH;
	}

	// Never zero, whatever the arithmetic did: zero would make the loops below
	// divide by it.
	if (s_nDstWidth == 0)
	{
		s_nDstWidth = 1;
	}
	if (s_nDstHeight == 0)
	{
		s_nDstHeight = 1;
	}

	// Centred in the area the picture is allowed to use, which is the mode
	// minus the reserved strip at the bottom (see above).
	s_nDstX = (s_nModeWidth - s_nDstWidth) / 2;
	s_nDstY = (nAvailH - s_nDstHeight) / 2;

	// If a mode or aspect change shrank or shifted the destination rectangle
	// so it no longer covers the previous one, wipe the newly exposed margins
	// right after presenting this frame.
	if (nPrevW != 0 && nPrevH != 0
	    && (s_nDstX > nPrevX || s_nDstY > nPrevY
		|| s_nDstX + s_nDstWidth < nPrevX + nPrevW
		|| s_nDstY + s_nDstHeight < nPrevY + nPrevH))
	{
		s_nWipeAfterPresents = 1;
	}

	if (s_nDstWidth > s_nRowBufferPixels)
	{
		delete[] s_pRowBuffer;
		delete[] s_pRowBuffer2;
		s_pRowBuffer = new u32[s_nDstWidth];
		s_pRowBuffer2 = new u32[s_nDstWidth];
		s_nRowBufferPixels = (s_pRowBuffer != nullptr && s_pRowBuffer2 != nullptr)
				   ? s_nDstWidth : 0;

		if (s_pRowBuffer == nullptr || s_pRowBuffer2 == nullptr)
		{
			// One of the two failed: drop both, so the scaler takes the
			// replicate path instead of dereferencing half a pair.
			delete[] s_pRowBuffer;
			delete[] s_pRowBuffer2;
			s_pRowBuffer = nullptr;
			s_pRowBuffer2 = nullptr;
		}
	}
}

// Circle maps VideoCore's framebuffer memory above ARM RAM as ATTRINDX_DEVICE
// (translationtable64.cpp:137-147).  On AArch64, any unaligned store to Device
// memory raises a synchronous Alignment Fault (Data Abort).  GCC targeting
// Cortex-A53 (Pi 3) auto-vectorises contiguous u32 loops (such as MixRow) into
// 128-bit NEON stores (`str q`), which faulted when BareVideoPresentGrid()
// scaled the 640x448 Setup grid to 1280x720 (nDstW=1029, nDstX=125 -> byte
// offset 500, not 16-byte aligned).  Writing through `volatile u32` guarantees
// strictly 32-bit aligned stores to Device memory across all CPUs and offsets.
constexpr unsigned MaxDeviceRowPixels = 2048u;
alignas(16) u32 s_DeviceRowScratch[MaxDeviceRowPixels];

static inline void WriteFramebufferRow (u32 *pDst, const u32 *pSrc, unsigned nCount)
{
	volatile u32 *pOut = pDst;
	for (unsigned i = 0; i < nCount; i++)
	{
		pOut[i] = pSrc[i];
	}
}

static inline void FillFramebufferSpan (u32 *pDst, u32 nColor, unsigned nCount)
{
	volatile u32 *pOut = pDst;
	for (unsigned i = 0; i < nCount; i++)
	{
		pOut[i] = nColor;
	}
}

void FillRect (u32 *pDst, unsigned nPitch, unsigned nX, unsigned nY,
	       unsigned nWidth, unsigned nHeight, u32 nColor)
{
	if (nX >= s_nModeWidth || nWidth == 0)
	{
		return;
	}
	const unsigned nSpan = (nX + nWidth <= s_nModeWidth)
			     ? nWidth : (s_nModeWidth - nX);

	for (unsigned y = 0; y < nHeight; y++)
	{
		if (nY + y >= s_nModeHeight)
		{
			break;
		}

		FillFramebufferSpan (pDst + (nY + y) * nPitch + nX, nColor, nSpan);
	}
}

// CP437 single-line box-drawing glyphs (┌ ─ ┐ │ └ ┘), rendered across the full
// line pitch (nCharHeight + 2) so vertical bars connect from row to row with
// no 2-pixel inter-line gap.
bool IsBoxGlyph (u8 ch)
{
	return ch == 0xC4 || ch == 0xB3 || ch == 0xDA || ch == 0xBF
	       || ch == 0xC0 || ch == 0xD9;
}

u32 GetBoxGlyphBits (u8 ch, unsigned nLine, unsigned nCharHeight)
{
	const unsigned nMid = nCharHeight / 2;

	switch (ch)
	{
	case 0xC4:	// ─
		return nLine == nMid ? 0xFFU : 0x00U;
	case 0xB3:	// │
		return 0x10U;
	case 0xDA:	// ┌
		return nLine < nMid ? 0x00U : (nLine == nMid ? 0x1FU : 0x10U);
	case 0xBF:	// ┐
		return nLine < nMid ? 0x00U : (nLine == nMid ? 0xF0U : 0x10U);
	case 0xC0:	// └
		return nLine < nMid ? 0x10U : (nLine == nMid ? 0x1FU : 0x00U);
	case 0xD9:	// ┘
		return nLine < nMid ? 0x10U : (nLine == nMid ? 0xF0U : 0x00U);
	default:
		return 0x00U;
	}
}

// Circle's font puts the *leftmost* pixel of a glyph in the most significant
// bit of the line: CCharGenerator::GetPixel() tests (Line & (1 << (width-1-x))).
// Getting this backwards mirrors every character, which is exactly what the
// first boot showed ("DosBoxCircle" legible in a mirror - the old name, and the boot line says BM-DOS now).  Read the same bit
// Circle does.
void DrawText (u32 *pDst, unsigned nPitch, unsigned nX, unsigned nY,
	       const char *pText, u32 nColor)
{
	const unsigned nCharWidth = s_Font.GetCharWidth ();
	const unsigned nCharHeight = s_Font.GetCharHeight ();
	const unsigned nLineHeight = nCharHeight + 2;

	for (unsigned nLine = 0; nLine < nLineHeight; nLine++)
	{
		if (nY + nLine >= s_nModeHeight)
		{
			break;
		}

		unsigned nPosX = nX;
		for (const char *p = pText; *p != '\0'; p++, nPosX += nCharWidth)
		{
			const u8 ch = static_cast<u8> (*p);
			const u32 nBits = IsBoxGlyph (ch)
					? GetBoxGlyphBits (ch, nLine, nCharHeight)
					: (nLine < nCharHeight ? s_Font.GetPixelLine (*p, nLine) : 0U);

			for (unsigned nBit = 0; nBit < nCharWidth; nBit++)
			{
				if (nPosX + nBit >= s_nModeWidth)
				{
					break;
				}

				if ((nBits & (1U << (nCharWidth - 1 - nBit))) != 0)
				{
					pDst[(nY + nLine) * nPitch + nPosX + nBit] = nColor;
				}
			}
		}
	}
}


// ---------------------------------------------------------------------------
// Resampling: integer and fractional are not the same problem
// ---------------------------------------------------------------------------
//
// Until .58 there was only nearest-neighbour.  That is the right answer when the
// scale is an exact multiple (a 320x200 at 3x has square pixels and no
// resampling at all) and the *wrong* one when it is not - and that is what the
// user saw: "the characters in text mode have small defects".
//
// The two cases need different filters, and which one applies is already known
// because ComputeDestination() decides between an integer path and a
// fractional one:
//
//   * INTEGER (every source pixel becomes the same number of destination
//     pixels): replicate.  Blurring here would be a self-inflicted wound.
//
//   * FRACTIONAL (each destination pixel covers a different fraction of a
//     source pixel, e.g. 720x400 -> 912x684): a box filter - the exact area
//     average - removes the sampling beats (uneven pixel widths, strokes that
//     come out one pixel wide and then two) at the cost of being a little
//     softer.  That trade is what "que se vea suave" means in a DOS emulator,
//     and it is the same problem DOSBox solves with its normalNx scalers.
//
// The vertical pass is separable and cheap because a fractional scale repeats
// each source row once or twice: the row is resampled once and reused while the
// source row is the same.  Horizontally the filter runs per destination pixel
// with fixed-point weights, so there is no floating point per pixel.
//
// Cost: a handful of multiply-adds per pixel per axis.  At 912x684 and 60 Hz
// that is around 150 M ops/s, a few percent of one A72 core - and it lands on
// the side of the port that is *not* the interpreted CPU, so the panel's
// "pace" number is the check on whether the host is keeping up.

/// \brief Linear mix of two ARGB pixels, weight 0..256 on the second.
///
/// Packed RB (0x00FF00FF) + G (0x0000FF00) arithmetic: since nInv + nWeight ==
/// 256, each channel sum is at most 255 * 256 = 0xFF00, so B never carries
/// into R and R never overflows 32 bits.  Bit-for-bit identical to the three
/// scalar channel blends with two multiplies instead of six.
static inline u32 MixPixel (u32 nA, u32 nB, unsigned nWeight)
{
	const u32 nW = static_cast<u32> (nWeight);
	const u32 nInv = 256u - nW;

	const u32 nRB = (((nA & 0x00FF00FFu) * nInv + (nB & 0x00FF00FFu) * nW) >> 8)
			& 0x00FF00FFu;
	const u32 nG  = (((nA & 0x0000FF00u) * nInv + (nB & 0x0000FF00u) * nW) >> 8)
			& 0x0000FF00u;

	return nRB | nG;
}

/// \brief Mix two resampled rows vertically into pDst (restrict-qualified).
static void MixRow (const u32 * __restrict pA, const u32 * __restrict pB,
		    u32 * __restrict pDst, unsigned nCount, unsigned nWeight)
{
	const u32 nW = static_cast<u32> (nWeight);
	const u32 nInv = 256u - nW;

	for (unsigned nX = 0; nX < nCount; nX++)
	{
		const u32 nPixA = pA[nX];
		const u32 nPixB = pB[nX];

		const u32 nRB = (((nPixA & 0x00FF00FFu) * nInv
				+ (nPixB & 0x00FF00FFu) * nW) >> 8) & 0x00FF00FFu;
		const u32 nG  = (((nPixA & 0x0000FF00u) * nInv
				+ (nPixB & 0x0000FF00u) * nW) >> 8) & 0x0000FF00u;

		pDst[nX] = nRB | nG;
	}
}

/// \brief Resample one source row horizontally with a box filter.
static void ResampleRowBox (const u32 *pSrcRow, unsigned nSrcW,
			    u32 *pDstRow, unsigned nDstW)
{
	// 16 bits of fractional position.  nStep is the distance between two
	// destination pixels in source coordinates.
	//
	// The accumulators below are 64-bit on purpose.  With 32 bits they are
	// safe only while a destination pixel spans at most two source pixels
	// (255 x 2 x 65536 is just under 2^32), which is true of every scale this
	// port actually uses - and false the moment something reduces by more
	// than 2, where they wrap and produce colours with no relation to the
	// picture.  The generator's test drives the function at 640 -> 1 to keep
	// that case honest; 64-bit registers cost nothing on AArch64 and remove
	// the cliff instead of documenting where it is.
	constexpr unsigned FracBits = 16;
	constexpr unsigned FracOne = 1u << FracBits;

	unsigned nPos = 0;
	const unsigned nStep = (nSrcW << FracBits) / nDstW;

	// One reciprocal instead of a divide per pixel.
	//
	// Three 32-bit divides per output pixel is ~50 cycles each on a Cortex-A72
	// (there is no hardware integer divide), and at 1392x1044 that alone is
	// 200 ms per frame - more than the frame budget of a 70 Hz mode.  So the
	// reciprocal of the span is computed once per row and each pixel costs a
	// multiply and a shift.
	//
	// Two details that are not cosmetic, both found by the generator's test:
	//
	//   * the reciprocal is floored, so a multiply-shift alone always rounds
	//     *down*: a flat white row came out 254.  Half an ulp is added before
	//     the shift, which makes it round to nearest and gives 255 back.
	//   * 32 bits of reciprocal is not enough when the span is large: at
	//     640 -> 1 the reciprocal is 102.4 and the truncation alone loses a
	//     level off every channel.  48 bits costs nothing (the product still
	//     fits in 64: the accumulator is at most 255 x nStep, and nStep x
	//     2^48/nStep is 255 x 2^48 = 7.2e16) and the error becomes invisible
	//     even at the extreme.
	//   * nWeightSum is nStep for every pixel except possibly the last, where
	//     the clamp to nSrcW can cut the span short.  Those pixels take the
	//     true divide, which is at most one per row.
	constexpr unsigned InvBits = 48;
	constexpr u64 InvOne = 1ull << InvBits;
	constexpr u64 nHalfUlp = InvOne / 2;

	const u64 nInvSpan = InvOne / nStep;

	for (unsigned nX = 0; nX < nDstW; nX++)
	{
		const unsigned nEnd = nPos + nStep;

		const unsigned nFirst = nPos >> FracBits;
		unsigned nLast = (nEnd - 1) >> FracBits;
		if (nLast >= nSrcW)
		{
			nLast = nSrcW - 1;
		}

		unsigned nWeightSum = 0;
		u64 nR = 0, nG = 0, nB = 0;

		for (unsigned nI = nFirst; nI <= nLast; nI++)
		{
			const unsigned nPixStart = nI << FracBits;
			const unsigned nPixEnd = nPixStart + FracOne;

			const unsigned nFrom = nPos > nPixStart ? nPos : nPixStart;
			const unsigned nTo = nEnd < nPixEnd ? nEnd : nPixEnd;
			if (nTo <= nFrom)
			{
				continue;
			}

			const unsigned nWeight = nTo - nFrom;
			const u32 nPixel = pSrcRow[nI];

			nR += static_cast<u64> ((nPixel >> 16) & 0xFF) * nWeight;
			nG += static_cast<u64> ((nPixel >> 8) & 0xFF) * nWeight;
			nB += static_cast<u64> (nPixel & 0xFF) * nWeight;
			nWeightSum += nWeight;
		}

		if (nWeightSum == 0)
		{
			nWeightSum = 1;		// unreachable; keeps the divide defined
		}

		// nWeightSum == nStep for every pixel except the last, where the
		// clamp to nSrcW can cut it short; the reciprocal is therefore
		// exact enough everywhere and the one true divide stays for the
		// last pixel only when it differs.
		unsigned nR8, nG8, nB8;
		if (nWeightSum == nStep)
		{
			nR8 = static_cast<unsigned> ((nR * nInvSpan + nHalfUlp) >> InvBits);
			nG8 = static_cast<unsigned> ((nG * nInvSpan + nHalfUlp) >> InvBits);
			nB8 = static_cast<unsigned> ((nB * nInvSpan + nHalfUlp) >> InvBits);
		}
		else
		{
			nR8 = static_cast<unsigned> ((nR + nWeightSum / 2) / nWeightSum);
			nG8 = static_cast<unsigned> ((nG + nWeightSum / 2) / nWeightSum);
			nB8 = static_cast<unsigned> ((nB + nWeightSum / 2) / nWeightSum);
		}

		pDstRow[nX] = (nR8 << 16) | (nG8 << 8) | nB8;

		nPos = nEnd;
	}
}

/// \brief Precompute horizontal tap indices and 8-bit weights (sum 256).
static void EnsureHorizTable (unsigned nSrcW, unsigned nDstW)
{
	if (nSrcW == s_nHorizSrcW && nDstW == s_nHorizDstW)
	{
		return;
	}

	s_nHorizSrcW = nSrcW;
	s_nHorizDstW = nDstW;
	s_eHorizMode = HorizBox;

	if (nSrcW == 0 || nDstW == 0 || nSrcW > 65535u)
	{
		return;
	}

	if (nSrcW == nDstW)
	{
		s_eHorizMode = HorizIdentity;
		return;
	}

	constexpr unsigned FracBits = 16;
	constexpr unsigned FracOne = 1u << FracBits;
	const unsigned nStep = (nSrcW << FracBits) / nDstW;

	if (nStep <= FracOne)
	{
		// Upscale (nSrcW < nDstW): every destination pixel overlaps at most 2
		// adjacent source pixels.
		if (nDstW > s_nHoriz2Cap)
		{
			delete[] s_pHoriz2;
			s_pHoriz2 = new THoriz2Tap[nDstW];
			s_nHoriz2Cap = s_pHoriz2 != nullptr ? nDstW : 0;
		}
		if (s_pHoriz2 == nullptr)
		{
			return;
		}

		unsigned nPos = 0;
		for (unsigned nX = 0; nX < nDstW; nX++)
		{
			const unsigned nEnd = nPos + nStep;
			const unsigned nFirst = nPos >> FracBits;
			unsigned nLast = (nEnd - 1u) >> FracBits;
			if (nLast >= nSrcW)
			{
				nLast = nSrcW - 1u;
			}

			unsigned nRaw0 = 0;
			unsigned nRaw1 = 0;
			for (unsigned nI = nFirst; nI <= nLast; nI++)
			{
				const unsigned nPixStart = nI << FracBits;
				const unsigned nPixEnd = nPixStart + FracOne;
				const unsigned nFrom = nPos > nPixStart ? nPos : nPixStart;
				const unsigned nTo = nEnd < nPixEnd ? nEnd : nPixEnd;
				if (nTo > nFrom)
				{
					if (nI == nFirst)
					{
						nRaw0 = nTo - nFrom;
					}
					else
					{
						nRaw1 = nTo - nFrom;
					}
				}
			}

			const unsigned nSum = nRaw0 + nRaw1;
			unsigned nW1 = nSum != 0
				     ? static_cast<unsigned> ((static_cast<u64> (nRaw1) * 256ull
							      + nSum / 2u) / nSum)
				     : 0u;

			THoriz2Tap Tap;
			if (nW1 == 0u || nFirst + 1u >= nSrcW)
			{
				Tap.nIdx0 = static_cast<u16> (nFirst);
				Tap.nDelta = 0u;
				Tap.nW1 = 0u;
			}
			else if (nW1 >= 256u)
			{
				Tap.nIdx0 = static_cast<u16> (nFirst + 1u);
				Tap.nDelta = 0u;
				Tap.nW1 = 0u;
			}
			else
			{
				Tap.nIdx0 = static_cast<u16> (nFirst);
				Tap.nDelta = 1u;
				Tap.nW1 = static_cast<u8> (nW1);
			}
			s_pHoriz2[nX] = Tap;
			nPos = nEnd;
		}

		s_eHorizMode = Horiz2Tap;
		return;
	}

	if (nStep <= 2u * FracOne)
	{
		// Moderate downscale (nDstW < nSrcW <= 2 * nDstW, e.g. 640->584,
		// 720->584): every destination pixel overlaps at most 3 source pixels.
		if (nDstW > s_nHoriz3Cap)
		{
			delete[] s_pHoriz3;
			s_pHoriz3 = new THoriz3Tap[nDstW];
			s_nHoriz3Cap = s_pHoriz3 != nullptr ? nDstW : 0;
		}
		if (s_pHoriz3 == nullptr)
		{
			return;
		}

		unsigned nPos = 0;
		for (unsigned nX = 0; nX < nDstW; nX++)
		{
			const unsigned nEnd = nPos + nStep;
			const unsigned nFirst = nPos >> FracBits;
			unsigned nLast = (nEnd - 1u) >> FracBits;
			if (nLast >= nSrcW)
			{
				nLast = nSrcW - 1u;
			}

			unsigned nRaw[3] = { 0u, 0u, 0u };
			for (unsigned nI = nFirst; nI <= nLast; nI++)
			{
				const unsigned nPixStart = nI << FracBits;
				const unsigned nPixEnd = nPixStart + FracOne;
				const unsigned nFrom = nPos > nPixStart ? nPos : nPixStart;
				const unsigned nTo = nEnd < nPixEnd ? nEnd : nPixEnd;
				if (nTo > nFrom)
				{
					const unsigned nSlot = nI - nFirst;
					if (nSlot < 3u)
					{
						nRaw[nSlot] = nTo - nFrom;
					}
				}
			}

			const unsigned nSum = nRaw[0] + nRaw[1] + nRaw[2];
			unsigned nW1 = nSum != 0
				     ? static_cast<unsigned> ((static_cast<u64> (nRaw[1]) * 256ull
							      + nSum / 2u) / nSum)
				     : 0u;
			unsigned nW2 = nSum != 0
				     ? static_cast<unsigned> ((static_cast<u64> (nRaw[2]) * 256ull
							      + nSum / 2u) / nSum)
				     : 0u;

			if (nW1 + nW2 > 256u)
			{
				if (nW1 >= nW2)
				{
					nW1 = 256u - nW2;
				}
				else
				{
					nW2 = 256u - nW1;
				}
			}

			THoriz3Tap Tap;
			if (nW1 >= 256u && nFirst + 1u < nSrcW)
			{
				Tap.nIdx0 = static_cast<u16> (nFirst + 1u);
				Tap.nD1 = 0u;
				Tap.nD2 = 0u;
				Tap.nW0 = 256u;
				Tap.nW1 = 0u;
				Tap.nW2 = 0u;
			}
			else if (nW2 >= 256u && nFirst + 2u < nSrcW)
			{
				Tap.nIdx0 = static_cast<u16> (nFirst + 2u);
				Tap.nD1 = 0u;
				Tap.nD2 = 0u;
				Tap.nW0 = 256u;
				Tap.nW1 = 0u;
				Tap.nW2 = 0u;
			}
			else
			{
				const unsigned nW0 = 256u - nW1 - nW2;
				Tap.nIdx0 = static_cast<u16> (nFirst);
				Tap.nD1 = (nFirst + 1u < nSrcW) ? 1u : 0u;
				Tap.nD2 = (nFirst + 2u < nSrcW) ? 2u : Tap.nD1;
				Tap.nW0 = static_cast<u16> (nW0);
				Tap.nW1 = static_cast<u8> (nW1);
				Tap.nW2 = static_cast<u8> (nW2);
			}
			s_pHoriz3[nX] = Tap;
			nPos = nEnd;
		}

		s_eHorizMode = Horiz3Tap;
	}
}

static void ResampleRow2Tap (const u32 * __restrict pSrcRow,
			     const THoriz2Tap * __restrict pTable,
			     u32 * __restrict pDstRow, unsigned nDstW)
{
	for (unsigned nX = 0; nX < nDstW; nX++)
	{
		const THoriz2Tap Tap = pTable[nX];
		const u32 nA = pSrcRow[Tap.nIdx0];
		const u32 nB = pSrcRow[Tap.nIdx0 + Tap.nDelta];
		const u32 nW1 = Tap.nW1;
		const u32 nW0 = 256u - nW1;

		const u32 nRB = (((nA & 0x00FF00FFu) * nW0
				+ (nB & 0x00FF00FFu) * nW1
				+ 0x00800080u) >> 8) & 0x00FF00FFu;
		const u32 nG  = (((nA & 0x0000FF00u) * nW0
				+ (nB & 0x0000FF00u) * nW1
				+ 0x00008000u) >> 8) & 0x0000FF00u;

		pDstRow[nX] = nRB | nG;
	}
}

static void ResampleRow3Tap (const u32 * __restrict pSrcRow,
			     const THoriz3Tap * __restrict pTable,
			     u32 * __restrict pDstRow, unsigned nDstW)
{
	for (unsigned nX = 0; nX < nDstW; nX++)
	{
		const THoriz3Tap Tap = pTable[nX];
		const u32 nA = pSrcRow[Tap.nIdx0];
		const u32 nB = pSrcRow[Tap.nIdx0 + Tap.nD1];
		const u32 nC = pSrcRow[Tap.nIdx0 + Tap.nD2];
		const u32 nW0 = Tap.nW0;
		const u32 nW1 = Tap.nW1;
		const u32 nW2 = Tap.nW2;

		const u32 nRB = (((nA & 0x00FF00FFu) * nW0
				+ (nB & 0x00FF00FFu) * nW1
				+ (nC & 0x00FF00FFu) * nW2
				+ 0x00800080u) >> 8) & 0x00FF00FFu;
		const u32 nG  = (((nA & 0x0000FF00u) * nW0
				+ (nB & 0x0000FF00u) * nW1
				+ (nC & 0x0000FF00u) * nW2
				+ 0x00008000u) >> 8) & 0x0000FF00u;

		pDstRow[nX] = nRB | nG;
	}
}

static inline void ResampleRowFast (const u32 *pSrcRow, unsigned nSrcW,
				    u32 *pDstRow, unsigned nDstW)
{
	switch (s_eHorizMode)
	{
	case HorizIdentity:
		memcpy (pDstRow, pSrcRow, nDstW * sizeof (u32));
		break;

	case Horiz2Tap:
		ResampleRow2Tap (pSrcRow, s_pHoriz2, pDstRow, nDstW);
		break;

	case Horiz3Tap:
		ResampleRow3Tap (pSrcRow, s_pHoriz3, pDstRow, nDstW);
		break;

	default:
		ResampleRowBox (pSrcRow, nSrcW, pDstRow, nDstW);
		break;
	}
}

} // namespace

// ---------------------------------------------------------------------------
// The display, and the two places where text can go
// ---------------------------------------------------------------------------
//
// There are exactly two ways anything can be written on the screen, and they
// exist because of a hard constraint: once the emulator draws, it owns the
// picture, and there is no console, no serial terminal and no window manager to
// fall back on.
//
//   BareVideoStatusPrint()   the boot overlay, top-left, in normal flow.  It
//                            carries the kernel's progress and the core's own
//                            log (bare_time.cpp routes every level here).  It
//                            steps aside on the first real frame, and comes
//                            back if the emulator stops (kernel.cpp's
//                            watchdog) - because a frozen picture explains
//                            nothing.
//
//   BareVideoFooter()        three lines in the bottom-left *on top of* the
//                            emulator, redrawn once a second.  DOS never fills
//                            the bottom of a 16:9 display, so this space is
//                            free; it is where keys, clocks, temperature and
//                            the sound device go.
//
// Both use Circle's built-in character generator (CCharGenerator), so there is
// no font data in this project and no library to link.
//
boolean BareVideoInit (unsigned nWidth, unsigned nHeight)
{
	// Virtual height is twice the physical one.  On the models where the
	// firmware grants two pages, SetVirtualOffset() then gives us flicker
	// free page flipping for free.  Where it does not, we simply write to
	// the visible page (set tearoff below if you see tearing).
	// If the mode asked for is not available, try the next one down instead of
	// failing: the whole point of a smaller mode is that the board can afford
	// it, and a monitor that refuses 1280x720 will usually take 1024x768.  The
	// list is ordered by how much work each mode is for the scaler.
	struct TMode { unsigned nW, nH; };
	static const TMode Fallbacks[] = {
		{ 1280,  720 }, { 1024,  768 }, {  800,  600 }, {  640,  480 },
	};
	const unsigned nFallbacks = sizeof Fallbacks / sizeof Fallbacks[0];

	TMode Try = { nWidth, nHeight };
	for (unsigned nAttempt = 0; ; nAttempt++)
	{
		s_pFrameBuffer = new CBcmFrameBuffer (Try.nW, Try.nH, 32,
						      Try.nW, Try.nH * 2);
		if (s_pFrameBuffer != nullptr && s_pFrameBuffer->Initialize ())
		{
			break;
		}

		delete s_pFrameBuffer;
		s_pFrameBuffer = nullptr;

		if (nAttempt >= nFallbacks)
		{
			CLogger::Get ()->Write (FromVideo, LogError,
						"Cannot initialise frame buffer %ux%u",
						nWidth, nHeight);
			return FALSE;
		}

		CLogger::Get ()->Write (FromVideo, LogWarning,
					"Display %ux%u refused, trying %ux%u",
					Try.nW, Try.nH,
					Fallbacks[nAttempt].nW, Fallbacks[nAttempt].nH);
		Try = Fallbacks[nAttempt];
	}

	s_nModeWidth  = s_pFrameBuffer->GetWidth ();
	s_nModeHeight = s_pFrameBuffer->GetHeight ();

	CLogger::Get ()->Write (FromVideo, LogNotice,
				"Display %ux%u (virtual %ux%u), pitch %u",
				s_nModeWidth, s_nModeHeight,
				s_pFrameBuffer->GetVirtWidth (),
				s_pFrameBuffer->GetVirtHeight (),
				s_pFrameBuffer->GetPitch ());

	// Clear the visible page only.  The firmware may have granted a virtual
	// height it could not actually back with memory (this is exactly what
	// "virtual 1920x2160" on a 1080p display is: twice the height, so page
	// flipping was *asked* for, not necessarily given).  Writing the second
	// page would be writing past the end of the buffer if it was not.
	BareVideoFill (0x00000000);

	// --- .72 probes: what the firmware actually gave us --------------------
	// .71 wrote these two with CLogger::Write() and nobody ever saw them: the
	// logger's target is Circle's console, which is a *different* frame buffer
	// from this one (that is the whole reason the boot log appears on top of the
	// picture).  A probe that goes to the log of the layer you are debugging is
	// not a probe.  They go through the status overlay now, which writes here:
	//
	//   "fb: virtual Wx2H"         -> the firmware granted the second page
	//   "fb: virtual WxH"          -> it granted one page only
	//   "fb: size < pitch*H"       -> the buffer cannot hold the mode asked for
	//
	// They are temporary and come out once the mode change is settled.
	{
		char Probe[96];

		snprintf (Probe, sizeof Probe, "fb: real %ux%u pitch %u size %u",
			  s_nModeWidth, s_nModeHeight,
			  s_pFrameBuffer->GetPitch (),
			  static_cast<unsigned> (s_pFrameBuffer->GetSize ()));
		BareVideoStatusPrint (Probe);

		snprintf (Probe, sizeof Probe, "fb: virtual %ux%u vb %u",
			  s_pFrameBuffer->GetVirtWidth (),
			  s_pFrameBuffer->GetVirtHeight (),
			  s_nModeHeight * 2);
		BareVideoStatusPrint (Probe);
	}

	return TRUE;
}

void BareVideoDeinit (void)
{
	delete[] s_pRowBuffer;
	s_pRowBuffer = nullptr;

	delete[] s_pRowBuffer2;
	s_pRowBuffer2 = nullptr;
	s_nRowBufferPixels = 0;

	delete[] s_pHoriz2;
	s_pHoriz2 = nullptr;
	s_nHoriz2Cap = 0;

	delete[] s_pHoriz3;
	s_pHoriz3 = nullptr;
	s_nHoriz3Cap = 0;
	s_nHorizSrcW = 0;
	s_nHorizDstW = 0;
	s_eHorizMode = HorizBox;

	FreeScaledBuffers ();
	s_bScaledAllocFailed = FALSE;

	delete s_pFrameBuffer;
	s_pFrameBuffer = nullptr;
}

static void PresentVisible (const u32 *pPixels, unsigned nWidth, unsigned nHeight,
			    unsigned nPitchBytes);

// Paints one line slot from the text it holds.  Defined further down, next to
// BareVideoLine() which fills that text in, but used by the present path - the
// slots are repainted on every frame, over the picture.
void DrawSlot (unsigned nSlot);

// Paints black everything the destination rectangle does not cover.  Used by
// the present path (see the wipe in BareVideoPresent), declared here because it
// is used above its definition.
static void BareVideoClearOutside (void);

// Erases one line slot: paints its remembered rectangle black and forgets its
// text.  Declared here for the same reason as DrawSlot() - it is used above its
// definition, by the panel switch.
static void ClearSlot (unsigned nSlot);

// Samples the source frame for the governor's static-screen detector without
// copying the frame buffer.
static void UpdateFrameHash (const u32 *pPixels, unsigned nWidth, unsigned nHeight,
			     unsigned nPitchBytes);

void BareVideoPresent (const u32 *pPixels, unsigned nWidth, unsigned nHeight,
		       unsigned nPitchBytes)
{
	// First real frame from the emulator: the screen is DOS's from now on.
	// Stop writing status lines - but do NOT wipe the screen here.
	//
	// It used to call BareVideoFill(0) at this point, "so the boot log does not
	// sit on top of the C: prompt".  That was wrong twice over, and .69 showed
	// it as a black screen with nothing on it:
	//
	//   * the line that provokes this is DOS's own log (see the [libretro
	//     DEBUG] ones in Circle's log), which is written through CLogger - and
	//     CLogger's target is Circle's console, a *different* frame buffer.  So
	//     this wipe removed the port's own status text and left the console's
	//     text exactly where it was.  What it cleaned was the one thing that was
	//     not in the way;
	//   * and it did it on the FIRST frame, which is not DOS's C: prompt but
	//     whatever the core had ready after retro_load_game - in practice a
	//     black screen.  The boot produced a wipe, and then a wait of seconds
	//     before anything was drawn into it.
	//
	// The order that does what the comment always wanted: let the first frame be
	// drawn, and wipe once *behind* it (the flag below), so the boot text goes
	// and the picture that replaced it stays.  Two presents of margin, because a
	// mode can arrive twice (one from retro_get_system_av_info, one from the
	// first render).
	if (s_bStatusEnabled && pPixels != nullptr && nWidth != 0 && nHeight != 0)
	{
		s_bStatusEnabled = false;
		s_bStatusScrolled = true;
		s_nWipeAfterPresents = 2;
	}

	if (pPixels == nullptr)
	{
		// "Same picture as last time": DOSBox-core passes a null buffer when
		// it has nothing new to upload, and the frontend is expected to show
		// what it already has.  Counted separately because the two cases mean
		// very different things: a growing duplicate count with a live
		// emulator is normal, and a frozen duplicate count means the emulator
		// is not even presenting.
		s_nDuplicatePresents++;
		return;
	}

	s_nFramesPresented++;
	s_nLastFrameMicros = BareMicros ();

	// Note for whoever reads this next: presenting a DOSBox frame does NOT
	// clear the status text, because the emulator's output is drawn inside the
	// letterboxed destination rectangle in the middle of the screen while the
	// status column lives in the top-left corner.  They only overlap when the
	// source is 1920 wide, which DOSBox never produces.
	if (s_pFrameBuffer == nullptr || pPixels == nullptr || nWidth == 0 || nHeight == 0)
	{
		return;
	}

	// Track whether the picture changed (every 64th word, directly from
	// pPixels with zero copy) so the governor can detect an idle DOS prompt.
	UpdateFrameHash (pPixels, nWidth, nHeight, nPitchBytes);

	PresentVisible (pPixels, nWidth, nHeight, nPitchBytes);

	// --- heartbeat ---------------------------------------------------------
	// One line per 120 presents, for the whole first second of the picture, and
	// nothing after that.  The .69 boot ended on a black screen and nothing on
	// it said whether the core was presenting black frames, presenting nothing,
	// or presenting into memory that is not on screen - three very different
	// faults that look identical from the sofa.  These numbers tell them apart:
	//
	//   "presents 120 640x400" repeating  -> the core is alive and drawing
	//   it stops after the first line      -> the core stopped after one frame
	//   it never appears at all            -> BareVideoPresent is not called
	//
	// Only during the first second, so a release build does not scribble on the
	// screen for ever.
	// Same lesson as the probes: written through the overlay, because the logger
	// goes to Circle's console and the console is not this frame buffer.
	s_nPresentedSinceStart++;
	if (s_nPresentedSinceStart <= 120 && s_nPresentedSinceStart % 40 == 0)
	{
		char Beat[64];
		snprintf (Beat, sizeof Beat, "picture: %u presents, source %ux%u",
			  s_nPresentedSinceStart, nWidth, nHeight);
		BareVideoStatusPrint (Beat);
	}

	// The wipe described above, now that the picture is on screen, and it touches
	// ONLY the margins - never a pixel of the picture.  .70 painted the mode
	// black and presented the frame again, which is a black frame on the wire
	// between two identical pictures: that is the extra flash the boot showed,
	// "welcome -> black -> welcome".
	if (s_nWipeAfterPresents > 0)
	{
		s_nWipeAfterPresents = 0;

		// Ensure any async DMA writing the new or previous frame finishes
		// before clearing the margins around the active rectangle.
		WaitForDMA ();

		// Only the margins, and after the picture: no black frame, no second
		// present of the same frame, no flash.  .70 did "fill + present again"
		// and that is the black frame the boot was showing between two copies
		// of the welcome screen.
		BareVideoClearOutside ();

		// The slots live in the bottom margin that was just cleared.
		for (unsigned nSlot = 0; nSlot < MaxSlots; nSlot++)
		{
			DrawSlot (nSlot);
		}
	}

	// The line slots are NOT repainted here any more, and that is the .57 fix
	// for the flicker rather than an omission.
	//
	// Until .56 the picture was presented over the whole mode and the slots
	// were drawn on top of it afterwards, once per frame, because the next
	// frame would overwrite them.  Sixty presents and sixty repaints a second
	// is sixty chances for the panel to be caught half-drawn by the display,
	// and the visible result was a line that flickered whenever the emulator
	// was repainting the area under it - which is the flicker seen on screen.
	//
	// Now the picture is confined to the mode minus one slot per line
	// (ComputeDestination reserves it), so the emulator cannot touch the strip
	// the slots live in and there is nothing to repaint.  A slot is drawn when
	// its text changes - once a second for the panel - and it stays.
}

// --- .65g / .95: did this frame say anything? ------------------------------
// Every 64th word, FNV-ish, read directly from DOSBox's source buffer.
// At 320x200 that is 1000 words and at 640x400 it is 4000 words - a few
// microseconds, with zero heap mirror and zero per-frame memcpy.  (.95 removed
// the old s_pMirror copy after verifying BareVideoRepaint() had zero callers
// and BareVideoScreenshot() reads the hardware framebuffer directly.)
static void UpdateFrameHash (const u32 *pPixels, unsigned nWidth, unsigned nHeight,
			     unsigned nPitchBytes)
{
	const unsigned nSrcPitch = nPitchBytes / 4;
	u64 nHash = 1469598103934665603ULL;
	for (unsigned nY = 0; nY < nHeight; nY++)
	{
		const u32 *pRow = pPixels + nY * nSrcPitch;
		unsigned nX = (64u - ((nY * nWidth) & 63u)) & 63u;
		for (; nX < nWidth; nX += 64)
		{
			nHash = (nHash ^ pRow[nX]) * 1099511628211ULL;
		}
	}
	nHash ^= (static_cast<u64> (nWidth) << 32) | nHeight;

	if (!s_bLastFrameHashValid || nHash != s_nLastFrameHash)
	{
		s_nFramesChanged++;
		s_nLastFrameHash = nHash;
		s_bLastFrameHashValid = TRUE;
	}
}

// Grow-only cached DMA staging buffers in HEAP_LOW (< 1 GB, 64-byte aligned).
// Requests two buffers for asynchronous double buffering when HEAP_LOW has
// enough headroom above LowHeapGuardBytes (4 MB, critical on Pi 3); drops to
// one synchronous buffer if tight, or direct FB writes if below the guard.
static boolean EnsureScaledBuffers (unsigned nPixels)
{
	if (nPixels == 0)
	{
		return FALSE;
	}

	if (s_nScaledBufCount > 0u && nPixels <= s_nScaledPixels)
	{
		return TRUE;
	}

	if (s_bScaledAllocFailed)
	{
		return FALSE;
	}

	FreeScaledBuffers ();

	constexpr size_t CacheLine = 64u;
	constexpr size_t LowHeapGuardBytes = 4u * 1024u * 1024u;
	const size_t nBytes = static_cast<size_t> (nPixels) * sizeof (u32);
	const size_t nAlignedBytes = (nBytes + CacheLine - 1u) & ~(CacheLine - 1u);
	const size_t nAllocBytes = nAlignedBytes + 2u * CacheLine;

	CMemorySystem *pMem = CMemorySystem::Get ();
	const size_t nFree = pMem != nullptr ? pMem->GetHeapFreeSpace (HEAP_LOW) : 0u;
	unsigned nWant = 0u;
	if (nFree >= 2u * nAllocBytes + LowHeapGuardBytes)
	{
		nWant = 2u;
	}
	else if (nFree >= nAllocBytes + LowHeapGuardBytes)
	{
		nWant = 1u;
	}
	else
	{
		s_bScaledAllocFailed = TRUE;
		CLogger::Get ()->Write (FromVideo, LogWarning,
			"DMA staging buffer (%u KB) skipped: low HEAP_LOW headroom",
			static_cast<unsigned> (nAllocBytes / 1024u));
		return FALSE;
	}

	for (unsigned i = 0; i < nWant; i++)
	{
		void *pRaw = CMemorySystem::HeapAllocate (nAllocBytes, HEAP_LOW);
		if (pRaw == nullptr)
		{
			break;
		}
		const uintptr nRawAddr = reinterpret_cast<uintptr> (pRaw);
		const uintptr nAlignedAddr = (nRawAddr + CacheLine - 1u) & ~(CacheLine - 1u);
		s_pScaledRaw[i] = pRaw;
		s_pScaledBuf[i] = reinterpret_cast<u32 *> (nAlignedAddr);
		s_nScaledBufCount++;
	}

	if (s_nScaledBufCount == 0u)
	{
		s_bScaledAllocFailed = TRUE;
		CLogger::Get ()->Write (FromVideo, LogWarning,
			"DMA staging buffer (%u KB) allocation failed",
			static_cast<unsigned> (nAllocBytes / 1024u));
		return FALSE;
	}

	s_nScaledPixels = nPixels;
	s_nWriteBuf = 0u;

	CLogger::Get ()->Write (FromVideo, LogNotice,
		"DMA staging buffers %ux%u KB in HEAP_LOW (%ux%u, %s)",
		s_nScaledBufCount,
		static_cast<unsigned> (nAllocBytes / 1024u),
		s_nDstWidth, s_nDstHeight,
		s_nScaledBufCount >= 2u ? "async" : "sync");
	return TRUE;
}

// The scaling and centring, with no knowledge of the mirror or of the status
// lines.  Split out so that BareVideoRepaint() can call it with the mirror as the
// source instead of duplicating the scaler.
static void PresentVisible (const u32 *pPixels, unsigned nWidth, unsigned nHeight,
			    unsigned nPitchBytes)
{
	ComputeDestination (nWidth, nHeight);

	const u64 nScaleStart = BareMicros ();

	const boolean bUseDMA = EnsureScaledBuffers (s_nDstWidth * s_nDstHeight);
	u32 *pDstBuf = bUseDMA ? s_pScaledBuf[s_nWriteBuf] : nullptr;
	const u32 nDstPitch = s_pFrameBuffer->GetPitch () / 4;
	u32 *pOutBase = bUseDMA
		      ? pDstBuf
		      : (FrameBufferWords () + s_nDstY * nDstPitch + s_nDstX);
	const u32 nOutPitch = bUseDMA ? s_nDstWidth : nDstPitch;

	const unsigned nSrcPitch = nPitchBytes / 4;

	if (s_nDstWidth == nWidth && s_nDstHeight == nHeight)
	{
		// 1:1, straight rows with centring.
		for (unsigned nY = 0; nY < nHeight; nY++)
		{
			u32 *pDstRow = pOutBase + nY * nOutPitch;
			const u32 *pSrcRow = pPixels + nY * nSrcPitch;
			if (bUseDMA)
			{
				memcpy (pDstRow, pSrcRow, nWidth * sizeof (u32));
			}
			else
			{
				WriteFramebufferRow (pDstRow, pSrcRow, nWidth);
			}
		}
	}
	else if (s_pRowBuffer != nullptr)
	{
		// Fractional scale: box filter, both axes (precomputed horizontal
		// table via EnsureHorizTable(), vertical two-row blend via MixRow()).
		EnsureHorizTable (nWidth, s_nDstWidth);

		if (s_pRowBuffer2 == nullptr || s_nRowBufferPixels < s_nDstWidth)
		{
			// No second buffer (allocation failed): replicate rows and keep
			// the old behaviour rather than not drawing at all.
			for (unsigned nY = 0; nY < s_nDstHeight; nY++)
			{
				const unsigned nSrcY = nY * nHeight / s_nDstHeight;
				ResampleRowFast (pPixels + nSrcY * nSrcPitch, nWidth,
						 s_pRowBuffer, s_nDstWidth);

				u32 *pDstRow = pOutBase + nY * nOutPitch;
				if (bUseDMA)
				{
					memcpy (pDstRow, s_pRowBuffer, s_nDstWidth * sizeof (u32));
				}
				else
				{
					WriteFramebufferRow (pDstRow, s_pRowBuffer, s_nDstWidth);
				}
			}
		}
		else
		{
			u32 *pRowA = s_pRowBuffer;
			u32 *pRowB = s_pRowBuffer2;
			unsigned nRowA = ~0u;		// source row currently in pRowA
			unsigned nRowB = ~0u;		// ... and in pRowB

			// Vertical step in fixed point, same 16 bits as the row filter.
			const unsigned nVStep = (nHeight << 16) / s_nDstHeight;

			for (unsigned nY = 0; nY < s_nDstHeight; nY++)
			{
				const unsigned nVPos = nY * nVStep;
				const unsigned nY0 = nVPos >> 16;
				unsigned nY1 = nY0 + 1;
				if (nY1 >= nHeight)
				{
					nY1 = nHeight - 1;
				}

				// Fraction of the way from nY0 to nY1, 0..256.
				const unsigned nMix = ((nVPos & 0xFFFF) * 257) >> 16;

				if (nRowA != nY0)
				{
					if (nRowB == nY0)
					{
						// Previous row B is now row A: swap pointers
						// instead of resampling every source row twice.
						u32 *pTmp = pRowA;
						pRowA = pRowB;
						pRowB = pTmp;
						const unsigned nTmp = nRowA;
						nRowA = nRowB;
						nRowB = nTmp;
					}
					else
					{
						ResampleRowFast (pPixels + nY0 * nSrcPitch, nWidth,
								 pRowA, s_nDstWidth);
						nRowA = nY0;
					}
				}

				u32 *pDstRow = pOutBase + nY * nOutPitch;
				if (nMix == 0 || nY1 == nY0)
				{
					if (bUseDMA)
					{
						memcpy (pDstRow, pRowA, s_nDstWidth * sizeof (u32));
					}
					else
					{
						WriteFramebufferRow (pDstRow, pRowA, s_nDstWidth);
					}
					continue;
				}

				if (nRowB != nY1)
				{
					ResampleRowFast (pPixels + nY1 * nSrcPitch, nWidth,
							 pRowB, s_nDstWidth);
					nRowB = nY1;
				}

				if (bUseDMA)
				{
					MixRow (pRowA, pRowB, pDstRow, s_nDstWidth, nMix);
				}
				else if (s_nDstWidth <= MaxDeviceRowPixels)
				{
					MixRow (pRowA, pRowB, s_DeviceRowScratch, s_nDstWidth, nMix);
					WriteFramebufferRow (pDstRow, s_DeviceRowScratch, s_nDstWidth);
				}
				else
				{
					volatile u32 *pOut = pDstRow;
					for (unsigned nX = 0; nX < s_nDstWidth; nX++)
					{
						pOut[nX] = MixPixel (pRowA[nX], pRowB[nX], nMix);
					}
				}
			}
		}
	}
	else
	{
		// No row buffer at all: the very first frame, before anything has been
		// allocated.  Replicate and let the next frame do it properly.
		for (unsigned nY = 0; nY < s_nDstHeight; nY++)
		{
			const unsigned nSrcY = nY * nHeight / s_nDstHeight;
			const u32 *pSrcRow = pPixels + nSrcY * nSrcPitch;
			u32 *pOut = pOutBase + nY * nOutPitch;

			if (bUseDMA)
			{
				for (unsigned nX = 0; nX < s_nDstWidth; nX++)
				{
					pOut[nX] = pSrcRow[nX * nWidth / s_nDstWidth];
				}
			}
			else
			{
				volatile u32 *pDevOut = pOut;
				for (unsigned nX = 0; nX < s_nDstWidth; nX++)
				{
					pDevOut[nX] = pSrcRow[nX * nWidth / s_nDstWidth];
				}
			}
		}
	}

	const u64 nBlitStart = BareMicros ();
	if (bUseDMA)
	{
		// Wait only if the previous frame's DMA is still in flight.
		WaitForDMA ();

		const CDisplay::TArea Area = {
			s_nDstX,
			s_nDstX + s_nDstWidth - 1u,
			s_nDstY,
			s_nDstY + s_nDstHeight - 1u
		};

		// Always use the completion-routine overload of SetArea(): Circle's
		// CDMAChannel::Wait() asserts m_pCompletionRoutine == 0, so sync and
		// async SetArea() calls must never be mixed on one framebuffer.
		__atomic_store_n (&s_nDMABusy, 1u, __ATOMIC_RELEASE);
		s_pFrameBuffer->SetArea (Area, pDstBuf, OnDMAComplete, nullptr);

		if (s_nScaledBufCount >= 2u)
		{
			s_nWriteBuf ^= 1u;
		}
		else
		{
			// Single buffer (tight HEAP_LOW): finish before returning so the
			// next frame cannot overwrite the buffer while DMA reads it.
			WaitForDMA ();
		}
	}
	const u64 nEnd = BareMicros ();

	s_nScaleMicros += (nBlitStart - nScaleStart);
	s_nBlitMicros += (nEnd - nBlitStart);
	s_nTimedPresents++;
}

void BareVideoSetRefreshHz (double fHz)
{
	// The core reports the emulated rate as a double (59.923076..., 70.086...).
	// Stored in millihertz as an integer so that nothing downstream has to do
	// floating point in a per-frame path.
	if (fHz < 20.0 || fHz > 200.0)
	{
		return;			// nonsense: keep whatever was there
	}

	const unsigned nMilliHz = static_cast<unsigned> (fHz * 1000.0 + 0.5);

	if (nMilliHz == s_nCoreRefreshMHz)
	{
		return;
	}

	s_nCoreRefreshMHz = nMilliHz;

	// Tell the thread layer what a frame costs, so that it can hold *emulator
	// driven* frames to the same budget the frame loop holds the frontend to.
	// This is the .57 fix for the second speed bug: when a game draws faster
	// than the announced rate, DOSBox-core never returns to retro_run() and
	// loops on its own, so kernel.cpp's pacer never runs.  See the long note
	// on s_nFrameDrives in bare_thread.cpp.
	// Compute the frame budget directly from millihertz (avoid rounding to
	// integer Hz first: 59.923 Hz is 16688 us, not 16667 us; 70.086 Hz is
	// 14268 us, not 14286 us).
	if (nMilliHz != 0)
	{
		const unsigned nBudgetUs = static_cast<unsigned> (
			(1000000000ULL + nMilliHz / 2u) / nMilliHz);
		BareThreadSetFrameBudget (nBudgetUs);
	}

	// One number, one line, and it is the mode's own rate because that is all
	// this port ever asks the core for.  .65 had a second number here (a pin
	// that lowered the rate) and with it came a star in the panel, a banner at
	// boot and a rule to keep the three in step.  All of it is gone: the rate
	// the core announces IS the rate the port paces at, and the panel's
	// denominator is that number.  See bare_coreopts.h for why.
	CLogger::Get ()->Write (FromVideo, LogNotice,
		"core refresh rate: %u.%03u Hz", nMilliHz / 1000, nMilliHz % 1000);
}

unsigned BareVideoRefreshMilliHz (void)
{
	// Zero means "the core has not said, or said something silly".  The caller
	// decides what to do about that; this layer does not guess.
	return s_nCoreRefreshMHz;
}

void BareVideoSetSourceAspect (unsigned nAspectX, unsigned nAspectY)
{
	// The core reports geometry.aspect_ratio as a double, and the caller turns
	// it into a fraction with a small denominator (960/720 comes out as 4/3).
	// Anything silly is ignored rather than trusted: this runs on a bare metal
	// board where a divide by zero is a hang, not an exception.
	if (nAspectX == 0 || nAspectY == 0)
	{
		s_bAspectFromCore = FALSE;
		return;
	}

	// A ratio far outside 4:3/16:9 is a bug in the caller, not a picture.
	if (nAspectX * 3 > nAspectY * 8)
	{
		return;
	}

	s_nCoreAspectX = nAspectX;
	s_nCoreAspectY = nAspectY;
	s_bAspectFromCore = TRUE;

	// Force the destination rectangle to be recomputed with the new ratio:
	// ComputeDestination() returns early when the source geometry has not
	// changed, and here the geometry is exactly the same.
	s_nSrcWidth = 0;
	s_nSrcHeight = 0;
}

// ---------------------------------------------------------------------------
// THE FUZZ
// ---------------------------------------------------------------------------
//
// Evidence first, because this one is not a theory.  Two frame-buffer captures
// on a Pi 3 at 800x600, and one at 1024x768 (SHOT0007.png), measured:
//
//   * 800x600: 35 "text" bands in the left margin, pitch 14.3 px (median 16).
//   * 800x600, other boot: 41 bands, pitch 13.0 px.
//   * 1024x768: NOTHING anywhere for 335 rows, then a sprinkle from row 384,
//     and from row 656 to 767 the whole width (x 0..1023) full of dots and
//     dashes - inside and outside the picture.
//
// Three things follow from those numbers and not from an opinion:
//
//   1. The pattern is not Circle's text.  8x16 with 2 px of gap gives a pitch
//      of 18, and 8x8 is the DOS font, which the panel does not use.  Neither
//      capture has 18.
//   2. It does not scale with the mode: 30 KB of "content" in the bottom of a
//      1024x768 against 6 KB at 800x600, in a *different* place.  Text would
//      land in the same rows of the same layout.
//   3. It is a repeating, dense, dotted pattern with the span of a few rows -
//      "unos 10 frames que se repiten" was the description that started this,
//      and it is the description of a small pattern tiled over and over.
//
// The only writer in this port that can produce that is the status column when
// its line cursor runs away: BareVideoStatus(nLine, …) computes
// y = STATUS_TOP + nLine * nLineHeight and clamps the *drawing* by nY, so a
// cursor that grows past the last line still writes rows.  Nothing bounded
// the cursor, and the core,
// through BareLog → BareVideoStatusPrint, is the one feeding it.
//
// So: bound it.  A status line beyond the last line the mode can show replaces
// the last one instead of being written past it, which is what the scrolling
// column is supposed to do anyway.  An emulator that logs forty lines a second
// for ever then costs forty overwrites of the same row, not forty new rows.
unsigned BareVideoStatusLines (void)
{
	if (s_pFrameBuffer == nullptr)
	{
		return 0;
	}

	const unsigned nLineHeight = s_Font.GetCharHeight () + 2;
	const unsigned nAvailable = s_nModeHeight > STATUS_TOP ? s_nModeHeight - STATUS_TOP : 0;
	const unsigned nLines = nAvailable / nLineHeight;

	return nLines < STATUS_MAX_LINES ? nLines : STATUS_MAX_LINES;
}

static void DrawStatusHeaderBox (void)
{
	const size_t nLen0  = strlen (s_PinnedLines[0]);
	const size_t nLen1  = strlen (s_PinnedLines[1]);
	size_t       nInner = nLen0 > nLen1 ? nLen0 : nLen1;

	const unsigned nCharW = s_Font.GetCharWidth ();
	const size_t nMaxScreenCols = (s_nModeWidth > STATUS_X && nCharW != 0)
				    ? (s_nModeWidth - STATUS_X) / nCharW
				    : 80;

	size_t nMaxInner = STATUS_LINE_CHARS - 5;
	if (nMaxScreenCols > 4 && nMaxScreenCols - 4 < nMaxInner)
	{
		nMaxInner = nMaxScreenCols - 4;
	}
	if (nInner > nMaxInner)
	{
		nInner = nMaxInner;
	}

	char Row[STATUS_LINE_CHARS];

	// Top border: ┌───...───┐
	Row[0] = '\xDA';
	for (size_t i = 0; i < nInner + 2; ++i)
	{
		Row[1 + i] = '\xC4';
	}
	Row[1 + nInner + 2] = '\xBF';
	Row[2 + nInner + 2] = '\0';
	BareVideoStatus (0, Row);

	// Two pinned header lines: │ text... │
	for (unsigned k = 0; k < HEADER_TEXT_LINES; ++k)
	{
		const size_t nTextLen = strlen (s_PinnedLines[k]);
		const size_t nCopy    = nTextLen < nInner ? nTextLen : nInner;

		Row[0] = '\xB3';
		Row[1] = ' ';
		if (nCopy > 0)
		{
			memcpy (Row + 2, s_PinnedLines[k], nCopy);
		}
		for (size_t i = nCopy; i < nInner; ++i)
		{
			Row[2 + i] = ' ';
		}
		Row[2 + nInner] = ' ';
		Row[3 + nInner] = '\xB3';
		Row[4 + nInner] = '\0';
		BareVideoStatus (1 + k, Row);
	}

	// Bottom border: └───...───┘
	Row[0] = '\xC0';
	for (size_t i = 0; i < nInner + 2; ++i)
	{
		Row[1 + i] = '\xC4';
	}
	Row[1 + nInner + 2] = '\xD9';
	Row[2 + nInner + 2] = '\0';
	BareVideoStatus (3, Row);
}

/// \brief Let the status overlay draw again.
///
/// The screen belongs to the emulator once it presents frames, and the overlay
/// steps aside (see BareVideoPresent).  If the emulator stops presenting - a
/// frame loop that is blocked, or one that has not produced anything yet - then
/// the status lines are worth more than a frozen picture: they are the only
/// account of what is happening.  The kernel re-arms the overlay from the frame
/// loop when a frame is overdue.
void BareVideoStatusEnable (void)
{
	if (!s_bStatusEnabled)
	{
		BareVideoFill (0x00000000);
		s_bStatusEnabled = true;
		if (s_bHeaderArmed && s_nPinnedCount >= HEADER_TEXT_LINES)
		{
			// The fill above wiped the screen, so the column has to be
			// replayed: the pinned box first, then the scrolling lines the
			// column still remembers.  Nothing is forgotten here - the amount
			// of history the screen can hold is what it always was.
			DrawStatusHeaderBox ();
			const unsigned nLines = BareVideoStatusLines ();
			const unsigned nMaxScroll = (nLines > HEADER_BOX_LINES)
						  ? nLines - HEADER_BOX_LINES : 0;
			for (unsigned i = 0; i < s_nScrollCount && i < nMaxScroll; ++i)
			{
				BareVideoStatus (HEADER_BOX_LINES + i, s_ScrollLines[i]);
			}
			s_nStatusCursor = HEADER_BOX_LINES + s_nScrollCount;
		}
		else
		{
			s_nStatusCursor = 0;
		}
		s_bStatusScrolled = false;
	}
}

boolean BareVideoStatusIsEnabled (void)
{
	return s_bStatusEnabled ? TRUE : FALSE;
}

void BareVideoStatusReset (void)
{
	// Deliberately does NOT clear the screen.  It is called once, from the
	// start of the kernel, where the display has just been filled black; and
	// the tempting "wipe it again when the first frame arrives" is what erased
	// the boot text in the last two boots.  The status column is the only map
	// of what happened before the hang, so nothing here is allowed to throw it
	// away.  If a future caller genuinely needs a blank screen, it wants
	// BareVideoFill() and it should say why.
	s_nStatusCursor = 0;
	s_bStatusScrolled = false;
	s_bHeaderArmed = true;
	s_nPinnedCount = 0;
	s_nScrollCount = 0;
	for (unsigned k = 0; k < HEADER_TEXT_LINES; ++k)
	{
		s_PinnedLines[k][0] = '\0';
	}
}

void BareVideoStatusSetHeader (const char *pLine0, const char *pLine1)
{
	if (s_pFrameBuffer == nullptr || !s_bStatusEnabled)
	{
		return;
	}

	s_bHeaderArmed = true;
	strncpy (s_PinnedLines[0], pLine0 != nullptr ? pLine0 : "", STATUS_LINE_CHARS - 1);
	s_PinnedLines[0][STATUS_LINE_CHARS - 1] = '\0';
	strncpy (s_PinnedLines[1], pLine1 != nullptr ? pLine1 : "", STATUS_LINE_CHARS - 1);
	s_PinnedLines[1][STATUS_LINE_CHARS - 1] = '\0';
	s_nPinnedCount = HEADER_TEXT_LINES;
	DrawStatusHeaderBox ();
	s_nStatusCursor = HEADER_BOX_LINES;
}

void BareVideoStatusSetMuted (boolean bMuted)
{
	s_bStatusMuted = (bMuted != FALSE);
}

static void StatusPrintImpl (const char *pText)
{
	if (s_pFrameBuffer == nullptr || pText == nullptr || !s_bStatusEnabled)
	{
		return;
	}

	const unsigned nLines = BareVideoStatusLines ();
	if (nLines == 0)
	{
		return;
	}

	// Before BareVideoStatusReset() (early framebuffer probes), draw directly.
	if (!s_bHeaderArmed)
	{
		if (s_nStatusCursor >= nLines)
		{
			s_nStatusCursor = nLines - 1;
		}
		BareVideoStatus (s_nStatusCursor, pText);
		if (s_nStatusCursor + 1 < nLines)
		{
			s_nStatusCursor++;
		}
		return;
	}

	// Capture the first two lines after BareVideoStatusReset() ("BM-DOS ..."
	// and "by @mmoroca ...") into the fixed top MS-DOS frame (rows 0..3).
	if (s_nPinnedCount < HEADER_TEXT_LINES)
	{
		strncpy (s_PinnedLines[s_nPinnedCount], pText, STATUS_LINE_CHARS - 1);
		s_PinnedLines[s_nPinnedCount][STATUS_LINE_CHARS - 1] = '\0';
		s_nPinnedCount++;
		DrawStatusHeaderBox ();
		s_nStatusCursor = HEADER_BOX_LINES;
		return;
	}

	if (nLines <= HEADER_BOX_LINES)
	{
		return;
	}

	const unsigned nMaxScroll = nLines - HEADER_BOX_LINES;

	if (s_nScrollCount < nMaxScroll)
	{
		strncpy (s_ScrollLines[s_nScrollCount], pText, STATUS_LINE_CHARS - 1);
		s_ScrollLines[s_nScrollCount][STATUS_LINE_CHARS - 1] = '\0';
		BareVideoStatus (HEADER_BOX_LINES + s_nScrollCount,
				 s_ScrollLines[s_nScrollCount]);
		s_nScrollCount++;
		s_nStatusCursor = HEADER_BOX_LINES + s_nScrollCount;
	}
	else
	{
		// Scrolling region is full: shift lines up by one row and redraw
		// rows HEADER_BOX_LINES .. nLines-1 while keeping the top header
		// box fixed at rows 0..3.
		s_bStatusScrolled = true;
		for (unsigned i = 0; i + 1 < nMaxScroll; ++i)
		{
			memcpy (s_ScrollLines[i], s_ScrollLines[i + 1], STATUS_LINE_CHARS);
		}
		strncpy (s_ScrollLines[nMaxScroll - 1], pText, STATUS_LINE_CHARS - 1);
		s_ScrollLines[nMaxScroll - 1][STATUS_LINE_CHARS - 1] = '\0';

		for (unsigned i = 0; i < nMaxScroll; ++i)
		{
			BareVideoStatus (HEADER_BOX_LINES + i, s_ScrollLines[i]);
		}
		s_nStatusCursor = nLines - 1;
	}
}

void BareVideoStatusPrint (const char *pText)
{
	if (s_bStatusMuted)
	{
		return;
	}

	StatusPrintImpl (pText);
}

void BareVideoStatusPrintForced (const char *pText)
{
	StatusPrintImpl (pText);
}

void BareVideoStatus (unsigned nLine, const char *pText)
{
	if (s_pFrameBuffer == nullptr || pText == nullptr || !s_bStatusEnabled)
	{
		return;
	}

	const unsigned nLineHeight = s_Font.GetCharHeight () + 2;
	const unsigned nY = STATUS_TOP + nLine * nLineHeight;

	if (nY + s_Font.GetCharHeight () > s_nModeHeight)
	{
		return;
	}

	u32 *pDst = FrameBufferWords ();
	const u32 nPitch = s_pFrameBuffer->GetPitch () / 4;
	const u32 nEraseH = (nY + nLineHeight <= s_nModeHeight)
			  ? nLineHeight
			  : (s_nModeHeight - nY);

	// Erase the full line band (including the 2-pixel inter-line gap) first.
	FillRect (pDst, nPitch, STATUS_X, nY, s_nModeWidth - STATUS_X,
		  nEraseH, 0x00000000);

	DrawText (pDst, nPitch, STATUS_X, nY, pText, 0x00FFFFFF);

	const u32 nPitchBytes = s_pFrameBuffer->GetPitch ();
	if (nPitchBytes != 0)
	{
		CleanAndInvalidateDataCacheRange (
			s_pFrameBuffer->GetBuffer () + nY * nPitchBytes,
			nEraseH * nPitchBytes);
	}
}

void BareVideoFill (u32 nColor)
{
	if (s_pFrameBuffer == nullptr)
	{
		return;
	}

	WaitForDMA ();

	// The *whole* buffer, virtual size included: both pages.
	//
	// This used to say "Both pages" and then fill s_nModeWidth x s_nModeHeight at
	// offset 0, which is one page.  BareVideoInit() asks the firmware for a
	// virtual height of twice the physical one, so when the firmware grants it
	// the second page is real memory that nothing was clearing - and the moment
	// anything offsets the scanout into it (the firmware doing its own output
	// switch after a mode change is enough; this port never calls
	// SetVirtualOffset()), what is on screen is whatever was in that memory.
	//
	// GetSize() is the buffer the firmware actually allocated, which is the only
	// honest bound here: the virtual geometry is what was *asked for*, and this
	// comment block in BareVideoInit already records that the firmware sometimes
	// cannot back it.
	const u32 nPitchBytes = s_pFrameBuffer->GetPitch ();
	const u32 nSize = s_pFrameBuffer->GetSize ();
	if (nPitchBytes == 0 || nSize == 0)
	{
		return;
	}

	u32 *pWords = FrameBufferWords ();
	const u32 nWords = nSize / static_cast<u32> (sizeof (u32));
	FillFramebufferSpan (pWords, nColor, nWords);

	// Circle maps normal RAM as cacheable, and this is the one write in the
	// port that fills megabytes at once, right in front of a scanout that does
	// not read through the CPU cache.  The old single-page fill was small
	// enough to wash out on its own; a 7 MB one is not, and a "cleared" screen
	// that is only cleared in the cache is a garbage screen with extra steps.
	// Per present this costs a few hundred microseconds, once per mode change.
	CleanAndInvalidateDataCacheRange (s_pFrameBuffer->GetBuffer (), nSize);
}

// Extended CP437 box-drawing and AMI arrow glyphs for the 8x16 Setup grid.
// Rendered across all 16 scanlines of a cell so borders connect seamlessly.
static bool IsSetupSpecialGlyph (u8 ch)
{
	switch (ch)
	{
	case 0xC4: case 0xB3: case 0xDA: case 0xBF: case 0xC0: case 0xD9:
	case 0xC3: case 0xB4: case 0xC2: case 0xC1: case 0xC5:
	case 0x10: case 0x11: case 0x18: case 0x19: case 0x1A: case 0x1B:
		return true;
	default:
		return false;
	}
}

static u32 GetSetupSpecialGlyphBits (u8 ch, unsigned nLine, unsigned nCharH)
{
	const unsigned nMid = nCharH / 2u;
	switch (ch)
	{
	case 0xC4: // ─
		return nLine == nMid ? 0xFFU : 0x00U;
	case 0xB3: // │
		return 0x10U;
	case 0xDA: // ┌
		return nLine < nMid ? 0x00U : (nLine == nMid ? 0x1FU : 0x10U);
	case 0xBF: // ┐
		return nLine < nMid ? 0x00U : (nLine == nMid ? 0xF0U : 0x10U);
	case 0xC0: // └
		return nLine < nMid ? 0x10U : (nLine == nMid ? 0x1FU : 0x00U);
	case 0xD9: // ┘
		return nLine < nMid ? 0x10U : (nLine == nMid ? 0xF0U : 0x00U);
	case 0xC3: // ├
		return nLine == nMid ? 0x1FU : 0x10U;
	case 0xB4: // ┤
		return nLine == nMid ? 0xF0U : 0x10U;
	case 0xC2: // ┬
		return nLine < nMid ? 0x00U : (nLine == nMid ? 0xFFU : 0x10U);
	case 0xC1: // ┴
		return nLine < nMid ? 0x10U : (nLine == nMid ? 0xFFU : 0x00U);
	case 0xC5: // ┼
		return nLine == nMid ? 0xFFU : 0x10U;
	case 0x10: // ►
	{
		static const u8 Glyph[16] = {
			0x00, 0x00, 0x00, 0x40, 0x60, 0x70, 0x78, 0x7C,
			0x78, 0x70, 0x60, 0x40, 0x00, 0x00, 0x00, 0x00
		};
		return nLine < 16u ? Glyph[nLine] : 0U;
	}
	case 0x11: // ◄
	{
		static const u8 Glyph[16] = {
			0x00, 0x00, 0x00, 0x04, 0x0C, 0x1C, 0x3C, 0x7C,
			0x3C, 0x1C, 0x0C, 0x04, 0x00, 0x00, 0x00, 0x00
		};
		return nLine < 16u ? Glyph[nLine] : 0U;
	}
	case 0x18: // ↑
	{
		static const u8 Glyph[16] = {
			0x00, 0x00, 0x00, 0x10, 0x38, 0x7C, 0x10, 0x10,
			0x10, 0x10, 0x10, 0x10, 0x00, 0x00, 0x00, 0x00
		};
		return nLine < 16u ? Glyph[nLine] : 0U;
	}
	case 0x19: // ↓
	{
		static const u8 Glyph[16] = {
			0x00, 0x00, 0x00, 0x10, 0x10, 0x10, 0x10, 0x10,
			0x10, 0x7C, 0x38, 0x10, 0x00, 0x00, 0x00, 0x00
		};
		return nLine < 16u ? Glyph[nLine] : 0U;
	}
	case 0x1A: // →
	{
		static const u8 Glyph[16] = {
			0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x08, 0xFC,
			0x08, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
		};
		return nLine < 16u ? Glyph[nLine] : 0U;
	}
	case 0x1B: // ←
	{
		static const u8 Glyph[16] = {
			0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x20, 0x7E,
			0x20, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
		};
		return nLine < 16u ? Glyph[nLine] : 0U;
	}
	default:
		return 0U;
	}
}

static void RenderGridSourceRow (const u8 *pChars, const u32 *pFg, const u32 *pBg,
				 unsigned nCols, unsigned nSrcY,
				 unsigned nCharW, unsigned nCharH, u32 *pOutRow)
{
	const unsigned nRow = nSrcY / nCharH;
	const unsigned nLine = nSrcY % nCharH;
	const unsigned nBase = nRow * nCols;

	for (unsigned nCol = 0; nCol < nCols; nCol++)
	{
		const u8 ch = pChars[nBase + nCol];
		const u32 nFg = pFg[nBase + nCol];
		const u32 nBg = pBg[nBase + nCol];
		const u32 nBits = IsSetupSpecialGlyph (ch)
				? GetSetupSpecialGlyphBits (ch, nLine, nCharH)
				: s_Font.GetPixelLine (static_cast<char> (ch), nLine);

		u32 *pDst = pOutRow + nCol * nCharW;
		for (unsigned nBit = 0; nBit < nCharW; nBit++)
		{
			pDst[nBit] = ((nBits & (1U << (nCharW - 1u - nBit))) != 0) ? nFg : nBg;
		}
	}
}

void BareVideoPresentGrid (const u8 *pChars, const u32 *pFg, const u32 *pBg,
			   unsigned nCols, unsigned nRows)
{
	if (s_pFrameBuffer == nullptr || pChars == nullptr || pFg == nullptr || pBg == nullptr
	    || nCols == 0 || nRows == 0)
	{
		return;
	}

	const unsigned nCharW = s_Font.GetCharWidth ();
	const unsigned nCharH = s_Font.GetCharHeight ();
	if (nCharW == 0 || nCharH == 0)
	{
		return;
	}

	const unsigned nSrcW = nCols * nCharW;
	const unsigned nSrcH = nRows * nCharH;
	constexpr unsigned MaxGridSrcW = 96u * 8u;
	if (nSrcW > MaxGridSrcW)
	{
		return;
	}

	WaitForDMA ();

	const u32 nPitchBytes = s_pFrameBuffer->GetPitch ();
	const u32 nPitch = nPitchBytes / static_cast<u32> (sizeof (u32));
	if (nPitch == 0)
	{
		return;
	}

	// Preserve the 80x28 grid aspect ratio across every HDMI mode (640x480
	// renders 1:1 pixel-perfect; 800x600..1920x1080 scale cleanly to fill).
	unsigned nDstW = s_nModeWidth;
	unsigned nDstH = s_nModeHeight;
	if (s_nModeWidth * nSrcH >= s_nModeHeight * nSrcW)
	{
		nDstH = s_nModeHeight;
		nDstW = (nDstH * nSrcW + nSrcH / 2u) / nSrcH;
	}
	else
	{
		nDstW = s_nModeWidth;
		nDstH = (nDstW * nSrcH + nSrcW / 2u) / nSrcW;
	}
	if (nDstW > s_nModeWidth)  nDstW = s_nModeWidth;
	if (nDstH > s_nModeHeight) nDstH = s_nModeHeight;

	const unsigned nDstX = (s_nModeWidth - nDstW) / 2u;
	const unsigned nDstY = (s_nModeHeight - nDstH) / 2u;

	u32 *pFB = FrameBufferWords ();

	// Clear outer letterbox margins so no boot text bleeds through.
	if (nDstY > 0)
	{
		FillRect (pFB, nPitch, 0, 0, s_nModeWidth, nDstY, 0x00000000);
	}
	if (nDstY + nDstH < s_nModeHeight)
	{
		FillRect (pFB, nPitch, 0, nDstY + nDstH,
			  s_nModeWidth, s_nModeHeight - (nDstY + nDstH), 0x00000000);
	}
	if (nDstX > 0)
	{
		FillRect (pFB, nPitch, 0, nDstY, nDstX, nDstH, 0x00000000);
	}
	if (nDstX + nDstW < s_nModeWidth)
	{
		FillRect (pFB, nPitch, nDstX + nDstW, nDstY,
			  s_nModeWidth - (nDstX + nDstW), nDstH, 0x00000000);
	}

	static u32 s_GridSrcRow[MaxGridSrcW];

	if (nDstW == nSrcW && nDstH == nSrcH)
	{
		for (unsigned nY = 0; nY < nSrcH; nY++)
		{
			RenderGridSourceRow (pChars, pFg, pBg, nCols, nY, nCharW, nCharH,
					     s_GridSrcRow);
			WriteFramebufferRow (pFB + (nDstY + nY) * nPitch + nDstX,
					     s_GridSrcRow, nSrcW);
		}
	}
	else
	{
		if (nDstW > s_nRowBufferPixels)
		{
			delete[] s_pRowBuffer;
			delete[] s_pRowBuffer2;
			s_pRowBuffer = new u32[nDstW];
			s_pRowBuffer2 = new u32[nDstW];
			s_nRowBufferPixels = (s_pRowBuffer != nullptr && s_pRowBuffer2 != nullptr)
					   ? nDstW : 0;
			if (s_nRowBufferPixels == 0)
			{
				delete[] s_pRowBuffer;
				delete[] s_pRowBuffer2;
				s_pRowBuffer = nullptr;
				s_pRowBuffer2 = nullptr;
			}
		}

		if (s_pRowBuffer != nullptr && s_pRowBuffer2 != nullptr && s_nRowBufferPixels >= nDstW)
		{
			EnsureHorizTable (nSrcW, nDstW);

			u32 *pRowA = s_pRowBuffer;
			u32 *pRowB = s_pRowBuffer2;
			unsigned nRowA = ~0u;
			unsigned nRowB = ~0u;
			const unsigned nVStep = (nSrcH << 16) / nDstH;

			for (unsigned nY = 0; nY < nDstH; nY++)
			{
				const unsigned nVPos = nY * nVStep;
				const unsigned nY0 = nVPos >> 16;
				unsigned nY1 = nY0 + 1u;
				if (nY1 >= nSrcH)
				{
					nY1 = nSrcH - 1u;
				}
				const unsigned nMix = ((nVPos & 0xFFFFu) * 257u) >> 16;

				if (nRowA != nY0)
				{
					if (nRowB == nY0)
					{
						u32 *pTmp = pRowA;
						pRowA = pRowB;
						pRowB = pTmp;
						const unsigned nTmp = nRowA;
						nRowA = nRowB;
						nRowB = nTmp;
					}
					else
					{
						RenderGridSourceRow (pChars, pFg, pBg, nCols, nY0,
								     nCharW, nCharH, s_GridSrcRow);
						ResampleRowFast (s_GridSrcRow, nSrcW, pRowA, nDstW);
						nRowA = nY0;
					}
				}

				u32 *pDst = pFB + (nDstY + nY) * nPitch + nDstX;
				if (nMix == 0 || nY1 == nY0)
				{
					WriteFramebufferRow (pDst, pRowA, nDstW);
					continue;
				}

				if (nRowB != nY1)
				{
					RenderGridSourceRow (pChars, pFg, pBg, nCols, nY1,
							     nCharW, nCharH, s_GridSrcRow);
					ResampleRowFast (s_GridSrcRow, nSrcW, pRowB, nDstW);
					nRowB = nY1;
				}

				if (nDstW <= MaxDeviceRowPixels)
				{
					MixRow (pRowA, pRowB, s_DeviceRowScratch, nDstW, nMix);
					WriteFramebufferRow (pDst, s_DeviceRowScratch, nDstW);
				}
				else
				{
					volatile u32 *pOut = pDst;
					for (unsigned nX = 0; nX < nDstW; nX++)
					{
						pOut[nX] = MixPixel (pRowA[nX], pRowB[nX], nMix);
					}
				}
			}
		}
		else
		{
			// Nearest-neighbour fallback if row buffers failed to allocate.
			unsigned nCachedY = ~0u;
			for (unsigned nY = 0; nY < nDstH; nY++)
			{
				const unsigned nSrcY = nY * nSrcH / nDstH;
				if (nSrcY != nCachedY)
				{
					RenderGridSourceRow (pChars, pFg, pBg, nCols, nSrcY,
							     nCharW, nCharH, s_GridSrcRow);
					nCachedY = nSrcY;
				}
				volatile u32 *pDst = pFB + (nDstY + nY) * nPitch + nDstX;
				for (unsigned nX = 0; nX < nDstW; nX++)
				{
					pDst[nX] = s_GridSrcRow[nX * nSrcW / nDstW];
				}
			}
		}
	}

	CleanAndInvalidateDataCacheRange (s_pFrameBuffer->GetBuffer (),
					  nPitchBytes * s_nModeHeight);
}

/// \brief Paint black everything the picture does not cover.
///
/// Four rectangles around the destination rectangle - top, bottom, left, right
/// - and never a pixel inside it.  That is the whole point: the alternative
/// (fill the mode black and draw the picture again) puts a black frame on the
/// screen for one refresh, which is exactly the "welcome -> black -> welcome"
/// the boot was showing.  This removes the boot text that is in the margins
/// without ever showing an empty screen.
static void BareVideoClearOutside (void)
{
	if (s_pFrameBuffer == nullptr || s_nDstWidth == 0 || s_nDstHeight == 0)
	{
		return;
	}

	const u32 nPitch = s_pFrameBuffer->GetPitch () / 4;
	u32 *pDst = FrameBufferWords ();

	// Above and below the picture, the full width of the mode.
	FillRect (pDst, nPitch, 0, 0, s_nModeWidth, s_nDstY, 0x00000000);
	FillRect (pDst, nPitch, 0, s_nDstY + s_nDstHeight, s_nModeWidth,
		  s_nModeHeight > s_nDstY + s_nDstHeight
			  ? s_nModeHeight - (s_nDstY + s_nDstHeight) : 0,
		  0x00000000);

	// And the two side margins, only as tall as the picture.
	FillRect (pDst, nPitch, 0, s_nDstY, s_nDstX, s_nDstHeight, 0x00000000);
	FillRect (pDst, nPitch, s_nDstX + s_nDstWidth, s_nDstY,
		  s_nModeWidth > s_nDstX + s_nDstWidth
			  ? s_nModeWidth - (s_nDstX + s_nDstWidth) : 0,
		  s_nDstHeight, 0x00000000);
}

void BareVideoShowMessage (const char *pText)
{
	// A core message goes in the line under the panel, same corner, same
	// erase-on-expiry - see BareVideoLine().  Erasing is the caller's job
	// (BareCoreRunFrame does it when the message's deadline passes), which is
	// why this is a one-liner and no longer a box with a border: a box has to be
	// erased too, and the old one never was.
	BareVideoLine (1, pText != nullptr && *pText != '\0' ? pText : nullptr);
}

// Little-endian writers for the BMP header.  Written by hand because there is
// no libc endian helper here and the header has to be exact: a BMP with the
// wrong field offset opens as garbage in every viewer.
static void Put16 (u8 *p, unsigned nOffset, unsigned nValue)
{
	p[nOffset + 0] = static_cast<u8> (nValue & 0xFF);
	p[nOffset + 1] = static_cast<u8> ((nValue >> 8) & 0xFF);
}

static void Put32 (u8 *p, unsigned nOffset, u32 nValue)
{
	p[nOffset + 0] = static_cast<u8> (nValue & 0xFF);
	p[nOffset + 1] = static_cast<u8> ((nValue >> 8) & 0xFF);
	p[nOffset + 2] = static_cast<u8> ((nValue >> 16) & 0xFF);
	p[nOffset + 3] = static_cast<u8> ((nValue >> 24) & 0xFF);
}

boolean BareVideoScreenshot (void)
{
	if (s_pFrameBuffer == nullptr || s_nModeWidth == 0 || s_nModeHeight == 0)
	{
		return FALSE;
	}

	// Numbered, and NEVER overwritten - which is what this comment has always
	// claimed and the code did not do.  The counter lives in RAM, so it
	// starts at 0 on every boot, and fopen(…, "wb") truncates: the second boot
	// destroyed SHOT0000 of the first, and a boot that takes two shots ended up
	// with one file.  .70: the name is only accepted if the file does not exist
	// yet, and the check is done by trying to *read* it - on FatFs there is no
	// O_EXCL, and fopen("rb") is the only honest way to ask "is this name free?"
	// without creating something.
	// Finish any in-flight async SetArea() DMA before reading the hardware
	// framebuffer so the captured BMP never tears mid-frame.
	WaitForDMA ();

	static unsigned s_nShot = 0;
	char Path[40];
	boolean bOpened = FALSE;
	FILE *pFile = nullptr;
	while (s_nShot < 10000u && !bOpened)
	{
		snprintf (Path, sizeof Path, "SD:/DOSBOX/SHOT%04u.BMP", s_nShot);

		FILE *pExists = fopen (Path, "rb");
		if (pExists != nullptr)
		{
			fclose (pExists);
			s_nShot++;		// that number is taken: next one
			continue;
		}

		pFile = fopen (Path, "wb");
		if (pFile == nullptr)
		{
			// Cannot create file (e.g. missing directory or write error):
			// stop immediately instead of burning through remaining numbers.
			break;
		}
		s_nShot++;
		bOpened = TRUE;
	}

	if (!bOpened)
	{
		CLogger::Get ()->Write (FromVideo, LogWarning,
					"screenshot: cannot create SHOTnnnn.BMP (next %04u)",
					s_nShot);
		return FALSE;
	}

	{
		const unsigned nRowBytes = (s_nModeWidth * 3 + 3) & ~3u;
		const u32 nImageBytes = nRowBytes * s_nModeHeight;
		u8 Header[54] = { 0 };

		Header[0] = 'B';
		Header[1] = 'M';
		Put32 (Header, 2, 54 + nImageBytes);
		Put32 (Header, 10, 54);
		Put32 (Header, 14, 40);
		Put32 (Header, 18, s_nModeWidth);
		Put32 (Header, 22, s_nModeHeight);
		Put16 (Header, 26, 1);
		Put16 (Header, 28, 24);
		Put32 (Header, 34, nImageBytes);

		boolean bOk = fwrite (Header, 1, sizeof Header, pFile) == sizeof Header;

		const u32 nPitch = s_pFrameBuffer->GetPitch () / 4;
		const u32 *pDst = FrameBufferWords ();
		u8 *pRow = new u8[nRowBytes];
		if (pRow == nullptr)
		{
			fclose (pFile);
			return FALSE;
		}

		// BMP rows run bottom to top.
		for (unsigned nY = 0; bOk && nY < s_nModeHeight; nY++)
		{
			const u32 *pSrc = pDst + (s_nModeHeight - 1 - nY) * nPitch;
			for (unsigned nX = 0; nX < s_nModeWidth; nX++)
			{
				const u32 nPixel = pSrc[nX];
				pRow[nX * 3 + 0] = static_cast<u8> (nPixel & 0xFF);	  // B
				pRow[nX * 3 + 1] = static_cast<u8> ((nPixel >> 8) & 0xFF);  // G
				pRow[nX * 3 + 2] = static_cast<u8> ((nPixel >> 16) & 0xFF); // R
			}

			for (unsigned nX = s_nModeWidth * 3; nX < nRowBytes; nX++)
			{
				pRow[nX] = 0;
			}

			bOk = fwrite (pRow, 1, nRowBytes, pFile) == nRowBytes;
		}

		delete[] pRow;
		fclose (pFile);

		if (bOk)
		{
			CLogger::Get ()->Write (FromVideo, LogNotice, "screenshot: %s", Path);
			return TRUE;
		}
	}

	return FALSE;
}

void BareVideoFooterSetMode (unsigned nMode)
{
	if (nMode > 3u)
	{
		nMode = 0u;
	}

	const boolean bVisible = nMode != 0u ? TRUE : FALSE;
	const boolean bWas = s_bFooterVisible;

	s_nFooterMode = nMode;

	if (bWas && !bVisible)
	{
		// Turning it OFF.  ClearSlot() must run while s_bFooterVisible is
		// still TRUE so it erases the remembered rectangle cleanly.
		ClearSlot (0);
	}

	s_bFooterVisible = bVisible;

	if (!bWas && bVisible)
	{
		DrawSlot (0);
	}
}

unsigned BareVideoFooterMode (void)
{
	return s_nFooterMode;
}

void BareVideoFooterSetVisible (boolean bVisible)
{
	if (bVisible)
	{
		BareVideoFooterSetMode (s_nFooterMode != 0u ? s_nFooterMode : 1u);
	}
	else
	{
		BareVideoFooterSetMode (0u);
	}
}

boolean BareVideoFooterVisible (void)
{
	return s_bFooterVisible;
}

// Where the text of a hidden panel goes.
//
// A hidden panel still has to *remember* what it was told, because that is what
// its rectangle is erased from when it is switched off: if the text is dropped,
// the slot looks empty and its pixels stay on screen (the "información
// congelada" of .58).  Storing it without drawing is exactly what a slot that
// is not visible needs.
static void BareVideoNoteHiddenPanelText (const char *pText)
{
	if (pText == nullptr)
	{
		return;
	}

	TLineSlot &Slot = s_Slots[0];

	size_t nChars = strlen (pText);
	if (nChars >= sizeof Slot.Text)
	{
		nChars = sizeof Slot.Text - 1;
	}

	memcpy (Slot.Text, pText, nChars);
	Slot.Text[nChars] = '\0';

	// Keep the slot geometry populated too so the first PetSis toggle paints
	// immediately (DrawSlot skips nWidth == 0) and toggling off erases the
	// full width even if the hidden text grew longer than the previous draw.
	const unsigned nLineHeight = s_Font.GetCharHeight () + 2;
	unsigned nWidth = static_cast<unsigned> (nChars) * s_Font.GetCharWidth ()
			  + 2 * PanelMargin;
	if (nWidth > s_nModeWidth)
	{
		nWidth = s_nModeWidth;
	}
	Slot.nX = 0;
	Slot.nY = s_nModeHeight > nLineHeight ? s_nModeHeight - nLineHeight : 0;
	if (nWidth > Slot.nWidth)
	{
		Slot.nWidth = nWidth;
	}
	Slot.nHeight = nLineHeight;
}

// Erase one slot: paint its remembered rectangle black and empty its text.
//
// One function, because there are two callers - hiding the panel and a slot
// being replaced by nothing - and .58 shipped with the rule "the erase is the
// empty slot" written in two places that disagreed.  The rectangle is kept
// (nWidth/nHeight/nX/nY stay) so that the next line drawn there erases the same
// area; only the text goes.
static void ClearSlot (unsigned nSlot)
{
	if (s_pFrameBuffer == nullptr || nSlot >= MaxSlots)
	{
		return;
	}

	TLineSlot &Slot = s_Slots[nSlot];

	// Nothing was ever drawn here: there is no rectangle to hand back, and
	// painting one would mean painting a rectangle we never painted text in.
	if (Slot.nWidth == 0)
	{
		return;
	}

	const u32 nPitch = s_pFrameBuffer->GetPitch () / 4;
	FillRect (FrameBufferWords (), nPitch, Slot.nX, Slot.nY,
		  Slot.nWidth, Slot.nHeight, 0x00000000);

	Slot.Text[0] = '\0';
}

// Draw one line, from the text it was last given.  Kept apart from
// BareVideoLine() so that the present path can repaint a slot without having
// the text passed in again: the text lives in the slot, and repainting is
// something that happens once per frame, not once per line change.
//
// An empty slot is drawn as *nothing*, not as an erasure: use ClearSlot() for
// that.  This function used to try to do both - `pText[0] == 0` returned
// early, with a comment claiming the rectangle was cleared first - and it was
// not, so BareVideoFooterSetVisible() emptied the slot, called this, and left
// the frozen line exactly where it was.  Which is half of the symptom
// ("no se borra su zona") surviving its own fix.
void DrawSlot (unsigned nSlot)
{
	if (s_pFrameBuffer == nullptr || nSlot >= MaxSlots)
	{
		return;
	}

	// NOTE: slot 0 is NOT skipped when the panel is switched off, and that is
	// deliberate.  BareVideoLine() returns early while the panel is hidden -
	// nothing should be *written* to a hidden panel - but this function is the
	// repaint path, which runs once per frame, and skipping slot 0 here would
	// mean the strip under a visible panel is never refreshed.  Erasing goes
	// through ClearSlot(); drawing an empty slot here is a no-op.
	TLineSlot &Slot = s_Slots[nSlot];

	// Nothing was ever drawn here, or it was erased: nothing to draw.
	if (Slot.nWidth == 0 || Slot.Text[0] == '\0')
	{
		return;
	}

	const char *pText = Slot.Text;

	const u32 nPitch = s_pFrameBuffer->GetPitch () / 4;
	u32 *pDst = FrameBufferWords ();

	const unsigned nLineHeight = s_Font.GetCharHeight () + 2;

	// Wipe the rectangle first: the text changes width every second (the
	// counters grow), and the tail of a longer previous line would stay.
	FillRect (pDst, nPitch, Slot.nX, Slot.nY, Slot.nWidth, Slot.nHeight,
		  0x00000000);

	DrawText (pDst, nPitch, Slot.nX + PanelMargin, Slot.nY + 1, pText,
		  0x00FFFFFF);

	(void) nLineHeight;
}

void BareVideoLine (unsigned nSlot, const char *pText)
{
	if (s_pFrameBuffer == nullptr || nSlot >= MaxSlots)
	{
		return;
	}

	// Writing to a hidden panel makes no sense - it is invisible - so this one
	// *does* return early.  Erasing it goes through
	// DrawSlot(), which is where the note above explains why that one must not
	// return early.
	if (nSlot == 0 && !s_bFooterVisible)
	{
		BareVideoNoteHiddenPanelText (pText);
		return;
	}

	TLineSlot &Slot = s_Slots[nSlot];
	const u32 nPitch = s_pFrameBuffer->GetPitch () / 4;
	u32 *pDst = FrameBufferWords ();

	// nullptr means "erase this slot", and it erases the rectangle that slot
	// actually drew last time.  Nothing else can do it: these lines are painted
	// *after* the emulator's frame, and a DOS text screen does not repaint
	// itself, so a line nobody erases stays for ever - which is what happens
	// to the "CPU speed" message after Ctrl+F11.
	if (pText == nullptr)
	{
		// Where the pixels come back from: the mirror.  Repainting here, and
		// not in the caller, means every erase - the panel switch, a message
		// timing out, a message replaced by a shorter one - ends with the
		// emulator's picture visible again instead of a black rectangle.
		// The rectangle is kept: it is the region that has to be erased
		// the next time something is drawn there.  Only the pixels and the
		// text go.  Same function as the panel switch, on purpose.
		ClearSlot (nSlot);

		// No BareVideoRepaint() here any more.  The slot is in the reserved
		// strip, which the emulator does not draw to, so there is nothing
		// underneath it to put back: painting it black *is* the erase.  Until
		// .57 this called a full repaint of the picture per erase, which is
		// both unnecessary and - being a partial redraw next to a live scanout
		// - part of what made toggling the panel look dirty.
		return;
	}

	// One line per slot, stacked downwards, in the strip at the *bottom* of the
	// display that ComputeDestination() keeps the picture out of.
	//
	// Why the bottom and not the top-right corner it used to be: the strip is
	// the one region of the frame buffer the emulator never writes to, which
	// is what makes the text stable instead of being repainted over sixty
	// times a second (see the note in BareVideoPresent).  A 4:3 picture in a
	// 16:9 mode leaves those rows empty anyway, so nothing is taken from the
	// game - and if the monitor's own OSD uses the bottom, it draws on the
	// panel, not the other way round.
	const unsigned nLineHeight = s_Font.GetCharHeight () + 2;

	// Clamped twice, and both clamps matter.  strlen() is a size_t->unsigned
	// narrowing (a line of text is never 4 GB, but the compiler cannot know
	// that and -Wconversion is right to say so), and a text longer than the
	// screen would make nX unsigned-wrap and draw off the left edge.
	size_t nChars = strlen (pText);
	if (nChars > s_nModeWidth)
	{
		nChars = s_nModeWidth;
	}

	// Left-aligned and *fixed*, which is two changes in one.  It used to be
	// right-aligned, so every digit that disappeared (the queue count, the drop
	// counter) moved the whole line sideways and made it impossible to read
	// while watching it.  Now the line starts at the left edge and grows to the
	// right, so a changing number changes one end and nothing else moves.
	const unsigned nTextWidth = static_cast<unsigned> (nChars) * s_Font.GetCharWidth ();
	const unsigned nWidth = nTextWidth + 2 * PanelMargin;
	const unsigned nX = 0;
	// Stacked upwards from the last row of the mode: slot 0 (the panel) on the
	// bottom line, slot 1 (a message from the core) above it.  Both inside the
	// strip reserved by ComputeDestination.
	const unsigned nY = s_nModeHeight - (nSlot + 1) * nLineHeight;

	// Erase before drawing: the text changes width every second (the drop
	// counter grows), and without this the tail of the previous longer line
	// would stay behind.
	if (Slot.nWidth != 0)
	{
		FillRect (pDst, nPitch, Slot.nX, Slot.nY,
			  Slot.nWidth, Slot.nHeight, 0x00000000);
	}

	// A copy clamped to the same length as the box, so that the erase rectangle
	// and the text always agree: strlen() bounds the copy, and the longest line
	// this port draws is under 100 characters.  The copy also goes into the
	// slot, which is what lets the present path repaint it without the caller.
	if (nChars >= sizeof Slot.Text)
	{
		nChars = sizeof Slot.Text - 1;
	}
	memcpy (Slot.Text, pText, nChars);
	Slot.Text[nChars] = '\0';

	FillRect (pDst, nPitch, nX, nY, nWidth, nLineHeight, 0x00000000);
	DrawText (pDst, nPitch, nX + PanelMargin, nY + 1, Slot.Text, 0x00FFFFFF);

	Slot.nX = nX;
	Slot.nY = nY;
	Slot.nWidth = nWidth;
	Slot.nHeight = nLineHeight;
}

void BareVideoFooter (unsigned nRow, const char *pText)
{
	// The name the frame loop has always used for the panel.  Row 0 is the
	// panel; the parameter is kept so that the caller does not have to learn a
	// new name for the same thing.
	BareVideoLine (nRow, pText);
}

u64 BareVideoFramesPresented (void)
{
	// Counted in BareVideoPresent(), i.e. once per picture that reached the
	// frame buffer.  The frame loop uses it for two things: waiting until the
	// core has produced something before drawing the panel, and detecting a
	// DOS prompt (a text screen that is not changing presents nothing, and a
	// prompt is where the clock governor wants to be at 600 MHz).
	return s_nFramesPresented;
}

void BareVideoTimingTake (unsigned *pScaleMicros, unsigned *pBlitMicros)
{
	unsigned nScale = 0;
	unsigned nBlit = 0;
	if (s_nTimedPresents != 0)
	{
		nScale = static_cast<unsigned> (s_nScaleMicros / s_nTimedPresents);
		nBlit = static_cast<unsigned> (s_nBlitMicros / s_nTimedPresents);
	}

	s_nScaleMicros = 0;
	s_nBlitMicros = 0;
	s_nTimedPresents = 0;

	if (pScaleMicros != nullptr)
	{
		*pScaleMicros = nScale;
	}
	if (pBlitMicros != nullptr)
	{
		*pBlitMicros = nBlit;
	}
}

u64 BareVideoFramesChanged (void)
{
	// Frames that were not identical to the one before them.  A machine that
	// presents 70 frames a second and changes none of them is idle, and that is
	// the difference the clock governor needs and the present count cannot give
	// it.  See the note on s_nFramesChanged.
	return s_nFramesChanged;
}

u64 BareVideoDuplicatePresents (void)
{
	return s_nDuplicatePresents;
}

u64 BareVideoMicrosSinceLastFrame (void)
{
	if (s_nLastFrameMicros == 0)
	{
		return 0;
	}

	const u64 nNow = BareMicros ();

	return nNow > s_nLastFrameMicros ? nNow - s_nLastFrameMicros : 0;
}
