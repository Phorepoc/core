// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* tree.c -- tree [-adfs] [-L level] [folder...]: a folder and everything below it as a tree. -a names that begin with
 * a dot too, -d folders only, -f full names, -s sizes. */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "util.h"

static int all, dirsonly, fullnames, sizes, maxlevel, ret;
static long dirs, files;

struct entry {
	char *name;
	int isdir;
	off_t size;
};

static void
usage(void)
{
	eprintf("usage: %s [-adfs] [-L level] [folder ...]\n", argv0);
}

static int
byname(const void *a, const void *b)
{
	return strcmp(((const struct entry *)a)->name, ((const struct entry *)b)->name);
}

static void
show(const char *path, char *lead, size_t leadsize, int level)
{
	struct entry *e = NULL;
	struct dirent *d;
	struct stat st;
	char full[2 * PATH_MAX];
	size_t n = 0, cap = 0, i, len = strlen(path), lead0 = strlen(lead);
	DIR *dp;

	if (!(dp = opendir(path))) {
		printf("%s`-- [%s]\n", lead, strerror(errno));
		ret = 1;
		return;
	}
	while ((d = readdir(dp))) {
		if (!strcmp(d->d_name, ".") || !strcmp(d->d_name, "..") || (!all && d->d_name[0] == '.'))
			continue;
		if ((size_t)snprintf(full, sizeof(full), "%s%s%s", path, len && path[len - 1] == '/' ? "" : "/", d->d_name) >= sizeof(full))
			continue;
		if (stat(full, &st) < 0)
			memset(&st, 0, sizeof(st));
		if (dirsonly && !S_ISDIR(st.st_mode))
			continue;
		if (n == cap) {
			cap = cap ? 2 * cap : 32;
			e = ereallocarray(e, cap, sizeof(*e));
		}
		e[n].name = estrdup(d->d_name);
		e[n].isdir = S_ISDIR(st.st_mode);
		e[n++].size = st.st_size;
	}
	closedir(dp);
	if (n)
		qsort(e, n, sizeof(*e), byname);
	for (i = 0; i < n; i++) {
		snprintf(full, sizeof(full), "%s%s%s", path, len && path[len - 1] == '/' ? "" : "/", e[i].name);
		printf("%s%s ", lead, i + 1 < n ? "|--" : "`--");
		if (sizes)
			printf("[%11lld]  ", (long long)e[i].size);
		puts(fullnames ? full : e[i].name);
		if (e[i].isdir) {
			dirs++;
			if ((!maxlevel || level < maxlevel) && strlcat(lead, i + 1 < n ? "|   " : "    ", leadsize) < leadsize)
				show(full, lead, leadsize, level + 1);
			lead[lead0] = 0;
		} else {
			files++;
		}
		free(e[i].name);
	}
	free(e);
}

int
main(int argc, char *argv[])
{
	char lead[4 * 128 + 1];
	char *here[] = { ".", NULL };

	ARGBEGIN {
	case 'a':
		all = 1;
		break;
	case 'd':
		dirsonly = 1;
		break;
	case 'f':
		fullnames = 1;
		break;
	case 's':
		sizes = 1;
		break;
	case 'L':
		maxlevel = estrtonum(EARGF(usage()), 1, 1000);
		break;
	default:
		usage();
	} ARGEND

	for (argv = argc ? argv : here; *argv; argv++) {
		puts(*argv);
		lead[0] = 0;
		show(*argv, lead, sizeof(lead), 1);
	}
	printf("\n%ld director%s", dirs, dirs == 1 ? "y" : "ies");
	if (!dirsonly)
		printf(", %ld file%s", files, files == 1 ? "" : "s");
	putchar('\n');
	return ret | fshut(stdout, "<stdout>");
}
