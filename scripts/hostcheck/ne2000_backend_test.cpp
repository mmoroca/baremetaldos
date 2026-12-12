// Exercise the actual platform send/receive functions with a queued device.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <vector>

class CNetBuffer {
public:
	std::vector<uint8_t> bytes;
	explicit CNetBuffer (std::vector<uint8_t> packet) : bytes (std::move (packet)) {}
	size_t GetLength () const { return bytes.size (); }
	void *GetPtr () { return bytes.data (); }
};
class LinkLayer {
public:
	std::deque<std::vector<uint8_t>> outgoing, incoming;
	bool SendRaw (const void *packet, unsigned length) {
		const auto *bytes = static_cast<const uint8_t *> (packet);
		outgoing.emplace_back (bytes, bytes + length);
		return true;
	}
	CNetBuffer *ReceiveGuestFrame () {
		if (incoming.empty ()) return nullptr;
		auto *buffer = new CNetBuffer (std::move (incoming.front ()));
		incoming.pop_front ();
		return buffer;
	}
};
struct NetSystem {
	LinkLayer link;
	LinkLayer *GetLinkLayer () { return &link; }
};
static std::unique_ptr<NetSystem> Network;
#include "../../build/ne2000-backend.inc"

static std::vector<std::vector<uint8_t>> received;
static void Receive (const uint8_t *packet, int length) {
	received.emplace_back (packet, packet + length);
}
int main () {
	std::vector<uint8_t> packet (60, 0x55);
	packet[12] = 8; packet[13] = 0;
	BareNe2000Send (packet.data (), packet.size ()); // unavailable interface
	Network = std::make_unique<NetSystem> ();
	// Submission queues a copy without calling the device from guest context.
	// A busy adapter can drain this later, without discarding the guest frame.
	for (unsigned i = 0; i < 100; ++i) {
		packet[20] = static_cast<uint8_t> (i);
		BareNe2000Send (packet.data (), packet.size ());
	}
	assert (Network->link.outgoing.size () == 100);
	for (unsigned i = 0; i < 100; ++i)
		assert (Network->link.outgoing[i][20] == i);
	packet[12] = 0x88; packet[13] = 0x8e;
	BareNe2000Send (packet.data (), packet.size ()); // EAPOL remains host-owned
	BareNe2000Send (packet.data (), 13);
	BareNe2000Send (packet.data (), 1515);
	assert (Network->link.outgoing.size () == 100);
	Network->link.incoming.push_back (std::vector<uint8_t> (42, 0x11)); // ARP
	Network->link.incoming.push_back (std::vector<uint8_t> (342, 0x22)); // DHCP
	Network->link.incoming.push_back (std::vector<uint8_t> (98, 0x33)); // ping
	Network->link.incoming.push_back (std::vector<uint8_t> (13));
	Network->link.incoming.push_back (std::vector<uint8_t> (1515));
	BareNe2000Receive (Receive);
	assert (received.size () == 3 && received[0].size () == 60);
	for (unsigned i = 0; i < 60; ++i) assert (received[0][i] == (i < 42 ? 0x11 : 0));
	assert (received[1] == std::vector<uint8_t> (342, 0x22));
	assert (received[2] == std::vector<uint8_t> (98, 0x33));
	std::puts ("NE2000 queued transmit, frame ownership, padding and receive checks passed");
}
