// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// kill.cpp -- end processes: kill [-SIGNAL | -s SIGNAL] pid|name...
// A pid is the kernel's process id (ps); a name ends every process whose name contains it (case-insensitive),
// e.g. `kill sysap`. The signal is 15 by default; -0 only checks that the process exists.
// -l lists the signal numbers it knows by name.
#include <e32std.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include "pheproc.h"

static const struct { const char* name; int num; } KSigs[] = {
	{ "HUP", SIGHUP }, { "INT", SIGINT }, { "QUIT", SIGQUIT }, { "ABRT", SIGABRT }, { "KILL", SIGKILL }, { "PIPE", SIGPIPE },
	{ "ALRM", SIGALRM }, { "TERM", SIGTERM }, { "CONT", SIGCONT }, { "CHLD", SIGCHLD }, { "WINCH", SIGWINCH },
	{ "USR1", SIGUSR1 }, { "USR2", SIGUSR2 } };

static int SigNum(const char* s)
	{
	if (*s >= '0' && *s <= '9')
		return atoi(s);
	if (strncmp(s, "SIG", 3) == 0)
		s += 3;
	for (unsigned i = 0; i < sizeof KSigs / sizeof KSigs[0]; ++i)
		if (strcmp(s, KSigs[i].name) == 0)
			return KSigs[i].num;
	return -1;
	}

static int KillByName(const char* aWord, int aSig)
	{
	TBuf<64> pat;
	pat.Append('*');
	TBuf<60> w;
	w.Copy(TPtrC8((const TUint8*)aWord, strlen(aWord) < 60 ? strlen(aWord) : 60));
	pat.Append(w);
	pat.Append('*');
	TFindProcess fp(pat);
	TFullName name;
	const TUint self = (TUint)RProcess().Id();
	int hits = 0, fails = 0;
	while (fp.Next(name) == KErrNone)
		{
		RProcess p;
		if (p.Open(fp) != KErrNone)
			continue;
		const TUint id = (TUint)p.Id();
		const TBool alive = p.ExitType() == EExitPending;
		p.Close();
		if (!alive || id == self)
			continue;
		++hits;
		if (phe_native_kill((long)id, aSig) != 0)
			{
			fprintf(stderr, "kill: %lu: %s\n", (unsigned long)id, strerror(errno));
			++fails;
			}
		}
	if (!hits)
		fprintf(stderr, "kill: %s: no such process\n", aWord);
	return hits && !fails ? 0 : 1;
	}

int main(int argc, char** argv)
	{
	int sig = 15, i = 1, rc = 0;
	if (i < argc && strcmp(argv[i], "-l") == 0)
		{
		for (unsigned k = 0; k < sizeof KSigs / sizeof KSigs[0]; ++k)
			printf("%2d %s\n", KSigs[k].num, KSigs[k].name);
		return 0;
		}
	if (i < argc && strcmp(argv[i], "-s") == 0 && i + 1 < argc)
		{
		sig = SigNum(argv[i + 1]);
		i += 2;
		}
	else if (i < argc && argv[i][0] == '-' && argv[i][1])
		{
		sig = SigNum(argv[i] + 1);
		++i;
		}
	if (sig < 0 || i >= argc)
		{
		fprintf(stderr, "usage: kill [-SIGNAL | -s SIGNAL] pid|name...   (kill -l: the signals)\n");
		return 2;
		}
	for (; i < argc; ++i)
		{
		char* end;
		long pid = strtol(argv[i], &end, 10);
		if (*argv[i] && !*end)
			{
			if (phe_native_kill(pid, sig) != 0)
				{
				fprintf(stderr, "kill: %s: %s\n", argv[i], strerror(errno));
				rc = 1;
				}
			}
		else if (KillByName(argv[i], sig) != 0)
			rc = 1;
		}
	return rc;
	}
