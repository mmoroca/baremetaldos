// logtee_test.cpp - check-logtee
//
// The log-to-file tee, on the host, for the two things that can be wrong with it
// and that no board will tell you about in time:
//
//   1  ORDER AND DUPLICATION.  Every line reaches the screen and the file, once
//      each, in the order it was written.  A tee that loses a line on the way to
//      one of the two sinks is the bug this class exists to avoid, and it is
//      invisible on a board until somebody diffs a photo against a file.
//
//   2  THE FLUSH POLICY.  The file is written in batches, on a count and on a
//      clock, and the two ways that can be wrong both look like "the log has
//      holes in it": a buffer that never flushes loses the tail, and a buffer
//      that flushes on every line spends the SD card on text.  Here time is a
//      parameter, so both edges can be reached without waiting two seconds.
//
#include <cstdio>
#include <cstring>
#include <string>

#include "bare_logtee.h"

static unsigned s_nFailures = 0;

static void Expect (bool bCondition, const char *pWhat)
{
	if (bCondition)
	{
		printf ("  ok     %s\n", pWhat);
	}
	else
	{
		printf ("  FALLO  %s\n", pWhat);
		s_nFailures++;
	}
}

// A sink that keeps what it was given, so the caller can compare it with what it
// wrote.  Also able to refuse (nFailAfter), because the tee has to say so.
class CRecorder : public TBareLogFileSink
{
public:
	CRecorder (void) : m_nFailAfter (-1), m_nWrites (0) {}

	int Write (const void *pBuffer, size_t nCount) override
	{
		if (m_nFailAfter >= 0 && (int) m_nWrites >= m_nFailAfter)
		{
			return -1;
		}

		m_nWrites++;
		m_Text.append ((const char *) pBuffer, nCount);

		return (int) nCount;
	}

	std::string m_Text;
	int m_nFailAfter;
	unsigned m_nWrites;
};

int main (void)
{
	printf ("log: el fichero de la tarjeta, y cuando se vuelca\n");

	// --- 1. both sinks, once each, in order ------------------------------
	{
		CRecorder File;
		CBareLogFile Tee (&File);

		const char *const pLines[] = {
			"BM-DOS arranca\n",
			"genet: MAC address is DE:AD:BE:EF:00:01\n",
			"net: DHCP 192.168.1.77 up\n",
			"Variable ipx::ipx updated to true\n",
		};

		u32 nNow = 0;
		for (const char *pLine : pLines)
		{
			Tee.Write (pLine, strlen (pLine), nNow);
			nNow += 10;
		}

		std::string Expected;
		for (const char *pLine : pLines)
		{
			Expected += pLine;
		}

		Expect (File.m_Text.empty (), "40 ms: aun no, no son dos segundos");
		Expect (Tee.GetPending () == Expected.size (), "y lo pendiente es exactamente lo escrito");

		Tee.FlushNow ();

		Expect (File.m_Text == Expected, "FlushNow() pone en el fichero lo mismo, y en el mismo orden");
		Expect (Tee.GetPending () == 0, "y no queda nada pendiente");
		Expect (Tee.IsFileHealthy (), "el fichero acepto todo: sano");
	}

	// --- 2. the clock flushes, the count flushes -------------------------
	{
		CRecorder File;
		CBareLogFile Tee (&File);

		const char *const pLine = "una linea\n";
		const size_t nLength = strlen (pLine);

		// 1999 ms: still buffered.  2000: written.  The edge, not "about two
		// seconds", because a flush that happens a frame late is a flush that
		// never happens on a machine that is switched off at the plug.
		Tee.Write (pLine, nLength, 0);
		Tee.Write (pLine, nLength, BARE_LOG_FLUSH_MS - 1);
		Expect (File.m_Text.empty (), "1999 ms: sigue en el buffer");

		Tee.Write (pLine, nLength, BARE_LOG_FLUSH_MS);
		Expect (File.m_Text == "una linea\nuna linea\nuna linea\n",
			"2000 ms: al fichero las tres, de golpe");

		// And the count: a burst of lines fills 3/4 of the buffer and flushes
		// without waiting for the clock, which is what keeps a boot's forty
		// config lines from being lost to one full buffer.
		CRecorder File2;
		CBareLogFile Burst (&File2);
		char Line[64];
		for (unsigned n = 0; n < 200; n++)
		{
			snprintf (Line, sizeof Line, "linea %03u de las que llenan\n", n);
			Burst.Write (Line, strlen (Line), 1);
		}
		Expect (!File2.m_Text.empty (), "200 lineas: algo llego al fichero sin pasar el reloj");
		Expect (Burst.GetLinesLost () == 0, "y no se perdio ninguna");
		// The point of the buffer, in one number: what reached the file is behind
		// what was written, but nothing was lost (checked above).  A class that
		// wrote every line through would pass "nothing lost" and fail this.
		Expect (File2.m_Text.size () < 200 * strlen ("linea 000 de las que llenan\n"),
			"el fichero va por detras de lo escrito: es un buffer, no una copia");
	}

	// --- 3. a file that refuses ------------------------------------------
	{
		CRecorder File;
		File.m_nFailAfter = 0;
		CBareLogFile Tee (&File);

		Tee.Write ("primera\n", 8, 0);
		Tee.FlushNow ();

		Expect (!Tee.IsFileHealthy (), "un fichero que rechaza la escritura se nota");
	}

	// --- 4. no file at all -----------------------------------------------
	{
		CBareLogFile Tee (nullptr);

		// SD:/dosbox.log could not be opened.  Nothing to write to, nothing to
		// complain about, and above all no crash: this is the case of a full or
		// write-protected card, and the boot has to go on.
		Tee.Write ("sin fichero\n", 12, 0);
		Tee.FlushNow ();

		Expect (Tee.IsFileHealthy () && Tee.GetPending () == 0 && Tee.GetLinesLost () == 0,
			"sin fichero: no se queja, no pierde, no se cuelga");
	}

	// --- 5. one line longer than the buffer ------------------------------
	{
		CRecorder File;
		CBareLogFile Tee (&File);

		std::string Huge (6000, 'x');
		Tee.Write (Huge.c_str (), Huge.size (), 0);

		Expect (File.m_Text == Huge, "una linea de 6000 bytes va entera al fichero, no se tira");
		Expect (Tee.GetLinesLost () == 0, "y no cuenta como perdida");
	}

	printf ("\n%s (%u fallos)\n", s_nFailures == 0 ? "TODO BIEN" : "HAY FALLOS",
		s_nFailures);

	return s_nFailures == 0 ? 0 : 1;
}
