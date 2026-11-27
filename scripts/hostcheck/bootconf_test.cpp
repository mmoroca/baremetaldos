//
// bootconf_test.cpp
//
// BM-DOS - the boot.conf parser, on the host, with the files people actually
// write.  Not a unit test framework: a table, so that adding a case is one line
// and reading the output tells you what happened.
//
// Two reasons this exists:
//
//   * `make check-platform` cannot compile kernel.cpp - it pulls in
//     circle_stdlib_app.h and the whole kernel - and kernel.cpp is where the
//     port's only user-editable file is parsed.  Untestable code that runs
//     before the screen exists is how a card becomes unbootable from a text
//     editor.  So the parser lives in src/platform/boot_config.h, which needs
//     nothing from Circle, and this file compiles that header directly.
//
//   * The first version of this parser ignored what it could not read.  A
//     misspelt key, an out-of-range mode and a file that is not there all
//     produced the same result: the default, silently.  This table is the
//     counterweight - every row says what the file contains and what the port
//     must end up doing with it.
//
// It writes its fixture files next to itself (under build/ in the Makefile
// target) because BOOT_CONFIG is a fixed path and the parser has no parameter
// for it: the same fixed path the real code uses, which is the point.
//
//   make check-bootconf
//
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>

#include "../../src/platform/boot_config.h"

struct TCase
{
	const char *pName;
	const char *pContents;		// nullptr = do not create the file at all
	unsigned    nWantWidth;
	unsigned    nWantHeight;
	bool        bWantHave;
	unsigned    nWantMaxMHz;
	const char *pWantMode;
	const char *pWantBootLog;		// .73: auto | quiet | off
	const char *pWantWarningPart;	// nullptr = no warning expected

	// Network keys (.83: IPX).  Kept as text so a row reads like the file:
	// "" means "not set", otherwise "a.b.c.d".  pWantNetOff is the net=off
	// switch, and it is checked separately because "no address" and "net off"
	// are different states that must not be confused.
	const char *pWantIP;
	const char *pWantNetMask;
	const char *pWantGateway;
	bool        bWantNetOff;

	// log_file (.85).  nullptr = this row does not say, and then the default is
	// what is expected: SD:/dosbox.log.  "off" = no file.  Anything else is the
	// path itself.  As text, like the network keys, so a row reads like the file.
	const char *pWantLogFile = nullptr;

	// governor y boot_timing (.85b).  nullptr = "not set", and then the default is
	// expected.  They are checked separately because they are not network settings
	// and not log settings: one decides whether the clock may move, the other
	// whether the boot says what it cost.
	const char *pWantGovernor = nullptr;
	const char *pWantBootTiming = nullptr;	// "on" | "off", nullptr = on
};

static const TCase Cases[] =
{
	// The file that ships with the port has to parse to the documented values.
	{ "el que se entrega",
	  "display = 1280x720     # 1920x1080 | 1280x720 | ...\n"
	  "cpu_max_mhz = 0        # techo del governor\n"
	  "mode = auto\n",
	  1280, 720, true, 0, "auto", "auto", nullptr, "", "", "", false },

	{ "resolucion menor y techo",
	  "display = 800x600\ncpu_max_mhz = 1500\n",
	  800, 600, true, 1500, "auto", "auto", nullptr, "", "", "", false },

	{ "sin espacios y con comentario",
	  "display=1024x768   # asi tambien\n",
	  1024, 768, true, 0, "auto", "auto", nullptr, "", "", "", false },

	{ "X mayuscula",
	  "display = 800X600\n",
	  800, 600, true, 0, "auto", "auto", nullptr, "", "", "", false },

	{ "CRLF de un editor de Windows",
	  "display = 640x480\r\n",
	  640, 480, true, 0, "auto", "auto", nullptr, "", "", "", false },

	// No file is not an error: defaults, and nothing to say about it.
	{ "fichero ausente", nullptr,
	  1280, 720, false, 0, "auto", "auto", nullptr, "", "", "", false },

	{ "solo comentarios y lineas vacias",
	  "# nada\n\n   \n",
	  1280, 720, false, 0, "auto", "auto", nullptr, "", "", "", false },

	// Everything below is a mistake, and every one of them has to be visible.
	{ "modo fuera de rango",
	  "display = 4000x2000\n",
	  1280, 720, false, 0, "auto", "auto", "4000x2000 out of range", "", "", "", false },

	{ "modo ilegible",
	  "display = grande\n",
	  1280, 720, false, 0, "auto", "auto", "as WxH", "", "", "", false },

	{ "clave mal escrita",
	  "resolucion = 800x600\n",
	  1280, 720, false, 0, "auto", "auto", "unknown key", "", "", "", false },

	{ "frecuencia absurda, pero el modo se respeta",
	  "cpu_max_mhz = 9999\ndisplay = 640x480\n",
	  640, 480, true, 0, "auto", "auto", "out of range", "", "", "", false },

	{ "mode que existe pero no se aplica",
	  "mode = performance\n",
	  1280, 720, false, 0, "performance", "auto", "not applied yet", "", "", "", false },

	{ "mode inventado",
	  "mode = turbo\n",
	  1280, 720, false, 0, "auto", "auto", "unknown mode", "", "", "", false },

	// vga_hz is no longer a key of this file (.65g removed it: it could not make
	// a slow machine faster, it only made the emulated machine slower, and it
	// carried a constant, a key and a panel star for that).  The promise that
	// remains is the one that made the parser safe in the first place: a card
	// with the old line in it still boots, and the log says why the line does
	// nothing instead of pretending it worked.
	{ "vga_hz = 60 ya no es una clave",
	  "vga_hz = 60\n",
	  1280, 720, false, 0, "auto", "auto", "unknown key", "", "", "", false },

	{ "una linea vieja no rompe lo demas",
	  "vga_hz = 60\ndisplay = 640x480\ncpu_max_mhz = 1500\n",
	  640, 480, true, 1500, "auto", "auto", "unknown key", "", "", "", false },


	// .73: boot_log.  "auto" is the default and the one a card being debugged
	// wants; "quiet" exists because the core's own config dump (forty lines of
	// "Variable dosbox::machine updated to ...") is what fills the screen at
	// boot, and it is worth nothing after the first time.
	{ "boot_log = quiet",
	  "boot_log = quiet\n",
	  1280, 720, false, 0, "auto", "quiet", nullptr, "", "", "", false },

	{ "boot_log = off con display",
	  "boot_log = off\ndisplay = 800x600\n",
	  800, 600, true, 0, "auto", "off", nullptr, "", "", "", false },

	{ "boot_log inventado",
	  "boot_log = silent\n",
	  1280, 720, false, 0, "auto", "auto", "unknown boot_log", "", "", "", false },

	// The first complaint wins: the buffer is one line, and the first mistake
	// is the one to fix.
	{ "dos errores: manda el primero",
	  "display = 99999x99999\nresolucion = 800x600\n",
	  1280, 720, false, 0, "auto", "auto", "out of range", "", "", "", false },

	// .83: las claves de red.  Se leen y se validan aquí desde el día que
	// existen; lo que todavía NO hacen es arrancar la red, y por eso la fila que
	// lleva ip= comprueba también que se avisa de lo que falta.
	{ "red: DHCP es el defecto",
	  "display = 1280x720\n",
	  1280, 720, true, 0, "auto", "auto", nullptr, "", "", "", false },

	{ "red: net = off",
	  "net = off\n",
	  1280, 720, false, 0, "auto", "auto", nullptr, "", "", "", true },

	{ "red: direccion fija completa",
	  "ip = 192.168.1.50\nnetmask = 255.255.255.0\ngateway = 192.168.1.1\n",
	  1280, 720, false, 0, "auto", "auto", nullptr,
	  "192.168.1.50", "255.255.255.0", "192.168.1.1", false },

	// Un valor que no es una dirección tiene que fallar en la línea, no
	// convertirse en 0.0.0.0 sin decir nada.
	{ "red: direccion con un campo de mas",
	  "ip = 192.168.1.50.7\n",
	  1280, 720, false, 0, "auto", "auto", "as an address", "", "", "", false },

	{ "red: direccion con 256",
	  "ip = 192.168.1.256\n",
	  1280, 720, false, 0, "auto", "auto", "as an address", "", "", "", false },

	{ "red: campo vacio",
	  "ip = 192.168..50\n",
	  1280, 720, false, 0, "auto", "auto", "as an address", "", "", "", false },

	{ "red: net que no existe",
	  "net = wifi\n",
	  1280, 720, false, 0, "auto", "auto", "unknown net", "", "", "", false },

	// .85b: el governor y el tiempo de arranque.
	{ "governor = fixed",
	  "governor = fixed\n",
	  1280, 720, false, 0, "auto", "auto", nullptr, "", "", "", false, nullptr,
	  "fixed" },

	{ "governor desconocido",
	  "governor = turbo\n",
	  1280, 720, false, 0, "auto", "auto", "unknown governor", "", "", "", false,
	  nullptr, "auto" },

	{ "boot_timing = off",
	  "boot_timing = off\n",
	  1280, 720, false, 0, "auto", "auto", nullptr, "", "", "", false, nullptr,
	  nullptr, "off" },

	// .85: el fichero del log.  Tres filas, porque son las tres respuestas que
	// el kernel distingue: una ruta, sin fichero, y una ruta que no cabe (que
	// se queda en el valor por defecto y avisa, en vez de truncar en silencio).
	{ "log_file propio",
	  "log_file = SD:/arranque.log\n",
	  1280, 720, false, 0, "auto", "auto", nullptr, "", "", "", false,
	  "SD:/arranque.log" },

	{ "log_file = off",
	  "log_file = off\n",
	  1280, 720, false, 0, "auto", "auto", nullptr, "", "", "", false,
	  "off" },

	{ "log_file: ruta demasiado larga",
	  "log_file = SD:/una/ruta/absurdamente/larga/que/no/cabe/en/sesenta/y/cuatro/bytes.log\n",
	  1280, 720, false, 0, "auto", "auto", "log_file path too long", "", "", "", false,
	  "SD:/dosbox.log" },

	// ip= y net=off a la vez: no es un error, y las dos cosas se recuerdan; el
	// que decide es quien arranca la red, no este parser.
	{ "red: ip fija y net = off juntos",
	  "net = off\nip = 10.0.0.2\n",
	  1280, 720, false, 0, "auto", "auto", nullptr,
	  "10.0.0.2", "", "", true },

	// .83: netmask o gateway sin ip no se usan, y el fichero lo dice en vez de
	// aceptarlos y no hacer nada con ellos.
	{ "red: netmask sin ip",
	  "netmask = 255.255.255.0\n",
	  1280, 720, false, 0, "auto", "auto", "need an ip",
	  "", "255.255.255.0", "", false },

	{ "red: gateway sin ip",
	  "gateway = 192.168.1.1\n",
	  1280, 720, false, 0, "auto", "auto", "need an ip",
	  "", "", "192.168.1.1", false },

	// Con ip, los dos callan: es el caso que ya funciona.
	{ "red: netmask con ip no avisa",
	  "ip = 10.0.0.2\nnetmask = 255.0.0.0\n",
	  1280, 720, false, 0, "auto", "auto", nullptr,
	  "10.0.0.2", "255.0.0.0", "", false },
};

static unsigned Errors = 0;

static void Check (bool bOk, const char *pName, const char *pWhat,
		   const char *pGot = nullptr, const char *pWant = nullptr)
{
	if (bOk)
	{
		printf ("  ok   %-38s %s\n", pName, pWhat);
		return;
	}

	Errors++;
	printf ("  FALLA %-38s %s", pName, pWhat);
	if (pGot != nullptr)
	{
		printf (" (leido \"%s\", esperado \"%s\")", pGot,
			pWant != nullptr ? pWant : "");
	}
	printf ("\n");
}

// "" in the table means "not set"; "a.b.c.d" means set to exactly that.
// "Set but wrong" has to be visible as such, so the two halves are compared
// independently: the switch first, then the four bytes.
static void CheckSameIPv4 (bool bHave, const unsigned char Address[4],
			   const char *pWant, const char *pName, const char *pKey)
{
	bool bWantHave = pWant != nullptr && *pWant != '\0';

	char Got[32] = "(not set)";
	if (bHave)
	{
		snprintf (Got, sizeof Got, "%u.%u.%u.%u",
			  Address[0], Address[1], Address[2], Address[3]);
	}

	Check (bHave == bWantHave && strcmp (Got, bWantHave ? pWant : "(not set)") == 0,
		pName, pKey, Got, bWantHave ? pWant : "(not set)");
}

// The file that ships on the card, parsed as itself.
//
// Not a copy of it in a string literal: a literal is a second source of truth
// that stops being updated the round after it is written, and then the test says
// the shipped file is fine while the shipped file is not.  This reads sd/boot.conf
// through the same BOOT_CONFIG path the parser uses.
//
// The path: `make check-bootconf` runs the binary from build/bootconf/, so the
// repository root is two levels up.  If it is not there the test says so and
// fails, rather than skipping - a test that quietly passes when it cannot look is
// the false green this project keeps paying for.
static bool ParseShippedFile (TBootConfig *pConfig)
{
	FILE *pIn = fopen ("../../sd/boot.conf", "r");
	if (pIn == nullptr)
	{
		printf ("  FALLO  no encuentro sd/boot.conf desde build/bootconf/\n");
		return false;
	}

	FILE *pOut = fopen (BOOT_CONFIG, "w");
	if (pOut == nullptr)
	{
		fclose (pIn);
		printf ("  FALLO  no puedo escribir %s\n", BOOT_CONFIG);
		return false;
	}

	char Buffer[512];
	size_t nRead;
	while ((nRead = fread (Buffer, 1, sizeof Buffer, pIn)) > 0)
	{
		fwrite (Buffer, 1, nRead, pOut);
	}

	fclose (pOut);
	fclose (pIn);

	ReadBootConfig (pConfig);

	return true;
}

int main (void)
{
	// The parser opens BOOT_CONFIG, which is the path the card uses.  Here that
	// is a relative path, so the working directory has to be the fixture
	// directory: the Makefile target does exactly that.
	remove (BOOT_CONFIG);

	printf ("boot.conf: %u casos\n", (unsigned) (sizeof Cases / sizeof Cases[0]));

	for (unsigned i = 0; i < sizeof Cases / sizeof Cases[0]; i++)
	{
		const TCase *pCase = &Cases[i];

		remove (BOOT_CONFIG);
		if (pCase->pContents != nullptr)
		{
			FILE *pFile = fopen (BOOT_CONFIG, "w");
			if (pFile == nullptr)
			{
				printf ("  FALLA %-38s no puedo escribir %s\n",
					pCase->pName, BOOT_CONFIG);
				Errors++;
				continue;
			}
			fputs (pCase->pContents, pFile);
			fclose (pFile);
		}

		TBootConfig Config;
		ReadBootConfig (&Config);

		char Buffer[64];
		snprintf (Buffer, sizeof Buffer, "%ux%u", Config.nWidth, Config.nHeight);
		Check (   Config.nWidth == pCase->nWantWidth
		       && Config.nHeight == pCase->nWantHeight,
			pCase->pName, "modo", Buffer, "");

		// .73: boot_log, and this one is checked rather than printed.  The first
		// version of this addition labelled the field and asserted nothing, which
		// a deliberate sabotage proved: replacing the assignment in the parser
		// with (void) 0 left the whole table green.  A test that names a value
		// without comparing it is a comment.
		Check (strcmp (Config.BootLog, pCase->pWantBootLog) == 0, pCase->pName,
			"boot_log", Config.BootLog, pCase->pWantBootLog);

		Check (Config.bHaveDisplay == pCase->bWantHave, pCase->pName,
			pCase->bWantHave ? "boot.conf manda" : "valores por defecto",
			Config.bHaveDisplay ? "si" : "no", pCase->bWantHave ? "si" : "no");

		Check (Config.nCPUMaxMHz == pCase->nWantMaxMHz, pCase->pName,
			"techo del governor");
		Check (strcmp (Config.Mode, pCase->pWantMode) == 0, pCase->pName,
			"mode", Config.Mode, pCase->pWantMode);

		// .83: la red.  Se comprueba byte a byte contra el texto que se espera,
		// no "hay algo": una dirección mal parseada da exactamente el mismo
		// aspecto que una bien parseada si sólo se mira que no esté vacía.
		Check (Config.bNetOff == pCase->bWantNetOff, pCase->pName,
			pCase->bWantNetOff ? "net = off" : "net encendida",
			Config.bNetOff ? "off" : "dhcp", pCase->bWantNetOff ? "off" : "dhcp");

		// .85: el fichero del log.  nullptr en la fila = "no dice nada", y
		// entonces lo que se espera es el valor por defecto; "off" = sin
		// fichero; cualquier otra cosa = la ruta tal cual.
		{
			const char *const pWant = pCase->pWantLogFile != nullptr
						  ? pCase->pWantLogFile : "SD:/dosbox.log";

			if (strcmp (pCase->pWantGovernor != nullptr
					   ? pCase->pWantGovernor : "auto", Config.Governor) != 0)
			{
				Check (false, pCase->pName, "governor", Config.Governor,
					pCase->pWantGovernor != nullptr ? pCase->pWantGovernor : "auto");
			}
			else
			{
				Check (true, pCase->pName, "governor", Config.Governor,
					pCase->pWantGovernor != nullptr ? pCase->pWantGovernor : "auto");
			}

			Check (Config.bBootTiming
			       == (pCase->pWantBootTiming == nullptr
				   || strcmp (pCase->pWantBootTiming, "on") == 0),
				pCase->pName, "boot_timing",
				Config.bBootTiming ? "on" : "off",
				pCase->pWantBootTiming != nullptr ? pCase->pWantBootTiming : "on");

			if (strcmp (pWant, "off") == 0)
			{
				Check (!Config.bHaveLogFile, pCase->pName, "sin fichero de log",
					Config.bHaveLogFile ? "si" : "no", "no");
			}
			else
			{
				Check (Config.bHaveLogFile && strcmp (Config.LogFile, pWant) == 0,
					pCase->pName, "log_file",
					Config.bHaveLogFile ? Config.LogFile : "(sin fichero)", pWant);
			}
		}

		CheckSameIPv4 (Config.bHaveIP, Config.IPAddress, pCase->pWantIP,
			pCase->pName, "ip");
		CheckSameIPv4 (Config.bHaveNetMask, Config.NetMask, pCase->pWantNetMask,
			pCase->pName, "netmask");
		CheckSameIPv4 (Config.bHaveGateway, Config.Gateway, pCase->pWantGateway,
			pCase->pName, "gateway");

		if (pCase->pWantWarningPart != nullptr)
		{
			Check (strstr (Config.Warning, pCase->pWantWarningPart) != nullptr,
				pCase->pName, "aviso", Config.Warning,
				pCase->pWantWarningPart);
		}
		else
		{
			Check (Config.Warning[0] == '\0', pCase->pName,
				"sin aviso", Config.Warning, "");
		}
	}

	remove (BOOT_CONFIG);

	// --- el fichero que se entrega -----------------------------------------
	//
	// It is parsed as itself, and every key it sets is checked.  The reason: the
	// README documents `log_file`, `net`, `display`... and the card contains a
	// file with comments next to them; the one thing nobody notices is a shipped
	// file that contradicts its own documentation, because both look right in
	// isolation.  This is the case that compares them.
	{
		printf ("\nfichero entregado (sd/boot.conf)\n");

		TBootConfig Config;
		if (ParseShippedFile (&Config))
		{
			Check (Config.bHaveDisplay && Config.nWidth == 1280 && Config.nHeight == 720,
				"entrega", "display = 1280x720",
				Config.bHaveDisplay ? "leido" : "por defecto", "leido");

			Check (strcmp (Config.BootLog, "auto") == 0, "entrega",
				"boot_log = auto", Config.BootLog, "auto");

			Check (Config.bHaveLogFile
			       && strcmp (Config.LogFile, "SD:/dosbox.log") == 0,
				"entrega", "log_file = SD:/dosbox.log",
				Config.bHaveLogFile ? Config.LogFile : "(sin fichero)",
				"SD:/dosbox.log");

			// net = dhcp is the default and the file does not set it; what
			// matters is that the shipped file does not accidentally turn the
			// network off or pin an address.
			Check (!Config.bNetOff && !Config.bHaveIP, "entrega",
				"net encendida y DHCP (sin ip = en el fichero)",
				Config.bNetOff ? "off" : (Config.bHaveIP ? "ip fija" : "dhcp"),
				"dhcp");

			Check (strcmp (Config.Governor, "auto") == 0, "entrega",
				"governor = auto", Config.Governor, "auto");
			Check (Config.bBootTiming, "entrega", "boot_timing = on",
				Config.bBootTiming ? "on" : "off", "on");

			Check (Config.Warning[0] == '\0', "entrega",
				"sin avisos: el fichero que se entrega se lee entero",
				Config.Warning, "");

			remove (BOOT_CONFIG);
		}
	}

	printf ("\n%s (%u fallos)\n", Errors == 0 ? "TODO BIEN" : "HAY FALLOS", Errors);

	return Errors == 0 ? 0 : 1;
}
