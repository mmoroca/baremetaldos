//
// SDL_net.h - the header DOSBox-core expects, pointing at this port's layer.
//
// `include/ipx.h:73` does `#include "SDL_net.h"` for four types (Uint8/Uint16/
// Uint32 and IPaddress) and `ipx.cpp`/`ipxserver.cpp` call twelve functions.
// There is no SDL on the board and no SDL_net anywhere in Circle, so this file
// is put on the include path *instead of* the real one and everything lives in
// src/platform/bare_sdlnet.h.
//
// It lives in src/dosbox-stub/ because that directory is already on DOSBox's
// include path in BOTH builds (DOSBOX_INCLUDES in the Makefile), so there is
// exactly one SDL_net.h in the project and no second copy to drift - which is
// how this port has been bitten before with libretro.h.
//
#ifndef BARE_SDL_NET_H
#define BARE_SDL_NET_H

#include "bare_sdlnet.h"

#endif
