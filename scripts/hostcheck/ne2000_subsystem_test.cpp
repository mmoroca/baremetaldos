// Exercise the production initialization and polling paths with simulated layers.
#include <cassert>
#include <cstdio>
#include <vector>

using boolean = bool;
constexpr boolean TRUE = true;
constexpr boolean FALSE = false;
class CNetSubSystem;
struct CDHCPClient {
	static inline unsigned starts = 0;
	CDHCPClient (CNetSubSystem *, const char *) { ++starts; }
};
struct CNetTask {
	static inline std::vector<CNetTask *> tasks;
	explicit CNetTask (CNetSubSystem *) { tasks.push_back (this); }
};
struct CScheduler {
	static CScheduler *Get () { static CScheduler scheduler; return &scheduler; }
	void Yield () {}
};
struct Address { bool IsNull () const { return true; } };
struct Config {
	bool dhcp = true;
	Address ip;
	const Address *GetIPAddress () { return &ip; }
	void SetDHCP (bool enabled) { dhcp = enabled; }
};
struct Layer {
	unsigned polls = 0;
	bool guest = false;
	bool Initialize (bool = false) { return true; }
	bool IsRunning () const { return true; }
	void Process () { ++polls; }
	void AttachLayer (void *) {}
	void EnableGuestFrames () { guest = true; }
};
class CNetSubSystem {
public:
	static inline CNetSubSystem *s_pThis = nullptr;
	Config m_Config;
	Layer m_NetDevLayer, m_LinkLayer, m_NetworkLayer, m_TransportLayer;
	bool m_bUseDHCP = true, m_bGuestMode = false;
	CDHCPClient *m_pDHCPClient = nullptr;
	const char *m_Hostname = "test";
	CNetSubSystem () { s_pThis = this; }
	~CNetSubSystem () { delete m_pDHCPClient; s_pThis = nullptr; }
	bool Initialize (bool wait);
	bool InitializeGuest ();
	void Process ();
	bool IsRunning () { return true; }
};
#include "../../build/ne2000-subsystem.inc"

int main () {
	{
		CNetSubSystem guest;
		assert (guest.InitializeGuest ());
		assert (!guest.m_Config.dhcp && guest.m_LinkLayer.guest);
		for (unsigned i = 0; i < 10; ++i) guest.Process ();
		assert (CDHCPClient::starts == 0);
		assert (guest.m_NetDevLayer.polls == 10 && guest.m_LinkLayer.polls == 10);
		assert (guest.m_NetworkLayer.polls == 0 && guest.m_TransportLayer.polls == 0);
	}
	{
		CNetSubSystem normal;
		assert (normal.Initialize (FALSE));
		assert (normal.m_Config.dhcp && !normal.m_LinkLayer.guest);
		for (unsigned i = 0; i < 10; ++i) normal.Process ();
		assert (CDHCPClient::starts == 1);
		assert (normal.m_NetworkLayer.polls == 10 && normal.m_TransportLayer.polls == 10);
	}
	for (auto *task : CNetTask::tasks) delete task;
	std::puts ("NE2000 guest DHCP ownership and normal Circle network checks passed");
}
