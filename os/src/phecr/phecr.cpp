// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phecr.cpp -- OURS: read or write one Central Repository setting from the shell (test loops: a longer display-light
// timeout, a feature switch) without a settings UI.
//   phecr get <repository uid hex> <key hex>
//   phecr set <repository uid hex> <key hex> <integer>
// The result goes to the console and to RDebug ("PH: [phecr] ..."). A write needs the repository's write policy
// (most device settings: WriteDeviceData, which this EXE has).
#include <e32base.h>
#include <e32cons.h>
#include <e32debug.h>
#include <centralrepository.h>

static TInt Run(CConsoleBase& aCon)
	{
	TBuf<160> cmd;
	if (User::CommandLineLength() > cmd.MaxLength())
		return KErrTooBig;
	User::CommandLine(cmd);
	TLex lex(cmd);
	const TPtrC op = lex.NextToken();
	TUint32 uid = 0, key = 0;
	TLex(lex.NextToken()).Val(uid, EHex);
	TLex(lex.NextToken()).Val(key, EHex);
	if ((op != _L("get") && op != _L("set")) || !uid)
		{
		aCon.Printf(_L("usage: phecr get <uid> <key> | phecr set <uid> <key> <int>\n"));
		return KErrArgument;
		}
	CRepository* rep = NULL;
	TRAPD(r, rep = CRepository::NewL(TUid::Uid((TInt)uid)));
	if (r != KErrNone)
		{
		aCon.Printf(_L("repository %08x: %d\n"), uid, r);
		RDebug::Printf("PH: [phecr] repository %08x: %d", uid, r);
		return r;
		}
	if (op == _L("set"))
		{
		TInt v = 0;
		r = TLex(lex.NextToken()).Val(v);
		if (r == KErrNone)
			r = rep->Set(key, v);
		}
	TInt now = 0;
	const TInt g = rep->Get(key, now);
	delete rep;
	aCon.Printf(_L("%S %08x/%x: %d (value %d, read %d)\n"), &op, uid, key, r, now, g);
	RDebug::Printf("PH: [phecr] %08x/%x -> %d (value %d, read %d)", uid, key, r, now, g);
	return r != KErrNone ? r : g;
	}

TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	CConsoleBase* con = NULL;
	TRAPD(r, con = Console::NewL(_L("phecr"), TSize(KConsFullScreen, KConsFullScreen)));
	if (r == KErrNone)
		{
		r = Run(*con);
		delete con;
		}
	delete cleanup;
	return r;
	}
