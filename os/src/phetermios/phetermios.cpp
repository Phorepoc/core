// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phetermios.cpp -- termios for ported programs (./termios.h). A phetty terminal (the stdio server, ../phestdio) has
// two input modes, switched with the libc's setecho(fd, v): 1 = an edited line with echo, 0 = without echo, 2 = raw
// (every key at once as VT100 bytes, no echo). tcsetattr picks the mode from ICANON and ECHO and remembers the rest,
// so tcgetattr returns what was set. OPOST off adds 0x10 to the mode: the stdio server then writes this process's
// output as it is (no LF -> CR LF; raw programs such as telnet send their own CR LF). The window size (TIOCGWINSZ) is the tty's, from phettyd.
#include <e32std.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include "termios.h"
#include "../phetty/phetty.h"
#undef ioctl

extern "C" {

static struct termios g_saved[3];
static int g_have[3];

static int is_tty(int fd)
	{
	struct stat st;
	return fstat(fd, &st) == 0 && S_ISCHR(st.st_mode);
	}

static void defaults(struct termios* t)
	{
	memset(t, 0, sizeof *t);
	t->c_iflag = ICRNL;
	t->c_oflag = OPOST | ONLCR;
	t->c_cflag = CS8 | CREAD;
	t->c_lflag = ISIG | ICANON | ECHO | ECHOE;
	t->c_cc[VERASE] = 0x7F;
	t->c_cc[VINTR] = 3;
	t->c_cc[VEOF] = 4;
	t->c_cc[VMIN] = 1;
	t->c_ispeed = t->c_ospeed = B38400;
	}

int tcgetattr(int fd, struct termios* t)
	{
	if (!is_tty(fd))
		{
		errno = ENOTTY;
		return -1;
		}
	if (fd >= 0 && fd < 3 && g_have[fd])
		*t = g_saved[fd];
	else
		defaults(t);
	return 0;
	}

int tcsetattr(int fd, int act, const struct termios* t)
	{
	(void)act;
	if (!is_tty(fd))
		{
		errno = ENOTTY;
		return -1;
		}
	const int mode = (!(t->c_lflag & ICANON) ? 2 : (t->c_lflag & ECHO) ? 1 : 0) | ((t->c_oflag & OPOST) ? 0 : 0x10);
	// the mode belongs to the session that reads the keys: that of stdin for the standard streams, unless stdin is a pipe or a file; else that of the
	// descriptor itself (/dev/tty: a password asked for while stdin is a pipe must not be echoed)
	setecho(fd > 2 || !is_tty(0) ? fd : 0, (uint8_t)mode);
	if (fd >= 0 && fd < 3)
		{
		g_saved[fd] = *t;
		g_have[fd] = 1;
		}
	for (int i = 0; i < 3; i++)		// one terminal: every std fd reports the same settings
		if (i != fd)
			{
			g_saved[i] = *t;
			g_have[i] = 1;
			}
	return 0;
	}

void cfmakeraw(struct termios* t)
	{
	t->c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
	t->c_oflag &= ~OPOST;
	t->c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
	t->c_cflag &= ~(CSIZE | PARENB);
	t->c_cflag |= CS8;
	t->c_cc[VMIN] = 1;
	t->c_cc[VTIME] = 0;
	}

speed_t cfgetispeed(const struct termios* t) { return t->c_ispeed; }
speed_t cfgetospeed(const struct termios* t) { return t->c_ospeed; }
int cfsetispeed(struct termios* t, speed_t s) { t->c_ispeed = s; return 0; }
int cfsetospeed(struct termios* t, speed_t s) { t->c_ospeed = s; return 0; }
int tcflush(int fd, int which) { (void)which; return is_tty(fd) ? 0 : (errno = ENOTTY, -1); }
int tcdrain(int fd) { fflush(0); return is_tty(fd) ? 0 : (errno = ENOTTY, -1); }

int phe_winsize(int fd, struct winsize* w)
	{
	if (!is_tty(fd))
		{
		errno = ENOTTY;
		return -1;
		}
	int cols = 80, rows = 24;
	RPheTty tty;
	if (tty.ConnectNoStart() == KErrNone)
		{
		const TInt id = tty.TtyOf((TUint)RProcess().Id());
		const TInt size = id > 0 ? tty.ConSize(id) : -1;
		if (size > 0)
			{
			cols = size >> 16;
			rows = size & 0xFFFF;
			}
		tty.Close();
		}
	memset(w, 0, sizeof *w);
	w->ws_col = (unsigned short)cols;
	w->ws_row = (unsigned short)rows;
	return 0;
	}

int phe_ioctl(int fd, unsigned long req, ...)
	{
	va_list ap;
	va_start(ap, req);
	void* arg = va_arg(ap, void*);
	va_end(ap);
	if (req == TIOCGWINSZ)
		return phe_winsize(fd, (struct winsize*)arg);
	return ioctl(fd, req, arg);
	}

}
