/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * more.c -- more [file...]: a screen at a time ($LINES rows, else 24). At "--More--" Enter shows the next screen,
 * q + Enter quits (the terminal is line-buffered: the answer is a line read from /dev/tty, so a pipe can still feed
 * the text). Not a terminal on stdout = plain cat.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "phe_start.h"

static FILE *tty;
static int rows, shown;

/* 1 = go on, 0 = the user quit */
static int pause_page(void)
{
	char ans[32];

	fputs("\033[7m--More--\033[0m", stdout);
	fflush(stdout);
	if (!tty || !fgets(ans, sizeof ans, tty))
		return 0;
	shown = 0;
	return ans[0] != 'q' && ans[0] != 'Q';
}

static int page(FILE *in)
{
	int c, col = 0;

	while ((c = getc(in)) != EOF) {
		putchar(c);
		if (c == '\n' || ++col >= 80) {
			if (c != '\n')
				putchar('\n');
			col = 0;
			if (++shown >= rows - 1 && !pause_page())
				return 0;
		}
	}
	return 1;
}

int main(int argc, char **argv)
{
	const char *l = getenv("LINES");
	int i, rc = 0;

	rows = l && atoi(l) > 2 ? atoi(l) : 24;
	if (isatty(1))
		tty = fopen("/dev/tty", "r");
	else
		rows = 1 << 30;
	if (argc < 2)
		page(stdin);
	for (i = 1; i < argc; i++) {
		FILE *in = strcmp(argv[i], "-") ? fopen(argv[i], "r") : stdin;
		if (!in) {
			perror(argv[i]);
			rc = 1;
			continue;
		}
		if (argc > 2)
			printf("::::::::::::::\n%s\n::::::::::::::\n", argv[i]);
		shown += argc > 2 ? 3 : 0;
		if (!page(in))
			break;
		if (in != stdin)
			fclose(in);
	}
	return rc;
}
