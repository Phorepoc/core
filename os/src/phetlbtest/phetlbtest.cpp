// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phetlbtest.cpp -- OURS: does every processor forget a page that was taken out of a process?
// 1. Threads of this process keep reading a page while the main thread takes it away, gives the old memory a poison pattern through another
//    address and puts new memory in its place. A processor that still uses the old translation reads the poison.
// 2. A server in a second process copies out of this process all the time (RMessage2::Read, the kernel's window into another process)
//    while the pages under it are taken away and poisoned the same way. A copy stays on its processor and takes microseconds, a change of
//    the pages takes a hundred: a second thread of the server interrupts the copies for half a millisecond at a time, on the same processor.
// Then the cost of a commit and decommit. "PH: tlbtest ... FAILED" = a program can read, or write, memory that belongs to someone else.
//   phetlbtest [rounds]		2000 rounds without a number
#include <e32base.h>
#include <e32debug.h>
#include <e32svr.h>
#include <e32atomics.h>
#include <hal.h>
#include <u32hal.h>

_LIT(KServerName, "phetlbtest-server");
static const TInt KPage = 4096;
static const TInt KPages = 16;				// pages of one step
static const TInt KMaxReaders = 3;
static const TUint32 KPoison = 0xDEAD0000;	// upper half of a poisoned word
static const TUint32 KGood = 0x5A5A0000;

struct TShared
	{
	TUint8* iBase;							// of the watched pages
	volatile TInt iRound;					// the pages carry KGood | round
	volatile TInt iAcks;
	volatile TInt iStop;
	volatile TInt iPoisoned;
	volatile TInt iWrong;
	};
static TShared g;

static inline TBool IsPoison(TUint32 aWord) { return (aWord & 0xFFFF0000) == KPoison; }

static void Fill(TUint8* aPtr, TInt aBytes, TUint32 aWord)
	{
	volatile TUint32* p = (volatile TUint32*)aPtr;
	for (TInt i = 0; i < aBytes / 4; ++i)
		p[i] = aWord;
	}

// Reads the pages as soon as a round starts and stays on its processor in between, so that the translations are still loaded in the next round.
static TInt Reader(TAny*)
	{
	TInt seen = 0, spins = 0;
	while (!g.iStop)
		{
		const TInt round = g.iRound;
		if (round == seen)
			{
			if (++spins > 200000)				// (a virtual machine serves its timers on the last processor and needs it to pause)
				{
				spins = 0;
				User::After(1000);
				}
			continue;
			}
		seen = round;
		spins = 0;
		if (round < 0)
			continue;						// the pages are gone
		for (TInt i = 0; i < KPages; ++i)
			{
			const TUint32 w = *(volatile TUint32*)(g.iBase + i * KPage);
			if (IsPoison(w))
				__e32_atomic_add_ord32(&g.iPoisoned, 1);
			else if (w != (KGood | (TUint32)(round & 0xFFFF)))
				__e32_atomic_add_ord32(&g.iWrong, 1);
			}
		__e32_atomic_add_ord32(&g.iAcks, 1);
		if ((round & 63) == 0)
			User::After(1000);				// (the same)
		}
	return KErrNone;
	}

// ---- the server: runs in the second process ----

class CCopySession : public CSession2
	{
public:
	void ServiceL(const RMessage2& aMessage);
	};

class CCopyServer : public CServer2
	{
public:
	CCopyServer() : CServer2(EPriorityStandard) {}
	CSession2* NewSessionL(const TVersion&, const RMessage2&) const { return new (ELeave) CCopySession; }
	};

static volatile TInt gCopying;

static void StayOn(TInt aCpu)
	{
	UserSvr::HalFunction(EHalGroupKernel, EKernelHalLockThreadToCpu, (TAny*)aCpu, NULL);
	}

// Holds up the copying thread wherever it is, for half a millisecond at a time. A timer would do it through a thread of the kernel, whose own
// memory is loaded then, and with it every old translation is gone: so a thread on another processor wakes this one.
static RSemaphore gWake;

static TInt Interrupter(TAny* aCpu)
	{
	TInt perSecond = 0;
	HAL::Get(HAL::EFastCounterFrequency, perSecond);
	const TUint32 half = (TUint32)perSecond / 2000;		// half a millisecond: with every tick, too, the kernel's memory may be loaded
	StayOn((TInt)aCpu);
	while (gCopying)
		{
		gWake.Wait();
		const TUint32 from = User::FastCounter();
		while (User::FastCounter() - from < half)
			{}
		}
	return KErrNone;
	}

static TInt Waker(TAny* aCpu)
	{
	StayOn((TInt)aCpu);
	while (gCopying)
		{
		User::AfterHighRes(1000);
		gWake.Signal();
		}
	gWake.Signal();
	return KErrNone;
	}

// Function 1: copy the client's buffer (argument 0) until its stop flag (argument 1) is set; the answer in argument 2 is {copies, refused copies, poisoned copies}.
void CCopySession::ServiceL(const RMessage2& aMessage)
	{
	if (aMessage.Function() != 1)
		{
		aMessage.Complete(KErrNone);
		CActiveScheduler::Stop();
		return;
		}
	RBuf8 buf;
	if (buf.Create(KPages * KPage) != KErrNone)
		{
		aMessage.Complete(KErrNoMemory);
		return;
		}
	TInt out[3] = { 0, 0, 0 };
	const TInt cpu = 0;						// it counts the milliseconds; a virtual machine may stop its clock while the last one is busy
	RThread interrupter, waker;
	TRequestStatus ended, ended2;
	gCopying = 1;
	if (gWake.CreateLocal(0) != KErrNone || interrupter.Create(KNullDesC, Interrupter, 16 * 1024, NULL, (TAny*)cpu) != KErrNone
			|| waker.Create(KNullDesC, Waker, 16 * 1024, NULL, (TAny*)(cpu + 1)) != KErrNone)
		{
		buf.Close();
		aMessage.Complete(KErrNoMemory);
		return;
		}
	StayOn(cpu);
	interrupter.SetPriority(EPriorityMore);
	interrupter.Logon(ended);
	interrupter.Resume();
	waker.SetPriority(EPriorityMore);
	waker.Logon(ended2);
	waker.Resume();
	TPckgBuf<TInt> stop(0);
	while (!stop() && aMessage.Read(1, stop) == KErrNone)
		{
		buf.FillZ(buf.MaxLength());
		const TUint32* w = (const TUint32*)buf.Ptr();
		++out[0];
		if (aMessage.Read(0, buf) != KErrNone)
			++out[1];						// what was copied until then counts as well
		for (TInt i = 0; i < buf.MaxLength() / 4; i += 64)
			if (IsPoison(w[i]))
				{
				++out[2];
				break;
				}
		}
	gCopying = 0;
	User::WaitForRequest(ended2);
	User::WaitForRequest(ended);
	interrupter.Close();
	waker.Close();
	gWake.Close();
	buf.Close();
	aMessage.Write(2, TPtrC8((const TUint8*)out, sizeof out));
	aMessage.Complete(KErrNone);
	}

static void ServerL()
	{
	CActiveScheduler* s = new (ELeave) CActiveScheduler;
	CleanupStack::PushL(s);
	CActiveScheduler::Install(s);
	CCopyServer* server = new (ELeave) CCopyServer;
	CleanupStack::PushL(server);
	server->StartL(KServerName);
	RProcess::Rendezvous(KErrNone);
	CActiveScheduler::Start();
	CleanupStack::PopAndDestroy(2);
	}

class RCopySession : public RSessionBase
	{
public:
	TInt Connect() { return CreateSession(KServerName, TVersion(1, 0, 0), 2); }
	void Copy(const TDesC8& aFrom, const TDesC8& aStop, TDes8& aOut, TRequestStatus& aStatus) { SendReceive(1, TIpcArgs(&aFrom, &aStop, &aOut), aStatus); }
	void End() { SendReceive(2); Close(); }
	};

// ---- the client ----

static TInt Check(TInt aErr, const char* aWhat)
	{
	if (aErr != KErrNone)
		RDebug::Printf("PH: tlbtest %s: error %d", aWhat, aErr);
	return aErr;
	}

// Takes the watched pages away and leaves their memory poisoned. The kernel hands out the first free memory: the watched pages would get
// their own back, and an old translation would be right. So there are two poisoned areas, 1 and 2: one takes what was just freed, only then
// the other gives its memory to the watched pages.
static TInt Swap(RChunk& aChunk, TInt aRound)
	{
	const TInt size = KPages * KPage;
	const TInt take = (aRound & 1) ? size : size * 2;
	TInt r = aChunk.Decommit(0, size);
	if (r == KErrNone)
		r = aChunk.Commit(take, size);
	if (r != KErrNone)
		return r;
	Fill(aChunk.Base() + take, size, KPoison | (TUint32)(aRound & 0xFFFF));
	r = aChunk.Decommit(size * 3 - take, size);
	if (r == KErrNone)
		r = aChunk.Commit(0, size);
	if (r != KErrNone)
		return r;
	Fill(aChunk.Base(), size, KGood | (TUint32)(aRound & 0xFFFF));
	return KErrNone;
	}

// The watched pages and area 2, before the first round.
static TInt Start(RChunk& aChunk)
	{
	const TInt r = aChunk.Commit(0, KPages * KPage);
	return r != KErrNone ? r : aChunk.Commit(KPages * KPage * 2, KPages * KPage);
	}

static TInt Threads(RChunk& aChunk, TInt aRounds, TInt aReaders)
	{
	RThread t[KMaxReaders];
	TRequestStatus done[KMaxReaders];
	g.iBase = aChunk.Base();
	for (TInt i = 0; i < aReaders; ++i)
		{
		if (Check(t[i].Create(KNullDesC, Reader, 16 * 1024, NULL, NULL), "thread") != KErrNone)
			return KErrGeneral;
		t[i].Logon(done[i]);
		t[i].Resume();
		}
	TInt r = Start(aChunk);
	TInt late = 0;
	for (TInt round = 1; round <= aRounds && r == KErrNone; ++round)
		{
		r = Swap(aChunk, round);
		if (r != KErrNone)
			break;
		g.iAcks = 0;
		g.iRound = round;
		const TUint32 from = User::NTickCount();
		for (TInt spins = 0; g.iAcks < aReaders && User::NTickCount() - from < 2000; )
			if (++spins > 100000)
				{
				spins = 0;
				User::After(1000);				// (as in Reader)
				}
		if (g.iAcks < aReaders)
			{
			++late;
			break;							// a reader that comes later would read pages that are gone
			}
		}
	g.iStop = 1;
	TInt died = 0;
	for (TInt i = 0; i < aReaders; ++i)
		{
		User::WaitForRequest(done[i]);
		if (t[i].ExitType() != EExitKill)
			++died;
		t[i].Close();
		}
	aChunk.Decommit(0, KPages * KPage * 3);
	Check(r, "swap");
	RDebug::Printf("PH: tlbtest threads %s: %d rounds, %d readers, %d poisoned, %d wrong, %d late, %d died",
			(r || g.iPoisoned || g.iWrong || late || died) ? "FAILED" : "passed", aRounds, aReaders, g.iPoisoned, g.iWrong, late, died);
	return (r || g.iPoisoned || g.iWrong || late || died) ? KErrGeneral : KErrNone;
	}

static TInt Window(RChunk& aChunk, TInt aRounds)
	{
	RProcess p;
	if (Check(p.Create(RProcess().FileName(), _L("server")), "second process") != KErrNone)
		return KErrGeneral;
	TRequestStatus up, gone;
	p.Logon(gone);
	p.Rendezvous(up);
	p.Resume();
	User::WaitForRequest(up);
	RCopySession s;
	if (Check(up.Int(), "server") != KErrNone || Check(s.Connect(), "session") != KErrNone)
		return KErrGeneral;
	TInt r = Start(aChunk);
	TPtrC8 from(aChunk.Base(), KPages * KPage);
	TPckgBuf<TInt> stop(0);
	TInt out[3] = { 0, 0, 0 };
	TPtr8 answer((TUint8*)out, sizeof out);
	TRequestStatus copied;
	s.Copy(from, stop, answer, copied);
	for (TInt round = 1; round <= aRounds && r == KErrNone; ++round)
		{
		User::AfterHighRes(500 + (round * 377) % 1500);		// the pages stay a while, so that the server mostly copies
		r = Swap(aChunk, round);
		}
	stop() = 1;
	User::WaitForRequest(copied);
	s.End();
	User::WaitForRequest(gone);
	p.Close();
	aChunk.Decommit(0, KPages * KPage * 3);
	Check(r, "swap");
	Check(copied.Int(), "copy");
	const TBool bad = r || copied.Int() || out[2] || out[0] == out[1];
	RDebug::Printf("PH: tlbtest window %s: %d rounds, %d copies, %d refused, %d poisoned", bad ? "FAILED" : "passed", aRounds, out[0], out[1], out[2]);
	return bad ? KErrGeneral : KErrNone;
	}

static void Cost(RChunk& aChunk, TInt aPages)
	{
	TInt perSecond = 0;
	HAL::Get(HAL::EFastCounterFrequency, perSecond);
	const TInt n = 1000;
	const TUint32 from = User::FastCounter();
	for (TInt i = 0; i < n; ++i)
		{
		aChunk.Commit(0, aPages * KPage);
		aChunk.Decommit(0, aPages * KPage);
		}
	const TUint32 ticks = User::FastCounter() - from;
	RDebug::Printf("PH: tlbtest commit + decommit of %d pages: %u ns", aPages, (TUint)((TUint64)ticks * 1000000000 / (TUint)perSecond / n));
	}

GLDEF_C TInt E32Main()
	{
	TBuf<32> cmd;
	if (User::CommandLineLength() <= cmd.MaxLength())
		User::CommandLine(cmd);
	if (cmd.Compare(_L("server")) == 0)
		{
		CTrapCleanup* cleanup = CTrapCleanup::New();
		TRAPD(r, ServerL());
		delete cleanup;
		return r;
		}
	RProcess::Rendezvous(KErrNone);
	TInt rounds = 2000;
	TLex lex(cmd);
	lex.Val(rounds);
	TInt cpus = UserSvr::HalFunction(EHalGroupKernel, EKernelHalNumLogicalCpus, NULL, NULL);
	RChunk chunk;
	if (Check(chunk.CreateDisconnectedLocal(0, 0, KPages * KPage * 4), "chunk") != KErrNone)
		return KErrGeneral;
	// One page stays for good: with the last page of a chunk its page table goes too, and that is told to every processor in any case.
	if (Check(chunk.Commit(KPages * KPage * 3, KPage), "page that stays") != KErrNone)
		return KErrGeneral;
	User::After(500000);					// (the start of the program itself is over)
	Cost(chunk, 1);
	Cost(chunk, KPages);
	const TInt a = cpus > 1 ? Threads(chunk, rounds, Min(cpus - 1, KMaxReaders)) : KErrNone;
	const TInt b = cpus > 1 ? Window(chunk, rounds) : KErrNone;
	chunk.Close();
	RDebug::Printf("PH: tlbtest done (%d processors): %s", cpus, (a || b) ? "FAILED" : "all passed");
	return (a || b) ? 1 : 0;
	}
