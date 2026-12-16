// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheproc.h -- process ids for the shell tools (ps.exe, kill.exe) and zsh's kill builtin. A pid is the kernel's
// process id (RProcess::Id(), what P.I.P.S. getpid() returns), so `kill $$`, `ps` and zsh's job table agree.
#ifndef PHEPROC_H
#define PHEPROC_H

#ifdef __cplusplus
extern "C" {
#endif

/* Ends the native process aPid with reason aSig (signal 0 = only check that it exists). 0, or -1 with errno set
 * (ESRCH: no such process, EPERM: not allowed). */
int phe_native_kill(long aPid, int aSig);

#ifdef __cplusplus
}
#endif

#endif
