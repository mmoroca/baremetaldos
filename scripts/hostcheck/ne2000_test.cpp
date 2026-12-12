#include <cassert>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../../src/dosbox-stub/ne2000.cpp"

static bool irq = false;
static PIC_EventHandler event = nullptr;
static std::vector<uint8_t> sent;
static unsigned sends = 0;

void BareLog(int, const char *) {}
void E_Exit(const char *, ...) { std::abort(); }
void PIC_ActivateIRQ(Bitu line) { assert(line == 3); irq = true; }
void PIC_DeActivateIRQ(Bitu line) { assert(line == 3); irq = false; }
void PIC_AddEvent(PIC_EventHandler handler, float, Bitu) { event = handler; }
void PIC_RemoveEvents(PIC_EventHandler) { event = nullptr; }
void TIMER_DelTickHandler(TIMER_TickHandler) {}
IO_ReadHandleObject::~IO_ReadHandleObject() {}
IO_WriteHandleObject::~IO_WriteHandleObject() {}
void BareNe2000Send(const uint8_t *packet, unsigned length) {
	sent.assign(packet, packet + length);
	++sends;
}
void BareNe2000Receive(void (*)(const uint8_t *, int)) {}

int main()
{
	bx_ne2k_c device;
	theNE2kDevice = &device;
	device.s.base_address = 0x300;
	device.s.base_irq = 3;
	const uint8_t mac[6] = {2, 0x12, 0x34, 0x56, 0x78, 0x9a};
	std::memcpy(device.s.physaddr, mac, 6);
	device.init();
	assert(dosbox_read(0x307, 1) & 0x80);
	// A packet driver's remote DMA probe reads the doubled station PROM.
	dosbox_write(0x300, 0x21, 1);
	dosbox_write(0x30e, 0x49, 1);
	dosbox_write(0x308, 0, 1);
	dosbox_write(0x309, 0, 1);
	dosbox_write(0x30a, 32, 1);
	dosbox_write(0x30b, 0, 1);
	dosbox_write(0x300, 0x0a, 1);
	for (unsigned i = 0; i < 6; ++i) assert(dosbox_read(0x310, 2) == mac[i] * 0x101u);

	// Configure page 0, then page 1, exactly as an NE2000 driver does.
	dosbox_write(0x300, 0x21, 1);
	dosbox_write(0x301, 0x46, 1);
	dosbox_write(0x302, 0x80, 1);
	dosbox_write(0x303, 0x46, 1);
	dosbox_write(0x30c, 0x04, 1); // broadcasts accepted
	dosbox_write(0x30d, 0, 1);
	dosbox_write(0x30f, 3, 1); // RX and TX interrupts
	dosbox_write(0x300, 0x61, 1);
	dosbox_write(0x307, 0x47, 1);
	dosbox_write(0x300, 0x22, 1);
	std::vector<uint8_t> frame(1514);
	for (unsigned i = 0; i < frame.size(); ++i) frame[i] = static_cast<uint8_t>(i);
	std::memcpy(frame.data(), mac, 6);
	device.rx_frame(frame.data(), frame.size());
	assert(irq && (dosbox_read(0x307, 1) & 1));
	assert(device.s.mem[0x704] == mac[0]);
	assert(std::memcmp(device.s.mem + 0x704, frame.data(), frame.size()) == 0);
	dosbox_write(0x307, 1, 1);
	assert(!irq);

	// Receive a full frame across the ring boundary without reading host FCS.
	device.s.curr_page = 0x7f;
	device.s.bound_ptr = 0x50;
	device.rx_frame(frame.data(), frame.size());
	assert(device.s.curr_page == 0x4b);
	assert(std::memcmp(device.s.mem + 0x3f04, frame.data(), 252) == 0);
	assert(std::memcmp(device.s.mem + 0x600, frame.data() + 252, 1262) == 0);
	dosbox_write(0x307, 1, 1);

	// Remote DMA writes a transmit frame, then TXP submits it and completes by IRQ.
	dosbox_write(0x308, 0, 1);
	dosbox_write(0x309, 0x40, 1);
	dosbox_write(0x30a, 60, 1);
	dosbox_write(0x30b, 0, 1);
	dosbox_write(0x300, 0x12, 1);
	for (unsigned i = 0; i < 60; i += 2)
		dosbox_write(0x310, frame[i] | (frame[i + 1] << 8), 2);
	dosbox_write(0x304, 0x40, 1);
	dosbox_write(0x305, 60, 1);
	dosbox_write(0x306, 0, 1);
	dosbox_write(0x300, 0x26, 1);
	assert(sent == std::vector<uint8_t>(frame.begin(), frame.begin() + 60));
	// Crynwr waits for CR.TXP before submitting the next frame. Reporting idle
	// while the completion event is pending lets it overwrite a busy sender.
	assert(dosbox_read(0x300, 1) & 4);
	dosbox_write(0x300, 0x22, 1); // ordinary commands must retain the busy bit
	assert(dosbox_read(0x300, 1) & 4);
	assert(event);
	event(0);
	assert(!(dosbox_read(0x300, 1) & 4));
	assert(dosbox_read(0x307, 1) & 2);
	assert(irq);
	dosbox_write(0x307, 0x7f, 1);
	// Repeat the driver's busy polling and interrupt masking for successive
	// frames, including a receive while TX completion is still pending.
	for (unsigned sequence = 0; sequence < 100; ++sequence) {
		dosbox_write(0x300, 0x26, 1);
		assert((dosbox_read(0x300, 1) & 4) && sends == sequence + 2);
		dosbox_write(0x300, 0x26, 1); // duplicate TXP must not submit twice
		assert(sends == sequence + 2);
		dosbox_write(0x30f, 0, 1);
		device.s.curr_page = 0x47;
		device.s.bound_ptr = 0x46;
		device.rx_frame(frame.data(), 98);
		event(0);
		assert(!irq && !(dosbox_read(0x300, 1) & 4));
		assert((dosbox_read(0x307, 1) & 3) == 3);
		dosbox_write(0x30f, 3, 1);
		assert(irq);
		dosbox_write(0x307, 2, 1); // RX remains pending after TX acknowledgement
		assert(irq);
		dosbox_write(0x307, 1, 1);
		assert(!irq);
	}
	// Guest-controlled DMA and ring limits must never escape adapter RAM.
	device.chipmem_write(BX_NE2K_MEMEND - 1, 0xffffffffu, 4);
	assert(device.chipmem_read(BX_NE2K_MEMEND - 1, 4) == 0xffffffffu);
	device.s.page_start = 1;
	device.rx_frame(frame.data(), frame.size());
	theNE2kDevice = nullptr;
	std::puts("NE2000 PROM, remote DMA, transmit, receive, wrap and IRQ checks passed");
}
