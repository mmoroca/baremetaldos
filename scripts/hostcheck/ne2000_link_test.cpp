// The generated include contains Circle's patched link-layer receive path.
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>

using u8 = uint8_t;
using u16 = uint16_t;
using boolean = bool;
constexpr boolean TRUE = true;
constexpr unsigned MAC_ADDRESS_SIZE = 6;
constexpr unsigned FRAME_BUFFER_SIZE = 1600;
constexpr unsigned ETH_MAX_LEN = 1514;
constexpr u16 ETH_PROT_IP = 0x800;
constexpr u16 ETH_PROT_ARP = 0x806;
constexpr u16 BE (u16 value) { return static_cast<u16> (value << 8 | value >> 8); }

class CMACAddress {
public:
	std::array<u8, 6> bytes {};
	explicit CMACAddress (const u8 *value) { std::memcpy (bytes.data (), value, 6); }
	CMACAddress () = default;
	bool operator!= (const CMACAddress &other) const { return bytes != other.bytes; }
	bool operator== (const CMACAddress &other) const { return bytes == other.bytes; }
	bool IsBroadcast () const { return bytes == std::array<u8, 6> {255,255,255,255,255,255}; }
	bool IsMulticast () const { return (bytes[0] & 1) != 0; }
};
struct TEthernetHeader { u8 MACReceiver[6]; u8 MACSender[6]; u16 nProtocolType; };
class CNetBuffer {
public:
	static inline unsigned live = 0;
	std::vector<u8> data;
	size_t offset = 0;
	explicit CNetBuffer (std::vector<u8> frame) : data (std::move (frame)) { ++live; }
	~CNetBuffer () { --live; }
	size_t GetLength () const { return data.size () - offset; }
	void *GetPtr () { return data.data () + offset; }
	void RemoveHeader (size_t size) { offset += size; }
	void SetPrivateData (const void *, size_t) {}
};
class CNetBufferQueue {
public:
	std::deque<CNetBuffer *> frames;
	~CNetBufferQueue () { while (auto *frame = Dequeue ()) delete frame; }
	void Enqueue (CNetBuffer *frame) { frames.push_back (frame); }
	unsigned GetNumEntries () const { return static_cast<unsigned> (frames.size ()); }
	CNetBuffer *Dequeue () {
		if (frames.empty ()) return nullptr;
		auto *frame = frames.front (); frames.pop_front (); return frame;
	}
};
class CNetDeviceLayer {
public:
	CMACAddress mac;
	CNetBufferQueue incoming;
	const CMACAddress *GetMACAddress () const { return &mac; }
	CNetBuffer *Receive () { return incoming.Dequeue (); }
};
struct CARPHandler { void Process () {} };
class CLinkLayer {
public:
	CNetDeviceLayer *m_pNetDevLayer;
	CARPHandler *m_pARPHandler;
	bool m_bGuestFrames = false;
	CNetBufferQueue m_GuestRxQueue, m_IPRxQueue, m_ARPRxQueue, m_RawRxQueue;
	u16 m_nRawProtocolType = BE (0x888e);
	static constexpr unsigned MaxGroups = 8;
	unsigned m_nMulticastUseCounter[MaxGroups] {};
	CMACAddress m_MulticastGroup[MaxGroups];
	void Process ();
	void EnableGuestFrames ();
	CNetBuffer *ReceiveGuestFrame ();
};
#include "../../build/ne2000-link.inc"

static void Inject (CNetDeviceLayer &device, u16 protocol, unsigned size = 60) {
	std::vector<u8> frame (size, 0);
	if (size >= 14) {
		std::memcpy (frame.data (), device.mac.bytes.data (), 6);
		frame[12] = static_cast<u8> (protocol >> 8);
		frame[13] = static_cast<u8> (protocol);
	}
	device.incoming.Enqueue (new CNetBuffer (std::move (frame)));
}
int main () {
	{
		CNetDeviceLayer device;
		CARPHandler arp;
		CLinkLayer link;
		link.m_pNetDevLayer = &device;
		link.m_pARPHandler = &arp;
		link.EnableGuestFrames ();
		Inject (device, ETH_PROT_IP);
		Inject (device, ETH_PROT_ARP);
		Inject (device, 0x888e);
		Inject (device, 0x8137); // Other guest protocols remain Ethernet frames.
		Inject (device, ETH_PROT_IP, 10);
		Inject (device, ETH_PROT_IP, 1515);
		link.Process ();
		assert (link.m_GuestRxQueue.GetNumEntries () == 3);
		assert (link.m_RawRxQueue.GetNumEntries () == 1); // EAPOL remains with hostap.
		assert (link.m_IPRxQueue.GetNumEntries () == 0);
		assert (link.m_ARPRxQueue.GetNumEntries () == 0);
		auto *frame = link.ReceiveGuestFrame ();
		assert (frame && frame->GetLength () == 60 && frame->offset == 0);
		delete frame;
		for (unsigned i = 0; i < 100; ++i) Inject (device, ETH_PROT_IP);
		link.Process ();
		assert (link.m_GuestRxQueue.GetNumEntries () == 32);
		// WPA renewals must still reach hostap with a full guest queue.
		Inject (device, 0x888e);
		link.Process ();
		assert (link.m_RawRxQueue.GetNumEntries () == 2);
	}
	assert (CNetBuffer::live == 0);
	{
		CNetDeviceLayer device;
		CARPHandler arp;
		CLinkLayer link;
		link.m_pNetDevLayer = &device;
		link.m_pARPHandler = &arp;
		Inject (device, ETH_PROT_IP);
		Inject (device, ETH_PROT_ARP);
		Inject (device, 0x888e);
		link.Process ();
		assert (link.m_GuestRxQueue.GetNumEntries () == 0);
		assert (link.m_IPRxQueue.GetNumEntries () == 1);
		assert (link.m_ARPRxQueue.GetNumEntries () == 1);
		assert (link.m_RawRxQueue.GetNumEntries () == 1);
	}
	assert (CNetBuffer::live == 0);
	std::puts ("NE2000 frame routing, WPA isolation, queue limits and normal network checks passed");
}
