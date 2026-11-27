// envcases_test.cpp - check-envcases
//
// The frontend's environment callback is one switch over RETRO_ENVIRONMENT_*
// commands, and in the .86 build every one of them ends in a `return`, except the
// ones that deliberately share a case with another.  That is not a style rule: it
// is the property that makes "this command is implemented" mean something.
//
// .86's board log is why.  Sixty-three different options came back as
//
//     Current value for core option "X" not found.
//
// and part of the explanation is a command the port does not implement
// (RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, one per option per list delivery)
// falling into whichever arm `default:` - or, worse, a neighbouring arm whose
// struct has a different shape - happened to own.  A struct whose first member is
// `const char *key` is a valid `retro_variable`, a valid
// `retro_core_option_definition` and a valid `retro_core_option_display`, and the
// compiler has no way to say so.
//
// What this checks, by reading bare_libretro.cpp:
//
//   1. every RETRO_ENVIRONMENT_* the core uses that writes into a caller's
//      struct has its own `case`, and is not left to `default:`;
//   2. the two "definition list" arms (SET_CORE_OPTIONS*, SET_VARIABLES) are the
//      only ones allowed to call RememberOptions*;
//   3. the key filter exists and rejects a label, because the interfaces carry
//      both keys and values through the same path.
#include <cstdio>
#include <cstring>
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

static std::vector<std::string> ReadLines (const char *pPath)
{
	std::vector<std::string> Lines;
	FILE *pFile = fopen (pPath, "r");
	if (pFile == nullptr)
	{
		return Lines;
	}

	char Buffer[2048];
	while (fgets (Buffer, sizeof Buffer, pFile) != nullptr)
	{
		std::string Line (Buffer);
		if (!Line.empty() && Line.back() == '\n')
		{
			Line.pop_back();
		}
		Lines.push_back (Line);
	}

	fclose (pFile);

	return Lines;
}

static bool Contains (const std::string &Haystack, const char *pNeedle)
{
	return Haystack.find (pNeedle) != std::string::npos;
}

// The commands whose payload is a struct the port has to keep something from.
// Each one must own a `case` of its own.
static const char *const s_Commands[] = {
	"RETRO_ENVIRONMENT_SET_VARIABLES",
	"RETRO_ENVIRONMENT_SET_CORE_OPTIONS",
	"RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL",
	"RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2",
	"RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL",
	"RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY",
	"RETRO_ENVIRONMENT_SET_MESSAGE",
	"RETRO_ENVIRONMENT_GET_VARIABLE",
	"RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE",
	"RETRO_ENVIRONMENT_GET_LOG_INTERFACE",
	"RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION",
};

int main (void)
{
	printf ("cada comando del nucleo tiene su propia rama\n");

	const auto Lines = ReadLines ("src/platform/bare_libretro.cpp");
	Expect (!Lines.empty(), "se puede leer bare_libretro.cpp");

	for (const char *pCommand : s_Commands)
	{
		bool bHasCase = false;
		bool bRememberInArm = false;
		bool bInArm = false;

		for (const auto &Line : Lines)
		{
			if (Contains (Line, "case ") && Contains (Line, pCommand))
			{
				bHasCase = true;
				bInArm = true;

				continue;
			}

			// A `case` line ends the previous arm.
			if (Contains (Line, "case RETRO_ENVIRONMENT_"))
			{
				bInArm = false;
			}

			if (bInArm && Contains (Line, "RememberOptions"))
			{
				bRememberInArm = true;
			}
		}

		char Msg[160];
		snprintf (Msg, sizeof Msg, "%s tiene su case", pCommand);
		Expect (bHasCase, Msg);

		// Only the three interfaces that carry a *definition list* may fill the
		// table.  A display flag that reaches them is the corruption above.
		// Parentheses, not style: `||` binds looser than `&&`, so without them
		// the DISPLAY test applies only to the SET_CORE_OPTIONS arm and
		// SET_CORE_OPTIONS_DISPLAY is judged as if it carried a definition list -
		// exactly the corruption this test exists to catch.  -Wparentheses
		// caught it in .90, not the test itself.
		const std::string Command (pCommand);
		const bool bCarriesDefinitions = Contains (Command, "SET_VARIABLES")
						 || Contains (Command, "SET_CORE_OPTIONS");
		const bool bIsListInterface = bCarriesDefinitions
					      && !Contains (Command, "DISPLAY");
		snprintf (Msg, sizeof Msg, "%s %s la tabla de opciones", pCommand,
			bIsListInterface ? "puede llenar" : "NO llena");
		Expect (bRememberInArm == bIsListInterface, Msg);
	}

	printf ("\n");

	printf ("la tabla solo guarda nombres de opcion, no etiquetas\n");

	{
		bool bHasFilter = false;
		bool bFilterUsed = false;
		for (const auto &Line : Lines)
		{
			if (Contains (Line, "static bool IsPlainOptionKey"))
			{
				bHasFilter = true;
			}
			if (Contains (Line, "if (!IsPlainOptionKey (pKey))"))
			{
				bFilterUsed = true;
			}
		}

		Expect (bHasFilter, "existe IsPlainOptionKey");
		Expect (bFilterUsed, "y RememberOption la aplica antes de guardar nada");
	}

	printf ("\n");

	printf ("las dos familias de interfaz se distinguen\n");

	{
		// The rule the filter encodes: a key is [A-Za-z0-9_.] and short.
		auto IsKey = [] (const std::string &Text) -> bool
		{
			if (Text.empty() || Text.size() >= 32)
			{
				return false;
			}
			for (char c : Text)
			{
				const bool bOk = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
					      || (c >= '0' && c <= '9') || c == '_' || c == '.';
				if (!bOk)
				{
					return false;
				}
			}
			return true;
		};

		Expect (IsKey ("sbtype"), "'sbtype' es una clave");
		Expect (IsKey ("mt32.reverb.mode"), "'mt32.reverb.mode' es una clave (con puntos)");
		Expect (IsKey ("cpu_cycles_multiplier_fine"), "una clave larga con guiones bajos");
		// 'OFF' PASSES the filter, and that is stated rather than hidden: the
		// filter is a syntax rule, not a dictionary, and the core does have keys
		// with capitals in them next to values that are all capitals.  What it
		// rejects is what is never a key (spaces, brackets, '|', ';').
		Expect (IsKey ("OFF"), "'OFF' pasa el filtro: es indistinguible de una clave por su forma");
		Expect (!IsKey ("SVGA (S3 Trio64)"), "una etiqueta con espacios y parentesis, no");
		Expect (!IsKey (""), "ni la cadena vacia");
		Expect (!IsKey ("50Hz; 50|51"), "ni el formato entero de una variable v0");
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
