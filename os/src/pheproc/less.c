/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * less.c -- less [-N] [file...]: a pager that scrolls both ways. Keys (raw terminal, ../phetermios):
 *   space f PgDn = next page   b PgUp = previous page   j Down Enter = a line down   k Up = a line up
 *   g Home = top   G End = bottom   /text = search forward   n = next match   :n :p = next / previous file   q = quit
 * Input from a pipe: the keys are read as lines from /dev/tty (type the key, then Enter). Not a terminal on stdout =
 * plain cat.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../phetermios/termios.h"
#include "phe_start.h"

static char **line;
static int nlines, rows = 24, cols = 80, top, number;
static int keyfd = 0, rawok;
static FILE *keyline;
static char pat[128];
static const char *name;

static void load(FILE *f)
{
	char buf[4096];
	int cap = 0;

	nlines = 0;
	while (fgets(buf, sizeof buf, f)) {
		size_t n = strlen(buf);
		if (n && buf[n - 1] == '\n')
			buf[--n] = 0;
		if (n && buf[n - 1] == '\r')
			buf[--n] = 0;
		if (nlines == cap) {
			cap = cap ? cap * 2 : 1024;
			line = realloc(line, sizeof *line * cap);
		}
		line[nlines++] = strdup(buf);
	}
}

static void unload(void)
{
	for (int i = 0; i < nlines; i++)
		free(line[i]);
	nlines = 0;
}

static void draw(const char *msg)
{
	int page = rows - 1;
	fputs("\033[H\033[2J", stdout);
	for (int i = top; i < top + page && i < nlines; i++) {
		if (number)
			printf("%6d ", i + 1);
		printf("%.*s\r\n", cols - (number ? 7 : 0), line[i]);
	}
	for (int i = nlines - top; i < page; i++)
		fputs("~\r\n", stdout);
	if (msg)
		printf("\033[7m%s\033[0m", msg);
	else if (top + page >= nlines)
		printf("\033[7m%s (END)\033[0m", name);
	else
		printf("\033[7m%s %d%%\033[0m", name, nlines ? (top + page) * 100 / nlines : 100);
	fflush(stdout);
}

/* one key: a byte, or a code for an escape sequence (>= 256) */
enum { KUp = 256, KDown, KPgUp, KPgDn, KHome, KEnd };

static int key(void)
{
	unsigned char c;
	if (!rawok) {
		char b[32];
		if (!keyline || !fgets(b, sizeof b, keyline))
			return 'q';
		return b[0] == '\n' ? '\r' : (unsigned char)b[0];
	}
	if (read(keyfd, &c, 1) != 1)
		return 'q';
	if (c != 0x1b)
		return c;
	{
		unsigned char s[4] = {0};
		if (read(keyfd, s, 1) != 1 || s[0] != '[')
			return 0x1b;
		if (read(keyfd, s + 1, 1) != 1)
			return 0x1b;
		switch (s[1]) {
		case 'A': return KUp;
		case 'B': return KDown;
		case 'H': return KHome;
		case 'F': return KEnd;
		case '5': read(keyfd, s + 2, 1); return KPgUp;
		case '6': read(keyfd, s + 2, 1); return KPgDn;
		}
		if (s[1] >= '0' && s[1] <= '9')
			read(keyfd, s + 2, 1);
		return 0;
	}
}

/* a line of text after a prompt (search, :n) */
static void prompt(const char *p, char *out, int max)
{
	int n = 0, c;
	printf("\r\033[K%s", p);
	fflush(stdout);
	if (!rawok) {
		if (keyline && fgets(out, max, keyline))
			out[strcspn(out, "\n")] = 0;
		else
			*out = 0;
		return;
	}
	while ((c = key()) != '\r' && c != '\n' && c != 0x1b) {
		if ((c == 0x7f || c == 8) && n) {
			n--;
			fputs("\b \b", stdout);
		} else if (c >= 32 && c < 127 && n < max - 1) {
			out[n++] = (char)c;
			putchar(c);
		}
		fflush(stdout);
	}
	out[n] = 0;
}

static int search(int from)
{
	for (int i = from; i < nlines; i++)
		if (strstr(line[i], pat))
			return i;
	return -1;
}

/* 1 = next file, -1 = previous, 0 = quit */
static int view(void)
{
	const char *msg = 0;
	int page = rows - 1, last = nlines > page ? nlines - page : 0;

	for (;;) {
		if (top > last)
			top = last;
		if (top < 0)
			top = 0;
		draw(msg);
		msg = 0;
		switch (key()) {
		case 'q': case 'Q':
			return 0;
		case ' ': case 'f': case KPgDn: case 6:
			top += page;
			break;
		case 'b': case KPgUp: case 2:
			top -= page;
			break;
		case 'j': case KDown: case '\r': case '\n': case 'e':
			top++;
			break;
		case 'k': case KUp: case 'y':
			top--;
			break;
		case 'd':
			top += page / 2;
			break;
		case 'u':
			top -= page / 2;
			break;
		case 'g': case '<': case KHome:
			top = 0;
			break;
		case 'G': case '>': case KEnd:
			top = last;
			break;
		case '/': {
			char p[128];
			prompt("/", p, sizeof p);
			if (*p)
				strcpy(pat, p);
		}
		/* fall through */
		case 'n': {
			int i = *pat ? search(top + 1) : -1;
			if (i < 0)
				msg = *pat ? "Pattern not found" : "No previous pattern";
			else
				top = i;
			break;
		}
		case ':': {
			char p[8];
			prompt(":", p, sizeof p);
			if (*p == 'n')
				return 1;
			if (*p == 'p')
				return -1;
			if (*p == 'q')
				return 0;
			break;
		}
		}
	}
}

int main(int argc, char **argv)
{
	struct termios old, raw;
	struct winsize w;
	int i = 1, rc = 0;

	if (i < argc && !strcmp(argv[i], "-N")) {
		number = 1;
		i++;
	}
	if (!isatty(1)) {		/* not on a terminal: cat */
		int c;
		if (i >= argc)
			while ((c = getchar()) != EOF)
				putchar(c);
		for (; i < argc; i++) {
			FILE *f = fopen(argv[i], "r");
			if (!f) {
				perror(argv[i]);
				rc = 1;
				continue;
			}
			while ((c = getc(f)) != EOF)
				putchar(c);
			fclose(f);
		}
		return rc;
	}
	if (ioctl(1, TIOCGWINSZ, &w) == 0 && w.ws_row > 2) {
		rows = w.ws_row;
		cols = w.ws_col;
	}
	if (i >= argc) {		/* the text comes on stdin: keys as lines from /dev/tty */
		name = "(stdin)";
		load(stdin);
		keyline = fopen("/dev/tty", "r");
		view();
		fputs("\r\n", stdout);
		return 0;
	}
	rawok = tcgetattr(0, &old) == 0;
	if (rawok) {
		raw = old;
		cfmakeraw(&raw);
		tcsetattr(0, TCSANOW, &raw);
	} else
		keyline = fopen("/dev/tty", "r");
	for (int f = i; f < argc;) {
		FILE *in = fopen(argv[f], "r");
		int r;
		if (!in) {
			fprintf(stderr, "%s: ", argv[f]);
			perror(0);
			rc = 1;
			f++;
			continue;
		}
		name = argv[f];
		top = 0;
		load(in);
		fclose(in);
		r = view();
		unload();
		if (r == 0)
			break;
		f += r;
		if (f < i)
			f = i;
	}
	if (rawok)
		tcsetattr(0, TCSANOW, &old);
	fputs("\r\033[K", stdout);
	fflush(stdout);
	return rc;
}
