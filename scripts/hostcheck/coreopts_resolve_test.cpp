// coreopts_resolve_test.cpp - check-coreopts (second half): who answers an option
//
// The .85 board log had ninety lines of
//
//     RETRO_ENVIRONMENT_GET_VARIABLE failed for core option "X".
//
// and one of them was fatal for the feature the round was about:
//
//     GET_VARIABLE failed for core option "ipx"  ->  Variable ipx::ipx updated to false
//
// This file reproduces the decision the frontend makes for one key, with the same
// two questions in the same order: bare_coreopts::Lookup() first (the seven options
// the port decides), then the value list the core handed over.  If neither has an
// answer, the answer is "false" - and the core turns that into its own default
// applied over dosbox.conf, which is exactly the bug.
//
// Why a copy and not the real code: the function lives in bare_libretro.cpp, which
// cannot be linked on the host (it wants the whole of DOSBox).  What is duplicated
// here is three `if`s, and the real file's behaviour is watched by check-kernel
// compiling it and by the board log this round was written from.  A copy of three
// `if`s with a case per branch is still better than no case at all.
#include <cstdio>
#include <cstring>

#include "bare_coreopts.h"

static unsigned s_nFailures = 0;

static void Expect (bool bCondition, const char *pWhat, const char *pGot = nullptr,
		    const char *pWant = nullptr)
{
	if (bCondition)
	{
		printf ("  ok     %s\n", pWhat);
		return;
	}

	printf ("  FALLO  %s", pWhat);
	if (pGot != nullptr || pWant != nullptr)
	{
		printf ("  (got \"%s\", want \"%s\")", pGot != nullptr ? pGot : "",
			pWant != nullptr ? pWant : "");
	}
	printf ("\n");
	s_nFailures++;
}

// The core's list, as the frontend keeps it after SET_CORE_OPTIONS_V2_INTL: key ->
// first value of the option's own array.  Three keys, chosen because they are the
// three shapes in the log: a bool, an int, and a string with a list.
struct TCoreOption { const char *pKey; const char *pFirstValue; };
static const TCoreOption CoreOptions[] = {
	{ "ipx",	"true" },     // dosbox-core's default for it is true
	{ "memsize",	"16" },
	{ "machine",	"svga_s3" },
	{ "option_handling", "default" },
};

static const char *FromCore (const char *pKey)
{
	for (const TCoreOption &Option : CoreOptions)
	{
		if (strcmp (Option.pKey, pKey) == 0)
		{
			return Option.pFirstValue;
		}
	}

	return nullptr;
}

static const char *Resolve (const char *pKey)
{
	const char *pValue = bare_coreopts::Lookup (pKey);
	if (pValue == nullptr)
	{
		pValue = FromCore (pKey);
	}

	return pValue;
}

int main (void)
{
	printf ("opciones del nucleo: quien contesta a cada clave\n");

	// 1. The port's own seven still win, and they win OVER the core's list: this
	//    is what keeps the cycles at 24000 instead of the core's default.
	Expect (Resolve ("cpu_cycles") != nullptr
		&& strcmp (Resolve ("cpu_cycles"), "2") == 0,
		"cpu_cycles la contesta el puerto (2), no el nucleo", Resolve ("cpu_cycles"), "2");
	Expect (Resolve ("cpu_cycles_mode") != nullptr
		&& strcmp (Resolve ("cpu_cycles_mode"), "fixed") == 0,
		"cpu_cycles_mode la contesta el puerto (fixed)");

	// 2. And the one this round is about.  `ipx` is in both places: the port says
	//    "true" and the core's own list starts at "true" too, so the two agree -
	//    which is why answering either one of them fixes it.  The port answering
	//    first is what makes it independent of the core's default changing.
	Expect (Resolve ("ipx") != nullptr && strcmp (Resolve ("ipx"), "true") == 0,
		"ipx se contesta \"true\" y NO se cae al defecto del nucleo",
		Resolve ("ipx") != nullptr ? Resolve ("ipx") : "(false)",
		"true");

	// 3. Keys the port does not decide: an answer, and one from the core's own
	//    list, so that CoreOptions::operator[] finds it and does not log.
	Expect (Resolve ("memsize") != nullptr && strcmp (Resolve ("memsize"), "16") == 0,
		"memsize: valor de la lista del nucleo", Resolve ("memsize"), "16");
	Expect (Resolve ("option_handling") != nullptr,
		"option_handling: valor de la lista del nucleo",
		Resolve ("option_handling"), "default");

	// 4. A key nobody handed over: "no answer" is the honest reply, and it is the
	//    only case that may produce the core's "GET_VARIABLE failed" line.  A
	//    frontend that invented a value here would be lying to the core.
	Expect (Resolve ("clave_que_no_existe") == nullptr,
		"una clave que nadie entrego no se inventa");

	// 5. What the board log would look like if this were still broken, kept as a
	//    number: the round that produced the log had 90 of these.  This is not an
	//    assertion about the core, it is the reason the file exists.
	printf ("  (el log de .85 tenia 90 lineas \"GET_VARIABLE failed\"; una de ellas\n"
		"   decidio que ipx=0 con C_IPX=1 y la opcion contestada)\n");

	printf ("\n%s (%u fallos)\n", s_nFailures == 0 ? "TODO BIEN" : "HAY FALLOS",
		s_nFailures);

	return s_nFailures == 0 ? 0 : 1;
}
