#include "bare_ne2000.h"
#include "bare_setup_cfg.h"
#include "bare_net.h"
#include "bare_env.h"

#include <circle/net/netsubsystem.h>
#include <wlan/bcm4343.h>
#include <wlan/hostap/wpa_supplicant/wpasupplicant.h>
#include <circle/sched/scheduler.h>
#include <circle/timer.h>

#include <cstring>
#include <memory>

namespace {
TNetDeviceType DeviceType = NetDeviceTypeEthernet;
std::unique_ptr<CBcm4343Device> Wireless;
std::unique_ptr<CNetSubSystem> Network;
std::unique_ptr<CWPASupplicant> Supplicant;
}

bool BareNe2000Requested ()
{
	std::vector<std::string> lines;
	if (!bare_setup::ReadFileLines ("SD:/dosbox/dosbox.conf", lines)) return false;
	std::string section;
	bool enabled = false;
	for (std::string line : lines)
	{
		line.erase (line.find_first_of ("#;") == std::string::npos
			    ? line.size () : line.find_first_of ("#;"));
		line = bare_setup::ToLowerCopy (bare_setup::TrimCopy (line));
		if (line.size () >= 2 && line.front () == '[' && line.back () == ']')
			section = bare_setup::TrimCopy (line.substr (1, line.size () - 2));
		const size_t equal = line.find ('=');
		if (section == "ne2000" && equal != std::string::npos
		    && bare_setup::TrimCopy (line.substr (0, equal)) == "ne2000")
			enabled = bare_setup::ParseBoolValue (bare_setup::TrimCopy (line.substr (equal + 1)), false);
	}
	return enabled;
}

bool BareNe2000NetworkInit ()
{
	DeviceType = BareNetDevice () == BARE_NET_DEVICE_WLAN
		     ? NetDeviceTypeWLAN : NetDeviceTypeEthernet;
	if (DeviceType == NetDeviceTypeWLAN)
	{
		Wireless = std::make_unique<CBcm4343Device> (BOOT_CONFIG_NET_WLAN_FIRMWARE);
		if (!Wireless->Initialize ())
		{
			Wireless.reset ();
			return false;
		}
	}

	Network = std::make_unique<CNetSubSystem> (
		nullptr, nullptr, nullptr, nullptr, DEFAULT_HOSTNAME, DeviceType);
	if (!Network->InitializeGuest ())
	{
		Network.reset ();
		return false;
	}

	// The network task owns receive processing. Wait only for device
	// discovery here, before hostap asks for the device's MAC address.
	for (unsigned attempt = 0; attempt < 300; ++attempt)
	{
		if (Network->GetNetDeviceLayer ()->GetMACAddress () != nullptr) break;
		CScheduler::Get ()->MsSleep (10);
	}
	if (Network->GetNetDeviceLayer ()->GetMACAddress () == nullptr)
	{
		// Its network task has started, so retain the subsystem until reboot.
		return false;
	}

	if (DeviceType == NetDeviceTypeWLAN)
	{
		Supplicant = std::make_unique<CWPASupplicant> (BOOT_CONFIG_NET_WLAN_CONF);
		if (!Supplicant->Initialize ()) return false;
		// Let hostap read its configuration before DOS starts using FatFs.
		const u64 start = BareMicros ();
		while (BareMicros () - start < BARE_NET_KICK_MS * 1000ULL)
			CScheduler::Get ()->Yield ();
	}
	return true;
}

bool BareNe2000Mac (uint8_t *mac)
{
	if (!Network || Network->GetNetDeviceLayer ()->GetMACAddress () == nullptr) return false;
	Network->GetNetDeviceLayer ()->GetMACAddress ()->CopyTo (mac);
	return true;
}

bool BareNe2000Active ()
{
	return Network != nullptr;
}

void BareNe2000Send (const uint8_t *packet, unsigned length)
{
	if (!Network || length < 14 || length > 1514) return;
	// Authentication is owned by hostap, including key renewal.
	if (packet[12] == 0x88 && packet[13] == 0x8e) return;
	// Use Circle's transmit queue, like hostap. Its network task checks device
	// readiness and owns driver calls. Calling SendFrame from a guest I/O
	// handler both dropped busy frames and let the WLAN driver yield midway
	// through an emulated OUT instruction. SendRaw copies the guest's bytes.
	Network->GetLinkLayer ()->SendRaw (packet, length);
}

void BareNe2000Receive (void (*receive) (const uint8_t *, int))
{
	if (!Network) return;
	for (unsigned count = 0; count < 32; ++count)
	{
		std::unique_ptr<CNetBuffer> buffer (Network->GetLinkLayer ()->ReceiveGuestFrame ());
		if (!buffer) break;
		const size_t length = buffer->GetLength ();
		if (length >= 14 && length <= 1514)
		{
			// The NE2000 receive ring includes Ethernet padding but excludes FCS.
			uint8_t packet[1514] = {};
			std::memcpy (packet, buffer->GetPtr (), length);
			receive (packet, static_cast<int> (length < 60 ? 60 : length));
		}
	}
}

const char *BareNe2000Status ()
{
	if (!Network) return "NE2000 unavailable";
	const bool ready = Network->GetNetDeviceLayer ()->IsRunning ();
	if (DeviceType == NetDeviceTypeWLAN)
		return ready ? "NE2000 Wi-Fi ready" : "NE2000 Wi-Fi joining";
	return ready ? "NE2000 Ethernet ready" : "NE2000 Ethernet link down";
}
