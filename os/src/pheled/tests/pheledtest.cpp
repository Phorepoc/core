// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// pheledtest.cpp -- the status LED by hand, from the shell:
//   pheledtest on SECONDS [RRGGBB]              a program's steady light (CHWRMLight)
//   pheledtest flash SECONDS [RRGGBB [ON OFF]]  a flashing one (milliseconds)
//   pheledtest die SECONDS                      a steady light, and the program panics with it on: the light must go off
//   pheledtest torch SECONDS                    the torch
//   pheledtest calls N                          the log engine's number of new missed calls (0 = seen)
//   pheledtest set EVENT RRGGBB                 the colour of an event (pheledlogic.h; 000000 = not shown), "set on 0 / 1" the switch
#include <e32base.h>
#include <e32debug.h>
#include <centralrepository.h>
#include <hwrmlight.h>
#include "../pheled.h"

static TInt Number(TLex& aArgs, TRadix aRadix, TInt aDefault)
	{
	TUint v;
	TLex word(aArgs.NextToken());
	return word.Val(v, aRadix) == KErrNone ? (TInt)v : aDefault;
	}

static void SetL(TUid aRepository, TUint32 aKey, TInt aValue)
	{
	CRepository* r = CRepository::NewLC(aRepository);
	User::LeaveIfError(r->Set(aKey, aValue));
	CleanupStack::PopAndDestroy(r);
	}

static void LightL(const TDesC& aWhat, TLex& aArgs)
	{
	const TInt seconds = Number(aArgs, EDecimal, 10);
	const TInt rgb = Number(aArgs, EHex, -1);
	const TInt on = Number(aArgs, EDecimal, 0), off = Number(aArgs, EDecimal, 0);
	THWRMLightColor colour;
	colour.iRed = (TUint8)(rgb >> 16);
	colour.iGreen = (TUint8)(rgb >> 8);
	colour.iBlue = (TUint8)rgb;
	CHWRMLight* light = CHWRMLight::NewL();
	CleanupStack::PushL(light);
	if (aWhat.CompareF(_L("torch")) == 0)
		light->LightOnL(KPheTorchTarget, KHWRMInfiniteDuration);
	else if (aWhat.CompareF(_L("flash")) == 0)
		{
		if (rgb >= 0)
			light->LightBlinkL(KPheLedTarget, KHWRMInfiniteDuration, on, off, KHWRMDefaultIntensity, colour);
		else
			light->LightBlinkL(KPheLedTarget, KHWRMInfiniteDuration);
		}
	else if (rgb >= 0)
		light->LightOnL(KPheLedTarget, KHWRMInfiniteDuration, colour);
	else
		light->LightOnL(KPheLedTarget, KHWRMInfiniteDuration);
	RDebug::Printf("PH: [ledtest] on for %d s", seconds);
	User::After(seconds * 1000000);
	if (aWhat.CompareF(_L("die")) == 0)
		User::Panic(_L("ledtest"), 0);
	CleanupStack::PopAndDestroy(light);
	}

static void RunL()
	{
	CActiveScheduler* scheduler = new (ELeave) CActiveScheduler;
	CleanupStack::PushL(scheduler);
	CActiveScheduler::Install(scheduler);
	TBuf<128> line;
	if (User::CommandLineLength() <= line.MaxLength())
		User::CommandLine(line);
	TLex args(line);
	const TPtrC what = args.NextToken();
	if (what.CompareF(_L("calls")) == 0)
		SetL(TUid::Uid(0x101F874E), 6, Number(args, EDecimal, 0));	// KCRUidLogs, KLogsNewMissedCalls
	else if (what.CompareF(_L("set")) == 0)
		{
		TLex event(args.NextToken());
		TInt e;
		if (event.Val(e) == KErrNone)
			SetL(KPheLedRepository, KPheLedKeyColour + e, Number(args, EHex, 0));
		else
			SetL(KPheLedRepository, KPheLedKeyOn, Number(args, EDecimal, 1));
		}
	else
		LightL(what, args);
	CleanupStack::PopAndDestroy(scheduler);
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	TRAPD(r, RunL());
	RDebug::Printf("PH: [ledtest] %d", r);
	delete cleanup;
	return r;
	}
