// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_sftp.h -- force-included (-include) into every file of the SFTP server: what the command line tools get (../../phesbase/port/phe_sbase.h)
// and names with a drive. The C library knows drive E: as /mnt/e and C: as the root. People also write e:/music, and a client puts the folder
// it is in before such a name (/data/e:/music), because it does not begin with a slash: phe_path() makes /mnt/e/music of both.
#ifndef PHE_SFTP_H
#define PHE_SFTP_H
#include "phe_sbase.h"
#include <sys/statvfs.h>
#include <poll.h>
#include <sys/types.h>
#include <netinet/in.h>
#include <resolv.h>
#include <grp.h>
#include <pwd.h>

#ifdef __cplusplus
extern "C" {
#endif
const char *phe_path(const char *name);		// good until the second next call
int phe_link(const char *from, const char *to);
int phe_statvfs(const char *path, struct statvfs *st);
int phe_fstatvfs(int fd, struct statvfs *st);
#ifdef __cplusplus
}
#endif

#undef b64_ntop		// openssh/openbsd-compat has its own
#undef b64_pton
#undef lstat
#define stat(p, s)		stat(phe_path(p), s)
#define lstat(p, s)		phe_lstat(phe_path(p), s)
#define open(p, ...)		open(phe_path(p), __VA_ARGS__)
#define opendir(p)		opendir(phe_path(p))
#define mkdir(p, m)		mkdir(phe_path(p), m)
#define rmdir(p)		rmdir(phe_path(p))
#define unlink(p)		unlink(phe_path(p))
#define rename(a, b)		rename(phe_path(a), phe_path(b))
#define link(a, b)		phe_link(a, b)		// the C library has files that point to another one, no second names of a file
#define symlink(a, b)		symlink(a, phe_path(b))
#define readlink(p, b, n)	readlink(phe_path(p), b, n)
#define truncate(p, n)		truncate(phe_path(p), n)
#define chmod(p, m)		chmod(phe_path(p), m)
#define chown(p, u, g)		chown(phe_path(p), u, g)
#define utimes(p, t)		utimes(phe_path(p), t)
#define chdir(p)		chdir(phe_path(p))
#define statvfs(p, s)		phe_statvfs(phe_path(p), s)
#define fstatvfs(f, s)		phe_fstatvfs(f, s)
#endif
