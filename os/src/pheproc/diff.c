/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * diff.c -- diff [-u | -U N] [-q] [-r] [-N] from to
 * Line diff by Myers' O(ND) algorithm (the shortest edit script). Output: the POSIX normal format (3c3, < / ---
 * / >), or unified with N lines of context (-u = 3). -q only says whether they differ; -r compares directories
 * (files in one only: "Only in ...", or as empty with -N). Exit 0 = same, 1 = different, 2 = trouble.
 */
#include <sys/stat.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "phe_start.h"

typedef struct { char **l; int n; } Text;

static int unified = -1, quiet, recursive, newfile;

static int load(const char *path, Text *t)
{
	FILE *f;
	char *buf = 0;
	size_t len = 0, cap = 0, i;
	int c;

	t->l = 0;
	t->n = 0;
	if (!path)
		return 0;			/* -N: a missing file is empty */
	if (!strcmp(path, "-"))
		f = stdin;
	else if (!(f = fopen(path, "rb"))) {
		fprintf(stderr, "diff: %s: ", path);
		perror(0);
		return -1;
	}
	while ((c = getc(f)) != EOF) {
		if (len + 1 >= cap) {
			cap = cap ? cap * 2 : 4096;
			if (!(buf = realloc(buf, cap)))
				return -1;
		}
		buf[len++] = (char)c;
	}
	if (f != stdin)
		fclose(f);
	if (!buf)
		return 0;
	if (buf[len - 1] != '\n')
		buf[len++] = '\n';		/* (no "\ No newline at end of file" marker) */
	for (i = 0; i < len; i++)
		if (buf[i] == '\n')
			t->n++;
	t->l = malloc(sizeof *t->l * (t->n + 1));
	t->n = 0;
	t->l[t->n++] = buf;
	for (i = 0; i < len; i++)
		if (buf[i] == '\n') {
			buf[i] = 0;
			if (i + 1 < len)
				t->l[t->n++] = buf + i + 1;
		}
	return 0;
}

/* the edit script as a mark per line: da[i] = 1 if a's line i is deleted, db[j] = 1 if b's line j is inserted */
static int myers(const Text *a, const Text *b, char *da, char *db)
{
	int n = a->n, m = b->n, max = n + m, off = max + 1, d, k;
	int *v = calloc(2 * max + 3, sizeof *v), **trace = calloc(max + 1, sizeof *trace);

	if (!v || !trace)
		return -1;
	for (d = 0; d <= max; d++) {
		for (k = -d; k <= d; k += 2) {
			int x = (k == -d || (k != d && v[off + k - 1] < v[off + k + 1])) ? v[off + k + 1] : v[off + k - 1] + 1;
			int y = x - k;
			while (x < n && y < m && !strcmp(a->l[x], b->l[y]))
				x++, y++;
			v[off + k] = x;
			if (x >= n && y >= m) {
				trace[d] = malloc(sizeof *v * (2 * max + 3));
				memcpy(trace[d], v, sizeof *v * (2 * max + 3));
				goto back;
			}
		}
		trace[d] = malloc(sizeof *v * (2 * max + 3));
		memcpy(trace[d], v, sizeof *v * (2 * max + 3));
	}
back:
	{
		int x = n, y = m;
		for (; d > 0; d--) {
			int *pv = trace[d - 1], kk = x - y, pk, px, py;
			pk = (kk == -d || (kk != d && pv[off + kk - 1] < pv[off + kk + 1])) ? kk + 1 : kk - 1;
			px = pv[off + pk];
			py = px - pk;
			while (x > px && y > py)
				x--, y--;
			if (pk == kk + 1)
				db[--y] = 1;	/* down: an insertion of b[py] */
			else
				da[--x] = 1;	/* right: a deletion of a[px] */
		}
	}
	for (d = 0; d <= max; d++)
		free(trace[d]);
	free(trace);
	free(v);
	return 0;
}

static void range(int start, int count)		/* normal format: 1-based "a" or "a,b" */
{
	if (count <= 1)
		printf("%d", count ? start + 1 : start);
	else
		printf("%d,%d", start + 1, start + count);
}

static void normal(const Text *a, const Text *b, const char *da, const char *db)
{
	int i = 0, j = 0;

	while (i < a->n || j < b->n) {
		if ((i < a->n && da[i]) || (j < b->n && db[j])) {
			int i0 = i, j0 = j, k;
			while (i < a->n && da[i])
				i++;
			while (j < b->n && db[j])
				j++;
			range(i0, i - i0);
			putchar(i > i0 && j > j0 ? 'c' : i > i0 ? 'd' : 'a');
			range(j0, j - j0);
			putchar('\n');
			for (k = i0; k < i; k++)
				printf("< %s\n", a->l[k]);
			if (i > i0 && j > j0)
				puts("---");
			for (k = j0; k < j; k++)
				printf("> %s\n", b->l[k]);
		} else
			i++, j++;
	}
}

static void stamp(const char *tag, const char *name)
{
	struct stat st;
	char t[40] = "";

	if (name && stat(name, &st) == 0) {
		struct tm *tm = gmtime(&st.st_mtime);
		if (tm)
			strftime(t, sizeof t, "\t%Y-%m-%d %H:%M:%S +0000", tm);
	}
	printf("%s %s%s\n", tag, name ? name : "/dev/null", t);
}

static void unidiff(const Text *a, const Text *b, const char *da, const char *db, const char *na, const char *nb)
{
	int i = 0, j = 0, ctx = unified;

	stamp("---", na);
	stamp("+++", nb);
	while (i < a->n || j < b->n) {
		int si, sj, ei, ej, ci, cj, k;
		/* the next change */
		while ((i < a->n || j < b->n) && !(i < a->n && da[i]) && !(j < b->n && db[j]))
			i++, j++;
		if (i >= a->n && j >= b->n)
			break;
		si = i - ctx < 0 ? 0 : i - ctx;
		sj = j - (i - si);
		/* extend over changes closer than 2*ctx unchanged lines */
		ei = i, ej = j;
		for (;;) {
			int run = 0;
			while ((ei < a->n && da[ei]) || (ej < b->n && db[ej])) {
				if (ei < a->n && da[ei])
					ei++;
				else
					ej++;
			}
			ci = ei, cj = ej;
			while (ci < a->n && cj < b->n && !da[ci] && !db[cj] && run <= 2 * ctx)
				ci++, cj++, run++;
			if (run <= 2 * ctx && ((ci < a->n && da[ci]) || (cj < b->n && db[cj]))) {
				ei = ci, ej = cj;
				continue;
			}
			break;
		}
		ci = ei + ctx > a->n ? a->n : ei + ctx;
		cj = ej + (ci - ei);
		if (cj > b->n) {
			ci -= cj - b->n;
			cj = b->n;
		}
		printf("@@ -%d,%d +%d,%d @@\n", ci - si ? si + 1 : si, ci - si, cj - sj ? sj + 1 : sj, cj - sj);
		for (i = si, j = sj; i < ci || j < cj;) {
			if (i < ci && da[i])
				printf("-%s\n", a->l[i++]);
			else if (j < cj && db[j])
				printf("+%s\n", b->l[j++]);
			else {
				printf(" %s\n", a->l[i]);
				i++, j++;
			}
		}
		(void)k;
	}
}

static int files(const char *pa, const char *pb)
{
	Text a, b;
	char *da, *db;
	int i, changed = 0;

	if (load(pa, &a) || load(pb, &b))
		return 2;
	da = calloc(a.n + 1, 1);
	db = calloc(b.n + 1, 1);
	if (!da || !db || myers(&a, &b, da, db)) {
		fprintf(stderr, "diff: out of memory\n");
		return 2;
	}
	for (i = 0; i < a.n; i++)
		changed |= da[i];
	for (i = 0; i < b.n; i++)
		changed |= db[i];
	if (changed) {
		if (quiet)
			printf("Files %s and %s differ\n", pa ? pa : "/dev/null", pb ? pb : "/dev/null");
		else {
			if (recursive)
				printf("diff %s %s\n", pa ? pa : "/dev/null", pb ? pb : "/dev/null");
			if (unified >= 0)
				unidiff(&a, &b, da, db, pa, pb);
			else
				normal(&a, &b, da, db);
		}
	}
	if (a.n)
		free(a.l[0]);
	if (b.n)
		free(b.l[0]);
	free(a.l);
	free(b.l);
	free(da);
	free(db);
	return changed;
}

static int isdir(const char *p)
{
	struct stat st;
	return p && stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int cmpstr(const void *x, const void *y)
{
	return strcmp(*(char *const *)x, *(char *const *)y);
}

/* the sorted names in a directory (no . or ..) */
static char **names(const char *dir, int *count)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	char **v = 0;
	int n = 0;

	*count = 0;
	if (!d)
		return 0;
	while ((e = readdir(d)))
		if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
			v = realloc(v, sizeof *v * (n + 1));
			v[n++] = strdup(e->d_name);
		}
	closedir(d);
	if (n)
		qsort(v, n, sizeof *v, cmpstr);
	*count = n;
	return v;
}

static int dirs(const char *a, const char *b)
{
	int na, nb, i = 0, j = 0, rc = 0;
	char **va = names(a, &na), **vb = names(b, &nb), pa[512], pb[512];

	while (i < na || j < nb) {
		int c = i >= na ? 1 : j >= nb ? -1 : strcmp(va[i], vb[j]);
		const char *name = c <= 0 ? va[i] : vb[j];
		snprintf(pa, sizeof pa, "%s/%s", a, name);
		snprintf(pb, sizeof pb, "%s/%s", b, name);
		if (c && !newfile) {
			printf("Only in %s: %s\n", c < 0 ? a : b, name);
			rc |= 1;
		} else if ((c == 0 && isdir(pa) && isdir(pb)) || (c < 0 && isdir(pa)) || (c > 0 && isdir(pb))) {
			if (c == 0)
				rc |= dirs(pa, pb);
			else {
				printf("Only in %s: %s\n", c < 0 ? a : b, name);
				rc |= 1;
			}
		} else if (c == 0 && (isdir(pa) || isdir(pb))) {
			printf("File %s is a %s while file %s is a %s\n", pa, isdir(pa) ? "directory" : "regular file",
			       pb, isdir(pb) ? "directory" : "regular file");
			rc |= 1;
		} else
			rc |= files(c > 0 ? 0 : pa, c < 0 ? 0 : pb);
		if (c <= 0)
			free(va[i++]);
		if (c >= 0)
			free(vb[j++]);
	}
	free(va);
	free(vb);
	return rc;
}

int main(int argc, char **argv)
{
	int i = 1;

	for (; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
		if (!strcmp(argv[i], "--"))
			{ i++; break; }
		if (!strcmp(argv[i], "-U") && i + 1 < argc)
			unified = atoi(argv[++i]);
		else if (!strncmp(argv[i], "-U", 2))
			unified = atoi(argv[i] + 2);
		else
			for (const char *o = argv[i] + 1; *o; o++) {
				if (*o == 'u')
					unified = 3;
				else if (*o == 'q')
					quiet = 1;
				else if (*o == 'r')
					recursive = 1;
				else if (*o == 'N')
					newfile = 1;
				else {
					fprintf(stderr, "usage: diff [-u | -U N] [-q] [-r] [-N] from to\n");
					return 2;
				}
			}
	}
	if (argc - i != 2) {
		fprintf(stderr, "usage: diff [-u | -U N] [-q] [-r] [-N] from to\n");
		return 2;
	}
	if (isdir(argv[i]) && isdir(argv[i + 1])) {
		if (!recursive) {
			fprintf(stderr, "diff: %s and %s are directories (-r compares them)\n", argv[i], argv[i + 1]);
			return 2;
		}
		return dirs(argv[i], argv[i + 1]);
	}
	return files(argv[i], argv[i + 1]);
}
