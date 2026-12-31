// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* patch.c -- patch [-RENs] [-p num] [-i patchfile] [-d folder] [-F fuzz] [-o out] [--dry-run] [file]: applies a unified
 * diff (diff -u, git diff). A hunk that does not fit at its line is looked for above and below, then with up to -F
 * (default 2) lines of context less at its ends. What fits nowhere goes to file.rej, and the exit status is 1. The file
 * is written only when at least one hunk fits; its old text stays in file.orig when a hunk moved with fuzz or failed. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "util.h"

struct line {
	char *s;
	size_t n;	/* with the line end, if it has one */
};

struct text {
	struct line *l;
	size_t n, cap;
};

static int reverse, dry, quiet, forward, empties, fuzzmax = 2, strip = -1;
static struct text in;		/* the patch */
static size_t at;		/* its next line */

static void
usage(void)
{
	eprintf("usage: %s [-ENRs] [-p num] [-i patchfile] [-d folder] [-F fuzz] [-o out] [--dry-run] [file]\n", argv0);
}

static void
add(struct text *t, char *s, size_t n)
{
	if (t->n == t->cap) {
		t->cap = t->cap ? 2 * t->cap : 256;
		t->l = ereallocarray(t->l, t->cap, sizeof(*t->l));
	}
	t->l[t->n].s = s;
	t->l[t->n++].n = n;
}

static void
readall(FILE *fp, const char *name, struct text *t)
{
	char *buf = NULL, *p, *e;
	size_t size = 0, len = 0, n;

	do {
		if (size - len < BUFSIZ) {
			size = size ? 2 * size : 2 * BUFSIZ;
			buf = erealloc(buf, size);
		}
		n = fread(buf + len, 1, size - len, fp);
		len += n;
	} while (n);
	if (ferror(fp))
		enprintf(2, "fread %s:", name);
	for (p = buf; p < buf + len; p = e) {
		e = memchr(p, '\n', buf + len - p);
		e = e ? e + 1 : buf + len;
		add(t, p, e - p);
	}
}

static int
starts(size_t i, const char *s)
{
	return i < in.n && in.l[i].n >= strlen(s) && !memcmp(in.l[i].s, s, strlen(s));
}

/* the file name of a "--- name<tab>date" line without its first folders */
static char *
filename(struct line *l)
{
	size_t n = l->n - 4;
	char *s = estrndup(l->s + 4, n), *p, *q;
	int i;

	s[strcspn(s, "\t\r\n")] = 0;
	if (!strcmp(s, "/dev/null"))
		return s;
	if (strip < 0) {	/* without -p: the last part only, as POSIX has it */
		p = strrchr(s, '/');
		return p ? p + 1 : s;
	}
	for (p = s, i = 0; i < strip && (q = strchr(p, '/')); i++)
		for (p = q; *p == '/'; p++)
			;
	return p;
}

static int
same(struct line *a, struct line *b)
{
	return a->n == b->n && !memcmp(a->s, b->s, a->n);
}

/* do the old lines [lo, hi) of the hunk stand in the file from line pos + lo on? */
static int
fits(struct text *f, struct text *old, size_t lo, size_t hi, long pos)
{
	size_t i;

	if (pos + (long)lo < 0 || pos + (long)hi > (long)f->n)
		return 0;
	for (i = lo; i < hi; i++)
		if (!same(&f->l[pos + i], &old->l[i]))
			return 0;
	return 1;
}

static void
put(FILE *fp, struct line *l, size_t n)
{
	for (; n; n--, l++)
		fwrite(l->s, 1, l->n, fp);
}

static int
one(const char *given, const char *outname)
{
	struct text f = { 0 }, old, new, res = { 0 };
	char *a, *b, *name, side[2 * PATH_MAX];
	struct stat st;
	FILE *fp, *rej = NULL;
	long ol, on, nl, nn, moved = 0, pos, d, far;
	size_t head = at, first, i, lead, trail, done = 0, lo, hi;
	int hunks = 0, failed = 0, fuzz, found, inexact = 0, creates, removes;
	char ends[64];

	a = filename(&in.l[at]);
	b = filename(&in.l[at + 1]);
	at += 2;
	if (reverse) {
		name = a;
		a = b;
		b = name;
	}
	creates = !strcmp(a, "/dev/null");
	removes = !strcmp(b, "/dev/null");
	name = given ? (char *)given : creates ? b : removes ? a : stat(a, &st) == 0 && stat(b, &st) < 0 ? a : b;
	if (!given && (name[0] == '/' || strchr(name, ':') || !strncmp(name, "../", 3) || strstr(name, "/../"))) {
		weprintf("%s: leads out of the folder, left out\n", name);
		while (at < in.n && !starts(at, "--- "))
			at++;
		return 1;
	}
	if ((fp = fopen(name, "rb"))) {
		readall(fp, name, &f);
		fclose(fp);
	} else if (!creates) {
		weprintf("%s:", name);
		while (at < in.n && !(starts(at, "--- ") && starts(at + 1, "+++ ")))
			at++;
		return 1;
	}
	if (!quiet)
		printf("%s file %s\n", dry ? "checking" : "patching", name);

	while (starts(at, "@@ -")) {
		first = at;
		snprintf(ends, sizeof(ends), "%.*s", (int)MIN(in.l[at].n, sizeof(ends) - 1), in.l[at].s);
		on = nn = 1;
		if (sscanf(ends, "@@ -%ld,%ld +%ld,%ld @@", &ol, &on, &nl, &nn) != 4) {
			on = nn = 1;
			if (sscanf(ends, "@@ -%ld +%ld,%ld @@", &ol, &nl, &nn) != 3) {
				nn = 1;
				if (sscanf(ends, "@@ -%ld,%ld +%ld @@", &ol, &on, &nl) != 3) {
					on = 1;
					if (sscanf(ends, "@@ -%ld +%ld @@", &ol, &nl) != 2)
						enprintf(2, "line %zu of the patch: not a hunk\n", at + 1);
				}
			}
		}
		at++;
		memset(&old, 0, sizeof(old));
		memset(&new, 0, sizeof(new));
		lead = trail = 0;
		i = 0;	/* a change was seen */
		while (at < in.n && ((long)old.n < (reverse ? nn : on) || (long)new.n < (reverse ? on : nn) || in.l[at].s[0] == '\\')) {
			struct line *l = &in.l[at], *lo_ = NULL, *ln_ = NULL;
			char c = l->s[0];

			if (reverse && (c == '-' || c == '+'))
				c = c == '-' ? '+' : '-';
			if (c == '\\') {	/* "\ No newline at end of file": the line before has none */
				c = in.l[at - 1].s[0];
				if (reverse && (c == '-' || c == '+'))
					c = c == '-' ? '+' : '-';
				if (c != '+' && old.n && old.l[old.n - 1].n)
					lo_ = &old.l[old.n - 1];
				if (c != '-' && new.n && new.l[new.n - 1].n)
					ln_ = &new.l[new.n - 1];
				if (lo_ && lo_->s[lo_->n - 1] == '\n')
					lo_->n--;
				if (ln_ && ln_->s[ln_->n - 1] == '\n')
					ln_->n--;
				at++;
				continue;
			}
			if (c == '-') {
				add(&old, l->s + 1, l->n - 1);
				i = 1;
				trail = 0;
			} else if (c == '+') {
				add(&new, l->s + 1, l->n - 1);
				i = 1;
				trail = 0;
			} else if (c == ' ' || c == '\n' || c == '\r') {	/* an empty line whose blank got lost */
				add(&old, c == ' ' ? l->s + 1 : l->s, c == ' ' ? l->n - 1 : l->n);
				add(&new, c == ' ' ? l->s + 1 : l->s, c == ' ' ? l->n - 1 : l->n);
				if (i)
					trail++;
				else
					lead++;
			} else {
				enprintf(2, "line %zu of the patch: the hunk is cut off\n", at + 1);
			}
			at++;
		}
		if ((long)old.n != (reverse ? nn : on) || (long)new.n != (reverse ? on : nn))
			enprintf(2, "the patch ends in the middle of a hunk\n");
		hunks++;

		/* where: at its line first, then further and further away, then with less context */
		if (reverse)
			ol = nl;
		found = 0;
		lo = hi = 0;
		pos = 0;
		for (fuzz = 0; fuzz <= fuzzmax && !found; fuzz++) {
			if (fuzz && (size_t)fuzz > MAX(lead, trail))
				break;
			lo = MIN((size_t)fuzz, lead);
			hi = old.n - MIN((size_t)fuzz, trail);
			far = f.n + old.n + 1;
			for (d = 0; d <= far && !found; d++) {
				pos = (old.n ? ol - 1 : ol) + moved + d;
				found = pos + (long)lo >= (long)done && fits(&f, &old, lo, hi, pos);
				if (!found && d) {
					pos -= 2 * d;
					found = pos + (long)lo >= (long)done && fits(&f, &old, lo, hi, pos);
				}
				if (!old.n)
					break;	/* pure additions stand where they say */
			}
		}
		if (!found) {
			/* there already? then the patch was applied before */
			int there = new.n && fits(&f, &new, 0, new.n, (reverse ? ol : nl) - 1);
			failed++;
			if (!quiet || !there)
				printf("Hunk #%d %s at line %ld.\n", hunks, there ? "is there already" : "FAILED", ol);
			if (there && forward)
				failed--;
			else if (!dry) {
				snprintf(side, sizeof(side), "%s.rej", name);
				if (!rej && (rej = fopen(side, "wb")))
					put(rej, &in.l[head], 2);
				if (rej)
					put(rej, &in.l[first], at - first);
			}
			continue;
		}
		fuzz--;
		d = pos - (old.n ? ol - 1 : ol);
		if ((d || fuzz) && !quiet) {
			printf("Hunk #%d succeeded at line %ld", hunks, pos + 1);
			if (fuzz)
				printf(" with fuzz %d", fuzz);
			if (d)
				printf(" (offset %ld line%s)", d, d == 1 || d == -1 ? "" : "s");
			puts(".");
		}
		inexact |= fuzz;
		moved = d;
		/* the file's own lines up to the hunk, then the new ones without the context that did not count */
		for (; done < (size_t)(pos + (long)lo); done++)
			add(&res, f.l[done].s, f.l[done].n);
		for (i = lo; i < new.n - (old.n - hi); i++)
			add(&res, new.l[i].s, new.l[i].n);
		done = pos + hi;
		free(old.l);
		free(new.l);
	}
	if (rej)
		fclose(rej);
	for (i = done; i < f.n; i++)
		add(&res, f.l[i].s, f.l[i].n);
	if (failed)
		printf("%d out of %d hunk%s FAILED%s%s%s\n", failed, hunks, hunks == 1 ? "" : "s", dry ? "" : " -- saving rejects to file ",
			dry ? "" : name, dry ? "" : ".rej");
	if (dry || failed == hunks)
		return failed > 0;

	if ((failed || inexact) && !outname && !creates) {
		snprintf(side, sizeof(side), "%s.orig", name);
		if ((fp = fopen(side, "wb"))) {
			put(fp, f.l, f.n);
			fclose(fp);
		}
	}
	if (!res.n && !outname && !failed && (removes || empties)) {
		if (unlink(name) < 0)
			enprintf(2, "%s:", name);
		return 0;
	}
	if (creates && !outname) {
		snprintf(side, sizeof(side), "%s", name);
		if ((a = strrchr(side, '/'))) {
			*a = 0;
			mkdirp(side, 0777, 0777);
		}
	}
	if (!(fp = outname && !strcmp(outname, "-") ? stdout : fopen(outname ? outname : name, "wb")))
		enprintf(2, "%s:", outname ? outname : name);
	put(fp, res.l, res.n);
	if (fflush(fp) || ferror(fp) || (fp != stdout && fclose(fp)))
		enprintf(2, "%s:", outname ? outname : name);
	return failed > 0;
}

int
main(int argc, char *argv[])
{
	char *patchname = NULL, *outname = NULL, *dir = NULL;
	FILE *fp = stdin;
	int i, k, ret = 0, any = 0;

	/* the one long option people use */
	for (i = k = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--dry-run"))
			dry = 1;
		else
			argv[k++] = argv[i];
	}
	argc = k;
	argv[argc] = NULL;

	ARGBEGIN {
	case 'E':
		empties = 1;
		break;
	case 'F':
		fuzzmax = enstrtonum(2, EARGF(usage()), 0, 100);
		break;
	case 'N':
		forward = 1;
		break;
	case 'R':
		reverse = 1;
		break;
	case 'd':
		dir = EARGF(usage());
		break;
	case 'i':
		patchname = EARGF(usage());
		break;
	case 'o':
		outname = EARGF(usage());
		break;
	case 'p':
		strip = enstrtonum(2, EARGF(usage()), 0, 100);
		break;
	case 's':
		quiet = 1;
		break;
	case 'u':
		break;
	default:
		usage();
	} ARGEND

	if (argc > 2)
		usage();
	if (argc == 2)
		patchname = argv[1];
	if (patchname && strcmp(patchname, "-") && !(fp = fopen(patchname, "rb")))
		enprintf(2, "%s:", patchname);
	readall(fp, patchname ? patchname : "<stdin>", &in);
	if (dir && chdir(dir) < 0)
		enprintf(2, "%s:", dir);
	while (at < in.n) {
		if (starts(at, "--- ") && starts(at + 1, "+++ ") && starts(at + 2, "@@ -")) {
			ret |= one(argc ? argv[0] : NULL, outname);
			any = 1;
		} else {
			at++;
		}
	}
	if (!any)
		enprintf(2, "there is no unified diff in the patch\n");
	return ret | fshut(stdout, "<stdout>");
}
