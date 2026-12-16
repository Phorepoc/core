// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_binwrap.cpp -- zsh's stat, lstat and access (port/unistd.h maps the names here): /bin/<name> and
// /usr/bin/<name> from phe_bin.cpp, everything else from the libc.
#include <sys/stat.h>
#include <unistd.h>
#include "phe_bin.h"

#undef stat
#undef lstat
#undef access

extern "C" int phe_stat(const char* aPath, struct stat* aBuf)
	{
	int r = phe_bin_stat(aPath, aBuf);
	return r != -2 ? r : stat(aPath, aBuf);
	}

extern "C" int phe_lstat(const char* aPath, struct stat* aBuf)
	{
	int r = phe_bin_stat(aPath, aBuf);
	return r != -2 ? r : lstat(aPath, aBuf);
	}

extern "C" int phe_access(const char* aPath, int aMode)
	{
	int r = phe_bin_access(aPath, aMode);
	return r != -2 ? r : access(aPath, aMode);
	}
