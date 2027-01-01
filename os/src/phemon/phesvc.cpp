// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phesvc.cpp -- the service starter of an image with a file server and no display: what the file server's start program runs
// when the drives are mounted. It works through z:\sys\data\start.txt, one program per line, in order:
//
//   ready PROGRAM [ARGUMENTS]   start it and wait until it says that it is ready, or ends; for a server the next ones need
//   done  PROGRAM [ARGUMENTS]   start it and wait until it has ended
//   start PROGRAM [ARGUMENTS]   start it and go on
//   keep  PROGRAM [ARGUMENTS]   start it and go on; when it ends, start it again
//
// An empty line and a line that begins with # are left out. No wait is longer than 30 seconds: a service that hangs must not
// keep the monitor, which is one of the lines, from starting. Every start that fails is a line in the kernel's log.
#include <e32std.h>
#include <e32base.h>
#include <e32debug.h>
#include <f32file.h>

_LIT(KList, "z:\\sys\\data\\start.txt");
const TInt KListMax = 0x2000;
const TInt KPatience = 30 * 1000000;
const TInt KKeepMax = 16;
const TInt KShortLife = 10;			// seconds: a program that ended sooner waits before it is started again
const TInt KPauseMax = 60;			// ... at most this long

struct TKept
	{
	TBuf<KMaxFileName> iName;
	TBuf<256> iArgs;
	RProcess iProcess;
	TRequestStatus iEnded;
	TTime iStarted;
	TInt iPause;					// seconds before the next start
	};

static TKept* gKept[KKeepMax];
static TInt gKeptCount;

static TInt Create(RProcess& aProcess, const TDesC& aName, const TDesC& aArgs)
	{
	const TInt r = aProcess.Create(aName, aArgs);
	if (r != KErrNone)
		RDebug::Print(_L("PH: [start] %S: %d"), &aName, r);
	return r;
	}

// aStatus, or the end of the patience; the request is over in either case
static TBool Wait(RProcess& aProcess, TRequestStatus& aStatus, TBool aRendezvous)
	{
	RTimer timer;
	TRequestStatus late;
	if (timer.CreateLocal() != KErrNone)
		{
		User::WaitForRequest(aStatus);
		return ETrue;
		}
	timer.After(late, KPatience);
	User::WaitForRequest(aStatus, late);
	const TBool inTime = aStatus != KRequestPending;
	if (inTime)
		{
		timer.Cancel();
		User::WaitForRequest(late);
		}
	else
		{
		if (aRendezvous)
			aProcess.RendezvousCancel(aStatus);
		else
			aProcess.LogonCancel(aStatus);
		User::WaitForRequest(aStatus);
		}
	timer.Close();
	return inTime;
	}

static void Once(const TDesC& aName, const TDesC& aArgs, TBool aRendezvous)
	{
	RProcess p;
	if (Create(p, aName, aArgs) != KErrNone)
		return;
	TRequestStatus st;
	if (aRendezvous)
		p.Rendezvous(st);
	else
		p.Logon(st);
	p.Resume();
	if (!Wait(p, st, aRendezvous))
		RDebug::Print(_L("PH: [start] %S: no answer in %d s, going on"), &aName, KPatience / 1000000);
	else if (st != KErrNone || (p.ExitType() != EExitPending && p.ExitType() != EExitKill))
		RDebug::Print(_L("PH: [start] %S: %d (exit type %d)"), &aName, st.Int(), (TInt)p.ExitType());
	p.Close();
	}

static void StartKept(TKept& aKept)
	{
	aKept.iStarted.UniversalTime();
	aKept.iEnded = KRequestPending;
	if (Create(aKept.iProcess, aKept.iName, aKept.iArgs) != KErrNone)
		{
		TRequestStatus* st = &aKept.iEnded;		// counts as a program that ended at once
		User::RequestComplete(st, KErrNotFound);
		return;
		}
	aKept.iProcess.Logon(aKept.iEnded);
	aKept.iProcess.Resume();
	}

static void Line(const TDesC& aLine)
	{
	TLex lex(aLine);
	const TPtrC how = lex.NextToken();
	const TPtrC name = lex.NextToken();
	lex.SkipSpace();
	TPtrC args = lex.Remainder();
	if (how.Length() == 0 || how[0] == '#')
		return;
	if (name.Length() == 0 || name.Length() > KMaxFileName || args.Length() > 256)
		{
		RDebug::Print(_L("PH: [start] not understood: %S"), &aLine);
		return;
		}
	if (how == _L("ready"))
		Once(name, args, ETrue);
	else if (how == _L("done"))
		Once(name, args, EFalse);
	else if (how == _L("start"))
		{
		RProcess p;
		if (Create(p, name, args) == KErrNone)
			{
			p.Resume();
			p.Close();
			}
		}
	else if (how == _L("keep") && gKeptCount < KKeepMax)
		{
		TKept* k = new TKept;
		if (!k)
			return;
		k->iName = name;
		k->iArgs = args;
		k->iPause = 1;
		gKept[gKeptCount++] = k;
		StartKept(*k);
		}
	else
		RDebug::Print(_L("PH: [start] not understood: %S"), &aLine);
	}

static TInt ReadList(TDes8& aText)
	{
	RFs fs;
	TInt r = fs.Connect();
	if (r != KErrNone)
		return r;
	RFile f;
	r = f.Open(fs, KList, EFileRead | EFileShareReadersOnly);
	if (r == KErrNone)
		{
		r = f.Read(aText);
		f.Close();
		}
	fs.Close();
	return r;
	}

// the programs to be kept: whichever ends is started again, at once when it ran for a while, later and later when it did not
static void Keep()
	{
	FOREVER
		{
		User::WaitForAnyRequest();
		for (TInt i = 0; i < gKeptCount; ++i)
			{
			TKept& k = *gKept[i];
			if (k.iEnded == KRequestPending)
				continue;
			k.iProcess.Close();
			TTime now;
			now.UniversalTime();
			TTimeIntervalSeconds ran = 0;
			now.SecondsFrom(k.iStarted, ran);
			if (ran.Int() >= KShortLife)
				k.iPause = 1;
			RDebug::Print(_L("PH: [start] %S ended (%d), again in %d s"), &k.iName, k.iEnded.Int(), k.iPause);
			User::After(k.iPause * 1000000);
			k.iPause = Min(k.iPause * 2, KPauseMax);
			StartKept(k);
			break;					// one signal, one program
			}
		}
	}

GLDEF_C TInt E32Main()
	{
	HBufC8* text = HBufC8::New(KListMax);
	if (!text)
		return KErrNoMemory;
	TPtr8 t(text->Des());
	const TInt r = ReadList(t);
	if (r != KErrNone)
		RDebug::Print(_L("PH: [start] no list %S: %d"), &KList, r);
	TInt from = 0;
	while (from < t.Length())
		{
		TInt to = from;
		while (to < t.Length() && t[to] != '\n')
			++to;
		TBuf<KMaxFileName + 300> line;
		line.Copy(t.Mid(from, Min(to - from, line.MaxLength())));
		line.TrimRight();
		Line(line);
		from = to + 1;
		}
	delete text;
	if (gKeptCount)
		Keep();
	return KErrNone;
	}
