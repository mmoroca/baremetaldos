#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <new>
#include <vector>
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using boolean = bool;
constexpr bool TRUE = true, FALSE = false;
constexpr unsigned USB_TIMEOUT_NONE = 0;
constexpr unsigned REQUEST_TO_ENDPOINT = 2, REQUEST_OUT = 0, CLEAR_FEATURE = 1, ENDPOINT_HALT = 0;
constexpr unsigned OpticalSectorSize = 2048;
constexpr const char *FromUmsd = "umsd";
constexpr unsigned LogError = 1, LogDebug = 2;
#define PACKED __attribute__((packed))
#define DMA_BUFFER(type, name, size) alignas(64) type name[size]
#define IS_CACHE_ALIGNED(p, n) false
#define HEAP_DMA30 std::nothrow
static u32 le2be32(u32 n) { return __builtin_bswap32(n); }
static u16 le2be16(u16 n) { return __builtin_bswap16(n); }
struct CLogger {
	static CLogger *Get() { static CLogger log; return &log; }
	template<typename... Args> void Write(Args...) {}
};
struct CTimer {
	static inline unsigned waits = 0;
	static CTimer *Get() { static CTimer timer; return &timer; }
	void MsDelay(unsigned n) { assert(n == 100); ++waits; }
};
struct CUSBEndpoint {
	unsigned number;
	unsigned GetNumber() const { return number; }
	void ResetPID() {}
};
enum TUSBError { USBErrorStall, USBErrorTimeout };
struct CUSBRequest {
	CUSBEndpoint *endpoint;
	void *buffer;
	unsigned length, result = 0;
	TUSBError error = USBErrorTimeout;
	CUSBRequest(CUSBEndpoint *ep, void *p, unsigned n) : endpoint(ep), buffer(p), length(n) {}
	TUSBError GetUSBError() const { return error; }
	unsigned GetResultLength() const { return result; }
};
#include "../../build/usb-cdrom-transport-types.inc"

struct CUSBHostController {
	u32 tag = 0, expected = 0, received = 0;
	u8 opcode = 0, key = 0, asc = 0;
	bool data = false, failed = false, halted = false;
	bool attention = false, empty = false, busy = false, timeout = false, statusStall = false;
	unsigned commands = 0, clears = 0, statuses = 0;
	int Transfer(CUSBEndpoint *, void *buffer, unsigned length, unsigned ms = 0) {
		assert(ms == USB_TIMEOUT_NONE && length == sizeof(TCBW));
		const auto &cbw = *static_cast<TCBW *>(buffer);
		assert(!halted);
		assert(cbw.bCBWCBLength == 12); // USBODE's ATAPI packet subclass
		tag = cbw.dCWBTag; expected = cbw.dCBWDataTransferLength;
		opcode = cbw.CBWCB[0]; data = expected != 0; failed = false; received = expected;
		if (opcode == 0x43) {
			assert(cbw.CBWCB[1] == 0 && cbw.CBWCB[6] == 0);
			assert((unsigned(cbw.CBWCB[7]) << 8 | cbw.CBWCB[8]) == expected);
			received = 20;
		}
		if (opcode == 0xBE) {
			assert(cbw.CBWCB[1] == 4 && cbw.CBWCB[9] == 0x10 && cbw.CBWCB[10] == 0);
			assert(expected == cbw.CBWCB[8] * 2352u);
		}
		++commands;
		if (opcode != SCSI_REQUEST_SENSE && (attention || empty || busy)) {
			failed = true;
			key = attention ? 6 : 2;
			asc = attention ? 0x28 : empty ? 0x3a : 4;
		}
		return length;
	}
	bool SubmitBlockingRequest(CUSBRequest *urb, unsigned ms = USB_TIMEOUT_NONE) {
		assert(ms == USB_TIMEOUT_NONE); // Pi 3 bulk endpoints reject timeout arguments
		if (timeout) { urb->error = USBErrorTimeout; return false; }
		if (data) {
			data = false;
			if (failed) {
				halted = true; urb->error = USBErrorStall; return false;
			}
			assert(urb->length == expected);
			std::memset(urb->buffer, 0, received);
			if (opcode == 0x43) {
				auto *toc = static_cast<u8 *>(urb->buffer);
				toc[1] = 18; toc[2] = 1; toc[3] = 1;
				toc[5] = 0x10; toc[6] = 1;
				toc[13] = 0x10; toc[14] = 0xAA; toc[19] = 100;
			}
			if (opcode == SCSI_REQUEST_SENSE) {
				auto *sense = static_cast<TSCSIRequestSenseResponse7x *>(urb->buffer);
				sense->ResponseCode = 0x70; sense->SenseKey = key; sense->AdditionalSenseCode = asc;
				attention = false;
			} else if (opcode == SCSI_OP_READ_CAPACITY10) {
				auto *cap = static_cast<TSCSIReadCapacityResponse *>(urb->buffer);
				cap->ReturnedLogicalBlockAddress = le2be32(359999);
				cap->BlockLengthInBytes = le2be32(2048);
			}
		} else {
			if (statusStall) {
				statusStall = false; halted = true; urb->error = USBErrorStall; return false;
			}
			assert(!halted && urb->length == sizeof(TCSW));
			auto *csw = static_cast<TCSW *>(urb->buffer);
			csw->dCSWSignature = CSWSIGNATURE; csw->dCSWTag = tag;
			csw->dCSWDataResidue = failed ? expected : expected - received;
			csw->bCSWStatus = failed ? CSWSTATUS_FAILED : CSWSTATUS_PASSED;
			++statuses;
		}
		urb->result = urb->length == sizeof(TCSW) ? urb->length : received;
		return true;
	}
	int ControlMessage(CUSBEndpoint *, unsigned, unsigned request, unsigned, unsigned,
			   void *, unsigned, unsigned ms = 0) {
		assert(request == CLEAR_FEATURE && ms == USB_TIMEOUT_NONE && halted);
		halted = false; ++clears; return 0;
	}
};
class CUSBBulkOnlyMassStorageDevice {
public:
	CUSBHostController host;
	CUSBEndpoint in {1}, out {2}, zero {0};
	CUSBEndpoint *m_pEndpointIn = &in, *m_pEndpointOut = &out;
	unsigned m_nCWBTag = 0, m_nBlockCount = 0, m_nOpticalMediaGeneration = 0;
	u32 m_nOpticalTOCHash = 0;
	bool m_bOpticalDevice = true, m_bOpticalMediaChanged = false;
	struct Descriptor { unsigned bInterfaceSubClass = 2; } descriptor;
	Descriptor *GetInterfaceDescriptor() { return &descriptor; }
	CUSBHostController *GetHost() { return &host; }
	CUSBEndpoint *GetEndpoint0() { return &zero; }
	boolean OpticalSense(u8 &, u8 &);
	boolean OpticalReady();
	int ReadOpticalTOC(void *, unsigned);
	boolean ReadOpticalAudio(void *, u32, unsigned);
	unsigned GetOpticalBlockCount();
	boolean ReadOpticalBlocks(void *, u32, unsigned);
	int OpticalTransfer(CUSBEndpoint *, void *, unsigned);
	boolean ClearOpticalHalt(CUSBEndpoint *, boolean);
	int Command(void *, size_t, void *, size_t, boolean);
};
#include "../../build/usb-cdrom-transport.inc"

int main() {
	CUSBBulkOnlyMassStorageDevice drive;
	std::vector<u8> sector(2048);
	assert(drive.GetOpticalBlockCount() == 360000);
	assert(drive.ReadOpticalBlocks(sector.data(), 16, 1));
	unsigned generation = drive.m_nOpticalMediaGeneration;
	drive.host.attention = true;
	assert(!drive.ReadOpticalBlocks(sector.data(), 16, 1));
	assert(drive.host.clears == 1 && !drive.host.attention);
	assert(drive.m_nOpticalMediaGeneration != generation);
	unsigned commands = drive.host.commands;
	assert(!drive.ReadOpticalBlocks(sector.data(), 16, 1)); // old mount stays invalid
	assert(drive.host.commands == commands);
	assert(drive.GetOpticalBlockCount() == 360000); // remount clears latch
	assert(drive.ReadOpticalBlocks(sector.data(), 16, 1));
	drive.host.attention = true;
	assert(drive.GetOpticalBlockCount() == 360000); // UA on TEST UNIT READY
	drive.host.empty = true;
	assert(drive.GetOpticalBlockCount() == 0);
	drive.host.empty = false;
	assert(drive.GetOpticalBlockCount() == 360000); // same-sized reinsertion
	drive.host.statusStall = true;
	assert(drive.GetOpticalBlockCount() == 360000);
	drive.host.busy = true;
	commands = drive.host.commands;
	assert(drive.GetOpticalBlockCount() == 0);
	assert(drive.host.commands - commands == 6); // three TUR/sense attempts
	drive.host.busy = false;
	assert(drive.GetOpticalBlockCount() == 360000);
	std::vector<u8> toc(804);
	assert(drive.ReadOpticalTOC(toc.data(), toc.size()) == 20);
	std::vector<u8> audio(8 * 2352);
	assert(drive.ReadOpticalAudio(audio.data(), 16, 8));
	assert(!drive.ReadOpticalAudio(audio.data(), 16, 9));
	drive.host.timeout = true;
	unsigned clears = drive.host.clears;
	commands = drive.host.commands;
	assert(!drive.ReadOpticalBlocks(sector.data(), 16, 1));
	assert(drive.host.commands == commands + 1);
	assert(drive.host.clears == clears); // no reset/control request after timeout
	std::puts("USB CD-ROM BOT stalls, sense, USB errors, UA, empty tray and remount checks passed");
}
