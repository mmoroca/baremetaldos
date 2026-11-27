#!/bin/sh
#
# check-hostdeps.sh - the rule that was still missing: touching a shared header
# has to rebuild what includes it.
#
# How this was found: .85b wanted to change BARE_NET_WAIT_MS in
# src/platform/bare_net.h and nothing rebuilt.  The cross build passes -MMD -MP
# (Makefile:919/933/952) and includes the resulting $(OBJS:.o=.d), so a header
# that a *port* source includes IS tracked - but the host checks under
# scripts/hostcheck/ are compiled by their own $(HOST_CXX) lines with no -MMD at
# all, and the host checks are where most of the diagnosis happens.
#
# What this checks, by reading the Makefile:
#
#   1. the -MMD rule is still there for the cross build (the thing that makes
#      "touch a header, rebuild the objects" true today);
#   2. every .sh under scripts/hostcheck/ that the Makefile invokes is invoked
#      through an interpreter (`@sh script`, i.e. no execute bit needed) or is
#      executable.  A rule that says `@scripts/hostcheck/x.sh` with the bit
#      missing fails at the shell with "Permission denied" and, depending on
#      where it sits in check-host, may take a while to notice.
#
# What it deliberately does NOT check: that a given host test re-reads the
# headers it depends on.  Those are one-file programs compiled and run in one
# command, so they always do - the failure mode is not "stale dependency" but
# "the test compiles a copy of the rule instead of the rule", which each of
# those tests says in its own header comment.

set -u

fail=0
bad=0

say() { [ "$bad" -eq 0 ] && echo "  ok   $1" || { echo "  FALLO $1"; fail=1; }; }

root=$(cd "$(dirname "$0")/../.." && pwd)
mk="$root/Makefile"

dashd=$(grep -c -- '-MMD -MP' "$mk")
if [ "$dashd" -ge 3 ]; then bad=0; else bad=1; fi
say "el build cruzado guarda dependencias (-MMD -MP en las tres reglas: $dashd)"

if grep -q -- '-include $(OBJS:.o=.d)' "$mk"; then bad=0; else bad=1; fi
say "y las incluye, que es lo que las hace valer"

if grep -q -- '-include $(OBJS:.o=.d)' "$mk" && ! grep -q '^ifneq ($(OBJS),)' "$mk"; then bad=1; else bad=0; fi
say "la inclusion esta guardada (una meta administrativa deja OBJS vacio)"

nscripts=0
for f in "$root"/scripts/hostcheck/*.sh; do
	name=$(basename "$f")
	nscripts=$((nscripts + 1))

	# The two ways the Makefile can call it.  Both are legitimate; what is not
	# is a bare path with the bit missing.
	# "sh scripts/hostcheck/x.sh" anywhere on a rule line, with or without a
	# prefix of environment assignments or a leading @.
	if grep -q "sh scripts/hostcheck/$name" "$mk" || [ -x "$f" ]; then
		continue
	fi

	echo "  FALLO $name: ni la llama el Makefile ni tiene permiso de ejecucion"
	fail=1
done
if [ "$fail" -eq 0 ]; then
	echo "  ok   los $nscripts scripts de host se pueden llamar"
fi

echo
if [ "$fail" -ne 0 ]; then
	echo "HAY FALLOS"
	exit 1
fi
echo "0 fallos"
exit 0
