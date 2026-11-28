//
// bare_sdlnet.h
//
// BM-DOS - minimal SDL_net implementation over Circle's CSocket for DOSBox IPX.
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Contract verified against third_party/dosbox-core @ 7bcf083e:
//
//   src/hardware/ipx.cpp + src/hardware/ipxserver.cpp call exactly eleven
//   SDL_net functions:
//     SDLNet_Init, SDLNet_GetError, SDLNet_ResolveHost,
//     SDLNet_UDP_Open, SDLNet_UDP_Bind, SDLNet_UDP_Send,
//     SDLNet_UDP_Recv, SDLNet_UDP_Close,
//     SDLNet_Write16, SDLNet_Write32, SDLNet_Read16.
//
// Byte order (critical for interoperability with desktop DOSBox):
//
//   Both IPaddress.host AND IPaddress.port are stored in NETWORK byte order
//   (big-endian), matching real SDL_net:
//     * DOSBox reads host with CONVIP(host) = host&0xff, (host>>8)&0xff, ...
//       (include/ipxserver.h) -> bytes[0] | bytes[1]<<8 | bytes[2]<<16 | bytes[3]<<24.
//     * DOSBox reads port with SDLNet_Read16(&addr.port) (ipx.cpp:1025, 1048)
//       and packs host+port verbatim into the 6-byte IPX node address
//       (ipxserver.cpp:134, ipx.cpp:72-80).
//   Circle's CSocket::SendTo() / ReceiveFrom() take and return ports in HOST
//   byte order (udpconnection.cpp:275, 468, 525), so bare_sdlnet.cpp swaps the
//   16-bit port at the Circle boundary.
//
#ifndef BM_DOS_BARE_SDLNET_H
#define BM_DOS_BARE_SDLNET_H

#include <circle/types.h>

class CNetSubSystem;

// SDL_net integer types expected by dosbox-core/include/ipx.h.
typedef u8  Uint8;
typedef u16 Uint16;
typedef u32 Uint32;

/// Network address in SDL_net layout: host and port are BOTH in network byte order.
struct IPaddress
{
	Uint32 host;
	Uint16 port;
};

/// Single UDP datagram passed to SDLNet_UDP_Send / SDLNet_UDP_Recv.
struct UDPpacket
{
	int       channel;
	Uint8    *data;
	int       len;
	int       maxlen;
	int       status;
	IPaddress address;
};

/// Complete placeholder type for ipx.cpp / ipxserver.cpp globals that are
/// declared but never used in live code (no select() / socket-set calls).
struct SDLNet_SocketSet
{
	unsigned nUnused;
};

/// Opaque UDP socket handle.
typedef struct SDLNet_UDP_Socket *UDPsocket;

// ---------------------------------------------------------------------------
// Port-side wiring (called from CKernel::Initialize)
// ---------------------------------------------------------------------------

/// \brief Attach the active CNetSubSystem (or nullptr when net = off).
///        Avoids calling CNetSubSystem::Get(), which asserts when no network
///        subsystem was constructed.
void BareSDLNetAttach (CNetSubSystem *pNet);

/// \brief Explicitly publish the local IPv4 address (four bytes in textual order),
///        or nullptr to clear.  When attached to a running CNetSubSystem,
///        SDLNet_ResolveHost() also refreshes this live if DHCP completes later.
void BareSDLNetSetLocalAddress (const u8 *pAddress);

// ---------------------------------------------------------------------------
// SDL_net API surface used by dosbox-core
// ---------------------------------------------------------------------------

int         SDLNet_Init (void);
const char *SDLNet_GetError (void);
int         SDLNet_ResolveHost (IPaddress *address, const char *host, Uint16 port);

UDPsocket   SDLNet_UDP_Open (Uint16 port);
int         SDLNet_UDP_Bind (UDPsocket sock, int channel, const IPaddress *address);
int         SDLNet_UDP_Send (UDPsocket sock, int channel, UDPpacket *packet);
int         SDLNet_UDP_Recv (UDPsocket sock, UDPpacket *packet);
void        SDLNet_UDP_Close (UDPsocket sock);

void        SDLNet_Write16 (Uint16 value, void *areap);
void        SDLNet_Write32 (Uint32 value, void *areap);
Uint16      SDLNet_Read16 (const void *areap);

#endif
