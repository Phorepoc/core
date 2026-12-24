// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL handlefms.cpp with a select() that can wait longer than 35 minutes. The 2010 one counts its time in 32-bit microseconds:
// a longer wait came out negative or far too short, and a program with nothing to do (ssh waits for 8 hours) ran in a loop at full speed.
#include "sysif.h"

int CLocalSystemInterface::SelectLong(int maxfd, fd_set* readfds, fd_set* writefds, fd_set* exceptfds, struct timeval* tvptr, int& anErrno)
	{
	const long KMost = 2000;   // seconds in one wait
	if (!tvptr || tvptr->tv_sec <= KMost)
		return select(maxfd, readfds, writefds, exceptfds, tvptr, anErrno);
	fd_set r, w, e;
	if (readfds) r = *readfds;
	if (writefds) w = *writefds;
	if (exceptfds) e = *exceptfds;
	long left = tvptr->tv_sec;
	for (;;)
		{
		struct timeval part;
		part.tv_sec = left > KMost ? KMost : left;
		part.tv_usec = left > KMost ? 0 : tvptr->tv_usec;
		const int n = select(maxfd, readfds, writefds, exceptfds, &part, anErrno);
		left -= part.tv_sec;
		if (n != 0 || left <= 0)
			return n;
		if (readfds) *readfds = r;
		if (writefds) *writefds = w;
		if (exceptfds) *exceptfds = e;
		}
	}

#define select(aMax, aRead, aWrite, aExcept, aTime, aErr) SelectLong(aMax, aRead, aWrite, aExcept, aTime, aErr)
#include <symbian-2010/oss.FCL.sf.os.ossrv/genericopenlibs/openenvcore/backend/src/syscall/handlefms.cpp>
