/* See LICENSE file for copyright and license details. */
#include <errno.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "util.h"

static void
usage(void)
{
	eprintf("usage: %s num[s|m|h|d] ...\n", argv0);
}

/* a decimal fraction and a unit, as other systems take them */
static double
interval(const char *s)
{
	char *end;
	double v = strtod(s, &end);

	if (end == s || !(v >= 0) || v > 1e9)
		eprintf("invalid time: %s\n", s);
	switch (*end) {
	case 'd':
		v *= 24; /* fallthrough */
	case 'h':
		v *= 60; /* fallthrough */
	case 'm':
		v *= 60; /* fallthrough */
	case 's':
		end++;
	}
	if (*end)
		eprintf("invalid time: %s\n", s);
	return v;
}

int
main(int argc, char *argv[])
{
	struct timespec t;
	double seconds = 0, part;

	ARGBEGIN {
	default:
		usage();
	} ARGEND

	if (argc < 1)
		usage();
	for (; *argv; argv++)
		seconds += interval(*argv);

	/* in pieces: a single one would not fit every timer */
	while (seconds > 0) {
		part = seconds > 1000 ? 1000 : seconds;
		seconds -= part;
		t.tv_sec = (time_t)part;
		t.tv_nsec = (long)((part - t.tv_sec) * 1e9);
		while (nanosleep(&t, &t) < 0 && errno == EINTR)
			;
	}

	return 0;
}
