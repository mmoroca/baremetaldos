//
// sdlnet_test.cpp - host tests for src/platform/bare_sdlnet.{h,cpp}
//
//   make check-sdlnet
//
// Verifies the SDL_net contract against a minimal in-memory CSocket fake:
//   * net = off (BareSDLNetAttach(nullptr)) fails cleanly without asserting
//   * IPaddress.host AND IPaddress.port are both in network byte order
//     (matching real SDL_net and DOSBox's CONVIP() + SDLNet_Read16(&addr.port))
//   * CSocket::SendTo() / ReceiveFrom() receive/deliver ports in host byte order
//   * NULL / "localhost" / "127.0.0.1" resolve to live DHCP IP
//   * bound channels, unbound packet destinations, broadcast option, MSG_DONTWAIT
//
#include <cstdio>
#include <cstring>

#include <circle/net/in.h>
#include <circle/net/ipaddress.h>
#include <circle/net/netsubsystem.h>
#include <circle/net/socket.h>
#include <circle/sched/scheduler.h>

#include "bare_sdlnet.h"

// Minimal host implementations of BareMicros() and CScheduler used by bare_sdlnet.cpp.
static u64 s_nFakeMicros = 0;
static unsigned s_nYields = 0;
static unsigned s_nDeliverAfterYields = 0;
static u64 s_nMicrosPerYield = 0;

u64 BareMicros (void)
{
	return s_nFakeMicros;
}

static CScheduler s_FakeScheduler;
CScheduler *CScheduler::Get (void) { return &s_FakeScheduler; }
boolean CScheduler::IsActive (void) { return TRUE; }
// Yield() is defined right after s_Sock so it can simulate a packet arriving
// from wifireader + CNetTask during the cooperative yield.

// In-memory fake CSocket recording every call from bare_sdlnet.cpp.
struct TFakeSocketState
{
	int      nProtocol = 0;
	u16      nBoundPort = 0xffff;
	boolean  bBroadcast = FALSE;
	int      nLastSendFlags = 0;
	u8       LastSendIP[4] = { 0, 0, 0, 0 };
	u16      nLastSendPortHost = 0;
	u8       LastSendData[64] = {};
	unsigned nLastSendLen = 0;

	int      nLastRecvFlags = 0;
	bool     bHaveRx = false;
	u8       RxIP[4] = { 0, 0, 0, 0 };
	u16      nRxPortHost = 0;
	u8       RxData[64] = {};
	unsigned nRxLen = 0;
	bool     bFailBind = false;
};

static TFakeSocketState s_Sock;

void CScheduler::Yield (void)
{
	s_nYields++;
	s_nFakeMicros += s_nMicrosPerYield;
	if (s_nDeliverAfterYields != 0 && s_nYields >= s_nDeliverAfterYields)
	{
		s_Sock.bHaveRx = true;
		s_nDeliverAfterYields = 0;
	}
}

CSocket::CSocket (CNetSubSystem *pNet, int nProtocol)
{
	(void) pNet;
	s_Sock.nProtocol = nProtocol;
}

CSocket::~CSocket (void)
{
}

int CSocket::Bind (u16 nOwnPort)
{
	if (s_Sock.bFailBind)
	{
		return -1;
	}
	s_Sock.nBoundPort = nOwnPort;
	return 0;
}

int CSocket::SetOptionBroadcast (boolean bAllowed)
{
	s_Sock.bBroadcast = bAllowed;
	return 0;
}

int CSocket::SendTo (const void *pBuffer, unsigned nLength, int nFlags,
		     const CIPAddress &rForeignIP, u16 nForeignPort)
{
	s_Sock.nLastSendFlags = nFlags;
	rForeignIP.CopyTo (s_Sock.LastSendIP);
	s_Sock.nLastSendPortHost = nForeignPort;
	s_Sock.nLastSendLen = nLength < sizeof s_Sock.LastSendData ? nLength : sizeof s_Sock.LastSendData;
	memcpy (s_Sock.LastSendData, pBuffer, s_Sock.nLastSendLen);
	return static_cast<int> (nLength);
}

int CSocket::ReceiveFrom (void *pBuffer, unsigned nLength, int nFlags,
			  CIPAddress *pForeignIP, u16 *pForeignPort)
{
	s_Sock.nLastRecvFlags = nFlags;
	if (!s_Sock.bHaveRx)
	{
		return 0;
	}
	const unsigned nCopy = s_Sock.nRxLen < nLength ? s_Sock.nRxLen : nLength;
	memcpy (pBuffer, s_Sock.RxData, nCopy);
	pForeignIP->Set (s_Sock.RxIP);
	*pForeignPort = s_Sock.nRxPortHost;
	s_Sock.bHaveRx = false;
	return static_cast<int> (nCopy);
}

namespace {

unsigned s_nErrors = 0;

void Check (bool bOk, const char *pWhat)
{
	if (bOk)
	{
		printf ("  ok   %s\n", pWhat);
	}
	else
	{
		printf ("  FALLA %s\n", pWhat);
		s_nErrors++;
	}
}

} // namespace

int main (void)
{
	printf ("check-sdlnet: SDL_net over CSocket (endianness, channels, net=off)\n");

	// 1. net = off: must fail cleanly with no crash / no assert.
	BareSDLNetAttach (nullptr);
	Check (SDLNet_Init () == -1, "net=off -> SDLNet_Init devuelve -1");
	Check (SDLNet_UDP_Open (213) == nullptr, "net=off -> SDLNet_UDP_Open devuelve nullptr");

	// 2. Attach network stack and check live IP resolution (late DHCP case).
	CNetSubSystem FakeNet;
	BareSDLNetAttach (&FakeNet);
	BareSDLNetSetLocalAddress (nullptr);
	Check (SDLNet_Init () == 0, "con stack -> SDLNet_Init devuelve 0");

	IPaddress Addr {};
	Check (SDLNet_ResolveHost (&Addr, nullptr, 213) == -1,
	       "sin IP aun -> ResolveHost(NULL) falla limpiamente");

	const u8 LocalIP[4] = { 192, 168, 5, 66 };
	FakeNet.GetConfig ()->SetIPAddress (LocalIP);
	FakeNet.SetRunning (TRUE);

	Check (SDLNet_ResolveHost (&Addr, nullptr, 213) == 0,
	       "DHCP tardio vivo -> ResolveHost(NULL, 213) ok");
	Check ((Addr.host & 0xffu) == 192 && ((Addr.host >> 8) & 0xffu) == 168
	       && ((Addr.host >> 16) & 0xffu) == 5 && ((Addr.host >> 24) & 0xffu) == 66,
	       "IPaddress.host en orden CONVIP (192.168.5.66)");
	Check (SDLNet_Read16 (&Addr.port) == 213,
	       "IPaddress.port en big-endian (SDLNet_Read16 == 213, compatible DOSBox PC)");

	IPaddress Localhost {};
	Check (SDLNet_ResolveHost (&Localhost, "localhost", 213) == 0
	       && Localhost.host == Addr.host && Localhost.port == Addr.port,
	       "ResolveHost(\"localhost\", 213) coincide con la IP local");

	IPaddress Remote {};
	Check (SDLNet_ResolveHost (&Remote, "10.0.0.42", 1234) == 0,
	       "ResolveHost literal IPv4 ok");
	Check ((Remote.host & 0xffu) == 10 && ((Remote.host >> 24) & 0xffu) == 42
	       && SDLNet_Read16 (&Remote.port) == 1234,
	       "host y port de destino remoto en network byte order");

	Check (SDLNet_ResolveHost (&Remote, "servidor.lan", 213) == -1,
	       "nombre DNS no literal rechazado limpiamente");

	// 3. Open + Bind + Send on bound channel: CSocket must receive HOST byte order port.
	s_Sock = TFakeSocketState {};
	UDPsocket pSock = SDLNet_UDP_Open (0);
	Check (pSock != nullptr && s_Sock.nProtocol == IPPROTO_UDP && s_Sock.nBoundPort == 0,
	       "SDLNet_UDP_Open(0) abre IPPROTO_UDP con puerto efimero 0");

	IPaddress Server {};
	SDLNet_ResolveHost (&Server, "192.168.5.10", 213);
	const int nChan = SDLNet_UDP_Bind (pSock, -1, &Server);
	Check (nChan == 0, "SDLNet_UDP_Bind(-1) asigna canal 0");

	u8 Payload[4] = { 0xde, 0xad, 0xbe, 0xef };
	UDPpacket Pkt {};
	Pkt.channel = nChan;
	Pkt.data = Payload;
	Pkt.len = 4;
	Pkt.maxlen = 4;
	const unsigned nProcBefore = FakeNet.GetProcessCalls ();
	s_nYields = 0;
	Check (SDLNet_UDP_Send (pSock, nChan, &Pkt) == 1, "SDLNet_UDP_Send en canal ligado ok");
	Check (FakeNet.GetProcessCalls () == nProcBefore,
	       "SDLNet_UDP_Send no llama a Process() directamente (sin reentrancia con CNetTask)");
	Check (s_nYields == 8,
	       "SDLNet_UDP_Send remoto cede 8 rondas para vaciar txstart (5 qlock/qunlock)");
	Check (s_Sock.nLastSendFlags == MSG_DONTWAIT, "SendTo usa MSG_DONTWAIT");
	Check (s_Sock.LastSendIP[0] == 192 && s_Sock.LastSendIP[1] == 168
	       && s_Sock.LastSendIP[2] == 5 && s_Sock.LastSendIP[3] == 10,
	       "SendTo recibe IP destino 192.168.5.10");
	Check (s_Sock.nLastSendPortHost == 213,
	       "SendTo recibe puerto 213 en HOST byte order (para Circle le2be16)");
	Check (s_Sock.bBroadcast == FALSE, "unicast no activa SetOptionBroadcast");

	// Loopback send (own IP) only needs 2 yields for CNetTask loopback delivery.
	SDLNet_ResolveHost (&Pkt.address, "localhost", 213);
	s_nYields = 0;
	Check (SDLNet_UDP_Send (pSock, -1, &Pkt) == 1 && s_nYields == 2,
	       "SDLNet_UDP_Send loopback a IP propia cede solo 2 rondas");

	// 4. Broadcast packet on channel -1 enables broadcast option.
	SDLNet_ResolveHost (&Pkt.address, "255.255.255.255", 213);
	Check (SDLNet_UDP_Send (pSock, -1, &Pkt) == 1 && s_Sock.bBroadcast == TRUE,
	       "broadcast 255.255.255.255 activa SetOptionBroadcast(TRUE)");

	// 5. ReceiveFrom: Circle hands host-order port 54321 -> packet.address.port is big-endian.
	s_Sock.bHaveRx = true;
	s_Sock.RxIP[0] = 192; s_Sock.RxIP[1] = 168; s_Sock.RxIP[2] = 5; s_Sock.RxIP[3] = 10;
	s_Sock.nRxPortHost = 213;
	s_Sock.RxData[0] = 0x42; s_Sock.RxData[1] = 0x43;
	s_Sock.nRxLen = 2;

	u8 RxBuf[32] = {};
	UDPpacket RxPkt {};
	RxPkt.data = RxBuf;
	RxPkt.maxlen = sizeof RxBuf;
	Check (SDLNet_UDP_Recv (pSock, &RxPkt) == 1, "SDLNet_UDP_Recv entrega paquete disponible");
	Check (s_Sock.nLastRecvFlags == MSG_DONTWAIT, "ReceiveFrom usa MSG_DONTWAIT");
	Check (RxPkt.len == 2 && RxBuf[0] == 0x42 && RxBuf[1] == 0x43, "payload recibido integro");
	Check (SDLNet_Read16 (&RxPkt.address.port) == 213,
	       "puerto recibido convertido a big-endian (SDLNet_Read16 == 213)");
	Check (RxPkt.channel == nChan, "remitente ligado reconocido en canal 0");

	// Sender from another ephemeral port -> channel -1, port preserved big-endian.
	s_Sock.bHaveRx = true;
	s_Sock.nRxPortHost = 54321;
	s_Sock.nRxLen = 1;
	Check (SDLNet_UDP_Recv (pSock, &RxPkt) == 1 && RxPkt.channel == -1
	       && SDLNet_Read16 (&RxPkt.address.port) == 54321,
	       "remitente externo (puerto 54321) devuelve channel=-1 y SDLNet_Read16==54321");

	// Empty receive returns 0 non-blocking, drains up to 24 rounds (capped at 500 us)
	// and throttles to once per 1500 us without calling Process() directly.
	const unsigned nProcRecvBefore = FakeNet.GetProcessCalls ();
	s_nYields = 0;
	s_nMicrosPerYield = 0;
	s_nFakeMicros = 5000;
	Check (SDLNet_UDP_Recv (pSock, &RxPkt) == 0 && s_nYields == 24
	       && FakeNet.GetProcessCalls () == nProcRecvBefore,
	       "Recv vacio cede 24 rondas a wifireader+CNetTask sin llamar a Process()");
	s_nFakeMicros = 6000;
	Check (SDLNet_UDP_Recv (pSock, &RxPkt) == 0 && s_nYields == 24,
	       "Recv vacio < 1500 us no repite el drenaje");

	// Packet arriving after 19 yields (18 in wifireader + 1 in CNetTask) is
	// delivered in the same SDLNet_UDP_Recv call and stops yielding at once.
	s_nYields = 0;
	s_nDeliverAfterYields = 19;
	s_Sock.RxIP[0] = 192; s_Sock.RxIP[1] = 168; s_Sock.RxIP[2] = 5; s_Sock.RxIP[3] = 213;
	s_Sock.nRxPortHost = 213;
	s_Sock.RxData[0] = 0x77;
	s_Sock.nRxLen = 1;
	s_nFakeMicros = 7000;
	Check (SDLNet_UDP_Recv (pSock, &RxPkt) == 1 && RxBuf[0] == 0x77 && s_nYields == 19,
	       "paquete llegado tras 19 rondas (18 wifireader + 1 CNetTask) se entrega en la misma llamada");

	// Time cap (500 us) stops draining early when yields take real time.
	s_nYields = 0;
	s_nDeliverAfterYields = 0;
	s_nMicrosPerYield = 200;
	s_nFakeMicros = 10000;
	Check (SDLNet_UDP_Recv (pSock, &RxPkt) == 0 && s_nYields == 3,
	       "Recv vacio respeta el techo de 500 us y para tras 3 rondas de 200 us");
	s_nMicrosPerYield = 0;

	SDLNet_UDP_Close (pSock);

	// 6. Big-endian serialisation helpers.
	u8 Wire[4] = {};
	SDLNet_Write16 (0x1234, Wire);
	Check (Wire[0] == 0x12 && Wire[1] == 0x34 && SDLNet_Read16 (Wire) == 0x1234,
	       "SDLNet_Write16 / SDLNet_Read16 big-endian");
	SDLNet_Write32 (0x01020304u, Wire);
	Check (Wire[0] == 0x01 && Wire[1] == 0x02 && Wire[2] == 0x03 && Wire[3] == 0x04,
	       "SDLNet_Write32 big-endian");

	printf ("\n%u fallos\n", s_nErrors);
	return s_nErrors == 0 ? 0 : 1;
}
