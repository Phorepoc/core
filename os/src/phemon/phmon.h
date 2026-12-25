// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phmon.h -- what the serial monitor (phemon.exe) asks the kernel beyond the 2010 HAL: the kernel heap, the interrupt
// counts, the RAM banks, and a deliberate crash to test the crash report. HAL group EHalGroupPlatformSpecific2; the
// kernel half is kernel/phmon_kernel.cpp, which a kernel of a headless image compiles in (any other kernel answers
// KErrNotSupported and the monitor says so).

#ifndef PHMON_H
#define PHMON_H

// EHalGroupPlatformSpecific2 functions
enum TPhMonFunction
	{
	EPhMonKernel	= 0x7201,		// a1 = TDes8 for a TPhMonKernel
	EPhMonRamBank	= 0x7202,		// a1 = TDes8 for a TPhMonBank, a2 = the index; KErrNotFound = no more
	EPhMonIrq		= 0x7203,		// a1 = TDes8 for a TPhMonIrq, iId = the first id to look at; KErrNotFound = no more
	EPhMonCrash		= 0x7204		// a1 = a TPhMonCrash
	};

enum TPhMonCrash
	{
	EPhMonCrashFault = 1,			// Kern::Fault
	EPhMonCrashAccess = 2			// a kernel-mode read of an address nothing is mapped at
	};

const TInt KPhMonMaxCpus = 8;

struct TPhMonKernel
	{
	TInt64 iTotalRam;				// bytes the kernel manages
	TInt iCpus;						// running
	TInt iHeapSize, iHeapMax;		// the kernel heap: committed, reserved (bytes)
	TInt iHeapUsed, iHeapCells;		// ... allocated bytes, allocated cells
	TInt iThreads, iProcesses, iChunks;
	TUint32 iIrqs[KPhMonMaxCpus];	// interrupts taken per CPU since boot
	TText8 iArch[16];				// zero-terminated
	TText8 iBuild[64];				// zero-terminated: what the image recipe calls this build
	};

struct TPhMonBank
	{
	TInt64 iBase, iSize;
	};

struct TPhMonIrq
	{
	TInt iId;						// the interrupt controller's number (an IOAPIC pin, a GIC INTID)
	TUint32 iCount;					// taken since boot, all CPUs
	TInt iBound;					// a handler is bound
	TText8 iName[20];				// zero-terminated, may be empty
	};

#ifdef __KERNEL_MODE__
// The board's half: the first interrupt source with an id >= aIrq.iId that was taken or has a handler. A board that does
// not provide it has no interrupt list in the monitor.
extern "C" TInt PhMonBoardIrq(TPhMonIrq& aIrq);
TInt PhMonStart();					// called once from the board's extension start-up, in a critical section
#endif

#endif
