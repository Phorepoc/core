/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 */

// ri_try.h -- included in front of every source of the OpenVG library. The library reports a lack of memory with std::bad_alloc and catches it in each of its
// functions. It is built without C++ exceptions, and its allocations leave (USE_NEW_ELEAVE): here try is a trap for that leave and catch the way out of it, so
// that a function that finds no memory returns to its caller with an error, as the interface promises. A leave that went on through the callers skipped what
// they had to put back.
#ifndef RI_TRY_H
#define RI_TRY_H
#include <e32base.h>
#include <e32debug.h>

extern "C" TInt _ZN5TTrap4TrapERi(TTrap* aThis, TInt& aResult) __attribute__((returns_twice));

struct TRiTry
	{
	TRiTry() : iOn(EFalse), iErr(KErrNone) {}
	~TRiTry()		// also when the block is left by a return
		{
		if (iOn)
			TTrap::UnTrap();
		}
	TTrap iTrap;
	volatile TBool iOn;
	TInt iErr;
	};

// says so in the log and is always true
static inline TBool RiNoMemory(TInt aErr)
	{
	TInt largest = 0;
	const TInt left = User::Available(largest);
	RDebug::Printf("PH: openvg: no memory (%d), heap %d, free %d, largest %d", aErr, User::Heap().Size(), left, largest);
	return ETrue;
	}

#define try if (TRiTry ri_try; (ri_try.iOn = (_ZN5TTrap4TrapERi(&ri_try.iTrap, ri_try.iErr) == 0)) != EFalse)
#define catch(x) else if (RiNoMemory(ri_try.iErr))
#define throw for (User::Leave(KErrNoMemory);;)

#endif
