// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

/* timeout.c -- timeout [-s signal] duration[smhd] command [argument...]: ends the command when it still runs after that
 * time. Exit status: the command's own, 124 when the time was up, 126/127 when it could not be started. The command is
 * ended by the kill program, which carries the right to do it. */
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
	eprintf("usage: %s [-s signal] duration[s|m|h|d] command [argument ...]\n", argv0);
}

static double
interval(const char *s)
{
	char *end;
	double v = strtod(s, &end);

	if (end == s || !(v >= 0) || v > 1e9)
		enprintf(125, "invalid time: %s\n", s);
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
		enprintf(125, "invalid time: %s\n", s);
	return v;
}

static double
now(void)
{
	struct timespec t;

	if (clock_gettime(CLOCK_MONOTONIC, &t) < 0)
		return time(NULL);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static pid_t
start(char *argv[])
{
	pid_t pid = fork();

	if (!pid) {
		execvp(argv[0], argv);
		_exit(errno == ENOENT ? 127 : 126);
	}
	return pid;
}

int
main(int argc, char *argv[])
{
	struct timespec nap = { 0, 20 * 1000 * 1000 };
	char *sig = "TERM", number[24], *kill[5];
	double end, limit;
	pid_t pid, killer;
	int st, r;

	ARGBEGIN {
	case 's':
		sig = EARGF(usage());
		break;
	default:
		usage();
	} ARGEND

	if (argc < 2)
		usage();
	limit = interval(argv[0]);
	if ((pid = start(argv + 1)) < 0) {
		weprintf("%s:", argv[1]);
		return errno == ENOENT ? 127 : 126;
	}
	end = now() + limit;
	/* no time at all = no limit, as on Linux */
	while ((r = waitpid(pid, &st, limit > 0 ? WNOHANG : 0)) <= 0) {
		if (r < 0 && errno != EINTR)
			enprintf(125, "waitpid:");
		if (limit > 0 && now() >= end)
			break;
		if (!r)
			nanosleep(&nap, NULL);
	}
	if (r > 0)
		return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);

	snprintf(number, sizeof(number), "%ld", (long)pid);
	kill[0] = "kill";
	kill[1] = "-s";
	kill[2] = sig;
	kill[3] = number;
	kill[4] = NULL;
	if ((killer = start(kill)) < 0)
		enprintf(125, "kill:");
	while (waitpid(killer, &st, 0) < 0 && errno == EINTR)
		;
	while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
		;
	return 124;
}
