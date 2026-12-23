// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// symgl_heap.cpp -- OURS (2026-10-29): one process-wide heap for everything the GL implementation allocates. phgl.dll
// is linked with ld --wrap for the C allocators, the string functions that allocate and C++'s global new/delete
// (registry `link_wrap`), so Mesa's malloc/free/new/delete land here, whatever the calling thread.
//
// Why: P.I.P.S.' malloc is User::Alloc -- the CALLING THREAD's heap -- and so is the runtime's operator new. Threads
// of one process may have heaps of their own: in the window server the Alfred server thread runs on its own heap (its
// 2010 source: RThread::Create(..., 4 MB, KAlfServerMaxHeapSize, ...)), with the OpenVG renderer's GL worker on it,
// while the GPU composer runs on the window server's heap. Mesa's per-process objects (the display's screen, its
// buffer and shader caches) were allocated on one heap and freed or grown on the other: heap corruption, KERN-EXEC 3
// in RHybridHeap::DlMalloc under lima_get_compiled_fs (2026-10-29, GPU mode).
//
// The heap is a chunk heap of the GL implementation's own: a disconnected local chunk of 128 MB (the hybrid heap's rule:
// UserHeap::ChunkHeap reserves twice a heap's maximum), owned by the process, its handles process-relative, thread-safe.
// Not the application's heap: a driver's memory never counts against an application's heap maximum on a phone, and
// Mesa's peaks are large -- a GPU driver may stage every texture upload in a malloc'ed copy (0.8 MB each), 45 MB at once
// while Dungeon Hunter 2 loads a level; sharing the game's own 80 MB heap left the game's next `new` NULL (KERN-EXEC 3
// in a constructor, 2026-10-30). Not too big either: a fixed 256 MB maximum (512 MB reserved) left Let's Golf 2 5 MB
// below KUserLocalDataEnd, too little to map its window surface (KErrNoMemory, then a panic; 2026-10-29).
// The first GL caller's own heap, shared the way EKA2 shares a heap between threads (RAllocator::Open; a thread heap is
// created thread-safe with process-relative chunk and lock handles), is the fallback when the chunk cannot be made.
//
// Alignment: the x86-64 ABIs (LP64 and x32) promise 16 bytes from malloc, and GCC uses it: ralloc_size clears its header
// with movaps. A Symbian heap cell is on 8. On these targets a cell is asked for 16 bytes larger and the caller gets the
// next 16-byte boundary at least 8 bytes in; the word before it holds the distance back to the cell (8 or 16). The first
// x64 image with Mesa died in eglInitialize without it (#GP in ralloc_size, 2026-12-23). ARM keeps the plain cells.
//
// free/delete/realloc of a pointer outside the shared heap's chunk go to the original allocator: CBase objects come
// from User::AllocZ inline in e32base.inl and may be deleted through the global delete here.
#include <e32std.h>
#include <e32atomics.h>
#include <e32debug.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace
	{
	const TInt KOwnHeapReserve = 128 << 20;		// the GL heap's chunk (reserved address space; the heap may fill it)

	RAllocator* gHeap;
	TLinAddr gBase, gEnd;		// the shared heap's chunk: its reserved range

	// the chunk handle of a THREAD-SAFE chunk heap (RAllocator keeps it protected): such a heap holds two process-
	// relative handles, the chunk's then the lock's (heap_hybrid.cpp: iHandles = &iChunkHandle, iHandleCount = 2); a
	// single-threaded heap holds one, and a fixed heap in no chunk holds only its lock
	class TPeek : public RAllocator
		{
	public:
		static TInt ChunkHandle(const RAllocator& aA)
			{
			const TPeek& p = static_cast<const TPeek&>(aA);
			return p.iHandleCount == 2 && p.iHandles ? p.iHandles[0] : 0;
			}
		};

	// (fallback) share the calling thread's heap if it is a heap in a chunk that holds it; sets gBase/gEnd
	RAllocator* ShareCallersHeap()
		{
		RAllocator& a = User::Allocator();
		const TInt handle = TPeek::ChunkHandle(a);
		if (!handle)
			return NULL;
		RChunk c;
		c.SetHandle(handle);
		const TLinAddr base = (TLinAddr)c.Base(), end = base + c.MaxSize();
		if ((TLinAddr)&a < base || (TLinAddr)&a >= end || a.Open() != KErrNone)
			return NULL;
		gBase = base;
		gEnd = end;
		RDebug::Printf("PH: phgl heap: the first GL thread's heap, shared (chunk %08x-%08x)", base, end);
		return &a;
		}

	RAllocator* OwnChunkHeap()
		{
		RChunk chunk;
		if (chunk.CreateDisconnectedLocal(0, 0, KOwnHeapReserve, EOwnerProcess) != KErrNone)
			return NULL;
		RHeap* h = UserHeap::ChunkHeap(chunk, 0x10000, 0x10000, 0, 0, EFalse, UserHeap::EChunkHeapDuplicate);
		if (h)
			{
			gBase = (TLinAddr)chunk.Base();
			gEnd = gBase + chunk.MaxSize();
			RDebug::Printf("PH: phgl heap: a chunk heap of its own, %d MB at %08x", KOwnHeapReserve >> 20, gBase);
			}
		chunk.Close();
		return h;
		}

	// (euser's atomics: GCC's __atomic builtins are library calls for this target, which the ROM does not provide)
	RAllocator* Heap()
		{
		RAllocator* h = (RAllocator*)__e32_atomic_load_acq_ptr(&gHeap);
		if (h)
			return h;
		static TUint32 lock;		// creation by the first caller (another thread waits for it)
		while (__e32_atomic_swp_ord32(&lock, 1))
			User::AfterHighRes(100);
		h = gHeap;
		if (!h)
			h = OwnChunkHeap();
		if (!h)
			h = ShareCallersHeap();
		if (!h)
			{
			RDebug::Printf("PH: phgl heap: none shared, the calling thread's heap is used");
			h = &User::Allocator();
			}
		__e32_atomic_store_rel_ptr(&gHeap, h);		// (after gBase/gEnd)
		__e32_atomic_store_rel32(&lock, 0);
		return h;
		}

	// a cell of the shared heap (a thread that never allocated may free one: the acquire load orders gBase/gEnd)
	inline TBool Ours(const TAny* aPtr)
		{
		return aPtr && __e32_atomic_load_acq_ptr(&gHeap) && (TLinAddr)aPtr >= gBase && (TLinAddr)aPtr < gEnd;
		}

	// what the GL implementation holds in its heap: logged at each new 4 MB high-water mark, and every failed allocation
	TInt gHeld, gHighWater;

	void Held(TInt aDelta)
		{
		const TInt held = (TInt)__e32_atomic_add_ord32(&gHeld, aDelta) + aDelta;
		const TInt mark = held & ~((4 << 20) - 1);
		TInt hw = (TInt)__e32_atomic_load_acq32(&gHighWater);
		if (mark > hw && __e32_atomic_cas_ord32(&gHighWater, (TUint32*)&hw, mark))
			{
			RDebug::Printf("PH: phgl heap: GL holds %d KB (heap size %d KB, reserved %d KB)", held >> 10, gHeap->Size() >> 10,
				(TInt)(gEnd - gBase) >> 10);
			}
		}

	void Failed(size_t aSize)
		{
		RDebug::Printf("PH: phgl heap: allocation of %u bytes FAILED (GL holds %d KB, heap size %d KB, reserved %d KB)",
			(unsigned)aSize, (TInt)__e32_atomic_load_acq32(&gHeld) >> 10, gHeap->Size() >> 10, (TInt)(gEnd - gBase) >> 10);
		}

#ifdef __x86_64__					// (LP64 and x32)
	const TInt KPad = 16;
	inline TUint32& Back(TAny* aPtr)			{ return ((TUint32*)aPtr)[-1]; }
	inline TAny* Cell(TAny* aPtr)				{ return (TUint8*)aPtr - Back(aPtr); }
	inline TAny* FromCell(TAny* aCell)
		{
		TAny* p = (TAny*)(((TLinAddr)aCell + KPad) & ~(TLinAddr)(KPad - 1));	// (a cell is on 8: 8 or 16 further)
		Back(p) = (TUint32)((TUint8*)p - (TUint8*)aCell);
		return p;
		}
#else
	const TInt KPad = 0;
	inline TAny* Cell(TAny* aPtr)				{ return aPtr; }
	inline TAny* FromCell(TAny* aCell)			{ return aCell; }
#endif

	TAny* Alloc(size_t aSize)
		{
		if (aSize >= (size_t)(KMaxTInt / 2))
			{
			errno = ENOMEM;
			return NULL;
			}
		TAny* cell = Heap()->Alloc(aSize + KPad);
		if (!cell)
			{
			Failed(aSize);
			errno = ENOMEM;
			return NULL;
			}
		Held(gHeap->AllocLen(cell));
		return FromCell(cell);
		}

	void Free(TAny* aPtr)
		{
		TAny* cell = Cell(aPtr);
		Held(-gHeap->AllocLen(cell));
		gHeap->Free(cell);
		}
	}

extern "C" {

void* __real_realloc(void* aPtr, size_t aSize);
void __real_free(void* aPtr);
void __real__ZdlPv(void* aPtr);
void __real__ZdaPv(void* aPtr);

void* __wrap_malloc(size_t aSize)
	{
	return Alloc(aSize);
	}

void* __wrap_calloc(size_t aCount, size_t aSize)
	{
	if (aSize && aCount > (size_t)(KMaxTInt / 2) / aSize)
		{
		errno = ENOMEM;
		return NULL;
		}
	TAny* p = Alloc(aCount * aSize);
	if (p)
		Mem::FillZ(p, aCount * aSize);
	return p;
	}

void __wrap_free(void* aPtr)
	{
	if (Ours(aPtr))
		Free(aPtr);
	else if (aPtr)
		__real_free(aPtr);
	}

void* __wrap_realloc(void* aPtr, size_t aSize)
	{
	if (aPtr && !Ours(aPtr))
		return __real_realloc(aPtr, aSize);
	if (!aPtr)
		return Alloc(aSize);
	if (!aSize)
		{
		Free(aPtr);
		return NULL;
		}
	if (aSize >= (size_t)(KMaxTInt / 2))
		{
		errno = ENOMEM;
		return NULL;
		}
	TAny* const old = Cell(aPtr);
	const TInt before = gHeap->AllocLen(old);
	const TInt back = (TUint8*)aPtr - (TUint8*)old;
	TAny* cell = gHeap->ReAlloc(old, aSize + KPad);
	if (!cell)
		{
		Failed(aSize);
		errno = ENOMEM;
		return NULL;
		}
	Held(gHeap->AllocLen(cell) - before);
	const TInt now = (((TLinAddr)cell + KPad) & ~(TLinAddr)(KPad ? KPad - 1 : 0)) - (TLinAddr)cell;
	if (now != back)			// the cell moved to the other half of a 16-byte step: move the contents along
		memmove((TUint8*)cell + now, (TUint8*)cell + back, Min((TInt)aSize, before - back));
	return FromCell(cell);
	}

char* __wrap_strdup(const char* aStr)
	{
	const size_t n = strlen(aStr) + 1;
	char* p = (char*)Alloc(n);
	if (p)
		memcpy(p, aStr, n);
	return p;
	}

char* __wrap_strndup(const char* aStr, size_t aMax)
	{
	size_t n = 0;
	while (n < aMax && aStr[n])
		n++;
	char* p = (char*)Alloc(n + 1);
	if (p)
		{
		memcpy(p, aStr, n);
		p[n] = 0;
		}
	return p;
	}

int __wrap_vasprintf(char** aOut, const char* aFmt, va_list aArgs)
	{
	va_list copy;
	va_copy(copy, aArgs);
	const int n = vsnprintf(NULL, 0, aFmt, copy);
	va_end(copy);
	*aOut = NULL;
	if (n < 0)
		return -1;
	char* p = (char*)Alloc(n + 1);
	if (!p)
		return -1;
	vsnprintf(p, n + 1, aFmt, aArgs);
	*aOut = p;
	return n;
	}

int __wrap_asprintf(char** aOut, const char* aFmt, ...)
	{
	va_list args;
	va_start(args, aFmt);
	const int n = __wrap_vasprintf(aOut, aFmt, args);
	va_end(args);
	return n;
	}

// C++: operator new / new[] / delete / delete[] / sized delete (the runtime's are User::Alloc / User::Free)
void* __wrap__Znwj(unsigned aSize)
	{
	return Alloc(aSize);
	}

void* __wrap__Znaj(unsigned aSize)
	{
	return Alloc(aSize);
	}

void __wrap__ZdlPv(void* aPtr)
	{
	if (Ours(aPtr))
		Free(aPtr);
	else if (aPtr)
		__real__ZdlPv(aPtr);
	}

void __wrap__ZdaPv(void* aPtr)
	{
	if (Ours(aPtr))
		Free(aPtr);
	else if (aPtr)
		__real__ZdaPv(aPtr);
	}

void __wrap__ZdlPvj(void* aPtr, unsigned)
	{
	__wrap__ZdlPv(aPtr);
	}

// the LP64 names (size_t = unsigned long): without them a 64-bit phgl's C++ allocations went to the thread's own heap
void* __wrap__Znwm(unsigned long aSize)
	{
	return Alloc(aSize);
	}

void* __wrap__Znam(unsigned long aSize)
	{
	return Alloc(aSize);
	}

void __wrap__ZdlPvm(void* aPtr, unsigned long)
	{
	__wrap__ZdlPv(aPtr);
	}

void __wrap__ZdaPvm(void* aPtr, unsigned long)
	{
	__wrap__ZdaPv(aPtr);
	}

}
