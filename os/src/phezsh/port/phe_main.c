/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_main.c -- zsh's main() (in place of Src/main.c): a start/exit line on the debug log ("[zsh] ..."), then zsh.
 * A P.I.P.S. process starts in its private folder (Z:\Private\<uid>: read only, usually missing), where "/" is the
 * ROM drive: a shell started without a directory from its parent (PHE_CWD, phe_spawn) starts on C:, so "/tmp" is
 * C:\tmp for zsh and for every program it starts. The environment a parent gave posix_spawn arrives in main()'s envp
 * only (P.I.P.S. leaves environ alone): it goes into environ here, so zsh imports it.
 */
#include "zsh.mdh"

void phe_debug(const char *fmt, int a, int b);

int main(int argc, char **argv, char **envp)
{
	int r, i;
	const char *cwd;

	for (i = 0; envp && envp[i]; i++) {
		const char *eq = strchr(envp[i], '=');
		char *name;
		if (!eq || eq == envp[i] || !(name = malloc(eq - envp[i] + 1)))
			continue;
		memcpy(name, envp[i], eq - envp[i]);
		name[eq - envp[i]] = 0;
		setenv(name, eq + 1, 1);
		free(name);
	}
	cwd = getenv("PHE_CWD");

	phe_debug("[zsh] start, %d arg(s), pid %d", argc, (int)getpid());
	if (!cwd || !*cwd || chdir(cwd) < 0)
		chdir("C:\\");
	r = zsh_main(argc, argv);
	phe_debug("[zsh] main returned %d (pid %d)", r, (int)getpid());
	return r;
}
