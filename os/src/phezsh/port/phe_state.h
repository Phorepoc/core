/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_state.h -- the state of the shell for the zsh that takes the place of a forked subshell (phe_state.c).
 */
#ifndef PHE_STATE_H
#define PHE_STATE_H

/* the shell that starts a subshell: the subshell runs prog, or only the command of it that starts at beg; context as for
 * execode(), 0 = none of its own; pipes: 2 = its input is a pipe of the shell's, 4 = its output. The block belongs to the caller (phe_state_drop) */
char *phe_state_make(Eprog prog, Wordcode beg, const char *context, int pipes, int *len);
void phe_state_drop(char *block, int len);
void phe_state_send(int fd, const char *block, int len);

/* the subshell: init = the first thing zsh_main() does; run = the state taken over and the command run, 0 = this shell is
 * nobody's subshell */
void phe_state_init(void);
int phe_state_run(void);
extern int phe_state_forked;	/* the next command is the one this process was made for: do not start another for it */

#endif
