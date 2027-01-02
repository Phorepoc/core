// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phesop64inst.cpp -- OURS (SoP64): installs the image's 32-bit payload at boot.
//
// The image carries 32-bit ARM binaries as plain ROM data under z:\sop64\ (rombuild would turn files under sys\bin
// into 64-bit XIP images). A 32-bit process loads its DLLs from \sys\bin32\ and its EXE from \sys\bin\ (sf_lepoc.cpp),
// and an Avkon app finds its resource and icon files on its EXE's drive under the EXE's name (CEikApplication). Until a
// 32-bit SIS install exists, this copies, at every boot, what differs:
//   z:\sop64\*.dll, then z:\sop64\bin32\* ->  c:\sys\bin32
//   z:\sop64\*.exe                         ->  c:\sys\bin
//   z:\sop64\resource\...                  ->  c:\resource\...
// Every file of an image carries the same time, so size and time do not tell a library of this image from one of the image
// before. The image therefore carries a mark of its whole 32-bit payload (tools/p64rom.py: SHA-256 over names and contents),
// copied to the private folder on C: once a run has ended without an error: when the marks differ, or the image has none, the
// contents are compared as well.
//
// pheshellsel runs this, too, and waits for it before it starts a shell that may be a 32-bit program: one that starts
// earlier gets libraries of the image before. Two runs at the same time take turns.
// Log: "PH: [sop64inst] N copied, M up to date (E errors) in T ms".
#include <e32base.h>
#include <e32debug.h>
#include <f32file.h>

_LIT(KRoot, "z:\\sop64\\");

static TInt gCopied, gSame, gErrors;

_LIT(KTurn, "phesop64inst");
_LIT(KMarkFile, "payload.id");
const TInt KMarkLength = 32;
typedef TBuf8<KMarkLength> TMark;
const TInt KBlock = 0x10000;

static TUint8* gBlockA;		// both 0 when the payload is the one of the last run
static TUint8* gBlockB;

// empty when there is none
static void ReadMark(RFs& aFs, const TDesC& aFile, TMark& aMark)
	{
	aMark.Zero();
	RFile f;
	if (f.Open(aFs, aFile, EFileRead | EFileShareReadersOnly) != KErrNone)
		return;
	if (f.Read(aMark) != KErrNone || aMark.Length() != KMarkLength)
		aMark.Zero();
	f.Close();
	}

// an error counts as "not the same": the file is copied then
static TBool SameContents(RFs& aFs, const TDesC& aA, const TDesC& aB)
	{
	RFile a, b;
	if (a.Open(aFs, aA, EFileRead | EFileShareReadersOnly) != KErrNone)
		return EFalse;
	TBool same = EFalse;
	if (b.Open(aFs, aB, EFileRead | EFileShareReadersOnly) == KErrNone)
		{
		TPtr8 pa(gBlockA, KBlock), pb(gBlockB, KBlock);
		for (;;)
			{
			if (a.Read(pa) != KErrNone || b.Read(pb) != KErrNone || pa != pb)
				break;
			if (pa.Length() == 0)
				{
				same = ETrue;
				break;
				}
			}
		b.Close();
		}
	a.Close();
	return same;
	}

static TInt FindName(const TDesC* aName, const TEntry& aEntry)
	{
	return aName->CompareF(aEntry.iName);
	}

static TInt ByName(const TEntry& aA, const TEntry& aB)
	{
	return aA.iName.CompareF(aB.iName);
	}

// aOld: the file of this name in aDstDir, 0 when there is none
static void SyncFile(RFs& aFs, CFileMan& aMan, const TDesC& aSrc, const TEntry& aEntry, const TDesC& aDstDir, const TEntry* aOld)
	{
	TFileName dst(aDstDir);
	dst.Append(aEntry.iName);
	if (aOld && aOld->iSize == aEntry.iSize && aOld->iModified == aEntry.iModified && (!gBlockA || SameContents(aFs, aSrc, dst)))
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
	// what is there already, read at once: looking up each name alone goes through the whole folder every time
	CDir* there = NULL;
	RPointerArray<TEntry> old;
	if (aFs.GetDir(aDstDir, KEntryAttNormal | KEntryAttReadOnly, ESortNone, there) == KErrNone)
		for (TInt k = 0; k < there->Count(); k++)
			old.InsertInOrderAllowRepeats(&(*there)[k], TLinearOrder<TEntry>(ByName));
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
		TInt lo = 0, hi = old.Count();
		while (lo < hi)
			{
			const TInt mid = (lo + hi) / 2;
			if (FindName(&e.iName, *old[mid]) > 0)
				lo = mid + 1;
			else
				hi = mid;
			}
		const TBool found = lo < old.Count() && FindName(&e.iName, *old[lo]) == 0;
		SyncFile(aFs, aMan, src, e, aDstDir, found ? old[lo] : NULL);
		}
	old.Close();
	delete there;
	delete dir;
	}

static void RunL()
	{
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	CFileMan* man = CFileMan::NewL(fs);
	CleanupStack::PushL(man);
	TFileName markFile;
	User::LeaveIfError(fs.CreatePrivatePath(EDriveC));
	User::LeaveIfError(fs.PrivatePath(markFile));
	markFile.Insert(0, _L("z:"));
	markFile.Append(KMarkFile);
	TMark now, last;
	ReadMark(fs, markFile, now);
	markFile[0] = 'c';
	ReadMark(fs, markFile, last);
	const TBool known = now.Length() > 0 && now == last;
	if (!known)
		{
		fs.Delete(markFile);			// a run that is cut short leaves no mark: neither this image nor the one before is taken for installed
		gBlockA = (TUint8*)User::AllocLC(KBlock);
		gBlockB = (TUint8*)User::AllocLC(KBlock);
		}
	TFileName bin32(KRoot);
	bin32.Append(_L("bin32\\"));
	TFileName res(KRoot);
	res.Append(_L("resource\\"));
	// older test copies first: bin32 (the closure) wins
	SyncDir(fs, *man, KRoot, _L("c:\\sys\\bin32\\"), _L(".dll"), EFalse);
	SyncDir(fs, *man, bin32, _L("c:\\sys\\bin32\\"), KNullDesC, EFalse);
	SyncDir(fs, *man, KRoot, _L("c:\\sys\\bin\\"), _L(".exe"), EFalse);
	SyncDir(fs, *man, res, _L("c:\\resource\\"), KNullDesC, ETrue);
	if (!known)
		{
		RFile f;
		if (!gErrors && now.Length() && f.Replace(fs, markFile, EFileWrite) == KErrNone)
			{
			f.Write(now);
			f.Close();
			}
		CleanupStack::PopAndDestroy(2);		// the blocks
		}
	CleanupStack::PopAndDestroy(2, &fs);
	}

GLDEF_C TInt E32Main()
	{
	const TUint32 t0 = User::NTickCount();
	CTrapCleanup* cleanup = CTrapCleanup::New();
	RMutex turn;
	TInt r = turn.CreateGlobal(KTurn);
	if (r == KErrAlreadyExists)
		r = turn.OpenGlobal(KTurn);
	if (r == KErrNone)
		turn.Wait();
	r = KErrNoMemory;
	if (cleanup)
		TRAP(r, RunL());
	delete cleanup;
	RDebug::Printf("PH: [sop64inst] %d copied, %d up to date (%d errors) in %d ms -> %d", gCopied, gSame, gErrors,
		(TInt)(User::NTickCount() - t0), r);
	if (turn.Handle())
		{
		turn.Signal();
		turn.Close();
		}
	return r;
	}
