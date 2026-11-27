// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phestarttest.cpp -- OURS: a load probe for a test image that never starts. Step 1: RProcess::Create of
// phecxxtest.exe, resumed, its state after 10 s (pending = alive or hung). Step 2: RLibrary::Load of pheeh.dll on its
// own thread, whether it returned within 10 s. Every result is printed before the next step can block, and the summary
// is repeated (ring-buffer boot logs keep only the newest part).
#include <e32std.h>
#include <e32debug.h>

static volatile TInt LoadResult = 1;	// 1 = still inside Load

static TInt LoadThread(TAny*)
	{
	RLibrary lib;
	const TInt r = lib.Load(_L("pheeh.dll"));
	LoadResult = r;
	if (r == KErrNone)
		lib.Close();
	return KErrNone;
	}

GLDEF_C TInt E32Main()
	{
	RDebug::Printf("PHESTARTTEST begin");
	RProcess p;
	const TInt rp = p.Create(_L("phecxxtest.exe"), KNullDesC);
	RDebug::Printf("PHESTARTTEST create %d", rp);
	TInt ex = -1, er = 0;
	if (rp == KErrNone)
		{
		p.Resume();
		User::After(10000000);
		ex = p.ExitType(); er = p.ExitReason();
		RDebug::Printf("PHESTARTTEST after 10 s: exit type %d reason %d (2 = pending)", ex, er);
		}
	RThread t;
	const TInt rt = t.Create(_L("load"), LoadThread, 0x4000, NULL, NULL);
	if (rt == KErrNone)
		t.Resume();
	User::After(10000000);
	RDebug::Printf("PHESTARTTEST pheeh load: %d (1 = still blocked after 10 s)", (TInt)LoadResult);
	for (TInt i = 0; i < 60; ++i)
		{
		RDebug::Printf("PHESTARTTEST create %d, exit type %d reason %d, pheeh load %d", rp, ex, er, (TInt)LoadResult);
		User::After(2000000);
		}
	return KErrNone;
	}
