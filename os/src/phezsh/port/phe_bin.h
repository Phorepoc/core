/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * phe_bin.h -- /bin and /usr/bin answered by the loader (phe_bin.cpp): sys\bin is closed to programs without
 * AllFiles. Shared by zsh (port/phe_binwrap.cpp) and the sbase tools (../../phesbase/port/phe_sbase.c). */
#ifndef PHE_BIN_H
#define PHE_BIN_H
#include <sys/stat.h>
#ifdef __cplusplus
extern "C" {
#endif
int phe_bin_stat(const char *, struct stat *);		/* -2: not a /bin path */
int phe_bin_access(const char *, int);			/* -2: not a /bin path */
void phe_bin_populate(void);				/* C:\bin: the shell's programs as entries */
#ifdef __cplusplus
}
#endif
#endif
