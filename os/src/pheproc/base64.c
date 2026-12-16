/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * base64.c -- base64 [-d] [-w COLS] [file]   (RFC 4648; encode wraps at 76 columns, -w 0 = no wrap; -d decodes and
 * skips anything outside the alphabet, as coreutils' -i)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phe_start.h"

static const char K[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int encode(FILE *in, int wrap)
{
	unsigned char b[3];
	size_t n;
	int col = 0;

	while ((n = fread(b, 1, 3, in)) > 0) {
		char o[4];
		o[0] = K[b[0] >> 2];
		o[1] = K[((b[0] & 3) << 4) | (n > 1 ? b[1] >> 4 : 0)];
		o[2] = n > 1 ? K[((b[1] & 15) << 2) | (n > 2 ? b[2] >> 6 : 0)] : '=';
		o[3] = n > 2 ? K[b[2] & 63] : '=';
		for (int i = 0; i < 4; i++) {
			putchar(o[i]);
			if (wrap && ++col == wrap) {
				putchar('\n');
				col = 0;
			}
		}
		if (n < 3)
			break;
		b[1] = b[2] = 0;
	}
	if (col || !wrap)
		putchar('\n');
	return ferror(in) ? 1 : 0;
}

static int decode(FILE *in)
{
	unsigned acc = 0;
	int bits = 0, c;

	while ((c = getc(in)) != EOF) {
		const char *p;
		if (c == '=')
			break;
		if (!c || !(p = strchr(K, c)))
			continue;
		acc = (acc << 6) | (unsigned)(p - K);
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			putchar((acc >> bits) & 0xff);
		}
	}
	return ferror(in) ? 1 : 0;
}

int main(int argc, char **argv)
{
	int dec = 0, wrap = 76, i = 1, r;
	FILE *in = stdin;

	for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
		if (!strcmp(argv[i], "-d") || !strcmp(argv[i], "--decode"))
			dec = 1;
		else if (!strcmp(argv[i], "-w") && i + 1 < argc)
			wrap = atoi(argv[++i]);
		else if (!strcmp(argv[i], "-i"))
			;
		else {
			fprintf(stderr, "usage: base64 [-d] [-w COLS] [file]\n");
			return 2;
		}
	}
	if (i < argc && strcmp(argv[i], "-") && !(in = fopen(argv[i], "rb"))) {
		perror(argv[i]);
		return 1;
	}
	r = dec ? decode(in) : encode(in, wrap);
	fflush(stdout);
	return r;
}
