// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// There is no exec() here: a program that would take another's place runs as its child, and the one that called execve()
// waits for it and ends with its status (phezsh/port/phe_spawn.c). Whoever knows the first one's process id means the
// second one: `sleep 60 & kill $!`. The one that waits says so with a named semaphore, "phexec-<its id>-<the other's id>" (the kernel takes no colon),
// which goes with it, and what sends a signal looks there first.
#ifndef PHE_EXEC_H
#define PHE_EXEC_H

#include <e32std.h>

inline void PheExecMark(TUint aChild)
	{
	TBuf<48> name;
	name.Format(_L("phexec-%u-%u"), (TUint)RProcess().Id(), aChild);
	RSemaphore mark;
	mark.CreateGlobal(name, 0);			// never closed: it lives as long as this process
	}

// the process that runs in the place of aPid: aPid itself when there is no other
inline TUint PheExecTarget(TUint aPid)
	{
	for (TInt depth = 0; depth < 16; ++depth)
		{
		TBuf<48> pattern;
		pattern.Format(_L("phexec-%u-*"), aPid);
		TFindSemaphore find(pattern);
		TFullName name;
		TUint next = 0;
		if (find.Next(name) != KErrNone)
			break;
		TLex number(name.Mid(name.LocateReverse('-') + 1));
		RProcess p;
		if (number.Val(next, EDecimal) != KErrNone || p.Open(TProcessId(next)) != KErrNone)
			break;
		const TBool runs = p.ExitType() == EExitPending;
		p.Close();
		if (!runs)
			break;
		aPid = next;
		}
	return aPid;
	}

// How a process ends by a signal: terminated, with the reason a shell shows for it. waitpid() makes the signal of it.
const TInt KPheSignalReason = 128;

#endif
