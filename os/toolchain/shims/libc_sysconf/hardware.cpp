// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// hardware.cpp -- what sysconf() (sysconfig.c) says about the device
#include <e32std.h>
#include <e32svr.h>
#include <e32hal.h>
#include <u32hal.h>

extern "C" {

// A processor that is switched off for the moment comes back with the load, so both questions have the same answer
long phe_processors(int /*online*/)
	{
	const TInt n = UserSvr::HalFunction(EHalGroupKernel, EKernelHalNumLogicalCpus, 0, 0);
	return n > 0 ? n : 1;
	}

#ifdef __LP64__
// in pages of sysconf(_SC_PAGESIZE). TMemoryInfoV1 cannot say more than 2 GB
long phe_ram_pages()
	{
	TMemoryInfoV2Buf b;
	TInt page = 0;
	if (UserHal::MemoryInfo(b) != KErrNone || UserHal::PageSizeInBytes(page) != KErrNone || page <= 0)
		return -1;
	return (long)(b().iTotalRam / page);
	}
#endif

} // extern "C"
