// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phessmreset.cpp -- reboot's orderly restart: asks the starter (System State Manager) to reset. A separate exe so that
// reboot.exe imports nothing of SSM: the golden image has no SSM (reboot there = the kernel's warm reset).
// Exit 0 = the shutdown started (it ends this process); else the error.
#include <e32std.h>
#include <starterclient.h>

TInt E32Main()
	{
	RStarterSession starter;
	const TInt r = starter.Connect();
	if (r != KErrNone)
		return r;
	starter.Reset(RStarterSession::ELanguageSwitchReset);
	starter.Close();
	User::After(30000000);					// the shutdown ends this process
	return KErrTimedOut;
	}
