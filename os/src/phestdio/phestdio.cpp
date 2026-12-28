// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phestdio.cpp -- OURS: the Open C stdio server ("stdioserver", started by libc's stdio redirection on a program's
// first read/write of fd 0/1/2; the protocol of the 2010 client, backend/inc/StdioClient.h). Where the 2010 server
// opened a console window (or the media of a config.ini), this one routes each client by its process:
//   - a program a phetty shell started (pheshell adopts it: phettyd EPtTtyOf): stdout/stderr are written to that tty
//     (LF -> CR LF), stdin reads that tty's keys as an edited line (echo, backspace; Ctrl-D = end of file);
//     stdin can be raw (setecho(fd, 2): each key at once as terminal bytes; ../phetermios) and select()able;
//   - anything else: its output becomes "PH: [stdio] ..." debug-log lines (PhoneLab sees them), its stdin is empty.
#include <e32base.h>
#include <e32debug.h>
#include <e32keys.h>
#include "../phetty/phetty.h"

_LIT(KStdioServerName, "stdioserver");

// the 2010 client's requests (backend/inc/StdioClient.h, TRedirStream)
enum TStdioOp { ERead, EWrite, EFlush, ECheckMedia, ENotifyActivity, ECancelNotify, EEcho };

class CStdioSession;

class CStdioServer : public CServer2
	{
public:
	static CStdioServer* NewLC()
		{
		CStdioServer* s = new (ELeave) CStdioServer;
		CleanupStack::PushL(s);
		s->StartL(KStdioServerName);
		s->iTtyOk = s->iTty.ConnectNoStart() == KErrNone;
		return s;
		}
	~CStdioServer() { iTty.Close(); }
	CSession2* NewSessionL(const TVersion& aVersion, const RMessage2& aMessage) const;
	// the tty a client process belongs to, or < 0
	TInt TtyOf(const RMessage2& aMsg, TBool aQuiet = EFalse)
		{
		if (!iTtyOk)
			iTtyOk = iTty.ConnectNoStart() == KErrNone;   // (phettyd may start after us)
		if (!iTtyOk)
			return KErrNotFound;
		RThread client;
		if (aMsg.Client(client) != KErrNone)
			return KErrNotFound;
		RProcess p;
		TInt r = client.Process(p);
		client.Close();
		if (r != KErrNone)
			return r;
		TUint pid = (TUint)p.Id();
		p.Close();
		TInt tty = iTty.TtyOf(pid);
		if (tty < 0 && !aQuiet)
			RDebug::Printf("PH: [stdio] process %u: no tty (%d)", pid, tty);
		return tty;
		}
	RPheTty& Tty() { return iTty; }
	// OPOST off (termios, setecho bit 0x10): the processes whose output goes out as written (no LF -> CR LF). Kept
	// per process, not per tty: a raw program that exits without restoring its terminal leaves the shell's output
	// as it was (its id simply never writes again)
	static TUint PidOf(const RMessage2& aMsg)
		{
		RThread client;
		if (aMsg.Client(client) != KErrNone)
			return 0;
		RProcess p;
		const TInt r = client.Process(p);
		client.Close();
		if (r != KErrNone)
			return 0;
		const TUint pid = (TUint)p.Id();
		p.Close();
		return pid;
		}
	void SetRawOutput(TUint aPid, TBool aOn)
		{
		TInt free = -1;
		for (TInt i = 0; i < KRawOut; ++i)
			{
			if (iRawOut[i] == aPid)
				{
				if (!aOn) { iRawOut[i] = 0; --iRawOutN; }
				return;
				}
			if (!iRawOut[i] && free < 0)
				free = i;
			}
		if (aOn && aPid && free >= 0) { iRawOut[free] = aPid; ++iRawOutN; }
		}
	TBool RawOutput(const RMessage2& aMsg)
		{
		if (!iRawOutN)
			return EFalse;				// (the usual case: no client lookup per write)
		const TUint pid = PidOf(aMsg);
		for (TInt i = 0; i < KRawOut; ++i)
			if (iRawOut[i] && iRawOut[i] == pid)
				return ETrue;
		return EFalse;
		}
private:
	enum { KRawOut = 8 };
	TUint iRawOut[KRawOut];
	TInt iRawOutN;
	CStdioServer() : CServer2(EPriorityStandard, ESharableSessions) {}
	RPheTty iTty;
	TBool iTtyOk;
	};

// reads one key at a time from the tty (phettyd EPtConRead) for a pending stdin read
class CKeyReader : public CActive
	{
public:
	CKeyReader(CStdioSession& aOwner) : CActive(EPriorityStandard), iOwner(aOwner) { CActiveScheduler::Add(this); }
	~CKeyReader() { Cancel(); iTimer.Close(); }
	void Start(RPheTty& aTty, TInt aId) { iTty = &aTty; iId = aId; iWaits = EFalse; aTty.ConRead(aId, iKey, iStatus); SetActive(); }
private:
	void RunL();
	void DoCancel()
		{
		if (iWaits)
			iTimer.Cancel();
		else
			iTty->ConReadCancel(iId);
		}
	CStdioSession& iOwner;
	RPheTty* iTty;
	TInt iId;
	RTimer iTimer;
	TBool iWaits;               // another program still reads this tty: asks again shortly
	TPheKeyBuf iKey;
	};

class CStdioSession : public CSession2
	{
public:
	~CStdioSession()
		{
		RDebug::Printf("PH: [stdio] session %08x closed after %d writes (tty %d)", (TUint)this, iWrites, iTtyId);
		delete iKeys;
		if (!iRead.IsNull())
			iRead.Complete(KErrCancel);
		if (!iNotify.IsNull())
			iNotify.Complete(KErrCancel);
		FlushLog();
		}
	void ServiceL(const RMessage2& aMessage);
	void KeyL(TInt aStatus, const TPheKey& aKey);
private:
	CStdioServer& Srv() { return *const_cast<CStdioServer*>(static_cast<const CStdioServer*>(Server())); }
	void Resolve(const RMessage2& aMsg)
		{
		// a process can be adopted after its first request (a spawning zsh adopts its child once posix_spawn has
		// returned, and the child already runs): without a tty yet, ask again on each request
		if (!iResolved || iTtyId < 0)
			{
			TInt was = iResolved ? iTtyId : -100;
			iPid = CStdioServer::PidOf(aMsg);
			iTtyId = Srv().TtyOf(aMsg, iResolved);
			iResolved = ETrue;
			if (iTtyId != was)   // (zsh spawn diagnosis: which session writes where)
				RDebug::Printf("PH: [stdio] session %08x: tty %d (was %d)", (TUint)this, iTtyId, was);
			}
		}
	TInt WriteL(const RMessage2& aMsg);
	void ReadL(const RMessage2& aMsg);
	void Echo(const TDesC8& aBytes) { Srv().Tty().ConWrite(iTtyId, aBytes); }
	void DeliverRead();
	void FlushLog()
		{
		if (iLog.Length())
			{
			RDebug::Printf("PH: [stdio] %S", &iLog);
			iLog.Zero();
			}
		}

	TBool iResolved;
	TInt iTtyId;
	TUint iPid;
	TInt iWrites;
	TBuf8<200> iLog;            // the current output line of a client without a tty
	RMessage2 iRead;            // the pending stdin read
	TBuf8<512> iLine;           // the line being edited
	TBuf8<512> iReady;          // completed input not yet handed to the client
	TBool iEof;
	TBool iNoEcho;              // setecho(fd, 0): the edited line is not shown (passwords)
	TBool iRaw;                 // setecho(fd, 2): every key at once as terminal bytes, no echo, no editing (editors)
	CKeyReader* iKeys;
	RMessage2 iNotify;          // select()/poll() on stdin: completes EReadyForReading (1) once input is ready
	void RawKey(TUint aCode);
	void NotifyL(const RMessage2& aMsg);
	void CompleteNotify()
		{
		if (!iNotify.IsNull() && (iReady.Length() || iEof))
			iNotify.Complete(1);
		}
	};

CSession2* CStdioServer::NewSessionL(const TVersion& /*aVersion*/, const RMessage2& /*aMessage*/) const
	{
	return new (ELeave) CStdioSession;
	}

void CKeyReader::RunL()
	{
	if (iWaits)
		{
		Start(*iTty, iId);
		return;
		}
	// The tty has one reader at a time. A program that was ended while it read is one until its session is gone, and the
	// shell reads again before that: this is not the end of the input.
	if (iStatus == KErrInUse && (iTimer.Handle() || iTimer.CreateLocal() == KErrNone))
		{
		iWaits = ETrue;
		iTimer.After(iStatus, 20000);
		SetActive();
		return;
		}
	iOwner.KeyL(iStatus.Int(), iKey());
	}

TInt CStdioSession::WriteL(const RMessage2& aMsg)
	{
	TInt total = aMsg.Int1();
	if (++iWrites <= 4 || (iWrites & 63) == 0)   // (zsh spawn diagnosis, bounded)
		RDebug::Printf("PH: [stdio] session %08x: write #%d, %d bytes, tty %d", (TUint)this, iWrites, total, iTtyId);
	HBufC8* buf = HBufC8::NewLC(total);
	TPtr8 p = buf->Des();
	aMsg.ReadL(0, p);
	if (iTtyId > 0)
		{
		// LF -> CR LF in chunks phettyd takes whole (4 KB); a client with OPOST off gets its bytes as written
		const TBool opost = !Srv().RawOutput(aMsg);
		TBuf8<2048> out;
		for (TInt i = 0; i < p.Length(); ++i)
			{
			if (opost && p[i] == '\n')
				out.Append('\r');
			out.Append(p[i]);
			if (out.Length() >= out.MaxLength() - 2)
				{
				Srv().Tty().ConWrite(iTtyId, out);
				out.Zero();
				}
			}
		if (out.Length())
			Srv().Tty().ConWrite(iTtyId, out);
		}
	else
		{
		for (TInt i = 0; i < p.Length(); ++i)
			{
			if (p[i] == '\n')
				FlushLog();
			else if (p[i] != '\r')
				{
				if (iLog.Length() == iLog.MaxLength())
					FlushLog();
				iLog.Append(p[i]);
				}
			}
		}
	TInt n = p.Length();
	CleanupStack::PopAndDestroy(buf);
	return n;
	}

void CStdioSession::ReadL(const RMessage2& aMsg)
	{
	if (iTtyId <= 0)
		{
		aMsg.Complete(KErrEof);             // no terminal: stdin is empty
		return;
		}
	if (!iRead.IsNull())
		{
		aMsg.Complete(KErrInUse);
		return;
		}
	iRead = aMsg;
	if (iReady.Length() || iEof)
		{
		DeliverRead();
		return;
		}
	if (!iKeys)
		iKeys = new (ELeave) CKeyReader(*this);
	if (!iKeys->IsActive())
		iKeys->Start(Srv().Tty(), iTtyId);
	}

void CStdioSession::DeliverRead()
	{
	if (iRead.IsNull())
		return;
	if (iReady.Length() == 0 && iEof)
		{
		iEof = EFalse;
		TInt r = iRead.Write(0, KNullDesC8);
		iRead.Complete(r == KErrNone ? KErrEof : r);
		return;
		}
	TInt max = iRead.Int1();
	TPtrC8 give = iReady.Left(max);
	TInt r = iRead.Write(0, give);
	iReady.Delete(0, give.Length());
	iRead.Complete(r);
	}

void CStdioSession::KeyL(TInt aStatus, const TPheKey& aKey)
	{
	if (aStatus != KErrNone)
		{
		iEof = ETrue;                        // the tty went away
		DeliverRead();
		CompleteNotify();
		return;
		}
	TUint c = aKey.iCode;
	if (iRaw)
		{
		RawKey(c);
		DeliverRead();
		}
	else if (c == EKeyEnter || c == '\r' || c == '\n')
		{
		if (!iNoEcho)
			Echo(_L8("\r\n"));
		iLine.Append('\n');
		iReady.Append(iLine.Left(iReady.MaxLength() - iReady.Length()));
		iLine.Zero();
		DeliverRead();
		}
	else if (c == EKeyBackspace || c == 0x7F)
		{
		if (iLine.Length())
			{
			iLine.SetLength(iLine.Length() - 1);
			if (!iNoEcho)
				Echo(_L8("\b \b"));
			}
		}
	else if (c == 3)                         // Ctrl-C: the end of the program; a shell gets an empty line, which gives a new prompt
		{
		iLine.Zero();
		if (Srv().Tty().Interrupt(iPid) == KErrNone)
			return;                      // it has ended: no more keys for it
		Echo(_L8("^C\r\n"));
		iReady.Append(_L8("\n"));
		DeliverRead();
		}
	else if (c == 4)                         // Ctrl-D: end of file (after the current line, if any)
		{
		if (iLine.Length())
			{
			iReady.Append(iLine);
			iLine.Zero();
			}
		iEof = ETrue;
		DeliverRead();
		}
	else if (c >= 0x20 && c < 0x7F && iLine.Length() < iLine.MaxLength() - 1)
		{
		TBuf8<1> ch;
		ch.Append((TUint8)c);
		iLine.Append(ch);
		if (!iNoEcho)
			Echo(ch);
		}
	CompleteNotify();
	// keep reading while a read waits for a whole line, or a select() waits for input
	if ((!iRead.IsNull() || !iNotify.IsNull()) && !iKeys->IsActive())
		iKeys->Start(Srv().Tty(), iTtyId);
	}

void CStdioSession::NotifyL(const RMessage2& aMsg)
	{
	if (iTtyId <= 0)
		{
		aMsg.Complete(1);                    // no terminal: stdin is at its end, which is readable
		return;
		}
	if (!iNotify.IsNull())
		{
		aMsg.Complete(KErrAlreadyExists);
		return;
		}
	iNotify = aMsg;
	CompleteNotify();
	if (iNotify.IsNull())
		return;
	if (!iKeys)
		iKeys = new (ELeave) CKeyReader(*this);
	if (!iKeys->IsActive())
		iKeys->Start(Srv().Tty(), iTtyId);
	}

// raw mode: a key as the bytes a VT100/xterm terminal sends for it (Enter = CR, Backspace = DEL, arrows = CSI A..D)
void CStdioSession::RawKey(TUint aCode)
	{
	TBuf8<8> b;
	switch (aCode)
		{
	case EKeyEnter:      b.Append('\r'); break;
	case EKeyBackspace:  b.Append(0x7F); break;
	case EKeyTab:        b.Append('\t'); break;
	case EKeyEscape:     b.Append(0x1B); break;
	case EKeyUpArrow:    b.Append(_L8("\x1b[A")); break;
	case EKeyDownArrow:  b.Append(_L8("\x1b[B")); break;
	case EKeyRightArrow: b.Append(_L8("\x1b[C")); break;
	case EKeyLeftArrow:  b.Append(_L8("\x1b[D")); break;
	case EKeyHome:       b.Append(_L8("\x1b[H")); break;
	case EKeyEnd:        b.Append(_L8("\x1b[F")); break;
	case EKeyPageUp:     b.Append(_L8("\x1b[5~")); break;
	case EKeyPageDown:   b.Append(_L8("\x1b[6~")); break;
	case EKeyDelete:     b.Append(_L8("\x1b[3~")); break;
	case EKeyInsert:     b.Append(_L8("\x1b[2~")); break;
	default:
		if (aCode < 0x80)
			b.Append((TUint8)aCode);
		else if (aCode < 0x800)
			{
			b.Append((TUint8)(0xC0 | (aCode >> 6)));
			b.Append((TUint8)(0x80 | (aCode & 0x3F)));
			}
		else if (aCode < 0xE000 || (aCode >= 0xF900 && aCode < 0x10000))   // (0xE000.. = Symbian's own key codes)
			{
			b.Append((TUint8)(0xE0 | (aCode >> 12)));
			b.Append((TUint8)(0x80 | ((aCode >> 6) & 0x3F)));
			b.Append((TUint8)(0x80 | (aCode & 0x3F)));
			}
		break;
		}
	if (iReady.Length() + b.Length() <= iReady.MaxLength())
		iReady.Append(b);
	}

void CStdioSession::ServiceL(const RMessage2& aMessage)
	{
	Resolve(aMessage);
	switch (aMessage.Function())
		{
	case EWrite:
		aMessage.Complete(WriteL(aMessage));
		break;
	case ERead:
		ReadL(aMessage);
		break;
	case EEcho:                              // libc setecho(fd, v): 1 = edited line + echo (default), 0 = no echo, 2 = raw
		iNoEcho = (aMessage.Int0() & 0xF) == 0;
		iRaw = (aMessage.Int0() & 0xF) == 2;
		if (iTtyId > 0)
			Srv().Tty().Keep(CStdioServer::PidOf(aMessage), iRaw);	// Ctrl-C is a key for it
		Srv().SetRawOutput(CStdioServer::PidOf(aMessage), (aMessage.Int0() & 0x10) != 0);	// + 0x10 = OPOST off
		aMessage.Complete(KErrNone);
		break;
	case ECancelNotify:
		if (!iNotify.IsNull())
			iNotify.Complete(KErrCancel);
		aMessage.Complete(KErrNone);
		break;
	case EFlush:
		aMessage.Complete(KErrNone);
		break;
	case ECheckMedia:
		aMessage.Complete(KErrNone);         // both directions are available ("R" / "W" = that one is not)
		break;
	case ENotifyActivity:
		NotifyL(aMessage);
		break;
	default:
		aMessage.Complete(KErrNotSupported);
		break;
		}
	}

static void RunServerL()
	{
	CActiveScheduler* sched = new (ELeave) CActiveScheduler;
	CleanupStack::PushL(sched);
	CActiveScheduler::Install(sched);
	CStdioServer::NewLC();
	User::RenameThread(KStdioServerName);
	RProcess::Rendezvous(KErrNone);
	CActiveScheduler::Start();
	CleanupStack::PopAndDestroy(2, sched);
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	TInt r = KErrNoMemory;
	if (cleanup)
		{
		TRAP(r, RunServerL());
		delete cleanup;
		}
	return r;
	}
