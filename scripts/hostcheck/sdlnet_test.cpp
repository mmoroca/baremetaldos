//
// sdlnet_test.cpp
//
// BM-DOS - the SDL_net layer on the host: src/platform/bare_sdlnet.cpp against
// the stand-in sockets of scripts/hostcheck/net_fake.cpp, and against the REAL
// ipx.cpp / ipxserver.cpp of the pinned dosbox-core when that tree is present.
//
// Why it exists: the layer is the one piece of the IPX work that does not need a
// board, so it must not need one.  What is proven here, and what is not:
//
//   proven   the twelve calls behave as ipx.cpp uses them: an ephemeral bind, a
//            channel that remembers a destination, a send that carries the right
//            bytes to the right address, a receive that is non-blocking and that
//            reports the SENDER, the byte order of IPaddress.host (with a known
//            address, because a reversal is invisible until the other machine
//            cannot see you), "localhost"/NULL meaning "my own address", and
//            the big-endian serialisation of Write16/Write32/Read16;
//
//   proven   that the pinned ipx.cpp and ipxserver.cpp COMPILE against this
//            layer, with C_IPX=1, and that the linker finds every one of the
//            twelve functions they call.  That is the other half of the risk:
//            a layer can pass its own tests and still not be the layer the core
//            needs.
//
//   NOT      anything about the real Circle: no CSocket, no CNetSubSystem, no
//            Ethernet, no WLAN.  Nothing here sends a packet anywhere.
//
//   make check-sdlnet
//
#include <cstdio>
#include <cstring>
#include <cstdlib>

#include "net_fake.h"
#include "bare_sdlnet.h"

static unsigned Errors = 0;

static void Check (bool bOk, const char *pName, const char *pWhat,
		   const char *pGot = nullptr, const char *pWant = nullptr)
{
	if (bOk)
	{
		printf ("  ok    %-46s %s\n", pName, pWhat);
		return;
	}

	Errors++;
	printf ("  FALLA %-46s %s", pName, pWhat);
	if (pGot != nullptr)
	{
		printf (" (leido \"%s\", esperado \"%s\")", pGot,
			pWant != nullptr ? pWant : "");
	}
	printf ("\n");
}

// ---------------------------------------------------------------------------
// The byte order of IPaddress.host: the one thing a wrong bit cannot be seen in
// ---------------------------------------------------------------------------
//
// SDL_net stores the address as one word taken straight from sin_addr.s_addr
// (network order); DOSBox reads it back as host&0xff, (host>>8)&0xff, ... (CONVIP
// in include/ipxserver.h).  On a little-endian machine that means byte 0 of the
// address is the LOW byte of the word.  If the layer built the word the other way
// round, the tunnel would still work and the emulated IPX node id would be the
// address written backwards - which only shows up as "the other machine cannot
// see me", many rounds later.
//
// So: a known address, and the exact word, as a literal.
static void TestHostByteOrder (void)
{
	CNetSubSystem Net;
	CNetSubSystem::SetForTest (&Net);

	const u8 Local[4] = { 192, 168, 1, 50 };
	BareSDLNetSetLocalAddress (Local, 213);

	IPaddress Addr;
	Check (SDLNet_ResolveHost (&Addr, "localhost", 213) == 0,
	       "localhost", "se resuelve sin DNS",
	       nullptr, nullptr);
	Check (Addr.host == 0x3201A8C0u,
	       "orden de bytes", "192.168.1.50 -> 0x3201A8C0 (byte 0 en el byte bajo)",
	       nullptr, nullptr);
	Check (Addr.port == 213, "puerto", "se guarda tal cual (orden de host)",
	       nullptr, nullptr);

	// NULL means "the local host" in SDL_net, and ipxserver.cpp:217 uses exactly
	// that for IPX_StartServer.
	IPaddress Server;
	Check (SDLNet_ResolveHost (&Server, nullptr, 213) == 0
	       && Server.host == Addr.host,
	       "NULL", "es \"mi direccion\" (IPX_StartServer)",
	       nullptr, nullptr);

	// The machine's own address written out must resolve to itself too: on a
	// network with no DNS, "connect to me" cannot depend on a resolver.
	IPaddress Own;
	Check (SDLNet_ResolveHost (&Own, "192.168.1.50", 213) == 0
	       && Own.host == Addr.host,
	       "mi IP literal", "se resuelve a mi direccion",
	       nullptr, nullptr);

	// A literal that is not mine.
	IPaddress Other;
	Check (SDLNet_ResolveHost (&Other, "10.0.0.7", 213) == 0
	       && Other.host == 0x0700000Au,
	       "IP literal ajena", "10.0.0.7 -> 0x0700000A",
	       nullptr, nullptr);

	// A name that is not a literal and not "me": refused, with a message, and
	// never blocking on a resolver that does not exist.
	IPaddress Named;
	Check (SDLNet_ResolveHost (&Named, "otra-maquina", 213) == -1,
	       "nombre sin DNS", "se rechaza en vez de colgarse",
	       SDLNet_GetError (), "cannot resolve host name");

	// Nothing is resolved, and that is visible: GetError says why.
	Check (strcmp (SDLNet_GetError (), "cannot resolve host name") == 0,
	       "GetError", "dice el motivo",
	       SDLNet_GetError (), "cannot resolve host name");
}

// ---------------------------------------------------------------------------
// A socket, a channel and a datagram
// ---------------------------------------------------------------------------
static void TestUdpRoundTrip (void)
{
	CNetSubSystem Net;
	CNetSubSystem::SetForTest (&Net);

	const u8 Local[4] = { 192, 168, 1, 50 };
	BareSDLNetSetLocalAddress (Local, 1000);

	UDPsocket pSocket = SDLNet_UDP_Open (0);	// ephemeral, like the client
	Check (pSocket != nullptr, "UDP_Open(0)", "abre un socket efimero",
	       nullptr, nullptr);

	IPaddress Server;
	SDLNet_ResolveHost (&Server, "192.168.1.77", 213);

	const int nChannel = SDLNet_UDP_Bind (pSocket, -1, &Server);
	Check (nChannel >= 0, "UDP_Bind(-1)", "devuelve un canal libre",
	       nullptr, nullptr);

	// A registration packet, as ipx.cpp builds it: big-endian fields.
	u8 Packet[64];
	memset (Packet, 0, sizeof Packet);
	SDLNet_Write16 (0xffff, Packet + 0);
	SDLNet_Write16 (sizeof Packet, Packet + 2);
	SDLNet_Write16 (0x0002, Packet + 14);

	UDPpacket Out;
	memset (&Out, 0, sizeof Out);
	Out.channel = nChannel;
	Out.data = Packet;
	Out.len = sizeof Packet;
	Out.maxlen = sizeof Packet;

	Check (SDLNet_UDP_Send (pSocket, nChannel, &Out) == 1,
	       "UDP_Send por canal", "envia y devuelve 1",
	       nullptr, nullptr);

	// What came out of the socket: the bytes, and WHO it went to.  Read through
	// the fake, which is the only way to see the other side without a card.
	Check (FakeSocketSentCount (static_cast<CSocket *> (BareSDLNetSocketHandle (pSocket))) == 1,
	       "un datagrama", "salio exactamente uno",
	       nullptr, nullptr);

	const CSocket::TPacket *pSent = FakeSocketSent (static_cast<CSocket *> (BareSDLNetSocketHandle (pSocket)), 0);
	Check (   pSent != nullptr
	       && pSent->Length == (int) sizeof Packet
	       && pSent->From[0] == 192 && pSent->From[1] == 168
	       && pSent->From[2] == 1 && pSent->From[3] == 77
	       && pSent->FromPort == 213,
	       "destino", "192.168.1.77:213, el del canal",
	       nullptr, nullptr);
	Check (   pSent != nullptr
	       && SDLNet_Read16 (pSent->Data + 0) == 0xffff
	       && SDLNet_Read16 (pSent->Data + 14) == 0x0002,
	       "bytes", "los que se escribieron, sin tocar",
	       nullptr, nullptr);

	// A reply from the server, delivered into the client's inbox by the test.
	const u8 From[4] = { 192, 168, 1, 77 };
	u8 In[32];
	memset (In, 0, sizeof In);
	SDLNet_Write16 (0x0002, In + 14);
	FakeSocketDeliver (static_cast<CSocket *> (BareSDLNetSocketHandle (pSocket)), In, sizeof In, From, 213);

	UDPpacket Received;
	memset (&Received, 0, sizeof Received);
	Received.data = Packet;			// reuse: capacity is what matters
	Received.maxlen = sizeof Packet;

	Check (SDLNet_UDP_Recv (pSocket, &Received) == 1,
	       "UDP_Recv", "lee el paquete que hay",
	       nullptr, nullptr);
	Check (Received.len == (int) sizeof In, "len", "el tamano recibido",
	       nullptr, nullptr);
	Check (   Received.address.host == 0x4D01A8C0u
	       && Received.address.port == 213,
	       "remitente", "192.168.1.77:213, el que lo mando",
	       nullptr, nullptr);
	Check (Received.channel == nChannel,
	       "canal del recibido", "el que estaba atado a ese remitente",
	       nullptr, nullptr);

	// And the fourth state that a blocking receive would never produce: empty.
	UDPpacket Nothing;
	memset (&Nothing, 0, sizeof Nothing);
	Nothing.data = Packet;
	Nothing.maxlen = sizeof Packet;

	Check (SDLNet_UDP_Recv (pSocket, &Nothing) == 0,
	       "UDP_Recv sin nada", "devuelve 0 y no espera",
	       nullptr, nullptr);

	// A send to a channel that does not exist must not go out as a broadcast or
	// to a stale address: it must fail, and say so.
	UDPpacket Bad;
	memset (&Bad, 0, sizeof Bad);
	Bad.channel = 6;
	Bad.data = Packet;
	Bad.len = 8;
	Bad.maxlen = sizeof Packet;

	Check (SDLNet_UDP_Send (pSocket, 6, &Bad) == 0
	       && strcmp (SDLNet_GetError (), "no such channel") == 0,
	       "canal inexistente", "no se envia nada, y dice por que",
	       SDLNet_GetError (), "no such channel");

	SDLNet_UDP_Close (pSocket);
}

// ---------------------------------------------------------------------------
// The binding the core's own API needs: a literal address in the packet, with
// channel -1.  ipxserver.cpp sends every packet that way.
// ---------------------------------------------------------------------------
static void TestSendWithAddressInPacket (void)
{
	CNetSubSystem Net;
	CNetSubSystem::SetForTest (&Net);

	const u8 Local[4] = { 192, 168, 1, 50 };
	BareSDLNetSetLocalAddress (Local, 213);

	UDPsocket pSocket = SDLNet_UDP_Open (213);	// the server side
	Check (pSocket != nullptr, "UDP_Open(213)", "abre en un puerto concreto",
	       nullptr, nullptr);

	IPaddress Client;
	SDLNet_ResolveHost (&Client, "192.168.1.52", 4400);

	u8 Data[16];
	memset (Data, 0xAA, sizeof Data);

	UDPpacket Packet;
	memset (&Packet, 0, sizeof Packet);
	Packet.channel = -1;
	Packet.data = Data;
	Packet.len = sizeof Data;
	Packet.maxlen = sizeof Data;
	Packet.address = Client;

	Check (SDLNet_UDP_Send (pSocket, -1, &Packet) == 1,
	       "UDP_Send(canal -1)", "usa la direccion del paquete",
	       nullptr, nullptr);

	const CSocket::TPacket *pSent = FakeSocketSent (static_cast<CSocket *> (BareSDLNetSocketHandle (pSocket)), 0);
	Check (   pSent != nullptr
	       && pSent->From[3] == 52 && pSent->FromPort == 4400,
	       "destino del paquete", "192.168.1.52:4400",
	       nullptr, nullptr);

	SDLNet_UDP_Close (pSocket);
}

// ---------------------------------------------------------------------------
// Without a stack, the layer refuses instead of pretending
// ---------------------------------------------------------------------------
static void TestNoStack (void)
{
	CNetSubSystem::SetForTest (nullptr);
	BareSDLNetSetLocalAddress (nullptr, 0);

	Check (SDLNet_Init () == -1
	       && strcmp (SDLNet_GetError (), "no network stack") == 0,
	       "sin red", "SDLNet_Init falla y lo dice",
	       SDLNet_GetError (), "no network stack");
	Check (SDLNet_UDP_Open (0) == nullptr,
	       "sin red", "UDP_Open devuelve NULL",
	       nullptr, nullptr);
	Check (SDLNet_ResolveHost (nullptr, "localhost", 213) == -1,
	       "sin red", "y resolver \"mi\" sin direccion falla",
	       SDLNet_GetError (), "null address");
}

// ---------------------------------------------------------------------------
// The serialisation helpers, which are most of the call sites
// ---------------------------------------------------------------------------
static void TestByteOrderHelpers (void)
{
	u8 Buffer[8];

	SDLNet_Write16 (0x1234, Buffer);
	Check (Buffer[0] == 0x12 && Buffer[1] == 0x34,
	       "Write16", "big-endian",
	       nullptr, nullptr);
	SDLNet_Write32 (0xDEADBEEF, Buffer);
	Check (   Buffer[0] == 0xDE && Buffer[1] == 0xAD
	       && Buffer[2] == 0xBE && Buffer[3] == 0xEF,
	       "Write32", "big-endian",
	       nullptr, nullptr);
	Check (SDLNet_Read16 (Buffer) == 0xDEAD,
	       "Read16", "lee big-endian",
	       nullptr, nullptr);
}

int main (void)
{
	printf ("sdlnet: la capa SDL_net sobre CSocket, sin placa\n");

	TestByteOrderHelpers ();
	TestHostByteOrder ();
	TestUdpRoundTrip ();
	TestSendWithAddressInPacket ();
	TestNoStack ();

	printf ("\n%s (%u fallos)\n", Errors == 0 ? "TODO BIEN" : "HAY FALLOS", Errors);

	return Errors == 0 ? 0 : 1;
}
