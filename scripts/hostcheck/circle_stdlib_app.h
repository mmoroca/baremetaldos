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

// Circle: include/circle/netdevice.h.  Los dos valores que el port puede pedir;
// NetDeviceTypeAny (2) existe en Circle y no se usa aqui a proposito: elegir
// "cualquiera" es dejar que la tarjeta decida, y esta ronda decide con una regla
// que se puede leer (ver src/platform/bare_net.h).
enum TNetDeviceType { NetDeviceTypeEthernet, NetDeviceTypeWLAN };

// Al final del fichero hay una definicion; aqui la declaracion es suficiente
// porque el tipo se usa en una clase que se declara antes.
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

// ---------------------------------------------------------------------------
// .83: CStdlibAppNetwork, la clase base que trae la red.
// ---------------------------------------------------------------------------
//
// Esto no es la red: es la forma que tiene en circle-stdlib la clase de la que
// ahora hereda CKernel, para que `make check-kernel` siga compilando main.cpp y
// kernel.cpp en el host.  Las firmas estan copiadas de
// circle-stdlib/include/circle_stdlib_app.h, no inventadas:
//
//   CStdlibAppNetwork (const char *kernel, const char *pPartitionName,
//                      const u8 *pIPAddress, const u8 *pNetMask,
//                      const u8 *pDefaultGateway, const u8 *pDNSServer,
//                      TNetDeviceType DeviceType)
//   virtual bool InitializeNoWaitForActivate (void)
//   virtual bool Initialize (void)              // espera sin limite; el port
//                                              // usa la de arriba y espera el
//                                              // mismo, con limite, en kernel.cpp
//
// El constructor del stand-in toma los mismos argumentos y no hace nada con
// ellos.  Si kernel.cpp se equivoca en el numero o el tipo de un argumento, esta
// cabecera lo dice en dos segundos en vez de en una compilacion cruzada.
//
// Lo que este stand-in NO puede comprobar, y hay que decirlo: que Circle acepte
// los valores.  Eso es la placa.
class CIPAddress {
public:
	void CopyTo (u8 *pBuffer) const { for (unsigned i = 0; i < 4; i++) pBuffer[i] = 0; }
};

// El stand-in del stack.  Guarda lo que se le pone y lo cuenta, porque lo que
// kernel.cpp TIENE que hacer - pasarle a Circle las direcciones de boot.conf - no
// se ve en ningun otro sitio: `make check-net` comprueba los valores que salen de
// bare_net.cpp, y esto comprueba que llegan.  Antes de .83d este fichero solo
// declaraba los metodos con cuerpo vacio, y por eso un `ip=` que se parseaba, se
// validaba y no se aplicaba nunca pasaba todos los tests.
class CNetConfig {
public:
	const CIPAddress *GetIPAddress (void) const { return &mAddress; }
	// Cuantas veces se llamo a cada Set*.  Se define en el .cpp que incluye esta
	// cabecera (kernel.cpp y main.cpp compilan cada uno su copia; el contador es
	// de un solo fichero, y solo lo mira quien lo define).
	inline static unsigned s_nCalls = 0;

	void SetIPAddress (const u8 *p) { s_nCalls++; for (unsigned i = 0; i < 4; i++) m_IP[i] = p[i]; }
	void SetNetMask (const u8 *p) { s_nCalls++; for (unsigned i = 0; i < 4; i++) m_Mask[i] = p[i]; }
	void SetDefaultGateway (const u8 *p) { s_nCalls++; for (unsigned i = 0; i < 4; i++) m_GW[i] = p[i]; }

	unsigned char m_IP[4], m_Mask[4], m_GW[4];
private:
	CIPAddress mAddress;
};

// Circle: include/circle/net/netdevlayer.h.  One method is all the port uses,
// and it has to be the right one: IsRunning() is "device found AND link up", which
// is a different question from CNetSubSystem::IsRunning() ("DHCP bound"), and .85b
// is the round that needed to tell them apart in the log.
class CNetDeviceLayer
{
public:
	boolean IsRunning (void) const { return TRUE; }
};

class CNetSubSystem {
public:
	CNetSubSystem (const u8 * = nullptr, const u8 * = nullptr,
		       const u8 * = nullptr, const u8 * = nullptr,
		       const char * = nullptr,
		       TNetDeviceType = NetDeviceTypeEthernet) {}
	CNetConfig *GetConfig (void) { return &mConfig; }
	// Real signature (Circle: include/circle/net/netsubsystem.h): the layer the
	// kernel asks when it needs to know whether the *link* is up as opposed to
	// whether DHCP finished.  Present here because kernel.cpp calls it to say
	// where the boot's bounded wait stopped (.85b).
	CNetDeviceLayer *GetNetDeviceLayer (void) { return &mDeviceLayer; }
	boolean Initialize (boolean) { return TRUE; }
	boolean IsRunning (void) { return TRUE; }
	void Process (void) {}
	
private:
	CNetConfig mConfig;
	CNetDeviceLayer mDeviceLayer;
};

// circle-stdlib: include/circle_glue.h.  Real signature, taken from the header:
//     void CGlueNetworkInit (CNetSubSystem& rNetwork);
// It is declared here because kernel.cpp calls it - and the fact that it is
// declared at all is the point: until .83d nothing in this port called it, so
// the stand-in did not have it, and `make check-kernel` had nothing to say.
inline void CGlueNetworkInit (CNetSubSystem &) {}

// Los dos objetos de WLAN, con su firma real (Circle: addon/wlan/bcm4343.h y
// addon/wlan/hostap/wpa_supplicant/wpasupplicant.h).  Se declaran para que
// kernel.cpp los nombre bien; el stand-in no arranca nada.
/// The connected-provider signature, from addon/wlan/bcm4343.h (Circle
/// 7a81e1b4): `typedef boolean TBcm4343ConnectedProvider (void);` - a plain
/// function pointer, which is why a `static boolean IsConnected(void)` can be
/// handed over directly.
typedef boolean TBcm4343ConnectedProvider (void);

class CBcm4343Device {
public:
	CBcm4343Device (const char * = nullptr) {}
	boolean Initialize (void) { return TRUE; }
	// Named here because kernel.cpp calls it.  Leaving it out would not make a
	// wrong call compile: it would make the *right* call unbuildable, and the
	// stand-in's job is to have the real signature, not the convenient one.
	void RegisterConnectedProvider (TBcm4343ConnectedProvider *) {}
};

class CWPASupplicant {
public:
	CWPASupplicant (const char * = nullptr) {}
	boolean Initialize (void) { return TRUE; }
	// hostap@966cab4a, wpa_supplicant/wpasupplicant.h:29.
	static boolean IsConnected (void) { return FALSE; }
};

class CStdlibAppNetwork : public CStdlibAppStdio {
public:
	CStdlibAppNetwork (const char *pName,
			   const char *pPartitionName = "SD:",
			   const u8 *pIPAddress = nullptr,
			   const u8 *pNetMask = nullptr,
			   const u8 *pDefaultGateway = nullptr,
			   const u8 *pDNSServer = nullptr,
			   TNetDeviceType DeviceType = NetDeviceTypeEthernet)
	 : CStdlibAppStdio (pName)
	{
		// Los argumentos existen para que el compilador compruebe la llamada;
		// aqui no se usan, y -Werror lo dice.  Nombrarlos es la forma de decir
		// "sin usar a proposito" que no silencia el resto de la cabecera.
		(void) pPartitionName;
		(void) pIPAddress;
		(void) pNetMask;
		(void) pDefaultGateway;
		(void) pDNSServer;
		(void) DeviceType;
	}
	virtual bool InitializeNoWaitForActivate (void) { return true; }
	virtual bool Initialize (void) override { return true; }
protected:
	// Los dos nombres de circle-stdlib que kernel.cpp escribe.  mNet es un
	// juguete (el CNetSubSystem de arriba), no la cascada real de la placa: lo
	// que este fichero comprueba es que kernel.cpp los nombre y los llame bien,
	// no que Circle funcione.
	TNetDeviceType mDeviceType;
	CNetSubSystem mNet;
	CBcm4343Device mWLAN;
	CWPASupplicant mWPASupplicant;
};

// ---------------------------------------------------------------------------
// .83: las piezas de red que kernel.cpp nombra para arrancarla.
// ---------------------------------------------------------------------------
//
// Esto NO es la red: es la forma que tienen en circle-stdlib las tres cosas que
// kernel.cpp tendría que nombrar para arrancarla, para que el compilador del
// host pueda decir algo cuando el código esté escrito.
//
// Se declaran aquí y no en un fichero aparte porque la cabecera de verdad
// (circle_stdlib_app.h de circle-stdlib) las declara juntas: si mañana este
// código pasa a usarlas, la diferencia entre este fichero y el de verdad es lo
// que hay que mirar, y tenerlas al lado hace esa comparación de una ojeada.
//
// Firmas copiadas de circle-stdlib (include/circle/net/netconfig.h,
// include/circle_stdlib_app.h), no inventadas:
//   CNetSubSystem::GetConfig()->SetIPAddress(const u8 *)
//   CNetSubSystem::GetConfig()->SetNetMask(const u8 *)
//   CNetSubSystem::GetConfig()->SetDefaultGateway(const u8 *)
// Circle: include/circle/net/ipaddress.h.  Solo CopyTo(), que es lo que
// kernel.cpp usa para leer la direccion que el stack acabo poniendo.
