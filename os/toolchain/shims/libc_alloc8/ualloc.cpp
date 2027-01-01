// Copyright (c) 1998-2009 Nokia Corporation and/or its subsidiary(-ies).
// All rights reserved.
// This component and the accompanying materials are made available
// under the terms of "Eclipse Public License v1.0"
// which accompanies this distribution, and is available
// at the URL "http://www.eclipse.org/legal/epl-v10.html".
//
// Initial Contributors:
// Nokia Corporation - initial contribution.
//
// Contributors:
// The Phorepoc Authors - every request rounded up to a multiple of 8 (8-byte-aligned blocks); LP64: memory past the heap's maximum.
//
// Description:
// Open C's malloc/realloc/free (libc/src/ualloc.cpp). RHybridHeap's slab allocator serves requests up to
// 60 bytes from slabs whose cell sizes grow in 4-byte steps (RHybridHeap::SlabConfig), so a 12-byte cell
// sits at 4 mod 8 in every other slot. C code written for other C libraries relies on malloc() returning
// 8-byte-aligned blocks: GLib keeps lock bits in the low three bits of a GData pointer
// (G_DATALIST_FLAGS_MASK_INTERNAL), so a GData at 4 mod 8 is cut to the cell before it and g_datalist_*
// reads garbage. A size that is a multiple of 8 gives a slab cell size that is a multiple of 8, hence an
// 8-aligned address; larger requests come from the Doug Lea part, already 8-aligned.
//
// LP64: a heap ends at the maximum its program was built with (EPOCHEAPSIZE) and can never be larger than 2 GB, because
// RAllocator measures in TInt. What the program's heap cannot give comes from further heaps, and a block
// of KOwnChunk or more from a chunk of its own (RChunk::CreateLarge), so that a program can use all the memory of the
// device. As long as the heap has room every block is a cell of it, as before; one from elsewhere goes back with free(),
// not with User::Free().
//

#include <e32std.h>
#include <stdlib.h> //size_t
#include <errno.h>

static inline size_t Round8(size_t aBytes) { return (aBytes + 7) & ~(size_t)7; }

#if defined(__SYMBIAN_LP64__)
#include <e32std_private.h>
#include <e32atomics.h>
#include <string.h>

namespace {

const size_t KHeapMost = KMaxTInt / 2;			// more than this is never asked of a heap
const size_t KOwnChunk = 16 << 20;
const size_t KMost = (size_t)1 << 40;
const TInt KFurtherChunk = 1 << 30;				// (the kernel puts chunks of this size outside the 4 GB that all small ones share)
const size_t KPage = 0x1000;

// a further heap, or one block in its own chunk
struct TPart
	{
	TUint8* iBase;
	size_t iSize;								// what it reserves
	size_t iUsed;								// a block: the bytes with memory; 0 for a heap
	RHeap* iHeap;								// NULL: a block
	RChunk iChunk;								// of a block
	};

TPart* gParts;									// sorted by address, in a chunk of its own
TInt gCount, gRoom;
RHeap* gNewest;									// the further heap that gave the last block
TUint32 gLockState;								// 0 none, 1 being made, 2 there
TInt gHandles[2];								// (no objects with constructors: malloc is called before those of this library have run)
#define gTable (*(RChunk*)&gHandles[0])
#define gLock (*(RFastLock*)&gLockStore)
TInt64 gLockStore[(sizeof(RFastLock) + 7) / 8];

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
					User::Panic(_L("malloc"), KErrNoMemory);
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

// the first part behind aAt; the one before it is the only one that can hold aAt
TInt After(const TUint8* aAt)
	{
	TInt low = 0, high = gCount;
	while (low < high)
		{
		const TInt mid = (low + high) / 2;
		if (gParts[mid].iBase <= aAt)
			low = mid + 1;
		else
			high = mid;
		}
	return low;
	}

TPart* Holds(const void* aAt)
	{
	const TInt i = After((const TUint8*)aAt) - 1;
	return i >= 0 && (size_t)((const TUint8*)aAt - gParts[i].iBase) < gParts[i].iSize ? gParts + i : NULL;
	}

TBool Add(const TPart& aPart)					// (the lock is held)
	{
	if (gCount == gRoom)
		{
		const TInt most = 1 << 20;
		if (!gParts)
			{
			if (gTable.CreateLocal(KPage, most) != KErrNone)
				return EFalse;
			gParts = (TPart*)gTable.Base();
			}
		else if (gTable.Size() >= most || gTable.Adjust(gTable.Size() + KPage) != KErrNone)
			return EFalse;
		gRoom = gTable.Size() / sizeof(TPart);
		}
	const TInt i = After(aPart.iBase);
	memmove(gParts + i + 1, gParts + i, (gCount - i) * sizeof(TPart));
	gParts[i] = aPart;
	__e32_atomic_store_rel32(&gCount, gCount + 1);
	return ETrue;
	}

// anything outside the heap yet? (a thread that frees such a block has seen the count it was added with)
inline TBool Any() { return __e32_atomic_load_acq32(&gCount) != 0; }

// the further heap aAt lies in, or NULL; aBlock = it is a block of its own
RHeap* HeapOf(const void* aAt, TBool& aBlock)
	{
	aBlock = EFalse;
	if (!aAt || !Any())
		return NULL;
	TLock lock;
	const TPart* p = Holds(aAt);
	if (!p)
		return NULL;
	aBlock = !p->iHeap;
	return p->iHeap;
	}

void* NewBlock(size_t aBytes)
	{
	TPart p;
	p.iHeap = NULL;
	p.iUsed = (aBytes + KPage - 1) & ~(KPage - 1);
	p.iSize = Max(p.iUsed * 2, (size_t)KFurtherChunk);	// room to grow where it is: only addresses
	TInt e = p.iChunk.CreateLarge(p.iSize, EOwnerProcess, 0);
	if (e != KErrNone)
		e = p.iChunk.CreateLarge(p.iSize = p.iUsed, EOwnerProcess, 0);
	if (e != KErrNone)
		return NULL;
	p.iBase = p.iChunk.Base();
	if (p.iChunk.CommitLarge(0, p.iUsed) == KErrNone)
		{
		TLock lock;
		if (Add(p))
			return p.iBase;
		}
	p.iChunk.Close();
	return NULL;
	}

void FreeBlock(void* aAt)
	{
	RChunk c;
		{
		TLock lock;
		TPart* const p = Holds(aAt);
		if (!p || p->iBase != aAt)
			User::Panic(_L("malloc"), KErrBadHandle);	// (no block starts here)
		c = p->iChunk;
		memmove(p, p + 1, (gParts + gCount - (p + 1)) * sizeof(TPart));
		__e32_atomic_store_rel32(&gCount, gCount - 1);
		}
	c.Close();
	}

// what the thread's own heap could not give
void* Further(size_t aBytes)
	{
	if (aBytes >= KOwnChunk)
		return NewBlock(aBytes);
	const TInt n = (TInt)aBytes;
	TLock lock;
	for (TInt i = gCount - 1; i >= 0; i--)
		if (gParts[i].iHeap && gParts[i].iHeap != gNewest)
			if (void* at = gParts[i].iHeap->Alloc(n))
				{
				__e32_atomic_store_rel_ptr(&gNewest, gParts[i].iHeap);
				return at;
				}
	TPart p;
	p.iSize = KFurtherChunk;
	p.iUsed = 0;
	RChunk chunk;
	if (chunk.CreateDisconnectedLocal(0, 0, KFurtherChunk, EOwnerProcess) != KErrNone)
		return NULL;
	p.iBase = chunk.Base();								// (a heap keeps its large cells below its own data: only the chunk knows where it begins)
	p.iHeap = UserHeap::ChunkHeap(chunk, 0x10000, 1 << 20, KFurtherChunk, 0, EFalse, UserHeap::EChunkHeapDuplicate);
	chunk.Close();
	if (!p.iHeap)
		return NULL;
	void* const at = p.iHeap->Alloc(n);
	if (!at || !Add(p))
		{
		p.iHeap->Close();
		return NULL;
		}
	__e32_atomic_store_rel_ptr(&gNewest, p.iHeap);
	return at;
	}

void* Get(size_t aBytes)
	{
	if (RHeap* h = (RHeap*)__e32_atomic_load_acq_ptr(&gNewest))	// the heap is full: first where the last block came from
		if (aBytes < KOwnChunk)
			if (void* at = h->Alloc((TInt)aBytes))
				return at;
	void* at = aBytes < KHeapMost ? User::Alloc((TInt)aBytes) : NULL;
	return at ? at : Further(aBytes);
	}

// another size for a block of its own, in place; what does not fit there moves
void* Resize(void* aAt, size_t aBytes)
	{
	const size_t pages = (aBytes + KPage - 1) & ~(KPage - 1);
	size_t old = 0;
		{
		TLock lock;
		TPart* const p = Holds(aAt);
		if (!p || p->iBase != aAt)
			User::Panic(_L("malloc"), KErrBadHandle);
		old = p->iUsed;
		if (pages && pages <= p->iSize)
			{
			if (pages > old && p->iChunk.CommitLarge(old, pages - old) != KErrNone)
				return NULL;
			if (pages < old)
				p->iChunk.DecommitLarge(pages, old - pages);
			p->iUsed = pages;
			return aAt;
			}
		}
	void* const to = aBytes ? Get(aBytes) : NULL;
	if (to)
		memcpy(to, aAt, Min(old, aBytes));
	if (to || !aBytes)
		FreeBlock(aAt);
	return to;
	}

} // namespace
#endif

// We use the EPOC32 memory allocation which is already
// thread-safe, so we don't need the _malloc_r variants

extern "C" {

EXPORT_C void* malloc (size_t nbytes)
	{
#if defined(__SYMBIAN_LP64__)
	void* const at = nbytes <= KMost ? Get(Round8(nbytes)) : NULL;
	if (!at)
		errno = ENOMEM;
	return at;
#else
	if (nbytes >= (KMaxTInt/2))
		{
		errno = ENOMEM;
		return NULL;
		}

	TAny *Tptr = User::Alloc(Round8(nbytes));
	if(Tptr == NULL)
		errno = ENOMEM;

	return Tptr;
#endif
	}

EXPORT_C void* realloc (void *p, size_t nbytes)
	{
#if defined(__SYMBIAN_LP64__)
	if (!p)
		return malloc(nbytes);
	const size_t n = Round8(nbytes);
	TBool block;
	RHeap* const h = HeapOf(p, block);
	void* at = NULL;
	if (nbytes > KMost)
		;
	else if (block)
		at = Resize(p, n);
	else
		{
		if (n < KHeapMost)
			at = h ? h->ReAlloc(p, (TInt)n) : User::ReAlloc(p, (TInt)n);
		if (!at && n)							// no room there: somewhere else
			{
			at = Get(n);
			if (at)
				{
				memcpy(at, p, Min((size_t)(h ? h->AllocLen(p) : User::AllocLen(p)), n));
				if (h)
					h->Free(p);
				else
					User::Free(p);
				}
			}
		}
	if (!at)
		errno = ENOMEM;
	return at;
#else
	if (nbytes >= (KMaxTInt/2))
		{
		errno = ENOMEM;
		return NULL;
		}

	TAny *Tptr = User::ReAlloc(p, Round8(nbytes));
	if(Tptr == NULL)
		errno = ENOMEM;

	return Tptr;
#endif
	}

EXPORT_C void free (void *p)
	{
#if defined(__SYMBIAN_LP64__)
	TBool block;
	RHeap* const h = HeapOf(p, block);
	if (block)
		{
		FreeBlock(p);
		return;
		}
	if (h)
		{
		h->Free(p);
		return;
		}
#endif
	User::Free(p);
	}

} // extern "C"
