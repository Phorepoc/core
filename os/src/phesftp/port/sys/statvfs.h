/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */

/* sys/statvfs.h -- the C library has none: what the SFTP server tells about a drive (phe_sftp.c fills it in). */
#ifndef PHE_STATVFS_H
#define PHE_STATVFS_H
struct statvfs { unsigned long f_bsize, f_frsize; unsigned long long f_blocks, f_bfree, f_bavail, f_files, f_ffree, f_favail; unsigned long f_fsid, f_flag, f_namemax; };
#define ST_RDONLY	1
#define ST_NOSUID	2
#endif
