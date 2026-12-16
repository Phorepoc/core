// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// free.cpp -- the phone's RAM: free [-k | -m | -h]   (default KiB, as procps' free)
// total = HAL EMemoryRAM, free = HAL EMemoryRAMFree (what the kernel can still hand out); used = the rest.
#include <e32std.h>
#include <hal.h>
#include <stdio.h>
#include <string.h>

static void Put(TInt64 aBytes, int aMode)
	{
	if (aMode == 'h')
		{
		static const char KUnit[] = "BKMGT";
		double v = (double)aBytes;
		int u = 0;
		while (v >= 1024.0 && u < 4)
			{
			v /= 1024.0;
			++u;
			}
		char b[16];
		snprintf(b, sizeof b, v < 10.0 && u ? "%.1f%c" : "%.0f%c", v, KUnit[u]);
		printf(" %11s", b);
		}
	else
		printf(" %11lld", aMode == 'm' ? aBytes / (1024 * 1024) : aBytes / 1024);
	}

int main(int argc, char** argv)
	{
	int mode = 'k';
	for (int i = 1; i < argc; ++i)
		{
		if (strcmp(argv[i], "-k") == 0 || strcmp(argv[i], "-m") == 0 || strcmp(argv[i], "-h") == 0)
			mode = argv[i][1];
		else
			{
			fprintf(stderr, "usage: free [-k | -m | -h]\n");
			return 2;
			}
		}
	TInt total = 0, avail = 0;
	if (HAL::Get(HALData::EMemoryRAM, total) != KErrNone || HAL::Get(HALData::EMemoryRAMFree, avail) != KErrNone)
		{
		fprintf(stderr, "free: the HAL has no memory figures\n");
		return 1;
		}
	const TInt64 t = (TUint)total, f = (TUint)avail;
	printf("%16s %11s %11s\n", "total", "used", "free");
	printf("Mem:");
	Put(t, mode);
	Put(t - f, mode);
	Put(f, mode);
	printf("\n");
	return 0;
	}
