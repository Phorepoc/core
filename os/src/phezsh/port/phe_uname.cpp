// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_uname.cpp -- uname() (unistd.h maps it here) as the P.I.P.S. one fills it (sysname "Symbian", version = the kernel's
// major:minor:build), but the node name from phe_gethostname (port/phe_paths.c): the libc uname asks gethostname,
// which starts the default network connection and waits for it (~60 s before zsh's first prompt after a boot).
#include <e32std.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sys/utsname.h>

extern "C" int phe_gethostname(char*, size_t);

extern "C" int phe_uname(struct utsname* aBuf)
	{
	if (!aBuf)
		{
		errno = EINVAL;
		return -1;
		}
	strcpy(aBuf->sysname, "Symbian");
	phe_gethostname(aBuf->nodename, sizeof aBuf->nodename);
	aBuf->release[0] = 0;
	TVersion v = User::Version();
	snprintf(aBuf->version, sizeof aBuf->version, "%d:%d:%d", v.iMajor, v.iMinor, v.iBuild);
#if defined(__aarch64__)
	strcpy(aBuf->machine, "aarch64");
#elif defined(__x86_64__)
	strcpy(aBuf->machine, "x86_64");
#elif defined(__arm__)
	strcpy(aBuf->machine, "arm");
#else
	aBuf->machine[0] = 0;
#endif
	return 0;
	}
