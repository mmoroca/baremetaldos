// corelines_test.cpp - check-corelines
//
// The one text rule the port applies to a line arriving from the core, and the
// reason the *other* symptom of the .85 log is NOT a rule here.
//
//   1. THE NEWLINE.  The core's own formatter ends every line with '\n'
//      (libretro/src/log.h: `log_cb (msg_level, "%s\n", text)`) and Circle's
//      logger adds one of its own.  The .85 board log is 551 lines of which 212
//      are empty, one after every single core line.  Stripping the trailing
//      newline is the fix, and the port is the only layer that can make it,
//      because the '\n' is part of the format string the core hands over.
//
//   2. THE DUPLICATE, WHICH IS NOT A RULE HERE.  Ctrl+F11 printed the same
//      sentence twice, 5 ms apart, once as "dosbox: CPU speed: fixed 16001
//      cycles." and once without the prefix.  That was first "fixed" in the
//      port with a filter: drop a line equal to the previous one, ignoring the
//      "dosbox: " prefix, if it arrived within 5 ms.  That was wrong, and this
//      file is where the wrongness is recorded - a filter over a symptom hides
//      a duplication that has an owner.
//
//      The owner is the core.  showOsdImpl() puts the message on the screen AND
//      writes it to the log, and its callers had already written it with
//      LOG_MSG, which arrives in the log as "dosbox: <text>".  Fixed where it
//      happens: patches/dosbox-core/0005-osd-does-not-log.patch adds
//      showOsdQuiet() (the OSD without the log write) and uses it at the five
//      call sites under __LIBRETRO__ in src/cpu/cpu.cpp and src/dos/drives.cpp,
//      each of which now asks for its log line explicitly.
//
//      So what this test checks, second, is that the filter does not come back
//      and that the patch is still the shape it was verified to be.
#include <cstdio>
#include <cstring>

namespace
{
int s_nFailures = 0;

void Expect (bool ok, const char *pWhat)
{
	printf ("  %s %s\n", ok ? "ok  " : "FALLO", pWhat);
	if (!ok)
	{
		s_nFailures++;
	}
}

// --- 1. one newline -------------------------------------------------------

void StripNewlines (char *pText)
{
	size_t nLength = strlen (pText);
	while (nLength > 0 && (pText[nLength - 1] == '\n' || pText[nLength - 1] == '\r'))
	{
		pText[--nLength] = '\0';
	}
}

// --- helpers for the two "what the source says" checks --------------------

// Returns true if any line of the file contains both pOne and pTwo (either of
// the second string being null means "only the first matters").
bool FileHasLineWith (const char *pPath, const char *pOne, const char *pTwo)
{
	FILE *pFile = fopen (pPath, "r");
	if (pFile == nullptr)
	{
		return false;
	}

	bool bFound = false;
	char Line[1024];
	while (!bFound && fgets (Line, sizeof Line, pFile) != nullptr)
	{
		if (strstr (Line, pOne) != nullptr
		    && (pTwo == nullptr || strstr (Line, pTwo) != nullptr))
		{
			bFound = true;
		}
	}

	fclose (pFile);

	return bFound;
}

int CountLinesWith (const char *pPath, const char *pOne, const char *pTwo)
{
	FILE *pFile = fopen (pPath, "r");
	if (pFile == nullptr)
	{
		return -1;
	}

	int n = 0;
	char Line[1024];
	while (fgets (Line, sizeof Line, pFile) != nullptr)
	{
		if (strstr (Line, pOne) != nullptr
		    && (pTwo == nullptr || strstr (Line, pTwo) != nullptr))
		{
			n++;
		}
	}

	fclose (pFile);

	return n;
}
}

int main (void)
{
	printf ("una sola linea (el nucleo pone el \\n dentro del formato)\n");

	{
		char Text[] = "CPU speed: fixed 1000 cycles.\n";
		StripNewlines (Text);
		Expect (strcmp (Text, "CPU speed: fixed 1000 cycles.") == 0,
			"un \\n al final se va");

		char Two[] = "line\n\n";
		StripNewlines (Two);
		Expect (strcmp (Two, "line") == 0, "dos \\n tambien");

		char CrLf[] = "line\r\n";
		StripNewlines (CrLf);
		Expect (strcmp (CrLf, "line") == 0, "\\r\\n de un mensaje de Windows");

		char None[] = "without a newline";
		StripNewlines (None);
		Expect (strcmp (None, "without a newline") == 0,
			"sin \\n no se toca nada");

		char Only[] = "\n";
		StripNewlines (Only);
		Expect (Only[0] == '\0', "una linea que era solo \\n queda vacia");

		char Inside[] = "two\nhalves\n";
		StripNewlines (Inside);
		Expect (strcmp (Inside, "two\nhalves") == 0,
			"un \\n en medio se queda: es la misma linea, no dos");
	}

	printf ("\n");

	printf ("el duplicado del OSD no se filtra: se arregla donde nace\n");

	{
		// The removed rule.  If it ever comes back, the duplication it was
		// hiding is back too, and nobody will look for it again.
		Expect (FileHasLineWith ("src/platform/bare_libretro.cpp", "== '\\n'", nullptr),
			"el puerto sigue recortando el \\n que pone el nucleo");

		Expect (!FileHasLineWith ("src/platform/bare_libretro.cpp", "dosbox: ", "strncmp"),
			"y no compara prefijos para decidir que linea es un duplicado");

		Expect (!FileHasLineWith ("src/platform/bare_libretro.cpp", "5000", "BareMicros"),
			"ni tiene una ventana de 5 ms que decida eso");
	}

	printf ("\n");

	{
		// The patch, and it is checked by its shape rather than by applying it:
		// what matters is that the OSD path does not write to the log and that
		// the disk swap kept its own line.
		const char *pPatch = "patches/dosbox-core/0005-osd-does-not-log.patch";

		Expect (FileHasLineWith (pPatch, "+void showOsdQuiet(", nullptr),
			"el parche 0005 anade showOsdQuiet (el OSD sin escribir en el log)");

		Expect (FileHasLineWith (pPatch, "+    if (msg_api_version < 1) {", nullptr),
			"la implementacion llama al frontend...");

		Expect (!FileHasLineWith (pPatch, "+        retro::log (", nullptr),
			"...y no a retro::log");

		// En el parche la linea es "+" y luego un TAB: el prefijo + no va
		// pegado al nombre, que es como se lee un diff y como no se lee un
		// literal de C.
		const int nSites = CountLinesWith (pPatch, "+", "retro::showOsdQuiet(");
		Expect (nSites == 5, "y los cinco sitios del nucleo pasan a el (5)");
		printf ("       sitios: %d\n", nSites);

		// drives.cpp: the LOG_MSG used to live in the #else arm, so switching
		// the OSD call alone would have lost the disk-swap line from the log.
		Expect (FileHasLineWith (pPatch, "+", "LOG_MSG(\"Drive %c"),
			"el cambio de disco conserva su linea de log (estaba en el #else)");
	}

	printf ("\n");
	if (s_nFailures != 0)
	{
		printf ("%d fallos\n", s_nFailures);
		return 1;
	}

	printf ("0 fallos\n");
	return 0;
}
