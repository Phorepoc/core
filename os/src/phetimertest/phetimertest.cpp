// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phetimertest.cpp -- phetimertest [rounds]: timers that are cancelled in the moment they expire. Every thread starts a short timer, cancels it about
// when it expires and starts a long one at once. A kernel whose expiry handler still runs after the cancel ends the long one early, and
// takes its timer for idle while it is queued: later the timer queues are damaged and the kernel stops. A test: not in the images.
#include <e32base.h>
#include <e32cons.h>
#include <e32debug.h>
#include <e32atomics.h>
#include <hal.h>

const TInt KThreads = 3;
const TInt KLongMs = 24;

static TInt gRounds = 4000;
static volatile TInt gEarly, gWrong, gExpired, gLate;
static TInt gFreq;

static TUint32 Us(TUint32 aFrom)
	{
	return (TUint32)((TUint64)(User::FastCounter() - aFrom) * 1000000 / (TUint)gFreq);
	}

// Until the second tick after aTick. A virtual machine serves its timers on the last processor: if every processor only waits here,
// the tick never comes. So a wait that takes too long gives its processor back.
static void WaitTicks(TUint32 aTick)
	{
	TUint32 t = User::FastCounter();
	while (User::NTickCount() - aTick < 2)
		{
		if (Us(t) > 4000)
			{
			__e32_atomic_add_ord32(&gLate, 1);
			User::After(1000);
			t = User::FastCounter();
			}
		}
	}

static TInt Racer(TAny* aIndex)
	{
	const TInt me = (TInt)(unsigned long)aIndex;
	RTimer timer;
	if (timer.CreateLocal() != KErrNone)
		return KErrNoMemory;
	TUint32 random = 12345 + me * 7919;
	for (TInt i = 0; i < gRounds; ++i)
		{
		random = random * 1664525 + 1013904223;
		TRequestStatus s;
		TUint32 tick = User::NTickCount();
		timer.HighRes(s, 1000);
		// It expires with the second tick from now; the handler runs a few microseconds later.
		WaitTicks(tick);
		TUint32 t = User::FastCounter();
		const TUint32 wait = (random >> 8) % 24;
		while (Us(t) < wait) {}
		const TBool there = s != KRequestPending;
		timer.Cancel();
		User::WaitForRequest(s);
		if (there)
			__e32_atomic_add_ord32(&gExpired, 1);
		if (s != KErrNone && s != KErrCancel)
			__e32_atomic_add_ord32(&gWrong, 1);
		// One in eight waits to the end; the others are cancelled and started again on top of what is left behind.
		const TInt ms = (i & 7) ? 3 : KLongMs;
		t = User::FastCounter();
		tick = User::NTickCount();
		timer.HighRes(s, ms * 1000);
		if (i & 7)
			{
			while (Us(t) < 300) {}
			if (s != KRequestPending && User::NTickCount() - tick < 2)
				__e32_atomic_add_ord32(&gEarly, 1);
			timer.Cancel();
			User::WaitForRequest(s);
			}
		else
			{
			User::WaitForRequest(s);
			if (User::NTickCount() - tick < (TUint32)ms - 1)
				__e32_atomic_add_ord32(&gEarly, 1);
			if (s != KErrNone)
				__e32_atomic_add_ord32(&gWrong, 1);
			}
		if ((i & 255) == 255)
			User::After(1000);
		}
	timer.Close();
	return KErrNone;
	}

// Threads that end while their timer expires: the kernel frees a timer whose handler may still run.
static TInt Leaver(TAny* aIndex)
	{
	RTimer timer;
	if (timer.CreateLocal() != KErrNone)
		return KErrNoMemory;
	TRequestStatus s;
	const TUint32 tick = User::NTickCount();
	timer.HighRes(s, 1000);
	WaitTicks(tick);
	const TUint32 t = User::FastCounter();
	const TUint32 wait = (TInt)(unsigned long)aIndex * 7 % 30;
	while (Us(t) < wait) {}
	return KErrNone;		// neither cancelled nor closed
	}

static TPtrC8 Verdict(TInt aFailed)
	{
	return gEarly || gWrong || aFailed ? _L8("FAILED") : _L8("passed");
	}

GLDEF_C TInt E32Main()
	{
	TBuf<256> arg;
	if (User::CommandLineLength() <= arg.MaxLength())
		User::CommandLine(arg);
	arg.Trim();
	TInt n;
	if (TLex(arg).Val(n) == KErrNone && n > 0)
		gRounds = n;
	if (HAL::Get(HAL::EFastCounterFrequency, gFreq) != KErrNone || gFreq <= 0)
		gFreq = 1000000;
	RDebug::Printf("PH: timertest start: %d threads, %d rounds", KThreads, gRounds);
	RThread threads[KThreads];
	TRequestStatus ends[KThreads];
	TInt i;
	for (i = 0; i < KThreads; ++i)
		{
		TBuf<16> name;
		name.Format(_L("racer%d"), i);
		if (threads[i].Create(name, Racer, 0x2000, NULL, (TAny*)(unsigned long)i) != KErrNone)
			{
			RDebug::Printf("PH: timertest no thread");
			return KErrNoMemory;
			}
		threads[i].Logon(ends[i]);
		threads[i].Resume();
		}
	TInt failed = 0;
	for (i = 0; i < KThreads; ++i)
		{
		User::WaitForRequest(ends[i]);
		if (threads[i].ExitType() != EExitKill || ends[i] != KErrNone)
			++failed;
		threads[i].Close();
		}
	TPtrC8 verdict(Verdict(failed));
	RDebug::Printf("PH: timertest cancel %S: %d early, %d wrong results, %d threads failed (%d expired before the cancel, %d late ticks)",
				   &verdict, gEarly, gWrong, failed, gExpired, gLate);
	const TInt ends1 = gRounds / 4;
	for (i = 0; i < ends1; ++i)
		{
		RThread t;
		if (t.Create(KNullDesC, Leaver, 0x2000, NULL, (TAny*)(unsigned long)i) != KErrNone)
			{
			++failed;
			break;
			}
		TRequestStatus s;
		t.Logon(s);
		t.Resume();
		User::WaitForRequest(s);
		t.Close();
		}
	RDebug::Printf("PH: timertest %d threads ended with a timer", i);
	verdict.Set(Verdict(failed));
	RDebug::Printf("PH: timertest done: %S", &verdict);
	return KErrNone;
	}
