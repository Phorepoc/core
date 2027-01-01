// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_chansession.c -- dropbear's svr-chansession.c, unmodified. A pseudo terminal is one descriptor for both directions, ours are two pipes:
// the one place that makes the terminal's descriptor non-blocking, right after the channel got it, puts the two in.
#include "includes.h"
#include "dbutil.h"
#include "session.h"
#define setnonblocking(aMaster) phe_pty_ends(aMaster, &channel->readfd, &channel->writefd, &ses.maxfd)
#include "svr-chansession.c"
