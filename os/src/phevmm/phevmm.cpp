// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phevmm.cpp -- the monitor program of a virtual machine: it makes the machine through the kernel's driver (phehv.h), loads
// an arm64 Linux kernel, answers the guest's device accesses and runs one thread per virtual processor.
//
//   phevmm --selftest                      the hypervisor's own test, no guest needed
//   phevmm --caps                          what this machine can do
//   phevmm [--config=<file>] [--key=value ...]
// Without --config the first \phevmm\guest.cfg on C:, E:, D: or Z: is read: one key=value per line, # starts a comment.
//   kernel=<Image>  initrd=<file>  cmdline=<text>  mem=<MB>  cpus=<n>
//   disk=<image file>       up to 4; a file that cannot be written is a read-only disk
//   console=debug|serial    the kernel's debug port (output only), or the first serial port (Ctrl-A x ends the machine)
//   stats=<seconds>         print what the virtual processors did, that often
//
// The devices are plain logic in vmdev.h and virtio.h, the start of the guest is in armboot.h; both have a host test.
// Provenance: derived: new code (Phorepoc). not-read: kvmtool, KVM (GPL).
#include <e32std.h>
#include <e32std_private.h>
#include <e32base.h>
#include <e32math.h>
#include <e32svr.h>
#include <f32file.h>
#include <d32comm.h>
#include "phehv.h"
#include "armboot.h"
#include "virtio.h"

const TInt KMaxDisks = 4;
const TInt KMaxVirtio = KMaxDisks + 1;				// the console, then the disks
const TInt KVmStack = 0x4000;
// a guest competes with the programs of the system for the processors: it gets what they leave
const TThreadPriority KVcpuPriority = EPriorityLess;

enum TVmEnd { EVmRunning = 0, EVmOff, EVmReset, EVmFailed, EVmUser };

struct TVmConfig
	{
	TFileName iKernel, iInitrd, iDisk[KMaxDisks];
	TBuf8<1024> iCmdLine;
	TInt iDisks, iMem, iCpus, iStats;
	TBool iSerial;
	};

static TVmConfig Cfg;
static RPheHv Hv;
static RFs Fs;
static TUint8* Ram;
static RMutex Lock;							// the devices
static RSemaphore Done;						// a thread has something for the main one
static volatile TInt End;					// TVmEnd
static volatile TInt Kernel1st;				// ms from the start of the program to the guest's first instruction
static TUint StartTick;

// ---- messages and the guest's output: a ring that one thread empties, so that a slow line does not hold a processor

const TInt KRing = 0x4000;
static TUint8 Ring[KRing];
static volatile TInt RingHead, RingTail;
static RSemaphore RingSem;
static RFastLock RingLock;
static RBusDevComm Comm;
static TBool CommOpen;

static void Emit(const TDesC8& aText)
	{
	if (!CommOpen) { RDebug::RawPrint(aText); return; }
	TRequestStatus s;
	Comm.Write(s, aText);
	User::WaitForRequest(s);
	}

static void Queue(const TUint8* aData, TInt aLen)
	{
	RingLock.Wait();
	const TBool wake = RingHead == RingTail;
	for (TInt i = 0; i < aLen; ++i)
		{
		const TInt next = (RingHead + 1) % KRing;
		while (next == RingTail) { RingSem.Signal(); User::After(2000); }		// full: the guest waits for the line
		Ring[RingHead] = aData[i];
		__atomic_store_n(&RingHead, next, __ATOMIC_RELEASE);
		}
	RingLock.Signal();
	if (wake) RingSem.Signal();
	}

static TInt OutThread(TAny*)
	{
	for (;;)
		{
		RingSem.Wait();
		for (;;)
			{
			const TInt head = __atomic_load_n(&RingHead, __ATOMIC_ACQUIRE), tail = RingTail;
			if (head == tail) break;
			const TInt n = Min(head > tail ? head - tail : KRing - tail, 128);
			Emit(TPtrC8(Ring + tail, n));
			__atomic_store_n(&RingTail, (tail + n) % KRing, __ATOMIC_RELEASE);
			}
		}
	}

static void Print(TRefByValue<const TDesC8> aFmt, ...)
	{
	VA_LIST list;
	VA_START(list, aFmt);
	TBuf8<300> b(_L8("[vm] "));
	b.AppendFormatList(aFmt, list);
	VA_END(list);
	b.Append(_L8("\r\n"));
	Queue(b.Ptr(), b.Length());
	}

static void DrainOutput() { for (TInt i = 0; i < 100 && RingHead != RingTail; ++i) User::After(20000); User::After(20000); }
static TInt Ms() { return (TInt)(User::NTickCount() - StartTick); }		// (the nanokernel's tick: 1 ms)

class TConsoleOut : public MVmOut { public: void Out(const TVm8* aData, int aLen) { Queue(aData, aLen); } };
class TLine : public MVmLine { public: void Line(bool aLevel) { Hv.SetIrq(iLine, aLevel); } TInt iLine; };

// ---- the disks

class TFileDisk : public MVmDisk
	{
public:
	TInt Open(const TDesC& aName, TVm64& aSize, TBool& aReadOnly)
		{
		aReadOnly = EFalse;
		TInt r = iFile.Open(Fs, aName, EFileWrite | EFileShareExclusive);
		if (r != KErrNone) { aReadOnly = ETrue; r = iFile.Open(Fs, aName, EFileRead | EFileShareReadersOnly); }
		TInt size = 0;
		if (r == KErrNone) r = iFile.Size(size);
		aSize = (TUint)size;
		return r;
		}
	void Close() { iFile.Close(); }
	bool Read(TVm64 aPos, TVm8* aTo, TVm32 aLen)
		{ TPtr8 p(aTo, 0, (TInt)aLen); return iFile.Read((TInt)aPos, p, (TInt)aLen) == KErrNone && p.Length() == (TInt)aLen; }
	bool Write(TVm64 aPos, const TVm8* aFrom, TVm32 aLen) { return iFile.Write((TInt)aPos, TPtrC8(aFrom, (TInt)aLen)) == KErrNone; }
	bool Flush() { return iFile.Flush() == KErrNone; }
private:
	RFile iFile;
	};

// everything a guest talks to; made anew for each start
struct TMachine
	{
	TConsoleOut iOut;
	TLine iUartLine, iLines[KMaxVirtio];
	TPl011 iUart;
	TVirtioConsole iCon;
	TVirtioBlk iBlk[KMaxDisks];
	TFileDisk iFiles[KMaxDisks];
	TVirtioMmio* iVirtio[KMaxVirtio];
	TInt iCount, iOpen;
	};
static TMachine* M;

static TVmDevice* Device(TUint64 aAddr, TUint& aOff)
	{
	aOff = (TUint)aAddr & (KVmWindow - 1);
	if (aAddr - KVmUart < KVmWindow) return &M->iUart;
	const TUint64 n = (aAddr - KVmVirtio) / KVmWindow;
	return aAddr >= KVmVirtio && n < (TUint64)M->iCount ? M->iVirtio[(TInt)n] : NULL;
	}

static void Finish(TVmEnd aWhy)
	{
	TInt none = EVmRunning;
	if (__atomic_compare_exchange_n(&End, &none, (TInt)aWhy, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) Done.Signal();
	}

static TInt VcpuThread(TAny* aIndex)
	{
	const TInt i = (TInt)(TIntPtr)aIndex;
	THvExit e;
	Mem::FillZ(&e, sizeof(e));
	TInt strays = 0;
	while (End == EVmRunning)
		{
		const TInt r = Hv.Run(i, e);
		if (r != KErrNone) { Print(_L8("processor %d: Run %d"), i, r); Finish(EVmFailed); break; }
		switch (e.iReason)
			{
			case EHvExitKicked: break;
			case EHvExitMmio:
				{
				TUint off;
				Lock.Wait();
				TVmDevice* d = Device(e.iAddr, off);
				if (!d) { if (!e.iWrite) e.iData = 0; }
				else if (e.iWrite) d->Write(off, e.iSize, e.iData);
				else e.iData = d->Read(off, e.iSize);
				Lock.Signal();
				if (!d && ++strays <= 5)
					Print(_L8("processor %d: nothing at %Lx (%d bytes, write %d), pc %Lx"), i, e.iAddr, e.iSize, e.iWrite, e.iPc);
				break;
				}
			case EHvExitPowerOff: Finish(EVmOff); break;
			case EHvExitReset: Finish(EVmReset); break;
			case EHvExitUnknownCall: e.iData = ~(TUint64)0; break;			// "not supported"
			default:
				Print(_L8("processor %d cannot go on: exit %d, address %Lx, code %Lx, pc %Lx"), i, e.iReason, e.iAddr, e.iData, e.iPc);
				Finish(EVmFailed);
			}
		}
	return KErrNone;
	}

// characters from the serial port to the guest's console
static TInt InputThread(TAny*)
	{
	TBool escape = EFalse;
	for (;;)
		{
		TBuf8<64> b;
		TRequestStatus s;
		Comm.ReadOneOrMore(s, b);
		User::WaitForRequest(s);
		if (s.Int() != KErrNone) { User::After(100000); continue; }
		TBuf8<64> out;
		for (TInt i = 0; i < b.Length(); ++i)
			{
			if (escape) { escape = EFalse; if (b[i] == 'x') { Finish(EVmUser); return KErrNone; } }
			else if (b[i] == 1) { escape = ETrue; continue; }
			out.Append(b[i]);
			}
		for (TInt at = 0, tries = 0; at < out.Length() && tries < 200; ++tries)
			{	// a console that the guest has not opened takes nothing
			Lock.Wait();
			TInt n = M->iCon.Input(out.Ptr() + at, out.Length() - at);
			if (!n) n = M->iUart.Input(out.Ptr() + at, out.Length() - at);
			Lock.Signal();
			at += n;
			if (!n) User::After(10000);
			}
		}
	}

// ---- loading

static TInt Load(const TDesC& aName, TInt aLen, TUint8* aTo)
	{
	RFile f;
	TInt r = f.Open(Fs, aName, EFileRead | EFileShareReadersOnly);
	if (r != KErrNone) return r;
	for (TInt at = 0; at < aLen && r == KErrNone; )
		{
		const TInt n = Min(aLen - at, 0x100000);
		TPtr8 p(aTo + at, 0, n);
		r = f.Read(at, p, n);
		if (r == KErrNone && p.Length() != n) r = KErrCorrupt;
		at += n;
		}
	f.Close();
	return r;
	}

static TInt SizeOf(const TDesC& aName, TInt& aSize, TUint8* aHead)
	{
	RFile f;
	aSize = 0;
	TInt r = f.Open(Fs, aName, EFileRead | EFileShareReadersOnly);
	if (r != KErrNone) return r;
	r = f.Size(aSize);
	if (r == KErrNone && aHead) { Mem::FillZ(aHead, 64); TPtr8 p(aHead, 0, 64); r = f.Read(0, p, 64); }
	f.Close();
	return r;
	}

static TInt LoadGuest(TUint64& aEntry, TUint64& aDtb)
	{
	TUint64 head[8];
	TInt size, initrd = 0;
	TInt r = SizeOf(Cfg.iKernel, size, (TUint8*)head);
	if (r != KErrNone) { Print(_L8("kernel: error %d"), r); return r; }
	TVm64 offset, mem;
	const TArmImage kind = ArmImageCheck((const TVm8*)head, (TUint)size, offset, mem);
	if (kind != EArmImageOk)
		{
		Print(kind == EArmImageCompressed ? _L8("kernel: a compressed file; unpack it to an arm64 \"Image\" first") : _L8("kernel: not an arm64 \"Image\""));
		return KErrNotSupported;
		}
	if (Cfg.iInitrd.Length() && (r = SizeOf(Cfg.iInitrd, initrd, NULL)) != KErrNone) { Print(_L8("initrd: error %d"), r); return r; }
	TArmLayout at;
	const TUint64 ram = (TUint64)Cfg.iMem << 20;
	if (!ArmPlace(ram, offset, mem, (TUint)initrd, at)) { Print(_L8("%d MB are too little for this guest"), Cfg.iMem); return KErrNoMemory; }
	r = Load(Cfg.iKernel, size, Ram + (at.iKernel - KVmRamBase));
	if (r == KErrNone && initrd) r = Load(Cfg.iInitrd, initrd, Ram + (at.iInitrd - KVmRamBase));
	if (r != KErrNone) { Print(_L8("reading the guest: error %d"), r); return r; }
	TArmBoot b;
	b.iRamSize = ram; b.iCpus = Cfg.iCpus; b.iVirtio = M->iCount;
	b.iInitrd = at.iInitrd; b.iInitrdSize = (TUint)initrd;
	b.iCmdLine = (const char*)Cfg.iCmdLine.PtrZ();
	for (TUint i = 0; i < sizeof(b.iSeed); ++i) b.iSeed[i] = (TUint8)Math::Random();
	if (ArmDeviceTree(Ram + (at.iDtb - KVmRamBase), 0x10000, b) < 0) return KErrOverflow;
	aEntry = at.iKernel;
	aDtb = at.iDtb;
	return KErrNone;
	}

// ---- one life of the guest: from its first instruction to power off

static TInt CreateDevices()
	{
	M = new TMachine;
	if (!M) return KErrNoMemory;
	M->iUartLine.iLine = KVmUartLine;
	M->iUart.Set(&M->iOut, &M->iUartLine);
	TGuestMem g;
	g.iHost = Ram; g.iBase = KVmRamBase; g.iSize = (TUint64)Cfg.iMem << 20;
	M->iCon.SetOut(&M->iOut);
	M->iVirtio[0] = &M->iCon;
	M->iCount = 1;
	for (TInt i = 0; i < Cfg.iDisks; ++i)
		{
		TVm64 size; TBool ro;
		const TInt r = M->iFiles[i].Open(Cfg.iDisk[i], size, ro);
		if (r != KErrNone) { Print(_L8("disk %d: error %d"), i, r); return r; }
		M->iOpen = i + 1;
		Print(_L8("disk %d: %d KB%S"), i, (TInt)(size >> 10), ro ? &_L8(", read only") : &KNullDesC8());
		M->iBlk[i].SetDisk(&M->iFiles[i], size, ro);
		M->iVirtio[M->iCount++] = &M->iBlk[i];
		}
	for (TInt i = 0; i < M->iCount; ++i) { M->iLines[i].iLine = KVmVirtioLine + i; M->iVirtio[i]->Set(g, &M->iLines[i]); }
	return KErrNone;
	}

static void PrintStats(RThread* aThreads, TInt aCount, TInt64* aLast, TInt aSeconds)
	{
	for (TInt i = 0; i < aCount; ++i)
		{
		THvStats s;
		if (Hv.Stats(i, s) != KErrNone) return;
		TTimeIntervalMicroSeconds t(0);
		aThreads[i].GetCpuTime(t);
		const TInt us = (TInt)(t.Int64() - aLast[i]);
		aLast[i] = t.Int64();
		Print(_L8("processor %d: %d ms total; runs %Ld irq %Ld gic %Ld device %Ld idle %Ld sysreg %Ld"), i, (TInt)(t.Int64() / 1000),
			s.iRuns, s.iIrqExits, s.iMmioKernel, s.iMmioUser, s.iIdles, s.iSysregs);
		if (aSeconds) Print(_L8("processor %d: busy %d.%02d %% of the last %d s"), i, us / (aSeconds * 10000), us / (aSeconds * 100) % 100, aSeconds);
		}
	}

static TVmEnd RunOnce()
	{
	RChunk ram;
	THvMachineInfo info;
	Mem::FillZ(&info, sizeof(info));
	info.iRamBase = KVmRamBase; info.iRamSize = (TUint64)Cfg.iMem << 20; info.iVcpus = Cfg.iCpus;
	End = EVmRunning;
	TInt r = Hv.Open();
	if (r == KErrNone) r = Hv.Create(info, ram);
	if (r != KErrNone) { Print(_L8("no machine: error %d"), r); Hv.Close(); return EVmFailed; }
	Ram = ram.Base();
	RThread t[KHvMaxVcpus];
	TInt64 last[KHvMaxVcpus];
	TInt threads = 0;
	TUint64 entry = 0, dtb = 0;
	r = CreateDevices();
	if (r == KErrNone) r = LoadGuest(entry, dtb);
	if (r == KErrNone) r = Hv.SetReg(0, EHvArm64Pc, entry);
	if (r == KErrNone) r = Hv.SetReg(0, EHvArm64X0, dtb);
	Kernel1st = Ms();
	if (r == KErrNone) Print(_L8("%d MB, %d processors; the guest starts %d ms after the monitor"), Cfg.iMem, Cfg.iCpus, Kernel1st);
	for (TInt i = 0; i < Cfg.iCpus && r == KErrNone; ++i)
		{
		TBuf<8> n;
		n.Format(_L("vcpu%d"), i);
		last[i] = 0;
		r = t[i].Create(n, &VcpuThread, KVmStack, NULL, (TAny*)(TIntPtr)i);
		if (r == KErrNone) { ++threads; t[i].SetPriority(KVcpuPriority); t[i].Resume(); }
		}
	if (r != KErrNone) { Print(_L8("the guest was not started: error %d"), r); End = EVmFailed; }
	RThread in;
	TBool haveIn = EFalse;
	if (r == KErrNone && CommOpen && in.Create(_L("vmin"), &InputThread, KVmStack, NULL, NULL) == KErrNone) { haveIn = ETrue; in.Resume(); }
	while (End == EVmRunning)
		{
		if (!Cfg.iStats) { Done.Wait(); continue; }
		if (Done.Wait(Cfg.iStats * 1000000) == KErrTimedOut) PrintStats(t, threads, last, Cfg.iStats);
		}
	if (haveIn) { Comm.ReadCancel(); in.Kill(KErrNone); in.Close(); }
	for (TInt i = 0; i < threads; ++i)
		{
		TRequestStatus s;
		t[i].Logon(s);
		Hv.Kick(i);
		User::WaitForRequest(s);
		if (t[i].ExitType() == EExitPanic) { TExitCategoryName c = t[i].ExitCategory(); TBuf8<16> c8; c8.Copy(c); Print(_L8("processor %d: panic %S %d"), i, &c8, t[i].ExitReason()); }
		}
	PrintStats(t, threads, last, 0);
	for (TInt i = 0; i < threads; ++i) t[i].Close();
	Hv.Close();						// the machine ends here; the memory with the last handle
	ram.Close();
	if (M) { for (TInt i = 0; i < M->iOpen; ++i) M->iFiles[i].Close(); }
	delete M;
	M = NULL;
	return (TVmEnd)End;
	}

// ---- the settings

static TBool Is(const TDesC8& aKey, const TDesC8& aName) { return aKey.CompareF(aName) == 0; }

static TInt Setting(const TDesC8& aText)
	{
	const TInt eq = aText.Locate('=');
	if (eq <= 0) return KErrArgument;
	const TPtrC8 key(aText.Left(eq)), val(aText.Mid(eq + 1));
	TInt n = 0;
	TLex8 lex(val);
	const TBool number = lex.Val(n) == KErrNone;
	TFileName* name = NULL;
	if (Is(key, _L8("kernel"))) name = &Cfg.iKernel;
	else if (Is(key, _L8("initrd"))) name = &Cfg.iInitrd;
	else if (Is(key, _L8("disk"))) { if (Cfg.iDisks == KMaxDisks) return KErrOverflow; name = &Cfg.iDisk[Cfg.iDisks++]; }
	if (name) { if (val.Length() > name->MaxLength()) return KErrOverflow; name->Copy(val); return KErrNone; }
	if (Is(key, _L8("cmdline"))) { if (val.Length() >= Cfg.iCmdLine.MaxLength()) return KErrOverflow; Cfg.iCmdLine = val; return KErrNone; }
	if (Is(key, _L8("console"))) { Cfg.iSerial = val == _L8("serial"); return Cfg.iSerial || val == _L8("debug") ? KErrNone : KErrArgument; }
	if (!number) return KErrArgument;
	if (Is(key, _L8("mem"))) { if (n < 16 || n > 2047) return KErrArgument; Cfg.iMem = n; return KErrNone; }
	if (Is(key, _L8("cpus"))) { if (n < 1 || n > KHvMaxVcpus) return KErrArgument; Cfg.iCpus = n; return KErrNone; }
	if (Is(key, _L8("stats"))) { if (n < 0 || n > 1000) return KErrArgument; Cfg.iStats = n; return KErrNone; }
	return KErrNotFound;
	}

static TInt ReadConfig(const TDesC& aName)
	{
	TInt size;
	TInt r = SizeOf(aName, size, NULL);
	if (r != KErrNone) return r;
	if (size > 0x4000) return KErrTooBig;
	HBufC8* b = HBufC8::New(size + 1);
	if (!b) return KErrNoMemory;
	TPtr8 p(b->Des());
	r = Load(aName, size, (TUint8*)p.Ptr());
	p.SetLength(r == KErrNone ? size : 0);
	for (TInt at = 0, line = 1; at < p.Length(); ++line)
		{
		TPtrC8 rest(p.Mid(at));
		const TInt nl = rest.Locate('\n');
		TPtrC8 l(nl < 0 ? rest : rest.Left(nl));
		at += l.Length() + 1;
		while (l.Length() && l[l.Length() - 1] <= ' ') l.Set(l.Left(l.Length() - 1));
		if (!l.Length() || l[0] == '#') continue;
		const TInt e = Setting(l);
		if (e != KErrNone) { Print(_L8("settings, line %d: error %d"), line, e); r = e; }
		}
	delete b;
	return r;
	}

// the command line's next word; quotes keep spaces: --cmdline="console=ttyAMA0 quiet"
static TBool NextWord(TLex& aLex, TDes8& aWord)
	{
	aWord.Zero();
	aLex.SkipSpace();
	TBool quoted = EFalse;
	while (!aLex.Eos() && (quoted || !aLex.Peek().IsSpace()))
		{
		const TChar c = aLex.Get();
		if (c == '"') quoted = !quoted;
		else if (aWord.Length() < aWord.MaxLength()) aWord.Append((TUint)c);
		}
	return aWord.Length() > 0;
	}

static TInt ShowCaps()
	{
	THvCaps c;
	TInt r = Hv.Open();
	if (r == KErrNone) r = Hv.Caps(c);
	Hv.Close();
	if (r != KErrNone) Print(_L8("the kernel has no virtual machine driver, or this program may not use it: error %d"), r);
	else if (c.iArch == EHvArchNone) { Print(_L8("this machine cannot run virtual machines: error %d"), c.iWhy); r = c.iWhy; }
	else Print(_L8("virtual machines: architecture %d, up to %d processors, %d address bits, %d interrupt lines"), c.iArch, c.iMaxVcpus, c.iPhysBits, c.iIrqLines);
	return r;
	}

static TInt SelfTest()
	{
	TInt r = Hv.Open();
	if (r == KErrNone) r = Hv.SelfTest();
	Hv.Close();
	if (r == KErrNone) Print(_L8("self test passed"));
	else Print(_L8("self test: error %d (the kernel's log has the details)"), r);
	return r;
	}

static TInt OpenSerial()
	{
	User::LoadPhysicalDevice(_L("EUART"));			// (built into many kernels: the errors say nothing)
	User::LoadLogicalDevice(_L("ECOMM"));
	TInt r = Comm.Open(0);
	if (r != KErrNone) return r;
	TCommConfig cfg;
	Comm.Config(cfg);
	TCommConfigV01& c = cfg();
	c.iRate = EBps115200; c.iDataBits = EData8; c.iStopBits = EStop1; c.iParity = EParityNone; c.iHandshake = 0; c.iTerminatorCount = 0;
	r = Comm.SetConfig(cfg);
	CommOpen = r == KErrNone;
	if (!CommOpen) Comm.Close();
	return r;
	}

static TInt Main()
	{
	Cfg.iMem = 128;
	Cfg.iCpus = 1;
	HBufC* args = HBufC::New(User::CommandLineLength() + 1);
	HBufC8* word = HBufC8::New(1200);
	if (!args || !word) return KErrNoMemory;
	TPtr a(args->Des());
	User::CommandLine(a);
	TPtr8 w(word->Des());
	TFileName config;
	// two passes: the file's settings first, so that the command line wins
	for (TInt pass = 0; pass < 2; ++pass)
		{
		TLex lex(a);
		TBool disks = EFalse;
		while (NextWord(lex, w))
			{
			TInt r = KErrNone;
			if (w == _L8("--selftest")) return SelfTest();
			if (w == _L8("--caps")) return ShowCaps();
			if (w.Left(9) == _L8("--config=")) { if (w.Length() - 9 <= config.MaxLength()) config.Copy(w.Mid(9)); }
			else if (w.Left(2) != _L8("--")) r = KErrArgument;
			else if (pass)
				{
				if (!disks && w.Left(7) == _L8("--disk=")) { Cfg.iDisks = 0; disks = ETrue; }
				r = Setting(w.Mid(2));
				}
			if (r != KErrNone) { Print(_L8("not understood (%d): %S"), r, &w); return r; }
			}
		if (pass) break;
		TInt r = Fs.Connect();
		if (r == KErrNone) r = Fs.ShareAuto();		// the processors' threads use the disks
		if (r != KErrNone) { Print(_L8("no file server: error %d"), r); return r; }
		_LIT(KDrives, "CEDZ");
		for (TInt i = 0; i < 4 && !config.Length(); ++i)
			{
			config.Format(_L("%c:\\phevmm\\guest.cfg"), KDrives()[i]);
			TInt size;
			if (SizeOf(config, size, NULL) != KErrNone) config.Zero();
			}
		if (config.Length())
			{
			r = ReadConfig(config);
			if (r != KErrNone) { Print(_L8("the settings file: error %d"), r); return r; }
			}
		}
	delete args;
	delete word;
	if (!Cfg.iKernel.Length()) { Print(_L8("no guest: give --kernel=, or a \\phevmm\\guest.cfg")); return KErrArgument; }
	if (Cfg.iSerial)
		{
		const TInt r = OpenSerial();
		if (r != KErrNone) Print(_L8("the serial port: error %d; output goes to the debug port"), r);
		}
	TVmEnd e;
	do {
		e = RunOnce();
		Print(e == EVmOff ? _L8("the guest switched itself off") : e == EVmReset ? _L8("the guest starts again")
			: e == EVmUser ? _L8("ended from the console") : _L8("the guest stopped with an error"));
		} while (e == EVmReset);
	return e == EVmFailed ? KErrGeneral : KErrNone;
	}

TInt E32Main()
	{
	StartTick = User::NTickCount();
	Lock.CreateLocal();
	Done.CreateLocal(0);
	RingSem.CreateLocal(0);
	RingLock.CreateLocal();
	RThread out;
	TInt r = out.Create(_L("vmout"), &OutThread, KVmStack, NULL, NULL);
	if (r != KErrNone) return r;
	out.Resume();
	r = Main();
	DrainOutput();
	return r;
	}
