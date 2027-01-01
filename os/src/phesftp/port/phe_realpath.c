// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_realpath.c -- OpenSSH's own realpath, unmodified, for names with a drive in them: they are brought into the form of the C library first.
#include <string.h>
#include <stdlib.h>
#define sftp_realpath upstream_realpath
#include "sftp-realpath.c"
#undef sftp_realpath

char *sftp_realpath(const char *path, char *resolved)
{
	return upstream_realpath(phe_path(path), resolved);
}
