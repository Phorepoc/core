// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// dmesg.cpp -- the recent messages of the kernel and of programs: dmesg [-t] [-w]
// -t = without the time of each message, -w = go on with new messages until Ctrl-C.
#include <e32std.h>
#include <stdio.h>
#include <string.h>
#include "../pheklog/pheklog.h"

static bool gPlain, gLineStart = true, gInStamp;

static void Put(const TUint8* aText, TInt aLen)
	{
	if (!gPlain)
		{
		fwrite(aText, 1, aLen, stdout);
		return;
		}
	for (TInt i = 0; i < aLen; ++i)
		{
		const TUint8 c = aText[i];
		if (gLineStart && c == '[')
			gInStamp = true;
		gLineStart = c == '\n';
		if (!gInStamp)
			putchar(c);
		else if (c == ' ' && i && aText[i - 1] == ']')
			gInStamp = false;
		}
	}

int main(int argc, char** argv)
	{
	bool follow = false;
	for (int i = 1; i < argc; ++i)
		{
		const char* a = argv[i];
		if (*a++ != '-' || !*a)
			a = "?";
		for (; *a; ++a)
			{
			if (*a == 't')
				gPlain = true;
			else if (*a == 'w')
				follow = true;
			else
				{
				fprintf(stderr, "usage: dmesg [-t] [-w]\n");
				return 2;
				}
			}
		}
	RPheKLog log;
	TUint32 pos = 0;
	TInt r = log.Open();
	if (r == KErrNone)
		r = log.Oldest(pos);
	if (r != KErrNone)
		{
		fprintf(stderr, r == KErrNotFound ? "dmesg: this kernel keeps no messages\n" : "dmesg: cannot read the messages (%d)\n", r);
		return 1;
		}
	static TBuf8<4096> b;
	bool whole = pos == 0;		// else the oldest message has lost its beginning
	while (r == KErrNone)
		{
		const TUint32 before = pos;
		r = log.Read(b, pos);
		if (r != KErrNone)
			break;
		if (!b.Length())
			{
			fflush(stdout);
			if (!follow || ferror(stdout))
				break;
			User::After(200000);
			continue;
			}
		if (pos - before != (TUint32)b.Length())
			whole = false;
		TInt from = 0;
		if (!whole)
			{
			from = b.Locate('\n') + 1;
			if (!from)
				continue;
			whole = true;
			}
		Put(b.Ptr() + from, b.Length() - from);
		}
	log.Close();
	if (r != KErrNone)
		fprintf(stderr, "dmesg: reading failed (%d)\n", r);
	return r == KErrNone ? 0 : 1;
	}
