// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pgrep.cpp -- find or end processes by name. Built three times (PHE_PGREP_MODE):
//   pgrep [-lnx] word...              0: prints the process ids (-l with the name, -n only the newest)
//   pkill [-SIGNAL] [-nx] word...     1: ends them
//   killall [-SIGNAL] [-q] name...    2: ends the processes with exactly that name
// A process is called "name.exe[uid]0001" by the kernel; the name is what stands before ".exe" and the bracket. pgrep and pkill look for
// the word anywhere in it (-x: the whole name). Upper and lower case are the same.
#include <e32std.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "pheproc.h"

#ifndef PHE_PGREP_MODE
#define PHE_PGREP_MODE 0
#endif

static const char* const KProg = PHE_PGREP_MODE == 2 ? "killall" : PHE_PGREP_MODE == 1 ? "pkill" : "pgrep";
static const struct { const char* name; int num; } KSigs[] = {
	{ "HUP", 1 }, { "INT", 2 }, { "QUIT", 3 }, { "ABRT", 6 }, { "KILL", 9 }, { "USR1", 10 }, { "USR2", 12 },
	{ "PIPE", 13 }, { "ALRM", 14 }, { "TERM", 15 } };

static int Usage()
	{
	if (PHE_PGREP_MODE == 2)
		fprintf(stderr, "usage: killall [-SIGNAL] [-q] name...\n");
	else
		fprintf(stderr, "usage: %s %s[-nx] word...\n", KProg, PHE_PGREP_MODE ? "[-SIGNAL] " : "[-l] ");
	return 2;
	}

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

int main(int argc, char** argv)
	{
	int sig = 15, i = 1, rc = 1;
	bool withName = false, newest = false, whole = PHE_PGREP_MODE == 2, quiet = false;
	for (; i < argc && argv[i][0] == '-' && argv[i][1]; ++i)
		{
		if (strcmp(argv[i], "--") == 0)
			{
			++i;
			break;
			}
		if (PHE_PGREP_MODE && (argv[i][1] <= '9' || (argv[i][1] >= 'A' && argv[i][1] <= 'Z')))
			{
			if ((sig = SigNum(argv[i] + 1)) < 0)
				{
				fprintf(stderr, "%s: %s: unknown signal\n", KProg, argv[i] + 1);
				return 2;
				}
			continue;
			}
		for (const char* o = argv[i] + 1; *o; ++o)
			{
			if (*o == 'l' && PHE_PGREP_MODE == 0)
				withName = true;
			else if (*o == 'n' && PHE_PGREP_MODE < 2)
				newest = true;
			else if (*o == 'x' && PHE_PGREP_MODE < 2)
				whole = true;
			else if (*o == 'q' && PHE_PGREP_MODE == 2)
				quiet = true;
			else
				return Usage();
			}
		}
	if (i >= argc)
		return Usage();
	const TUint self = (TUint)RProcess().Id();
	for (; i < argc; ++i)
		{
		TBuf<60> word;
		word.Copy(TPtrC8((const TUint8*)argv[i], strlen(argv[i]) < 60 ? strlen(argv[i]) : 60));
		TUint last = 0;
		char lastName[64];
		int hits = 0;
		// the ids first, the ending afterwards: a process that goes away must not disturb the search
		TUint ids[64];
		TFindProcess fp(_L("*"));
		TFullName full;
		while (fp.Next(full) == KErrNone)
			{
			const TInt bracket = full.Locate('[');
			TPtrC name(full.Left(bracket < 0 ? full.Length() : bracket));
			if (name.Length() > 4 && name.Right(4).CompareF(_L(".exe")) == 0)
				name.Set(name.Left(name.Length() - 4));
			if (whole ? name.CompareF(word) != 0 : name.FindF(word) < 0)
				continue;
			RProcess p;
			if (p.Open(fp) != KErrNone)
				continue;
			const TUint id = (TUint)p.Id();
			const TBool alive = p.ExitType() == EExitPending;
			p.Close();
			if (!alive || id == self)
				continue;
			if (!newest || id > last)
				{
				last = id;
				TInt n = 0;
				for (; n < name.Length() && n < 63; ++n)
					lastName[n] = (char)(name[n] < 0x80 ? name[n] : '?');
				lastName[n] = 0;
				}
			if (PHE_PGREP_MODE == 0 && !newest)
				printf(withName ? "%lu %s\n" : "%lu\n", (unsigned long)id, lastName);
			if (PHE_PGREP_MODE && !newest && hits < 64)
				ids[hits] = id;
			++hits;
			}
		if (!hits)
			{
			if (PHE_PGREP_MODE == 2 && !quiet)
				fprintf(stderr, "killall: %s: no process found\n", argv[i]);
			continue;
			}
		if (rc == 1)
			rc = 0;
		if (PHE_PGREP_MODE == 0)
			{
			if (newest)
				printf(withName ? "%lu %s\n" : "%lu\n", (unsigned long)last, lastName);
			continue;
			}
		if (newest)
			{
			ids[0] = last;
			hits = 1;
			}
		for (int k = 0; k < hits && k < 64; ++k)
			if (phe_native_kill((long)ids[k], sig) != 0 && errno != ESRCH)
				{
				fprintf(stderr, "%s: %lu: %s\n", KProg, (unsigned long)ids[k], strerror(errno));
				rc = 3;
				}
		}
	return rc;
	}
