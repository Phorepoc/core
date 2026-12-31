// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* watch.c -- watch [-t] [-n seconds] command [argument...]: runs the command again and again, each time on a cleared
 * screen, until Ctrl-C. A command with characters of the shell in it (| ; > * ...) goes through sh. -t = no title line. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "util.h"

static void
usage(void)
{
	eprintf("usage: %s [-t] [-n seconds] command [argument ...]\n", argv0);
}

int
main(int argc, char *argv[])
{
	struct timespec nap;
	double seconds = 2;
	char line[1024], when[32], *shell[4], **run = argv;
	time_t t;
	pid_t pid;
	int title = 1, st, i;

	ARGBEGIN {
	case 'n':
		seconds = estrtod(EARGF(usage()));
		LIMIT(seconds, 0.1, 86400);
		break;
	case 't':
		title = 0;
		break;
	default:
		usage();
	} ARGEND

	if (!argc)
		usage();
	line[0] = 0;
	for (i = 0; i < argc; i++)
		if ((i && strlcat(line, " ", sizeof(line)) >= sizeof(line)) || strlcat(line, argv[i], sizeof(line)) >= sizeof(line))
			eprintf("the command is too long\n");
	run = argv;
	if (strpbrk(line, "|&;<>()$`\\\"'*?[]#~=%{}") || (argc == 1 && strchr(line, ' '))) {
		shell[0] = "sh";
		shell[1] = "-c";
		shell[2] = line;
		shell[3] = NULL;
		run = shell;
	}
	nap.tv_sec = (time_t)seconds;
	nap.tv_nsec = (long)((seconds - nap.tv_sec) * 1e9);

	for (;;) {
		fputs("\033[H\033[2J", stdout);
		if (title) {
			t = time(NULL);
			strftime(when, sizeof(when), "%H:%M:%S", localtime(&t));
			printf("Every %gs: %s   %s\n\n", seconds, line, when);
		}
		fflush(stdout);
		pid = fork();
		if (!pid) {
			execvp(run[0], run);
			_exit(127);
		}
		if (pid < 0)
			eprintf("%s:", run[0]);
		while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
			;
		nanosleep(&nap, NULL);
	}
}
