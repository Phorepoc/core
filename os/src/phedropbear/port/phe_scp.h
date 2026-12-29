// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_scp.h -- force-included (registry flags) into every file of scp, on top of phe_dropbear.h: scp starts ssh with vfork() and exec, and its
// progress line lives on SIGALRM. Neither exists here; phe_scp.c gives both.
#ifndef PHE_SCP_H
#define PHE_SCP_H
#if !defined(__ASSEMBLER__) && !defined(__cplusplus)
#include "phe_dropbear.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
/* vfork() "returns" 0 first: what the child would do up to its exec (close, dup2) is only noted, the exec starts the program and goes back to
 * vfork(), which then returns its process id. */
extern jmp_buf phe_fork_jb;
extern int phe_fork_pending;
extern pid_t phe_fork_pid;
int phe_child_close(int fd);
int phe_child_dup2(int from, int to);
int phe_child_execvp(const char *file, char *const argv[]);
#define vfork() (phe_fork_pending = 1, setjmp(phe_fork_jb) ? (phe_fork_pending = 0, phe_fork_pid) : 0)
#define close(aFd) phe_child_close(aFd)
#define dup2(aFrom, aTo) phe_child_dup2(aFrom, aTo)
#define execvp(aFile, aArgv) phe_child_execvp(aFile, aArgv)
/* the alarm is looked at with every read and write */
void (*phe_scp_signal(int sig, void (*handler)(int)))(int);
unsigned phe_scp_alarm(unsigned seconds);
ssize_t phe_scp_read(int fd, void *p, size_t n);
ssize_t phe_scp_write(int fd, const void *p, size_t n);
#undef signal
#define signal(aSig, aHandler) phe_scp_signal(aSig, aHandler)
#define alarm(aSeconds) phe_scp_alarm(aSeconds)
#define read phe_scp_read
#define write phe_scp_write
/* missing in P.I.P.S. or its headers */
int phe_fnmatch(const char *pattern, const char *string, int flags);	/* phesbase/port/phe_fnmatch.c */
#define fnmatch phe_fnmatch
#undef timerisset
#define timerisset(aT) ((aT)->tv_sec || (aT)->tv_usec)
typedef int sig_atomic_t;
#undef timercmp
#define timercmp(aA, aB, aOp) ((aA)->tv_sec == (aB)->tv_sec ? (aA)->tv_usec aOp (aB)->tv_usec : (aA)->tv_sec aOp (aB)->tv_sec)
/* no process groups: the progress line is drawn when it goes to a terminal */
#define getpgrp() 1
#define tcgetpgrp(aFd) (isatty(aFd) ? 1 : 0)
#endif
#endif
