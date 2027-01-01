// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// config.h -- what configure would find on Phorepoc: the P.I.P.S. libc (POSIX sockets, getaddrinfo, no fork, no pty,
// no utmp/lastlog/syslog/PAM/zlib). Written by hand: the build never runs configure.
#ifndef PHE_DROPBEAR_CONFIG_H
#define PHE_DROPBEAR_CONFIG_H
#define BUNDLED_LIBTOM 1
#define DISABLE_ZLIB 1
#define DISABLE_PAM 1
#define DISABLE_LASTLOG 1
#define DISABLE_UTMP 1
#define DISABLE_UTMPX 1
#define DISABLE_WTMP 1
#define DISABLE_WTMPX 1
#ifndef PHE_SSHD	/* phe_sshd.h: the debug log */
#define DISABLE_SYSLOG 1
#endif
#define DISABLE_PUTUTLINE 1
#define DISABLE_PUTUTXLINE 1
#define HAVE_INTTYPES_H 1
#define HAVE_STDINT_H 1
#define HAVE_STDIO_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_STRINGS_H 1
#define HAVE_UNISTD_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_UIO_H 1
#define HAVE_NETDB_H 1
#define HAVE_NETINET_IN_H 1
#define HAVE_NETINET_TCP_H 1
#define HAVE_NETINET_IN_SYSTM_H 1
#define HAVE_GETADDRINFO 1
#define HAVE_FREEADDRINFO 1
#define HAVE_GAI_STRERROR 1
#define HAVE_GETNAMEINFO 1
#define HAVE_STRUCT_ADDRINFO 1
#define HAVE_STRUCT_IN6_ADDR 1
#define HAVE_STRUCT_SOCKADDR_IN6 1
#define HAVE_STRUCT_SOCKADDR_STORAGE 1
#define HAVE_STRUCT_SOCKADDR_STORAGE_SS_FAMILY 1
#define HAVE_UINT8_T 1
#define HAVE_UINT16_T 1
#define HAVE_UINT32_T 1
#define HAVE_U_INT8_T 1
#define HAVE_U_INT16_T 1
#define HAVE_U_INT32_T 1
#define HAVE_WRITEV 1
#define HAVE_PUTENV 1
#define STDC_HEADERS 1
#define PACKAGE_NAME "dropbear"
#define PACKAGE_VERSION "2026.95"
#endif
