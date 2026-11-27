//
// net_fake.h - the helpers that let a test move packets through the stand-in
// sockets in net_fake.cpp.
//
#pragma once

#include <circle/net/in.h>
#include <circle/net/ipaddress.h>
#include <circle/net/socket.h>
#include <circle/net/netsubsystem.h>

void FakeSocketDeliver (CSocket *pSocket, const void *pData, unsigned nLength,
			const u8 Sender[4], u16 nSenderPort);
unsigned FakeSocketSentCount (const CSocket *pSocket);
const CSocket::TPacket *FakeSocketSent (const CSocket *pSocket, unsigned nIndex);
