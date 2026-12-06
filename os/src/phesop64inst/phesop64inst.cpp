// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phesop64inst.cpp -- OURS (SoP64, docs/phorepoc/sop64.md): installs the image's 32-bit payload at boot.
//
// The image carries 32-bit ARM binaries as plain ROM data under z:\sop64\ (rombuild would turn files under sys\bin
// into 64-bit XIP images). A 32-bit process loads its DLLs from \sys\bin32\ and its EXE from \sys\bin\ (sf_lepoc.cpp),
// and an Avkon app finds its resource and icon files on its EXE's drive under the EXE's name (CEikApplication). Until a
// 32-bit SIS install exists, this copies, at every boot, what differs (size or time):
//   z:\sop64\*.dll, then z:\sop64\bin32\* ->  c:\sys\bin32
//   z:\sop64\*.exe                         ->  c:\sys\bin
//   z:\sop64\resource\...                  ->  c:\resource\...
// Log: "PH: [sop64inst] N copied, M up to date (E errors) in T ms".
#include <e32base.h>
#include <e32debug.h>
#include <f32file.h>

_LIT(KRoot, "z:\\sop64\\");

static TInt gCopied, gSame, gErrors;

static void SyncFile(RFs& aFs, CFileMan& aMan, const TDesC& aSrc, const TEntry& aEntry, const TDesC& aDstDir)
	{
	TFileName dst(aDstDir);
	dst.Append(aEntry.iName);
	TEntry d;
	if (aFs.Entry(dst, d) == KErrNone && d.iSize == aEntry.iSize && d.iModified == aEntry.iModified)
		{
		++gSame;
		return;
		}
	aFs.SetAtt(dst, 0, KEntryAttReadOnly);
	TInt r = aMan.Copy(aSrc, dst, CFileMan::EOverWrite);
	if (r == KErrNone)
		{
		aFs.SetModified(dst, aEntry.iModified);
		aFs.SetAtt(dst, 0, KEntryAttReadOnly);	// ROM files copy read-only: later updates must overwrite them
		++gCopied;
		}
	else
		{
		++gErrors;
		TBuf8<KMaxFileName> n8;
		n8.Copy(dst);
		RDebug::Printf("PH: [sop64inst] copy %s -> %d", n8.PtrZ(), r);
		}
	}

// every file of aSrcDir (recursively when aRecurse) into aDstDir; aExt filters by extension (empty = all)
static void SyncDir(RFs& aFs, CFileMan& aMan, const TDesC& aSrcDir, const TDesC& aDstDir, const TDesC& aExt, TBool aRecurse)
	{
	CDir* dir = NULL;
	if (aFs.GetDir(aSrcDir, KEntryAttNormal | KEntryAttDir | KEntryAttReadOnly, ESortNone, dir) != KErrNone)
		return;
	aFs.MkDirAll(aDstDir);
	for (TInt i = 0; i < dir->Count(); i++)
		{
		const TEntry& e = (*dir)[i];
		TFileName src(aSrcDir);
		src.Append(e.iName);
		if (e.IsDir())
			{
			if (aRecurse)
				{
				src.Append('\\');
				TFileName dst(aDstDir);
				dst.Append(e.iName);
				dst.Append('\\');
				SyncDir(aFs, aMan, src, dst, aExt, ETrue);
				}
			continue;
			}
		if (aExt.Length() && TParsePtrC(e.iName).Ext().CompareF(aExt) != 0)
			continue;
		SyncFile(aFs, aMan, src, e, aDstDir);
		}
	delete dir;
	}

static void RunL()
	{
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	CFileMan* man = CFileMan::NewL(fs);
	CleanupStack::PushL(man);
	TFileName bin32(KRoot);
	bin32.Append(_L("bin32\\"));
	TFileName res(KRoot);
	res.Append(_L("resource\\"));
	// older test copies first: bin32 (the closure) wins
	SyncDir(fs, *man, KRoot, _L("c:\\sys\\bin32\\"), _L(".dll"), EFalse);
	SyncDir(fs, *man, bin32, _L("c:\\sys\\bin32\\"), KNullDesC, EFalse);
	SyncDir(fs, *man, KRoot, _L("c:\\sys\\bin\\"), _L(".exe"), EFalse);
	SyncDir(fs, *man, res, _L("c:\\resource\\"), KNullDesC, ETrue);
	CleanupStack::PopAndDestroy(2, &fs);
	}

GLDEF_C TInt E32Main()
	{
	const TUint32 t0 = User::NTickCount();
	CTrapCleanup* cleanup = CTrapCleanup::New();
	TInt r = KErrNoMemory;
	if (cleanup)
		TRAP(r, RunL());
	delete cleanup;
	RDebug::Printf("PH: [sop64inst] %d copied, %d up to date (%d errors) in %d ms -> %d", gCopied, gSame, gErrors,
		(TInt)(User::NTickCount() - t0), r);
	return r;
	}
