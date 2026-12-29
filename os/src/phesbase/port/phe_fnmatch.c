/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_fnmatch.c -- fnmatch(), which P.I.P.S. declares but does not have: for the sbase tools and scp.
 */
#include <string.h>
#ifndef FNM_NOMATCH
#define FNM_NOMATCH		1
#define FNM_NOESCAPE		0x01
#define FNM_PATHNAME		0x02
#define FNM_PERIOD		0x04
#endif

int phe_fnmatch(const char *pattern, const char *string, int flags);

/* ---- fnmatch (POSIX shell patterns: * ? [...] [!...], FNM_PATHNAME, FNM_PERIOD, FNM_NOESCAPE) ---- */
static int match_class(const char **pp, int c, int flags)
{
	const char *p = *pp;
	int neg = 0, ok = 0, first = 1;

	if (*p == '!' || *p == '^') {
		neg = 1;
		p++;
	}
	while (*p && (first || *p != ']')) {
		int lo, hi;
		first = 0;
		if (*p == '\\' && !(flags & FNM_NOESCAPE) && p[1])
			p++;
		lo = (unsigned char)*p++;
		hi = lo;
		if (*p == '-' && p[1] && p[1] != ']') {
			p++;
			if (*p == '\\' && !(flags & FNM_NOESCAPE) && p[1])
				p++;
			hi = (unsigned char)*p++;
		}
		if (c >= lo && c <= hi)
			ok = 1;
	}
	if (*p != ']')
		return -1;			/* no closing ]: the [ is literal */
	*pp = p + 1;
	return ok != neg;
}

static int fnm(const char *p, const char *s, int flags, int start)
{
	for (;;) {
		int c = (unsigned char)*s;
		switch (*p) {
		case 0:
			return c == 0 ? 0 : FNM_NOMATCH;
		case '?':
			if (!c || ((flags & FNM_PATHNAME) && c == '/') ||
			    ((flags & FNM_PERIOD) && c == '.' && start))
				return FNM_NOMATCH;
			p++;
			s++;
			break;
		case '*':
			while (*p == '*')
				p++;
			if ((flags & FNM_PERIOD) && c == '.' && start)
				return FNM_NOMATCH;
			for (;; s++) {
				if (!fnm(p, s, flags, 0))
					return 0;
				if (!*s || ((flags & FNM_PATHNAME) && *s == '/'))
					return FNM_NOMATCH;
			}
		case '[': {
			const char *q = p + 1;
			int r;
			if (!c || ((flags & FNM_PATHNAME) && c == '/') ||
			    ((flags & FNM_PERIOD) && c == '.' && start))
				return FNM_NOMATCH;
			r = match_class(&q, c, flags);
			if (r < 0) {
				if (c != '[')
					return FNM_NOMATCH;
				p++;
			} else if (!r) {
				return FNM_NOMATCH;
			} else {
				p = q;
			}
			s++;
			break;
		}
		case '\\':
			if (!(flags & FNM_NOESCAPE) && p[1])
				p++;
			/* fall through */
		default:
			if (*p != c)
				return FNM_NOMATCH;
			p++;
			s++;
			break;
		}
		start = (flags & FNM_PATHNAME) && s[-1] == '/';
	}
}

int phe_fnmatch(const char *pattern, const char *string, int flags)
{
	return fnm(pattern, string, flags, 1);
}
