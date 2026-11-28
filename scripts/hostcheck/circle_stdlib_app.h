//
// circle_stdlib_app.h - a stand-in for circle-stdlib, so that kernel.cpp can be
// compiled on the host.
//
// `make check-platform` covers src/platform/, which needs little from Circle.
// kernel.cpp is the other half, and it is the file where a mistake costs a
// five-minute cross build to find - the .54 round lost an hour to calling
// CKernel::Report() from a free function, which this catches in two seconds.
//
// It declares ONLY what kernel.cpp uses today: the base class, its logger, the
// scheduler, the interrupt system and the shutdown enum.  It is not a faithful
// copy and it is not meant to be - the values do not even have to be right,
// because nothing here is executed.  If kernel.cpp starts using something else
// from circle-stdlib, this file grows one line and `make check-kernel` says so
// by failing to compile.
//
// See scripts/hostcheck/check-kernel.sh.
//
#pragma once
#include <circle/types.h>
#include <circle/bcmframebuffer.h>
#include <circle/logger.h>
#include <circle/sched/scheduler.h>
#include <cstring>
static const char *const KernelName = "dosbox";
class CInterruptSystem {};
// main.cpp returns these to Circle's startup code, which turns them into
// halt()/reboot().  Values do not matter here - nothing runs.
#define EXIT_HALT		0
#define EXIT_REBOOT		1

class CStdlibApp {
public:
	enum TShutdownMode { ShutdownNone, ShutdownHalt, ShutdownReboot };
public:
	CStdlibApp (const char *pName) : mName (pName) {}
	virtual ~CStdlibApp (void) {}
	virtual bool Initialize (void) { return true; }
	virtual TShutdownMode Run (void) { return ShutdownHalt; }
	virtual void Cleanup (void) {}
	const char *GetKernelName (void) const { return mName; }
protected:
	const char *mName;
	CInterruptSystem mInterrupt;
};
// .68: the real CStdlibAppStdio inherits from CStdlibAppScreen, which owns the
// CScreenDevice the logger is pointed at.  The port now reaches for that member
// (CKernel::TakeOverDisplay resizes it and re-points the logger away from it),
// so the stand-in has to have it too - with the same name and the same shape,
// or a typo in kernel.cpp would be caught by the cross build instead of here.
class CScreenDevice {
public:
	CScreenDevice (unsigned nWidth, unsigned nHeight) : m_nWidth (nWidth), m_nHeight (nHeight) {}
	// .72: CKernel::Initialize() compares the console's physical mode against
	// boot.conf before creating a second frame buffer - a runtime mode change is
	// what Circle documents as unreliable, and it is the suspected cause of the
	// garbage.  The stand-in has to offer the same accessor, or a typo in
	// kernel.cpp would only be caught by the cross build.
	CBcmFrameBuffer *GetFrameBuffer (void) { return nullptr; }
	boolean Initialize (void) { return true; }
	boolean Resize (unsigned nWidth, unsigned nHeight) { m_nWidth = nWidth; m_nHeight = nHeight; return true; }
	unsigned GetWidth (void) const { return m_nWidth; }
	unsigned GetHeight (void) const { return m_nHeight; }
private:
	unsigned m_nWidth;
	unsigned m_nHeight;
};

class CStdlibAppStdio : public CStdlibApp {
public:
	CStdlibAppStdio (const char *pName) : CStdlibApp (pName), mScreen (0, 0) {}
	CScreenDevice mScreen;
};

// Minimal network stand-ins for Phase 1 dynamic network bring-up in kernel.cpp.
enum TNetDeviceType { NetDeviceTypeEthernet = 0, NetDeviceTypeWLAN = 1, NetDeviceTypeAny = 2 };
#define DEFAULT_HOSTNAME "raspberrypi"

class CIPAddress {
public:
	void CopyTo (u8 *pBuffer) const { if (pBuffer != nullptr) { pBuffer[0] = pBuffer[1] = pBuffer[2] = pBuffer[3] = 0; } }
};

class CNetConfig {
public:
	const CIPAddress *GetIPAddress (void) const { return &m_IP; }
private:
	CIPAddress m_IP;
};

class CNetDeviceLayer {
public:
	boolean IsRunning (void) const { return FALSE; }
};

class CNetSubSystem {
public:
	CNetSubSystem (const u8 *pIP = 0, const u8 *pMask = 0, const u8 *pGW = 0,
		       const u8 *pDNS = 0, const char *pHost = DEFAULT_HOSTNAME,
		       TNetDeviceType DeviceType = NetDeviceTypeEthernet)
	{
		(void) pIP; (void) pMask; (void) pGW; (void) pDNS; (void) pHost; (void) DeviceType;
	}
	boolean Initialize (boolean bWaitForActivate = TRUE) { (void) bWaitForActivate; return TRUE; }
	boolean IsRunning (void) const { return FALSE; }
	CNetConfig *GetConfig (void) { return &m_Config; }
	CNetDeviceLayer *GetNetDeviceLayer (void) { return &m_DevLayer; }
private:
	CNetConfig m_Config;
	CNetDeviceLayer m_DevLayer;
};

class CBcm4343Device {
public:
	explicit CBcm4343Device (const char *pFirmwarePath) { (void) pFirmwarePath; }
	boolean Initialize (void) { return TRUE; }
};

class CWPASupplicant {
public:
	explicit CWPASupplicant (const char *pConfigFile) { (void) pConfigFile; }
	boolean Initialize (void) { return TRUE; }
};

static inline void CGlueNetworkInit (CNetSubSystem &rNet) { (void) rNet; }
