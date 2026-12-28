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
//   headroom  how much more the heap those pixels come from can still give (max length - allocated)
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
		static volatile TUint32 table;		// the address (user addresses fit in 32 bits)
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
		TUint32 none = 0;
		if (!__e32_atomic_cas_ord32(&table, &none, (TUint32)t))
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
	// thread's, which Nokia capped at 16 MB (alfdecoderserverclient.cpp) for bookkeeping only. A chunk heap reserved at the
	// size of physical RAM (halved until the address space gives it), committed as used.
	inline RHeap* Pool()
		{
		// tried once, on the first pixel allocation: either every pixel buffer of the process comes from the pool or none
		// does, so FreePixels needs no ownership test (the hybrid heap's big cells sit outside Base()..MaxLength() anyway)
		static RHeap* volatile pool;
		static volatile TUint32 state;		// 0 not tried, 1 being made (another thread waits), 2 settled
		TUint32 expect = 0;
		if (!__e32_atomic_cas_ord32(&state, &expect, 1))
			{
			while (state == 1)
				User::AfterHighRes(100);
			return pool;
			}
		TMemoryInfoV1Buf info;
		UserHal::MemoryInfo(info);
		RHeap* h = NULL;
		// iTotalRamInBytes is 2 GB+ here: as a TInt that is negative; and the hybrid heap reserves TWICE the size asked
		// (heap_hybrid.cpp ChunkHeap) -- over 1 GB that overflows too. Either way RChunk::Create panics USER 99, not an error
		const TInt64 ram = (TInt64)(TUint)info().iTotalRamInBytes;
		// (perf 2026-10-26) on a NORMAL chunk, not the disconnected one UserHeap::ChunkHeap(name, ...) makes: the hybrid heap
		// then runs Doug Lea only (heap_hybrid.cpp: Commit fails -> dlOnly). Its page allocator mapped and unmapped (zero-filled)
		// fresh pages for every cell of 64 KB or more -- every pixel buffer, every frame -- in kernel time the sampler never saw
		for (TInt max = ram > 0x3ff00000 ? 0x3ff00000 : (TInt)(ram & ~0xfffff); !h && max >= 0x1000000; max /= 2)
			{
			RChunk c;
			if (c.CreateLocal(0x100000, max) != KErrNone)
				continue;
			h = UserHeap::ChunkHeap(c, 0x100000, 0x100000, max);
			if (!h)
				c.Close();
			}
		pool = h;
		__e32_atomic_store_ord32(&state, 2);
		return pool;
		}

	const TInt KHeadroomBig = 256 * 1024;	// a pixel buffer this big refreshes the headroom at once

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
		// the headroom needs AllocSize, a walk of the whole heap: every 64th change or a big one only (perf 2026-10-26:
		// once per pixel buffer, it was ~6% of the compositor while scrolling)
		static TUint changes;
		if ((++changes & 63) && aBytes < KHeadroomBig && aBytes > -KHeadroomBig)
			return;
		RHeap* h = Pool();
		if (!h)
			h = &User::Heap();
		TInt alloc = 0;
		h->AllocSize(alloc);
		s->iHeadroom = h->MaxLength() - alloc;
		}

	// pixel storage for the RI (riImage.cpp): from the pool (the process heap if there is none), counted
	inline TAny* AllocPixels(TInt aBytes)
		{
		RHeap* h = Pool();
		TAny* p = h ? h->Alloc(aBytes) : User::Alloc(aBytes);
		if (p)
			Add(aBytes);
		return p;
		}

	inline void FreePixels(TAny* aPtr, TInt aBytes)
		{
		if (!aPtr)
			return;
		RHeap* h = Pool();
		if (h)
			h->Free(aPtr);
		else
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
