/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_start.h -- include LAST-BUT-ONE in a pheproc C tool (before its main): a P.I.P.S. process gets its parent's
 * environment only in main()'s envp and starts in its own private folder. This puts envp into environ and changes to
 * the shell's directory (PHE_CWD, else $PWD), as ../phesbase/port/phe_sbase.c does for sbase, so relative names
 * mean what they mean in the shell. The tool's main() becomes phe_tool_main().
 */
#ifndef PHE_START_H
#define PHE_START_H
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int phe_tool_main(int argc, char **argv);

int main(int argc, char **argv, char **envp)
{
	const char *cwd;
	for (int i = 0; envp && envp[i]; i++) {
		const char *eq = strchr(envp[i], '=');
		char *name;
		if (!eq || eq == envp[i] || !(name = (char *)malloc(eq - envp[i] + 1)))
			continue;
		memcpy(name, envp[i], eq - envp[i]);
		name[eq - envp[i]] = 0;
		setenv(name, eq + 1, 1);
		free(name);
	}
	cwd = getenv("PHE_CWD");
	if (!cwd || !*cwd)
		cwd = getenv("PWD");
	if (cwd && *cwd)
		chdir(cwd);
#ifdef PHE_START_HOOK
	PHE_START_HOOK
#endif
	return phe_tool_main(argc, argv);
}
#define main phe_tool_main
#endif
