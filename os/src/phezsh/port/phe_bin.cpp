// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_bin.cpp -- /bin and /usr/bin for zsh's command lookup ($PATH = /bin:/usr/bin:...). Every program lives in
// sys\bin, which only an AllFiles process may look into, so the backend's Unix tree has no /bin (it would be C:\bin)
// and `whence`, `which`, `command -v` and completion found nothing. /bin/<name> is a program when the loader knows
// <name>.exe: RLibrary::GetInfo asks the loader, which may read sys\bin, for the image header. stat/lstat/access on
// such a name answer as for an executable file; everything else goes to the libc (port/unistd.h maps the names).
// Starting "/bin/ls" already works: phe_spawn retries a failed "<dir>/<name>" as "<name>".
#include <e32std.h>
#include <f32file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>

#undef stat
#undef lstat
#undef access

// the program name in "/bin/<name>" or "/usr/bin/<name>" (no further '/'), else 0
static const char* BinName(const char* aPath)
	{
	if (!aPath)
		return 0;
	const char* n = 0;
	if (strncmp(aPath, "/bin/", 5) == 0)
		n = aPath + 5;
	else if (strncmp(aPath, "/usr/bin/", 9) == 0)
		n = aPath + 9;
	if (!n || !*n || strchr(n, '/') || strlen(n) > 60)
		return 0;
	return n;
	}

// 1 when the loader has sys\bin\<aName>.exe (aName may carry ".exe"), else -1
static TInt ProgramFound(const char* aName)
	{
	TBuf<80> file;
	file.Copy(TPtrC8((const TUint8*)aName));
	if (file.Length() < 4 || file.Right(4).CompareF(_L(".exe")) != 0)
		file.Append(_L(".exe"));
	TBuf<96> path(_L("Z:\\sys\\bin\\"));
	path.Append(file);
	RLibrary::TInfoBuf info;
	if (RLibrary::GetInfo(path, info) != KErrNone)
		{
		path[0] = 'C';				// an installed program (SIS) is on C:
		if (RLibrary::GetInfo(path, info) != KErrNone)
			return -1;
		}
	return 1;
	}

static int FakeStat(struct stat* aBuf)
	{
	memset(aBuf, 0, sizeof *aBuf);
	aBuf->st_mode = S_IFREG | 0555;
	aBuf->st_nlink = 1;
	return 0;
	}

extern "C" int phe_stat(const char* aPath, struct stat* aBuf)
	{
	const char* n = BinName(aPath);
	if (n && ProgramFound(n) >= 0)
		return FakeStat(aBuf);
	if (n)
		{
		errno = ENOENT;
		return -1;
		}
	return stat(aPath, aBuf);
	}

extern "C" int phe_lstat(const char* aPath, struct stat* aBuf)
	{
	const char* n = BinName(aPath);
	if (n && ProgramFound(n) >= 0)
		return FakeStat(aBuf);
	if (n)
		{
		errno = ENOENT;
		return -1;
		}
	return lstat(aPath, aBuf);
	}

extern "C" int phe_access(const char* aPath, int aMode)
	{
	const char* n = BinName(aPath);
	if (n)
		{
		if (ProgramFound(n) < 0)
			{
			errno = ENOENT;
			return -1;
			}
		if (aMode & W_OK)
			{
			errno = EACCES;
			return -1;
			}
		return 0;
		}
	return access(aPath, aMode);
	}
