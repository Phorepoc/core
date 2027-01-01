// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// pheexectest.cpp -- what a program may do with its own memory: run its code, not its data, and not write its code.
//
// Each attempt is made by a thread of its own. Where it is not allowed, the system has to end that thread with a panic, and only that
// thread. An attacker who can make a program write too much then still has no place for instructions of their own. A program that makes
// code at run time puts it into a chunk of RChunk::CreateLocalCode(), which has to work.

#include <e32std.h>
#include <e32debug.h>

static TInt gBad = 0;

static void Check(const char* aWhat, TBool aOk, TInt aValue)
	{
	if (!aOk)
		++gBad;
	RDebug::Printf("PH: [exectest] %s: %s (%d)", aWhat, aOk ? "ok" : "WRONG", aValue);
	}

// A function that returns KRan
static const TInt KRan = 42;
#if defined(__aarch64__)
static const TUint32 KCode[] = { 0x52800540, 0xD65F03C0 };					// mov w0, #42; ret
#elif defined(__arm__) || defined(__MARM__)
static const TUint32 KCode[] = { 0xE3A0002A, 0xE12FFF1E };					// mov r0, #42; bx lr
#else
static const TUint8 KCode[] = { 0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3 };		// mov eax, 42; ret
#endif
typedef TInt (*TMade)();
static TUint32 gStatic[8];

static void Put(TAny* aTo)
	{
	Mem::Copy(aTo, KCode, sizeof(KCode));
	User::IMB_Range(aTo, (TUint8*)aTo + sizeof(KCode));
	}

static TInt Run(TAny* aCode)
	{
	TUint32 stack[8];
	if (!aCode)
		{
		Put(stack);
		aCode = stack;
		}
	return ((TMade)aCode)();
	}

static TInt Write(TAny* aTo)
	{
	volatile TUint8* const p = (volatile TUint8*)aTo;
	*p = *p;
	return KRan;
	}

// True if the thread came to its end, false if it was stopped. aReason = why it ended
static TBool Allowed(TThreadFunction aDo, TAny* aWith, TInt& aReason)
	{
	RThread t;
	aReason = t.Create(KNullDesC, aDo, 0x4000, NULL, aWith);
	if (aReason != KErrNone)
		return EFalse;
	TRequestStatus s;
	t.Logon(s);
	t.Resume();
	User::WaitForRequest(s);
	const TExitType e = t.ExitType();
	aReason = t.ExitReason();
	t.Close();
	return e == EExitKill && aReason == KRan;
	}

static void Refused(const char* aWhat, TThreadFunction aDo, TAny* aWith)
	{
	TInt r;
	const TBool was = Allowed(aDo, aWith, r);
	Check(aWhat, !was && r == 3, r);		// KERN-EXEC 3; any other end was not the protection
	}

TInt E32Main()
	{
	RDebug::Printf("PH: [exectest] start");
	User::SetJustInTime(EFalse);
	TInt r;
	RChunk code;
	r = code.CreateLocalCode(0x1000, 0x1000);
	TBool ran = EFalse;
	if (r == KErrNone)
		{
		Put(code.Base());
		ran = Allowed(Run, code.Base(), r);
		}
	Check("code in a chunk made for code runs", ran, r);	// (and so the same bytes elsewhere are right too)
	Put(gStatic);
	Refused("static data does not run", Run, gStatic);
	Refused("a stack does not run", Run, NULL);
	TAny* const heap = User::Alloc(64);
	if (heap)
		Put(heap);
	Check("memory from the heap", heap != NULL, 0);
	if (heap)
		Refused("the heap does not run", Run, heap);
	RChunk data;
	r = data.CreateDisconnectedLocal(0, 0x1000, 0x10000);
	Check("a chunk for data", r == KErrNone, r);
	if (r == KErrNone)
		{
		Put(data.Base());
		Refused("a chunk for data does not run", Run, data.Base());
		}
	Refused("the code of a program is not written", Write, (TAny*)(TLinAddr)&Run);
	data.Close();
	code.Close();
	User::Free(heap);
	RDebug::Printf("PH: [exectest] end: %d wrong", gBad);
	return gBad;
	}
