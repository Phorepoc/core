// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phealloctest.cpp -- OURS: alignment and contents of random heap blocks, then the cost of the user-side allocator and of
// fast execs on this kernel (perf, 2026-10-26).
// The compositor's profile showed Exec::Heap() (the fast exec behind User::Alloc / User::Free) as its hottest
// address: this says whether one call is cheap (a few hundred ns: then the caller count is the problem) or not
// (then the fast-exec path is). Prints "PH: alloctest <case> <ns per op>".
#include <e32base.h>
#include <e32debug.h>
#include <hal.h>

static const TInt KN = 100000;
static TInt gTicksPerSecond;		// of User::FastCounter: 24 MHz on some machines, the processor's clock on others

static void Report(const char* aCase, TUint32 aTicks, TInt aOps)
	{
	const TUint ns = (TUint)((TUint64)aTicks * 1000000000 / (TUint)gTicksPerSecond / aOps);
	RDebug::Printf("PH: alloctest %s %u ns per op (%d ops)", aCase, ns, aOps);
	}

// Random blocks (three of four up to 64 bytes, as programs ask for; the others up to 4 KB) are allocated, resized and freed:
// each must start where the ABI promises and keep its contents. On x86-64 and AArch64 a block of 16 bytes or more starts on a 16-byte
// boundary (the compiler clears and copies such blocks with movaps); elsewhere a size that is a multiple of 8 gives 8.
static const TInt KBlocks = 4000;
static const TInt KSteps = 300000;
struct TBlock { TUint8* iPtr; TInt iSize; TUint8 iFill; };

static TInt gMisaligned;
static TInt gDamaged;

static void CheckAlign(const TBlock& aB)
	{
#if defined(__x86_64__) || defined(__aarch64__)
	const TUint mask = aB.iSize >= 16 ? 15 : 0;
#else
	const TUint mask = (aB.iSize & 7) ? 0 : 7;
#endif
	if (((TUint)(TUintPtr)aB.iPtr & mask) && gMisaligned++ < 5)
		RDebug::Printf("PH: alloctest MISALIGNED %d bytes at 0x%08x", aB.iSize, (TUint)(TUintPtr)aB.iPtr);
	}

static void CheckFill(const TBlock& aB, TInt aLen)
	{
	for (TInt i = 0; i < aLen; i++)
		if (aB.iPtr[i] != aB.iFill)
			{
			if (gDamaged++ < 5)
				RDebug::Printf("PH: alloctest DAMAGED %d bytes at 0x%08x, offset %d", aB.iSize, (TUint)(TUintPtr)aB.iPtr, i);
			return;
			}
	}

static void RandomBlocks()
	{
	TBlock* b = (TBlock*)User::AllocZ(KBlocks * sizeof(TBlock));
	if (!b)
		return;
	TUint32 r = 2463534242u;
	TInt failed = 0;
	const TInt cells0 = User::CountAllocCells();
	const TUint32 t0 = User::FastCounter();
	for (TInt n = 0; n < KSteps; n++)
		{
		r ^= r << 13; r ^= r >> 17; r ^= r << 5;
		TBlock& x = b[(r >> 4) % KBlocks];
		const TInt size = 1 + (((r >> 16) & 3) ? (r >> 18) % 64 : (r >> 18) % 4096);
		if (!x.iPtr)
			{
			x.iPtr = (TUint8*)User::Alloc(size);
			if (!x.iPtr) { failed++; continue; }
			}
		else if (r & 1)
			{
			CheckFill(x, x.iSize);
			User::Free(x.iPtr);
			x.iPtr = NULL;
			continue;
			}
		else
			{
			CheckFill(x, x.iSize);
			TUint8* p = (TUint8*)User::ReAlloc(x.iPtr, size);
			if (!p) { failed++; continue; }
			x.iPtr = p;
			CheckFill(x, Min(size, x.iSize));
			}
		x.iSize = size;
		x.iFill = (TUint8)n;
		Mem::Fill(x.iPtr, size, x.iFill);
		CheckAlign(x);
		}
	const TUint32 ticks = User::FastCounter() - t0;
	TInt asked = 0;
	for (TInt i = 0; i < KBlocks; i++)
		if (b[i].iPtr)
			asked += b[i].iSize;
	TInt given = 0;
	const TInt cells = User::AllocSize(given) - cells0;
	RDebug::Printf("PH: alloctest random blocks: %d live, %d bytes asked, %d given, heap %d KB", cells, asked, given, User::Heap().Size() >> 10);
	for (TInt i = 0; i < KBlocks; i++)
		if (b[i].iPtr)
			{
			CheckFill(b[i], b[i].iSize);
			User::Free(b[i].iPtr);
			}
	const TInt left = User::CountAllocCells() - cells0;
	User::Free(b);
	RDebug::Printf("PH: alloctest random blocks %s: %d misaligned, %d damaged, %d refused, %d left behind", gMisaligned || gDamaged || failed || left ? "FAILED" : "passed",
		gMisaligned, gDamaged, failed, left);
	Report("random block step", ticks, KSteps);
	}

// ---- TRAP: every level of a nest gets its own result, the cleanup stack is unwound exactly to the trap, and threads do not see
// each other's frames
static void CountDown(TAny* aCount)
	{
	--*(TInt*)aCount;
	}

static void NestL(TInt aDepth, TInt aLeaveAt, TInt& aPushed, TInt& aWrong)
	{
	++aPushed;
	CleanupStack::PushL(TCleanupItem(CountDown, &aPushed));
	if (aDepth == aLeaveAt)
		User::Leave(-1000 - aDepth);
	if (aDepth < 6)
		{
		const TInt before = aPushed;
		TRAPD(r, NestL(aDepth + 1, aLeaveAt, aPushed, aWrong));
		// the level that leaves is caught by the one above it; every other level returns
		if (r != (aDepth + 1 == aLeaveAt ? -1001 - aDepth : KErrNone) || aPushed != before)
			++aWrong;
		}
	CleanupStack::PopAndDestroy();
	}

static TInt TrapThread(TAny* aWrong)
	{
	CTrapCleanup* const cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TInt wrong = 0;
	const RThread self;
	const TThreadId id = self.Id();
	for (TInt i = 0; i < 20000; ++i)
		{
		TInt pushed = 0;
		TRAPD(r, NestL(0, i % 9, pushed, wrong));		// 7 and 8: no leave at all
		if (r != (i % 9 == 0 ? -1000 : KErrNone) || pushed != 0 || self.Id() != id || User::TrapHandler() == NULL)
			++wrong;
		}
	delete cleanup;
	*(TInt*)aWrong = wrong;
	return KErrNone;
	}

static void Traps()
	{
	const TInt KThreads = 6;
	RThread t[KThreads];
	TRequestStatus s[KThreads];
	TInt wrong[KThreads];
	TInt bad = 0;
	for (TInt i = 0; i < KThreads; ++i)
		{
		wrong[i] = -1;
		TInt r = t[i].Create(KNullDesC, TrapThread, 0x4000, NULL, &wrong[i]);
		if (r != KErrNone)
			{
			RDebug::Printf("PH: alloctest trap: no thread %d", r);
			return;
			}
		t[i].Logon(s[i]);
		t[i].Resume();
		}
	for (TInt i = 0; i < KThreads; ++i)
		{
		User::WaitForRequest(s[i]);
		if (s[i] != KErrNone || t[i].ExitType() != EExitKill || wrong[i] != 0)
			++bad;
		t[i].Close();
		}
	RDebug::Printf("PH: alloctest traps %s: %d of %d threads wrong", bad ? "FAILED" : "passed", bad, KThreads);
	}

static void NothingL(volatile TInt& aSink)
	{
	++aSink;
	}

GLDEF_C TInt E32Main()
	{
	if (HAL::Get(HAL::EFastCounterFrequency, gTicksPerSecond) != KErrNone || gTicksPerSecond <= 0)
		return KErrNotSupported;
	RandomBlocks();
	Traps();
	volatile TInt sink = 0;
	TUint32 t0 = User::FastCounter();
	for (TInt i = 0; i < KN; i++) sink += i;
	Report("empty loop", User::FastCounter() - t0, KN);

	t0 = User::FastCounter();
	for (TInt i = 0; i < KN; i++) sink += (TInt)User::FastCounter();
	Report("fast exec FastCounter", User::FastCounter() - t0, KN);

	t0 = User::FastCounter();
	for (TInt i = 0; i < KN; i++) sink += (TInt)&User::Allocator();
	Report("fast exec Heap (User::Allocator)", User::FastCounter() - t0, KN);

	t0 = User::FastCounter();
	for (TInt i = 0; i < KN; i++) sink += (TInt)User::NTickCount();
	Report("fast exec NTickCount", User::FastCounter() - t0, KN);

	t0 = User::FastCounter();
	for (TInt i = 0; i < KN; i++) { TRAP_IGNORE(NothingL(sink)); }
	Report("TRAP without a leave", User::FastCounter() - t0, KN);

	t0 = User::FastCounter();
	for (TInt i = 0; i < KN; i++) { TRAP_IGNORE(User::Leave(KErrGeneral)); }
	Report("TRAP with a leave", User::FastCounter() - t0, KN);

	t0 = User::FastCounter();
	for (TInt i = 0; i < KN; i++) { TAny* p = User::Alloc(64); User::Free(p); }
	Report("User::Alloc+Free 64 B", User::FastCounter() - t0, KN);

	RAllocator& h = User::Allocator();
	t0 = User::FastCounter();
	for (TInt i = 0; i < KN; i++) { TAny* p = h.Alloc(64); h.Free(p); }
	Report("RAllocator::Alloc+Free 64 B (allocator held)", User::FastCounter() - t0, KN);

	const TInt kBig = KN / 100;
	t0 = User::FastCounter();
	for (TInt i = 0; i < kBig; i++) { TAny* p = User::Alloc(64 * 1024); User::Free(p); }
	Report("User::Alloc+Free 64 KB", User::FastCounter() - t0, kBig);

	t0 = User::FastCounter();
	for (TInt i = 0; i < kBig; i++) { TAny* p = User::Alloc(1024 * 1024); User::Free(p); }
	Report("User::Alloc+Free 1 MB", User::FastCounter() - t0, kBig);
	const TInt KLines = 50;
	t0 = User::FastCounter();
	for (TInt i = 0; i < KLines; ++i)
		RDebug::Printf("PH: alloctest: a message of a hundred characters, to see how long a program waits for the log port. %02d", i);
	Report("a message of 100 characters", User::FastCounter() - t0, KLines);

	RDebug::Printf("PH: alloctest done (%d)", (TInt)sink & 1);
	return KErrNone;
	}
