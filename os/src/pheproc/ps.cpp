// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// ps.cpp -- list the running processes: PID, threads, priority, name (the kernel's full name, e.g.
// SysAp[100058f3]0001). `ps <word>` lists only the names that contain it (case-insensitive).
#include <e32std.h>
#include <stdio.h>
#include <string.h>

static void Narrow(const TDesC& aIn, char* aOut, int aMax)
	{
	int n = aIn.Length() < aMax - 1 ? aIn.Length() : aMax - 1;
	for (int i = 0; i < n; ++i)
		aOut[i] = (char)(aIn[i] < 0x80 ? aIn[i] : '?');
	aOut[n] = 0;
	}

int main(int argc, char** argv)
	{
	TBuf<64> filter;
	filter.Copy(_L("*"));
	if (argc > 1)
		{
		TPtrC8 w((const TUint8*)argv[1], strlen(argv[1]) < 60 ? strlen(argv[1]) : 60);
		TBuf<62> w16;
		w16.Copy(w);
		filter.Append(w16);
		filter.Append('*');
		}
	printf("  PID THR PRI NAME\n");
	TFindProcess fp(filter);
	TFullName name;
	int count = 0;
	while (fp.Next(name) == KErrNone)
		{
		RProcess p;
		if (p.Open(fp) != KErrNone)
			continue;
		if (p.ExitType() == EExitPending)
			{
			int threads = 0;
			TFullName tn;
			TBuf<KMaxFullName> pat(name);
			pat.Append(_L("::*"));
			TFindThread ft(pat);
			while (ft.Next(tn) == KErrNone)
				++threads;
			char n8[KMaxFullName + 1];
			Narrow(name, n8, sizeof n8);
			printf("%5lu %3d %3d %s\n", (unsigned long)(TUint)p.Id(), threads, (int)p.Priority(), n8);
			++count;
			}
		p.Close();
		}
	return count ? 0 : 1;
	}
