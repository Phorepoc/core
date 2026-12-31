// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* tac.c -- tac [file...]: the lines of each file, the last one first. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

static void
usage(void)
{
	eprintf("usage: %s [file ...]\n", argv0);
}

static int
tac(FILE *fp, const char *fname)
{
	char *buf = NULL;
	size_t size = 0, len = 0, n, end, start;

	do {
		if (size - len < BUFSIZ) {
			size = size ? 2 * size : 2 * BUFSIZ;
			buf = erealloc(buf, size);
		}
		n = fread(buf + len, 1, size - len, fp);
		len += n;
	} while (n);
	if (ferror(fp)) {
		weprintf("fread %s:", fname);
		free(buf);
		return 1;
	}
	/* a last line without its end is printed as it is, as on Linux */
	for (end = len; end; end = start) {
		for (start = end - 1; start && buf[start - 1] != '\n'; start--)
			;
		fwrite(buf + start, 1, end - start, stdout);
	}
	free(buf);
	return 0;
}

int
main(int argc, char *argv[])
{
	FILE *fp;
	int ret = 0;

	ARGBEGIN {
	default:
		usage();
	} ARGEND

	if (!argc)
		ret = tac(stdin, "<stdin>");
	for (; *argv; argv++) {
		if (!strcmp(*argv, "-")) {
			ret |= tac(stdin, "<stdin>");
		} else if (!(fp = fopen(*argv, "r"))) {
			weprintf("fopen %s:", *argv);
			ret = 1;
		} else {
			ret |= tac(fp, *argv);
			fclose(fp);
		}
	}
	return ret | fshut(stdout, "<stdout>");
}
