// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// mem_user.h -- memmove, memcpy, memset and memclr for programs on 64-bit processors (AArch64, and x86-64 with 32-bit or 64-bit pointers), for euser.
// The C fallback of common/mem.cpp moves bytes or 32-bit words as soon as one of the two addresses is not a multiple of 8, which is
// every second piece of 16-bit text and every second row of a picture. Here any address goes in blocks of 64 bytes: a program may read and write
// ordinary memory at any address. The kernel keeps the C code: it also copies from and to device memory, where such an access can fault, and it
// does not use the vector registers.
//
// Overlap: up to 64 bytes everything is read before anything is written. Above that the ends are read first and written last, and the
// blocks between them go upwards or downwards, so that a block is read before the copy reaches it. The blocks are aligned at the target.
// A copy larger than the cache is as fast as the memory; fetching ahead of it brings nothing (phememtest).
#ifndef MEM_USER_H
#define MEM_USER_H

#include <e32def.h>

typedef TUint8 TPhV16 __attribute__((vector_size(16), aligned(1), may_alias));
typedef TUint64 TPhU64 __attribute__((aligned(1), may_alias));
typedef TUint32 TPhU32 __attribute__((aligned(1), may_alias));
typedef TUint16 TPhU16 __attribute__((aligned(1), may_alias));

#define PH_V(p, o) (*(TPhV16*)((p) + (o)))
#define PH_CV(p, o) (*(const TPhV16*)((p) + (o)))

static inline __attribute__((always_inline)) TAny* PhMemMove(TAny* aTrg, const TAny* aSrc, TUint64 aLength)
	{
	TUint8* const d = (TUint8*)aTrg;
	const TUint8* const s = (const TUint8*)aSrc;
	const TUint64 n = aLength;
	if (n <= 16)
		{
		if (n >= 8)
			{
			const TUint64 a = *(const TPhU64*)s, b = *(const TPhU64*)(s + n - 8);
			*(TPhU64*)d = a;
			*(TPhU64*)(d + n - 8) = b;
			}
		else if (n >= 4)
			{
			const TUint32 a = *(const TPhU32*)s, b = *(const TPhU32*)(s + n - 4);
			*(TPhU32*)d = a;
			*(TPhU32*)(d + n - 4) = b;
			}
		else if (n >= 2)
			{
			const TUint16 a = *(const TPhU16*)s, b = *(const TPhU16*)(s + n - 2);
			*(TPhU16*)d = a;
			*(TPhU16*)(d + n - 2) = b;
			}
		else if (n)
			*d = *s;
		return aTrg;
		}
	if (n <= 32)
		{
		const TPhV16 a = PH_CV(s, 0), b = PH_CV(s, n - 16);
		PH_V(d, 0) = a;
		PH_V(d, n - 16) = b;
		return aTrg;
		}
	if (n <= 64)
		{
		const TPhV16 a = PH_CV(s, 0), b = PH_CV(s, 16), c = PH_CV(s, n - 32), e = PH_CV(s, n - 16);
		PH_V(d, 0) = a;
		PH_V(d, 16) = b;
		PH_V(d, n - 32) = c;
		PH_V(d, n - 16) = e;
		return aTrg;
		}
	if ((TUint64)(d - s) >= n)			// the target lies below the source, or beyond its end: upwards
		{
		const TPhV16 h = PH_CV(s, 0);
		const TPhV16 t0 = PH_CV(s, n - 64), t1 = PH_CV(s, n - 48), t2 = PH_CV(s, n - 32), t3 = PH_CV(s, n - 16);
		for (TUint64 k = 16 - ((TUint64)d & 15); k < n - 64; k += 64)
			{
			const TPhV16 a = PH_CV(s, k), b = PH_CV(s, k + 16), c = PH_CV(s, k + 32), e = PH_CV(s, k + 48);
			PH_V(d, k) = a;
			PH_V(d, k + 16) = b;
			PH_V(d, k + 32) = c;
			PH_V(d, k + 48) = e;
			}
		PH_V(d, 0) = h;
		PH_V(d, n - 64) = t0;
		PH_V(d, n - 48) = t1;
		PH_V(d, n - 32) = t2;
		PH_V(d, n - 16) = t3;
		}
	else if (d != s)					// the target begins inside the source: downwards
		{
		const TPhV16 t = PH_CV(s, n - 16);
		const TPhV16 h0 = PH_CV(s, 0), h1 = PH_CV(s, 16), h2 = PH_CV(s, 32), h3 = PH_CV(s, 48);
		for (TUint64 k = n - ((TUint64)(d + n) & 15); k > 64; k -= 64)
			{
			const TPhV16 a = PH_CV(s, k - 16), b = PH_CV(s, k - 32), c = PH_CV(s, k - 48), e = PH_CV(s, k - 64);
			PH_V(d, k - 16) = a;
			PH_V(d, k - 32) = b;
			PH_V(d, k - 48) = c;
			PH_V(d, k - 64) = e;
			}
		PH_V(d, n - 16) = t;
		PH_V(d, 0) = h0;
		PH_V(d, 16) = h1;
		PH_V(d, 32) = h2;
		PH_V(d, 48) = h3;
		}
	return aTrg;
	}

static inline __attribute__((always_inline)) TAny* PhMemSet(TAny* aTrg, TInt aValue, TUint64 aLength)
	{
	TUint8* const d = (TUint8*)aTrg;
	const TUint64 n = aLength;
	const TUint64 f = (TUint64)(aValue & 0xff) * 0x0101010101010101ull;
	if (n < 16)
		{
		if (n >= 8)
			{
			*(TPhU64*)d = f;
			*(TPhU64*)(d + n - 8) = f;
			}
		else if (n >= 4)
			{
			*(TPhU32*)d = (TUint32)f;
			*(TPhU32*)(d + n - 4) = (TUint32)f;
			}
		else if (n >= 2)
			{
			*(TPhU16*)d = (TUint16)f;
			*(TPhU16*)(d + n - 2) = (TUint16)f;
			}
		else if (n)
			*d = (TUint8)f;
		return aTrg;
		}
	const TUint8 c = (TUint8)f;
	const TPhV16 v = { c, c, c, c, c, c, c, c, c, c, c, c, c, c, c, c };
	PH_V(d, 0) = v;
	TUint64 k = 16 - ((TUint64)d & 15);
	for (; k + 64 <= n; k += 64)
		{
		PH_V(d, k) = v;
		PH_V(d, k + 16) = v;
		PH_V(d, k + 32) = v;
		PH_V(d, k + 48) = v;
		}
	for (; k + 16 <= n; k += 16)
		PH_V(d, k) = v;
	PH_V(d, n - 16) = v;
	return aTrg;
	}

#ifdef PH_MEM_USER_EXPORTS
#if defined(__SYMBIAN_LP64__)
typedef TSizeT TPhMemLen;
#else
typedef unsigned int TPhMemLen;
#endif
// a loop that copies must not become a call of the function it is in
#define PH_MEM_FN __attribute__((optimize("no-tree-loop-distribute-patterns")))
extern "C" {
EXPORT_C PH_MEM_FN TAny* memmove(TAny* aTrg, const TAny* aSrc, TPhMemLen aLength) { return PhMemMove(aTrg, aSrc, aLength); }
EXPORT_C PH_MEM_FN TAny* memcpy(TAny* aTrg, const TAny* aSrc, TPhMemLen aLength) { return PhMemMove(aTrg, aSrc, aLength); }	// EKA2: may overlap too
EXPORT_C PH_MEM_FN TAny* memset(TAny* aTrg, TInt aValue, TPhMemLen aLength) { return PhMemSet(aTrg, aValue, aLength); }
EXPORT_C PH_MEM_FN TAny* memclr(TAny* aTrg, TPhMemLen aLength) { return PhMemSet(aTrg, 0, aLength); }
}
#endif

#endif
