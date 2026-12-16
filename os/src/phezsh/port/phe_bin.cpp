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

static int BinDirStat(const char* aPath, struct stat* aBuf)
	{
	if (!aPath || !(strcmp(aPath, "/bin") == 0 || strcmp(aPath, "/usr/bin") == 0 || strcmp(aPath, "/usr") == 0))
		return -1;
	memset(aBuf, 0, sizeof *aBuf);
	aBuf->st_mode = S_IFDIR | 0555;
	aBuf->st_nlink = 2;
	return 0;
	}

extern "C" int phe_stat(const char* aPath, struct stat* aBuf)
	{
	if (BinDirStat(aPath, aBuf) == 0)
		return 0;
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
	if (BinDirStat(aPath, aBuf) == 0)
		return 0;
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

// ---- opendir("/bin"): the shell's programs, for `ls /bin`, globbing and command-name completion ----
// sys\bin cannot be listed, so the listing is the shell's own tools (registry/components.py: SBASE_TOOLS, the
// pheproc tools, zsh), each kept only when the loader has it. Other programs still run and are found by name.
#include <dirent.h>
#undef opendir
#undef readdir
#undef closedir

static const char* const KBinNames[] = {
	"basename", "cat", "chmod", "cksum", "clear", "cmp", "cp", "cut", "date", "dirname",
	"du", "echo", "env", "expr", "false", "find", "fold", "grep", "head", "hostname",
	"kill", "ln", "ls", "md5sum", "mkdir", "mv", "nl", "od", "paste", "printenv",
	"printf", "ps", "pwd", "rev", "rm", "rmdir", "sed", "seq", "sha256sum", "sleep",
	"sort", "split", "strings", "tail", "tee", "touch", "tr", "true", "uname", "uniq",
	"wc", "which", "xargs", "yes", "zsh"
	};
static const TInt KBinCount = sizeof KBinNames / sizeof KBinNames[0];
static const TUint32 KBinDirMagic = 0x50484221;		// "PHB!"

struct TPheBinDir
	{
	TUint32 iMagic;
	TInt iNext;
	struct dirent iEnt;
	};
static TPheBinDir* BinDirs[8];					// the open listings (a real DIR is never one of these)

static TPheBinDir* AsBinDir(DIR* aDir)
	{
	for (TInt i = 0; i < 8; i++)
		if (BinDirs[i] && (DIR*)BinDirs[i] == aDir && BinDirs[i]->iMagic == KBinDirMagic)
			return BinDirs[i];
	return 0;
	}

extern "C" DIR* phe_opendir(const char* aPath)
	{
	if (aPath && (strcmp(aPath, "/bin") == 0 || strcmp(aPath, "/bin/") == 0 || strcmp(aPath, "/usr/bin") == 0
			|| strcmp(aPath, "/usr/bin/") == 0))
		{
		for (TInt i = 0; i < 8; i++)
			if (!BinDirs[i])
				{
				TPheBinDir* d = (TPheBinDir*)User::Alloc(sizeof(TPheBinDir));
				if (!d)
					break;
				memset(d, 0, sizeof *d);
				d->iMagic = KBinDirMagic;
				BinDirs[i] = d;
				return (DIR*)d;
				}
		errno = ENFILE;
		return 0;
		}
	return opendir(aPath);
	}

extern "C" struct dirent* phe_readdir(DIR* aDir)
	{
	TPheBinDir* d = AsBinDir(aDir);
	if (!d)
		return readdir(aDir);
	while (d->iNext < KBinCount)
		{
		const char* n = KBinNames[d->iNext++];
		if (ProgramFound(n) >= 0)
			{
			memset(&d->iEnt, 0, sizeof d->iEnt);
			strncpy(d->iEnt.d_name, n, sizeof d->iEnt.d_name - 1);
			return &d->iEnt;
			}
		}
	return 0;
	}

extern "C" int phe_closedir(DIR* aDir)
	{
	TPheBinDir* d = AsBinDir(aDir);
	if (!d)
		return closedir(aDir);
	for (TInt i = 0; i < 8; i++)
		if (BinDirs[i] == d)
			BinDirs[i] = 0;
	d->iMagic = 0;
	User::Free(d);
	return 0;
	}
