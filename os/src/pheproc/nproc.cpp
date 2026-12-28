// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// nproc.cpp -- the number of processors the kernel runs on (HAL ENumCpus)
#include <e32std.h>
#include <hal.h>
#include <stdio.h>

int main(int argc, char**)
	{
	if (argc > 1)
		{
		fprintf(stderr, "usage: nproc\n");
		return 2;
		}
	TInt n = 0;
	const TInt r = HAL::Get(HALData::ENumCpus, n);
	if (r != KErrNone || n < 1)
		{
		fprintf(stderr, "nproc: the HAL does not say (%d)\n", r);
		return 1;
		}
	printf("%d\n", n);
	return 0;
	}
