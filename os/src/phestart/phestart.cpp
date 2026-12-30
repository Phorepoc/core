// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phestart.cpp -- OURS: start an application through apparc (RApaLsSession::StartApp, the launcher's path) and bring its
// task to the foreground. A process started with a plain RProcess::Create (the text shell) is not an apparc-started
// application: no app-server start-up sequence, no foreground. Prints "PH: [phestart] ..." lines.
#include <e32base.h>
#include <e32debug.h>
#include <apgcli.h>
#include <apacmdln.h>
#include <apgtask.h>
#include <w32std.h>

// the next token, or the text between double quotes
static TPtrC Token(TLex& aLex)
	{
	aLex.SkipSpace();
	if (aLex.Peek() != '"')
		return aLex.NextToken();
	aLex.Inc();
	aLex.Mark();
	while (!aLex.Eos() && aLex.Peek() != '"')
		aLex.Inc();
	TPtrC t = aLex.MarkedToken();
	if (!aLex.Eos())
		aLex.Inc();
	return t;
	}

static TInt Run()
	{
	TBuf<256> cmdline;
	if (User::CommandLineLength() > cmdline.MaxLength())
		return KErrTooBig;
	User::CommandLine(cmdline);
	TLex lex(cmdline);
	// a name or document with spaces comes quoted: phestart "Cut the rope.exe"
	TPtrC what = Token(lex);
	TPtrC doc = Token(lex);
	if (!what.Length())
		{
		RDebug::Printf("PH: [phestart] usage: phestart <uid-hex | exe name> [document]");
		return KErrArgument;
		}
	RApaLsSession ls;
	TInt r = ls.Connect();
	if (r)
		return r;
	TApaAppInfo info;
	TUid uid = KNullUid;
	TUint32 val = 0;
	TLex ulex(what);
	if (ulex.Val(val, EHex) == KErrNone && ulex.Eos())
		uid = TUid::Uid(val);
	if (uid == KNullUid)
		{
		// by executable name: walk the application list
		ls.GetAllApps();
		while (ls.GetNextApp(info) == KErrNone)
			{
			TParse p;
			p.Set(info.iFullName, NULL, NULL);
			if (p.Name().CompareF(what) == 0 || p.NameAndExt().CompareF(what) == 0)
				{
				uid = info.iUid;
				break;
				}
			}
		}
	r = uid == KNullUid ? KErrNotFound : ls.GetAppInfo(info, uid);
	RDebug::Printf("PH: [phestart] app %x: %d", uid.iUid, r);
	// already running with a document (URL) to open: apparc does not start a second instance and the running one never
	// sees our command line -- hand the document over as the apparc "open file" message (CEikAppUi::OpenFileL)
	TBool delivered = EFalse;
	if (r == KErrNone)
		{
		RWsSession ws0;
		if (ws0.Connect() == KErrNone)
			{
			TApaTaskList tl(ws0);
			TApaTask task = tl.FindApp(uid);
			// already running, no document: what the launcher does -- its task to the foreground, no second instance
			// (a second Let's Golf 2 process made the running one panic, KERN-EXEC 0, 2026-10-29)
			if (task.Exists() && !doc.Length())
				{
				task.BringToForeground();
				RDebug::Printf("PH: [phestart] running: brought to the foreground");
				ws0.Close();
				ls.Close();
				return KErrNone;
				}
			if (task.Exists())
				{
				TPtrC8 bytes(reinterpret_cast<const TUint8*>(doc.Ptr()), doc.Length() * sizeof(TText));
				TInt sr = task.SendMessage(TUid::Uid(KUidApaMessageSwitchOpenFileValue), bytes);
				RDebug::Printf("PH: [phestart] running: sent the document as an open-file message: %d", sr);
				delivered = (sr == KErrNone);
				}
			ws0.Close();
			}
		}
	if (r == KErrNone && !delivered)
		{
		CApaCommandLine* cmd = NULL;
		TRAP(r, cmd = CApaCommandLine::NewL());
		if (r == KErrNone)
			{
			TRAP(r, cmd->SetExecutableNameL(info.iFullName));
			if (r == KErrNone)
				{
				if (doc.Length())
					{
					TRAP(r, cmd->SetDocumentNameL(doc));
					cmd->SetCommandL(EApaCommandOpen);
					}
				else
					cmd->SetCommandL(EApaCommandRun);
				}
			if (r == KErrNone)
				r = ls.StartApp(*cmd);
			delete cmd;
			}
		RDebug::Printf("PH: [phestart] StartApp: %d", r);
		}
	ls.Close();
	if (r != KErrNone)
		return r;
	// once its window group exists, give it 2 s to take the focus itself (as when the menu starts it), then bring it to
	// the foreground. An early BringToForeground is a focus change the app sees while it is still starting: Fragger's
	// foreground handler then resumed a mixer thread that had not started yet (null read)
	RWsSession ws;
	if (ws.Connect() == KErrNone)
		{
		for (TInt i = 0; i < 40; ++i)
			{
			TApaTaskList tl(ws);
			TApaTask task = tl.FindApp(uid);
			if (task.Exists())
				{
				TInt w = 0;
				for (; w < 8 && ws.GetFocusWindowGroup() != task.WgId(); ++w)
					User::After(250000);
				if (ws.GetFocusWindowGroup() == task.WgId())
					RDebug::Printf("PH: [phestart] in the foreground (try %d, after %d ms)", i, w * 250);
				else
					{
					task.BringToForeground();
					RDebug::Printf("PH: [phestart] foreground requested (try %d)", i);
					}
				break;
				}
			User::After(250000);
			}
		ws.Close();
		}
	return KErrNone;
	}

TInt E32Main()
	{
	CTrapCleanup* tc = CTrapCleanup::New();
	TInt r = Run();
	delete tc;
	return r;
	}
