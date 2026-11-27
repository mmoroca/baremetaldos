#!/bin/sh
#
# check-logpaint.sh - one line, one paint.
#
# The rule .85 introduced, and it is a text check because it is a rule about who
# does what, not a computation:
#
#   log_file = off   CLogger's target is Circle's.  CKernel::Report() paints its
#                    own lines (BareVideoStatusPrint) and BareLog() paints the
#                    core's.  That is .84, unchanged.
#
#   log_file = open  CLogger's target is the port's own device (bare_time.cpp,
#                    CBareLogTarget), which paints EVERY line - Circle's, the
#                    core's and Report()'s - and hands it to the file.  So both
#                    Report() and BareLog() must stop painting, or the same
#                    sentence appears twice: once through the target and once
#                    through the old path.
#
# Both halves are one `if (BareLogOwnsPainting ()) return;` before the painting
# call in each of the two functions.  Without this check that guard is exactly the
# kind of line that gets removed by somebody tidying up two rounds later, and the
# symptom - duplicated boot lines - looks like a logging bug, not a caller bug.
#
# What it cannot see: whether the target really paints (that is bare_time.cpp and
# `make check-logtee`), or whether the file gets the line.  It checks that the two
# callers agree about who paints.
#
#   make check-logpaint            # part of make check-host
#
set -e
cd "$(dirname "$0")/../.."

FAIL=0

# Source lines only: no comments, no trailing comments (the project's style is
# `//`, and a mention of the guard inside a comment has been counted as code once
# already - see check-init-order.sh).
strip()
{
	sed -e 's://.*::' "$1"
}

count_in()   # count_in FILE PATTERN
{
	strip "$1" | grep -cE "$2" || true
}

# 1. BareLog() paints the core's lines only when the target does not.
if [ "$(count_in src/platform/bare_time.cpp 'BareLogOwnsPainting')" -ge 1 ]; then
	echo "  ok    BareLog() pregunta si el target pinta antes de pintar"
else
	echo "  FALLA BareLog() pinta aunque el target del logger ya pinte"
	echo "        con log_file abierto, cada linea del core saldria dos veces"
	FAIL=1
fi

# 2. Report() paints the port's own lines under the same condition.
if [ "$(count_in src/kernel.cpp 'BareLogOwnsPainting')" -ge 1 ]; then
	echo "  ok    CKernel::Report() pregunta lo mismo"
else
	echo "  FALLA CKernel::Report() pinta sin preguntar al target"
	echo "        con log_file abierto, cada linea del puerto saldria dos veces"
	FAIL=1
fi

# 3. Both guards must come BEFORE the painting call, or they guard nothing.
#    `grep -n` and not `grep -q`: the line numbers are the check.
check_order()   # check_order FILE GUARD FUNCTION_MARKER PAINT_CALL
{
	guard=$(strip "$1" | grep -nE "$2" | head -1 | cut -d: -f1 || true)
	paint=$(strip "$1" | grep -nE "$4" | head -1 | cut -d: -f1 || true)

	if [ -z "$guard" ] || [ -z "$paint" ]; then
		return 0	# covered by cases 1 and 2
	fi

	if [ "$guard" -lt "$paint" ]; then
		echo "  ok    $3: la guarda va antes de pintar"
	else
		printf '  FALLA %s: la guarda esta en la linea %s y el pintado en la %s\n' \
			"$3" "$guard" "$paint"
		FAIL=1
	fi
}

check_order src/platform/bare_time.cpp 'BareLogOwnsPainting' 'BareLog()' \
	'BareVideoStatusPrint'
check_order src/kernel.cpp 'BareLogOwnsPainting' 'CKernel::Report()' \
	'BareVideoStatusPrint'

# 4. And the file is opened before the display exists: the first lines of a boot
#    are the ones that explain a boot that failed to reach the display.
order_kernel=$(strip src/kernel.cpp | grep -nE 'BareLogOpen' | head -1 | cut -d: -f1 || true)
order_video=$(strip src/kernel.cpp | grep -nE 'BareVideoInit' | head -1 | cut -d: -f1 || true)
if [ -n "$order_kernel" ] && [ -n "$order_video" ] && [ "$order_kernel" -lt "$order_video" ]; then
	echo "  ok    el fichero del log se abre antes de que exista la pantalla"
elif [ -z "$order_kernel" ]; then
	echo "  FALLA kernel.cpp no abre el fichero del log (BareLogOpen)"
	FAIL=1
else
	echo "  FALLA BareLogOpen() va despues de BareVideoInit(): se perderia el arranque"
	FAIL=1
fi

[ $FAIL -eq 0 ] && echo "  --- un log, un pintor" || echo "  --- un log, un pintor: HAY FALLOS"

exit $FAIL
