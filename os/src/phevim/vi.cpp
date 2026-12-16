// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// vi.cpp -- vi: runs vim (vim.exe) with the same arguments, environment and directory, on this terminal (the child
// is adopted by our tty, as zsh does: ../phezsh/port/phe_tty.cpp), and returns its exit status. The wait is the
// kernel's process logon: the P.I.P.S. waitpid() kept a helper thread busy here while vim ran.
#include <e32std.h>
#include <spawn.h>
#include <stdio.h>
#include <unistd.h>
#include "../pheproc/phe_start.h"

extern "C" void phe_tty_adopt(int aPid);

int main(int aArgc, char** aArgv)
	{
	(void)aArgc;
	pid_t pid;
	aArgv[0] = (char*)"vim";
	if (posix_spawn(&pid, "vim.exe", 0, 0, aArgv, *__environ()) != 0)
		{
		perror("vi: vim");
		return 127;
		}
	phe_tty_adopt(pid);
	RProcess p;
	if (p.Open(TProcessId((TUint)pid)) != KErrNone)
		return 1;
	TRequestStatus s;
	p.Logon(s);
	if (p.ExitType() != EExitPending)
		p.LogonCancel(s);
	User::WaitForRequest(s);
	const TInt reason = p.ExitType() == EExitKill ? p.ExitReason() : 1;
	p.Close();
	return reason;
	}
