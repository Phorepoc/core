/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_script.h -- the command line that runs a script (phe_script.c).
 */
#ifndef PHE_SCRIPT_H
#define PHE_SCRIPT_H

/* 0 = name is a script and *out its interpreter's call with argv[1..] (out[0] = the program; the caller frees the array, its few
 * strings stay); else ENOENT (there is no such file) or ENOEXEC (it is no text) */
int phe_script(const char *name, char *const argv[], char ***out);

/* the interpreter of the last script, 0 = the last name was none: for the message when there is no such program */
extern const char *phe_script_interp;

#endif
