/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * keytest.c -- keytest: the terminal in raw mode; prints the bytes of each key (hex + printable) until q. Checks the
 * raw input path (../phestdio) that editors use, select() on it (a line every 3 s without a key) and the window size.
 */
#include <stdio.h>
#include <unistd.h>
#include <sys/select.h>
#include "termios.h"

int main(void)
{
	struct termios old, raw;
	struct winsize w;
	unsigned char b[16];
	int n;

	if (tcgetattr(0, &old) < 0) {
		perror("keytest: tcgetattr");
		return 1;
	}
	if (ioctl(0, TIOCGWINSZ, &w) == 0)
		printf("window %dx%d; keys in raw mode, q quits\n", w.ws_col, w.ws_row);
	fflush(stdout);
	raw = old;
	cfmakeraw(&raw);
	tcsetattr(0, TCSAFLUSH, &raw);
	for (;;) {
		fd_set rd;
		struct timeval tv = { 3, 0 };
		FD_ZERO(&rd);
		FD_SET(0, &rd);
		if (select(1, &rd, 0, 0, &tv) == 0) {
			printf("(no key in 3 s)\r\n");
			fflush(stdout);
			continue;
		}
		if ((n = read(0, b, sizeof b)) <= 0)
			break;
		for (int i = 0; i < n; i++)
			printf("%02x%c ", b[i], b[i] >= 32 && b[i] < 127 ? b[i] : '.');
		printf("\r\n");
		fflush(stdout);
		if (b[0] == 'q')
			break;
	}
	tcsetattr(0, TCSAFLUSH, &old);
	return 0;
}
