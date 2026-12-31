// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* realpath.c -- realpath [-emqs] file...: the full name of each file, without ".", ".." and doubled slashes. The file
 * systems have no symbolic links, so taking the names apart is all there is to do. As on Linux everything but the last
 * part has to exist; -e asks for the last one too, -m for none. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "util.h"

static int quiet;

static void
usage(void)
{
	eprintf("usage: %s [-emqsz] file ...\n", argv0);
}

/* is there a folder at out[0..n)? */
static int
isdir(char *out, size_t n)
{
	struct stat st;
	char c = out[n];
	int r;

	out[n] = 0;
	r = stat(n ? out : "/", &st);
	out[n] = c;
	if (r < 0)
		return 0;
	if (!S_ISDIR(st.st_mode)) {
		errno = ENOTDIR;
		return 0;
	}
	return 1;
}

/* need: 0 nothing has to exist, 1 all but the last part, 2 everything */
static int
full(const char *name, char *out, size_t size, int need)
{
	char in[2 * PATH_MAX];
	size_t len, root, n;
	char *p, *next;
	struct stat st;

	if (!*name) {
		errno = ENOENT;
		return -1;
	}
	if (name[0] == '/' || (name[0] && name[1] == ':')) {
		if (strlcpy(in, name, sizeof(in)) >= sizeof(in))
			goto toolong;
	} else {
		if (!getcwd(in, sizeof(in)))
			return -1;
		if (strlcat(in, "/", sizeof(in)) >= sizeof(in) || strlcat(in, name, sizeof(in)) >= sizeof(in))
			goto toolong;
	}

	/* a drive ("c:") stays in front as it is written */
	n = 0;
	p = in;
	if (in[0] != '/') {
		out[n++] = *p++;
		out[n++] = *p++;
	}
	root = n;
	for (; *p; p = next) {
		while (*p == '/' || *p == '\\')
			p++;
		for (next = p; *next && *next != '/' && *next != '\\'; next++)
			;
		len = next - p;
		if (!len || (len == 1 && p[0] == '.'))
			continue;
		if (len == 2 && p[0] == '.' && p[1] == '.') {
			if (need && !isdir(out, n))
				return -1;
			while (n > root && out[--n] != '/')
				;
			continue;
		}
		if (need && n > root && !isdir(out, n))
			return -1;
		if (n + len + 2 > size)
			goto toolong;
		out[n++] = '/';
		memcpy(out + n, p, len);
		n += len;
	}
	if (n == root)
		out[n++] = '/';
	out[n] = 0;
	if (need == 2 && stat(out, &st) < 0)
		return -1;
	return 0;
toolong:
	errno = ENAMETOOLONG;
	return -1;
}

int
main(int argc, char *argv[])
{
	char out[2 * PATH_MAX];
	int need = 1, ret = 0, end = '\n';

	ARGBEGIN {
	case 'e':
		need = 2;
		break;
	case 'm':
		need = 0;
		break;
	case 'q':
		quiet = 1;
		break;
	case 's':
		break;	/* no links to leave alone */
	case 'z':
		end = 0;
		break;
	default:
		usage();
	} ARGEND

	if (!argc)
		usage();
	for (; *argv; argv++) {
		if (full(*argv, out, sizeof(out), need) < 0) {
			if (!quiet)
				weprintf("%s:", *argv);
			ret = 1;
			continue;
		}
		fputs(out, stdout);
		putchar(end);
	}
	return ret | fshut(stdout, "<stdout>");
}
