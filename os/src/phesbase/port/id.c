// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* id.c -- id [-u | -g | -G] [-n]: the user and group a program runs as, as the C library knows them. */
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "util.h"

static void
usage(void)
{
	eprintf("usage: %s [-u | -g | -G] [-n]\n", argv0);
}

int
main(int argc, char *argv[])
{
	unsigned long uid = geteuid(), gid = getegid();
	struct passwd *pw = getpwuid(geteuid());
	struct group *gr = getgrgid(getegid());
	const char *user = pw ? pw->pw_name : NULL, *group = gr ? gr->gr_name : NULL;
	int which = 0, names = 0;

	ARGBEGIN {
	case 'u':
	case 'g':
	case 'G':
		if (which)
			usage();
		which = ARGC();
		break;
	case 'n':
		names = 1;
		break;
	default:
		usage();
	} ARGEND
	if (argc || (names && !which))
		usage();

	if (which) {
		const char *name = which == 'u' ? user : group;

		if (names && name)
			puts(name);
		else
			printf("%lu\n", which == 'u' ? uid : gid);
		if (names && !name) {
			weprintf("no name for it\n");
			return 1;
		}
	} else {
		printf("uid=%lu", uid);
		if (user)
			printf("(%s)", user);
		printf(" gid=%lu", gid);
		if (group)
			printf("(%s)", group);
		putchar('\n');
	}
	return fshut(stdout, "<stdout>");
}
