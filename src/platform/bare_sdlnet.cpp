//
// bare_sdlnet.cpp
//
// BM-DOS - the eleven live SDL_net calls used by DOSBox-core's IPX tunnel,
// implemented over Circle's CSocket.
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
#include "bare_sdlnet.h"
#include "bare_env.h"

#include <circle/net/in.h>
#include <circle/net/ipaddress.h>
#include <circle/net/netsubsystem.h>
#include <circle/net/socket.h>
#include <circle/sched/scheduler.h>

#include <cstdio>
#include <cstring>

namespace {

constexpr unsigned MaxChannels = 8;

// Cooperative yield budgets for Circle's network/WLAN tasks.
// Circle's p9proc.cpp calls CScheduler::Yield() on every qlock()/qunlock():
// ether4330.c needs 5 yields to finish a Wi-Fi TX (txstart) and 18 yields to
// pull one RX frame off SDIO (12 in intwait + 6 in wlreadpkt), plus 1 round
// for CNetTask to deliver it.  Always let CNetTask own CNetSubSystem::Process()
// instead of calling s_pNet->Process() directly from EmuTask (which yields
// inside txstart and re-enters CNetDeviceLayer::Process() via CNetTask).
constexpr unsigned SendLoopbackYields = 2;
constexpr unsigned SendRemoteYields = 8;
constexpr u64 SendYieldCapMicros = 500ULL;
constexpr unsigned RecvDrainYields = 24;
constexpr u64 RecvYieldIntervalMicros = 1500ULL;
constexpr u64 RecvYieldCapMicros = 500ULL;

CNetSubSystem *s_pNet = nullptr;
Uint32 s_nLocalHost = 0;
u64 s_nLastRecvYieldMicros = 0;
char s_Error[64] = "no error";

struct TChannel
{
	int       nChannel;
	IPaddress Destination;
};

void SetError (const char *pText)
{
	snprintf (s_Error, sizeof s_Error, "%s", pText != nullptr ? pText : "error");
}

// Convert between host byte order (little-endian on AArch64/x86_64) and
// network byte order (big-endian) for 16-bit UDP ports.
Uint16 Swap16 (Uint16 nVal)
{
	return static_cast<Uint16> ((nVal >> 8) | ((nVal & 0xffu) << 8));
}

// Four IPv4 bytes in textual order (192, 168, 1, 50) -> network-byte-order u32
// matching sin_addr.s_addr on little-endian CPUs (byte 0 in bits 0..7).
Uint32 HostFromBytes (const u8 Bytes[4])
{
	return static_cast<Uint32> (Bytes[0])
	     | (static_cast<Uint32> (Bytes[1]) << 8)
	     | (static_cast<Uint32> (Bytes[2]) << 16)
	     | (static_cast<Uint32> (Bytes[3]) << 24);
}

void BytesFromHost (Uint32 nHost, u8 Bytes[4])
{
	Bytes[0] = static_cast<u8> (nHost & 0xffu);
	Bytes[1] = static_cast<u8> ((nHost >> 8) & 0xffu);
	Bytes[2] = static_cast<u8> ((nHost >> 16) & 0xffu);
	Bytes[3] = static_cast<u8> ((nHost >> 24) & 0xffu);
}

bool ParseDottedIPv4 (const char *pText, u8 Out[4])
{
	if (pText == nullptr || *pText == '\0')
	{
		return false;
	}

	const char *p = pText;
	for (unsigned i = 0; i < 4; i++)
	{
		if (*p < '0' || *p > '9')
		{
			return false;
		}

		unsigned nVal = 0;
		unsigned nDigits = 0;
		while (*p >= '0' && *p <= '9')
		{
			nVal = nVal * 10u + static_cast<unsigned> (*p - '0');
			nDigits++;
			if (nVal > 255u || nDigits > 3u)
			{
				return false;
			}
			p++;
		}

		Out[i] = static_cast<u8> (nVal);

		if (i < 3)
		{
			if (*p != '.')
			{
				return false;
			}
			p++;
		}
	}

	return *p == '\0';
}

Uint32 CurrentLocalHost (void)
{
	// Refresh from Circle live so a DHCP lease acquired after the boot wait
	// still makes `IPXNET STARTSERVER` and `"localhost"` work without rebooting.
	if (s_pNet != nullptr && s_pNet->IsRunning ())
	{
		u8 Bytes[4];
		s_pNet->GetConfig ()->GetIPAddress ()->CopyTo (Bytes);
		const Uint32 nLive = HostFromBytes (Bytes);
		if (nLive != 0)
		{
			s_nLocalHost = nLive;
		}
	}

	return s_nLocalHost;
}

bool IsSelfName (const char *pHost)
{
	if (pHost == nullptr || strcmp (pHost, "localhost") == 0
	    || strcmp (pHost, "127.0.0.1") == 0)
	{
		return true;
	}

	return false;
}

} // namespace

struct SDLNet_UDP_Socket
{
	CSocket *pSocket;
	boolean  bBroadcast;
	TChannel Channels[MaxChannels];
};

// ---------------------------------------------------------------------------
// Port-side wiring
// ---------------------------------------------------------------------------

void BareSDLNetAttach (CNetSubSystem *pNet)
{
	s_pNet = pNet;
	s_nLastRecvYieldMicros = 0;
	if (pNet == nullptr)
	{
		s_nLocalHost = 0;
	}
}

void BareSDLNetSetLocalAddress (const u8 *pAddress)
{
	if (pAddress == nullptr)
	{
		s_nLocalHost = 0;
		return;
	}

	s_nLocalHost = HostFromBytes (pAddress);
}

// ---------------------------------------------------------------------------
// SDL_net implementation
// ---------------------------------------------------------------------------

int SDLNet_Init (void)
{
	if (s_pNet == nullptr)
	{
		SetError ("no network stack");
		return -1;
	}

	SetError ("no error");
	return 0;
}

const char *SDLNet_GetError (void)
{
	return s_Error;
}

int SDLNet_ResolveHost (IPaddress *address, const char *host, Uint16 port)
{
	if (address == nullptr)
	{
		SetError ("null address");
		return -1;
	}

	// Store port in network byte order (big-endian), as real SDL_net does and
	// as DOSBox's ipx.cpp expects when it calls SDLNet_Read16(&addr.port) and
	// PackIP() into the 6-byte IPX node address.
	address->port = Swap16 (port);

	if (IsSelfName (host))
	{
		const Uint32 nLocal = CurrentLocalHost ();
		if (nLocal == 0)
		{
			SetError ("local IP address not ready");
			address->host = 0;
			return -1;
		}

		address->host = nLocal;
		return 0;
	}

	u8 Bytes[4];
	if (ParseDottedIPv4 (host, Bytes))
	{
		address->host = HostFromBytes (Bytes);
		return 0;
	}

	SetError ("cannot resolve host name (use IPv4 address)");
	address->host = 0;
	return -1;
}

UDPsocket SDLNet_UDP_Open (Uint16 port)
{
	if (s_pNet == nullptr)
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

	pSock->pSocket = new CSocket (s_pNet, IPPROTO_UDP);
	if (pSock->pSocket == nullptr)
	{
		SetError ("out of memory");
		delete pSock;
		return nullptr;
	}

	pSock->bBroadcast = FALSE;
	for (unsigned i = 0; i < MaxChannels; i++)
	{
		pSock->Channels[i].nChannel = -1;
	}

	// port is in host byte order (SDL_net convention: 0 = ephemeral, 213 = IPX).
	// Circle's CSocket::Bind() takes host byte order and assigns 60000..60999
	// when port == 0 (transportlayer.cpp:175-195).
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
		for (unsigned i = 0; i < MaxChannels; i++)
		{
			if (sock->Channels[i].nChannel < 0)
			{
				channel = static_cast<int> (i);
				break;
			}
		}

		if (channel < 0)
		{
			SetError ("no free channel");
			return -1;
		}
	}
	else if (static_cast<unsigned> (channel) >= MaxChannels)
	{
		SetError ("channel out of range");
		return -1;
	}

	sock->Channels[channel].nChannel = channel;
	sock->Channels[channel].Destination = *address;
	return channel;
}

static const IPaddress *DestinationFor (SDLNet_UDP_Socket *pSock, int nChannel,
					const UDPpacket *pPacket)
{
	if (nChannel < 0)
	{
		return &pPacket->address;
	}

	const unsigned nIdx = static_cast<unsigned> (nChannel);
	if (nIdx >= MaxChannels || pSock->Channels[nIdx].nChannel < 0)
	{
		return nullptr;
	}

	return &pSock->Channels[nIdx].Destination;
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
	const u16 nForeignPortHost = Swap16 (pDest->port);

	if (pDest->host == 0xffffffffu && !sock->bBroadcast)
	{
		sock->pSocket->SetOptionBroadcast (TRUE);
		sock->bBroadcast = TRUE;
	}

	const int nResult = sock->pSocket->SendTo (packet->data,
						   static_cast<unsigned> (packet->len),
						   MSG_DONTWAIT,
						   ForeignIP,
						   nForeignPortHost);
	if (nResult < 0)
	{
		snprintf (s_Error, sizeof s_Error, "send failed (%d)", nResult);
		packet->status = -1;
		return 0;
	}

	// Let CNetTask flush the TX queue (and finish txstart's 5 SDIO yields on
	// WLAN) without calling s_pNet->Process() directly from EmuTask, which
	// would re-enter CNetDeviceLayer::Process() when txstart() yields.
	if (CScheduler::IsActive ())
	{
		const unsigned nRounds = (pDest->host == CurrentLocalHost ())
					 ? SendLoopbackYields
					 : SendRemoteYields;
		const u64 nStart = BareMicros ();
		for (unsigned i = 0; i < nRounds; i++)
		{
			CScheduler::Get ()->Yield ();
			if (BareMicros () - nStart >= SendYieldCapMicros)
			{
				break;
			}
		}
	}

	packet->status = nResult;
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
	u16 nForeignPortHost = 0;

	int nLength = sock->pSocket->ReceiveFrom (packet->data,
						  static_cast<unsigned> (packet->maxlen),
						  MSG_DONTWAIT,
						  &ForeignIP,
						  &nForeignPortHost);
	if (nLength == 0 && CScheduler::IsActive ())
	{
		// Give wifireader + CNetTask enough rounds to complete a full 18-yield
		// BCM43456 SDIO RX cycle and deliver it into the UDP socket in the
		// same call, throttled and time-capped so empty polls stay cheap.
		const u64 nNow = BareMicros ();
		if (nNow - s_nLastRecvYieldMicros >= RecvYieldIntervalMicros)
		{
			s_nLastRecvYieldMicros = nNow;
			for (unsigned i = 0; i < RecvDrainYields; i++)
			{
				CScheduler::Get ()->Yield ();
				nLength = sock->pSocket->ReceiveFrom (packet->data,
								      static_cast<unsigned> (packet->maxlen),
								      MSG_DONTWAIT,
								      &ForeignIP,
								      &nForeignPortHost);
				if (nLength != 0 || BareMicros () - nNow >= RecvYieldCapMicros)
				{
					break;
				}
			}
		}
	}

	if (nLength <= 0)
	{
		if (nLength < 0)
		{
			snprintf (s_Error, sizeof s_Error, "receive failed (%d)", nLength);
		}
		return 0;
	}

	u8 Sender[4];
	ForeignIP.CopyTo (Sender);

	packet->len = nLength;
	packet->status = nLength;
	packet->address.host = HostFromBytes (Sender);
	packet->address.port = Swap16 (nForeignPortHost);

	packet->channel = -1;
	for (unsigned i = 0; i < MaxChannels; i++)
	{
		if (   sock->Channels[i].nChannel >= 0
		    && sock->Channels[i].Destination.host == packet->address.host
		    && sock->Channels[i].Destination.port == packet->address.port)
		{
			packet->channel = static_cast<int> (i);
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

void SDLNet_Write16 (Uint16 value, void *areap)
{
	u8 *p = static_cast<u8 *> (areap);
	p[0] = static_cast<u8> ((value >> 8) & 0xffu);
	p[1] = static_cast<u8> (value & 0xffu);
}

void SDLNet_Write32 (Uint32 value, void *areap)
{
	u8 *p = static_cast<u8 *> (areap);
	p[0] = static_cast<u8> ((value >> 24) & 0xffu);
	p[1] = static_cast<u8> ((value >> 16) & 0xffu);
	p[2] = static_cast<u8> ((value >> 8) & 0xffu);
	p[3] = static_cast<u8> (value & 0xffu);
}

Uint16 SDLNet_Read16 (const void *areap)
{
	const u8 *p = static_cast<const u8 *> (areap);
	return static_cast<Uint16> ((static_cast<Uint16> (p[0]) << 8) | static_cast<Uint16> (p[1]));
}
