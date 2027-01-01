// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_sshd.h -- force-included (registry flags) into every file of sshd, on top of phe_dropbear.h. What the server expects of its system and
// does not find here: vfork() and exec, pseudo terminals, a user database, SIGCHLD, the system log. phe_sshd.c and phe_sshpty.cpp give them.
#ifndef PHE_SSHD_H
#define PHE_SSHD_H
#if !defined(__ASSEMBLER__) && !defined(__cplusplus)
#include "phe_dropbear.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>

/* vfork() "returns" 0 first: what the child would do up to its exec is only noted; the exec starts the program and goes back to vfork(), which
 * then returns its process id, or -1. Every pipe is closed in a child unless it is one of its 0-2, so the child's own close() calls mean nothing. */
extern jmp_buf phe_fork_jb;
extern int phe_fork_pending;
extern pid_t phe_fork_pid;
int phe_child_close(int fd);
int phe_child_dup2(int from, int to);
int phe_child_execv(const char *file, char *const argv[]);
int phe_cloexec_pipe(int fd[2]);
#define vfork() (phe_fork_pending = 1, setjmp(phe_fork_jb) ? phe_fork_pid : 0)
#define close(aFd) phe_child_close(aFd)
#define dup2(aFrom, aTo) phe_child_dup2(aFrom, aTo)
#define execv(aFile, aArgv) phe_child_execv(aFile, aArgv)
#define pipe(aFd) phe_cloexec_pipe(aFd)

/* SIGCHLD: the handler is called by the thread that waits for the child */
void (*phe_sshd_signal(int sig, void (*handler)(int)))(int);
int phe_sshd_sigaction(int sig, const struct sigaction *act, struct sigaction *old);
#undef signal
#define signal(aSig, aHandler) phe_sshd_signal(aSig, aHandler)
#define sigaction(aSig, aAct, aOld) phe_sshd_sigaction(aSig, aAct, aOld)

/* one user: whoever has the key. Keys and host keys lie in the server's private folder, which no other program can write */
struct passwd *phe_getpwnam(const char *name);
char *phe_getusershell(void);
int phe_private_stat(const char *name, struct stat *st);
#define stat(aName, aStat) phe_private_stat(aName, aStat)
#define getpwnam(aName) phe_getpwnam(aName)
#define HAVE_GETUSERSHELL 1
#define setusershell() ((void)0)
#define endusershell() ((void)0)
#define getusershell() phe_getusershell()
/* no hard links: dropbear then writes the host key file directly */
int phe_link(const char *from, const char *to);
#define link(aFrom, aTo) phe_link(aFrom, aTo)
#define setsid() 0

/* the log of the server = the debug log */
void phe_sshd_log(int priority, const char *fmt, const char *text);
#define openlog(aIdent, aOption, aFacility) ((void)0)
#define syslog(aPriority, aFmt, aText) phe_sshd_log(aPriority, aFmt, aText)
#define closelog() ((void)0)

/* phe_sshpty.cpp: a terminal of phettyd in the place of a pseudo terminal. Its "master" is a pipe to write to, a second one is read */
#define PHE_PTY_SLAVE(aIndex) (-2 - (aIndex))
void phe_pty_ends(int master, int *readfd, int *writefd, int *maxfd);
void phe_pty_child(int index, int pid);
void phe_watch_child(int pid, void (*handler)(int));
#endif
#endif
