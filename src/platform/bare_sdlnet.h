//
// bare_sdlnet.h
//
// BM-DOS - the twelve SDL_net calls that DOSBox-core's IPX tunnel makes, on top
// of Circle's CSocket.  Nothing else of SDL_net is here, on purpose: this is the
// smallest surface that lets src/hardware/ipx.cpp and ipxserver.cpp compile and
// work, not a port of the library.
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// ---------------------------------------------------------------------------
// Why a layer at all, and why it is this small
// ---------------------------------------------------------------------------
//
// DOSBox-core's IPX does not talk to hardware.  It talks to SDL_net:
//
//     SDLNet_ResolveHost  SDLNet_UDP_Open   SDLNet_UDP_Bind  SDLNet_UDP_Send
//     SDLNet_UDP_Recv     SDLNet_UDP_Close  SDLNet_Init      SDLNet_GetError
//     SDLNet_Write16      SDLNet_Write32    SDLNet_Read16
//
// Counted on the live code of the pinned revision (7bcf083e, comments stripped):
// 58 call sites over those twelve names.  There is no select(), no live TCP, and
// the socket-set calls sit inside commented-out code.  So that is the whole
// contract, and the other thirty-odd functions of SDL_net are not needed at all.
//
// ---------------------------------------------------------------------------
// The three things that are NOT a one-to-one translation
// ---------------------------------------------------------------------------
//
// 1. Where the name comes from.  `ipx.cpp` connects with SDLNet_ResolveHost and a
//    host name.  Two names need an answer without a DNS server on the network:
//
//        NULL        -> "my own address"  (ipxserver.cpp:217, IPX_StartServer)
//        "localhost" -> "my own address"  (ipx.cpp, ConnectToServer right after
//                                          the server starts)
//
//    Circle has no /etc/hosts and a bare-metal network has no reason to answer
//    for "localhost".  Both are answered here with the address the stack is
//    actually using, which is exactly what the two call sites mean.
//
// 2. Byte order of IPaddress.host.  This is the trap, and it is silent.
//
//        SDL_net (sdl_net.h):    Uint32 host = *the IPv4 address as one 32-bit
//                                number in NETWORK byte order*, because it is
//                                stored straight from sin_addr.s_addr
//                                (SDLnet.c:186, SDLnetUDP.c:182/472).
//        DOSBox reads it as:     host & 0xff, (host >> 8) & 0xff, ...
//                                (include/ipxserver.h: CONVIP)
//
//    On a little-endian machine that is the same thing as long as nothing swaps
//    in between: byte 0 of the address is the low byte of the word.  Circle's
//    CIPAddress::Get() hands out the address in textual order (192.168.1.50 ->
//    192, 168, 1, 50), so the 32-bit word built from bytes[0] | bytes[1] << 8 | ...
//    has the same bit layout the core expects.  That is asserted by
//    `make check-sdlnet` with a known address rather than trusted here.
//
//    The same rule applies to the MAC: the core derives the emulated IPX node
//    from the IP it registered with (ipx.cpp:760-800, RFC 1234 style) and reads
//    localIpxAddr.netnode byte by byte, so a swapped host word would produce a
//    node id that is reversed - which only shows as "the other machine cannot
//    see me", two rounds later.
//
// 3. Nothing may block.  The emulator advances by frames; a blocking receive is a
//    frozen picture and this port already has a name for that (the STALL
//    watchdog).  Every receive here is non-blocking, which in Circle is
//    MSG_DONTWAIT and in SDL_net is the "0 if nothing is there" return value.
//
#pragma once

#include <circle/types.h>

// The four types DOSBox uses.  They are SDL_net's shapes, spelled with Circle's
// integer types so that this file compiles in both builds: Uint8/16/32 are what
// include/ipx.h asks for ("For Uint8 type  #include SDL_net.h").
typedef u8  Uint8;
typedef u16 Uint16;
typedef u32 Uint32;

/// An address as SDL_net hands it out: host in network byte order as one word
/// (see the note above), port in host byte order.
struct IPaddress
{
	Uint32 host;
	Uint16 port;
};

/// One datagram.  `len` is what was received (or is to be sent), `maxlen` the
/// capacity of `*data`.  `channel` -1 with `address` means "to the address in
/// the packet"; a channel >= 0 means "to the address that channel was bound to".
struct UDPpacket
{
	int			channel;
	Uint8 *			data;
	int			len;
	int			maxlen;
	IPaddress		address;
};

/// A socket set.  In SDL_net this is a struct with the sockets and the last
/// result of a check; here it is a type that exists so that ipx.cpp's global
/// (`SDLNet_SocketSet clientSocketSet;`, ipx.cpp:61) is a complete type, and is
/// never used: there is no select() in this port and the twelve live calls do not
/// touch it.  Making it an opaque 1-byte struct is deliberate - a token "pointer"
/// typedef would make that global a null pointer and any accidental use would be
/// a crash instead of a compile error.
struct SDLNet_SocketSet
{
	unsigned	nUnused;
};

/// A UDP socket.  Opaque on purpose: the whole point of the layer is that the
/// core never sees a CSocket.
typedef struct SDLNet_UDP_Socket *UDPsocket;

// ---------------------------------------------------------------------------
// Circle side of the layer (not SDL_net's API)
// ---------------------------------------------------------------------------

/// \brief What the IPaddress of this machine is, as SDL_net would report it.
/// \param pAddress Four bytes, in textual order (192, 168, 1, 50).
/// \param nPort    Port in host byte order.
/// \note Called by the kernel once, after the stack is running: the layer itself
///       cannot ask CNetSubSystem without including Circle's headers, and the
///       host build (`make check-sdlnet`) has no Circle at all.
void BareSDLNetSetLocalAddress (const u8 *pAddress, u16 nPort);

/// \brief The CSocket behind a UDPsocket, or nullptr.
///
/// Exists for one reason: `make check-sdlnet` has to see what came out of a
/// socket and who delivered what into it, and the alternative - a friend
/// declaration - would put the test inside the layer it is testing.  Returns
/// `void *` so that the real build does not have to namespell CSocket here.
void *BareSDLNetSocketHandle (UDPsocket sock);

// ---------------------------------------------------------------------------
// The SDL_net functions the tunnel calls.  Signatures as in sdl_net.h.
// ---------------------------------------------------------------------------

extern "C" {

/// \return 0 on success, -1 on failure (SDL_net's convention).
int SDLNet_Init (void);

/// \brief Name -> address.   `host` NULL or "localhost" means "my own address".
/// \param port Host byte order, stored as given.
/// \return 0 on success, -1 on failure.
int SDLNet_ResolveHost (IPaddress *address, const char *host, Uint16 port);

/// \brief Open a UDP socket.  port 0 asks the stack for an ephemeral one.
/// \return 0 on failure (SDL_net returns a null pointer, and ipx.cpp tests it).
UDPsocket SDLNet_UDP_Open (Uint16 port);

/// \brief Bind a channel of `sock` to `address`; -1 asks for a free channel.
/// \return The channel number, or -1 on failure.
int SDLNet_UDP_Bind (UDPsocket sock, int channel, const IPaddress *address);

/// \brief Send one packet.  channel -1: use packet->address.
/// \return 1 if sent, 0 if not (SDL_net's convention; ipx.cpp tests `!result`).
int SDLNet_UDP_Send (UDPsocket sock, int channel, UDPpacket *packet);

/// \brief Receive one packet if there is one.  Never blocks.
/// \return 1 if a packet was read, 0 if there was none.  `packet->len` and
///         `packet->address` are filled in; `address` is the SENDER.
int SDLNet_UDP_Recv (UDPsocket sock, UDPpacket *packet);

/// \brief Close the socket and forget its channels.
void SDLNet_UDP_Close (UDPsocket sock);

/// \brief Text of the last error, for the core's own LOG_MSG calls.
/// \return A static string; never null.
const char *SDLNet_GetError (void);

// Big-endian serialisation.  These do not touch the network: they are how the
// core writes the fields of an IPX header, and the tunnel's wire format depends
// on them being big-endian.
void SDLNet_Write16 (Uint16 value, void *areap);
void SDLNet_Write32 (Uint32 value, void *areap);
Uint16 SDLNet_Read16 (const void *areap);

} // extern "C"
