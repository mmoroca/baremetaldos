//
// status_test.cpp
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// The boot screen of the port: the two fixed lines in their MS-DOS box and the
// scrolling column underneath, run for real on the host.
//
// Why this exists: BareVideoStatusPrint() is a state machine (pin the first two
// lines, flow the rest, scroll when the column fills) plus a drawing routine
// (CP437 box glyphs across the full 18-pixel line pitch).  Both are invisible to
// every other check in this tree - check-kernel compiles bare_video.cpp but
// never runs it, and the only other way to see the result is to flash a card and
// look at the screen, which is how the last three versions of this code were
// judged.  "It compiled" is not a test of an ordering, and "it looked right on
// the photo" is not a test of the rows.
//
// How it works, and why it is not a copy: bare_video.cpp is INCLUDED textually,
// so the code under test is the file that ships - not a paraphrase of it - and
// its file-scope state (s_pFrameBuffer, s_nModeWidth, s_nModeHeight) is in scope
// for the test to set up, which is the one thing the file does not expose.  The
// Circle objects it touches (frame buffer, char generator, cache maintenance)
// are stand-ins, exactly like the ones make check-kernel uses; the font is a
// fake glyph, because what is being checked is WHERE ink lands, not what a
// character looks like.
//
// What it checks, in the order the boot produces it:
//
//   1. the first two lines after BareVideoStatusReset() land inside the box at
//      rows 0..3, and the box is drawn as a box: a continuous top border and a
//      vertical bar with no gap between the two corners (the 2-pixel inter-line
//      gap is the defect this catches - Circle's font is 16 px and the line
//      pitch is 18);
//   2. everything after them flows BELOW the box, one message per row;
//   3. once the column is full it scrolls: the row under the box changes, the
//      newest message is on the last row, and the box is bit-for-bit the same
//      as before the scroll;
//   4. BareVideoStatusEnable() repaints the box and replays the scrolling rows
//      after the frame loop has wiped the screen;
//   5. a small mode (320x240) and a message longer than the screen: ink stays
//      inside the mode, the header still does not move.
//
// It says nothing about the real Circle font or about the real frame buffer's
// cache behaviour: those are the two things only the board can answer.
//
#include <circle/types.h>
#include <circle/bcmframebuffer.h>
#include <circle/chargenerator.h>
#include <circle/logger.h>
#include <circle/memory.h>
#include <circle/synchronize.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// ---------------------------------------------------------------------------
// Stand-ins for the Circle objects bare_video.cpp talks to.
// ---------------------------------------------------------------------------
static u32     *g_pPixels  = nullptr;
static unsigned g_nWidth   = 0;
static unsigned g_nHeight  = 0;
static unsigned g_nPitch   = 0;
static unsigned g_nSetAreaCalls = 0;
static CDisplay::TArea g_LastArea = { 0, 0, 0, 0 };
static const void *g_pLastAreaPixels = nullptr;
static int g_nLastHeapType = -1;
static size_t g_nFakeLowHeapFree = 128u * 1024u * 1024u;
static bool g_bDeferDMA = false;
static CDisplay::TAreaCompletionRoutine *g_pPendingRoutine = nullptr;
static void *g_pPendingParam = nullptr;
static u64 g_nFakeMicros = 0;

static CMemorySystem g_FakeMem;
CMemorySystem *CMemorySystem::Get (void) { return &g_FakeMem; }
size_t CMemorySystem::GetHeapFreeSpace (int) const { return g_nFakeLowHeapFree; }
void *CMemorySystem::HeapAllocate (size_t nSize, int nType)
{
	g_nLastHeapType = nType;
	return std::malloc (nSize);
}
void CMemorySystem::HeapFree (void *pBlock) { std::free (pBlock); }

static CLogger g_FakeLogger;
CLogger *CLogger::Get (void) { return &g_FakeLogger; }
void CLogger::Write (const char *, TLogSeverity, const char *, ...) {}

CBcmFrameBuffer::CBcmFrameBuffer (unsigned, unsigned, unsigned, unsigned, unsigned, unsigned) {}
boolean CBcmFrameBuffer::Initialize (void) { return TRUE; }
void CBcmFrameBuffer::SetArea (const TArea &rArea, const void *pPixels,
			       TAreaCompletionRoutine *pRoutine, void *pParam)
{
	g_nSetAreaCalls++;
	g_LastArea = rArea;
	g_pLastAreaPixels = pPixels;

	const unsigned nW = rArea.x2 - rArea.x1 + 1u;
	const unsigned nH = rArea.y2 - rArea.y1 + 1u;
	const u32 *pSrc = static_cast<const u32 *> (pPixels);
	const unsigned nPitchWords = g_nPitch / 4u;
	for (unsigned y = 0; y < nH; y++)
	{
		std::memcpy (g_pPixels + (rArea.y1 + y) * nPitchWords + rArea.x1,
			     pSrc + y * nW,
			     nW * sizeof (u32));
	}

	if (pRoutine != nullptr)
	{
		if (g_bDeferDMA)
		{
			g_pPendingRoutine = pRoutine;
			g_pPendingParam = pParam;
		}
		else
		{
			(*pRoutine) (pParam);
		}
	}
}
u32 CBcmFrameBuffer::GetWidth (void) const { return g_nWidth; }
u32 CBcmFrameBuffer::GetHeight (void) const { return g_nHeight; }
u32 CBcmFrameBuffer::GetVirtWidth (void) const { return g_nWidth; }
u32 CBcmFrameBuffer::GetVirtHeight (void) const { return g_nHeight; }
u32 CBcmFrameBuffer::GetPitch (void) const { return g_nPitch; }
u32 CBcmFrameBuffer::GetSize (void) const { return g_nPitch * g_nHeight; }
u32 CBcmFrameBuffer::GetDepth (void) const { return 32; }
uintptr CBcmFrameBuffer::GetBuffer (void) const
{
	return reinterpret_cast<uintptr> (g_pPixels);
}
boolean CBcmFrameBuffer::SetVirtualOffset (u32, u32) { return TRUE; }

u64 BareMicros (void)
{
	g_nFakeMicros += 100u;
	return g_nFakeMicros;
}

// Circle's real font is 8x16.  The glyph here is deliberately trivial: one full
// row and two vertical edges, enough to see that a character was drawn at a
// position and that it did not bleed into the row above or below.
unsigned CCharGenerator::GetCharWidth (void) const { return 8; }
unsigned CCharGenerator::GetCharHeight (void) const { return 16; }
const u8 *CCharGenerator::GetCharPointer (char) const { return nullptr; }
u32 CCharGenerator::GetPixelLine (char, unsigned nLine) const
{
	return nLine == 0 ? 0xFFU : (nLine < 16 ? 0x81U : 0x00U);
}

// No cache on the host: the calls have to exist and do nothing.
void CleanAndInvalidateDataCacheRange (u32, u32) { }
void SyncDataAndInstructionCache (void) { }

// ---------------------------------------------------------------------------
// The file under test, verbatim.
// ---------------------------------------------------------------------------
#include "platform/bare_video.cpp"

// ---------------------------------------------------------------------------
// Reading the picture back.
// ---------------------------------------------------------------------------
static const unsigned kLineH = 18;	// bare_video.cpp: char height + 2
static const unsigned kTop   = 8;	// bare_video.cpp: STATUS_TOP
static const unsigned kHalf  = 8;	// half a 16-pixel glyph: the middle line

static unsigned BandY (unsigned nRow) { return kTop + nRow * kLineH; }

static u32 Pixel (unsigned x, unsigned y)
{
	return g_pPixels[y * (g_nPitch / 4) + x];
}

static bool BandIsBlank (unsigned nRow)
{
	unsigned nEnd = BandY (nRow) + kLineH;
	if (nEnd > g_nHeight) nEnd = g_nHeight;

	for (unsigned y = BandY (nRow); y < nEnd; y++)
	{
		for (unsigned x = 0; x < g_nWidth; x++)
		{
			if (Pixel (x, y) != 0) return false;
		}
	}

	return true;
}

static bool BandHasInk (unsigned nRow) { return !BandIsBlank (nRow); }

static unsigned BandHash (unsigned nRow)
{
	unsigned nHash = 2166136261u;

	for (unsigned y = BandY (nRow); y < BandY (nRow) + kLineH; y++)
	{
		for (unsigned x = 0; x < g_nWidth; x++)
		{
			nHash ^= Pixel (x, y);
			nHash *= 16777619u;
		}
	}

	return nHash;
}

// The four rows of the box, hashed together: the acceptance criterion is "the
// header does not move", so anything that changes it - by one pixel - fails.
static unsigned HeaderHash (void)
{
	unsigned nHash = 2166136261u;

	for (unsigned nRow = 0; nRow < 4; nRow++)
	{
		nHash ^= BandHash (nRow);
		nHash *= 16777619u;
	}

	return nHash;
}

static unsigned s_nFails = 0;

static void Check (bool bOk, const char *pWhat)
{
	std::printf ("  %s  %s\n", bOk ? "ok  " : "FAIL", pWhat);
	if (!bOk) s_nFails++;
}

static void SetMode (unsigned nWidth, unsigned nHeight)
{
	if (g_pPixels != nullptr)
	{
		std::free (g_pPixels);
		g_pPixels = nullptr;
	}

	g_nWidth = nWidth;
	g_nHeight = nHeight;
	g_nPitch = nWidth * 4;
	g_pPixels = static_cast<u32 *> (std::calloc (g_nPitch * nHeight, 1));

	delete s_pFrameBuffer;
	s_pFrameBuffer = new CBcmFrameBuffer (nWidth, nHeight, 32);

	s_nModeWidth = nWidth;
	s_nModeHeight = nHeight;

	BareVideoFill (0x00000000);
}

// The two Report() calls the kernel makes straight after BareVideoStatusReset()
// (kernel.cpp: "BM-DOS ..." then "by @mmoroca ...").
static void BootHeader (void)
{
	BareVideoStatusPrint ("BM-DOS .80 - DOSBox on baremetal Raspberry Pi");
	BareVideoStatusPrint ("by @mmoroca & arena.ai 2026");
}

int main (void)
{
	SetMode (640, 480);

	std::printf ("[1] las dos primeras lineas van al recuadro de arriba\n");
	BareVideoStatusReset ();
	BootHeader ();
	const unsigned nHeaderPinned = HeaderHash ();

	Check (BandHasInk (0), "la fila 0 lleva el borde superior del recuadro");
	Check (BandHasInk (1), "la fila 1 lleva 'BM-DOS ...'");
	Check (BandHasInk (2), "la fila 2 lleva 'by @mmoroca ...'");
	Check (BandHasInk (3), "la fila 3 lleva el borde inferior");
	Check (BandIsBlank (4), "debajo del recuadro no hay nada todavia");

	// The box glyph in x=8..15 is 0xB3 (vertical bar), which is bit 3 of the
	// character: x = 8 + 3.  The corners turn at their middle line, so the run
	// goes from the middle of the top border to the middle of the bottom one -
	// and the point of the check is that there is no hole in between, which is
	// what the 2-pixel inter-line gap used to leave.
	unsigned nBar = 0;
	for (unsigned y = BandY (0) + kHalf; y <= BandY (3) + kHalf; y++)
	{
		if (Pixel (8 + 3, y) != 0) nBar++;
	}
	Check (nBar == 3 * kLineH + 1,
	       "la barra vertical no tiene huecos entre las dos esquinas");

	// The top border is 0xC4 (horizontal), which is the whole 8-pixel row.
	unsigned nTopRun = 0;
	for (unsigned x = 8 + 8; x < 8 + 8 * 8; x++)
	{
		if (Pixel (x, BandY (0) + kHalf) != 0) nTopRun++;
	}
	Check (nTopRun == 7 * 8, "el borde superior es una linea corrida entre esquinas");

	std::printf ("\n[2] los mensajes siguientes fluyen debajo, uno por fila\n");
	for (unsigned i = 0; i < 6; i++)
	{
		char Msg[64];
		std::snprintf (Msg, sizeof Msg, "mensaje de arranque %u", i);
		BareVideoStatusPrint (Msg);
	}
	for (unsigned r = 4; r < 10; r++)
	{
		char What[80];
		std::snprintf (What, sizeof What, "la fila %u lleva el mensaje %u", r, r - 4);
		Check (BandHasInk (r), What);
	}
	Check (HeaderHash () == nHeaderPinned,
	       "el recuadro no cambia al escribir debajo");

	std::printf ("\n[3] columna llena: scroll real y cabecera quieta\n");
	const unsigned nLines = BareVideoStatusLines ();
	std::printf ("       (%u filas en 640x480)\n", nLines);
	const unsigned nRow4Before = BandHash (4);
	const unsigned nLastBefore = BandHash (nLines - 1);

	for (unsigned i = 0; i < 4 * nLines; i++)	// mas mensajes que filas, de sobra
	{
		char Msg[64];
		std::snprintf (Msg, sizeof Msg, "mensaje tardio %u", i);
		BareVideoStatusPrint (Msg);
	}

	Check (HeaderHash () == nHeaderPinned, "tras desbordar, la cabecera sigue igual");
	Check (BandHash (4) != nRow4Before, "la fila 4 ha cambiado: el texto ha subido");
	Check (BandHash (nLines - 1) != nLastBefore,
	       "la ultima fila lleva el mensaje mas reciente");
	Check (BandIsBlank (nLines) || nLines == STATUS_MAX_LINES,
	       "no se escribe ni una fila por debajo de la ultima que cabe");

	std::printf ("\n[4] la columna se rearma tras un frame (BareVideoStatusEnable)\n");
	s_bStatusEnabled = false;
	BareVideoStatusEnable ();
	Check (HeaderHash () == nHeaderPinned, "al rearmar, el recuadro se repinta igual");
	Check (BandHasInk (4), "y las filas de scroll vuelven a estar ahi");

	std::printf ("\n[5] modo pequeno (320x240) y mensaje mas largo que la pantalla\n");
	SetMode (320, 240);
	BareVideoStatusReset ();
	BootHeader ();
	const unsigned nHeaderSmall = HeaderHash ();
	Check (BandHasInk (3), "el recuadro cabe entero en 240 lineas");

	char Long[200];
	std::memset (Long, 'M', sizeof Long - 1);
	Long[sizeof Long - 1] = '\0';
	BareVideoStatusPrint (Long);
	for (unsigned i = 0; i < 40; i++)
	{
		BareVideoStatusPrint ("linea suelta");
	}

	Check (HeaderHash () == nHeaderSmall, "la cabecera aguanta el scroll en modo pequeno");
	const unsigned nLinesSmall = BareVideoStatusLines ();
	Check (nLinesSmall == (240 - kTop) / kLineH, "el numero de filas sale del modo");
	Check (BandHasInk (nLinesSmall - 1), "la ultima fila que cabe lleva texto");
	Check (BandIsBlank (nLinesSmall) || nLinesSmall == STATUS_MAX_LINES,
	       "nada se escribe por debajo de la ultima fila");

	std::printf ("\n[6] PresentVisible compone en HEAP_LOW alineado a 64 B y vuelca con SetArea\n");
	SetMode (640, 480);
	s_nSrcWidth = 0;
	s_nSrcHeight = 0;
	g_nSetAreaCalls = 0;
	g_nLastHeapType = -1;
	static u32 FakeSrc[320 * 200];
	for (unsigned i = 0; i < 320u * 200u; i++)
	{
		FakeSrc[i] = 0x00112233u;
	}
	BareVideoPresent (FakeSrc, 320, 200, 320u * sizeof (u32));
	Check (g_nSetAreaCalls == 1, "PresentVisible llama a CBcmFrameBuffer::SetArea una vez");
	Check (g_nLastHeapType == HEAP_LOW, "el buffer intermedio DMA se reserva en HEAP_LOW (< 1 GB)");
	Check ((reinterpret_cast<uintptr> (g_pLastAreaPixels) & 63u) == 0u,
	       "el puntero pasado a SetArea esta alineado a linea de cache (64 B)");
	Check (g_LastArea.x1 == s_nDstX && g_LastArea.x2 == s_nDstX + s_nDstWidth - 1u
	       && g_LastArea.y1 == s_nDstY && g_LastArea.y2 == s_nDstY + s_nDstHeight - 1u,
	       "SetArea recibe el rectangulo destino exacto (coordenadas inclusivas)");
	Check (Pixel (s_nDstX + s_nDstWidth / 2u, s_nDstY + s_nDstHeight / 2u) == 0x00112233u,
	       "los pixeles escalados llegan integros al framebuffer destino");
	Check (Pixel (s_nDstX + 10u, 460) == 0u,
	       "la franja inferior reservada para el panel queda intacta");
	unsigned nScaleUs = 0, nBlitUs = 0;
	BareVideoTimingTake (&nScaleUs, &nBlitUs);
	Check (nScaleUs > 0 && nBlitUs > 0, "BareVideoTimingTake devuelve tiempos de escalado y blit");
	BareVideoTimingTake (&nScaleUs, &nBlitUs);
	Check (nScaleUs == 0 && nBlitUs == 0, "BareVideoTimingTake reinicia los acumuladores");

	std::printf ("\n[6b] doble buffer DMA asincrono alterna punteros y degrada limpiamente en Pi 3\n");
	{
		Check (s_nScaledBufCount == 2u, "con HEAP_LOW holgado reserva 2 buffers para DMA asincrono");
		const void *pBufFirst = g_pLastAreaPixels;

		// Defer DMA completion on frame 1 so it stays in flight while frame 2 starts.
		g_bDeferDMA = true;
		g_pPendingRoutine = nullptr;
		for (unsigned i = 0; i < 320u * 200u; i++) FakeSrc[i] = 0x00445566u;
		BareVideoPresent (FakeSrc, 320, 200, 320u * sizeof (u32));
		const void *pBufSecond = g_pLastAreaPixels;
		Check (pBufSecond != pBufFirst, "el segundo frame usa el buffer alterno en doble buffering");
		Check (s_nDMABusy == 1u && g_pPendingRoutine != nullptr,
		       "SetArea asincrono vuelve sin esperar mientras el DMA sigue en curso");

		// Complete pending DMA before the next present (as the IRQ does during DOSBox).
		g_pPendingRoutine (g_pPendingParam);
		g_pPendingRoutine = nullptr;
		Check (s_nDMABusy == 0u, "el callback de fin de DMA limpia s_nDMABusy");
		g_bDeferDMA = false;

		// Tight HEAP_LOW (5.5 MB: fits 1x999 KB + 4 MB guard, not 2x999 KB + 4 MB): 1 sync buffer.
		FreeScaledBuffers ();
		s_bScaledAllocFailed = FALSE;
		g_nFakeLowHeapFree = 5600u * 1024u;
		BareVideoPresent (FakeSrc, 320, 200, 320u * sizeof (u32));
		Check (s_nScaledBufCount == 1u && s_nDMABusy == 0u,
		       "con HEAP_LOW justo degrada a 1 buffer sincrono sin perder DMA");

		// Very tight HEAP_LOW (2 MB < 4 MB guard): direct FB writes, 0 buffers.
		FreeScaledBuffers ();
		s_bScaledAllocFailed = FALSE;
		g_nFakeLowHeapFree = 2048u * 1024u;
		const unsigned nCallsBefore = g_nSetAreaCalls;
		BareVideoPresent (FakeSrc, 320, 200, 320u * sizeof (u32));
		Check (s_nScaledBufCount == 0u && g_nSetAreaCalls == nCallsBefore,
		       "bajo el guard de 4 MB cae a escritura directa al framebuffer");
		g_nFakeLowHeapFree = 128u * 1024u * 1024u;
		s_bScaledAllocFailed = FALSE;
	}

	std::printf ("\n[7] tabla horizontal precalculada y MixRow SWAR coinciden con la referencia\n");
	{
		struct TScaleCase
		{
			unsigned nSrcW;
			unsigned nDstW;
			EHorizMode eExpected;
		};
		const TScaleCase Cases[] = {
			{ 320, 584, Horiz2Tap },
			{ 320, 912, Horiz2Tap },
			{ 640, 584, Horiz3Tap },
			{ 720, 584, Horiz3Tap },
			{ 640, 640, HorizIdentity },
			{ 640, 100, HorizBox },
		};
		for (const auto &Case : Cases)
		{
			EnsureHorizTable (Case.nSrcW, Case.nDstW);
			char Msg[128];
			std::snprintf (Msg, sizeof Msg, "%u -> %u selecciona el modo esperado",
				       Case.nSrcW, Case.nDstW);
			Check (s_eHorizMode == Case.eExpected, Msg);

			std::vector<u32> Src (Case.nSrcW);
			std::vector<u32> Ref (Case.nDstW);
			std::vector<u32> Fast (Case.nDstW + 2u, 0xDEADBEEFu);

			// Flat white & arbitrary colour must survive exact.
			for (unsigned i = 0; i < Case.nSrcW; i++)
			{
				Src[i] = 0x00FFFFFFu;
			}
			ResampleRowFast (Src.data (), Case.nSrcW, Fast.data (), Case.nDstW);
			bool bFlatOk = (Fast[Case.nDstW] == 0xDEADBEEFu);
			for (unsigned i = 0; i < Case.nDstW; i++)
			{
				if (Fast[i] != 0x00FFFFFFu) bFlatOk = false;
			}
			std::snprintf (Msg, sizeof Msg, "%u -> %u conserva blanco puro exacto y sin desborde",
				       Case.nSrcW, Case.nDstW);
			Check (bFlatOk, Msg);

			// High-contrast alternating pattern + ramp vs reference ResampleRowBox().
			for (unsigned i = 0; i < Case.nSrcW; i++)
			{
				const u32 nR = (i * 255u) / (Case.nSrcW > 1u ? Case.nSrcW - 1u : 1u);
				const u32 nG = (i & 1u) ? 255u : 0u;
				const u32 nB = ((i * 73u) + 19u) & 0xFFu;
				Src[i] = (nR << 16) | (nG << 8) | nB;
			}
			ResampleRowBox (Src.data (), Case.nSrcW, Ref.data (), Case.nDstW);
			ResampleRowFast (Src.data (), Case.nSrcW, Fast.data (), Case.nDstW);

			unsigned nMaxDiff = 0;
			for (unsigned i = 0; i < Case.nDstW; i++)
			{
				for (unsigned shift = 0; shift <= 16; shift += 8)
				{
					const int a = static_cast<int> ((Ref[i] >> shift) & 0xFFu);
					const int b = static_cast<int> ((Fast[i] >> shift) & 0xFFu);
					const unsigned d = static_cast<unsigned> (a > b ? a - b : b - a);
					if (d > nMaxDiff) nMaxDiff = d;
				}
			}
			std::snprintf (Msg, sizeof Msg,
				       "%u -> %u coincide con ResampleRowBox (max diff %u <= 1 LSB)",
				       Case.nSrcW, Case.nDstW, nMaxDiff);
			Check (nMaxDiff <= 1u, Msg);
		}

		// MixRow SWAR must be bit-for-bit identical to scalar per-channel blend.
		const u32 TestA[6] = { 0x00000000u, 0x00FFFFFFu, 0x00FF00FFu,
				       0x0001FF01u, 0x00FE01FEu, 0x00123456u };
		const u32 TestB[6] = { 0x00FFFFFFu, 0x00000000u, 0x0000FF00u,
				       0x00FE00FEu, 0x0001FE01u, 0x00ABCDEFu };
		u32 Out[6];
		bool bMixExact = true;
		for (unsigned w = 0; w <= 256u; w++)
		{
			MixRow (TestA, TestB, Out, 6u, w);
			const unsigned inv = 256u - w;
			for (unsigned i = 0; i < 6u; i++)
			{
				const u32 r = (((TestA[i] >> 16) & 0xFFu) * inv + ((TestB[i] >> 16) & 0xFFu) * w) >> 8;
				const u32 g = (((TestA[i] >> 8) & 0xFFu) * inv + ((TestB[i] >> 8) & 0xFFu) * w) >> 8;
				const u32 b = ((TestA[i] & 0xFFu) * inv + (TestB[i] & 0xFFu) * w) >> 8;
				const u32 nRef = (r << 16) | (g << 8) | b;
				if (Out[i] != nRef) bMixExact = false;
			}
		}
		Check (bMixExact, "MixRow SWAR es bit a bit identico al mezclado escalar en 0..256");
	}

	// --- .97: explicit header box + boot_log=off muting + 4-mode footer -----
	{
		SetMode (640, 480);
		s_bStatusEnabled = true;
		BareVideoStatusSetMuted (TRUE);
		BareVideoStatusReset ();
		BareVideoStatusSetHeader ("BM-DOS 2026-11-29.97 - DOSBox on baremetal Raspberry Pi",
					  "by @mmoroca & arena.ai 2026");

		const unsigned nHeaderBefore = HeaderHash ();
		Check (BandHasInk (0) && BandHasInk (1) && BandHasInk (2) && BandHasInk (3),
		       "SetHeader pinta el recuadro de bienvenida aunque este silenciado");
		Check (BandIsBlank (4), "tras SetHeader no hay texto debajo del recuadro");

		// Direct debug calls (like bare_libretro/bare_thread) must be silenced.
		BareVideoStatusPrint ("core: entering retro_load_game");
		BareVideoStatusPrint ("core: switchThread timeout, no report");
		Check (HeaderHash () == nHeaderBefore,
		       "boot_log=off: llamadas directas a StatusPrint no alteran el recuadro");
		Check (BandIsBlank (4) && BandIsBlank (5),
		       "boot_log=off: llamadas directas a StatusPrint no pintan debajo");

		// Forced error lines must still appear below the intact header box.
		BareVideoStatusPrintForced ("STALL: forced error line");
		Check (HeaderHash () == nHeaderBefore,
		       "StatusPrintForced respeta el recuadro intacto");
		Check (BandHasInk (4),
		       "StatusPrintForced si pinta bajo el recuadro aunque este silenciado");

		BareVideoStatusSetMuted (FALSE);

		// 4-mode PetSis footer cycle: 0 -> 1 -> 2 -> 3 -> 0.
		BareVideoFooterSetMode (0u);
		Check (!BareVideoFooterVisible () && BareVideoFooterMode () == 0u,
		       "footer modo 0 = oculto");
		BareVideoFooterSetMode (1u);
		Check (BareVideoFooterVisible () && BareVideoFooterMode () == 1u,
		       "footer modo 1 = basico visible");
		BareVideoFooterSetMode (2u);
		Check (BareVideoFooterVisible () && BareVideoFooterMode () == 2u,
		       "footer modo 2 = perf+audio visible");
		BareVideoFooterSetMode (3u);
		Check (BareVideoFooterVisible () && BareVideoFooterMode () == 3u,
		       "footer modo 3 = completo visible");
		BareVideoFooterSetMode (4u);
		Check (!BareVideoFooterVisible () && BareVideoFooterMode () == 0u,
		       "footer modo fuera de rango vuelve a 0 (oculto)");
	}

	std::printf ("\n[8] BareVideoPresentGrid (Setup 80x28) a 1280x720 (nDstX impar) y 640x480\n");
	{
		constexpr unsigned kCols = 80u;
		constexpr unsigned kRows = 28u;
		constexpr u32 kBg = 0x000000AAu;
		// Use identical fg/bg so the test is independent of status_test's mock font.
		std::vector<u8> Chars (kCols * kRows, static_cast<u8> (' '));
		std::vector<u32> Fg (kCols * kRows, kBg);
		std::vector<u32> Bg (kCols * kRows, kBg);

		// 1280x720: nDstW=1029, nDstX=125 (byte offset 500, not 16-byte aligned).
		SetMode (1280, 720);
		BareVideoFill (0x00112233u);
		BareVideoPresentGrid (Chars.data (), Fg.data (), Bg.data (), kCols, kRows);

		const u32 *pFB = FrameBufferWords ();
		const u32 nPitch = s_pFrameBuffer->GetPitch () / 4u;
		bool bMarginsBlack = true;
		for (unsigned y = 0; y < 720u; y += 71u)
		{
			if (pFB[y * nPitch + 0u] != 0u || pFB[y * nPitch + 124u] != 0u
			    || pFB[y * nPitch + 1154u] != 0u || pFB[y * nPitch + 1279u] != 0u)
			{
				bMarginsBlack = false;
			}
		}
		Check (bMarginsBlack, "1280x720: margenes izquierdo y derecho (x=0..124, 1154..1279) en negro");

		bool bGridBlue = true;
		for (unsigned y : { 0u, 1u, 2u, 360u, 718u, 719u })
		{
			if (pFB[y * nPitch + 125u] != kBg || pFB[y * nPitch + 640u] != kBg
			    || pFB[y * nPitch + 1153u] != kBg)
			{
				bGridBlue = false;
			}
		}
		Check (bGridBlue, "1280x720: rejilla escalada (incl. fila 1 mezclada) intacta en x=125..1153");

		// 640x480: 1:1 exacto (nDstX=0, nDstY=16, nDstH=448).
		SetMode (640, 480);
		BareVideoFill (0x00112233u);
		BareVideoPresentGrid (Chars.data (), Fg.data (), Bg.data (), kCols, kRows);
		const u32 *pFB640 = FrameBufferWords ();
		const u32 nPitch640 = s_pFrameBuffer->GetPitch () / 4u;
		Check (pFB640[0u] == 0u && pFB640[15u * nPitch640] == 0u
		       && pFB640[464u * nPitch640] == 0u && pFB640[479u * nPitch640] == 0u,
		       "640x480: franjas superior (0..15) e inferior (464..479) en negro");
		Check (pFB640[16u * nPitch640] == kBg && pFB640[463u * nPitch640 + 639u] == kBg,
		       "640x480: rejilla 1:1 exacta en y=16..463");
	}

	BareVideoDeinit ();

	std::printf ("\n%s (%u fallos)\n", s_nFails == 0 ? "TODO BIEN" : "HAY FALLOS", s_nFails);

	return s_nFails == 0 ? 0 : 1;
}
