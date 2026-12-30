/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_script.c -- a script that is started like a program. On Unix the kernel reads the "#!" line and starts the interpreter; the
 * loader of EKA2 only knows its own images, so "./build.sh" was not found. phe_script() turns the call into the interpreter's:
 *   ./build.sh a b   with "#!/bin/sh -e"   ->   zsh --emulate sh -e ./build.sh a b
 * An interpreter is named by its last part ("/usr/bin/awk" is awk: programs have no folders here), "env" is stepped over, sh is zsh
 * in its sh emulation, and bash is zsh itself. A text without "#!" is run by sh, as every shell does it.
 */
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "phe_script.h"

#define HEAD	256

static int read_head(const char *file, char *head)	/* its length, or -1 */
{
	struct stat st;
	int fd, n;

	if (!strncmp(file, "/bin/", 5) || !strncmp(file, "/usr/bin/", 9))
		return -1;			/* the programs' empty entries (phe_bin.cpp) */
	if (stat(file, &st) < 0 || !S_ISREG(st.st_mode) || (fd = open(file, O_RDONLY)) < 0)
		return -1;
	n = read(fd, head, HEAD - 1);
	close(fd);
	if (n < 0)
		return -1;
	head[n] = 0;
	return n;
}

/* the script behind a command name: the name itself when it has a folder, else the first text of that name in $PATH */
static char *find(const char *name, char *head, int *n)
{
	const char *p = getenv("PATH"), *e;
	char *file;

	if (strchr(name, '/')) {
		if ((*n = read_head(name, head)) < 0)
			return 0;
		return strdup(name);
	}
	for (; p; p = *e ? e + 1 : 0) {
		e = strchr(p, ':');
		if (!e)
			e = p + strlen(p);
		if (!(file = malloc(e - p + strlen(name) + 3)))
			return 0;
		memcpy(file, p, e - p);
		strcpy(file + (e - p), e == p ? "./" : "/");
		strcat(file, name);
		if ((*n = read_head(file, head)) >= 0)
			return file;
		free(file);
	}
	return 0;
}

/* a text, by zsh's own rule: no 0 byte before the end of a line with a small letter in it */
static int is_text(const char *head, int n)
{
	int i, letter = 0;

	if (!memchr(head, 0, n))
		return 1;
	for (i = 0; i < n && head[i]; i++) {
		if (islower((unsigned char)head[i]))
			letter = 1;
		if (letter && head[i] == '\n')
			return 1;
	}
	return 0;
}

const char *phe_script_interp;

int phe_script(const char *name, char *const argv[], char ***out)
{
	char head[HEAD], *file, *p, *interp = 0, *arg = 0, **a;
	int n, i, o = 0, argc = 0;

	phe_script_interp = 0;
	if (!*name || !(file = find(name, head, &n)))
		return ENOENT;
	if (n > 2 && head[0] == '#' && head[1] == '!') {
		p = head + 2;
		p[strcspn(p, "\r\n")] = 0;
		do {					/* "/usr/bin/env awk -f": once more for what env is given */
			p += strspn(p, " \t");
			interp = p;
			p += strcspn(p, " \t");
			if (*p)
				*p++ = 0;
			if (strrchr(interp, '/'))
				interp = strrchr(interp, '/') + 1;
		} while (!strcmp(interp, "env") && p[strspn(p, " \t")] && p[strspn(p, " \t")] != '-' && !strchr(p, '='));
		p += strspn(p, " \t");
		for (i = (int)strlen(p); i > 0 && (p[i - 1] == ' ' || p[i - 1] == '\t'); i--)
			p[i - 1] = 0;
		if (*p)
			arg = p;
	}
	if (!interp || !*interp) {
		if (!is_text(head, n)) {
			free(file);
			return ENOEXEC;
		}
		interp = "sh";
	}
	while (argv[argc])
		argc++;
	if (!(a = malloc((argc + 6) * sizeof *a))) {
		free(file);
		return ENOMEM;
	}
	phe_script_interp = strdup(interp);
	if (!strcmp(interp, "sh") || !strcmp(interp, "dash") || !strcmp(interp, "ash")) {
		a[o++] = "zsh";
		a[o++] = "--emulate";
		a[o++] = "sh";
	} else
		a[o++] = !strcmp(interp, "bash") ? "zsh" : (char *)phe_script_interp;
	if (arg)
		a[o++] = strdup(arg);
	else if (*file == '-' || *file == '+')
		a[o++] = "-";
	a[o++] = file;
	for (i = 1; i < argc; i++)
		a[o++] = argv[i];
	a[o] = 0;
	*out = a;
	return 0;
}
