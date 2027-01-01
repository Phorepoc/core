// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phemovetest.cpp -- the kernel moves pages of RAM while programs use them: nobody may notice.
//   phemovetest [SECONDS]		20 seconds
//
// Page tables come from one bank of RAM. When it is full, the kernel moves an ordinary page to another bank for each new one. The test
// takes all memory but very little, puts the pages of its threads into that bank, frees memory elsewhere and makes 512 page tables, again
// and again. Meanwhile three threads count in their pages, and two threads have a server in another process write to and read from
// their memory. A page may be away for a moment; an access has to wait for it, and no write may get lost. The kernel's own counters of
// the banks tell how many pages were moved: without moves nothing was tested, and the test says so.

#include <e32std.h>
#include <e32base.h>
#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>

static const TInt KPage = 4096, KWords = KPage / sizeof(TUint32);
static const TInt KKeepers = 3, KTalkers = 2;
static const TInt KText = 3 * KPage + 100;			// one message: crosses borders of pages

static TInt gBad = 0;

static void Check(const char* aWhat, TBool aOk, TInt aValue)
	{
	if (!aOk)
		++gBad;
	RDebug::Printf("PH: [movetest] %s: %s (%d)", aWhat, aOk ? "ok" : "WRONG", aValue);
	}

static inline TUint Random(TUint& aSeed) { return (aSeed = aSeed * 1103515245 + 12345) >> 8; }
static inline TUint8 Letter(TUint aSeed, TInt aAt) { return (TUint8)(aSeed + aAt * 7 + (aAt >> 8)); }

// ---- the other process: writes a text into the caller's memory, or reads one from there

_LIT(KServer, "phemovetest-server");
enum TAsk { EWrite, ERead, EStop };

class CTalk : public CSession2
	{
public:
	void ServiceL(const RMessage2& aMessage)
		{
		const TUint seed = (TUint)aMessage.Int1();
		TInt r = KErrNotSupported;
		switch (aMessage.Function())
			{
		case EWrite:
			for (TInt i = 0; i < KText; ++i)
				iText[i] = Letter(seed, i);
			r = aMessage.Write(0, TPtrC8(iText, KText));
			break;
		case ERead:
			{
			TPtr8 d(iText, 0, KText);
			r = aMessage.Read(0, d);
			if (r == KErrNone && d.Length() != KText)
				r = KErrUnderflow;
			for (TInt i = 0; i < KText && r == KErrNone; ++i)
				if (iText[i] != Letter(seed, i))
					r = KErrCorrupt;
			break;
			}
		case EStop:
			r = KErrNone;
			CActiveScheduler::Stop();
			break;
			}
		aMessage.Complete(r);
		}
private:
	TUint8 iText[KText];
	};

class CTalkServer : public CServer2
	{
public:
	CTalkServer() : CServer2(CActive::EPriorityStandard) {}
	CSession2* NewSessionL(const TVersion&, const RMessage2&) const { return new (ELeave) CTalk; }
	};

static TInt Serve()
	{
	CTrapCleanup* const cleanup = CTrapCleanup::New();
	CActiveScheduler* const scheduler = new CActiveScheduler;
	CTalkServer* const server = new CTalkServer;
	if (!cleanup || !scheduler || !server)
		return KErrNoMemory;
	CActiveScheduler::Install(scheduler);
	const TInt r = server->Start(KServer);
	RProcess::Rendezvous(r);
	if (r == KErrNone)
		CActiveScheduler::Start();
	delete server;
	delete scheduler;
	delete cleanup;
	return r;
	}

// ---- the threads of this process

struct TWork
	{
	TUint8* iBase;
	TUint32* iCounts;					// what each page has to contain
	TInt iPages, iFrom;
	TUint iSeed;
	TInt iRounds, iWrong, iFirst, iError;
	TInt iTables, iMoved;				// of the thread that makes page tables
	TUint iLongest;						// ms for one of them
	volatile TInt iStep;				// where it is, for a report
	};
static volatile TBool gStop = EFalse;		// the time is up: the mover ends
static volatile TBool gEnd = EFalse;		// the others end
static volatile TBool gPause = EFalse;		// their pages are about to go: park
static RSemaphore gParked, gGo[KKeepers + KTalkers];
static RChunk gWork;						// the pages of all workers

static void MaybePark(TInt aWorker)
	{
	if (!gPause)
		return;
	gParked.Signal();
	gGo[aWorker].Wait();
	}

static TInt Keeper(TAny* aPtr)
	{
	TWork& w = *(TWork*)aPtr;
	while (!gEnd)
		{
		MaybePark(w.iFrom);
		w.iStep = 1;
		const TInt p = (Random(w.iSeed) % (w.iPages / KKeepers)) * KKeepers + w.iFrom;
		volatile TUint32* const m = (volatile TUint32*)(w.iBase + (TIntPtr)p * KPage);
		TUint32& n = w.iCounts[p];
		for (TInt i = 0; i < KWords; i += 93)			// 12 places, the first at the start of the page
			if (m[i] != n + i)
				{
				if (!w.iWrong++)
					w.iFirst = p;
				break;
				}
		++n;
		for (TInt i = 0; i < KWords; i += 93)
			m[i] = n + i;
		++w.iRounds;
		w.iStep = 2;
		}
	return KErrNone;
	}

class RTalk : public RSessionBase
	{
public:
	TInt Connect() { return CreateSession(KServer, TVersion(1, 0, 0), 2); }
	TInt Write(TDes8& aTo, TUint aSeed) { return SendReceive(EWrite, TIpcArgs(&aTo, (TInt)aSeed)); }
	TInt Read(const TDesC8& aFrom, TUint aSeed) { return SendReceive(ERead, TIpcArgs(&aFrom, (TInt)aSeed)); }
	TInt Stop() { return SendReceive(EStop, TIpcArgs()); }
	};

static TInt Talker(TAny* aPtr)
	{
	TWork& w = *(TWork*)aPtr;
	RTalk s;
	w.iError = s.Connect();
	while (!gEnd)
		{
		MaybePark(w.iFrom);
		if (w.iError != KErrNone)
			{
			User::After(1000);					// (goes on parking: the mover counts on it)
			continue;
			}
		const TUint seed = Random(w.iSeed);
		TUint8* const m = w.iBase + Random(w.iSeed) % (w.iPages * KPage - KText);
		TPtr8 d(m, 0, KText);
		w.iStep = 1;					// the server writes into our memory
		w.iError = s.Write(d, seed);
		w.iStep = 2;					// we read it and write it anew
		for (TInt i = 0; i < KText; ++i)
			if (m[i] != Letter(seed, i))
				{
				if (!w.iWrong++)
					w.iFirst = i;
				break;
				}
		for (TInt i = 0; i < KText; ++i)
			m[i] = Letter(seed + 1, i);
		w.iStep = 3;					// the server reads it
		if (w.iError == KErrNone)
			w.iError = s.Read(TPtrC8(m, KText), seed + 1);		// KErrCorrupt = the server read something else
		++w.iRounds;
		w.iStep = 4;
		}
	s.Close();
	return KErrNone;
	}

// ---- the banks of RAM, as the kernel's allocator counts them

static TInt gBanks = 0, gBest = 0;			// gBest = the bank that page tables come from: the one with the most pages that cannot move

static TBool Bank(TInt aBank, SRamZoneUtilisation& aUse)
	{ return UserSvr::HalFunction(EHalGroupRam, ERamHalGetZoneUtilisation, (TAny*)(TLinAddr)aBank, &aUse) == KErrNone; }

// free pages in the best bank, or in all others
static TInt FreeIn(TBool aBest)
	{
	TInt n = 0;
	SRamZoneUtilisation u;
	for (TInt b = 0; b < gBanks; ++b)
		if ((b == gBest) == !!aBest && Bank(b, u))
			n += u.iFreePages;
	return n;
	}

static TInt MovableInBest()
	{
	SRamZoneUtilisation u;
	return Bank(gBest, u) ? (TInt)u.iAllocMovable : 0;
	}

// ---- all memory but very little is taken; the pieces can be given back one by one

static const TInt KPiece = 1 << 20, KPieces = KPiece / KPage, KChunkBytes = 256 << 20, KChunks = 64;
static const TInt KSparePieces = 32;			// 32 MB outside the best bank come and go
static const TInt KKeepPages = 300, KTalkPages = 106, KWorkPages = KKeepPages + KTalkers * KTalkPages;		// 512
static const TInt KRest = 256;					// pages that stay free
static RChunk gFill[KChunks];
static TInt gFilled = 0;						// pieces
static TInt gSpare[KSparePieces], gSpares = 0;	// their numbers
static RChunk gPad;								// what is left, in small pieces
static const TInt KPadPiece = 64, KPads = 1024, KLeft = 64;
static TBool gPadThere[KPads], gPadBest[KPads];	// it has memory; that lies in the best bank

static TInt Piece(TInt aPiece, TBool aTake)
	{
	const TInt per = KChunkBytes / KPiece;
	RChunk& c = gFill[aPiece / per];
	return aTake ? c.Commit((aPiece % per) * KPiece, KPiece) : c.Decommit((aPiece % per) * KPiece, KPiece);
	}

static TInt TakeAll()
	{
	const TInt per = KChunkBytes / KPiece;
	TInt r = gPad.CreateDisconnectedLocal(0, 0, KPads * KPadPiece * KPage);
	while (r == KErrNone && FreeIn(ETrue) + FreeIn(EFalse) >= KPieces + KWorkPages + KRest)
		{
		if (gFilled % per == 0)
			r = gFilled / per < KChunks ? gFill[gFilled / per].CreateDisconnectedLocal(0, 0, KChunkBytes) : KErrOverflow;
		if (r == KErrNone)
			r = Piece(gFilled, ETrue);
		if (r == KErrNone)
			++gFilled;
		}
	// which of them lie outside the best bank?
	for (TInt p = 0; r == KErrNone && p < gFilled && gSpares < KSparePieces; ++p)
		{
		const TInt before = FreeIn(EFalse);
		r = Piece(p, EFalse);
		if (r == KErrNone && FreeIn(EFalse) - before >= KPieces / 2)
			gSpare[gSpares++] = p;
		else if (r == KErrNone)
			r = Piece(p, ETrue);
		}
	// and a few in it, for the workers' pages
	for (TInt p = gFilled - 1, n = 0; r == KErrNone && p >= 0 && n < 4; --p)
		{
		TInt s = 0;
		while (s < gSpares && gSpare[s] != p)
			++s;
		if (s < gSpares)
			continue;						// stays free
		const TInt before = FreeIn(ETrue);
		Piece(p, EFalse);
		if (FreeIn(ETrue) - before >= KPieces / 2)
			++n;
		else
			Piece(p, ETrue);			// (a bank that stays empty is more than Arrange() can fill again)
		}
	return r;
	}

static void Pad(TInt aI, TBool aTake)
	{
	if (aTake)
		gPadThere[aI] = gPad.Commit(aI * KPadPiece * KPage, KPadPiece * KPage) == KErrNone;
	else
		{
		gPad.Decommit(aI * KPadPiece * KPage, KPadPiece * KPage);
		gPadThere[aI] = EFalse;
		}
	}

// Puts the workers' pages into the best bank, leaves no other page free there, and all free memory elsewhere. Which bank the kernel takes
// first is its own matter: everything is taken, and then the pieces tell where they lie.
static TInt Arrange()
	{
	gWork.Decommit(0, KWorkPages * KPage);
	for (TInt i = 0; i < KPads && FreeIn(ETrue) + FreeIn(EFalse) >= KPadPiece + KLeft; ++i)
		if (!gPadThere[i])
			Pad(i, ETrue);
	for (TInt i = 0; i < KPads; ++i)
		if (gPadThere[i])
			{
			const TInt before = FreeIn(ETrue);
			Pad(i, EFalse);
			gPadBest[i] = FreeIn(ETrue) - before >= KPadPiece / 2;
			Pad(i, ETrue);
			}
	for (TInt i = 0, n = 0; i < KPads && n < KWorkPages; ++i)
		if (gPadThere[i] && gPadBest[i])
			{
			Pad(i, EFalse);
			n += KPadPiece;
			}
	const TInt r = gWork.Commit(0, KWorkPages * KPage);
	for (TInt i = 0; i < KPads; ++i)
		if (gPadThere[i] && !gPadBest[i])
			Pad(i, EFalse);
	return r == KErrNoMemory ? gWork.Commit(0, KWorkPages * KPage) : r;		// (somewhere else, for this round)
	}

// the banks at one step of a round
static void Tell(TInt aRound, const char* aStep)
	{
	if (aRound >= 2)
		return;
	SRamZoneUtilisation u, e;
	Mem::FillZ(&e, sizeof(e));
	for (TInt b = 0; b < gBanks; ++b)
		if (b != gBest && Bank(b, u))
			{
			e.iFreePages += u.iFreePages;
			e.iAllocFixed += u.iAllocFixed;
			e.iAllocMovable += u.iAllocMovable;
			}
	if (Bank(gBest, u))
		RDebug::Printf("PH: [movetest] round %d, %s: free %d fixed %d movable %d; elsewhere %d, %d, %d", aRound, aStep, u.iFreePages, u.iAllocFixed,
			u.iAllocMovable, e.iFreePages, e.iAllocFixed, e.iAllocMovable);
	}

// The workers' pages are put into the best bank, which has no free page then; all free memory is elsewhere. One page in each 2 MB
// needs a page table of its own, and for that the kernel has to move a page out of the best bank.
static TInt Mover(TAny* aPtr)
	{
	TWork& w = *(TWork*)aPtr;
	const TInt KStep = 2 << 20;
	TInt tables = 512;
	RChunk c;
	while ((w.iError = c.CreateDisconnectedLocal(0, 0, KStep * tables)) != KErrNone && tables > 64)
		tables /= 2;
	// a page that goes away: every processor that runs this process has to forget it. The workers run on the others meanwhile. A move of a
	// page does this several times, so its time depends on it
	if (w.iError == KErrNone)
		{
		const TInt KTimes = 200;
		const TUint began = User::NTickCount();
		TInt k = 0;
		for (; k < KTimes && c.Commit(0, KPage) == KErrNone; ++k)
			{
			c.Base()[0] = 1;
			c.Decommit(0, KPage);
			}
		const TUint ms = User::NTickCount() - began;
		if (k)
			RDebug::Printf("PH: [movetest] a page comes and goes, with all processors told: %d us (%d times)", ms * 1000 / k, k);
		}
	TUint32* const count = w.iCounts;
	while (!gStop && w.iError == KErrNone)
		{
		w.iStep = 1;					// waits until all have stopped
		gPause = ETrue;
		for (TInt i = 0; i < KKeepers + KTalkers && w.iError == KErrNone; ++i)
			w.iError = gParked.Wait(10000000);
		if (w.iError != KErrNone)
			break;									// one of them does not go on
		w.iStep = 2;					// sorts the memory
		w.iError = Arrange();
		w.iStep = 3;					// writes the contents
		for (TInt p = 0; p < KKeepPages && w.iError == KErrNone; ++p)
			for (TInt i = 0; i < KWords; i += 93)
				((TUint32*)(gWork.Base() + (TIntPtr)p * KPage))[i] = count[p] + i;
		gPause = EFalse;
		for (TInt i = 0; i < KKeepers + KTalkers; ++i)
			gGo[i].Signal();
		Tell(w.iRounds, "before the tables");
		w.iStep = 4;					// makes page tables
		const TInt before = MovableInBest();
		TInt n = 0;
		TUint longest = 0;
		const TUint start = User::NTickCount();
		while (n < tables && !gStop)
			{
			const TUint one = User::NTickCount();
			if (c.Commit(n * KStep, KPage) != KErrNone)
				break;
			const TUint took = User::NTickCount() - one;
			if (took > longest)
				longest = took;
			c.Base()[n++ * (TIntPtr)KStep] = 1;
			}
		const TUint all = User::NTickCount() - start;
		if (longest > w.iLongest)
			w.iLongest = longest;
		Tell(w.iRounds, "with the tables");
		w.iTables += n;
		const TInt moved = Max(before - MovableInBest(), 0);
		w.iMoved += moved;
		if (w.iRounds < 12)
			RDebug::Printf("PH: [movetest] round %d: %d tables in %d ms, the slowest %d ms, %d pages moved", w.iRounds, n, all, longest, moved);
		w.iStep = 5;					// and removes them
		while (n > 0)
			c.Decommit(--n * KStep, KPage);
		++w.iRounds;
		}
	gEnd = ETrue;
	gPause = EFalse;
	for (TInt i = 0; i < KKeepers + KTalkers; ++i)
		gGo[i].Signal();
	c.Close();
	return w.iError;
	}

static TInt Test(TInt aSeconds)
	{
	SRamZoneUtilisation u;
	TUint most = 0;
	while (Bank(gBanks, u))
		{
		RDebug::Printf("PH: [movetest] bank %d: %d pages, %d free, %d fixed, %d movable", gBanks, u.iPhysPages, u.iFreePages, u.iAllocFixed + u.iAllocUnknown,
			u.iAllocMovable);
		if (u.iAllocFixed + u.iAllocUnknown > most)
			{
			most = u.iAllocFixed + u.iAllocUnknown;
			gBest = gBanks;
			}
		++gBanks;
		}
	Check("more than one bank of RAM", gBanks > 1, gBanks);
	RProcess other;
	TInt r = other.Create(RProcess().FileName(), _L("server"));
	Check("the second process", r == KErrNone, r);
	if (gBad)
		return gBad;
	TRequestStatus st, otherEnd;
	other.Rendezvous(st);
	other.Resume();
	User::WaitForRequest(st);
	Check("its server", st.Int() == KErrNone && other.ExitType() == EExitPending, st.Int());
	other.Logon(otherEnd);
	static TUint32 count[KKeepPages];
	gParked.CreateLocal(0);
	for (TInt i = 0; i < KKeepers + KTalkers; ++i)
		gGo[i].CreateLocal(0);
	r = gWork.CreateDisconnectedLocal(0, 0, KWorkPages * KPage);
	if (r == KErrNone)
		r = gWork.Commit(0, KWorkPages * KPage);
	Check("the workers' pages", r == KErrNone, r);
	if (gBad)
		return gBad;
	for (TInt p = 0; p < KKeepPages; ++p)
		for (TInt i = 0; i < KWords; i += 93)
			((TUint32*)(gWork.Base() + (TIntPtr)p * KPage))[i] = (count[p] = (TUint32)p * 1000) + i;
	const TInt n = KKeepers + KTalkers + 1;
	TWork w[n];
	RThread t[n];
	TRequestStatus end[n];
	r = TakeAll();
	RDebug::Printf("PH: [movetest] %d MB taken, page tables come from bank %d; free there %d pages, elsewhere %d", gFilled, gBest, FreeIn(ETrue), FreeIn(EFalse));
	Check("memory that can come and go outside that bank, MB", r == KErrNone && gSpares == KSparePieces, r == KErrNone ? gSpares : r);
	for (TInt i = 0; i < n && !gBad; ++i)
		{
		Mem::FillZ(&w[i], sizeof(TWork));
		w[i].iSeed = 1234567 * (i + 1);
		w[i].iCounts = count;
		w[i].iBase = gWork.Base();
		w[i].iPages = KKeepPages;
		w[i].iFrom = i;
		if (i >= KKeepers && i < n - 1)
			{
			w[i].iBase += (TIntPtr)(KKeepPages + (i - KKeepers) * KTalkPages) * KPage;
			w[i].iPages = KTalkPages;
			}
		TBuf<16> name;
		name.Format(_L("part%d"), i);
		r = t[i].Create(name, i < KKeepers ? Keeper : i < n - 1 ? Talker : Mover, 0x4000, NULL, &w[i]);
		Check("a thread", r == KErrNone, r);
		if (r == KErrNone)
			{
			t[i].SetPriority(EPriorityLess);
			t[i].Logon(end[i]);
			t[i].Resume();
			}
		}
	if (gBad)
		return gBad;							// (the end of the process takes the threads with it)
	TInt still = 0, last = -1;
	for (TInt s = 0; s < aSeconds && still < 15 && t[n - 1].ExitType() == EExitPending; ++s)
		{
		User::After(1000000);
		still = w[n - 1].iRounds * 8 + w[n - 1].iStep == last ? still + 1 : 0;
		last = w[n - 1].iRounds * 8 + w[n - 1].iStep;
		}
	gStop = ETrue;
	for (TInt s = 0; s < 150; ++s)					// 15 seconds for all to end
		{
		TInt left = 0;
		for (TInt i = 0; i < n; ++i)
			left += t[i].ExitType() == EExitPending;
		if (!left)
			break;
		User::After(100000);
		}
	TInt stuck = 0;
	for (TInt i = 0; i < n; ++i)
		if (t[i].ExitType() == EExitPending)
			{
			++stuck;
			RDebug::Printf("PH: [movetest] part%d does not go on: step %d, %d rounds, error %d", i, w[i].iStep, w[i].iRounds, w[i].iError);
			}
	Check("threads that hang", !stuck, stuck);
	if (stuck)
		return gBad;
	for (TInt k = 0; k < n; ++k)
		{
		const TInt i = n - 1 - k;				// the mover first, it ends the others
		User::WaitForRequest(end[i]);
		const char* const what = i < KKeepers ? "a thread that counts in its pages" : i < n - 1 ? "a thread that talks to the server" : "the thread that makes page tables";
		Check(what, t[i].ExitType() == EExitKill && w[i].iError == KErrNone && !w[i].iWrong && w[i].iRounds > 0, w[i].iError);
		RDebug::Printf("PH: [movetest]   exit type %d reason %d, %d rounds, %d wrong, first at %d", t[i].ExitType(), t[i].ExitReason(), w[i].iRounds,
			w[i].iWrong, w[i].iFirst);
		t[i].Close();
		}
	RDebug::Printf("PH: [movetest] %d page tables made, the slowest took %d ms", w[n - 1].iTables, w[n - 1].iLongest);
	Check("pages the kernel had to move", w[n - 1].iMoved >= 50, w[n - 1].iMoved);		// otherwise nothing was tested
	TInt wrong = 0, first = -1;
	for (TInt p = 0; p < KKeepPages; ++p)
		{
		const TUint32* const m = (const TUint32*)(gWork.Base() + (TIntPtr)p * KPage);
		for (TInt i = 0; i < KWords; i += 93)
			if (m[i] != count[p] + i)
				{
				if (!wrong++)
					first = p;
				break;
				}
		}
	Check("all pages at the end", !wrong, wrong ? first : KKeepPages);
	Check("the second process is alive", other.ExitType() == EExitPending, other.ExitReason());
	RTalk s;
	if (s.Connect() == KErrNone)
		{
		s.Stop();
		s.Close();
		User::WaitForRequest(otherEnd);
		}
	other.Close();
	for (TInt i = 0; i < KChunks; ++i)
		gFill[i].Close();
	gPad.Close();
	gWork.Close();
	return gBad;
	}

TInt E32Main()
	{
	TBuf<64> line;
	if (User::CommandLineLength() <= line.MaxLength())
		User::CommandLine(line);
	if (line == _L("server"))
		return Serve();
	TInt seconds = 20;
	TLex words(line);
	words.SkipSpace();
	words.Val(seconds);
	RDebug::Printf("PH: [movetest] start, %d s", seconds);
	const TInt bad = Test(seconds);
	RDebug::Printf("PH: [movetest] end: %d wrong", bad);
	return bad ? KErrGeneral : KErrNone;
	}
