// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phe_bin.cpp -- /bin and /usr/bin for zsh's command lookup ($PATH = /bin:/usr/bin:...). Every program lives in
// sys\bin, which only an AllFiles process may look into, so the backend's Unix tree has no /bin (it would be C:\bin)
// and `whence`, `which`, `command -v` and completion found nothing. /bin/<name> is a program when the loader knows
// <name>.exe: RLibrary::GetInfo asks the loader, which may read sys\bin, for the image header. stat/lstat/access on
// such a name answer as for an executable file. API (phe_bin.h): zsh wraps it in port/phe_binwrap.cpp, the sbase
// tools in ../../phesbase/port/phe_sbase.c.
// Starting "/bin/ls" already works: phe_spawn retries a failed "<dir>/<name>" as "<name>".
#include <e32std.h>
#include <f32file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <string.h>
#include <errno.h>
#include "phe_bin.h"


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

// stat of /bin/<name> or /usr/bin/<name>: 0 / -1 (errno), or -2 for any other path (the caller's own stat)
extern "C" int phe_bin_stat(const char* aPath, struct stat* aBuf)
	{
	const char* n = BinName(aPath);
	if (!n)
		return -2;
	if (ProgramFound(n) >= 0)
		return FakeStat(aBuf);
	errno = ENOENT;
	return -1;
	}

// access of /bin/<name>: 0 / -1 (errno), or -2 for any other path
extern "C" int phe_bin_access(const char* aPath, int aMode)
	{
	const char* n = BinName(aPath);
	if (!n)
		return -2;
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


// ---- C:\bin: the shell's programs as entries, so that /bin is a real folder ----
// sys\bin cannot be listed, so `ls /bin`, `cd /bin`, globbing and command-name completion had nothing to read. As
// C:\dev does for the devices, C:\bin holds an empty file named after each of the shell's own tools the loader has
// (registry/components.py: SBASE_TOOLS, the pheproc tools, zsh); "/bin/ls" runs ls by name (phe_spawn). Rewritten
// only when the ROM changes (C:\bin\.rom holds the image's build-record stamp); stale entries of ours (empty) go, nothing else.
static const char* const KBinNames[] = {
	"awk", "base64", "basename", "cal", "cat", "chmod", "cksum", "clear", "cmp", "cols", "column", "comm", "cp",
	"cut", "date", "dd", "df", "diff", "dirname", "dmesg", "du", "echo", "ed", "env", "expand", "expr", "false",
	"file", "find", "fold", "free", "grep", "gunzip", "gzip", "head", "hexdump", "hostname", "id", "ifconfig",
	"join", "kill", "killall", "less", "ln", "logname", "ls", "md5sum", "mkdir", "mktemp", "more", "mount", "mv",
	"nc", "nl", "nproc", "nslookup", "od", "paste", "patch", "pgrep", "ping", "pkill", "printenv", "printf", "ps",
	"pwd", "readlink", "realpath", "reboot", "rev", "rm", "rmdir", "scp", "sed", "seq", "settime", "sh", "sha1sum",
	"sha256sum", "sha512sum", "sleep", "sort", "split", "sponge", "ssh", "stat", "strings", "sync", "tac", "tail",
	"tar", "tee", "telnet", "test", "time", "timeout", "top", "touch", "tr", "tree", "true", "truncate", "tsort",
	"tty", "uname", "unexpand", "uniq", "unlink", "unzip", "uptime", "uudecode", "uuencode", "vi", "vim", "watch",
	"wc", "wget", "which", "whoami", "xargs", "yes", "zcat", "zip", "zsh"
	};

extern "C" void phe_bin_populate(void)
	{
	RFs fs;
	if (fs.Connect() != KErrNone)
		return;
	// the image's identity: its build record's time + size (golden images have none: then C:\bin is filled once)
	TBuf8<24> stamp(_L8("none"));
	TEntry be;
	if (fs.Entry(_L("Z:\\resource\\versions\\build.txt"), be) == KErrNone)
		{
		stamp.Num(be.iModified.Int64());
		stamp.Append('/');
		stamp.AppendNum(be.iSize);
		}
	_LIT(KStamp, "C:\\bin\\.rom");
	TBuf8<24> old;
	RFile f;
	if (f.Open(fs, KStamp, EFileRead) == KErrNone)
		{
		f.Read(old);
		f.Close();
		}
	if (old != stamp)
		{
		fs.MkDirAll(_L("C:\\bin\\"));
		for (TUint i = 0; i < sizeof KBinNames / sizeof KBinNames[0]; i++)
			{
			TFileName name(_L("C:\\bin\\"));
			TBuf<64> n;
			n.Copy(TPtrC8((const TUint8*)KBinNames[i]));
			name.Append(n);
			TEntry e;
			const TBool there = fs.Entry(name, e) == KErrNone;
			if (ProgramFound(KBinNames[i]) >= 0)
				{
				if (!there && f.Replace(fs, name, EFileWrite) == KErrNone)
					f.Close();
				}
			else if (there && !e.IsDir() && e.iSize == 0)
				fs.Delete(name);
			}
		if (f.Replace(fs, KStamp, EFileWrite) == KErrNone)
			{
			f.Write(stamp);
			f.Close();
			}
		}
	fs.Close();
	}
