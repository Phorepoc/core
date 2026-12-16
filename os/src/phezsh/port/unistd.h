/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
 *
 * unistd.h -- the libc header, minus its getopt globals: P.I.P.S. defines optarg/optind/... as macros (thread-local
 * accessors), which break zsh, a program with its own local variables of those names and no getopt() calls. */
#include_next <unistd.h>
#undef optarg
#undef optind
#undef opterr
#undef optopt

/* getcwd in the Unix tree (/tmp, /mnt/e/...): port/phe_paths.c */
char *phe_getcwd(char *, size_t);
#define getcwd phe_getcwd
/* gethostname: P.I.P.S. starts the default network connection and waits for it (~60 s on a fresh boot), then fails without one, leaving the buffer
 * as it was (zsh never checks: %m in the prompt printed 260 bytes of heap garbage). port/phe_paths.c */
int phe_gethostname(char *, size_t);
#define gethostname phe_gethostname
/* kill: P.I.P.S. reaches only its own children; any other process (SysAp, an app, a server) by its kernel id
 * through ../pheproc/phekill.cpp (port/phe_compat.c) */
#include <sys/types.h>
int phe_kill(pid_t, int);
#define kill phe_kill
/* uname: the libc one asks gethostname for the node name (above: a network connection); port/phe_uname.cpp */
struct utsname;
int phe_uname(struct utsname *);
#define uname phe_uname
/* /bin/<name> and /usr/bin/<name> = the programs the loader knows (sys\bin is closed to us): port/phe_bin.cpp.
 * Function-like, so struct stat keeps its name. */
struct stat;
#ifdef __cplusplus
extern "C" {
#endif
int phe_stat(const char *, struct stat *);
int phe_lstat(const char *, struct stat *);
int phe_access(const char *, int);
#ifdef __cplusplus
}
#endif
#define stat(p, b) phe_stat(p, b)
#define lstat(p, b) phe_lstat(p, b)
#define access(p, m) phe_access(p, m)
/* opendir("/bin"): the shell's programs (port/phe_bin.cpp); every other directory goes to the libc. dirent.h first,
 * so its own declarations keep their names. */
#include <dirent.h>
#ifdef __cplusplus
extern "C" {
#endif
DIR *phe_opendir(const char *);
struct dirent *phe_readdir(DIR *);
int phe_closedir(DIR *);
#ifdef __cplusplus
}
#endif
#define opendir(p) phe_opendir(p)
#define readdir(d) phe_readdir(d)
#define closedir(d) phe_closedir(d)
