/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_spawn.c -- process creation for zsh without fork().
 *
 * phe_spawn: start a program as a new process the way a forked-and-exec'd child would see it:
 *   - its arguments arrive as they were given: the libc joins argv[1..] with spaces into one command line and the
 *     child's startup splits it again by the Win32 rules (space separates, "..." groups, backslashes before a quote
 *     escape), so each argument is quoted for that split here ("zsh -fc 'exit 3'" arrived as -fc, exit, 3);
 *   - its fds 0-2 are what the shell has there: the libc hands over fds 3 and up only (a child's 0-2 are its own
 *     stdio), so a pipe or a file on 0-2 goes over as a copy at 10+ that a dup2 action puts back on 0-2. A console
 *     fd stays the child's own stdio (a dup of it, closed again, would close the shell's stdio);
 *   - in/out (> 0) are given fds that become the child's 0/1 instead;
 *   - an output file has one position for all who write to it. The file server gives every process its own, so the
 *     programs of "exec > f; a; b" or "{ a; b; } > f" wrote over each other: a file written at its end is appended
 *     to from here on, by the shell and by the child (share_end);
 *   - zsh walks $path and asks for "<dir>/<name>"; the loader knows no such folders (every program is found by name
 *     in sys/bin), so a failed "<dir>/<name>" is tried once more as "<name>";
 *   - a script (a text file, with or without "#!") is started by its interpreter (phe_script.c);
 *   - the child joins this process's tty (phestdio routes its stdio there);
 *   - it learns this process's directory: a P.I.P.S. process starts in its own private folder, and $PWD ("/tmp") has
 *     no drive, so PHE_CWD = getcwd() ("C:\tmp") goes into its environment (phesbase's tools start there).
 *
 * execve: EKA2 cannot replace a process image in place, so "exec" = start the program as a new process with the same
 * fds, wait for it and leave with its status. The pid changes; a parent waiting for this process still sees the
 * program's exit status.
 */
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include "phe_script.h"

void phe_exec_mark(int pid);
void phe_tty_adopt(int pid);				/* phe_tty.cpp */
void phe_debug(const char *fmt, int a, int b);		/* phe_debug.cpp */

/* one argument quoted for the Win32 split of the child's startup (libc_init/ucrt0.cpp); malloc'd */
char *phe_quote_arg(const char *a)
{
	size_t n = strlen(a), i, o = 0;
	char *q = malloc(2 * n + 3);
	int plain = n > 0;

	if (!q)
		return 0;
	for (i = 0; i < n && plain; i++)
		if (a[i] == ' ' || a[i] == '\t' || a[i] == '"' || a[i] == '<' || a[i] == '>')
			plain = 0;	/* an unquoted < or > is a redirection to the child's startup (libc ucrt0.cpp) */
	if (plain) {
		memcpy(q, a, n + 1);
		return q;
	}
	q[o++] = '"';
	for (i = 0; i < n; i++) {
		size_t bs = 0;
		while (i < n && a[i] == '\\') {
			bs++;
			i++;
		}
		if (i == n) {			/* backslashes before the closing quote: double them */
			while (bs--) {
				q[o++] = '\\';
				q[o++] = '\\';
			}
			break;
		}
		if (a[i] == '"') {		/* 2N+1 backslashes + quote = N backslashes + a literal quote */
			while (bs--) {
				q[o++] = '\\';
				q[o++] = '\\';
			}
			q[o++] = '\\';
			q[o++] = '"';
		} else {			/* backslashes not before a quote are literal */
			while (bs--)
				q[o++] = '\\';
			q[o++] = a[i];
		}
	}
	q[o++] = '"';
	q[o] = 0;
	return q;
}

static int spawn_quoted(pid_t *pid, const char *path, const posix_spawn_file_actions_t *fa, char *const argv[],
			char *const envp[])
{
	int n = 0, i, r;
	char **qv;

	while (argv[n])
		n++;
	qv = malloc((n + 1) * sizeof *qv);
	if (!qv)
		return ENOMEM;
	qv[0] = argv[0];			/* argv[0] is not on the command line (the child gets its file name) */
	for (i = 1; i < n; i++)
		if (!(qv[i] = phe_quote_arg(argv[i]))) {
			while (--i > 0)
				free(qv[i]);
			free(qv);
			return ENOMEM;
		}
	qv[n] = 0;
	r = posix_spawn(pid, path, fa, 0, qv, envp);
	for (i = 1; i < n; i++)
		free(qv[i]);
	free(qv);
	return r;
}

/* envp + PHE_CWD=<this process's directory> (any older PHE_CWD left out); malloc'd, 0 = use envp as it is */
static char **with_cwd(char *const envp[], char **entry)
{
	char cwd[512], **e;
	int n = 0, i, o = 0;

	*entry = 0;
	if (!getcwd(cwd, sizeof cwd))
		return 0;
	while (envp && envp[n])
		n++;
	if (!(e = malloc((n + 2) * sizeof *e)) || !(*entry = malloc(strlen(cwd) + 9))) {
		free(e);
		return 0;
	}
	strcpy(*entry, "PHE_CWD=");
	strcat(*entry, cwd);
	for (i = 0; i < n; i++)
		if (strncmp(envp[i], "PHE_CWD=", 8))
			e[o++] = envp[i];
	e[o++] = *entry;
	e[o] = 0;
	return e;
}

/* fd (a file open for writing) stands at the end of the file: O_APPEND, which a child inherits. A file that is written in
 * its middle ("1<> f") stays as it is */
static void share_end(int fd)
{
	int fl = fcntl(fd, F_GETFL, 0);
	off_t at, end;

	if (fl < 0 || (fl & O_ACCMODE) == O_RDONLY || (fl & O_APPEND))
		return;
	if ((at = lseek(fd, 0, SEEK_CUR)) < 0 || (end = lseek(fd, 0, SEEK_END)) < 0)
		return;
	if (at == end)
		fcntl(fd, F_SETFL, fl | O_APPEND);
	else
		lseek(fd, at, SEEK_SET);
}

int phe_spawn(pid_t *pid, const char *path, char *const argv[], char *const envp[], posix_spawn_file_actions_t *fa,
	      int in, int out)
{
	posix_spawn_file_actions_t own;
	int tmp[3] = { -1, -1, -1 }, i, r;

	if (!fa) {
		posix_spawn_file_actions_init(&own);
		fa = &own;
	}
	for (i = 0; i < 3; i++) {
		int src = (i == 0 && in > 0) ? in : (i == 1 && out > 0) ? out : -1;
		if (src < 0) {
			struct stat st;
			int fr = fstat(i, &st);
			if (fr == 0 && (S_ISFIFO(st.st_mode) || S_ISREG(st.st_mode))) {
				if (i > 0 && S_ISREG(st.st_mode))
					share_end(i);
				src = tmp[i] = fcntl(i, F_DUPFD, 10);
			}
			/* /dev/null and /dev/zero (backend_board/fdesc.cpp: Linux's numbers in st_rdev; the terminal, also a
			 * character device to P.I.P.S., has none and reaches the child through phettyd). The libc hands a child
			 * files and pipes only, so the child opens the device by name: `tr < /dev/zero` read the terminal. */
			else if (fr == 0 && S_ISCHR(st.st_mode) && (st.st_rdev >> 8) == 1) {
				static const char *const dev[10] = { [3] = "/dev/null", [5] = "/dev/zero",
								     [8] = "/dev/random", [9] = "/dev/urandom" };
				int m = st.st_rdev & 0xff;
				if (m < 10 && dev[m])
					posix_spawn_file_actions_addopen(fa, i, dev[m], i == 0 ? O_RDONLY : O_WRONLY, 0);
			}
		}
		phe_debug("PH: [zsh] spawn: fd %d <- %d", i, src);
		if (src >= 0)
			posix_spawn_file_actions_adddup2(fa, src, i);
	}
	/* the child has them as 0-2 now; a second copy of a pipe's writing end in the process that reads the pipe, and it never ends */
	for (i = 0; i < 3; i++) {
		int src = (i == 0 && in > 0) ? in : (i == 1 && out > 0) ? out : tmp[i];
		if (src >= 10)
			posix_spawn_file_actions_addclose(fa, src);
	}
	{
		char *entry, **e = with_cwd(envp, &entry);
		char *const *env = e ? e : envp;
		char **script = 0;

		/* "./ls" that is a script is not ls: a name with a folder is looked at first */
		phe_script_interp = 0;
		if (!strchr(path, '/') || phe_script(path, argv, &script)) {
			r = spawn_quoted(pid, path, fa, argv, env);
			if (r && strchr(path, '/'))
				r = spawn_quoted(pid, strrchr(path, '/') + 1, fa, argv, env);
			else if (r && phe_script(path, argv, &script) == 0)
				r = 0;
		}
		if (script) {
			r = spawn_quoted(pid, script[0], fa, script, env);
			free(script);
		}
		free(e);
		free(entry);
	}
	for (i = 0; i < 3; i++)
		if (tmp[i] >= 0)
			close(tmp[i]);
	if (fa == &own)
		posix_spawn_file_actions_destroy(&own);
	if (r)
		return r;
	phe_debug("PH: [zsh] spawned pid %d", (int)*pid, 0);
	phe_tty_adopt(*pid);
	return 0;
}

/* The parent of this process. A program that took another's place with execve() is a child of that one here, and the other says in
 * PHE_PPID=<its parent>:<itself> whose child it was. The first call, with the environment, decides; later ones may give 0. */
pid_t phe_parent(char *const envp[])
{
	static pid_t parent;
	int i;

	if (parent)
		return parent;
	parent = (getppid)();
	for (i = 0; envp && envp[i]; i++)
		if (!strncmp(envp[i], "PHE_PPID=", 9)) {
			char *who;
			long p = strtol(envp[i] + 9, &who, 10);
			if (*who == ':' && strtol(who + 1, 0, 10) == (long)parent && p > 0) {
				parent = (pid_t)p;
				break;
			}
		}
	return parent;
}

int execve(const char *path, char *const argv[], char *const envp[])
{
	pid_t pid;
	int st, r, i, n = 0;
	char mine[40], **e;

	for (i = 0; envp && envp[i]; i++)
		;
	if ((e = malloc((i + 2) * sizeof *e))) {
		for (i = 0; envp && envp[i]; i++)
			if (strncmp(envp[i], "PHE_PPID=", 9))
				e[n++] = envp[i];
		sprintf(mine, "PHE_PPID=%ld:%ld", (long)phe_parent(envp), (long)getpid());
		e[n++] = mine;
		e[n] = 0;
	}
	r = phe_spawn(&pid, path, argv, e ? e : envp, 0, 0, 0);
	free(e);
	if (r) {
		errno = r;
		return -1;
	}
	phe_exec_mark(pid);
	while (waitpid(pid, &st, 0) < 0)
		if (errno != EINTR)
			_exit(127);
	if (WIFEXITED(st))
		_exit(WEXITSTATUS(st));
	_exit(128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0));
}
