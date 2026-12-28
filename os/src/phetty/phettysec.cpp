// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phettysec.cpp -- what a program without rights can ask the console server (phettysec.mmp gives it none). Started from a terminal, it may
// write to that terminal and nothing else; started from anywhere else, not even that. The answers go to the debug output and, if it may
// write there, to the terminal.
#include <e32std.h>
#include <e32debug.h>
#include "phetty.h"

static RPheTty gTty;
static TInt gOwn;
static TInt gBad;

static void Check(const char* aWhat, TInt aGot, TBool aAllowed)
	{
	const TBool ok = aAllowed ? aGot >= 0 : aGot == KErrPermissionDenied;
	if (!ok)
		++gBad;
	TBuf8<100> line;
	line.Format(_L8("%s: %d, %s\r\n"), aWhat, aGot, ok ? "ok" : "WRONG");
	RDebug::Printf("PH: [ttysec] %s: %d, %s", aWhat, aGot, ok ? "ok" : "WRONG");
	if (gOwn > 0)
		gTty.ConWrite(gOwn, line);
	}

TInt E32Main()
	{
	RProcess::Rendezvous(KErrNone);		// posix_spawn (zsh) waits for this before the program gets its terminal
	const TInt r = gTty.ConnectNoStart();
	if (r != KErrNone)
		{
		RDebug::Printf("PH: [ttysec] no console server: %d", r);
		return r;
		}
	const TUint me = (TUint)RProcess().Id();
	// (the shell names its child to the server before the child runs, zsh just after)
	for (TInt i = 0; (gOwn = gTty.TtyOf(me)) < 0 && i < 25; ++i)
		User::After(20000);
	const TInt own = gOwn > 0 ? gOwn : 1;
	RDebug::Printf("PH: [ttysec] terminal of this program: %d", gOwn);

	Check("write to its own terminal", gTty.ConWrite(own, _L8("hello from phettysec\r\n")), gOwn > 0);
	Check("ask for the size", gTty.ConSize(own), ETrue);
	Check("type a key", gTty.Key(own, 'x', 0), EFalse);
	Check("type bytes", gTty.Bytes(own, _L8("x")), EFalse);
	Check("a new terminal", gTty.New(), EFalse);
	TUint8 ids[KPheTtyMax];
	Check("list the terminals", gTty.List(ids, KPheTtyMax), EFalse);
	TPheTtyInfo info;
	Check("a terminal's data", gTty.Info(own, info), EFalse);
	TBuf8<64> text;
	TRequestStatus status;
	gTty.Read(own, text, 0, EFalse, status);
	User::WaitForRequest(status);
	Check("read what a terminal shows", status.Int(), EFalse);
	Check("end a program", gTty.Interrupt(me), EFalse);
	Check("write to a terminal that is not its own", gTty.ConWrite(own == KPheTtyMax ? 1 : own + 1, _L8("x")), EFalse);
	Check("end a terminal", gTty.Kill(own), EFalse);

	TBuf8<40> end;
	end.Format(_L8("%d wrong\r\n"), gBad);
	RDebug::Printf("PH: [ttysec] %d wrong", gBad);
	if (gOwn > 0)
		gTty.ConWrite(gOwn, end);
	gTty.Close();
	return gBad;
	}
