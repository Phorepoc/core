// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// sistest.cpp -- OURS: calls sistestdll.dll, both installed from one SIS; prints "[sistest] answer 42".
#include <e32std.h>
#include <e32debug.h>

IMPORT_C TInt SisTestAnswer();
IMPORT_C TInt SisTestStart(TFileName& aName);

// A second thread has its own word of the library.
static TInt SecondThread(TAny*)
	{
	TFileName name;
	return SisTestStart(name);
	}

GLDEF_C TInt E32Main()
	{
	RDebug::Printf("[sistest] answer %d", SisTestAnswer());
	TFileName name;
	const TInt first = SisTestStart(name);
	RThread thread;
	TInt second = thread.Create(KNullDesC, SecondThread, 0x4000, NULL, NULL);
	if (second == KErrNone)
		{
		TRequestStatus status;
		thread.Logon(status);
		thread.Resume();
		User::WaitForRequest(status);
		second = thread.ExitType() == EExitKill ? thread.ExitReason() : 100;
		thread.Close();
		}
	TBuf8<KMaxFileName> name8;
	name8.Copy(name);
	RDebug::Printf("PH: [sistest] library start: %d, second thread: %d, %S -- %s", first, second, &name8, first == 0 && second == 0 ? "PASS" : "FAIL");
	return KErrNone;
	}
