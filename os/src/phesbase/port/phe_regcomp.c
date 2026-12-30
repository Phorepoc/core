/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_regcomp.c -- regcomp() that knows what people type on Linux. The P.I.P.S. library follows POSIX to the letter: a
 * basic regular expression has no \| \+ \?, and \w \< \> exist in neither kind. Such a pattern matched nothing at all
 * and said nothing. Here it is rewritten into the extended kind the library does have; every other pattern goes through
 * as it is. A pattern with a back reference (\1) stays basic, since the library has those only there.
 */
#include <sys/types.h>
#undef regcomp			/* phe_sbase.h, force-included, renames the callers' */
#include <regex.h>
#include <stdlib.h>
#include <string.h>

int phe_regcomp(regex_t *preg, const char *pattern, int cflags);

/* the end of the bracket expression that starts at p ('['), or its last character when it is never closed */
static const char *bracket_end(const char *p)
{
	const char *q = p + 1;

	if (*q == '^')
		q++;
	if (*q == ']')
		q++;
	while (*q && *q != ']') {
		if (*q == '[' && (q[1] == ':' || q[1] == '.' || q[1] == '=')) {
			char kind = q[1];

			for (q += 2; *q && !(*q == kind && q[1] == ']'); q++)
				;
			if (*q)
				q++;
		}
		if (*q)
			q++;
	}
	return *q ? q : q - 1;
}

/* does the pattern need rewriting? */
static int needs_rewrite(const char *p, int extended)
{
	int found = 0;

	for (; *p; p++) {
		if (*p == '[')
			p = bracket_end(p);
		else if (*p == '\\' && p[1]) {
			p++;
			if (!extended && *p >= '1' && *p <= '9')
				return 0;
			if (strchr("wW<>", *p) || (!extended && strchr("|+?", *p)))
				found = 1;
		}
	}
	return found;
}

static char *put(char *out, const char *text)
{
	size_t n = strlen(text);

	memcpy(out, text, n);
	return out + n;
}

static char *rewrite(const char *p, int extended)
{
	/* the longest replacement is that of \W: 13 characters for 2 */
	char *text = malloc(strlen(p) * 7 + 1), *out = text;
	int start = 1;			/* at the start of an alternative: '*' is a character there, '^' an anchor */

	if (!text)
		return 0;
	for (; *p; p++) {
		int was_start = start;

		start = 0;
		if (*p == '[') {
			const char *end = bracket_end(p);

			memcpy(out, p, end - p + 1);
			out += end - p + 1;
			p = end;
		} else if (*p == '\\' && p[1]) {
			p++;
			if (*p == 'w')
				out = put(out, "[[:alnum:]_]");
			else if (*p == 'W')
				out = put(out, "[^[:alnum:]_]");
			else if (*p == '<')
				out = put(out, "[[:<:]]");
			else if (*p == '>')
				out = put(out, "[[:>:]]");
			else if (!extended && strchr("(){}|+?", *p)) {
				if ((*p == '+' || *p == '?') && was_start)
					*out++ = '\\';		/* nothing to repeat: the character itself */
				*out++ = *p;
				start = *p == '(' || *p == '|';
			} else {
				*out++ = '\\';
				*out++ = *p;
			}
		} else if (extended)
			*out++ = *p;
		else if (strchr("(){}|+?", *p) || (*p == '*' && was_start)) {
			*out++ = '\\';
			*out++ = *p;
		} else if (*p == '^') {
			if (!was_start)
				*out++ = '\\';
			*out++ = *p;
			start = was_start;
		} else if (*p == '$') {
			if (p[1] && !(p[1] == '\\' && (p[2] == ')' || p[2] == '|')))
				*out++ = '\\';
			*out++ = *p;
		} else
			*out++ = *p;
	}
	*out = 0;
	return text;
}

int phe_regcomp(regex_t *preg, const char *pattern, int cflags)
{
	int extended = (cflags & REG_EXTENDED) != 0, r;
	char *text;

	if (!needs_rewrite(pattern, extended))
		return regcomp(preg, pattern, cflags);
	text = rewrite(pattern, extended);
	if (!text)
		return REG_ESPACE;
	r = regcomp(preg, text, cflags | REG_EXTENDED);
	free(text);
	return r;
}
