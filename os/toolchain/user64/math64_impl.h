// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// math64_impl.h -- the 64-bit multiplies and divisions of class Math (euser's uc_i64) for processors with 64-bit registers.
// Included by exactly one source of each euser.
#ifndef __MATH64_IMPL_H__
#define __MATH64_IMPL_H__

#include <e32math.h>

EXPORT_C void Math::Mul64(Int64 aX, Int64 aY, Int64& aOutH, Uint64& aOutL)
	{
	const __int128 p = (__int128)aX * aY;
	aOutH = (Int64)(p >> 64);
	aOutL = (Uint64)p;
	}

EXPORT_C void Math::UMul64(Uint64 aX, Uint64 aY, Uint64& aOutH, Uint64& aOutL)
	{
	const unsigned __int128 p = (unsigned __int128)aX * aY;
	aOutH = (Uint64)(p >> 64);
	aOutL = (Uint64)p;
	}

// Divides the magnitudes and sets the signs afterwards: the smallest number by -1 gives itself back, as in the original, and
// never reaches a processor's signed division, which may refuse it.
EXPORT_C Int64 Math::DivMod64(Int64 aDividend, Int64 aDivisor, Int64& aRemainder)
	{
	const Uint64 n = aDividend < 0 ? 0 - (Uint64)aDividend : (Uint64)aDividend;
	const Uint64 d = aDivisor < 0 ? 0 - (Uint64)aDivisor : (Uint64)aDivisor;
	const Uint64 q = n / d;
	const Uint64 r = n - q * d;
	aRemainder = (Int64)(aDividend < 0 ? 0 - r : r);			// the sign of the dividend
	return (Int64)((aDividend < 0) != (aDivisor < 0) ? 0 - q : q);
	}

EXPORT_C Uint64 Math::UDivMod64(Uint64 aDividend, Uint64 aDivisor, Uint64& aRemainder)
	{
	const Uint64 q = aDividend / aDivisor;
	aRemainder = aDividend - q * aDivisor;
	return q;
	}

#endif
