/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * start.c -- awk's real main() (awk/main.c is built with main = phe_tool_main): the parent's environment and the
 * shell's directory, as every pheproc tool (../pheproc/phe_start.h). awk/main.c reads `extern char **environ`; the
 * P.I.P.S. libc has none (unistd.h: environ = *__environ()), so this file defines it from the libc's own.
 */
#undef main
static void phe_set_environ(void);
#define PHE_START_HOOK phe_set_environ();
#include "../pheproc/phe_start.h"
#undef environ
char **environ;
static void phe_set_environ(void)
{
	environ = *__environ();
}
