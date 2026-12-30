/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_sbase.h -- force-included (-include) into every sbase file: what sbase expects of a POSIX 2008 libc that the
 * P.I.P.S. libc lacks, so sbase/ stays unmodified upstream source.
 *   - the *at() calls: directory fds are pseudo fds that remember a path (openat O_DIRECTORY, fdopendir, dirfd,
 *     close); a call relative to one joins that path and the name;
 *   - getline/getdelim, fnmatch, utimensat/futimens, basename/dirname, fmemopen (read only, through a pipe),
 *     isblank, tsearch;
 *   - strftime in the POSIX locale (phe_strftime.c);
 *   - localtime/mktime: UTC when there is no time zone server (P.I.P.S. would panic; phe_tz.cpp);
 *   - st_ino: P.I.P.S. reports 0 for every file (rm took every directory for "/", du counted one file): stat/lstat
 *     give a missing one a hash of the normalised full path;
 *   - main(): the parent's environment (P.I.P.S. gives it to main's envp only, not to environ) and directory
 *     (PHE_CWD from zsh, else $PWD; a P.I.P.S. process starts in its private folder): each tool's main is renamed;
 *   - fork()+execvp() (xargs, find -exec, env): EKA2 has no fork. fork() is a setjmp; the execvp() of the "child"
 *     starts the program with posix_spawn (zsh's phe_spawn: same fds, the same tty) and longjmps back, so fork()
 *     returns the new pid in the parent. execvp() without a pending fork (env) = spawn, wait, exit with its status.
 */
#ifndef PHE_SBASE_H
#define PHE_SBASE_H

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <time.h>
#include <unistd.h>
#include <limits.h>
#include <ctype.h>
#include <signal.h>
struct tms;				/* not <sys/times.h>: it would declare times() in every file (touch.c has an array of that name) */

#ifndef PATH_MAX
#define PATH_MAX		256		/* KMaxFileName: the longest full name a Symbian file can have */
#endif
#ifndef NAME_MAX
#define NAME_MAX		256
#endif
/* the P.I.P.S. struct stat carries the BSD names of the POSIX 2008 timespec fields */
#ifndef st_atim
#define st_atim			st_atimespec
#define st_mtim			st_mtimespec
#define st_ctim			st_ctimespec
#endif
#ifndef AT_FDCWD
#define AT_FDCWD		-100
#endif
#ifndef AT_SYMLINK_NOFOLLOW
#define AT_SYMLINK_NOFOLLOW	0x100
#endif
#ifndef AT_REMOVEDIR
#define AT_REMOVEDIR		0x200
#endif
#ifndef AT_SYMLINK_FOLLOW
#define AT_SYMLINK_FOLLOW	0x400
#endif
#ifndef AT_EACCESS
#define AT_EACCESS		0x800
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY		0x40000000
#endif
#ifndef O_CLOEXEC
#define O_CLOEXEC		0
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW		0
#endif
#ifndef UTIME_NOW
#define UTIME_NOW		((1l << 30) - 1l)
#define UTIME_OMIT		((1l << 30) - 2l)
#endif
#undef BUFSIZ
#define BUFSIZ			16384		/* the piece cp, cat and tee read and write at once; 1024 in P.I.P.S.: 200 KB/s to a memory card */
#ifndef FNM_NOMATCH
#define FNM_NOMATCH		1
#define FNM_NOESCAPE		0x01
#define FNM_PATHNAME		0x02
#define FNM_PERIOD		0x04
#endif

#ifdef __cplusplus
extern "C" {
#endif
int phe_openat(int, const char *, int, ...);
int phe_fstatat(int, const char *, struct stat *, int);
int phe_faccessat(int, const char *, int, int);
int phe_unlinkat(int, const char *, int);
int phe_fchownat(int, const char *, uid_t, gid_t, int);
int phe_fchmodat(int, const char *, mode_t, int);
int phe_mkdirat(int, const char *, mode_t);
int phe_renameat(int, const char *, int, const char *);
int phe_symlinkat(const char *, int, const char *);
int phe_linkat(int, const char *, int, const char *, int);
ssize_t phe_readlinkat(int, const char *, char *, size_t);
int phe_utimensat(int, const char *, const struct timespec[2], int);
int phe_futimens(int, const struct timespec[2]);
DIR *phe_fdopendir(int);
int phe_dirfd(DIR *);
int phe_closedir(DIR *);
int phe_close(int);
ssize_t phe_getdelim(char **, size_t *, int, FILE *);
ssize_t phe_getline(char **, size_t *, FILE *);
int phe_fnmatch(const char *, const char *, int);
int phe_execvp(const char *, char *const[]);
char *phe_basename(char *);
int phe_unsetenv(const char *);
FILE *phe_fmemopen(void *, size_t, const char *);
struct tm *phe_localtime(const time_t *);
size_t phe_strftime(char *, size_t, const char *, const struct tm *);
time_t phe_mktime(struct tm *);
int phe_tz_available(void);
int phe_stat(const char *, struct stat *);
int phe_lstat(const char *, struct stat *);
void *phe_tsearch(const void *, void **, int (*)(const void *, const void *));
char *phe_dirname(char *);
int phe_mknod(const char *, mode_t, dev_t);
char *phe_getcwd(char *, size_t);
int phe_execlp(const char *, const char *, ...);
char *phe_mkdtemp(char *);
int phe_mkstemp(char *);
char *phe_ttyname(int);
char *phe_getlogin(void);
void phe_sync(void);
clock_t phe_times(struct tms *);

extern jmp_buf phe_fork_jb;
extern int phe_fork_pending;
extern pid_t phe_fork_pid;
#ifdef __cplusplus
}
#endif

#define main		phe_tool_main
#define localtime	phe_localtime		/* the libc panics without a time zone server: UTC then */
#define mktime		phe_mktime
#define strftime	phe_strftime		/* the POSIX locale (phe_strftime.c): P.I.P.S. printed garbage */
/* stat: st_ino 0 in P.I.P.S. (a hash of the full path instead), devices. Not a macro: an object-like one would rename
 * struct stat too, and a function-like one missed ls's (follow ? stat : lstat)(path, &st), which ls -L takes. An asm
 * label binds every call of stat to phe_stat; phe_sbase.c reaches the libc's through phe_libc_stat. */
int stat(const char *, struct stat *) __asm__("phe_stat");
int phe_libc_stat(const char *, struct stat *) __asm__("stat");
#define lstat		phe_lstat		/* object-like: ls calls (follow ? stat : lstat)(path, &st) */
#define openat		phe_openat
#define fstatat		phe_fstatat
#define faccessat	phe_faccessat
#define unlinkat	phe_unlinkat
#define fchownat	phe_fchownat
#define fchmodat	phe_fchmodat
#define mkdirat		phe_mkdirat
#define renameat	phe_renameat
#define symlinkat	phe_symlinkat
#define linkat		phe_linkat
#define readlinkat	phe_readlinkat
#define utimensat	phe_utimensat
#define futimens	phe_futimens
#define fdopendir	phe_fdopendir
#undef dirfd
#define dirfd(d)	phe_dirfd(d)
#define closedir	phe_closedir
#define close		phe_close
#define getdelim	phe_getdelim
#define getline		phe_getline
#define fnmatch		phe_fnmatch
#define regcomp		phe_regcomp		/* knows \| \+ \? \w \< \> as on Linux (phe_regcomp.c) */
#define execvp		phe_execvp
#define fmemopen	phe_fmemopen		/* a stub in P.I.P.S. (grep, sed read their patterns with it) */
#undef isblank
#define isblank(c)	((c) == ' ' || (c) == '\t')	/* a stub in P.I.P.S. */
#define tsearch		phe_tsearch		/* a stub in P.I.P.S. (du: hard links once) */
#define unsetenv	phe_unsetenv		/* void in P.I.P.S.: POSIX returns int */
#define basename	phe_basename
#define dirname		phe_dirname
#define getcwd		phe_getcwd		/* the Unix tree: /tmp, /mnt/e/... (../phezsh/port/phe_paths.c) */
#define mknod		phe_mknod		/* no device nodes on Symbian: EPERM (cp -R of a fifo/device) */
/* missing in P.I.P.S. (tar, mktemp, tty, logname, sync, time, ed) */
#define execlp		phe_execlp		/* through phe_execvp */
#define mkdtemp		phe_mkdtemp
#define mkstemp		phe_mkstemp		/* P.I.P.S. fills only six of mktemp's ten X */
#define ttyname		phe_ttyname		/* /dev/tty for a terminal */
#define getlogin	phe_getlogin		/* $LOGNAME, else "user" */
#define sync		phe_sync		/* P.I.P.S. writes files through at close: nothing pending */
#define times(b)	phe_times(b)		/* calls only: elapsed ticks, no CPU accounting (user = sys = 0); touch.c has an array named times */
#ifndef SIG_ATOMIC_MAX
typedef int sig_atomic_t;
#endif
/* the "child" of fork() runs on in the parent until its execvp(), which returns there as the parent */
#define fork()		(phe_fork_pending = 1, setjmp(phe_fork_jb) ? (phe_fork_pending = 0, phe_fork_pid) : 0)

#endif
