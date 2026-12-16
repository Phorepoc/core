// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phekill.cpp -- phe_native_kill(): end any process by its kernel id (pheproc.h). Shared by kill.exe and zsh.
// Killing another process needs the PowerMgmt capability (RProcess::Kill); without it the kernel panics the
// caller, so the capability is checked first and EPERM returned.
#include <e32std.h>
#include <errno.h>
#include "pheproc.h"

extern "C" int phe_native_kill(long aPid, int aSig)
	{
	RProcess p;
	if (aPid <= 0 || p.Open(TProcessId((TUint)aPid)) != KErrNone)
		{
		errno = ESRCH;
		return -1;
		}
	const TBool alive = p.ExitType() == EExitPending;
	if (aSig == 0 || !alive)
		{
		p.Close();
		if (alive)
			return 0;
		errno = ESRCH;
		return -1;
		}
	if (!RProcess().HasCapability(ECapabilityPowerMgmt))
		{
		p.Close();
		errno = EPERM;
		return -1;
		}
	p.Kill(aSig);						// the exit reason is the signal number, as a Unix exit status shows it
	p.Close();
	return 0;
	}
