/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * stat.c -- stat [-c FORMAT] file...   (the coreutils layout; -c knows %n %s %b %f %a %A %F %Y %y %i %h)
 */
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "phe_start.h"

static const char *kind(mode_t m)
{
	return S_ISDIR(m) ? "directory" : S_ISCHR(m) ? "character special file" : S_ISFIFO(m) ? "fifo" :
		S_ISLNK(m) ? "symbolic link" : S_ISREG(m) ? "regular file" : "unknown";
}

static void perms(mode_t m, char *o)
{
	const char *r = "rwxrwxrwx";

	o[0] = S_ISDIR(m) ? 'd' : S_ISCHR(m) ? 'c' : S_ISFIFO(m) ? 'p' : S_ISLNK(m) ? 'l' : '-';
	for (int i = 0; i < 9; i++)
		o[i + 1] = (m & (0400 >> i)) ? r[i] : '-';
	o[10] = 0;
}

static void when(time_t t, char *o, size_t n)
{
	struct tm *tm = gmtime(&t);

	if (!tm || !strftime(o, n, "%Y-%m-%d %H:%M:%S +0000", tm))
		snprintf(o, n, "%lld", (long long)t);
}

static void format(const char *f, const char *name, const struct stat *st)
{
	char b[64];

	for (; *f; f++) {
		if (*f == '\\' && f[1] == 'n') {
			putchar('\n');
			f++;
			continue;
		}
		if (*f != '%' || !f[1]) {
			putchar(*f);
			continue;
		}
		switch (*++f) {
		case 'n': fputs(name, stdout); break;
		case 's': printf("%lld", (long long)st->st_size); break;
		case 'b': printf("%lld", (long long)st->st_blocks); break;
		case 'f': printf("%x", (unsigned)st->st_mode); break;
		case 'a': printf("%o", (unsigned)(st->st_mode & 07777)); break;
		case 'A': perms(st->st_mode, b); fputs(b, stdout); break;
		case 'F': fputs(kind(st->st_mode), stdout); break;
		case 'Y': printf("%lld", (long long)st->st_mtime); break;
		case 'y': when(st->st_mtime, b, sizeof b); fputs(b, stdout); break;
		case 'i': printf("%llu", (unsigned long long)st->st_ino); break;
		case 'h': printf("%lu", (unsigned long)st->st_nlink); break;
		case '%': putchar('%'); break;
		default: putchar('%'); putchar(*f); break;
		}
	}
	putchar('\n');
}

int main(int argc, char **argv)
{
	const char *fmt = 0;
	int i = 1, rc = 0;

	if (i + 1 < argc && !strcmp(argv[i], "-c")) {
		fmt = argv[i + 1];
		i += 2;
	}
	if (i >= argc) {
		fprintf(stderr, "usage: stat [-c FORMAT] file...\n");
		return 2;
	}
	for (; i < argc; i++) {
		struct stat st;
		char p[11], a[64], m[64];
		if (lstat(argv[i], &st) < 0) {
			fprintf(stderr, "stat: cannot stat '%s': ", argv[i]);
			perror(0);
			rc = 1;
			continue;
		}
		if (fmt) {
			format(fmt, argv[i], &st);
			continue;
		}
		perms(st.st_mode, p);
		when(st.st_atime, a, sizeof a);
		when(st.st_mtime, m, sizeof m);
		printf("  File: %s\n  Size: %-15lld Blocks: %-10lld %s\nAccess: (%04o/%s)\nAccess: %s\nModify: %s\n",
		       argv[i], (long long)st.st_size, (long long)st.st_blocks, kind(st.st_mode),
		       (unsigned)(st.st_mode & 07777), p, a, m);
	}
	return rc;
}
