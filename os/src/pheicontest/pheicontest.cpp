// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheicontest.cpp -- OURS: creates pictures of a MIF file at several sizes and duplicates them, as the keys of the on-screen
// keyboard do. pheicontest [FILE FIRST-ID LAST-ID]; without arguments the pictures of the full-screen keyboard.
// "pheicontest nokeys" tells the text input that the device has no keys, "pheicontest keys" that it has.
// Prints "PH: icontest <id> <size>: error, handle, error of Duplicate".
#include <e32base.h>
#include <e32debug.h>
#include <e32property.h>
#include <bacline.h>
#include <fbs.h>
#include <eikenv.h>
#include <AknIconUtils.h>

static void OneL(const TDesC& aFile, TInt aId, TInt aWidth, TInt aHeight)
	{
	CFbsBitmap* bitmap = NULL;
	CFbsBitmap* mask = NULL;
	AknIconUtils::CreateIconL(bitmap, mask, aFile, aId, aId + 1);
	CleanupStack::PushL(bitmap);
	CleanupStack::PushL(mask);
	const TInt m = AknIconUtils::SetSize(mask, TSize(aWidth, aHeight), EAspectRatioNotPreserved);
	const TInt b = AknIconUtils::SetSize(bitmap, TSize(aWidth, aHeight), EAspectRatioNotPreserved);
	CFbsBitmap* copy = new (ELeave) CFbsBitmap;
	const TInt d = copy->Duplicate(bitmap->Handle());
	const TInt dm = copy->Duplicate(mask->Handle());
	RDebug::Printf("PH: icontest %d %dx%d: picture %d mask %d, handle %x %x, duplicate %d %d", aId, aWidth, aHeight, b, m, bitmap->Handle(), mask->Handle(), d, dm);
	delete copy;
	CleanupStack::PopAndDestroy(2, bitmap);
	}

static void MainL()
	{
	TFileName file(_L("z:\\resource\\apps\\peninputgenericvkb.mif"));
	TInt first = 16384, last = 16490;
	CCommandLineArguments* args = CCommandLineArguments::NewLC();
	if (args->Count() == 2)
		{
		const TUid KFepProperty = { 0x101F876E };
		const TInt r = RProperty::Set(KFepProperty, 4, args->Arg(1).Compare(_L("nokeys")) ? 1 : 0);
		RDebug::Printf("PH: icontest keys: %d", r);
		CleanupStack::PopAndDestroy(args);
		return;
		}
	if (args->Count() == 4)
		{
		file.Copy(args->Arg(1));
		TLex a(args->Arg(2)), b(args->Arg(3));
		User::LeaveIfError(a.Val(first));
		User::LeaveIfError(b.Val(last));
		}
	CleanupStack::PopAndDestroy(args);
	for (TInt id = first; id <= last; id += 2)
		{
		TRAPD(r, OneL(file, id, 0, 0); OneL(file, id, 40, 30));
		if (r != KErrNone) RDebug::Printf("PH: icontest %d: leaves with %d", id, r);
		}
	}

GLDEF_C TInt E32Main()
	{
	CEikonEnv* env = new CEikonEnv;				// (the icon library asks for one; it brings the cleanup stack)
	if (!env) return KErrNoMemory;
	TRAPD(r, env->ConstructL(EFalse));
	if (r == KErrNone)
		{
		env->DisableExitChecks(ETrue);
		TRAP(r, MainL());
		}
	RDebug::Printf("PH: icontest done: %d", r);
	env->DestroyEnvironment();
	return r;
	}
