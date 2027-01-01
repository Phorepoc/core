// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// syslog.h -- as far as openssh/log.c needs it: the one line it writes goes to the system log (phe_sftpfs.cpp)
#ifndef PHE_SFTP_SYSLOG_H
#define PHE_SFTP_SYSLOG_H
#include <sys/syslog.h>
void openlog(const char *name, int options, int facility);
void closelog(void);
#endif
