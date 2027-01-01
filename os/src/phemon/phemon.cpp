// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phemon.cpp -- a monitor on the serial line: what is running, how much memory and processor time it takes, the
// interrupts, starting a program, restart and power off. For an image without display and, in the smallest one, without
// a file server: it needs the kernel, euser and the ECOMM serial driver, nothing else.
//
// It runs in one of two ways:
//   * as the kernel's first user process (no loader in the image). Programs are then started from the ROM directly,
//     through the interface the file server's loader uses (E32Loader): an EXE of the ROM whose DLLs have no static data.
//   * as a program among others (a file server is there): programs are started with RProcess::Create.
// With a command line ("run phemon mem") it carries out that one command, writes to the debug port and ends.
//
// The architecture-dependent facts come from the kernel (phmon.h); this file is the same for every architecture.
#include <e32std.h>
#include <e32std_private.h>
#include <e32base.h>
#include <e32svr.h>
#include <e32power.h>
#include <e32rom.h>
#include <e32ldr.h>
#include <e32ldr_private.h>
#include <d32comm.h>
#include <u32hal.h>
#include <f32image.h>
#include "phmon.h"

const TInt KMaxLine = 256;		// a command with a public key as its argument fits
const TInt KMaxOut = 160;

static RBusDevComm gComm;
static TBool gCommOpen;			// EFalse: output goes to the kernel's debug port, no input
static TBool gInit;				// the kernel's first user process: no loader in this image

// ---- output

static void Write(const TDesC8& aText)
	{
	if (!gCommOpen)
		{
		RDebug::RawPrint(aText);
		return;
		}
	TRequestStatus s;
	gComm.Write(s, aText);
	User::WaitForRequest(s);
	}

static void Print(TRefByValue<const TDesC8> aFmt, ...)
	{
	VA_LIST list;
	VA_START(list, aFmt);
	TBuf8<KMaxOut> b;
	b.AppendFormatList(aFmt, list);
	VA_END(list);
	b.Append(_L8("\r\n"));
	Write(b);
	}

// bytes as K, or M from 10 MB on
static TPtrC8 Size(TInt64 aBytes, TDes8& aBuf)
	{
	aBuf.Zero();
	if (aBytes >= 10 * 1024 * 1024)
		{
		aBuf.AppendNum(aBytes >> 20);
		aBuf.Append(_L8(" MB"));
		}
	else
		{
		aBuf.AppendNum((aBytes + 1023) >> 10);
		aBuf.Append(_L8(" KB"));
		}
	return TPtrC8(aBuf);
	}

static TInt KernelInfo(TPhMonKernel& aInfo)
	{
	TPckg<TPhMonKernel> p(aInfo);
	return UserSvr::HalFunction(EHalGroupPlatformSpecific2, EPhMonKernel, &p, NULL);
	}

// ---- commands

static void CmdVersion()
	{
	TPhMonKernel k;
	const TVersion v = User::Version();
	if (KernelInfo(k) == KErrNone)
		Print(_L8("EKA2 %d.%d.%d, %s, build %s"), v.iMajor, v.iMinor, v.iBuild, k.iArch, k.iBuild);
	else
		Print(_L8("EKA2 %d.%d.%d (this kernel has no monitor support)"), v.iMajor, v.iMinor, v.iBuild);
	Print(_L8("%d processor(s), pointers of %d bits, %S"), UserSvr::HalFunction(EHalGroupKernel, EKernelHalNumLogicalCpus, NULL, NULL),
		sizeof(TAny*) * 8, gInit ? &_L8("no file server: programs start from the ROM") : &_L8("with a file server"));
	}

static void CmdUptime()
	{
	TInt us = 1000;
	UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &us, NULL);
	const TInt64 ms = (TInt64)User::NTickCount() * us / 1000;
	const TInt s = (TInt)(ms / 1000);
	Print(_L8("up %d d %02d:%02d:%02d.%03d"), s / 86400, s / 3600 % 24, s / 60 % 60, s % 60, (TInt)(ms % 1000));
	}

static void CmdMemory()
	{
	TBuf8<24> a, b, c;
#if defined(__SYMBIAN_LP64__)
	TMemoryInfoV2Buf m;                     // (TMemoryInfoV1 ends at 2 GB)
#else
	TMemoryInfoV1Buf m;
#endif
	if (UserHal::MemoryInfo(m) == KErrNone)
		{
		// the RAM figures of this record are the page allocator's
#if defined(__SYMBIAN_LP64__)
		const TInt64 total = m().iTotalRam;
		const TInt64 free = m().iFreeRam;
#else
		const TInt64 total = m().iTotalRamInBytes;
		const TInt64 free = m().iFreeRamInBytes;
#endif
		Print(_L8("RAM     %S total, %S free, %S in use"), &(const TDesC8&)Size(total, a), &(const TDesC8&)Size(free, b),
			&(const TDesC8&)Size(total - free, c));
		Print(_L8("free RAM exact: %Ld bytes"), free);
		Print(_L8("ROM     %S"), &(const TDesC8&)Size(m().iTotalRomInBytes, a));
		}
	TPhMonKernel k;
	if (KernelInfo(k) == KErrNone)
		{
		Print(_L8("kernel  heap %S (%S used in %d cells), up to %S"), &(const TDesC8&)Size(k.iHeapSize, a),
			&(const TDesC8&)Size(k.iHeapUsed, b), k.iHeapCells, &(const TDesC8&)Size(k.iHeapMax, c));
		Print(_L8("kernel  %d processes, %d threads, %d chunks"), k.iProcesses, k.iThreads, k.iChunks);
		}
	TInt size;
	const TInt used = User::AllocSize(size);
	Print(_L8("monitor %d cells, %d bytes"), used, size);
	}

static void CmdBanks()
	{
	TPhMonBank bank;
	TPckg<TPhMonBank> p(bank);
	TBuf8<24> a;
	TInt i = 0;
	for (; UserSvr::HalFunction(EHalGroupPlatformSpecific2, EPhMonRamBank, &p, (TAny*)(TUintPtr)i) == KErrNone; ++i)
		{
		TBuf8<20> lo, hi;
		lo.AppendNum(bank.iBase, EHex);
		hi.AppendNum(bank.iBase + bank.iSize, EHex);
		Print(_L8("bank %d  %S..%S  %S"), i, &lo, &hi, &(const TDesC8&)Size(bank.iSize, a));
		}
	if (!i)
		Print(_L8("this kernel does not say"));
	}

static void CmdInterrupts()
	{
	TPhMonKernel k;
	if (KernelInfo(k) != KErrNone)
		{
		Print(_L8("this kernel does not say"));
		return;
		}
	for (TInt i = 0; i < k.iCpus && i < KPhMonMaxCpus; ++i)
		Print(_L8("cpu %d   %u interrupts"), i, k.iIrqs[i]);
	TPhMonIrq irq;
	TPckg<TPhMonIrq> p(irq);
	for (TInt id = 0; UserSvr::HalFunction(EHalGroupPlatformSpecific2, EPhMonIrq, &p, (TAny*)(TUintPtr)id) == KErrNone; id = irq.iId + 1)
		Print(_L8("irq %3d %10u  %S  %s"), irq.iId, irq.iCount, irq.iBound ? &_L8("bound") : &_L8("     "), irq.iName);
	}

static void Narrow(const TDesC& aName, TDes8& aOut)
	{
	aOut.Zero();
	for (TInt i = 0; i < aName.Length() && aOut.Length() < aOut.MaxLength(); ++i)
		aOut.Append(aName[i] < 0x7F && aName[i] >= 0x20 ? (TUint8)aName[i] : (TUint8)'?');
	}

static void CmdProcesses()
	{
	TFindProcess f(_L("*"));
	TFullName name;
	Print(_L8("  id  prio  state    name"));
	while (f.Next(name) == KErrNone)
		{
		RProcess p;
		if (p.Open(f) != KErrNone)
			continue;
		TBuf8<64> n;
		Narrow(name, n);
		Print(_L8("%4d  %4d  %S  %S"), (TInt)p.Id().Id(), p.Priority(),
			p.ExitType() == EExitPending ? &_L8("running") : &_L8("ended  "), &n);
		p.Close();
		}
	}

static void CmdThreads()
	{
	TFindThread f(_L("*"));
	TFullName name;
	Print(_L8("  id  prio      cpu ms  name"));
	while (f.Next(name) == KErrNone)
		{
		RThread t;
		if (t.Open(f) != KErrNone)
			continue;
		TTimeIntervalMicroSeconds us(0);
		const TInt r = t.GetCpuTime(us);
		TBuf8<80> n;
		Narrow(name, n);
		if (t.ExitType() == EExitPending)
			Print(_L8("%4d  %4d  %10d  %S"), (TInt)t.Id().Id(), t.Priority(), r == KErrNone ? (TInt)(us.Int64() / 1000) : -1, &n);
		t.Close();
		}
	}

// the idle time of each processor: its null thread ("ekern.exe...::Null", "::Null1" ...), by the thread's creation order
static TInt IdleTimes(TInt64* aUs, TInt aMax)
	{
	TInt n = 0;
	TFindThread f(_L("ekern*::Null*"));
	TFullName name;
	while (n < aMax && f.Next(name) == KErrNone)
		{
		RThread t;
		if (t.Open(f) != KErrNone)
			continue;
		TTimeIntervalMicroSeconds us(0);
		if (t.GetCpuTime(us) == KErrNone)
			aUs[n++] = us.Int64();
		t.Close();
		}
	return n;
	}

static void CmdCpu()
	{
	TInt64 before[KPhMonMaxCpus], after[KPhMonMaxCpus];
	TPhMonKernel k0, k1;
	const TInt info = KernelInfo(k0);
	TInt freq = 0;
	UserSvr::HalFunction(EHalGroupKernel, EKernelHalFastCounterFrequency, &freq, NULL);
	const TInt n = IdleTimes(before, KPhMonMaxCpus);
	const TUint32 t0 = User::NTickCount();
	User::After(1000000);
	const TInt m = IdleTimes(after, KPhMonMaxCpus);
	TInt us = 1000;
	UserSvr::HalFunction(EHalGroupKernel, EKernelHalNTickPeriod, &us, NULL);
	const TInt64 span = (TInt64)(User::NTickCount() - t0) * us;
	if (info == KErrNone)
		KernelInfo(k1);
	Print(_L8("%d processor(s), fast counter %d Hz"), UserSvr::HalFunction(EHalGroupKernel, EKernelHalNumLogicalCpus, NULL, NULL), freq);
	for (TInt i = 0; i < n && i < m && span > 0; ++i)
		{
		TInt busy = 1000 - (TInt)((after[i] - before[i]) * 1000 / span);
		busy = busy < 0 ? 0 : busy;
		if (info == KErrNone && i < k0.iCpus)
			Print(_L8("cpu %d   %3d.%d %% busy, %d interrupts/s"), i, busy / 10, busy % 10, (TInt)((TInt64)(k1.iIrqs[i] - k0.iIrqs[i]) * 1000000 / span));
		else
			Print(_L8("cpu %d   %3d.%d %% busy"), i, busy / 10, busy % 10);
		}
	if (!n)
		Print(_L8("this kernel keeps no processor times"));
	}

// ---- starting programs

static const TRomEntry* RomFind(const TRomDir* aDir, const TDesC& aName)
	{
	for (TInt i = 0; aDir && i < aDir->EntryCount(); ++i)
		{
		const TRomEntry* e = aDir->SortedEntry(i);
		if (TPtrC((const TText*)e->iName, e->iNameLength).CompareF(aName) == 0)
			return e;
		}
	return NULL;
	}

// the ROM's directory sys\bin (UserSvr::RomRootDirectoryAddress points at the root directory)
static const TRomDir* RomBin()
	{
	const TRomEntry* sys = RomFind((const TRomDir*)UserSvr::RomRootDirectoryAddress(), _L("sys"));
	const TRomEntry* bin = sys ? RomFind((const TRomDir*)sys->iAddressLin, _L("bin")) : NULL;
	return bin ? (const TRomDir*)bin->iAddressLin : NULL;
	}

static const TRomEntry* RomFile(const TDesC8& aName)
	{
	TBuf<64> name;
	name.Copy(aName.Left(60));
	const TRomEntry* e = RomFind(RomBin(), name);
	if (!e && name.Locate('.') < 0)
		{
		name.Append(_L(".exe"));
		e = RomFind(RomBin(), name);
		}
	return e;
	}

static void CmdFiles()
	{
	const TRomDir* d = RomBin();
	if (!d)
		{
		Print(_L8("no sys\\bin in the ROM"));
		return;
		}
	for (TInt i = d->SubDirCount(); i < d->EntryCount(); ++i)
		{
		const TRomEntry* e = d->SortedEntry(i);
		TPtrC n((const TText*)e->iName, e->iNameLength);
		TBuf8<64> n8;
		Narrow(n.Left(60), n8);
		Print(_L8("%8d  %S"), e->iSize, &n8);
		}
	}

// what E32Image::Construct(const TRomImageHeader&) and LoadProcess of the file server's loader do for an EXE in the
// ROM. The DLLs it uses are resolved by the ROM builder; one with static data would need a code segment, which only the
// loader makes, so such an EXE is refused here.
static TInt CreateFromRom(const TDesC8& aName, const TDesC8& aArgs, RProcess& aProcess)
	{
	const TRomEntry* e = RomFile(aName);
	if (!e || !(e->iAtt & 0x80))					// KEntryAttXIP
		return KErrNotFound;
	const TRomImageHeader& a = *(const TRomImageHeader*)e->iAddressLin;
	if (a.iFlags & KImageDll)
		return KErrNotSupported;
	const TDllRefTable* refs = a.iDllRefTable;
	for (TInt i = 0; refs && i < refs->iNumberOfEntries; ++i)
		if (refs->iEntry[i]->iFlags & KRomImageFlagDataPresent)
			return KErrNotSupported;
	TProcessCreateInfo* info = new TProcessCreateInfo;
	if (!info)
		return KErrNoMemory;
	Mem::FillZ(&info->iUids, sizeof(*info) - _FOFF(TProcessCreateInfo, iUids));
	TPtrC n((const TText*)e->iName, e->iNameLength);
	info->iFileName = _L8("z:\\sys\\bin\\");
	const TInt base = info->iFileName.Length();
	for (TInt i = 0; i < n.Length(); ++i)
		info->iFileName.Append((TUint8)n[i]);
	info->iRootNameOffset = base;
	info->iRootNameLength = n.Length();
	const TInt dot = n.LocateReverse('.');
	info->iExtOffset = base + (dot < 0 ? n.Length() : dot);
	info->iUids = *(const TUidType*)&a.iUid1;
	info->iS = a.iS;
	info->iCodeSize = a.iCodeSize;
	info->iTextSize = a.iTextSize;
	info->iDataSize = a.iDataSize;
	info->iBssSize = a.iBssSize;
	info->iTotalDataSize = a.iTotalDataSize;
	info->iFileEntryPoint = a.iEntryPoint;
	info->iExportDir = a.iExportDir;
	info->iExportDirCount = a.iExportDirCount;
	info->iCodeLoadAddress = (TLinAddr)&a;
	info->iDataRunAddress = a.iDataBssLinearBase;
	info->iExceptionDescriptor = a.iExceptionDescriptor;
	info->iModuleVersion = a.iModuleVersion;
	info->iAttr = ECodeSegAttGlobal | (a.iFlags & KRomImageABIMask)
		| (a.iFlags & KRomImageFlagFixedAddressExe ? ECodeSegAttFixed : 0) | (a.iFlags & KRomImageSMPSafe ? ECodeSegAttSMPSafe : 0);
	info->iHeapSizeMin = a.iHeapSizeMin;
	info->iHeapSizeMax = a.iHeapSizeMax;
	info->iStackSize = a.iStackSize;
	info->iPriority = (TProcessPriority)a.iPriority;
	info->iOwnerType = EOwnerProcess;
	info->iClientHandle = KCurrentThreadHandle;
	// a running instance of the same EXE: its code segment is used again (E32Image::CheckRomXIPAlreadyLoaded)
	TFindCodeSeg find;
	Mem::FillZ(&find, sizeof(find) - sizeof(find.iName));
	find.iRomImgHdr = &a;
	TInt r = KErrNone;
	E32Loader::CodeSegDeferDeletes();
	TAny* h = NULL;
	E32Loader::CodeSegNext(h, find);
	if (h)
		{
		info->iHandle = h;
		r = E32Loader::CodeSegOpen(h, 0);
		if (r == KErrNone)
			{
			// (its file name may be the one the kernel gave the first process: this program keeps its own)
			TCodeSegCreateInfo* seg = new TCodeSegCreateInfo;
			if (seg)
				{
				E32Loader::CodeSegInfo(h, *seg);
				seg->iFileName = info->iFileName;
				seg->iRootNameOffset = info->iRootNameOffset;
				seg->iRootNameLength = info->iRootNameLength;
				seg->iExtOffset = info->iExtOffset;
				*(TCodeSegCreateInfo*)info = *seg;
				delete seg;
				}
			else
				r = KErrNoMemory;
			}
		}
	E32Loader::CodeSegEndDeferDeletes();
	if (r == KErrNone)
		r = E32Loader::ProcessCreate(*info, aArgs.Length() ? &aArgs : NULL);
	if (r == KErrNone)
		{
		info->iClientProcessHandle = info->iProcessHandle;
		r = E32Loader::ProcessLoaded(*info);
		RProcess loading;							// the loader's own handle; the client's is iFinalHandle
		loading.SetHandle(info->iProcessHandle);
		if (r != KErrNone)
			loading.Terminate(r);
		loading.Close();
		}
	if (r == KErrNone)
		aProcess.SetHandle(info->iFinalHandle);
	E32Loader::CodeSegClose(NULL);					// frees the code segments nothing uses any more, as the loader does
	delete info;
	return r;
	}

static void CmdRun(const TDesC8& aArgs)
	{
	const TInt space = aArgs.Locate(' ');
	const TPtrC8 name(space < 0 ? TPtrC8(aArgs) : aArgs.Left(space));
	const TPtrC8 args(space < 0 ? TPtrC8() : aArgs.Mid(space + 1));
	if (!name.Length())
		{
		Print(_L8("run <program> [arguments]"));
		return;
		}
	RProcess p;
	TInt r;
	if (gInit)
		{
		// the command line crosses the kernel as the bytes of a 16-bit descriptor, as RProcess::Create passes it
		TBuf<KMaxLine> args16;
		args16.Copy(args);
		r = CreateFromRom(name, TPtrC8((const TUint8*)args16.Ptr(), args16.Size()), p);
		}
	else
		{
		TBuf<KMaxLine> name16, args16;
		name16.Copy(name);
		args16.Copy(args);
		r = p.Create(name16, args16);
		}
	if (r != KErrNone)
		{
		Print(_L8("cannot start %S (%d)"), &name, r);
		return;
		}
	TRequestStatus s;
	p.Logon(s);
	Print(_L8("started, process %d"), (TInt)p.Id().Id());
	p.Resume();
	// a program that ends soon is reported here; a longer one goes on in the background
	RTimer timer;
	timer.CreateLocal();
	TRequestStatus t;
	timer.After(t, 5000000);
	User::WaitForRequest(s, t);
	if (s == KRequestPending)
		{
		p.LogonCancel(s);
		User::WaitForRequest(s);
		Print(_L8("still running: \"ps\" lists it"));
		}
	else
		{
		timer.Cancel();
		User::WaitForRequest(t);
		TBuf8<20> cat;
		Narrow(p.ExitCategory(), cat);
		if (p.ExitType() == EExitPanic)
			Print(_L8("ended by a panic: %S %d"), &cat, p.ExitReason());
		else
			Print(_L8("ended, reason %d"), p.ExitReason());
		}
	timer.Close();
	p.Close();
	}

static void CmdKill(const TDesC8& aArgs)
	{
	TInt id = 0;
	TLex8 lex(aArgs);
	if (lex.Val(id) != KErrNone)
		{
		Print(_L8("kill <process id>"));
		return;
		}
	RProcess p;
	TInt r = p.Open(TProcessId(id));
	if (r == KErrNone)
		{
		p.Kill(KErrAbort);
		p.Close();
		}
	Print(_L8("kill %d: %d"), id, r);
	}

// ---- the end of the session

static void CmdPower(TPowerState aState)
	{
	Print(aState == EPwOff ? _L8("power off") : _L8("restart"));
	User::After(50000);
	TInt r = Power::EnableWakeupEvents(aState);
	if (r == KErrNone)
		r = Power::PowerDown();
	Print(_L8("the kernel refused (%d)"), r);
	}

static TInt BadThread(TAny*)
	{
	User::SetCritical(User::ENotCritical);		// the threads of the first process are born critical: this one may die
	return *(volatile TInt*)0x10u;
	}

static void CmdCrash(const TDesC8& aArgs)
	{
	if (aArgs == _L8("user"))
		{
		RThread t;
		TInt r = t.Create(_L("crashtest"), &BadThread, 0x1000, NULL, NULL);
		if (r != KErrNone)
			{
			Print(_L8("no thread (%d)"), r);
			return;
			}
		TRequestStatus s;
		t.Logon(s);
		t.Resume();
		User::WaitForRequest(s);
		TBuf8<20> cat;
		Narrow(t.ExitCategory(), cat);
		Print(_L8("the thread ended: %S %d"), &cat, t.ExitReason());
		t.Close();
		}
	else if (aArgs == _L8("fault") || aArgs == _L8("access"))
		{
		Print(_L8("a deliberate kernel crash"));
		User::After(50000);
		const TInt kind = aArgs == _L8("fault") ? EPhMonCrashFault : EPhMonCrashAccess;
		const TInt r = UserSvr::HalFunction(EHalGroupPlatformSpecific2, EPhMonCrash, (TAny*)(TUintPtr)kind, NULL);
		Print(_L8("no crash (%d)"), r);
		}
	else
		Print(_L8("crash user | fault | access   (a user thread; Kern::Fault; a bad address in the kernel)"));
	}

static void CmdHelp()
	{
	Print(_L8("help                 this list"));
	Print(_L8("ver                  kernel version, architecture, build"));
	Print(_L8("uptime               time since the kernel started"));
	Print(_L8("mem                  RAM, ROM, the kernel heap"));
	Print(_L8("banks                the RAM banks the boot code found"));
	Print(_L8("cpu                  load of each processor, over one second"));
	Print(_L8("irq                  interrupts taken, by processor and by source"));
	Print(_L8("ps, threads          processes; threads with their processor time"));
	Print(_L8("files                the programs in the ROM"));
	Print(_L8("run <program> [args] start a program"));
	if (!gInit)
		Print(_L8("run phefile          the file commands: drives, dir, type, write, copy, del, check"));
	Print(_L8("kill <id>            end a process"));
	Print(_L8("crash <kind>         test the crash report"));
	Print(_L8("restart, off         restart, power off"));
	}

static void Execute(const TDesC8& aLine)
	{
	const TInt space = aLine.Locate(' ');
	const TPtrC8 cmd(space < 0 ? TPtrC8(aLine) : aLine.Left(space));
	const TPtrC8 args(space < 0 ? TPtrC8() : aLine.Mid(space + 1));
	if (cmd == _L8("help") || cmd == _L8("?"))
		CmdHelp();
	else if (cmd == _L8("ver"))
		CmdVersion();
	else if (cmd == _L8("uptime"))
		CmdUptime();
	else if (cmd == _L8("mem"))
		CmdMemory();
	else if (cmd == _L8("banks"))
		CmdBanks();
	else if (cmd == _L8("cpu"))
		CmdCpu();
	else if (cmd == _L8("irq"))
		CmdInterrupts();
	else if (cmd == _L8("ps"))
		CmdProcesses();
	else if (cmd == _L8("threads"))
		CmdThreads();
	else if (cmd == _L8("files"))
		CmdFiles();
	else if (cmd == _L8("run"))
		CmdRun(args);
	else if (cmd == _L8("kill"))
		CmdKill(args);
	else if (cmd == _L8("crash"))
		CmdCrash(args);
	else if (cmd == _L8("restart"))
		CmdPower(EPwRestart);
	else if (cmd == _L8("off"))
		CmdPower(EPwOff);
	else if (cmd.Length())
		Print(_L8("unknown: %S (help lists the commands)"), &cmd);
	}

// one line from the serial port, echoed; backspace works, other control characters are left out
static void ReadLine(TDes8& aLine)
	{
	aLine.Zero();
	for (;;)
		{
		TBuf8<1> c;
		TRequestStatus s;
		gComm.Read(s, c, 1);
		User::WaitForRequest(s);
		if (s != KErrNone || !c.Length())
			{
			if (s != KErrNone && s != KErrCommsLineFail)
				User::After(100000);			// a port that fails at once must not become a busy loop
			continue;
			}
		const TUint ch = c[0];
		if (ch == '\r' || ch == '\n')
			{
			Write(_L8("\r\n"));
			return;
			}
		if (ch == 8 || ch == 127)
			{
			if (aLine.Length())
				{
				aLine.SetLength(aLine.Length() - 1);
				Write(_L8("\b \b"));
				}
			}
		else if (ch >= 32 && ch < 127 && aLine.Length() < aLine.MaxLength())
			{
			aLine.Append(ch);
			Write(c);
			}
		}
	}

static TBool HasLoader()
	{
	TFindServer f(_L("!Loader"));
	TFullName name;
	return f.Next(name) == KErrNone;
	}

GLDEF_C TInt E32Main()
	{
	if (User::CommandLineLength())
		{
		TBuf<KMaxLine> args;
		if (User::CommandLineLength() <= args.MaxLength())
			User::CommandLine(args);
		TBuf8<KMaxLine> line;
		line.Copy(args);
		gInit = !HasLoader();
		Execute(line);
		return KErrNone;
		}
	gInit = !HasLoader();
	User::RenameProcess(_L("phemon"));
	if (gInit)
		UserSvr::FsRegisterThread();			// the right to create processes (E32Loader), which no loader holds here
	TInt r = gComm.Open(0);
	if (r == KErrNone)
		{
		TCommConfig cfg;
		gComm.Config(cfg);
		cfg().iRate = EBps115200;
		cfg().iDataBits = EData8;
		cfg().iStopBits = EStop1;
		cfg().iParity = EParityNone;
		cfg().iHandshake = 0;
		cfg().iTerminatorCount = 0;
		gComm.SetConfig(cfg);
		gCommOpen = ETrue;
		}
	else
		RDebug::Printf("phemon: no serial port driver (%d): output only", r);
	Write(_L8("\r\n"));
	Print(_L8("Phorepoc serial monitor"));
	CmdVersion();
	CmdUptime();
	CmdMemory();
	if (!gCommOpen)
		{
		User::WaitForAnyRequest();
		return r;
		}
	for (;;)
		{
		TBuf8<KMaxLine> line;
		Write(_L8("phemon> "));
		ReadLine(line);
		line.TrimAll();
		Execute(line);
		}
	}
