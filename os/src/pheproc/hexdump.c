/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * hexdump.c -- hexdump [-C] [-n LEN] [-s SKIP] [file...]   (always the canonical -C layout: offset, 16 hex bytes,
 * |ASCII|; a run of identical lines is one "*", as util-linux)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phe_start.h"

static long long off, limit = -1;
static unsigned char prev[16];
static int have_prev, starred;

static void line(const unsigned char *b, int n)
{
	if (n == 16 && have_prev && !memcmp(b, prev, 16)) {
		if (!starred)
			puts("*");
		starred = 1;
		off += 16;
		return;
	}
	starred = 0;
	printf("%08llx ", off);
	for (int i = 0; i < 16; i++) {
		if (i == 8)
			putchar(' ');
		if (i < n)
			printf(" %02x", b[i]);
		else
			printf("   ");
	}
	printf("  |");
	for (int i = 0; i < n; i++)
		putchar(b[i] >= 32 && b[i] < 127 ? b[i] : '.');
	puts("|");
	memcpy(prev, b, 16);
	have_prev = n == 16;
	off += n;
}

int main(int argc, char **argv)
{
	unsigned char b[16];
	int n = 0, c, i = 1, files = 0, rc = 0;
	long long skip = 0;

	for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
		if (!strcmp(argv[i], "-C"))
			;
		else if (!strcmp(argv[i], "-n") && i + 1 < argc)
			limit = atoll(argv[++i]);
		else if (!strcmp(argv[i], "-s") && i + 1 < argc)
			skip = atoll(argv[++i]);
		else {
			fprintf(stderr, "usage: hexdump [-C] [-n LEN] [-s SKIP] [file...]\n");
			return 2;
		}
	}
	off = skip;
	do {
		FILE *in = stdin;
		if (i < argc && !(in = fopen(argv[i], "rb"))) {
			perror(argv[i]);
			rc = 1;
			continue;
		}
		if (skip && !files) {
			if (fseek(in, (long)skip, SEEK_SET))
				for (long long k = 0; k < skip && getc(in) != EOF; k++)
					;
		}
		files++;
		while (limit != 0 && (c = getc(in)) != EOF) {
			b[n++] = (unsigned char)c;
			if (limit > 0)
				limit--;
			if (n == 16) {
				line(b, 16);
				n = 0;
			}
		}
		if (in != stdin)
			fclose(in);
	} while (++i < argc);
	if (n)
		line(b, n);
	if (off || n)
		printf("%08llx\n", off);
	return rc;
}
