// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phgmem.h -- OURS: system-wide graphics memory accounting, the data behind EGL_NOK_resource_profiling (libegl_front.cpp)
// and so behind the real GOOM monitor. Nokia's GPU driver answered from its own pool; here graphics memory is ordinary RAM
// held by whichever process renders (the OpenVG RI allocates its images and surfaces from the caller's heap: for Alf
// that is the window server's). Every renderer instance lives in its own process, while GOOM asks from AknCapServer --
// so the counters sit in one global chunk, one slot per process:
//   bytes     graphics memory this process holds now (RI image/surface pixels: riImage.cpp)
//   peak      the most it ever held
//   allocs    allocations made (with bytes falling back, a growing count is churn, not a leak)
//   headroom  how much more the pool those pixels come from can still give (its limit - what the process holds)
// A slot whose process has died is taken back (its memory went with it).
#ifndef PHGMEM_H
#define PHGMEM_H
#include <e32std.h>
#include <e32atomics.h>
#include <e32hal.h>
#include <e32svr.h>

namespace PhGMem
	{
	const TInt KSlots = 64;
	const TUint32 KMagic = 0x4d454d47;		// "GMEM"
	struct TSlot
		{
		volatile TUint32 iPid;
		volatile TInt32 iBytes;
		volatile TInt32 iPeak;
		volatile TUint32 iAllocs;
		volatile TInt32 iHeadroom;
		};
	struct TTable
		{
		volatile TUint32 iMagic;
		TSlot iSlots[KSlots];
		};

	inline TBool Alive(TUint32 aPid)
		{
		RProcess p;
		if (p.Open(TProcessId(aPid)) != KErrNone)
			return EFalse;
		const TBool alive = p.ExitType() == EExitPending;
		p.Close();
		return alive;
		}

	// the table, mapped into this process (NULL if the chunk cannot be had). Several threads can come here at once: each
	// opens the chunk with a handle of its own, the first one's stays
	inline TTable* Table()
		{
		static TAny* volatile table;
		if (table)
			return (TTable*)table;
		_LIT(KName, "PhGfxMem");
		RChunk chunk;
		TInt r = chunk.CreateGlobal(KName, sizeof(TTable), sizeof(TTable));
		if (r == KErrAlreadyExists)
			{
			r = chunk.OpenGlobal(KName, EFalse);
			// The kernel lets a chunk be found by its name before it has given it memory: a write in that moment ends the
			// thread. Asking for the size here gives it the memory; nothing happens if it has it already.
			if (r == KErrNone)
				{
				r = chunk.Adjust(sizeof(TTable));
				if (r != KErrNone)
					chunk.Close();
				}
			}
		if (r != KErrNone)
			return NULL;
		TTable* const t = (TTable*)chunk.Base();
		TUint32 zero = 0;
		__e32_atomic_cas_ord32(&t->iMagic, &zero, KMagic);	// a new chunk is zero-filled
		TAny* none = NULL;
		if (!__e32_atomic_cas_ord_ptr(&table, &none, t))
			chunk.Close();					// another thread was first (the same mapping, counted once per handle)
		return (TTable*)table;
		}

	// this process's slot
	inline TSlot* Mine()
		{
		static TSlot* mine;
		if (mine)
			return mine;
		TTable* t = Table();
		if (!t)
			return NULL;
		const TUint32 me = (TUint32)RProcess().Id().Id();
		for (TInt i = 0; i < KSlots; ++i)
			if (t->iSlots[i].iPid == me)
				return mine = &t->iSlots[i];
		for (TInt pass = 0; pass < 2; ++pass)
			for (TInt i = 0; i < KSlots; ++i)
				{
				TSlot& s = t->iSlots[i];
				TUint32 old = s.iPid;
				if (old && (pass == 0 || Alive(old)))
					continue;
				if (__e32_atomic_cas_ord32(&s.iPid, &old, me))
					{
					s.iBytes = s.iPeak = s.iHeadroom = 0;
					s.iAllocs = 0;
					return mine = &s;
					}
				}
		return NULL;
		}

	// The pixel pool: this process's graphics memory, apart from its ordinary heap -- what the GPU driver's own memory was
	// on Nokia's hardware. Without it the RI's pixels landed in the caller's heap, and for Alf that is the alfredserver
	// thread's, which Nokia capped at 16 MB (alfdecoderserverclient.cpp) for bookkeeping only.
	//
	// The pool is a list of chunk heaps, each made when the ones before it cannot give a buffer. One heap reserved at the
	// size of physical RAM took every address the process had left (512 MB in the window server), and the GPU's own arena,
	// asked for later, was refused: the CPU then composed every frame. The bound is physical RAM, over all the heaps.
	//
	// Each heap is on a NORMAL chunk, not the disconnected one UserHeap::ChunkHeap(name, ...) makes: the hybrid heap then
	// runs Doug Lea only (heap_hybrid.cpp: Commit fails -> dlOnly). Its page allocator mapped and unmapped (zero-filled)
	// fresh pages for every cell of 64 KB or more -- every pixel buffer, every frame -- in kernel time the sampler never saw.
	// It also keeps every cell inside its chunk, so the address tells which heap a buffer belongs to.
	const TInt KPoolHeaps = 32;
	const TInt KPoolStep = 64 << 20;		// address space of one heap (more for a buffer that would not fit); committed as used
	const TInt KPoolMargin = 0x100000;		// the heap's own data, and its first commit

	struct TPoolHeap
		{
		RHeap* iHeap;
		TUint8* iBase;
		TInt iSize;
		};
	struct TPool
		{
		TPoolHeap iHeaps[KPoolHeaps];
		volatile TUint32 iCount;	// heaps in use (written last)
		volatile TUint32 iLock;
		volatile TInt32 iReserved;	// address space of all of them
		volatile TInt32 iFull;		// no further heap could be made
		};
	inline TPool& Pool()
		{
		static TPool pool;
		return pool;
		}

	// the most the pool may reserve: physical RAM (2 GB and more is negative as a TInt)
	inline TInt PoolLimit()
		{
		static volatile TInt32 limit;
		if (!limit)
			{
			TMemoryInfoV1Buf info;
			UserHal::MemoryInfo(info);
			const TInt64 ram = (TInt64)(TUint)info().iTotalRamInBytes;
			limit = ram > 0x7ff00000 ? 0x7ff00000 : (TInt32)ram;
			}
		return limit;
		}

	// one more heap with room for aBytes; EFalse if there is none to be had. Called with the lock held
	inline TBool GrowPool(TPool& aPool, TInt aBytes)
		{
		const TUint32 n = aPool.iCount;
		const TInt left = PoolLimit() - aPool.iReserved;
		if (n >= (TUint32)KPoolHeaps || aBytes > left - 2 * KPoolMargin)
			return EFalse;
		const TInt least = (aBytes + 2 * KPoolMargin - 1) & ~(KPoolMargin - 1);
		TInt size = Max(KPoolStep, least);
		if (size > left)
			size = left & ~(KPoolMargin - 1);
		for (;;)
			{
			RChunk c;
			if (c.CreateLocal(KPoolMargin, size) == KErrNone)
				{
				TPoolHeap& p = aPool.iHeaps[n];
				p.iBase = c.Base();
				p.iSize = c.MaxSize();
				p.iHeap = UserHeap::ChunkHeap(c, KPoolMargin, KPoolMargin, size);
				if (p.iHeap)
					{
					aPool.iReserved += p.iSize;
					__e32_atomic_store_rel32(&aPool.iCount, n + 1);
					return ETrue;
					}
				c.Close();
				}
			if (size == least)
				return EFalse;
			size = Max(least, (size / 2) & ~(KPoolMargin - 1));
			}
		}

	inline TAny* PoolAlloc(TInt aBytes)
		{
		if (aBytes < 0)
			return NULL;
		TPool& pool = Pool();
		TUint32 seen = 0;
		for (;;)
			{
			const TUint32 n = __e32_atomic_load_acq32(&pool.iCount);
			for (TUint32 i = n; i-- > seen; )
				{
				TAny* p = pool.iHeaps[i].iHeap->Alloc(aBytes);
				if (p)
					return p;
				}
			seen = n;
			while (__e32_atomic_swp_ord32(&pool.iLock, 1))
				User::AfterHighRes(100);
			// another thread may have made a heap meanwhile: that one is tried first
			const TBool more = pool.iCount != n || GrowPool(pool, aBytes);
			if (!more)
				pool.iFull = 1;
			__e32_atomic_store_rel32(&pool.iLock, 0);
			if (!more)
				return NULL;
			}
		}

	// EFalse if the buffer is not the pool's
	inline TBool PoolFree(TAny* aPtr)
		{
		TPool& pool = Pool();
		const TUint32 n = __e32_atomic_load_acq32(&pool.iCount);
		for (TUint32 i = 0; i < n; ++i)
			{
			const TPoolHeap& p = pool.iHeaps[i];
			if ((TUint8*)aPtr >= p.iBase && (TUint8*)aPtr < p.iBase + p.iSize)
				{
				p.iHeap->Free(aPtr);
				return ETrue;
				}
			}
		return EFalse;
		}

	// aBytes > 0: allocated; < 0: freed
	inline void Add(TInt aBytes)
		{
		TSlot* s = Mine();
		if (!s)
			return;
		const TInt now = (TInt)__e32_atomic_add_ord32(&s->iBytes, (TUint32)aBytes) + aBytes;
		if (aBytes > 0)
			{
			__e32_atomic_add_ord32(&s->iAllocs, 1);
			if (now > s->iPeak)
				s->iPeak = now;
			}
		const TPool& pool = Pool();
		s->iHeadroom = (pool.iFull ? (TInt)pool.iReserved : PoolLimit()) - now;
		}

	// pixel storage for the RI (riImage.cpp): from the pool (the process heap if it cannot give any), counted
	inline TAny* AllocPixels(TInt aBytes)
		{
		TAny* p = PoolAlloc(aBytes);
		if (!p)
			p = User::Alloc(aBytes);
		if (p)
			Add(aBytes);
		return p;
		}

	inline void FreePixels(TAny* aPtr, TInt aBytes)
		{
		if (!aPtr)
			return;
		if (!PoolFree(aPtr))
			User::Free(aPtr);
		Add(-aBytes);
		}

	struct TSnapshot
		{
		TInt iUsed;			// all processes
		TInt iFree;			// min(system free RAM, headroom of the heap holding the most graphics memory)
		TInt iSysFree;
		TInt iCount;
		TSlot iSlots[KSlots];	// live processes holding graphics memory (pid, bytes, peak, allocs, headroom)
		};

	inline void Snapshot(TSnapshot& aOut)
		{
		aOut.iUsed = 0;
		aOut.iCount = 0;
		TMemoryInfoV1Buf info;
		UserHal::MemoryInfo(info);
		aOut.iSysFree = info().iFreeRamInBytes;
		aOut.iFree = aOut.iSysFree;
		TTable* t = Table();
		if (!t)
			return;
		TInt biggest = -1;
		for (TInt i = 0; i < KSlots; ++i)
			{
			TSlot& s = t->iSlots[i];
			TUint32 pid = s.iPid;
			if (!pid)
				continue;
			if (!Alive(pid))
				{
				__e32_atomic_cas_ord32(&s.iPid, &pid, 0);	// its memory died with it
				continue;
				}
			if (s.iBytes <= 0 && s.iAllocs == 0)
				continue;
			TSlot& o = aOut.iSlots[aOut.iCount++];
			o.iPid = pid;
			o.iBytes = s.iBytes;
			o.iPeak = s.iPeak;
			o.iAllocs = s.iAllocs;
			o.iHeadroom = s.iHeadroom;
			aOut.iUsed += o.iBytes;
			if (biggest < 0 || o.iBytes > aOut.iSlots[biggest].iBytes)
				biggest = aOut.iCount - 1;
			}
		if (biggest >= 0 && aOut.iSlots[biggest].iHeadroom < aOut.iFree)
			aOut.iFree = aOut.iSlots[biggest].iHeadroom;
		}
	}
#endif
