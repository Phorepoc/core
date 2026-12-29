// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phemem.h -- the machine's memory in bytes: from the kernel's own device, whose figures do not end at 2 GB, else from the HAL.
#ifndef PHEMEM_H
#define PHEMEM_H
#include <e32std.h>
#include <hal.h>
#include "../pheklog/pheklog.h"

inline TInt PheMemory(TPheMemory& aMemory)
	{
	RPheKLog k;
	TInt r = k.Open();
	if (r == KErrNone)
		{
		r = k.Memory(aMemory);
		k.Close();
		}
	if (r == KErrNone)
		return r;
	TInt total = 0, left = 0;
	r = HAL::Get(HALData::EMemoryRAM, total);
	if (r == KErrNone)
		r = HAL::Get(HALData::EMemoryRAMFree, left);
	aMemory.iTotal = (TUint)total;
	aMemory.iFree = (TUint)left;
	return r;
	}
#endif
