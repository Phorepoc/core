// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_dropbear.c -- what dropbear expects of a POSIX libc that P.I.P.S. lacks, and the real main(): the shell's environment and directory,
// as every pheproc tool (../../pheproc/phe_start.h; dropbear's own files are built with main = phe_tool_main).
// Random numbers need nothing here: dropbear seeds itself from /dev/urandom, the kernel's generator (backend_board/fdesc.cpp).
#undef main
#undef signal
#undef select
#undef getgroups
#undef sigaction		// phe_sshd.h
#undef dup2
#undef pipe
#undef execv
#undef vfork		// phe_scp.h
#undef close
#undef read
#include "../../pheproc/phe_start.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/resource.h>
#include "../../phetermios/termios.h"

// The signals P.I.P.S. does not have: a write to a closed connection returns EPIPE without SIGPIPE, so ignoring that one is already the case;
// SIGWINCH (the window has another size) is remembered here and called from select().
static void (*winch)(int);

void (*phe_signal(int sig, void (*handler)(int)))(int)
{
	void (*old)(int);

	if (sig == SIGWINCH) {
		old = winch ? winch : SIG_DFL;
		winch = handler == SIG_DFL || handler == SIG_IGN ? 0 : handler;
		return old;
	}
	old = signal(sig, handler);
	return old == SIG_ERR ? SIG_DFL : old;
}

// dropbear's one waiting place: with a SIGWINCH handler set (an interactive session) it looks at the window size at least once a second.
int phe_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t)
{
	static struct winsize last;
	struct winsize now;
	struct timeval one = { 1, 0 };

	if (!winch)
		return select(n, r, w, e, t);
	if (ioctl(0, TIOCGWINSZ, &now) == 0) {
		if (last.ws_col && (now.ws_col != last.ws_col || now.ws_row != last.ws_row)) {
			last = now;
			winch(SIGWINCH);
			errno = EINTR;	// as a signal would end the wait
			return -1;
		}
		last = now;
	}
	return select(n, r, w, e, t && t->tv_sec < 1 ? t : &one);
}

int phe_getgroups(int n, gid_t *list)
{
	(void)n;
	(void)list;
	errno = ENOSYS;
	return -1;
}

// No fork: the options that need it are off (localoptions.h); what is left (ssh -f, "go to the background") reports an error.
pid_t fork(void)
{
	errno = ENOSYS;
	return -1;
}

pid_t vfork(void)
{
	errno = ENOSYS;
	return -1;
}

int execv(const char *path, char *const argv[])
{
	(void)path;
	(void)argv;
	errno = ENOSYS;
	return -1;
}

// dropbear switches core dumps off; there are none.
int getrlimit(int which, struct rlimit *l)
{
	(void)which;
	l->rlim_cur = l->rlim_max = 0;
	return 0;
}

int setrlimit(int which, const struct rlimit *l)
{
	(void)which;
	(void)l;
	return 0;
}

// A line from the terminal without echo, also when stdin is something else (scp, "ssh host command < file"). NULL = cancelled (Ctrl-C) or no
// input at all.
char *getpass(const char *prompt)
{
	static char pw[256];
	struct termios old, raw;
	const int own = isatty(0) ? -1 : open("/dev/tty", O_RDWR), in = own < 0 ? 0 : own;
	int tty = tcgetattr(in, &old) == 0, n = 0, cancelled = 0;

	fputs(prompt, stderr);
	fflush(stderr);
	if (tty) {
		raw = old;
		cfmakeraw(&raw);
		tcsetattr(in, TCSANOW, &raw);
	}
	for (;;) {
		unsigned char c;
		int r = read(in, &c, 1);
		if (r <= 0) {
			cancelled = r < 0 || n == 0;
			break;
		}
		if (c == 3) {
			cancelled = 1;
			break;
		}
		if (c == '\r' || c == '\n')
			break;
		if (c == 8 || c == 127) {
			while (n > 0 && ((unsigned char)pw[--n] & 0xc0) == 0x80)	// a whole UTF-8 character
				;
		} else if (c == 21) {	// Ctrl-U: start again
			n = 0;
		} else if (n < (int)sizeof pw - 1)
			pw[n++] = c;
	}
	pw[n] = 0;
	if (tty)
		tcsetattr(in, TCSANOW, &old);
	if (own >= 0)
		close(own);
	fputs("\n", stderr);
	return cancelled ? 0 : pw;
}

#ifdef __SIZEOF_INT128__
// LibTomMath divides 128-bit numbers where the CPU has 64-bit registers; the function behind it is in the compiler's own library,
// which programs here are not linked with.
unsigned __int128 __udivti3(unsigned __int128 n, unsigned __int128 d)
{
	unsigned __int128 q = 0, r = 0;
	int i;

	if ((n >> 64) == 0 && (d >> 64) == 0)
		return (unsigned long long)n / (unsigned long long)d;
	for (i = 127; i >= 0; i--) {
		unsigned top = (unsigned)(r >> 127);
		r = (r << 1) | ((n >> i) & 1);
		q <<= 1;
		if (top || r >= d) {
			r -= d;
			q |= 1;
		}
	}
	return q;
}
#endif
