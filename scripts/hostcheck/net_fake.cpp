//
// net_fake.cpp - a network that is only a queue in memory, for `make check-sdlnet`.
//
// It implements the Circle surface that src/platform/bare_sdlnet.cpp uses
// (CSocket, CIPAddress, CNetSubSystem) with the same signatures as the real
// headers.  Packets are not carried anywhere: each sender keeps them in its own
// inbox, and the check moves them from one socket to another explicitly, so that
// "who sent this" is a fact the test controls and not a guess.
//
#include "net_fake.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// CIPAddress
// ---------------------------------------------------------------------------

CIPAddress::CIPAddress (void)
{
	memset (m_Address, 0, sizeof m_Address);
}

CIPAddress::CIPAddress (const u8 *pAddress)
{
	Set (pAddress);
}

CIPAddress::CIPAddress (const CIPAddress &rAddress)
{
	memcpy (m_Address, rAddress.m_Address, sizeof m_Address);
}

CIPAddress::~CIPAddress (void)
{
}

boolean CIPAddress::operator== (const CIPAddress &rAddress2) const
{
	return memcmp (m_Address, rAddress2.m_Address, sizeof m_Address) == 0 ? TRUE : FALSE;
}

boolean CIPAddress::operator== (const u8 *pAddress2) const
{
	return memcmp (m_Address, pAddress2, sizeof m_Address) == 0 ? TRUE : FALSE;
}

void CIPAddress::Set (const u8 *pAddress)
{
	if (pAddress != nullptr)
	{
		memcpy (m_Address, pAddress, sizeof m_Address);
	}
	else
	{
		memset (m_Address, 0, sizeof m_Address);
	}
}

const u8 *CIPAddress::Get (void) const
{
	return m_Address;
}

void CIPAddress::CopyTo (u8 *pBuffer) const
{
	if (pBuffer != nullptr)
	{
		memcpy (pBuffer, m_Address, sizeof m_Address);
	}
}

boolean CIPAddress::IsSet (void) const
{
	for (unsigned i = 0; i < sizeof m_Address; i++)
	{
		if (m_Address[i] != 0)
		{
			return TRUE;
		}
	}

	return FALSE;
}

boolean CIPAddress::IsNull (void) const
{
	return IsSet () ? FALSE : TRUE;
}

// ---------------------------------------------------------------------------
// CNetSubSystem: only its existence matters here
// ---------------------------------------------------------------------------

static CNetSubSystem *s_pNetForTest = nullptr;

CNetSubSystem *CNetSubSystem::Get (void)
{
	return s_pNetForTest;
}

void CNetSubSystem::SetForTest (CNetSubSystem *pThis)
{
	s_pNetForTest = pThis;
}

// ---------------------------------------------------------------------------
// CSocket: one inbox per socket, filled by the test
// ---------------------------------------------------------------------------

CSocket::CSocket (CNetSubSystem *pNetSubSystem, int nProtocol)
:	m_nProtocol (nProtocol),
	m_nPort (0),
	m_bBroadcast (FALSE),
	m_nInbox (0),
	m_nSent (0)
{
	(void) pNetSubSystem;
}

CSocket::~CSocket (void)
{
}

int CSocket::Bind (u16 nOwnPort)
{
	m_nPort = nOwnPort;

	return 0;
}

int CSocket::Send (const void *pBuffer, unsigned nLength, int nFlags)
{
	// Not used by the layer (it always uses SendTo, which carries the
	// destination).  Kept so that the signature matches Circle's.
	(void) pBuffer; (void) nLength; (void) nFlags;

	return -1;
}

int CSocket::Receive (void *pBuffer, unsigned nLength, int nFlags)
{
	(void) pBuffer; (void) nLength; (void) nFlags;

	return -1;
}

int CSocket::SendTo (const void *pBuffer, unsigned nLength, int nFlags,
		     const CIPAddress &rForeignIP, u16 nForeignPort)
{
	(void) nFlags;

	// The layer's sends are recorded here so the check can ask "what came out of
	// this socket, to whom": a send that silently goes to the wrong address is
	// the failure mode this test exists to catch.
	if (m_nSent >= MaxSent)
	{
		return -1;
	}

	if (nLength > sizeof m_Sent[0].Data)
	{
		return -1;
	}

	m_Sent[m_nSent].Length = (int) nLength;
	memcpy (m_Sent[m_nSent].Data, pBuffer, nLength);
	memcpy (m_Sent[m_nSent].From, rForeignIP.Get (), 4);	// the destination
	m_Sent[m_nSent].FromPort = nForeignPort;

	m_nSent++;

	return (int) nLength;
}

int CSocket::ReceiveFrom (void *pBuffer, unsigned nLength, int nFlags,
			  CIPAddress *pForeignIP, u16 *pForeignPort)
{
	(void) nFlags;

	if (m_nInbox == 0)
	{
		// "Nothing there" - the answer MSG_DONTWAIT must give, and the one a
		// blocking receive would never give.
		return 0;
	}

	TPacket &rPacket = m_Inbox[0];

	int nLength2 = rPacket.Length;
	if ((unsigned) nLength2 > nLength)
	{
		nLength2 = (int) nLength;			// truncated, like a socket would
	}

	memcpy (pBuffer, rPacket.Data, (size_t) nLength2);

	if (pForeignIP != nullptr)
	{
		pForeignIP->Set (rPacket.From);
	}

	if (pForeignPort != nullptr)
	{
		*pForeignPort = rPacket.FromPort;
	}

	// Shift the queue down.
	for (unsigned i = 1; i < m_nInbox; i++)
	{
		m_Inbox[i - 1] = m_Inbox[i];
	}
	m_nInbox--;

	return nLength2;
}

int CSocket::SetOptionBroadcast (boolean bAllowed)
{
	m_bBroadcast = bAllowed;

	return 0;
}

// ---------------------------------------------------------------------------
// Test helpers
// ---------------------------------------------------------------------------

void FakeSocketDeliver (CSocket *pSocket, const void *pData, unsigned nLength,
			const u8 Sender[4], u16 nSenderPort)
{
	if (pSocket == nullptr || pSocket->m_nInbox >= CSocket::MaxInbox)
	{
		return;
	}

	CSocket::TPacket &rPacket = pSocket->m_Inbox[pSocket->m_nInbox];

	if (nLength > sizeof rPacket.Data)
	{
		nLength = sizeof rPacket.Data;
	}

	rPacket.Length = (int) nLength;
	memcpy (rPacket.Data, pData, nLength);
	memcpy (rPacket.From, Sender, 4);
	rPacket.FromPort = nSenderPort;

	pSocket->m_nInbox++;
}

unsigned FakeSocketSentCount (const CSocket *pSocket)
{
	return pSocket != nullptr ? pSocket->m_nSent : 0;
}

const CSocket::TPacket *FakeSocketSent (const CSocket *pSocket, unsigned nIndex)
{
	if (pSocket == nullptr || nIndex >= pSocket->m_nSent)
	{
		return nullptr;
	}

	return &pSocket->m_Sent[nIndex];
}
