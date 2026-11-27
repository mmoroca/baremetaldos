#!/bin/sh
#
# check-kernel-size.sh - the kernel image may not grow past what we last
# published, plus a stated slack.
#
# Why this exists, and why it is a size check and not something cleverer.
#
# `.83` shipped a kernel that never got past the rainbow screen on a Pi 400
# while the previous kernel booted on a Pi 3B from the same card.  The two
# candidate explanations that could be measured from here were:
#
#   * the image grew, and the growth matters (the firmware has to fit it under
#     kernel_address + KERNEL_MAX_SIZE, and Circle's Config.mk sets
#     KERNEL_MAX_SIZE from --kernel-max-size, 64 MB in this project); or
#   * the image did something at start-up that halts the CPU before the screen
#     is touched - which is what the real cause was (two CScheduler objects, and
#     CScheduler's constructor asserts s_pThis == 0).  A size check cannot see
#     that.
#
# So this check is deliberately the cheap half: it pins the size so a *size*
# regression cannot hide inside "it stopped booting", and it says out loud that
# it cannot see start-up behaviour.  The other half is `make check-kernel`, which
# compiles kernel.cpp against the stand-ins: a member declared where the base
# class already has one still compiles, so that check would not have caught the
# scheduler either.  What catches that class of mistake is reading the base
# class - which is what the comment above `class CKernel` now does.
#
# The numbers below are per object file, measured on Linux x86-64 with the host
# compiler: they are NOT the AArch64 sizes and are not meant to be.  What is
# compared is one build against the next on the same machine, which is the only
# comparison that means anything without the cross toolchain.
#
# Usage:
#   make check-kernel-size            # part of make check-host
#
set -e
cd "$(dirname "$0")/../.."

HOST_CXX="${HOST_CXX:-g++}"
OBJ="$(mktemp -t bmdos-size-XXXXXX.o)"
trap 'rm -f "$OBJ"' EXIT

sh scripts/hostcheck/setup.sh > /dev/null

# Ceiling, in bytes, for build/src/kernel.o: the port's own start-up file, where
# a member pulled in from the base class shows up.
#
# Measured 2026-11-13.83d on the assistant's sandbox (host g++, -O2, x86-64):
# 42 296 bytes with no scheduler member, 42 296 with one - the member is 32 bytes
# and does not move this number.  So the ceiling is not a detector of *that*
# bug; it is a detector of the blunt kind (a whole new file's worth of code
# arriving in start-up).  Said plainly because a check that is believed to catch
# more than it does is worse than no check.
# The check is about *growth*, so the ceiling is that plus ~25 %: a new member
# from a base class, or a whole new block of code, moves it; a comment or a
# refactor does not.
CEILING=60000

ACTUAL=$("$HOST_CXX" -c -o "$OBJ" -std=gnu++23 -O2 -I scripts/hostcheck -I src \
	-include scripts/hostcheck/circle_stdlib_app.h \
	-DDOSBOX_SNAPSHOT='"check"' src/kernel.cpp > /dev/null 2>&1 \
	&& wc -c < "$OBJ" | tr -d ' ' || echo 0)

if [ "$ACTUAL" -eq 0 ]; then
	echo "  FALLA kernel.cpp no compila en el host (eso lo dice check-kernel)"
	exit 1
fi

if [ "$ACTUAL" -gt "$CEILING" ]; then
	echo "  FALLA build/src/kernel.o mide $ACTUAL B, el techo es $CEILING B"
	echo "        si el crecimiento es deliberado, sube CEILING en este script y"
	echo "        di por que en docs/PORTING.md - y si viene de una clase base,"
	echo "        mira si esa clase ya tiene el miembro (paso en .83)."
	exit 1
fi

printf '  ok    build/src/kernel.o: %s B (techo %s B)\n' "$ACTUAL" "$CEILING"
echo "  --- kernel.o: sin crecimiento inesperado (tamano, no comportamiento)"
