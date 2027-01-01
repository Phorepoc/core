/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * host_spawn.c -- phe_spawn() for the host test (run.sh): the parts of ../port/phe_spawn.c that matter to zsh on a system
 * with a real posix_spawn(). A program without a folder in its name ("zsh": the subshell) is this very program.
 */
#include <signal.h>
#include <spawn.h>
#include <string.h>
#include <sys/types.h>
#include "../port/phe_script.c"

int phe_spawn(pid_t *pid, const char *path, char *const argv[], char *const envp[], posix_spawn_file_actions_t *fa, int in, int out)
{
	if (in > 0)
		posix_spawn_file_actions_adddup2(fa, in, 0);
	if (out > 0)
		posix_spawn_file_actions_adddup2(fa, out, 1);
	if (in >= 10)
		posix_spawn_file_actions_addclose(fa, in);
	if (out >= 10 && out != in)
		posix_spawn_file_actions_addclose(fa, out);
	{
		char **script;
		int r;

		if (phe_script(path, argv, &script) == 0) {
			argv = script;
			path = script[0];
		}
		r = posix_spawnp(pid, strcmp(path, "zsh") ? path : "/proc/self/exe", fa, 0, argv, envp);
		return r;
	}
}

void phe_debug(const char *fmt, int a, int b)
{
	(void)fmt; (void)a; (void)b;
}

int phe_child_pending(pid_t pid)
{
	return kill(pid, 0) >= 0;
}

int phe_background;	/* ../port/phe_tty.cpp */
