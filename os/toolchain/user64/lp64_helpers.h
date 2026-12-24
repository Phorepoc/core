// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// lp64_helpers.h -- helpers for the LP64 source shims (shims/lp64_src, shims/lp64_inc, shims/lp64_shims), force-included
// by the 64-bit builds after e32def.h (pdk tools/emitter/build_mmp_x32.py). The 32-bit builds never include it.
#ifndef __LP64_HELPERS_H__
#define __LP64_HELPERS_H__

// PHE_OFF(a, b): the 32-bit offset of a from b, both inside ONE heap chunk (less than 4 GB apart by construction): the
// 2010 design's heap-relative offsets stay TInt. PHE_AT(base, off): the pointer back (base + offset, in bytes).
#define PHE_OFF(a, b)		((TInt)((const TUint8*)(a) - (const TUint8*)(b)))
#define PHE_AT(base, off)	((TUint8*)(base) + (off))

#ifdef __cplusplus
// RArray<TInt32> and RArray<TUint32> are the RArray<TInt> / RArray<TUint> specializations under LP64 (TInt32 is int),
// which have no Find(T, TIdentityRelation<T>): the same linear search over any array with Count() and operator[] and a
// relation (TBool rel(const T&, const T&)). Returns the index, or KErrNotFound (-1).
template <class A, class T, class F>
inline int PheArrayFind(const A& aArray, const T& aEntry, F aRel)
	{
	for (int i = 0; i < aArray.Count(); ++i)
		if (aRel(aEntry, aArray[i]))
			return i;
	return -1;
	}
#endif

// A window server client handle that is a local object's address (CONE: each window is its CCoeControl, the window
// group its CCoeEnv). The handles stay 32-bit on the wire (w32std.h TUint32). The 64-bit kernels place a process's
// data, heaps, stacks and local chunks in [0x1_0000_0000, 0x1_8000_0000), so the low 32 bits name the object and the
// window base adds back: PHE_WSH(p) = the handle, PHE_WSP(h) = the address; a handle of 0 stays NULL.
// The ROM lies in [0x1_8000_0000, 0x1_9000_0000), so an address inside a ROM library (a constant table) comes back the same way.
// PHE_WSP uses its argument twice: a call that creates an object goes through a variable first.
#define PHE_USER_WINDOW		0x100000000ULL
#define PHE_WSH(p)			((TUint32)(unsigned long)(p))
#define PHE_WSP(h)			((h) ? (void*)(PHE_USER_WINDOW | (unsigned long)(TUint32)(h)) : (void*)0)

// Under C++ wchar_t is the built-in type (16-bit, -fshort-wchar), as the GCCE compiler header says: libc's stddef.h
// must not typedef it again
#if defined(__cplusplus) && !defined(__wchar_t_defined)
#define __wchar_t_defined
#endif

#endif
