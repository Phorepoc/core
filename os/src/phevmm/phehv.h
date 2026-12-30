// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// phehv.h -- the virtual machine device "PheHv": the types a monitor program (phevmm) and the kernel share, and the
// monitor's handle to it (RPheHv, at the end). The same on every architecture; what differs is behind iArch (THvCaps) and
// the register ids. Fixed-size fields only, no pointers. The kernel repository and core each hold this file, byte for
// byte the same; KHvVersion changes with it and Open refuses another version.
// Provenance: derived: new code (Phorepoc); the split of the exits follows the shape of FreeBSD's vmm (BSD-2-Clause,
//   sys/arm64/include/vmm.h at main cf678cafceed, read for its design, nothing copied). not-read: KVM (GPL).
#ifndef __PHEHV_H__
#define __PHEHV_H__

#include <e32cmn.h>
#ifndef __KERNEL_MODE__
#include <e32std.h>
#endif
const TInt KHvVersion = 2;
_LIT(KPheHvName, "PheHv");
const TInt KHvMaxVcpus = 8;

enum THvArch { EHvArchNone = 0, EHvArchArm64 = 1, EHvArchVmx = 2, EHvArchSvm = 3 };

// what this machine can do
struct THvCaps
	{
	TUint32 iVersion;
	TUint32 iArch;				// THvArch. A machine that cannot have one has no channel: Open says why
	TInt32 iSpare1;
	TUint32 iMaxVcpus;
	TUint32 iPhysBits;			// the size of the guest physical space
	TUint32 iIrqLines;			// interrupt lines a monitor may drive (SetIrq 0..iIrqLines-1)
	TUint32 iRoomMb;			// how many MB a machine can have now: the free RAM less what the system keeps, 2047 at most
	TUint32 iSpare;
	};

enum THvMemFlags { EHvMemReadOnly = 1 };

// why Run returned
enum THvExitReason
	{
	EHvExitKicked = 0,			// Kick, or the thread is wanted: call Run again
	EHvExitMmio = 1,			// a device access to an address no memory slot covers; a read: put the value in iData, Run
	EHvExitPortIo = 2,			// x64: IN / OUT (iAddr = the port), otherwise like EHvExitMmio
	EHvExitPowerOff = 3,		// the guest asked for it (PSCI, ACPI)
	EHvExitReset = 4,
	EHvExitFail = 5,			// the guest cannot go on (an access that cannot be decoded, a stray fetch): iAddr, iData = arch code
	EHvExitUnknownCall = 6		// a hypercall the kernel does not answer: iAddr = its number; the result goes in iData
	};

struct THvExit
	{
	TUint32 iReason;
	TUint32 iVcpu;
	TUint64 iAddr;
	TUint64 iData;
	TUint8 iSize;				// 1, 2, 4, 8 bytes
	TUint8 iWrite;
	TUint8 iSpare[6];
	TUint64 iPc;				// where the guest is, for messages
	};

// registers, for the start state and for debugging. The same call on every architecture, the ids are its own.
enum THvArm64Reg
	{
	EHvArm64X0 = 0,				// .. X30 = 30
	EHvArm64Pc = 31, EHvArm64Pstate = 32, EHvArm64SpEl1 = 33, EHvArm64SctlrEl1 = 34, EHvArm64ElrEl1 = 35,
	EHvArm64EsrEl1 = 36, EHvArm64FarEl1 = 37, EHvArm64VbarEl1 = 38
	};
// the arm64 guest's fixed devices, answered by the kernel: a GICv2 (distributor 4 KB, CPU interface 8 KB) and the virtual
// timer (PPI 27). Interrupt line n = SPI n (INTID 32 + n). PSCI by hvc. RAM may lie anywhere else.
const TUint64 KHvArm64Gicd = 0x08000000;
const TUint64 KHvArm64Gicc = 0x08010000;
enum THvX64Reg
	{
	EHvX64Rax = 0,				// rax rcx rdx rbx rsp rbp rsi rdi r8 .. r15
	EHvX64Rip = 16, EHvX64Rflags = 17, EHvX64Cr0 = 18, EHvX64Cr3 = 19, EHvX64Cr4 = 20, EHvX64Efer = 21
	};

struct THvStats
	{
	TUint64 iRuns;				// world switches
	TUint64 iIrqExits;
	TUint64 iMmioKernel;		// device accesses the kernel answered (the interrupt controller)
	TUint64 iMmioUser;
	TUint64 iIdles;				// waits for an interrupt
	TUint64 iSysregs;			// trapped system registers / MSRs
	};

// one machine per channel: Open, Create once, SetReg, then one thread per vCPU that calls Run in a loop. The machine ends
// when the last handle closes.
struct THvMachineInfo
	{
	TUint64 iRamBase;			// where the guest sees its memory
	TUint64 iRamSize;			// whole MB
	TUint64 iRamHost;			// where the monitor has it: committed memory of its own, on a page boundary (RPheHv::Create fills this in)
	TUint32 iVcpus;				// 1 .. THvCaps::iMaxVcpus
	TUint32 iSpare;
	};

enum THvControl
	{
	EHvCtlCaps = 0,				// THvCaps* out
	EHvCtlCreate = 1,			// THvMachineInfo* in. The memory is pinned until the last handle closes
	EHvCtlRun = 2,				// vCPU, THvExit* in and out
	EHvCtlKick = 3,				// vCPU
	EHvCtlSetReg = 4,			// THvRegArg* in; only while the vCPU does not run (KErrInUse)
	EHvCtlGetReg = 5,			// THvRegArg* in and out
	EHvCtlSetIrq = 6,			// line, level
	EHvCtlStats = 7				// vCPU, THvStats* out
	};

struct THvRegArg { TUint32 iVcpu; TUint32 iReg; TUint64 iValue; };

#ifndef __KERNEL_MODE__
class RPheHv : public RBusLogicalChannel
	{
public:
	TInt Open() { return DoCreate(KPheHvName, TVersion(KHvVersion, 0, 0), KNullUnit, NULL, NULL, EOwnerProcess); }
	TInt Caps(THvCaps& aCaps) { return DoControl(EHvCtlCaps, &aCaps); }
	/// How many MB a machine can have now
	TInt RoomMb()
		{
		THvCaps c;
		return Caps(c) == KErrNone ? (TInt)c.iRoomMb : 0;
		}
	/// The machine, and aRam: its memory. KErrNoMemory: more than RoomMb
	TInt Create(const THvMachineInfo& aInfo, RChunk& aRam)
		{
		THvMachineInfo i(aInfo);
		if (i.iRamSize >> 20 > (TUint64)RoomMb()) return KErrNoMemory;		// (asked before the memory is taken: other programs need theirs meanwhile)
		TChunkCreateInfo c;
		c.SetNormal((TInt)i.iRamSize, (TInt)i.iRamSize);
		c.SetClearByte(0);
		c.SetPaging(TChunkCreateInfo::EUnpaged);
		TInt r = aRam.Create(c);
		if (r != KErrNone) return r;
		i.iRamHost = (TUint64)(TLinAddr)aRam.Base();
		r = DoControl(EHvCtlCreate, &i);
		if (r != KErrNone) aRam.Close();
		return r;
		}
	TInt Run(TInt aVcpu, THvExit& aExit) { return DoControl(EHvCtlRun, (TAny*)(TIntPtr)aVcpu, &aExit); }
	TInt Kick(TInt aVcpu) { return DoControl(EHvCtlKick, (TAny*)(TIntPtr)aVcpu); }
	TInt SetReg(TInt aVcpu, TUint aReg, TUint64 aValue) { THvRegArg a = { (TUint32)aVcpu, aReg, aValue }; return DoControl(EHvCtlSetReg, &a); }
	TInt GetReg(TInt aVcpu, TUint aReg, TUint64& aValue)
		{ THvRegArg a = { (TUint32)aVcpu, aReg, 0 }; const TInt r = DoControl(EHvCtlGetReg, &a); aValue = a.iValue; return r; }
	TInt SetIrq(TUint aLine, TBool aLevel) { return DoControl(EHvCtlSetIrq, (TAny*)(TIntPtr)aLine, (TAny*)(TIntPtr)aLevel); }
	TInt Stats(TInt aVcpu, THvStats& aStats) { return DoControl(EHvCtlStats, (TAny*)(TIntPtr)aVcpu, &aStats); }
	};

// the test of an architecture's back end: phehvtest.ldd, small guests without a monitor. Not in a normal image. It is loaded in
// place of phehv.ldd and has its name, because a logical device gets only the physical ones named after it
class RPheHvTest : public RBusLogicalChannel
	{
public:
	TInt Open() { return DoCreate(KPheHvName, TVersion(KHvVersion, 0, 0), KNullUnit, NULL, NULL, EOwnerProcess); }
	TInt Run() { return DoControl(0); }			// KErrNone = passed; the details are in the kernel's log
	};
#endif
#endif
