// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheshellsel.cpp -- OURS: the boot-time UI shell selector.
// SSM's security-check list starts this in the idle slot (r_cmd_idle, deferred wait-for-signal, restart monitored) instead of
// ailaunch.exe. It reads the developer-menu repository (src/phedevmenu/phedevmenu.h): key 10 = the user's choice (a shell id;
// key 1 = 0/1 for an older repository), and starts that shell. The shells are the built-in ones and the installed ones
// (src/phedevmenu/pheshells.h: description files in <drive>:\resource\phe\shells\):
//   S^3: ailaunch.exe (the idle launcher -> the S^3 homescreen), then matrixmenu.exe in the background (the S^3 list's r_cmd_menu)
//   any other: the exes in the shell's start list (fire-and-forget, or "wait"), then its launcher exe
// It signals SSM when the shell's launcher has signalled, then stays alive as long as that launcher, so SSM's restart monitoring
// of the idle slot keeps its meaning (the launcher dies -> we exit with its reason -> SSM restarts us -> the shell comes back).
// Safety (2026-11-08): the Menu key held at boot forces S^3; a shell whose boot did not reach the Normal system state
// (KPSGlobalSystemState) with its launcher still alive, twice in a row (key 11 counts the unconfirmed starts) is given up -- back to S^3, with a note (key 12); a choice that is not there falls back.
#include <e32base.h>
#include <e32debug.h>
#include <f32file.h>
#include <w32std.h>
#include <centralrepository.h>
#include <e32property.h>
#include <apgcli.h>
#include <apacmdln.h>
#include "../phedevmenu/phedevmenu.h"
#include "../phedevmenu/pheshells.h"
#include "../phedevmenu/pheorient.h"
#include "../phedevmenu/pheshellapps.h"
#include "../phedevmenu/pheshelltheme.h"

// An installer upgrading the shell closes its launcher and Home (sislauncher ShutdownL); SSM's restart monitor then runs us
// again at once, the shell restarts and its files are in use: the install fails with KErrInUse (Etesian v0.4.4 -> v0.4.5,
// 2026-11-26). So while SWI runs an install or uninstall (KUidSystemCategory / KSAUidSoftwareInstallKeyValue, the
// operation in the low byte, swispubsubdefs.h), wait for it, at most 5 minutes; a restart then does not count as a failed start.
static void WaitForInstaller()
	{
	const TUid KSystemCategory = {0x101F75B6};
	const TUint KSwiKey = 0x102047B7, KSwiOperationMask = 0xFF;
	RProperty swi;
	if (swi.Attach(KSystemCategory, KSwiKey) != KErrNone)
		return;
	TInt v = 0;
	if (swi.Get(v) == KErrNone && (v & KSwiOperationMask))
		{
		RDebug::Printf("PH: [shellsel] installer busy (%x): waiting", v);
		RTimer timer;
		if (timer.CreateLocal() == KErrNone)
			{
			TRequestStatus ts;
			timer.After(ts, 300 * 1000000);
			while (swi.Get(v) == KErrNone && (v & KSwiOperationMask) && ts == KRequestPending)
				{
				TRequestStatus ps;
				swi.Subscribe(ps);
				if (swi.Get(v) == KErrNone && !(v & KSwiOperationMask))
					{
					swi.Cancel();
					User::WaitForRequest(ps);
					break;
					}
				User::WaitForRequest(ps, ts);
				if (ps == KRequestPending)
					{
					swi.Cancel();
					User::WaitForRequest(ps);
					}
				}
			if (ts == KRequestPending)
				{
				timer.Cancel();
				User::WaitForRequest(ts);
				}
			timer.Close();
			}
		RDebug::Printf("PH: [shellsel] installer done (%x)", v);
		}
	swi.Close();
	}

// A 64-bit image that runs 32-bit programs installs their libraries at the start (phesop64inst). A shell that is such a
// program must not start with the libraries of the image before, so this runs it and waits, at most 3 minutes; the run that
// SSM starts later finds nothing left to do.
static void Wait32BitLibraries()
	{
	RProcess p;
	if (p.Create(_L("z:\\sys\\bin\\phesop64inst.exe"), KNullDesC) != KErrNone)
		return;		// not in this image
	TRequestStatus st, ts;
	p.Logon(st);
	p.Resume();
	RTimer timer;
	if (timer.CreateLocal() == KErrNone)
		{
		timer.After(ts, 180 * 1000000);
		User::WaitForRequest(st, ts);
		if (ts == KRequestPending)
			{
			timer.Cancel();
			User::WaitForRequest(ts);
			}
		else if (st == KRequestPending)
			{
			p.LogonCancel(st);
			User::WaitForRequest(st);
			RDebug::Printf("PH: [shellsel] the 32-bit libraries are not ready yet");
			}
		timer.Close();
		}
	else
		User::WaitForRequest(st);
	p.Close();
	}

_LIT(KAiLaunch, "z:\\sys\\bin\\ailaunch.exe");
_LIT(KMatrixMenu, "z:\\sys\\bin\\matrixmenu.exe");

// the index of the chosen shell in aShells (0 = S^3 when the choice is not there: aFellBack)
static TInt ChooseShellL(CRepository* aRepo, const RPheShells& aShells, TBool& aFellBack)
	{
	HBufC* id = PheSelectedShellIdL(aRepo);
	TInt pick = 0;
	aFellBack = ETrue;
	for (TInt i = 0; i < aShells.Count(); i++)
		if (aShells[i]->Id().CompareF(*id) == 0)
			{
			pick = i;
			aFellBack = EFalse;
			}
	RDebug::Print(_L("PH: [shellsel] %d shells, wanted %S, chosen %S"), aShells.Count(), id, &aShells[pick]->Id());
	delete id;
	return pick;
	}

// Menu key held at boot: a window group capturing the key (up and down events) sees its down event, or the keyboard's
// auto-repeat, within the first moments; any other window server event (focus, group list changes ...) is not the key
static TBool MenuKeyHeld()
	{
	RWsSession ws;
	if (ws.Connect() != KErrNone)
		return EFalse;
	TBool held = EFalse;
	RWindowGroup grp(ws);
	if (grp.Construct(0xE70157B7) == KErrNone)
		{
		grp.EnableReceiptOfFocus(EFalse);
		const TInt kh = grp.CaptureKeyUpAndDowns(EStdKeyApplication0, 0, 0, 5000);
		RTimer timer;
		timer.CreateLocal();
		TRequestStatus ts;
		timer.After(ts, 1500000);
		while (!held)
			{
			TRequestStatus st;
			ws.EventReady(&st);
			User::WaitForRequest(st, ts);
			if (st == KRequestPending)
				{
				ws.EventReadyCancel();
				User::WaitForRequest(st);
				break;			// the time is up
				}
			TWsEvent ev;
			ws.GetEvent(ev);
			if (ev.Type() == EEventKeyDown && ev.Key()->iScanCode == EStdKeyApplication0)
				held = ETrue;
			}
		if (held)
			{
			timer.Cancel();
			User::WaitForRequest(ts);
			}
		timer.Close();
		if (kh >= 0)
			grp.CancelCaptureKeyUpAndDowns(kh);
		}
	grp.Close();
	ws.Close();
	RDebug::Printf("PH: [shellsel] Menu key held at boot: %d", held);
	return held;
	}

// the note after a shell was given up: the standard text notifier, from its own thread (it blocks until dismissed)
static HBufC* NoteText;
static TInt NoteThread(TAny*)
	{
	RNotifier n;
	if (NoteText && n.Connect() == KErrNone)
		{
		TInt button;
		TRequestStatus st;
		n.Notify(*NoteText, _L("Back to Symbian^3."), _L("OK"), KNullDesC, button, st);
		User::WaitForRequest(st);
		n.Close();
		}
	return KErrNone;
	}

static void ShowNoteL(const TDesC& aCaption)
	{
	_LIT(KFmt, "%S did not start twice in a row.");
	delete NoteText;
	NoteText = HBufC::NewL(aCaption.Length() + KFmt().Length());
	NoteText->Des().Format(KFmt, &aCaption);
	RThread t;
	if (t.Create(_L("pheshellnote"), NoteThread, 8192, NULL, NULL) == KErrNone)
		{
		t.SetPriority(EPriorityLess);
		t.Resume();
		t.Close();
		}
	}

// start an exe and wait for its rendezvous (as SSM's deferred wait-for-signal would); the process stays open in aProc
static TInt StartAndRendezvous(const TDesC& aExe, const TDesC& aArgs, RProcess& aProc)
	{
	TInt r = aProc.Create(aExe, aArgs);
	if (r != KErrNone)
		{
		RDebug::Print(_L("PH: [shellsel] cannot create %S: %d"), &aExe, r);
		return r;
		}
	TRequestStatus rv;
	aProc.Rendezvous(rv);
	aProc.Resume();
	User::WaitForRequest(rv);
	RDebug::Print(_L("PH: [shellsel] %S signalled %d"), &aExe, rv.Int());
	return rv.Int();
	}

static void StartFireAndForget(const TDesC& aExe)
	{
	RProcess p;
	const TInt r = p.Create(aExe, KNullDesC);
	if (r == KErrNone)
		{
		p.Resume();
		p.Close();
		}
	RDebug::Print(_L("PH: [shellsel] started %S: %d"), &aExe, r);
	}

// the S^3 list's r_cmd_menu: matrixmenu as a BACKGROUND app (SSM_START_APP_INFO background = 1)
static void StartMatrixMenuInBackground()
	{
	RApaLsSession ls;
	TInt r = ls.Connect();
	if (r == KErrNone)
		{
		CApaCommandLine* cmd = NULL;
		TRAP(r, cmd = CApaCommandLine::NewL());
		if (r == KErrNone)
			{
			TRAP(r, cmd->SetExecutableNameL(KMatrixMenu));
			cmd->SetCommandL(EApaCommandBackground);
			r = ls.StartApp(*cmd);
			delete cmd;
			}
		ls.Close();
		}
	RDebug::Printf("PH: [shellsel] matrixmenu (background): %d", r);
	}

// one line of a start list
static void StartListLine(RFs& aFs, const TDesC& aLine)
	{
	_LIT(KWait, "wait ");
	_LIT(KWaitDir, "waitdir ");
	if (aLine.Length() == 0 || aLine[0] == '#')
		return;
	if (aLine.Left(KWaitDir().Length()).CompareF(KWaitDir) == 0)
		{
		// the DRM Rights Server makes c:\system\temp\ at start-up and never rendezvouses; Qt's QDir::tempPath()
		// lock files need it (the Hb theme server)
		TPtrC rest = aLine.Mid(KWaitDir().Length());
		const TInt sp = rest.Locate(' ');
		TPtrC dir = sp < 0 ? rest : rest.Left(sp);
		TInt ms = 3000;
		if (sp >= 0) { TLex lex(rest.Mid(sp + 1)); lex.Val(ms); }
		TInt waited = 0;
		TEntry e;
		while (aFs.Entry(dir, e) != KErrNone && waited < ms) { User::After(50000); waited += 50; }
		RDebug::Print(_L("PH: [shellsel] waitdir %S: %d ms, %S"), &dir, waited, waited < ms ? &KNullDesC : &dir);
		}
	else if (aLine.Left(KWait().Length()).CompareF(KWait) == 0)
		{
		// master's WaitForSignal: hbthemeserver before the homescreen
		TPtrC exe = aLine.Mid(KWait().Length());
		RProcess p;
		StartAndRendezvous(exe, KNullDesC, p);
		p.Close();
		}
	else
		StartFireAndForget(aLine);
	}

// a start list: one line each -- an exe (fire-and-forget), "wait <exe>" (start, wait for its rendezvous),
// "waitdir <dir> <ms>" (wait until a directory exists), '#' = comment
static void StartListL(const TDesC& aList)
	{
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	RFile f;
	if (f.Open(fs, aList, EFileRead | EFileShareReadersOnly) == KErrNone)
		{
		CleanupClosePushL(f);
		TInt size = 0;
		f.Size(size);
		HBufC8* buf = HBufC8::NewLC(size);
		TPtr8 bp = buf->Des();
		User::LeaveIfError(f.Read(bp));
		TPtrC8 rest(*buf);
		while (rest.Length())
			{
			TInt nl = rest.Locate('\n');
			TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
			rest.Set(nl < 0 ? TPtrC8() : rest.Mid(nl + 1));
			HBufC* name = HBufC::NewLC(line.Length());
			name->Des().Copy(line);
			name->Des().Trim();
			StartListLine(fs, *name);
			CleanupStack::PopAndDestroy(name);
			}
		CleanupStack::PopAndDestroy(2, &f);		// buf, f
		}
	CleanupStack::PopAndDestroy(&fs);
	}

static void SetRepoInt(CRepository* aRepo, TUint32 aKey, TInt aVal)
	{
	if (aRepo)
		aRepo->Set(aKey, aVal);
	}

// the user's fixed screen orientation (Control Panel "Screen orientation", pheorient.h), before the shell's first screen.
// AknCapServer defines the preferred-orientation property; it is up before the idle slot, the retries only cover a slow start
static void ApplyOrientation()
	{
	const TInt wanted = PheStoredOrientation();
	if (wanted == EPheOrientAuto)
		return;
	TInt r = KErrNotReady;
	for (TInt i = 0; i < 20 && r == KErrNotReady; i++)
		{
		r = PheApplyOrientation(wanted);
		if (r == KErrNotReady)
			User::After(250000);
		}
	RDebug::Printf("PH: [shellsel] orientation %d applied: %d", wanted, r);
	}

// The start-up keys a stalled start-up list waits for. SSM's non-critical list begins with two commands that wait, without a
// time-out, for KPSPhonePhase1Ok and KPSIdlePhase1Ok (= 101): when one is never published nothing after them starts and the UI
// looks normal. This process lives as long as the shell, so it can name the missing key: one line, a minute after it started
// (a normal boot has long passed both by then). -1x values are read errors.
static void LogStartupKeys()
	{
	const TUid KPSUidStartup = {0x101F8766};
	const TUid KPSUidAiInformation = {0x101FD657};
	TInt state = -1, idle = -1, phone = -1, activeIdle = -1;
	const TInt e1 = RProperty::Get(KPSUidStartup, 0x41, state);			// KPSGlobalSystemState
	const TInt e2 = RProperty::Get(KPSUidStartup, 0x43, idle);			// KPSIdlePhase1Ok (101 = ready)
	const TInt e3 = RProperty::Get(KPSUidStartup, 0x44, phone);			// KPSPhonePhase1Ok (101 = ready)
	const TInt e4 = RProperty::Get(KPSUidAiInformation, 1, activeIdle);	// KActiveIdleUid
	RDebug::Printf("PH: [shellsel] start-up keys after 60 s: system state %d (%d), idle phase1 %d (%d), phone phase1 %d (%d), active idle uid %x (%d)",
				   state, e1, idle, e2, phone, e3, activeIdle, e4);
	}

// wait for the shell launcher to exit, logging the start-up keys once after 60 s
static void WaitLauncherExit(TRequestStatus& aSt)
	{
	RTimer t;
	if (t.CreateLocal() != KErrNone)
		{
		User::WaitForRequest(aSt);
		return;
		}
	TRequestStatus ts;
	t.After(ts, 60000000);
	User::WaitForRequest(aSt, ts);
	if (aSt == KRequestPending)
		{
		LogStartupKeys();				// the timer fired first
		User::WaitForRequest(aSt);
		}
	else
		{
		t.Cancel();
		User::WaitForRequest(ts);
		}
	t.Close();
	}

// Background services of installed packages: every file "resource/phe/services/*.txt" on any drive lists processes to start at boot, before the shell.
// Plain text, one "start=<exe>" per line, "!:" in a path = the drive the file is on, "#" starts a comment; the exes start fire-and-forget
// (a service that needs another waits for it itself). A package installs one file and removes it again with the package; a missing exe is
// logged and skipped, nothing here can stop the boot.
_LIT(KServicesDir, "\\resource\\phe\\services\\");

static void StartServiceFile(RFs& aFs, TChar aDrive, const TDesC& aPath)
	{
	RFile f;
	if (f.Open(aFs, aPath, EFileRead | EFileShareReadersOnly) != KErrNone)
		return;
	TInt size = 0;
	f.Size(size);
	HBufC8* buf = HBufC8::New(size);
	if (buf)
		{
		TPtr8 bp = buf->Des();
		if (f.Read(bp) == KErrNone)
			{
			TPtrC8 rest(*buf);
			while (rest.Length())
				{
				TInt nl = rest.Locate('\n');
				TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
				rest.Set(nl < 0 ? TPtrC8() : rest.Mid(nl + 1));
				TBuf<KMaxFileName + 6> l;		// "start=" and a whole file name, no more: what follows goes into a TFileName
				l.Copy(line.Left(l.MaxLength()));
				l.Trim();
				_LIT(KStart, "start=");
				if (l.Left(KStart().Length()).CompareF(KStart) != 0)
					continue;
				TFileName exe(l.Mid(KStart().Length()));
				exe.Trim();
				if (exe.Length() > 2 && exe[0] == '!' && exe[1] == ':')
					{
					exe[0] = (TText)aDrive;
					}
				RDebug::Print(_L("PH: [shellsel] service from %S:"), &aPath);
				StartFireAndForget(exe);
				}
			}
		delete buf;
		}
	f.Close();
	}

static void StartServices(RFs& aFs)
	{
	TDriveList drives;
	if (aFs.DriveList(drives) != KErrNone)
		return;
	for (TInt d = 0; d < KMaxDrives; d++)
		{
		if (!drives[d])
			continue;
		TChar letter;
		if (RFs::DriveToChar(d, letter) != KErrNone)
			continue;
		TFileName pattern;
		pattern.Format(_L("%c:%S*.txt"), (TUint)letter, &KServicesDir);
		CDir* dir = NULL;
		if (aFs.GetDir(pattern, KEntryAttNormal, ESortByName, dir) != KErrNone || !dir)
			continue;
		for (TInt i = 0; i < dir->Count(); i++)
			{
			TFileName path;
			path.Format(_L("%c:%S%S"), (TUint)letter, &KServicesDir, &(*dir)[i].iName);
			StartServiceFile(aFs, letter, path);
			}
		delete dir;
		}
	}

static TInt RunShellL()
	{
	ApplyOrientation();
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	StartServices(fs);
	RPheShells shells;
	CleanupClosePushL(shells);
	PheListShellsL(fs, shells);
	CRepository* repo = NULL;
	TRAPD(rerr, repo = CRepository::NewL(KPheDevMenuRepoUid));
	TBool fellBack;
	TInt pick = ChooseShellL(repo, shells, fellBack);
	TBool forced = EFalse;
	if (pick != 0)
		{
		// the safety rules, for a shell other than S^3 (index 0)
		WaitForInstaller();
		Wait32BitLibraries();
		TInt tries = 0;
		if (repo) repo->Get(KPheDevKeyShellTries, tries);
		if (MenuKeyHeld())
			{
			RDebug::Printf("PH: [shellsel] Menu key held: S^3");
			forced = ETrue;
			}
		else if (tries >= KPheShellMaxTries)
			{
			RDebug::Print(_L("PH: [shellsel] %d unconfirmed starts of %S: given up, S^3"), tries, &shells[pick]->Name());
			if (repo)
				{
				PheStoreShellId(repo, KPheShellIdS3);
				repo->Set(KPheDevKeyShellNote, shells[pick]->Name().Left(KPheCenRepTextMax));
				}
			TRAP_IGNORE(PheThemeLeaveShellL());		// the given-up shell's theme goes, the one saved before it comes back
			SetRepoInt(repo, KPheDevKeyShellTries, 0);
			forced = ETrue;
			}
		else
			SetRepoInt(repo, KPheDevKeyShellTries, tries + 1);
		}
	if (forced)
		pick = 0;
	const CPheShell* shell = shells[pick];
	TBool s3 = pick == 0;
	// shell-tagged apps (pheshellapps.h): hide the other shells' apps and the ones this shell replaces, apply its handlers
	TRAP_IGNORE(PheApplyShellAppsL(fs, shell->Id()));
	RDebug::Print(_L("PH: [shellsel] repo %d, starting %S (fallback %d)"), rerr, &shell->Id(), fellBack);
	RProcess launcher;
	TInt r = KErrNone;
	while (!s3)
		{
		if (shell->Start().Length())
			StartListL(shell->Start());
		r = StartAndRendezvous(shell->Launcher(), KNullDesC, launcher);
		if (r == KErrNone)
			break;
		// The shell did not come up. A failed start never reaches SSM's restart monitor (nothing was running), so the
		// "twice in a row" rule is applied here: key 11 was counted before this start; at the limit the shell is given up
		launcher.Close();
		TInt t = 0;
		if (repo) repo->Get(KPheDevKeyShellTries, t);
		RDebug::Print(_L("PH: [shellsel] %S did not come up (%d), unconfirmed starts %d"), &shell->Id(), r, t);
		if (t >= KPheShellMaxTries)
			{
			RDebug::Print(_L("PH: [shellsel] %S given up after %d starts, S^3"), &shell->Name(), t);
			if (repo)
				{
				PheStoreShellId(repo, KPheShellIdS3);
				repo->Set(KPheDevKeyShellNote, shell->Name().Left(KPheCenRepTextMax));
				}
			TRAP_IGNORE(PheThemeLeaveShellL());
			SetRepoInt(repo, KPheDevKeyShellTries, 0);
			shell = shells[0];
			s3 = ETrue;
			TRAP_IGNORE(PheApplyShellAppsL(fs, shell->Id()));
			}
		else
			SetRepoInt(repo, KPheDevKeyShellTries, t + 1);
		}
	if (s3)
		{
		r = StartAndRendezvous(KAiLaunch, KNullDesC, launcher);
		if (r == KErrNone)
			StartMatrixMenuInBackground();
		}
	if (r == KErrNone && !s3 && shell->iIdleUid)
		{
		// What S^3's ailaunch does for its idle application: the Phone application (RCL_3 phoneui) does not mark the phone ready
		// (KPSPhonePhase1Ok) until an idle application has published its UID (KPSUidAiInformation / KActiveIdleUid), SSM's start-up
		// list waits for that key before it switches the RF on, and until the RF swp is set SysAp never sets KUidPhonePwr
		// (CTelephony answers "flight mode" to everything). Orbit's home screen does not know that protocol: its selector
		// announces it, once the launcher has signalled.
		const TUid KPSUidAiInformation = {0x101FD657};
		const TUint KActiveIdleUid = 1;
		TInt pr = RProperty::Set(KPSUidAiInformation, KActiveIdleUid, (TInt)shell->iIdleUid);
		if (pr == KErrNotFound)
			{
			RProperty::Define(KPSUidAiInformation, KActiveIdleUid, RProperty::EInt);
			pr = RProperty::Set(KPSUidAiInformation, KActiveIdleUid, (TInt)shell->iIdleUid);
			}
		RDebug::Print(_L("PH: [shellsel] active idle UID %08x published: %d"), shell->iIdleUid, pr);
		}
	if (r == KErrNone && !s3)
		{
		// the boot guard's "home is up" for this shell (pheshells.h KPheShellSelKeyLauncherPid): readable by all, written by us only
		_LIT_SECURITY_POLICY_PASS(KReadAll);
		_LIT_SECURITY_POLICY_S0(KWriteUs, 0xE70157B6);
		RProperty::Define(KPheShellSelKeyLauncherPid, RProperty::EInt, KReadAll, KWriteUs);
		const TInt pid = (TInt)(TUint)launcher.Id().Id();
		const TInt pr = RProperty::Set(KPheShellSelCategory, KPheShellSelKeyLauncherPid, pid);
		RDebug::Print(_L("PH: [shellsel] launcher pid %d published: %d"), pid, pr);
		}
	RProcess::Rendezvous(r);		// SSM's wait-for-signal: the shell's launcher is up (or its error)
	if (r != KErrNone)
		{
		delete repo;
		CleanupStack::PopAndDestroy(2, &fs);		// shells, fs
		return r;
		}
	if (s3 && repo)
		{
		// a note left by an earlier give-up: shown once S^3 is up
		RBuf n;
		n.CreateL(KPheCenRepTextMax);
		n.CleanupClosePushL();
		if (repo->Get(KPheDevKeyShellNote, n) == KErrNone && n.Length())
			{
			User::After(15000000);
			ShowNoteL(n);
			repo->Set(KPheDevKeyShellNote, KNullDesC);
			}
		CleanupStack::PopAndDestroy(&n);
		}
	// stay as long as the launcher: its exit = ours, so the idle slot's restart monitor still sees a dying shell.
	// A shell other than S^3 is confirmed good by an EVENT: the system reaches a Normal state (SSM's terminal state of a normal boot,
	// KPSGlobalSystemState NormalRfOn / NormalRfOff / NormalBTSap) while the shell's launcher is still alive. Not by a stretch of time:
	// a slow machine (an emulated guest) needs longer for the same boot, and the rule must not depend on how long it takes.
	TRequestStatus st;
	launcher.Logon(st);
	TInt sizeTries = 0;				// a start at the display's native size waits for the same event (phedevmenu.h key 19), with any shell
	if (repo)
		repo->Get(KPheDevKeyResolutionTries, sizeTries);
	if (!s3 || sizeTries)
		{
		const TUid KPSUidStartup = {0x101F8766};
		const TUint32 KPSGlobalSystemState = 0x41;
		const TInt KSwStateNormalRfOn = 109, KSwStateNormalBTSap = 111;		// startupdomainpskeys.h: NormalRfOn, NormalRfOff (110), NormalBTSap
		RProperty state;
		TInt pr = state.Attach(KPSUidStartup, KPSGlobalSystemState);
		TBool confirmed = EFalse;
		while (pr == KErrNone && st == KRequestPending)
			{
			TInt v = 0;
			TRequestStatus ps;
			state.Subscribe(ps);
			if (state.Get(v) == KErrNone && v >= KSwStateNormalRfOn && v <= KSwStateNormalBTSap)
				{
				state.Cancel();
				User::WaitForRequest(ps);
				confirmed = ETrue;
				break;
				}
			User::WaitForRequest(st, ps);
			if (st != KRequestPending)
				{
				state.Cancel();
				User::WaitForRequest(ps);
				break;
				}
			}
		state.Close();
		if (confirmed)
			{
			if (!s3)
				SetRepoInt(repo, KPheDevKeyShellTries, 0);
			if (sizeTries)
				SetRepoInt(repo, KPheDevKeyResolutionTries, 0);
			RDebug::Printf("PH: [shellsel] shell confirmed good (the system reached its Normal state), native size starts %d", sizeTries);
			}
		if (st == KRequestPending)
			User::WaitForRequest(st);
		}
	else
		WaitLauncherExit(st);
	RDebug::Printf("PH: [shellsel] shell launcher exited: type %d reason %d", (TInt)launcher.ExitType(), launcher.ExitReason());
	r = launcher.ExitType() == EExitKill ? KErrNone : launcher.ExitReason();
	launcher.Close();
	delete repo;
	CleanupStack::PopAndDestroy(2, &fs);		// shells, fs
	return r;
	}

TInt E32Main()
	{
	CTrapCleanup* tc = CTrapCleanup::New();
	if (!tc)
		return KErrNoMemory;
	TInt r = KErrNone;
	TRAPD(err, r = RunShellL());
	delete tc;
	return err != KErrNone ? err : r;
	}
