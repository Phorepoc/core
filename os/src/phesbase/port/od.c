// Copyright The Phorepoc Authors
// SPDX-License-Identifier: MIT

/* od.c -- sbase's od (MIT, see ../sbase/LICENSE) with types that have a size ("-tx1" was an error there), -c and -w, negative numbers,
 * "*" for lines that repeat, and the columns that POSIX describes and GNU od prints. */
#include <ctype.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "queue.h"
#include "util.h"

struct type {
	unsigned char     format;
	unsigned int      len;
	int               text;		/* "z": the bytes as text behind the numbers */
	TAILQ_ENTRY(type) entry;
};

static TAILQ_HEAD(head, type) head = TAILQ_HEAD_INITIALIZER(head);
static unsigned char addr_format = 'o';
static off_t skip = 0;
static off_t max = -1;
static size_t linelen = 1;
static int big_endian;
static int all;			/* -v: repeated lines too */
static size_t block;		/* lcm of the sizes, and what the widest type needs for it */
static size_t blockwidth;

static void
printaddress(off_t addr)
{
	if (addr_format == 'x')
		printf("%06jx", (intmax_t)addr);
	else if (addr_format == 'd')
		printf("%07jd", (intmax_t)addr);
	else if (addr_format == 'o')
		printf("%07jo", (intmax_t)addr);
}

/* the digits of the biggest number of a type */
static int
digits(unsigned char format, size_t len)
{
	switch (format) {
	case 'x': return 2 * len;
	case 'o': return (8 * len + 2) / 3;
	case 'u': return len == 1 ? 3 : len == 2 ? 5 : len == 4 ? 10 : 20;
	case 'd': return len == 1 ? 4 : len == 2 ? 6 : len == 4 ? 11 : 20;
	}
	return 3;
}

static void
printchunk(const unsigned char *s, unsigned char format, size_t len, int width)
{
	unsigned long long res = 0;
	size_t i;
	unsigned char c;
	char num[32];

	const char *namedict[] = {
		"nul", "soh", "stx", "etx", "eot", "enq", "ack",
		"bel", "bs",  "ht",  "nl",  "vt",  "ff",  "cr",
		"so",  "si",  "dle", "dc1", "dc2", "dc3", "dc4",
		"nak", "syn", "etb", "can", "em",  "sub", "esc",
		"fs",  "gs",  "rs",  "us",  "sp",
	};
	const char *escdict[] = {
		['\0'] = "\\0", ['\a'] = "\\a",
		['\b'] = "\\b", ['\t'] = "\\t",
		['\n'] = "\\n", ['\v'] = "\\v",
		['\f'] = "\\f", ['\r'] = "\\r",
	};

	switch (format) {
	case 'a':
		c = *s & ~128; /* clear high bit as required by standard */
		if (c < LEN(namedict) || c == 127) {
			printf("%*s", width, (c == 127) ? "del" : namedict[c]);
		} else {
			printf("%*c", width, c);
		}
		break;
	case 'c':
		if (*s < LEN(escdict) && escdict[*s]) {
			printf("%*s", width, escdict[*s]);
		} else if (*s > 126 || *s < 32) {
			snprintf(num, sizeof(num), "%03o", *s);
			printf("%*s", width, num);
		} else {
			printf("%*c", width, *s);
		}
		break;
	default:
		for (i = 0; i < len; i++)
			res = res << 8 | s[big_endian ? i : len - 1 - i];
		if (format == 'd') {
			if (len < sizeof(res) && (res >> (8 * len - 1)) & 1)
				res |= ~0ULL << (8 * len);
			printf("%*lld", width, (long long)res);
		} else if (format == 'u') {
			printf("%*llu", width, res);
		} else {
			snprintf(num, sizeof(num), format == 'x' ? "%0*llx" : "%0*llo", digits(format, len), res);
			printf("%*s", width, num);
		}
	}
}

static void
printline(const unsigned char *line, size_t len, off_t addr)
{
	static unsigned char *last;
	static int same;
	struct type *t;
	size_t i, n, k, pad, left, next, used;
	unsigned char tmp[8];

	if (len == linelen && !all) {
		if (last && !memcmp(last, line, len)) {
			if (!same)
				puts("*");
			same = 1;
			return;
		}
		if (!last)
			last = emalloc(linelen);
		memcpy(last, line, len);
	}
	same = 0;
	printaddress(addr);
	if (!len) {
		if (addr_format != 'n')
			fputc('\n', stdout);
		return;
	}
	TAILQ_FOREACH(t, &head, entry) {
		if (t != TAILQ_FIRST(&head) && addr_format != 'n')
			printf("%*s", addr_format == 'x' ? 6 : 7, "");
		n = block / t->len;			/* the types stand under each other, block by block */
		pad = blockwidth - n * digits(t->format, t->len);
		for (i = k = used = 0, left = pad; i < len; i += t->len) {
			next = pad * (n - 1 - k) / n;
			memset(tmp, 0, sizeof(tmp));
			memcpy(tmp, line + i, MIN(len - i, t->len));
			printchunk(tmp, t->format, t->len, digits(t->format, t->len) + (int)(left - next));
			used += digits(t->format, t->len) + left - next;
			left = next;
			if (++k == n) {
				k = 0;
				left = pad;
			}
		}
		if (t->text) {
			printf("%*s  >", (int)(linelen / block * blockwidth - used), "");
			for (i = 0; i < len; i++)
				putchar(line[i] < 32 || line[i] > 126 ? '.' : line[i]);
			putchar('<');
		}
		fputc('\n', stdout);
	}
}

static int
od(int fd, char *fname, int last)
{
	static unsigned char *line;
	static size_t lineoff;
	static off_t addr;
	unsigned char buf[BUFSIZ];
	size_t i, size = sizeof(buf);
	ssize_t n;

	while (skip - addr > 0) {
		n = read(fd, buf, MIN(skip - addr, sizeof(buf)));
		if (n < 0)
			weprintf("read %s:", fname);
		if (n <= 0)
			return n;
		addr += n;
	}
	if (!line)
		line = emalloc(linelen);

	for (;;) {
		if (max >= 0)
			size = MIN(max - (addr - skip), size);
		if ((n = read(fd, buf, size)) <= 0)
			break;
		for (i = 0; i < n; i++, addr++) {
			line[lineoff++] = buf[i];
			if (lineoff == linelen) {
				printline(line, lineoff, addr - lineoff + 1);
				lineoff = 0;
			}
		}
	}
	if (n < 0) {
		weprintf("read %s:", fname);
		return n;
	}
	if (lineoff && last)
		printline(line, lineoff, addr - lineoff);
	if (last)
		printline((unsigned char *)"", 0, addr);
	return 0;
}

static int
lcm(unsigned int a, unsigned int b)
{
	unsigned int c, d, e;

	for (c = a, d = b; c ;) {
		e = c;
		c = d % c;
		d = e;
	}

	return a / d * b;
}

static void
addtype(char format, int len, int text)
{
	struct type *t;

	t = emalloc(sizeof(*t));
	t->format = format;
	t->len = len;
	t->text = text;
	TAILQ_INSERT_TAIL(&head, t, entry);
}

static void
usage(void)
{
	eprintf("usage: %s [-bcdosvx] [-A addressformat] [-E | -e] [-j skip] [-N count] "
	        "[-t outputformat] [-w width] [file ...]\n", argv0);
}

int
main(int argc, char *argv[])
{
	int fd;
	struct type *t;
	int ret = 0, len, width = 0;
	char format;
	size_t w;
	char *s;

	big_endian = (*(uint16_t *)"\0\xff" == 0xff);

	ARGBEGIN {
	case 'A':
		s = EARGF(usage());
		if (strlen(s) != 1 || !strchr("doxn", s[0]))
			usage();
		addr_format = s[0];
		break;
	case 'b':
		addtype('o', 1, 0);
		break;
	case 'c':
		addtype('c', 1, 0);
		break;
	case 'd':
		addtype('u', 2, 0);
		break;
	case 'E':
	case 'e':
		big_endian = (ARGC() == 'E');
		break;
	case 'j':
		if ((skip = parseoffset(EARGF(usage()))) < 0)
			usage();
		break;
	case 'N':
		if ((max = parseoffset(EARGF(usage()))) < 0)
			usage();
		break;
	case 'o':
		addtype('o', 2, 0);
		break;
	case 's':
		addtype('d', 2, 0);
		break;
	case 't':
		s = EARGF(usage());
		for (; *s; s++) {
			switch (*s) {
			case 'a':
			case 'c':
				addtype(*s, 1, s[1] == 'z');
				s += s[1] == 'z';
				break;
			case 'd':
			case 'o':
			case 'u':
			case 'x':
				len = sizeof(int);
				if (isdigit((unsigned char)s[1])) {
					len = s[1] - '0';
					if (isdigit((unsigned char)s[2]) || (len != 1 && len != 2 && len != 4 && len != 8))
						usage();
				} else if (s[1] == 'C')
					len = sizeof(char);
				else if (s[1] == 'S')
					len = sizeof(short);
				else if (s[1] == 'L')
					len = sizeof(long);
				format = *s;
				if (s[1] && strchr("1248CSIL", s[1]))
					s++;
				addtype(format, len, s[1] == 'z');
				s += s[1] == 'z';
				break;
			default:
				usage();
			}
		}
		break;
	case 'v':
		all = 1;
		break;
	case 'w':
		if ((width = parseoffset(EARGF(usage()))) <= 0)
			usage();
		break;
	case 'x':
		addtype('x', 2, 0);
		break;
	default:
		usage();
	} ARGEND

	if (TAILQ_EMPTY(&head))
		addtype('o', 2, 0);
	TAILQ_FOREACH(t, &head, entry)
		linelen = lcm(linelen, t->len);
	block = linelen;
	TAILQ_FOREACH(t, &head, entry) {
		w = block / t->len * (digits(t->format, t->len) + 1);
		blockwidth = MAX(blockwidth, w);
	}
	/* line length is lcm of type lengths and >= 16 by doubling */
	if (width && width % block == 0)
		linelen = width;
	else if (width)
		eprintf("invalid width: %d\n", width);
	while (!width && linelen < 16)
		linelen *= 2;

	if (!argc) {
		if (od(0, "<stdin>", 1) < 0)
			ret = 1;
	} else {
		for (; *argv; argc--, argv++) {
			if (!strcmp(*argv, "-")) {
				*argv = "<stdin>";
				fd = 0;
			} else if ((fd = open(*argv, O_RDONLY)) < 0) {
				weprintf("open %s:", *argv);
				ret = 1;
				continue;
			}
			if (od(fd, *argv, (!*(argv + 1))) < 0)
				ret = 1;
			if (fd != 0)
				close(fd);
		}
	}

	ret |= fshut(stdout, "<stdout>") | fshut(stderr, "<stderr>");

	return ret;
}
