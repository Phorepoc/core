// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// df.cpp -- free space of the mounted drives: df [-h] [drive|path...]
// One line per drive (1K blocks, or -h human sizes); the mount point is the shell's Unix name (/mnt/<x>, C: = /).
// A path argument picks its drive: /mnt/e/... = E:, another absolute Unix path = C:, "e:" = E:.
#include <e32std.h>
#include <f32file.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

static void Human(TInt64 aBytes, char* aOut, int aMax)
	{
	static const char KUnit[] = "BKMGT";
	double v = (double)aBytes;
	int u = 0;
	while (v >= 1024.0 && u < 4)
		{
		v /= 1024.0;
		++u;
		}
	snprintf(aOut, aMax, u == 0 ? "%.0f%c" : (v < 10.0 ? "%.1f%c" : "%.0f%c"), v, KUnit[u]);
	}

// the drive letter (0-25) a word names, or -1
static int DriveOf(const char* aArg)
	{
	if (isalpha((unsigned char)aArg[0]) && (aArg[1] == ':' || aArg[1] == 0))
		return tolower((unsigned char)aArg[0]) - 'a';
	if (strncmp(aArg, "/mnt/", 5) == 0 && isalpha((unsigned char)aArg[5]) && (aArg[6] == '/' || aArg[6] == 0))
		return tolower((unsigned char)aArg[5]) - 'a';
	if (aArg[0] == '/')
		return EDriveC;
	return -1;
	}

int main(int argc, char** argv)
	{
	int human = 0, i = 1;
	if (i < argc && strcmp(argv[i], "-h") == 0)
		{
		human = 1;
		++i;
		}
	RFs fs;
	if (fs.Connect() != KErrNone)
		{
		fprintf(stderr, "df: no file server\n");
		return 1;
		}
	TBool want[KMaxDrives];
	for (int d = 0; d < KMaxDrives; ++d)
		want[d] = i >= argc;
	int rc = 0;
	for (; i < argc; ++i)
		{
		const int d = DriveOf(argv[i]);
		if (d < 0 || d >= KMaxDrives)
			{
			fprintf(stderr, "df: %s: not a drive or an absolute path\n", argv[i]);
			rc = 1;
			}
		else
			want[d] = ETrue;
		}
	printf(human ? "Drive     Size  Used Avail Use%% Mounted on\n" : "Drive   1K-blocks      Used     Avail Use%% Mounted on\n");
	TDriveList list;
	fs.DriveList(list);
	for (int d = 0; d < KMaxDrives; ++d)
		{
		if (!want[d] || !list[d])
			continue;
		TVolumeInfo vi;
		if (fs.Volume(vi, d) != KErrNone)
			{
			if (argc > 1 && want[d])
				{
				fprintf(stderr, "df: %c: not ready\n", 'A' + d);
				rc = 1;
				}
			continue;
			}
		const TInt64 size = vi.iSize, avail = vi.iFree, used = size - avail;
		const int pct = size > 0 ? (int)((used * 100 + size - 1) / size) : 0;
		char mnt[16];
		if (d == EDriveC)
			strcpy(mnt, "/");
		else
			snprintf(mnt, sizeof mnt, "/mnt/%c", 'a' + d);
		if (human)
			{
			char s[16], u[16], a[16];
			Human(size, s, sizeof s);
			Human(used, u, sizeof u);
			Human(avail, a, sizeof a);
			printf("%c:     %6s%6s%6s %3d%% %s\n", 'A' + d, s, u, a, pct, mnt);
			}
		else
			printf("%c:    %12lld %9lld %9lld %3d%% %s\n", 'A' + d, size / 1024, used / 1024, avail / 1024, pct, mnt);
		}
	fs.Close();
	return rc;
	}
