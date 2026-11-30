// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phehaltick: the HAL's timer attributes against what the kernel really does. Over 2 s of wall time
// (User::After), the nanokernel tick count times HAL ENanoTickPeriod and the fast counter divided by HAL
// EFastCounterFrequency must both give about 2 s. One "[haltick] PASS" or "[haltick] FAIL ..." line.
#include <e32base.h>
#include <e32debug.h>
#include <hal.h>

static TInt Get(HALData::TAttribute aAttr)
	{
	TInt v = 0;
	return HAL::Get(aAttr, v) == KErrNone ? v : -1;
	}

// within 25 % of 2 000 000 us (User::After and the scheduler round the wait, never by that much)
static TBool Near2s(TInt64 aUs)
	{
	return aUs > 1500000 && aUs < 2500000;
	}

TInt E32Main()
	{
	const TInt nano = Get(HALData::ENanoTickPeriod);
	const TInt sys = Get(HALData::ESystemTickPeriod);
	const TInt fcf = Get(HALData::EFastCounterFrequency);
	RDebug::Printf("[haltick] HAL ENanoTickPeriod=%d ESystemTickPeriod=%d EFastCounterFrequency=%d", nano, sys, fcf);

	const TUint n0 = User::NTickCount();
	const TUint32 f0 = User::FastCounter();
	User::After(2000000);
	const TUint n1 = User::NTickCount();
	const TUint32 f1 = User::FastCounter();

	const TInt64 nanoUs = TInt64(TUint(n1 - n0)) * nano;
	const TInt64 fastUs = fcf > 0 ? TInt64(TUint32(f1 - f0)) * 1000000 / fcf : -1;
	RDebug::Printf("[haltick] 2 s: %u nanokernel ticks -> %d ms, fast counter -> %d ms", TUint(n1 - n0),
		TInt(nanoUs / 1000), TInt(fastUs / 1000));
	if (Near2s(nanoUs) && Near2s(fastUs))
		RDebug::Printf("[haltick] PASS");
	else
		RDebug::Printf("[haltick] FAIL nanokernel=%d ms fastcounter=%d ms (expected about 2000)", TInt(nanoUs / 1000),
			TInt(fastUs / 1000));
	return KErrNone;
	}
