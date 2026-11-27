#!/bin/sh
#
# check-includes.sh - the one rule that .83 broke in a board build.
#
# What happened: kernel.h started including "platform/boot_config.h", which
# defines functions (Trim, BootConfigWarn, ParseIPv4, ReadBootConfig).  That
# header had only ever been included from kernel.cpp, so it worked by luck.
# Once kernel.h needed it - for the member that keeps boot.conf's settings -
# main.cpp and bare_net.cpp included it too, and the cross linker said
#
#     multiple definition of `Trim(char*)'
#     build/src/kernel.o: in function `Trim(char*)'  first defined here
#
# `make check-kernel` cannot see this: it compiles each file with -c, one at a
# time, and a duplicate definition only exists at link time.
#
# So the rule, checked by reading: every function *defined* in a header of ours
# is `static`, `inline`, `static inline` or `constexpr`.  Anything else is a
# definition in every translation unit that includes the file, and that is a
# board build waiting to fail.
#
# Third-party headers are out of scope (src/dosbox-stub/tsf.h is not ours and is
# included by exactly one file).
#
#   make check-includes          # part of make check-host
#
set -e
cd "$(dirname "$0")/../.."

FAIL=0

for h in $(find src -name '*.h' -not -name 'tsf.h'); do
	# A definition looks like "type name (args)" at the start of a line, with the
	# body opening on a following line.  Literal by design: this project's headers
	# are written one way, and a clever parser here would be a second thing to
	# get wrong.
	BAD=$(grep -nE '^[a-zA-Z_][a-zA-Z0-9_ \*]*[a-zA-Z0-9_] *\([^;]*\) *$' "$h" \
		| grep -vE '^[0-9]+:(static|inline|constexpr|static inline|friend|using|typedef) ' \
		|| true)

	if [ -n "$BAD" ]; then
		printf '  FALLA %s: definiciones sin static/inline\n' "$h"
		printf '%s\n' "$BAD" | head -3
		FAIL=1
	else
		printf '  ok    %-40s sin definiciones externas\n' "$h"
	fi
done

if [ $FAIL -eq 0 ]; then
	echo "  --- headers: todo lo definido es static/inline/constexpr"
else
	echo "  --- headers: HAY FALLOS (un fallo de enlace en la placa)"
fi

exit $FAIL
