// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phekill.cpp -- phe_native_kill(): end any process by its kernel id (pheproc.h). Used by kill.exe.
// Killing another process needs the PowerMgmt capability (RProcess::Kill); without it the kernel panics the
// caller, so the capability is checked first and EPERM returned.
#include <e32std.h>
#include <errno.h>
#include <signal.h>
#include "../../toolchain/shims/backend_board/inc/phe_exec.h"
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
	p.Close();
	// a program of the C library is asked: it may have a handler, or ignore the signal. Everything else is ended
	const TUint target = PheExecTarget((TUint)aPid);
	if (aSig != SIGKILL && kill((pid_t)target, aSig) == 0)
		return 0;
	if (p.Open(TProcessId(target)) != KErrNone)
		{
		errno = ESRCH;
		return -1;
		}
	p.Terminate(KPheSignalReason + aSig);
	p.Close();
	return 0;
	}
