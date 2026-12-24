// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_dropbear.h -- force-included (registry flags) into every file: what dropbear and LibTom expect of a POSIX
// libc that the P.I.P.S. headers do not give the same way (dropbear/ stays upstream).
#ifndef PHE_DROPBEAR_H
#define PHE_DROPBEAR_H
#ifndef __ASSEMBLER__
#include <sys/types.h>
#include <sys/time.h>
#include <sys/select.h>   /* fd_set: Linux pulls it in through sys/types.h, P.I.P.S. does not */
#include <signal.h>
#include <unistd.h>
/* P.I.P.S. does not declare it: without this a 64-bit build cuts the returned pointer to 32 bits */
char *getpass(const char *prompt);
/* signal() fails for the signals P.I.P.S. does not have (SIGPIPE, SIGWINCH); dropbear ends on that error. select() stands in for SIGWINCH:
 * see phe_dropbear.c */
void (*phe_signal(int sig, void (*handler)(int)))(int);
int phe_select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *t);
/* one user, no groups: dropbear asks for exactly this answer before it runs with DROPBEAR_SVR_MULTIUSER 0 */
int phe_getgroups(int n, gid_t *list);
#define getgroups(aN, aList) phe_getgroups(aN, aList)
#define signal(aSig, aHandler) phe_signal(aSig, aHandler)
#define select(aN, aR, aW, aE, aT) phe_select(aN, aR, aW, aE, aT)
#endif
#endif
