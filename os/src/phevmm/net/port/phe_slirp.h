/* Copyright The Phorepoc Authors
   SPDX-License-Identifier: EPL-2.0 */
/* phe_slirp.h -- force-included (registry flags) into every file of phevmnet: what libslirp expects of a C library that the
   P.I.P.S. headers give in another way (libslirp stays upstream). */
#ifndef PHE_SLIRP_H
#define PHE_SLIRP_H
#undef __linux__						/* the compiler says so; this is not one */
#undef linux
#include <sys/cdefs.h>
#include <sys/types.h>
#include <stdint.h>
#include <stdarg.h>
#include <signal.h>
#include <stdio.h>
#include <sys/time.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <netinet/in.h>
#ifndef __cplusplus
/* the system's header names the type of a sequence number itself */
#define tcp_seq phe_system_tcp_seq
#include <netinet/tcp.h>
#undef tcp_seq
/* RFC 4291's constants; the C library has the initialisers, not the variables */
static const struct in6_addr phe_in6addr_any __attribute__((unused)) = IN6ADDR_ANY_INIT;
static const struct in6_addr phe_in6addr_loopback __attribute__((unused)) = IN6ADDR_LOOPBACK_INIT;
#define in6addr_any phe_in6addr_any
#define in6addr_loopback phe_in6addr_loopback
#endif
#endif
