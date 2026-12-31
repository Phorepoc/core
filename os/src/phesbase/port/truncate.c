// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* truncate.c -- truncate [-c] [-r file | -s [+-]size[KMG]] file...: makes files that long. What is added reads as
 * zeros. -c: a file that does not exist is left out instead of made. */
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "util.h"

static void
usage(void)
{
	eprintf("usage: %s [-c] [-r file | -s [+-]size[K|M|G]] file ...\n", argv0);
}

int
main(int argc, char *argv[])
{
	struct stat st;
	long long size = -1, want;
	char *s, *end;
	int rel = 0, create = 1, ret = 0, fd;

	ARGBEGIN {
	case 'c':
		create = 0;
		break;
	case 'r':
		s = EARGF(usage());
		if (stat(s, &st) < 0)
			eprintf("stat %s:", s);
		size = st.st_size;
		rel = 0;
		break;
	case 's':
		s = EARGF(usage());
		rel = *s == '+' ? 1 : *s == '-' ? -1 : 0;
		if (rel)
			s++;
		errno = 0;
		size = strtoll(s, &end, 10);
		if (end == s || size < 0 || errno)
			eprintf("invalid size: %s\n", s);
		switch (*end) {
		case 'G':
			size *= 1024; /* fallthrough */
		case 'M':
			size *= 1024; /* fallthrough */
		case 'K':
			size *= 1024;
			end++;
		}
		if (*end)
			eprintf("invalid size: %s\n", s);
		break;
	default:
		usage();
	} ARGEND

	if (!argc || size < 0)
		usage();
	for (; *argv; argv++) {
		if ((fd = open(*argv, O_WRONLY | (create ? O_CREAT : 0), 0666)) < 0) {
			if (create || errno != ENOENT) {
				weprintf("open %s:", *argv);
				ret = 1;
			}
			continue;
		}
		want = size;
		if (rel) {
			if (fstat(fd, &st) < 0) {
				weprintf("stat %s:", *argv);
				ret = 1;
				close(fd);
				continue;
			}
			want = MAX(0, st.st_size + rel * size);
		}
		if (ftruncate(fd, want) < 0) {
			weprintf("%s:", *argv);
			ret = 1;
		}
		close(fd);
	}
	return ret;
}
