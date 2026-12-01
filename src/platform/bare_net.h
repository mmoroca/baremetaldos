//
// bare_net.h
//
// BM-DOS - network policy and formatting decisions that do not need Circle.
//
// by @mmoroca & arena.ai 2026  -  https://arena.ai
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Why this file is separate from kernel.cpp:
//
//   Circle's CNetSubSystem fixes its TNetDeviceType inside CNetDeviceLayer's
//   constructor (`m_DeviceType`, private, no setter).  Inheriting from
//   CStdlibAppNetwork therefore locked the device to Ethernet before SD:/
//   was even mounted, so WLAN associated over SDIO while CNetDeviceLayer
//   still pointed at Ethernet and dropped every EAPOL frame.
//
//   Instead, CKernel stays a CStdlibAppStdio and constructs CBcm4343Device,
//   CNetSubSystem and CWPASupplicant dynamically inside Initialize(), AFTER
//   mounting SD: and reading boot.conf / checking SD:/wpa_supplicant.conf.
//
//   Everything that can be decided without Circle headers lives here so
//   `make check-net` verifies it directly on the host.
//
#ifndef BM_DOS_BARE_NET_H
#define BM_DOS_BARE_NET_H

#include <circle/types.h>
#include "boot_config.h"

// Exact paths that circle-stdlib / hostap open through FatFs.
#ifndef BOOT_CONFIG_NET_WLAN_CONF
#define BOOT_CONFIG_NET_WLAN_CONF	"SD:/wpa_supplicant.conf"
#endif

#ifndef BOOT_CONFIG_NET_WLAN_FIRMWARE
#define BOOT_CONFIG_NET_WLAN_FIRMWARE	"SD:/firmware/"
#endif

// Match Circle's TNetDeviceType (include/circle/netdevice.h):
//   NetDeviceTypeEthernet = 0
//   NetDeviceTypeWLAN     = 1
#define BARE_NET_DEVICE_ETHERNET	0
#define BARE_NET_DEVICE_WLAN		1

/// \brief Choose Ethernet or WLAN from what is on the SD card.
///        SD:/wpa_supplicant.conf present -> WLAN (1); absent -> Ethernet (0).
int BareNetDevice (void);

/// \brief IPv4 address for CNetSubSystem, or nullptr for DHCP.
const u8 *BareNetIPAddress (const TBootConfig *pConfig);

/// \brief IPv4 netmask for CNetSubSystem, or nullptr for DHCP.
///        When boot.conf sets `ip =` without `netmask =`, returns 255.255.255.0
///        so CNetSubSystem never receives a null netmask in static-IP mode
///        (Circle's CNetSubSystem constructor calls m_Config.SetNetMask(pNetMask)
///        unconditionally whenever pIPAddress != 0).
const u8 *BareNetNetMask (const TBootConfig *pConfig);

/// \brief IPv4 default gateway for CNetSubSystem, or nullptr when unset / DHCP.
const u8 *BareNetGateway (const TBootConfig *pConfig);

/// \brief Brief cooperative kick after starting CNetSubSystem / CWPASupplicant.
///        Long enough for wpa_supplicant to read and close SD:/wpa_supplicant.conf
///        (~70 ms on Pi 4) before retro_load_game() touches FatFs, without
///        blocking boot on Wi-Fi scan/association or DHCP.
#define BARE_NET_KICK_MS		150

/// \brief Bounded boot wait for Ethernet link + DHCP, in milliseconds.
#define BARE_NET_WAIT_MS		3000

/// \brief Bounded boot wait for WLAN scan + association + 4-way handshake + DHCP.
#define BARE_NET_WLAN_WAIT_MS		25000

/// \brief Extra grace period once the physical link is up, waiting for a DHCP lease.
#define BARE_NET_DHCP_GRACE_MS		3000

#define BARE_NET_OFF			0	///< net = off in boot.conf
#define BARE_NET_READY			1	///< stack running, address available
#define BARE_NET_NOT_READY		2	///< bounded wait expired
#define BARE_NET_STARTING		3	///< bringing link / DHCP up in background

/// \brief Format the single boot-log status line for the network phase.
const char *BareNetDescribe (const TBootConfig *pConfig, unsigned nState,
			     const u8 *pAddress);

/// \brief Format the compact ASCII network field for the PetSis status panel.
///        Examples: "  net off", "  net ...", "  net DHCP...", "  net 192.168.5.66".
const char *BareNetPanel (boolean bEnabled, boolean bRunning, boolean bLinkUp,
			  const u8 *pAddress, boolean bStatic = FALSE);

#endif
