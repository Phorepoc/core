/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * start.c -- vim's real main() (vim/src/main.c is built with main = phe_tool_main): the parent's environment and the
 * shell's directory, as every pheproc tool (../pheproc/phe_start.h). Also term_set_winsize(): term.c has it only
 * with a termcap library (HAVE_TGETENT); a phetty terminal's size is set by its owner, not by escape codes.
 */
#undef main
#include "../pheproc/phe_start.h"

void term_set_winsize(int height, int width)
{
	(void)height;
	(void)width;
}

#include <sys/utsname.h>
#include <string.h>
int phe_vim_uname(struct utsname *u)
{
	memset(u, 0, sizeof *u);
	strcpy(u->sysname, "Phorepoc");
	strcpy(u->nodename, "localhost");
	strcpy(u->machine, "arm");
	return 0;
}
