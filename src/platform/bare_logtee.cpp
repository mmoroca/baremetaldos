//
// bare_logtee.cpp
//
// BM-DOS - see bare_logtee.h for why, and for what is deliberately not here.
//
// Compiled by the cross build (through bare_time.cpp) and by `make check-logtee`
// on the host, where the buffering and the flush policy are what gets checked: the
// failure this prevents is a log that stops in the middle of a sentence because
// the file was written once at the end and never got there.
//
#include "bare_logtee.h"

#include <string.h>

// BARE_LOG_FLUSH_MS (2 s) is in the header: the test asserts the edge.
// The interval is not a setting on purpose - a log whose timing changes per card
// is not a measurement anybody can compare.

CBareLogFile::CBareLogFile (TBareLogFileSink *pFile)
:	m_pFile (pFile),
	m_nUsed (0),
	m_nLastFlushMillis (0),
	m_bFlushedOnce (FALSE),
	m_nLinesLost (0),
	m_bFileHealthy (TRUE)
{
}

CBareLogFile::~CBareLogFile (void)
{
	FlushNow ();
}

void CBareLogFile::Write (const void *pBuffer, size_t nCount, u32 nNowMillis)
{
	if (pBuffer == 0 || nCount == 0)
	{
		return;
	}

	if (m_pFile == 0)
	{
		return;
	}

	if (!m_bFlushedOnce)
	{
		m_nLastFlushMillis = nNowMillis;
		m_bFlushedOnce = TRUE;
	}

	// Circle's logger hands over a C string (CLogger::WriteV builds one and calls
	// the target's Write with strlen()).  The length is taken here so that the
	// buffer is filled with exactly what will reach the file.
	const size_t nLength = strlen ((const char *) pBuffer);

	// A line longer than the whole buffer: flush what is there and send this one
	// straight through.  Dropping it would lose precisely the panic message that
	// matters most.
	if (nLength > sizeof m_Buffer)
	{
		Flush ();
		Put (pBuffer, nLength);
		m_nLastFlushMillis = nNowMillis;
		return;
	}

	if (m_nUsed + nLength > sizeof m_Buffer)
	{
		// Full.  Not an error: the file is one card write cheaper than the log is
		// a caller.  Counted, so the reader knows the file has holes.
		m_nLinesLost++;
		Flush ();
		m_nLastFlushMillis = nNowMillis;
	}

	memcpy (m_Buffer + m_nUsed, pBuffer, nLength);
	m_nUsed += nLength;

	// Three quarters full, or two seconds since the last flush.  Either is
	// enough: the first keeps a burst (forty config lines at boot) from losing
	// lines, the second keeps the quiet part of a boot on the card.
	if (m_nUsed >= sizeof m_Buffer * 3 / 4
	    || nNowMillis - m_nLastFlushMillis >= BARE_LOG_FLUSH_MS)
	{
		Flush ();
		m_nLastFlushMillis = nNowMillis;
	}
}

void CBareLogFile::FlushNow (void)
{
	Flush ();
}

void CBareLogFile::Flush (void)
{
	if (m_pFile == 0 || m_nUsed == 0)
	{
		return;
	}

	Put (m_Buffer, m_nUsed);

	// Only now, and only what was actually handed over: if Put() failed, the
	// bytes are still in the buffer's account, not in the file's.
	m_nUsed = 0;
}

void CBareLogFile::Put (const void *pData, size_t nCount)
{
	if (m_pFile == nullptr || pData == 0 || nCount == 0)
	{
		return;
	}

	// A short write is possible and is not worth a message of its own: the next
	// flush will append after it.  What matters is not claiming afterwards that
	// the file has everything, which is what m_bFileHealthy is for.
	const int nWritten = m_pFile->Write (pData, nCount);
	if (nWritten < 0 || (size_t) nWritten != nCount)
	{
		m_bFileHealthy = FALSE;
	}
}
