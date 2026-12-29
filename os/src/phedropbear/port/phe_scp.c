// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_scp.c -- what scp needs besides phe_dropbear.c: the start of ssh, the clock of the progress line, and file names with a drive letter.

// "C:/Data/x" is a file here, not a file "/Data/x" of the host "C": dropbear's own colon() is asked for everything else.
#define colon phe_colon_of_host
#include "scpmisc.c"
#undef colon
#undef vfork
#undef close
#undef dup2
#undef execvp
#undef signal
#undef alarm
#undef read
#undef write
#include <ctype.h>
#include <spawn.h>

char *colon(char *cp);
char *colon(char *cp)
{
	if (isalpha((unsigned char)cp[0]) && cp[1] == ':')
		return 0;
	return phe_colon_of_host(cp);
}

// ---- vfork() and exec
int phe_spawn(pid_t *pid, const char *path, char *const argv[], char *const envp[], posix_spawn_file_actions_t *fa, int in, int out);	// phezsh/port/phe_spawn.c
extern char **environ;

jmp_buf phe_fork_jb;
int phe_fork_pending;
pid_t phe_fork_pid;
static int child_std[2];	// the descriptors the child gets as its 0 and 1; 0 = the ones of scp
static int child_closed[8], closed;

int phe_child_close(int fd)
{
	if (!phe_fork_pending)
		return close(fd);
	if (closed < 8)
		child_closed[closed++] = fd;
	return 0;
}

int phe_child_dup2(int from, int to)
{
	if (!phe_fork_pending)
		return dup2(from, to);
	if (to == 0 || to == 1)
		child_std[to] = from;
	return to;
}

int phe_child_execvp(const char *file, char *const argv[])
{
	posix_spawn_file_actions_t fa;
	int r, i;

	phe_fork_pending = 0;		// from here on it is scp itself again
	// ssh must not hold the other ends of its own pipes: it would never see the end of its input
	posix_spawn_file_actions_init(&fa);
	for (i = 0; i < closed; i++)
		if (child_closed[i] != child_std[0] && child_closed[i] != child_std[1])
			posix_spawn_file_actions_addclose(&fa, child_closed[i]);
	r = phe_spawn(&phe_fork_pid, file, argv, environ, &fa, child_std[0], child_std[1]);
	posix_spawn_file_actions_destroy(&fa);
	child_std[0] = child_std[1] = closed = 0;
	if (r) {		// scp says so and ends, as its child would
		errno = r;
		return -1;
	}
	longjmp(phe_fork_jb, 1);
}

// ---- SIGALRM
static void (*on_alarm)(int);
static time_t alarm_at;

void (*phe_scp_signal(int sig, void (*handler)(int)))(int)
{
	void (*old)(int);

	if (sig != SIGALRM)
		return phe_signal(sig, handler);
	old = on_alarm ? on_alarm : SIG_DFL;
	on_alarm = handler == SIG_DFL || handler == SIG_IGN ? 0 : handler;
	return old;
}

unsigned phe_scp_alarm(unsigned seconds)
{
	alarm_at = seconds ? time(0) + seconds : 0;
	return 0;
}

static void look_at_alarm(void)
{
	if (alarm_at && on_alarm && time(0) >= alarm_at) {
		const int e = errno;
		alarm_at = 0;	// the handler writes, too
		on_alarm(SIGALRM);
		errno = e;
	}
}

ssize_t phe_scp_read(int fd, void *p, size_t n)
{
	const ssize_t r = read(fd, p, n);

	look_at_alarm();
	return r;
}

ssize_t phe_scp_write(int fd, const void *p, size_t n)
{
	const ssize_t r = write(fd, p, n);

	look_at_alarm();
	return r;
}
