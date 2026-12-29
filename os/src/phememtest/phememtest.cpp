// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phememtest.cpp -- OURS: do memmove, memcpy and memset of the C library in euser do the right thing for every length, address and overlap,
// and how fast are they? "PH: memtest ... FAILED" = a program's data is damaged.
//   phememtest [rounds]		20000 rounds without a number
#include <e32std.h>
#include <e32base.h>
#include <e32debug.h>
#include <hal.h>
#include <string.h>
#if defined(__aarch64__) || defined(__x86_64__)
#include "../../toolchain/user64/mem_user.h"
#endif

static const TInt KArea = 4096;
static const TInt KScreen = 720 * 1280 * 4;

typedef TAny* (*TMove)(TAny*, const TAny*, size_t);

static TAny* LibMove(TAny* d, const TAny* s, size_t n) { return memmove(d, s, n); }
#if defined(__aarch64__) || defined(__x86_64__)
static __attribute__((noinline)) TAny* Own(TAny* d, const TAny* s, size_t n) { return PhMemMove(d, s, n); }
static __attribute__((noinline)) TAny* OwnSet(TAny* d, TInt v, size_t n) { return PhMemSet(d, v, n); }
#endif
static TAny* LibSet(TAny* d, TInt v, size_t n) { return memset(d, v, n); }

static TUint32 gSeed = 12345;
static TUint32 Rnd(TUint32 aBelow)
	{
	gSeed = gSeed * 1103515245 + 12345;
	return ((gSeed >> 8) & 0xffffff) % aBelow;
	}

// one area with the source and the target in it; the expected result comes from a copy by way of a third area
static TInt CheckMove(const char* aName, TMove aMove, TInt aRounds)
	{
	static TUint8 a[KArea], b[KArea], t[KArea];
	TInt bad = 0;
	for (TInt i = 0; i < aRounds; i++)
		{
		const TInt n = i < 700 ? i % 350 : Rnd(i & 1 ? 200 : 1800);
		const TInt s = 64 + Rnd(1900);
		const TInt d = i & 2 ? 64 + Rnd(1900) : s - 40 + Rnd(80);		// half of them close together
		for (TInt k = 0; k < KArea; k++)
			b[k] = a[k] = (TUint8)(k * 7 + (k >> 8) + i);
		for (TInt k = 0; k < n; k++)
			t[k] = b[s + k];
		for (TInt k = 0; k < n; k++)
			b[d + k] = t[k];
		TAny* r = aMove(a + d, a + s, n);
		TInt k = 0;
		while (k < KArea && a[k] == b[k])
			k++;
		if (k < KArea || r != a + d)
			if (++bad <= 5)
				RDebug::Printf("PH: memtest %s FAILED: length %d from %d to %d, first wrong byte %d", aName, n, s, d, k);
		}
	RDebug::Printf("PH: memtest %s: %d copies, %d wrong%s", aName, aRounds, bad, bad ? " -- FAILED" : "");
	return bad;
	}

static TInt CheckSet(const char* aName, TAny* (*aSet)(TAny*, TInt, size_t), TInt aRounds)
	{
	static TUint8 a[KArea];
	TInt bad = 0;
	for (TInt i = 0; i < aRounds; i++)
		{
		const TInt n = i < 700 ? i % 350 : Rnd(1800);
		const TInt d = 64 + Rnd(1900);
		const TInt v = Rnd(1024);
		for (TInt k = 0; k < KArea; k++)
			a[k] = (TUint8)(v + 1);
		aSet(a + d, v, n);
		for (TInt k = 0; k < KArea; k++)
			if (a[k] != (TUint8)(k >= d && k < d + n ? v : v + 1))
				{
				if (++bad <= 5)
					RDebug::Printf("PH: memtest %s FAILED: length %d at %d, first wrong byte %d", aName, n, d, k);
				break;
				}
		}
	RDebug::Printf("PH: memtest %s: %d fills, %d wrong%s", aName, aRounds, bad, bad ? " -- FAILED" : "");
	return bad;
	}

static TInt gFreq;
static TUint Us(TUint aTicks) { return (TUint)((TUint64)aTicks * 1000000 / gFreq); }

static void Speed(const char* aName, TMove aMove, TUint8* aD, const TUint8* aS)
	{
	TUint us[3];
	static const TInt off[3] = { 0, 4, 2 };
	for (TInt o = 0; o < 3; o++)
		{
		us[o] = KMaxTUint;
		for (TInt i = 0; i < 6; i++)
			{
			const TUint t = User::FastCounter();
			aMove(aD, aS + off[o], KScreen);
			const TUint u = Us(User::FastCounter() - t);
			if (u < us[o])
				us[o] = u;
			}
		}
	TUint ns[4];
	static const TInt len[4] = { 6, 24, 100, 1440 };
	for (TInt l = 0; l < 4; l++)
		{
		const TUint t = User::FastCounter();
		for (TInt i = 0; i < 20000; i++)
			aMove(aD + (i & 63) * 2, aS + (i & 31) * 2 + 2, len[l]);
		ns[l] = Us(User::FastCounter() - t) / 20;
		}
	RDebug::Printf("PH: memtest %s: a screen (3.5 MB) %u us, source 4 bytes on %u, 2 bytes on %u; 6 bytes %u ns, 24 bytes %u, 100 bytes %u, 1440 bytes %u",
		aName, us[0], us[1], us[2], ns[0], ns[1], ns[2], ns[3]);
	}

static void SpeedSet(const char* aName, TAny* (*aSet)(TAny*, TInt, size_t), TUint8* aD)
	{
	TUint best = KMaxTUint;
	for (TInt i = 0; i < 6; i++)
		{
		const TUint t = User::FastCounter();
		aSet(aD, 0, KScreen);
		const TUint u = Us(User::FastCounter() - t);
		if (u < best)
			best = u;
		}
	RDebug::Printf("PH: memtest %s: a screen (3.5 MB) %u us", aName, best);
	}

GLDEF_C TInt E32Main()
	{
	TInt rounds = 20000;
	HBufC* cmd = HBufC::New(User::CommandLineLength() + 1);
	if (cmd)
		{
		TPtr p = cmd->Des();
		User::CommandLine(p);
		TLex lex(p);
		TInt v = 0;
		if (lex.Val(v) == KErrNone && v > 0)
			rounds = v;
		delete cmd;
		}
	RProcess::Rendezvous(KErrNone);
	HAL::Get(HAL::EFastCounterFrequency, gFreq);
	TInt bad = CheckMove("memmove", LibMove, rounds) + CheckSet("memset", LibSet, rounds);
#if defined(__aarch64__) || defined(__x86_64__)
	bad += CheckMove("own", Own, rounds) + CheckSet("own set", OwnSet, rounds);
#endif
	RChunk c;
	if (c.CreateLocal(2 * KScreen + 0x2000, 2 * KScreen + 0x2000) == KErrNone)
		{
		TUint8* s = c.Base();
		TUint8* d = s + KScreen + 0x1000;
		LibSet(s, 1, 2 * KScreen + 0x2000);
		Speed("memmove", LibMove, d, s);
#if defined(__aarch64__) || defined(__x86_64__)
		Speed("own", Own, d, s);
#endif
		SpeedSet("memset", LibSet, d);
#if defined(__aarch64__) || defined(__x86_64__)
		SpeedSet("own set", OwnSet, d);
#endif
		c.Close();
		}
	RDebug::Printf("PH: memtest end: %s", bad ? "FAILED" : "passed");
	return bad ? KErrGeneral : KErrNone;
	}
