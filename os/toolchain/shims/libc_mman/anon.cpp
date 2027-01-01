// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// anon.cpp -- memory that belongs to no file for mmap(), munmap(), mprotect(), madvise() and msync() (mmap.cpp), for LP64 programs.
//
// It comes from arenas: disconnected chunks, whose pages are reserved first and get RAM when they are made accessible. A second kind of
// arena has the code attribute (the kernel takes it on any kind of chunk, sexec.cpp ChunkCreate): only there can code run, and only memory
// asked for with PROT_EXEC or MAP_JIT comes from there. A request of 2 GB or more is an RChunk::CreateLarge chunk.
//
// Where this is less than POSIX:
//   1. A page is there or not there. PROT_NONE on fresh memory really faults; PROT_READ stays writable, and memory with PROT_NONE set after
//      use stays readable until madvise(MADV_DONTNEED) or munmap: the system has no call to change the rights of a mapped page.
//   2. RAM is given at once, not at the first touch.
//   3. MADV_DONTNEED on accessible pages clears them but gives no RAM back (point 2: they would need new RAM at once).
//   4. MAP_SHARED is seen by this process only: there is no fork() to share it with.
//   5. The address asked for is a wish that is never fulfilled, unless with MAP_FIXED inside memory of this allocator.
#include <e32def.h>
#ifdef __LP64__
#include <e32std.h>
#include <e32std_private.h>
#include <e32hal.h>
#include <e32atomics.h>
#include <u32std.h>

#include "anon.h"

typedef __SIZE_TYPE__ size_t_;

extern "C" {
int* __errno(void);
void* calloc(size_t_, size_t_);		// goes on behind the end of the program's heap
void* malloc(size_t_);
void free(void*);
}

namespace {

// the values of our <sys/mman.h> / <errno.h>
enum { KProtNone = 0, KProtExec = 4, KMapShared = 1, KMapPrivate = 2, KMapFixed = 0x10, KMapJit = 0x800 };
enum { KENoMem = 12, KEAcces = 13, KEInval = 22 };
enum { KMadvDontNeed = 4, KMadvFree = 8 };

const TInt KShift = 12, KPage = 1 << KShift;
const TInt KArenaPages = (256 << 20) >> KShift;				// one arena; a larger request gets its own
const TInt KOwnArenaPages = (64 << 20) >> KShift;

// the state of a page
enum { EFree = 0, EReserved = 1, ECommitted = 2, EClosed = 3 };	// EClosed: has its contents, PROT_NONE asked for

class TCodeInfo : public TChunkCreateInfo
	{
public:
	void SetCodePages() { iType |= TChunkCreate::ECode; }
	};

// The states of KBlock pages: one for all of them, or a byte for each where they differ. So 64 GB that are only reserved cost 64 KB here
const TInt KBlockShift = 12, KBlock = 1 << KBlockShift;
struct TBlock
	{
	TUint8* iEach;		// 0: all are iAll
	TUint8 iAll;
	};

struct TArena
	{
	TArena* iNext;
	RChunk iChunk;
	TUint8* iBase;
	TInt iPages, iUsed, iHint;
	TBool iCode, iOwn;
	TBlock iBlock[1];

	inline TInt State(TInt aPage) const
		{
		const TBlock& b = iBlock[aPage >> KBlockShift];
		return b.iEach ? b.iEach[aPage & (KBlock - 1)] : b.iAll;
		}
	// how many pages from aPage on, not beyond aEnd, are known to have its state without a look at each
	inline TInt Same(TInt aPage, TInt aEnd) const
		{
		return iBlock[aPage >> KBlockShift].iEach ? 1 : Min((aPage | (KBlock - 1)) + 1, aEnd) - aPage;
		}
	TInt Prepare(TInt aFirst, TInt aCount);
	void Set(TInt aFirst, TInt aCount, TInt aState);
	};

// Before the states in a range change: a block of which the range is only a part gets its bytes. Nothing has happened yet when there is no memory for them
TInt TArena::Prepare(TInt aFirst, TInt aCount)
	{
	const TInt at[2] = { aFirst, aFirst + aCount };
	for (TInt i = 0; i < 2; i++)
		{
		if (!(at[i] & (KBlock - 1)) || at[i] >= iPages)
			continue;
		TBlock& b = iBlock[at[i] >> KBlockShift];
		if (b.iEach)
			continue;
		TUint8* const each = (TUint8*)malloc(KBlock);
		if (!each)
			return KErrNoMemory;
		Mem::Fill(each, KBlock, b.iAll);
		b.iEach = each;
		}
	return KErrNone;
	}

void TArena::Set(TInt aFirst, TInt aCount, TInt aState)
	{
	const TInt end = aFirst + aCount;
	while (aFirst < end)
		{
		TBlock& b = iBlock[aFirst >> KBlockShift];
		const TInt in = aFirst & (KBlock - 1), n = Min(KBlock - in, end - aFirst);
		if (n == KBlock || (!in && end == iPages))
			{
			free(b.iEach);
			b.iEach = 0;
			b.iAll = (TUint8)aState;
			}
		else if (b.iEach)
			Mem::Fill(b.iEach + in, n, aState);
		aFirst += n;
		}
	}

TArena* gArenas;
RFastLock gLock;
TUint32 gLockState;								// 0 none, 1 being made, 2 there

struct TLock
	{
	TLock()
		{
		if (__e32_atomic_load_acq32(&gLockState) != 2)
			{
			TUint32 none = 0;
			if (__e32_atomic_cas_ord32(&gLockState, &none, 1))
				{
				if (gLock.CreateLocal() != KErrNone)
					User::Panic(_L("mmap"), KErrNoMemory);
				__e32_atomic_store_rel32(&gLockState, 2);
				}
			else
				while (__e32_atomic_load_acq32(&gLockState) != 2)
					User::AfterHighRes(100);
			}
		gLock.Wait();
		}
	~TLock() { gLock.Signal(); }
	};

inline TInt Pages(size_t_ aLen) { return (TInt)((aLen + KPage - 1) >> KShift); }

void* Fail(TInt aErr) { *__errno() = aErr; return (void*)-1; }
int FailInt(TInt aErr) { *__errno() = aErr; return -1; }

TArena* NewArena(TInt aPages, TBool aCode, TBool aOwn)
	{
	TArena* a = (TArena*)calloc(1, sizeof(TArena) + (aPages >> KBlockShift) * sizeof(TBlock));
	if (!a)
		return 0;
	TCodeInfo i;
	new (&a->iChunk) RChunk;
	TInt e = KErrNotSupported;
	if (aPages <= KMaxTInt >> KShift)
		{
		i.SetDisconnected(0, 0, aPages << KShift);
		if (aCode)
			i.SetCodePages();
		i.SetClearByte(0);
		e = a->iChunk.Create(i);
		}
	else if (!aCode)
		e = a->iChunk.CreateLarge((TInt64)aPages << KShift, EOwnerProcess, 0);
	if (e != KErrNone)
		{
		free(a);
		return 0;
		}
	a->iBase = a->iChunk.Base();
	a->iPages = aPages;
	a->iCode = aCode;
	a->iOwn = aOwn;
	a->iNext = gArenas;
	gArenas = a;
	return a;
	}

void CloseIfEmpty(TArena* a)
	{
	if (a->iUsed)
		return;
	TArena** p = &gArenas;
	if (!a->iOwn)								// keep one empty arena of each kind: no reserve/release ping-pong
		{
		TInt same = 0;
		for (TArena* b = gArenas; b; b = b->iNext)
			same += !b->iOwn && b->iCode == a->iCode;
		if (same < 2)
			return;
		}
	while (*p != a)
		p = &(*p)->iNext;
	*p = a->iNext;
	a->iChunk.Close();
	for (TInt i = (a->iPages - 1) >> KBlockShift; i >= 0; i--)
		free(a->iBlock[i].iEach);
	free(a);
	}

// the arena that holds all of [aAt, aAt + aLen)
TArena* Find(const void* aAt, size_t_ aLen)
	{
	const TUint8* p = (const TUint8*)aAt;
	for (TArena* a = gArenas; a; a = a->iNext)
		if (p >= a->iBase && p < a->iBase + ((size_t_)a->iPages << KShift))
			return aLen <= ((size_t_)a->iPages << KShift) - (p - a->iBase) ? a : 0;
	return 0;
	}

TInt FindFree(const TArena* a, TInt aPages)
	{
	for (TInt turn = 0; turn < 2; turn++)
		{
		TInt run = 0;
		for (TInt i = turn ? 0 : a->iHint; i < a->iPages; )
			{
			const TInt n = a->Same(i, a->iPages);
			run = a->State(i) == EFree ? run + n : 0;
			i += n;
			if (run >= aPages)
				return i - run;
			}
		if (!a->iHint)
			break;
		}
	return -1;
	}

// calls aFn for every run of pages of equal state
template <class F> TInt Runs(TArena* a, TInt aFirst, TInt aCount, F aFn)
	{
	const TInt end = aFirst + aCount;
	while (aFirst < end)
		{
		const TInt s = a->State(aFirst);
		TInt n = a->Same(aFirst, end);
		while (aFirst + n < end && a->State(aFirst + n) == s)
			n += a->Same(aFirst + n, end);
		const TInt e = aFn(s, aFirst, n);
		if (e != KErrNone)
			return e;
		aFirst += n;
		}
	return KErrNone;
	}

// an arena can be larger than 2 GB
TInt Commit(TArena* a, TInt f, TInt n) { return a->iChunk.CommitLarge((TInt64)f << KShift, (TInt64)n << KShift); }
void Decommit(TArena* a, TInt f, TInt n) { a->iChunk.DecommitLarge((TInt64)f << KShift, (TInt64)n << KShift); }
const size_t_ KLongest = (size_t_)1 << 40;

struct FAllUsed { TInt operator()(TInt s, TInt, TInt) const { return s == EFree ? KErrNotFound : KErrNone; } };

struct FOpen									// PROT_READ / WRITE / EXEC
	{
	TArena* a;
	TInt operator()(TInt s, TInt f, TInt n) const
		{
		if (s == EReserved)
			{
			const TInt e = Commit(a, f, n);
			if (e != KErrNone)
				return e;						// what was opened before stays open, as POSIX allows
			}
		a->Set(f, n, ECommitted);
		return KErrNone;
		}
	};

struct FTo										// takes the RAM away; the pages end as reserved or free
	{
	TArena* a;
	TUint8 iTo;
	TInt operator()(TInt s, TInt f, TInt n) const
		{
		if (s >= ECommitted)
			Decommit(a, f, n);
		if (s != EFree && iTo == EFree)
			a->iUsed -= n;
		a->Set(f, n, iTo);
		return KErrNone;
		}
	};

struct FClose
	{
	TArena* a;
	TInt operator()(TInt s, TInt f, TInt n) const
		{
		if (s == ECommitted)
			a->Set(f, n, EClosed);
		return KErrNone;
		}
	};

struct FDontNeed
	{
	TArena* a;
	TInt operator()(TInt s, TInt f, TInt n) const
		{
		if (s == EClosed)
			{
			FTo to = { a, EReserved };
			return to(s, f, n);
			}
		if (s == ECommitted)
			for (TInt i = 0; i < n; i += 4096)	// (Mem::FillZ takes a TInt length)
				Mem::FillZ(a->iBase + ((size_t_)(f + i) << KShift), Min(n - i, 4096) << KShift);
		return KErrNone;
		}
	};

} // namespace

extern "C" {

// is the address in an arena? Then the functions below answer for it, otherwise the file mappings do
int phe_anon_has(const void* aAt)
	{
	if (!__e32_atomic_load_acq32(&gLockState))
		return 0;
	TLock lock;
	return Find(aAt, 0) != 0;
	}

int phe_anon_munmap(void* aAt, size_t_ aLen)
	{
	if (!aLen || ((size_t_)aAt & (KPage - 1)))
		return FailInt(KEInval);
	TLock lock;
	TArena* a = Find(aAt, aLen);
	if (!a)
		return FailInt(KEInval);
	const TInt first = (TInt)(((TUint8*)aAt - a->iBase) >> KShift);
	if (a->Prepare(first, Pages(aLen)) != KErrNone)
		return FailInt(KENoMem);
	FTo to = { a, EFree };
	Runs(a, first, Pages(aLen), to);
	if (first < a->iHint)
		a->iHint = first;
	CloseIfEmpty(a);
	return 0;
	}

int phe_anon_mprotect(const void* aAt, size_t_ aLen, int aProt)
	{
	if ((size_t_)aAt & (KPage - 1))
		return FailInt(KEInval);
	if (!aLen)
		return 0;
	TLock lock;
	TArena* a = Find(aAt, aLen);
	if (!a)
		return FailInt(KENoMem);
	const TInt first = (TInt)(((const TUint8*)aAt - a->iBase) >> KShift), n = Pages(aLen);
	if (Runs(a, first, n, FAllUsed()) != KErrNone || a->Prepare(first, n) != KErrNone)
		return FailInt(KENoMem);
	if ((aProt & KProtExec) && !a->iCode)
		return FailInt(KEAcces);				// this memory can never run code: said, not pretended
	if (aProt == KProtNone)
		{
		FClose close = { a };
		Runs(a, first, n, close);
		return 0;
		}
	FOpen open = { a };
	return Runs(a, first, n, open) == KErrNone ? 0 : FailInt(KENoMem);
	}

void* phe_anon_mmap(void* aAt, size_t_ aLen, int aProt, int aFlags)
	{
	if (!aLen || !(aFlags & (KMapShared | KMapPrivate)))
		return Fail(KEInval);
	if (aLen > KLongest)
		return Fail(KENoMem);
	const TInt n = Pages(aLen);
	const TBool code = (aProt & KProtExec) || (aFlags & KMapJit);
	TUint8* at = 0;
		{
		TLock lock;
		TArena* a = 0;
		TInt first = -1;
		if (aFlags & KMapFixed)
			{
			if ((size_t_)aAt & (KPage - 1))
				return Fail(KEInval);
			a = Find(aAt, aLen);
			if (!a)
				return Fail(KENoMem);			// other addresses are not ours to give
			if ((aProt & KProtExec) && !a->iCode)
				return Fail(KEAcces);
			first = (TInt)(((TUint8*)aAt - a->iBase) >> KShift);
			if (a->Prepare(first, n) != KErrNone)
				return Fail(KENoMem);
			FTo to = { a, EFree };
			Runs(a, first, n, to);				// "any previous mappings shall be removed"
			}
		else if (n >= KOwnArenaPages)
			{
			a = NewArena(n, code, ETrue);
			first = 0;
			}
		else
			{
			for (a = gArenas; a; a = a->iNext)
				if (!a->iOwn && a->iCode == code && a->iPages - a->iUsed >= n && (first = FindFree(a, n)) >= 0)
					break;
			for (TInt size = KArenaPages; !a && size >= n; size >>= 1)		// little address space left: a smaller one will do
				{
				a = NewArena(size, code, EFalse);
				first = 0;
				}
			}
		if (!a)
			return Fail(KENoMem);
		if (a->Prepare(first, n) != KErrNone)
			{
			CloseIfEmpty(a);
			return Fail(KENoMem);
			}
		a->Set(first, n, EReserved);
		a->iUsed += n;
		if (first == a->iHint)
			a->iHint = first + n;
		at = a->iBase + ((size_t_)first << KShift);
		if (aProt != KProtNone)
			{
			FOpen open = { a };
			if (Runs(a, first, n, open) != KErrNone)
				{
				FTo to = { a, (aFlags & KMapFixed) ? (TUint8)EReserved : (TUint8)EFree };
				Runs(a, first, n, to);
				if (!(aFlags & KMapFixed) && first < a->iHint)
					a->iHint = first;
				CloseIfEmpty(a);
				return Fail(KENoMem);
				}
			}
		}
	return at;
	}

int phe_anon_madvise(void* aAt, size_t_ aLen, int aAdvice)
	{
	if ((size_t_)aAt & (KPage - 1))
		return FailInt(KEInval);
	if (aAdvice != KMadvDontNeed && aAdvice != KMadvFree)
		return 0;								// the others are hints without a meaning here
	if (!aLen)
		return 0;
	TLock lock;
	TArena* a = Find(aAt, aLen);
	const TInt first = a ? (TInt)(((TUint8*)aAt - a->iBase) >> KShift) : 0;
	if (!a || Runs(a, first, Pages(aLen), FAllUsed()) != KErrNone)
		return FailInt(KENoMem);
	if (aAdvice == KMadvFree)					// "may" lose the contents: nothing to win by clearing them (point 3)
		return 0;
	if (a->Prepare(first, Pages(aLen)) != KErrNone)
		return FailInt(KENoMem);
	FDontNeed f = { a };
	Runs(a, first, Pages(aLen), f);
	return 0;
	}

} // extern "C"

#endif // __LP64__
