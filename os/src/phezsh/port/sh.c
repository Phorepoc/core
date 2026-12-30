/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * sh.c -- "sh" for scripts, Makefiles and programs that ask for it: zsh in its sh emulation. zsh would choose that by the name it is
 * started with, but a program here has only its file name, so this small one starts it (execve: phe_spawn.c).
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv, char **envp)
{
	char **a = malloc((argc + 3) * sizeof *a);
	const char *cwd = 0;
	int i;

	for (i = 0; envp && envp[i]; i++)
		if (!strncmp(envp[i], "PHE_CWD=", 8))
			cwd = envp[i] + 8;
	if (cwd && *cwd)
		chdir(cwd);
	if (!a)
		return 127;
	a[0] = "zsh";
	a[1] = "--emulate";
	a[2] = "sh";
	for (i = 1; i < argc; i++)
		a[i + 2] = argv[i];
	a[argc + 2] = 0;
	phe_parent(envp);
	execve("zsh", a, envp);
	fprintf(stderr, "sh: %s\n", strerror(errno));
	return 127;
}
