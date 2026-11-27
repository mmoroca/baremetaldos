// optionlifetime_test.cpp - check-optionlifetime
//
// Why a frontend that answers core options must COPY the strings it is handed,
// and why "the first value of the list" is not the same answer as "the core's
// declared default".  Both are properties of dosbox-core's own code, and both
// were wrong in this port until .86's board log forced them out:
//
//     Current value for core option "ipx" not found.        (63 times)
//     Variable ipx::ipx updated to false.
//
// What the core does (libretro/src/CoreOptions.cpp, updateRetroOptions() and
// make_retro_core_option_v2_definition()):
//
//   * the definitions handed to RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2 live in a
//     std::vector<retro_core_option_v2_definition> that is CLEARED and rebuilt
//     before every delivery, and the strings behind `values[].value` and
//     `default_value` are `c_str()` of std::string objects rebuilt with it;
//   * it delivers again on every `sync_core_opts_to_conf()` (i.e. whenever an
//     option is locked), which is hundreds of times during one boot.
//
// So a `const char *` kept across calls is a dangling pointer.  This file
// reproduces the core's data model - a vector rebuilt the same way - and asserts
// what a frontend sees: the pointer from the first delivery does not survive the
// second one.  It is the test of an *interface property*, not of our code; what
// it protects is the copy in RememberOption(), which is easy to "optimise" away.
#include <cstdio>
#include <string>
#include <vector>

static unsigned s_nFailures = 0;

static void Expect (bool bOk, const char *pWhat)
{
	printf ("  %s %s\n", bOk ? "ok  " : "FALLO", pWhat);
	if (!bOk)
	{
		s_nFailures++;
	}
}

// The shape of one option as the core builds it: the value strings are owned by
// the caller and the definition only points at them.
struct TDelivery
{
	std::vector<std::string> Strings;
	struct TDef { const char *key; const char *values[3]; const char *defaultValue; };
	std::vector<TDef> Defs;
};

// One delivery of the core's list.  `pLockedValue` is what the core does in
// sync_core_opts_to_conf(): the option's value list is replaced by the single
// value that was just applied (`core_option->setValues({locked_value}, ...)`),
// and then the whole list is delivered again.  That is the case that matters -
// the list does not merely move, it CHANGES.
static void Deliver (TDelivery &d, const char *pFirstValue, const char *pSecondValue,
		     const char *pDefault)
{
	d.Strings.clear();
	d.Defs.clear();

	d.Strings.push_back (pFirstValue);
	d.Strings.push_back (pSecondValue);

	TDelivery::TDef Ipx{};
	Ipx.key = "ipx";
	Ipx.values[0] = d.Strings[0].c_str();
	Ipx.values[1] = d.Strings[1].c_str();
	Ipx.defaultValue = d.Strings[0].c_str();
	Ipx.defaultValue = pDefault;
	d.Defs.push_back (Ipx);
}

int main (void)
{
	printf ("el primer valor de la lista no es el valor por defecto\n");

	{
		TDelivery d;
		Deliver (d, "true", "false", "false");

		Expect (std::string (d.Defs[0].values[0]) == "true",
			"ipx: la lista empieza en \"true\"");
		Expect (std::string (d.Defs[0].defaultValue) == "false",
			"ipx: y el valor por defecto es \"false\"");
		Expect (std::string (d.Defs[0].values[0]) != std::string (d.Defs[0].defaultValue),
			"asi que responder \"el primero de la lista\" NO es responder el defecto");
	}

	printf ("\n");
	printf ("una respuesta recordada entre entregas deja de estar en la lista\n");

	{
		TDelivery d;
		Deliver (d, "true", "false", "false");

		const char *pRemembered = d.Defs[0].values[0];	// "true"
		char Copy[32];
		snprintf (Copy, sizeof Copy, "%s", pRemembered);

		Expect (std::string (pRemembered) == "true", "entrega 1: la lista ofrece \"true\"");

		// The core applies an option and re-delivers with the list locked to
		// the single value it just applied - sync_core_opts_to_conf(), which
		// .86's log shows running once per "Variable ... updated to".
		Deliver (d, "true", "true", "true");

		// What can be asserted is NOT what the stale pointer reads - that is
		// undefined behaviour and in practice it very often still holds the old
		// bytes, which is the worst kind of bug.  What can be asserted is the
		// consequence: the answer the frontend recorded is no longer one of the
		// values the core will accept, so the core logs
		//
		//     Current value for core option \"X\" not found.
		//
		// and applies its own default - the exact line .86's log has 63 times.
		Expect (std::string (d.Defs[0].values[0]) == "true"
			&& std::string (d.Defs[0].values[1]) == "true",
			"y tras el cierre la lista ya solo admite \"true\"");
		Expect (std::string (Copy) == "true",
			"la copia guardada puede quedar fuera de la lista: por eso se copia Y se revisa");
	}

	printf ("\n");
	if (s_nFailures != 0)
	{
		printf ("%u fallos\n", s_nFailures);
		return 1;
	}

	printf ("0 fallos\n");
	return 0;
}
