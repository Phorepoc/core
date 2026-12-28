// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
// seed_test.cpp -- host test of ../seed.h, together with run.sh:
//   seed_test hash PASSWORD SALT             the password's hash
//   seed_test disk FILE USER PASSWORD SALT   the disk
//   seed_test names                          which user names are taken
#include <stdio.h>
#include <string.h>
#include "../seed.h"

int main(int argc, char** argv)
	{
	char hash[KSeedHash + 1];
	if (argc == 4 && !strcmp(argv[1], "hash"))
		{
		SeedHash((const TSeed8*)argv[2], (int)strlen(argv[2]), argv[3], hash);
		return printf("%s\n", hash) == KSeedHash + 1 ? 0 : 1;
		}
	if (argc == 6 && !strcmp(argv[1], "disk"))
		{
		static TSeed8 disk[KSeedSize];
		SeedHash((const TSeed8*)argv[4], (int)strlen(argv[4]), argv[5], hash);
		MakeSeed(disk, argv[3], hash, "phorepoc-0123456789abcdef", "alpine-tiny");
		FILE* f = fopen(argv[2], "wb");
		return f && fwrite(disk, 1, sizeof(disk), f) == sizeof(disk) && !fclose(f) ? 0 : 1;
		}
	if (argc == 2 && !strcmp(argv[1], "names"))
		{
		static const char* const KGood[] = { "a", "user", "web-1", "x_y", "abcdefghijklmnopqrstuvwxyzabcdef" };
		static const char* const KBad[] = { "", "1a", "-a", "User", "a b", "a:b", "a\"", "a\n", "\xc3\xa4", "abcdefghijklmnopqrstuvwxyzabcdefg" };
		for (const char* n : KGood) if (!SeedUserValid(n)) { printf("refused: %s\n", n); return 1; }
		for (const char* n : KBad) if (SeedUserValid(n)) { printf("taken: %s\n", n); return 1; }
		return 0;
		}
	return 2;
	}
