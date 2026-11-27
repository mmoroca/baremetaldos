#!/bin/sh
#
# check-init-order.sh - the rule the Pi 400 taught twice, in two days.
#
# The port inherits from circle-stdlib's CStdlibAppNetwork, and that class has TWO
# methods that both bring the network up:
#
#   Initialize()                  -> stdio + InitializeNoWaitForActivate()
#                                    + unbounded wait + CGlueNetworkInit
#   InitializeNoWaitForActivate() -> stdio + mWLAN + mNet.Initialize (false)
#                                    + mWPASupplicant
#
# Both bugs of round .83 came from not knowing that:
#
#   (A) calling InitializeNoWaitForActivate() in kernel.cpp started the network
#       before boot.conf had been read, so `ip =` in the file could never be
#       applied;
#   (B) after moving the addresses in front of it, the network was started twice:
#       `CBcm54213Device::Initialize()` (the Pi 4's Ethernet) asserts that no
#       interrupt is connected, so the second pass halted the board in red
#       ("bcm54213.cpp:670: assertion failed: !m_bInterruptConnected"). The boot
#       log shows it without guessing: "genet: MAC address is ..." printed twice.
#
# What is checked here, by reading src/kernel.cpp:
#
#   1. it calls `CStdlibAppStdio::Initialize()` - the class with screen, USB,
#      FatFs and newlib and no network, which is the only entry point that leaves
#      the network for later;
#   2. it does NOT call `InitializeNoWaitForActivate()`;
#   3. it calls `mNet.Initialize()` exactly once, and **not inside a loop**: a
#      second pass halts a Pi 4 on the assert above.  .83 allowed one retry on the
#      other device, guarded by `!bNetUp`, on the theory that a failure means the
#      stack never got that far.  .84 removed it: a failed Initialize() has
#      already re-entered CNetDeviceLayer, and whether it stopped before or after
#      connecting the interrupt is not something the caller can know.  One device,
#      one attempt - and this script now fails if a retry loop comes back;
#
# Comments do not count: lines whose first non-blank characters are `//` are
# filtered out, which is enough for this file's style.
#
# What this cannot see: whether the *order* inside the function is right (that the
# addresses are set before mNet.Initialize, and boot.conf read before both). It is
# a guard against the two named regressions, not a proof.
#
#   make check-init-order          # part of make check-host
#
set -e
cd "$(dirname "$0")/../.."

# Source lines only: no comments, no blank lines.
#
# Trailing `// ...` comments are stripped as well as comment-only lines, and that
# is not tidiness: the first version of this script counted a mention of
# `mNet.Initialize()` inside a trailing comment as a call, and reported a failure
# in code that was correct.  `/* ... */` blocks are not handled - this project uses
# `//` - and that limit is written here rather than discovered later.
CODE=$(mktemp -t bmdos-init-XXXXXX)
trap 'rm -f "$CODE"' EXIT
sed -e 's://.*::' src/kernel.cpp | grep -v '^[[:space:]]*$' > "$CODE"

FAIL=0

if grep -q 'CStdlibAppStdio::Initialize' "$CODE"; then
	echo "  ok    kernel.cpp arranca con CStdlibAppStdio::Initialize()"
else
	echo "  FALLA kernel.cpp no llama a CStdlibAppStdio::Initialize()"
	echo "        sin eso no hay pantalla, USB, FatFs ni newlib antes de la red"
	FAIL=1
fi

if grep -q 'InitializeNoWaitForActivate' "$CODE"; then
	echo "  FALLA kernel.cpp llama a InitializeNoWaitForActivate()"
	echo "        esa es la version de la clase base que arranca la red (fallo (A) de .83)"
	grep -n 'InitializeNoWaitForActivate' "$CODE"
	FAIL=1
else
	echo "  ok    kernel.cpp no usa InitializeNoWaitForActivate() (que arranca la red)"
fi

N=$(grep -cE 'mNet\.Initialize *\(' "$CODE" || true)

# No retry loop, and the way this is enforced is by asking whether the one call
# sits inside a for/while at all: .84 deleted the `for (... nTry ...)` that used to
# be here, because a second attempt is not safe (see the header of this script).
if grep -qE 'for *\(.*nTry|while *\(.*nTry' "$CODE"; then
	echo "  FALLA hay un bucle de reintento de la red en kernel.cpp"
	echo "        un segundo mNet.Initialize() aborta en CBcm54213Device"
	echo "        ('assertion failed: !m_bInterruptConnected', lib/bcm54213.cpp:670)"
	grep -nE 'nTry' "$CODE" || true
	FAIL=1
else
	echo "  ok    sin bucle de reintento: un dispositivo, un intento"
fi

if [ "$N" -eq 1 ]; then
	echo "  ok    mNet.Initialize() una sola vez"
else
	printf '  FALLA mNet.Initialize() aparece %s veces (tiene que ser exactamente 1)\n' "$N"
	grep -nE 'mNet\.Initialize *\(' "$CODE" || true
	echo "        CBcm54213Device::Initialize() aborta si se llama dos veces"
	echo "        ('assertion failed: !m_bInterruptConnected', lib/bcm54213.cpp)"
	FAIL=1
fi

# .89b: el proveedor de "conectado" de la WLAN NO se registra desde aqui.
#
# .89 escribio `mWLAN.RegisterConnectedProvider(&CWPASupplicant::IsConnected)` sin
# abrir hostap.  No compila: en hostap @966cab4a (`wpa_supplicant/wpasupplicant.h`)
# `CWPASupplicant::IsConnected()` es **private**, y el registro ya lo hace
# `CWPASupplicant::Initialize()` (`wpasupplicant.cpp:47`).  El stand-in de
# `check-kernel` no lo habria visto nunca, porque solo declara lo que el puerto
# llama: por eso esto se comprueba sobre el codigo fuente y no sobre el compilador.
if grep -q 'RegisterConnectedProvider' "$CODE"; then
	echo "  FALLA kernel.cpp llama a RegisterConnectedProvider()"
	echo "        no hace falta (lo hace CWPASupplicant::Initialize) y el metodo"
	echo "        que .89 le pasaba es private en hostap @966cab4a"
	grep -n 'RegisterConnectedProvider' "$CODE"
	FAIL=1
else
	echo "  ok    kernel.cpp no registra el proveedor a mano (lo hace CWPASupplicant)"
fi

[ $FAIL -eq 0 ] && echo "  --- orden de arranque: como se aprendio en la placa" \
	        || echo "  --- orden de arranque: HAY FALLOS"

exit $FAIL
