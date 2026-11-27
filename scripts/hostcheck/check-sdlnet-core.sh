#!/bin/sh
#
# check-sdlnet-core.sh - the other half of the IPX check: do the REAL ipx.cpp and
# ipxserver.cpp of the pinned dosbox-core compile and link against our layer?
#
# The unit test (sdlnet_test.cpp) proves the layer behaves.  It cannot prove that
# the layer is the one the core needs.  This does: it compiles the two files with
# C_IPX=1 and the port's own defines and include list, and then links them against
# the layer with a stub main, so that every SDL_net symbol the core calls has to
# exist with the right signature.
#
# Without the DOSBox tree it says OMITIDO and exits 3: a check that cannot look is
# not a check that passed.
#
#   make check-sdlnet        # runs this after the unit test
#
set -e

DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$DIR/../.." && pwd)"
DOSBOX_DIR="${DOSBOX_DIR:-$ROOT/third_party/dosbox-core}"

if [ ! -f "$DOSBOX_DIR/src/hardware/ipx.cpp" ]; then
	echo "  OMITIDO  ipx.cpp del nucleo: no esta $DOSBOX_DIR (make fetch)"
	exit 3
fi

CXX="${HOST_CXX:-g++}"
OUT="$(mktemp -d -t bmdos-sdlnet-XXXXXX)"
trap 'rm -rf "$OUT"' EXIT

# The include list and the defines are the port's own, copied from the Makefile's
# DOSBOX_INCLUDES / DOSBOX_DEFINES by reading them, not by re-inventing them: if
# the real build gains a path, this check has to gain it too, and the way to see
# that is for both to be written the same way.  `make print-host-includes` and
# `make print-dosbox-defines` are the two that keep them in step.
# print-host-includes writes the list on one line with escaped spaces (it exists
# for scripts that have to split it without splitting a path); here the paths have
# no spaces and the list has to become arguments, so they are put back.
INCLUDES="$(cd "$ROOT" && make -s DOSBOX_DIR="$DOSBOX_DIR" print-host-includes | sed 's/\\ / /g')"
DEFINES="$(cd "$ROOT" && make -s DOSBOX_DIR="$DOSBOX_DIR" print-dosbox-defines 2>/dev/null || true)"

# C_IPX=1 is the point of the whole exercise: the port's defines carry C_IPX=0.
DEFINES="$(echo "$DEFINES" | sed 's/-DC_IPX=0/-DC_IPX=1/g')"

# shellcheck disable=SC2086
"$CXX" -std=gnu++17 -O0 -w -c -o "$OUT/ipx.o" \
	$INCLUDES $DEFINES \
	-I"$DIR" -I"$ROOT/src/platform" -I"$ROOT/src/dosbox-stub" \
	"$DOSBOX_DIR/src/hardware/ipx.cpp"

# shellcheck disable=SC2086
"$CXX" -std=gnu++17 -O0 -w -c -o "$OUT/ipxserver.o" \
	$INCLUDES $DEFINES \
	-I"$DIR" -I"$ROOT/src/platform" -I"$ROOT/src/dosbox-stub" \
	"$DOSBOX_DIR/src/hardware/ipxserver.cpp"

echo "  ok    ipx.cpp + ipxserver.cpp compilan con C_IPX=1 contra la capa"

# Linking is the real question: which SDL_net symbols does the core actually
# reference?  `nm -u` answers it exactly, without a stub for every DOSBox symbol
# (which would be several hundred and would hide the one that matters).
#
# shellcheck disable=SC2086
nm -u "$OUT/ipx.o" "$OUT/ipxserver.o" \
	| awk '{print $2}' | grep '^SDLNet_' | sort -u > "$OUT/wanted"

if [ ! -s "$OUT/wanted" ]; then
	echo "  FALLA el nucleo no referencia ninguna funcion de SDL_net: C_IPX no llego a compilarse"
	exit 1
fi

# Everything the core wants, the layer must define.
nm -g --defined-only "$ROOT/build/sdlnet_test" 2>/dev/null > "$OUT/have_raw" || true
: > "$OUT/missing"
while read -r sym; do
	grep -q " $sym\$" "$OUT/have_raw" || echo "$sym" >> "$OUT/missing"
done < "$OUT/wanted"

if [ -s "$OUT/missing" ]; then
	echo "  FALLA la capa no define: $(tr '\n' ' ' < "$OUT/missing")"
	exit 1
fi

echo "  ok    la capa define las $(wc -l < "$OUT/wanted") funciones que el nucleo llama: $(tr '\n' ' ' < "$OUT/wanted")"

# ---------------------------------------------------------------------------
# And the list of what the core calls, on the host, from its own source (.85b)
# ---------------------------------------------------------------------------
#
# The counts in the README and in bare_sdlnet.h ("11 functions, 58 call sites, no
# select()") were produced by hand, with grep and awk, in one session - and a number
# written down by hand is a number that is right once.  Here it is a check.
#
# Two mistakes are already baked into that history and both are reproduced here, on
# purpose:
#
#   * `//` is not the only comment style.  ipxserver.cpp keeps its whole TCP
#     socket-set path inside a /* ... */ block, and a strip that only removes `//`
#     reports SDLNet_TCP_Close and SDLNet_TCP_DelSocket as live calls.  They are
#     not, and the first version of this check said they were.
#   * SDLNet_SocketSet is a *type*, declared in both files, not a call: the layer
#     has to provide the struct (see bare_sdlnet.h) and nothing else.
#
# So: strip both comment styles, then look only for `SDLNet_X (`, i.e. calls.
strip_comments()
{
	awk '
		{ line = $0
		  while (1) {
		    if (inblock) { p = index (line, "*/")
		                   if (p == 0) { line = ""; break }
		                   line = substr (line, p + 2); inblock = 0; continue }
		    q = index (line, "/*"); c = index (line, "//")
		    if (q > 0 && (c == 0 || q < c)) { b = index (substr (line, q + 2), "*/")
		                                      if (b == 0) { line = substr (line, 1, q - 1); inblock = 1; break }
		                                      line = substr (line, 1, q - 1) substr (line, q + 2 + b + 1); continue }
		    if (c > 0) { line = substr (line, 1, c - 1) }
		    break
		  }
		  print line
		}' "$1"
}

{
	strip_comments "$DOSBOX_DIR/src/hardware/ipx.cpp"
	strip_comments "$DOSBOX_DIR/src/hardware/ipxserver.cpp"
} | grep -oE 'SDLNet_[A-Za-z0-9_]+[[:space:]]*\(' | sed -e 's/[[:space:]]*($//' -e 's/($//' \
  | sort -u > "$OUT/live_calls"

: > "$OUT/unexpected"
while read -r sym; do
	case "$sym" in
		SDLNet_Init|SDLNet_Quit|SDLNet_GetError|SDLNet_ResolveHost|\
		SDLNet_UDP_Open|SDLNet_UDP_Bind|SDLNet_UDP_Unbind|SDLNet_UDP_Send|\
		SDLNet_UDP_Recv|SDLNet_UDP_Close|\
		SDLNet_Read16|SDLNet_Read32|SDLNet_Write16|SDLNet_Write32)
			;;
		*)
			echo "$sym" >> "$OUT/unexpected"
			;;
	esac
done < "$OUT/live_calls"

if [ -s "$OUT/unexpected" ]; then
	echo "  FALLA el nucleo llama a funciones que la capa no cubre: $(tr '\n' ' ' < "$OUT/unexpected")"
	echo "        (la lista de arriba es la que bare_sdlnet.cpp implementa y prueba)"
	exit 1
fi

# And the claim that select() is not used, as an assertion rather than a sentence.
if grep -qE 'SDLNet_Select' "$OUT/live_calls"; then
	echo "  FALLA el nucleo llama a SDLNet_Select"
	exit 1
fi

echo "  ok    el nucleo solo llama a lo que la capa cubre ($(wc -l < "$OUT/live_calls") nombres, sin select ni TCP)"
