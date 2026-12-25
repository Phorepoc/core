// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phmon_kernel.cpp -- the kernel half of the serial monitor (../phmon.h): one HAL handler, no state, no thread.
// Compiled into the kernel of a headless image by the architecture's kernel recipe (with -fno-access-control: the heap's
// figures are not public); the board calls PhMonStart().
#include <kernel/kern_priv.h>
#include <nk_priv.h>
#include <u32hal.h>
#include "../phmon.h"

#ifndef PHMON_BUILD
#define PHMON_BUILD "unknown"
#endif
#if defined(__CPU_ARM64)
#define PHMON_ARCH "arm64"
#elif defined(__CPU_ARM)
#define PHMON_ARCH "arm"
#elif defined(__LP64__)
#define PHMON_ARCH "x64"
#elif defined(__x86_64__)
#define PHMON_ARCH "x32"
#else
#define PHMON_ARCH "x86"
#endif

extern "C" TInt PhMonBoardIrq(TPhMonIrq& aIrq) __attribute__((weak));

static void CopyText(TText8* aTo, TInt aMax, const char* aFrom)
	{
	TInt i = 0;
	for (; i < aMax - 1 && aFrom[i]; ++i)
		aTo[i] = (TText8)aFrom[i];
	aTo[i] = 0;
	}

static TInt Objects(TObjectType aType)
	{
	DObjectCon* c = K::Containers[aType];
	c->Wait();
	const TInt n = c->Count();
	c->Signal();
	return n;
	}

static void KernelInfo(TPhMonKernel& aInfo)
	{
	memclr(&aInfo, sizeof(aInfo));
	aInfo.iTotalRam = (TInt64)TheSuperPage().iTotalRamSize;
	aInfo.iCpus = NKern::NumberOfCpus();
	aInfo.iHeapSize = K::HeapInfo.iChunk ? K::HeapInfo.iChunk->iSize : 0;
	aInfo.iHeapMax = K::HeapInfo.iMaxSize;
	// (RHeapK::AllocSize is a fault by design; its base class' walk is what the kernel's own heap checks use)
	RHeapK* h = (RHeapK*)K::Allocator;
	RHybridHeap::HeapInfo hi;
	h->Lock();
	h->GetInfo(&hi);
	h->Unlock();
	aInfo.iHeapUsed = (TInt)hi.iAllocBytes;
	aInfo.iHeapCells = (TInt)hi.iAllocN;
	aInfo.iThreads = Objects(EThread);
	aInfo.iProcesses = Objects(EProcess);
	aInfo.iChunks = Objects(EChunk);
	for (TInt i = 0; i < aInfo.iCpus && i < KPhMonMaxCpus; ++i)
		aInfo.iIrqs[i] = (TUint32)TheSubSchedulers[i].iSSX.iIrqCount;
	CopyText(aInfo.iArch, sizeof(aInfo.iArch), PHMON_ARCH);
	CopyText(aInfo.iBuild, sizeof(aInfo.iBuild), PHMON_BUILD);
	}

static TInt RamBank(TInt aIndex, TPhMonBank& aBank)
	{
	const SRamBank* b = (const SRamBank*)TheSuperPage().iRamBootData;
	for (TInt i = 0; b[i].iSize; ++i)
		if (i == aIndex)
			{
			aBank.iBase = (TInt64)b[i].iBase;
			aBank.iSize = (TInt64)b[i].iSize;
			return KErrNone;
			}
	return KErrNotFound;
	}

static TInt PhMonHal(TAny*, TInt aFunction, TAny* a1, TAny* a2)
	{
	TInt r = KErrNone;
	switch (aFunction)
		{
	case EPhMonKernel:
		{
		TPckgBuf<TPhMonKernel> info;
		NKern::ThreadEnterCS();
		KernelInfo(info());
		NKern::ThreadLeaveCS();
		Kern::InfoCopy(*(TDes8*)a1, info);
		break;
		}
	case EPhMonRamBank:
		{
		TPckgBuf<TPhMonBank> bank;
		r = RamBank((TInt)(TLinAddr)a2, bank());
		if (r == KErrNone)
			Kern::InfoCopy(*(TDes8*)a1, bank);
		break;
		}
	case EPhMonIrq:
		{
		if (!&PhMonBoardIrq)
			return KErrNotSupported;
		TPckgBuf<TPhMonIrq> irq;
		memclr(&irq(), sizeof(TPhMonIrq));
		irq().iId = (TInt)(TLinAddr)a2;
		r = PhMonBoardIrq(irq());
		if (r == KErrNone)
			Kern::InfoCopy(*(TDes8*)a1, irq);
		break;
		}
	case EPhMonCrash:
		if (!Kern::CurrentThreadHasCapability(ECapabilityPowerMgmt, __PLATSEC_DIAGNOSTIC_STRING("Checked by phmon (deliberate crash)")))
			return KErrPermissionDenied;
		if ((TInt)(TLinAddr)a1 == EPhMonCrashFault)
			Kern::Fault("PHEMON-TEST", 1);
		if ((TInt)(TLinAddr)a1 == EPhMonCrashAccess)
			{
			NKern::ThreadEnterCS();
			return *(volatile TInt*)0x10u;
			}
		r = KErrArgument;
		break;
	default:
		r = KErrNotSupported;
		break;
		}
	return r;
	}

TInt PhMonStart()
	{
	const TInt r = Kern::AddHalEntry(EHalGroupPlatformSpecific2, &PhMonHal, NULL);
	Kern::Printf("[phmon] kernel half ready (%d), build " PHMON_BUILD, r);
	return r;
	}
