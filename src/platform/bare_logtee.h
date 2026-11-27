//
// bare_logtee.h
//
// BM-DOS - one small thing: put every log line in two places instead of one.
//
// ---------------------------------------------------------------------------
// Why
// ---------------------------------------------------------------------------
//
// The port does not log to a serial cable, and since .68 it paints its own boot
// log on the frame buffer (BareLogSetDisplayLevel, bare_env.h), because a Pi
// owner with a screen and no USB-TTL adapter should still be able to see why a
// boot went wrong.  A screen is the right place to *see* a log and the wrong place
// to *keep* one: it cannot be grepped, cannot be pasted into a report, and is gone
// at the next reset.
//
// So the same lines also go into a file on the card.  Not a second log and not a
// second logger: CLogger has one target, and this is that target - it forwards to
// whatever Circle had before (tty1, or the screen once the port took it) and
// appends to the file.  One line, produced once, in order, in both.
//
// ---------------------------------------------------------------------------
// The two ways this could do harm
// ---------------------------------------------------------------------------
//
//   * The card.  One write per log line to an SD card, on a Pi that is also
//     emulating a 486, is frames per second spent on text.  So the file is
//     buffered: 4 KB, flushed when the buffer is three quarters full or when two
//     seconds have gone by, whichever comes first.  What is still in the buffer
//     when the power goes is lost, on purpose - a log that costs frames is a log
//     that gets switched off after the first day.
//
//   * The file.  `SD:/dosbox.log`, opened once per boot with "w" (bare_time.cpp,
//     BareLogOpen), so that two boots do not interleave in one file.  The caller
//     does not have to care: a log that cannot be opened is a log that goes only
//     to the screen, and the boot does not notice.
//
// Nothing here is Circle-specific, so `make check-logtee` compiles and runs it on
// the host against two sinks that record what they were given: "did every line
// arrive twice, in order, and did the file see them within the time it promised"
// is a question that does not need a Pi.
//
#ifndef BM_DOS_BARE_LOGTEE_H
#define BM_DOS_BARE_LOGTEE_H

#include <circle/types.h>

#include <cstddef>   // size_t: <circle/types.h> does not bring it in on the host

/// \brief A place a log line can go: anything with a virtual Write(), which is
///        what CDevice has (include/circle/device.h).  The host build has no
///        CDevice, and this class does not need one - the board's target derives
///        from CDevice and from this.
class TBareLogFileSink
{
public:
	virtual int Write (const void *pBuffer, size_t nCount) = 0;

	virtual ~TBareLogFileSink (void) {}
};

/// \brief How long the file may wait, in milliseconds (2 s).
///
/// In the header because the host test asserts the exact edge: "flushes about
/// every two seconds" is not a policy anybody can check, and a test that needs
/// timing luck is a test that will be deleted.
#define BARE_LOG_FLUSH_MS	2000

/// \brief A log file with a bounded buffer in front of it.
///
/// One sink, not two: the screen already gets every line from whoever produced it
/// (CKernel::Report() plants its own lines, and the core's log goes through
/// CLogger), so duplicating that here would be a second way to paint the same
/// sentence - and the two would drift.
class CBareLogFile
{
public:
	/// \param pFile Where the lines go, or 0 for "no file this boot".
	explicit CBareLogFile (TBareLogFileSink *pFile);
	~CBareLogFile (void);

	/// \brief One line, to both.
	/// \param nNowMillis A monotonic millisecond count.  Passed in rather than
	///        read, so this file has no clock and the test can control time.
	void Write (const void *pBuffer, size_t nCount, u32 nNowMillis);

	/// \brief Hand the file what is pending, now.  Called when the machine is
	///        about to stop: the shutdown path, and nothing else.
	void FlushNow (void);

	/// \return Lines dropped because the buffer was full.
	unsigned GetLinesLost (void) const { return m_nLinesLost; }

	/// \return FALSE once the file has refused a write.
	boolean IsFileHealthy (void) const { return m_bFileHealthy; }

	/// \return Bytes waiting for the file (0 when there is no file).
	size_t GetPending (void) const { return m_nUsed; }

private:
	void Flush (void);
	void Put (const void *pData, size_t nCount);

	TBareLogFileSink *m_pFile;

	u8 m_Buffer[4096];
	size_t m_nUsed;

	u32 m_nLastFlushMillis;
	boolean m_bFlushedOnce;

	unsigned m_nLinesLost;
	boolean m_bFileHealthy;
};

#endif
