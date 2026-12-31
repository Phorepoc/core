// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* column.c -- column [-t [-s separators] [-o separator]] [-c width] [file...]: -t makes a table, every column as wide
 * as its widest field; without it the lines are set in columns, read downwards. Widths are counted in characters. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include "util.h"

static char **line;
static size_t lines, room;

static void
usage(void)
{
	eprintf("usage: %s [-t [-s separators] [-o separator]] [-c width] [file ...]\n", argv0);
}

static size_t
width(const char *s, size_t bytes)
{
	size_t n = 0;

	for (; bytes--; s++)
		n += (*s & 0xc0) != 0x80;		/* the first byte of a character */
	return n;
}

static void
spaces(size_t n)
{
	while (n--)
		putchar(' ');
}

static void
slurp(FILE *f, const char *name)
{
	char *b = NULL;
	size_t size = 0;
	ssize_t n;

	while ((n = getline(&b, &size, f)) > 0) {
		if (b[n - 1] == '\n')
			b[--n] = 0;
		if (n && b[n - 1] == '\r')
			b[--n] = 0;
		if (!b[strspn(b, " \t")])		/* empty lines are left out */
			continue;
		if (lines == room)
			line = ereallocarray(line, room = room ? 2 * room : 256, sizeof *line);
		line[lines++] = estrdup(b);
	}
	if (ferror(f))
		eprintf("%s:", name);
	free(b);
}

/* the next field from *s on, *s behind it; NULL at the end of the line. Blanks count as one separator, others each */
static char *
field(char **s, const char *sep, size_t *len)
{
	char *p = *s;

	if (!p)
		return NULL;
	if (!sep) {
		p += strspn(p, " \t");
		if (!*p)
			return NULL;
		*len = strcspn(p, " \t");
		*s = p + *len;
		return p;
	}
	*len = strcspn(p, sep);
	*s = p[*len] ? p + *len + 1 : NULL;
	return p;
}

static void
table(const char *sep, const char *between)
{
	size_t *wide = NULL, columns = 0, i, c, n, last;
	char *s, *f;

	for (i = 0; i < lines; i++)
		for (s = line[i], c = 0; (f = field(&s, sep, &n)); c++) {
			if (c == columns) {
				wide = ereallocarray(wide, columns + 1, sizeof *wide);
				wide[columns++] = 0;
			}
			if (width(f, n) > wide[c])
				wide[c] = width(f, n);
		}
	for (i = 0; i < lines; i++) {
		last = 0;
		for (s = line[i], c = 0; (f = field(&s, sep, &n)); c++) {
			if (c) {
				spaces(last);
				fputs(between, stdout);
			}
			fwrite(f, 1, n, stdout);
			last = wide[c] - width(f, n);
		}
		putchar('\n');
	}
	free(wide);
}

static void
fill(size_t screen)
{
	size_t wide = 0, i, r, columns, rows, w;

	for (i = 0; i < lines; i++)
		if ((w = width(line[i], strlen(line[i]))) > wide)
			wide = w;
	wide += 2;
	columns = (screen + 2) / wide;
	if (!columns)
		columns = 1;
	rows = (lines + columns - 1) / columns;
	for (r = 0; r < rows; r++) {
		for (i = r; i < lines; i += rows) {
			fputs(line[i], stdout);
			if (i + rows < lines)
				spaces(wide - width(line[i], strlen(line[i])));
		}
		putchar('\n');
	}
}

int
main(int argc, char *argv[])
{
	char *sep = NULL, *between = "  ", *p;
	int tab = 0, ret = 0;
	size_t screen = 0;
	struct winsize w;
	FILE *f;

	ARGBEGIN {
	case 't':
		tab = 1;
		break;
	case 's':
		sep = EARGF(usage());
		break;
	case 'o':
		between = EARGF(usage());
		break;
	case 'c':
		screen = strtoul(EARGF(usage()), &p, 10);
		if (*p || !screen || screen > 100000)
			eprintf("not a width\n");
		break;
	default:
		usage();
	} ARGEND

	if (!argc)
		slurp(stdin, "<stdin>");
	for (; argc; argc--, argv++) {
		if (!strcmp(*argv, "-")) {
			slurp(stdin, "<stdin>");
		} else if (!(f = fopen(*argv, "r"))) {
			weprintf("%s:", *argv);
			ret = 1;
		} else {
			slurp(f, *argv);
			fclose(f);
		}
	}
	if (!screen) {
		if ((p = getenv("COLUMNS")))
			screen = strtoul(p, NULL, 10);
		if ((!screen || screen > 100000) && !ioctl(STDOUT_FILENO, TIOCGWINSZ, &w))
			screen = w.ws_col;
		if (!screen || screen > 100000)
			screen = 80;
	}
	if (tab)
		table(sep, between);
	else if (lines)
		fill(screen);
	return fshut(stdout, "<stdout>") | ret;
}
