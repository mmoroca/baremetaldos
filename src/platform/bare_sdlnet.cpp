//
// bare_sdlnet.cpp
//
// BM-DOS - the twelve SDL_net calls DOSBox-core's IPX needs, on Circle's CSocket.
// See bare_sdlnet.h for the contract and for the three places where this is not
// a one-to-one translation (name resolution, byte order of IPaddress.host, and
// never blocking).
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// This file is compiled twice:
//
//   * the cross build, against the real Circle (CSocket, CIPAddress);
//   * `make check-sdlnet`, on the host, against scripts/hostcheck/circle/net/*,
//     together with the real ipx.cpp + ipxserver.cpp of the pinned core.
//
// Which is why the Circle calls are in the small block below and everything else
// is plain C++.  If the two builds disagree, the check is what notices.
//
#include "bare_sdlnet.h"

// <circle/net/in.h> is where Circle defines IPPROTO_UDP and MSG_DONTWAIT.  It is
// named here rather than <circle/net.h>, which does not exist in Circle: that
// header was this port's own and is now only scripts/hostcheck/circle/net.h (the
// host stand-in), so the cross build was relying on an include path that has no
// such file.  This is the same class of mistake as the `-I` filter that put the
// core's headers out of reach: the two builds have to include the same names.
#include <circle/net/in.h>
#include <circle/net/socket.h>
#include <circle/net/ipaddress.h>
#include <circle/net/netsubsystem.h>

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
//
// SDLNet_Init is called from IPX's constructor, which runs inside the emulator's
// thread of control, and the sockets are used from the same place (the tunnel's
// server loop runs on a TIMER tick, which in this port is the same thread).  So
// there is no locking here - and saying so is the point: two threads would be a
// different design, not a missing mutex.

/// The address this machine has, as SDL_net would report it.  Zero until the
/// kernel says otherwise (see BareSDLNetSetLocalAddress).
static Uint32 s_nLocalHost = 0;
static Uint16 s_nLocalPort = 0;

/// Last error, for SDLNet_GetError.  Static buffer, one writer at a time.
static char s_Error[64] = "no error";

/// One UDP channel: a destination remembered by number.
struct TChannel
{
	int		nChannel;	///< -1 when free
	IPaddress	Destination;
};

/// A socket, with the channels SDL_net would keep inside it.
struct SDLNet_UDP_Socket
{
	CSocket *	pSocket;
	boolean		bBroadcast;	///< ask the stack to allow broadcast
	unsigned	nChannels;
	TChannel	Channels[8];
};

static void SetError (const char *pText)
{
	snprintf (s_Error, sizeof s_Error, "%s", pText != nullptr ? pText : "error");
}

/// bytes in textual order -> the 32-bit word in the layout the core reads.
/// Read bare_sdlnet.h, "Byte order of IPaddress.host": this is the line that the
/// check asserts with a known address.
static Uint32 HostFromBytes (const u8 Bytes[4])
{
	return (Uint32) Bytes[0]
	     | ((Uint32) Bytes[1] << 8)
	     | ((Uint32) Bytes[2] << 16)
	     | ((Uint32) Bytes[3] << 24);
}

static void BytesFromHost (Uint32 nHost, u8 Bytes[4])
{
	Bytes[0] = (u8) (nHost & 0xff);
	Bytes[1] = (u8) ((nHost >> 8) & 0xff);
	Bytes[2] = (u8) ((nHost >> 16) & 0xff);
	Bytes[3] = (u8) ((nHost >> 24) & 0xff);
}

/// Is this the address of this machine, asked as a name?
static boolean IsSelfName (const char *pHost)
{
	if (pHost == nullptr)
	{
		return TRUE;			// SDL_net: "the local host"
	}

	if (strcmp (pHost, "localhost") == 0)
	{
		return TRUE;
	}

	// Also accept this machine's own address written out: on a network with no
	// DNS, "connect to the address I already have" must not fail because the
	// resolver is not there to say it is me.
	if (s_nLocalHost != 0)
	{
		char Own[16];
		u8 Bytes[4];
		BytesFromHost (s_nLocalHost, Bytes);
		snprintf (Own, sizeof Own, "%u.%u.%u.%u",
			  Bytes[0], Bytes[1], Bytes[2], Bytes[3]);

		if (strcmp (pHost, Own) == 0)
		{
			return TRUE;
		}
	}

	return FALSE;
}

// ---------------------------------------------------------------------------
// Circle side
// ---------------------------------------------------------------------------

void BareSDLNetSetLocalAddress (const u8 *pAddress, u16 nPort)
{
	if (pAddress == nullptr)
	{
		s_nLocalHost = 0;
		s_nLocalPort = 0;

		return;
	}

	s_nLocalHost = HostFromBytes (pAddress);
	s_nLocalPort = nPort;
}

void *BareSDLNetSocketHandle (UDPsocket sock)
{
	return sock != nullptr ? (void *) sock->pSocket : nullptr;
}

// ---------------------------------------------------------------------------
// SDL_net
// ---------------------------------------------------------------------------

int SDLNet_Init (void)
{
	if (CNetSubSystem::Get () == nullptr)
	{
		// IPX asked for a network and the port did not bring one up (net = off
		// in boot.conf, or the stack refused).  Saying so here is cheaper than
		// letting the first send fail with a message about a socket.
		SetError ("no network stack");

		return -1;
	}

	SetError ("no error");

	return 0;
}

int SDLNet_ResolveHost (IPaddress *address, const char *host, Uint16 port)
{
	if (address == nullptr)
	{
		SetError ("null address");
		return -1;
	}

	address->port = port;

	if (IsSelfName (host))
	{
		if (s_nLocalHost == 0)
		{
			// The name is "me" but nobody told the layer what "me" is.  This is
			// a boot-order mistake, not a network one, and it has its own line
			// so that the two are not confused in a log.
			SetError ("local address not set");
			address->host = 0;

			return -1;
		}

		address->host = s_nLocalHost;

		return 0;
	}

	// A literal address.  Parsed here and not with the stack's resolver because
	// this is the normal case (IPXNET CONNECT 192.168.1.50) and it must not
	// depend on a DNS server existing.
	unsigned nA = 0, nB = 0, nC = 0, nD = 0;
	char Tail = 0;
	if (sscanf (host, "%u.%u.%u.%u%c", &nA, &nB, &nC, &nD, &Tail) == 4
	    && nA <= 255 && nB <= 255 && nC <= 255 && nD <= 255)
	{
		const u8 Bytes[4] = { (u8) nA, (u8) nB, (u8) nC, (u8) nD };
		address->host = HostFromBytes (Bytes);

		return 0;
	}

	// A name that is neither "me" nor a literal.  Not resolved on purpose: a
	// bare-metal network has no /etc/hosts and no reason to have a DNS server,
	// and a resolve that silently hangs would look like a frozen emulator.  The
	// core's own message says which name failed.
	SetError ("cannot resolve host name");

	return -1;
}

UDPsocket SDLNet_UDP_Open (Uint16 port)
{
	CNetSubSystem *pNet = CNetSubSystem::Get ();
	if (pNet == nullptr)
	{
		SetError ("no network stack");

		return nullptr;
	}

	SDLNet_UDP_Socket *pSock = new SDLNet_UDP_Socket;
	if (pSock == nullptr)
	{
		SetError ("out of memory");

		return nullptr;
	}

	pSock->pSocket = new CSocket (pNet, IPPROTO_UDP);
	if (pSock->pSocket == nullptr)
	{
		SetError ("out of memory");
		delete pSock;

		return nullptr;
	}

	pSock->bBroadcast = FALSE;
	pSock->nChannels = 0;
	for (unsigned i = 0; i < 8; i++)
	{
		pSock->Channels[i].nChannel = -1;
	}

	// port 0 means "ephemeral": Circle's Bind(0) asks the stack for one, and the
	// stack keeps it for every later send from this socket.  A non-zero port is
	// the server side (IPX_StartServer: 213 by default).
	if (pSock->pSocket->Bind (port) < 0)
	{
		SetError ("cannot bind UDP port");
		delete pSock->pSocket;
		delete pSock;

		return nullptr;
	}

	return pSock;
}

int SDLNet_UDP_Bind (UDPsocket sock, int channel, const IPaddress *address)
{
	if (sock == nullptr || address == nullptr)
	{
		SetError ("null socket or address");
		return -1;
	}

	if (channel < 0)
	{
		// "Any channel": find a free one, exactly like SDL_net does.
		for (unsigned i = 0; i < 8; i++)
		{
			if (sock->Channels[i].nChannel < 0)
			{
				channel = (int) i;
				break;
			}
		}

		if (channel < 0)
		{
			SetError ("no free channel");
			return -1;
		}
	}
	else if ((unsigned) channel >= sizeof sock->Channels / sizeof sock->Channels[0])
	{
		SetError ("channel out of range");
		return -1;
	}

	sock->Channels[channel].nChannel = channel;
	sock->Channels[channel].Destination = *address;

	return channel;
}

/// The destination a send goes to, or null if it cannot be known.
static const IPaddress *DestinationFor (SDLNet_UDP_Socket *pSock, int nChannel,
					UDPpacket *pPacket)
{
	if (nChannel < 0)
	{
		return &pPacket->address;	// destination in the packet
	}

	if (   (unsigned) nChannel >= sizeof pSock->Channels / sizeof pSock->Channels[0]
	    || pSock->Channels[nChannel].nChannel < 0)
	{
		return nullptr;
	}

	return &pSock->Channels[nChannel].Destination;
}

int SDLNet_UDP_Send (UDPsocket sock, int channel, UDPpacket *packet)
{
	if (sock == nullptr || packet == nullptr || packet->data == nullptr)
	{
		SetError ("null socket, packet or data");
		return 0;
	}

	const IPaddress *pDest = DestinationFor (sock, channel, packet);
	if (pDest == nullptr)
	{
		SetError ("no such channel");
		return 0;
	}

	if (packet->len <= 0)
	{
		SetError ("empty packet");
		return 0;
	}

	u8 Foreign[4];
	BytesFromHost (pDest->host, Foreign);
	const CIPAddress ForeignIP (Foreign);

	int nResult;

	if (pDest->host == 0xffffffff)
	{
		// A broadcast, which Circle only allows with the option asked for in
		// advance (CSocket::SetOptionBroadcast).  IPX's own broadcast addressing
		// inside the tunnel uses 0xffffffff as the "everybody" host, and the
		// tunnel's own clients send only to the server, so this path is rare -
		// but it exists and it must not be attempted silently wrong.
		if (!sock->bBroadcast)
		{
			sock->pSocket->SetOptionBroadcast (TRUE);
			sock->bBroadcast = TRUE;
		}

		nResult = sock->pSocket->SendTo (packet->data, (unsigned) packet->len,
						 MSG_DONTWAIT, ForeignIP, pDest->port);
	}
	else
	{
		nResult = sock->pSocket->SendTo (packet->data, (unsigned) packet->len,
						 MSG_DONTWAIT, ForeignIP, pDest->port);
	}

	if (nResult < 0)
	{
		// The number, not a sentence: CSocket's error codes are what a
		// developer can look up, and the core prints this string as-is.
		snprintf (s_Error, sizeof s_Error, "send failed (%d)", nResult);

		return 0;
	}

	return 1;
}

int SDLNet_UDP_Recv (UDPsocket sock, UDPpacket *packet)
{
	if (sock == nullptr || packet == nullptr || packet->data == nullptr)
	{
		SetError ("null socket, packet or data");
		return 0;
	}

	if (packet->maxlen <= 0)
	{
		SetError ("no room in packet");
		return 0;
	}

	CIPAddress ForeignIP;
	u16 nForeignPort = 0;

	// MSG_DONTWAIT, always: this runs from the tunnel's server loop (a TIMER
	// tick) and from pingCheck(), both on the emulator's thread.  A blocking
	// receive here is a frozen picture.
	const int nLength = sock->pSocket->ReceiveFrom (packet->data,
							(unsigned) packet->maxlen,
							MSG_DONTWAIT,
							&ForeignIP, &nForeignPort);
	if (nLength <= 0)
	{
		// 0 with MSG_DONTWAIT means "nothing there", which is the answer the
		// caller expects most of the time.  A negative value is an error and is
		// kept for GetError, but still reported as "no packet": SDL_net has no
		// way to say "error" here either.
		if (nLength < 0)
		{
			snprintf (s_Error, sizeof s_Error, "receive failed (%d)", nLength);
		}

		return 0;
	}

	u8 Sender[4];
	ForeignIP.CopyTo (Sender);

	packet->len = nLength;
	packet->address.host = HostFromBytes (Sender);
	packet->address.port = nForeignPort;

	// The channel of a received packet is whatever was bound to that sender, or
	// -1.  SDL_net does the same, and ipx.cpp reads it back in the ping path.
	packet->channel = -1;
	for (unsigned i = 0; i < 8; i++)
	{
		if (   sock->Channels[i].nChannel >= 0
		    && sock->Channels[i].Destination.host == packet->address.host
		    && sock->Channels[i].Destination.port == packet->address.port)
		{
			packet->channel = (int) i;
			break;
		}
	}

	return 1;
}

void SDLNet_UDP_Close (UDPsocket sock)
{
	if (sock == nullptr)
	{
		return;
	}

	delete sock->pSocket;
	delete sock;
}

const char *SDLNet_GetError (void)
{
	return s_Error;
}

// ---------------------------------------------------------------------------
// Big-endian serialisation (no network involved)
// ---------------------------------------------------------------------------

void SDLNet_Write16 (Uint16 value, void *areap)
{
	u8 *p = (u8 *) areap;
	p[0] = (u8) ((value >> 8) & 0xff);
	p[1] = (u8) (value & 0xff);
}

void SDLNet_Write32 (Uint32 value, void *areap)
{
	u8 *p = (u8 *) areap;
	p[0] = (u8) ((value >> 24) & 0xff);
	p[1] = (u8) ((value >> 16) & 0xff);
	p[2] = (u8) ((value >> 8) & 0xff);
	p[3] = (u8) (value & 0xff);
}

Uint16 SDLNet_Read16 (const void *areap)
{
	const u8 *p = (const u8 *) areap;

	return (Uint16) (((Uint16) p[0] << 8) | (Uint16) p[1]);
}
