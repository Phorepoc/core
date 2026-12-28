// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phedirtest.cpp -- OURS: what the file system takes to find a name in a folder of many files, and whether it finds the right one.
// phedirtest [DRIVE [FILES [CALLS]]]: makes \phedir\ with FILES (500) empty files with long names on DRIVE (C), asks for names that are
// there and names that are not, lists the folder, removes it again. Prints "PH: dirtest <case> <us per call>" and "PH: dirtest FAIL".
#include <e32base.h>
#include <e32debug.h>
#include <f32file.h>
#include <bacline.h>
#include <hal.h>

static TInt gPerSecond = 0, gFailed = 0, gCalls = 200;

static void Expect(TBool aOk, const char* aWhat, TInt aGot)
	{
	if (!aOk && gFailed++ < 20) RDebug::Printf("PH: dirtest FAIL %s: %d", aWhat, aGot);
	}

static void Time(RFs& aFs, const char* aCase, const TDesC& aName, TInt aExpected)
	{
	TEntry e;
	TUint att;
	TInt r = KErrNone;
	aFs.Entry(aName, e);
	TUint32 t = User::FastCounter();
	for (TInt i = 0; i < gCalls && r == KErrNone; ++i) { const TInt a = aFs.Entry(aName, e); if (a != aExpected) r = a ? a : 1; }
	t = User::FastCounter() - t;
	Expect(r == KErrNone, aCase, r);
	r = aFs.Att(aName, att);
	Expect(r == aExpected, aCase, r);
	RDebug::Printf("PH: dirtest %s %d us per call", aCase, (TInt)((TInt64)t * 1000000 / gPerSecond / gCalls));
	}

static void MainL()
	{
	CCommandLineArguments* args = CCommandLineArguments::NewLC();
	TText drive = 'C';
	TInt files = 500;
	if (args->Count() > 1 && args->Arg(1).Length()) drive = args->Arg(1)[0];
	if (args->Count() > 2) { TLex l(args->Arg(2)); User::LeaveIfError(l.Val(files)); }
	if (args->Count() > 3) { TLex l(args->Arg(3)); User::LeaveIfError(l.Val(gCalls)); }
	CleanupStack::PopAndDestroy(args);
	User::LeaveIfError(HAL::Get(HAL::EFastCounterFrequency, gPerSecond));
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	TFileName folder, n;
	folder.Format(_L("%c:\\phedir\\"), drive);
	CFileMan* fm = CFileMan::NewL(fs);
	CleanupStack::PushL(fm);
	fm->RmDir(folder);
	User::LeaveIfError(fs.MkDirAll(folder));
	_LIT(KName, "%Sphe_component_library_%04d.dll");
	TUint32 t = User::FastCounter();
	for (TInt i = 0; i < files; ++i)
		{
		n.Format(KName, &folder, i);
		RFile f;
		const TInt r = f.Create(fs, n, EFileWrite);
		f.Close();
		Expect(r == KErrNone, "create", r);
		}
	t = User::FastCounter() - t;
	RDebug::Printf("PH: dirtest create %d us per file", (TInt)((TInt64)t * 1000000 / gPerSecond / files));
	n.Format(KName, &folder, 0);
	Time(fs, "first", n, KErrNone);
	n.Format(KName, &folder, files - 1);
	Time(fs, "last", n, KErrNone);
	n.Format(KName, &folder, files);
	Time(fs, "missing", n, KErrNotFound);
	n.Copy(folder);
	n.Append(_L("missing.dll"));				// also a name in the old 8.3 form
	Time(fs, "missing 8.3", n, KErrNotFound);
	n.Copy(folder);
	n.Append(_L("another missing file.dll"));
	Time(fs, "missing, other letters", n, KErrNotFound);
	n.Copy(folder);
	n.Append(_L("MISSING.DLL"));
	Time(fs, "missing 8.3 capitals", n, KErrNotFound);
	n.Format(KName, &folder, files);
	Time(fs, "missing again", n, KErrNotFound);
	// the ROM's own file system
	n.Format(_L("Z:\\resource\\phe_no_such_file.rsc"));
	Time(fs, "missing on Z:", n, KErrNotFound);
	t = User::FastCounter();
	CDir* dir = NULL;
	TInt r = fs.GetDir(folder, KEntryAttNormal, ESortNone, dir);
	t = User::FastCounter() - t;
	Expect(r == KErrNone && dir && dir->Count() == files, "list", r ? r : dir->Count());
	delete dir;
	RDebug::Printf("PH: dirtest list %d us", (TInt)((TInt64)t * 1000000 / gPerSecond));
	// each file by its name, in other letters, with a dot behind it, by its short name; wildcards; and what must not match
	for (TInt i = 0; i < files; i += 7)
		{
		TEntry e;
		n.Format(KName, &folder, i);
		r = fs.Entry(n, e);
		Expect(r == KErrNone && n.Right(e.iName.Length()) == e.iName, "name", r);
		TFileName s;
		const TInt q = fs.GetShortName(n, s);
		Expect(q == KErrNone, "short name", q);
		if (q == KErrNone)
			{
			s.Insert(0, folder);
			r = fs.Entry(s, e);
			Expect(r == KErrNone && n.Right(e.iName.Length()) == e.iName, "by short name", r);
			}
		n.UpperCase();
		r = fs.Entry(n, e);
		Expect(r == KErrNone, "capitals", r);
		n.SetLength(n.Length() - 1);
		r = fs.Entry(n, e);
		Expect(r == KErrNotFound, "cut name", r);
		}
	// letters outside ASCII, both ways
	_LIT(KSmall, "%S\x00e4rger \x03b1\x03b2\x03b3.txt");
	_LIT(KLarge, "%S\x00c4RGER \x0391\x0392\x0393.TXT");
	n.Format(KSmall, &folder);
	RFile f;
	r = f.Create(fs, n, EFileWrite);
	f.Close();
	Expect(r == KErrNone, "create with other letters", r);
	TEntry e;
	n.Format(KLarge, &folder);
	r = fs.Entry(n, e);
	Expect(r == KErrNone, "capitals of other letters", r);
	r = f.Create(fs, n, EFileWrite);
	f.Close();
	Expect(r == KErrAlreadyExists, "the same name in capitals", r);
	n.Copy(folder);
	n.Append(_L("*_0007.dll"));
	r = fs.GetDir(n, KEntryAttNormal, ESortNone, dir);
	Expect(r == KErrNone && dir->Count() == 1, "wildcard", r);
	if (r == KErrNone) delete dir;
	r = fm->RmDir(folder);
	Expect(r == KErrNone, "remove", r);
	CleanupStack::PopAndDestroy(2, &fs);
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* c = CTrapCleanup::New();
	if (!c) return KErrNoMemory;
	TRAPD(r, MainL());
	RDebug::Printf("PH: dirtest done: %d, %d failed", r, gFailed);
	delete c;
	return r ? r : gFailed ? KErrGeneral : KErrNone;
	}
