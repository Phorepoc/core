// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phevmm.cpp -- the monitor program of a virtual machine: it makes the machine through the kernel's driver (phehv.h), loads
// a Linux kernel for this processor (arm64: armboot.h, x86-64: pcboot.h), answers the guest's device accesses and runs one thread per virtual processor.
//
//   phevmm --selftest                      the hypervisor's own test, no guest needed (the image must have phehvtest.ldd)
//   phevmm --caps                          what this machine can do
//   phevmm --list                          the machines that run
//   phevmm --stop=<name>                   press its power button; --cut=<name>: end it at once
//   phevmm <name> [--key=value ...]        the machine in \Machines\<name>\machine.cfg on E: or C:
//   phevmm [--config=<file>] [--key=value ...]
// Without --config the first \phevmm\guest.cfg on C:, E:, D: or Z: is read: one key=value per line, # starts a comment.
// A file name in it without a drive is in the settings file's folder. phevmstate.h: how other programs see and stop a machine.
//   kernel=<Image>  initrd=<file>  cmdline=<text>  mem=<MB>  cpus=<n>
//   disk=<image file>       up to 4; a file that cannot be written is a read-only disk
//   net=yes                a network card (phevmnet.dll): the guest reaches what this system reaches, by DHCP
//   forward=<port>:<port>   up to 8: a port of 127.0.0.1 here that leads to one of the guest (TCP); means net=yes
//   name=<text>            the machine's name; default: the settings file's folder
//   console=window|tty|serial|debug   a terminal tab of its own, the terminal phevmm was started from, the first serial port (both: Ctrl-A x ends the machine), or the
//                           kernel's debug port (output only). Default: the terminal when there is one, else the debug port
//   newdisk=<GB>            a disk=<...>.qcow2 that does not exist is made, of this size
//   grow=<GB>               the first disk, a qcow2 file, is made larger when it is smaller than this
//   screen=<w>x<h>|yes      a screen of that size (yes: 640x480), a keyboard and a pointer, in a window of its own (os/src/phevmview)
//   stats=<seconds>         print what the virtual processors did, that often
//   selftest=1              the self test first, then the guest (n > 1: only the self test, n - 1 times, the
//                           drivers loaded and freed for each)
//
// The devices are plain logic in vmdev.h and virtio.h, the start of the guest is in armboot.h; both have a host test.
// Provenance: derived: new code (Phorepoc). not-read: kvmtool, KVM (GPL).
#include <e32hal.h>
#include <e32std.h>
#include <e32std_private.h>
#include <e32base.h>
#include <e32math.h>
#include <e32svr.h>
#include <f32file.h>
#include <f32file64.h>
#include <d32comm.h>
#include <e32keys.h>
#include <ezlib.h>
#include <utf.h>
#include "../phetty/phetty.h"
#include "phehv.h"
#include "phevmstate.h"
#ifdef __x86_64__
#include "pcboot.h"
#else
#include "armboot.h"
#endif
#include "virtio.h"
#include "qcow2.h"
#include "fwcfg.h"
#include "screen.h"
#include "phevmscreen.h"
#include "phevmnet.h"

const TInt KMaxDisks = 4;
const TInt KMaxVirtio = KMaxDisks + 6;				// the console, the disks, the network card, the power key; screen, keyboard, pointer
const TInt KPictureMax = 8192 * 4320 * 4;			// address space for the picture; memory comes as it is needed
const TInt KPictureMemory = 128 * 1024 * 1024;		// what the pictures of one guest may take here
const TInt KMaxForwards = 8;
const TInt KVmStack = 0x4000;
// a guest competes with the programs of the system for the processors: it gets what they leave
const TThreadPriority KVcpuPriority = EPriorityLess;

enum TVmEnd { EVmRunning = 0, EVmOff, EVmReset, EVmFailed, EVmUser };

enum TVmCon { EVmConAuto = 0, EVmConDebug, EVmConSerial, EVmConTty, EVmConWindow };

struct TVmConfig
	{
	TFileName iKernel, iInitrd, iDisk[KMaxDisks];
	TBuf8<1024> iCmdLine;
	TInt iDisks, iMem, iCpus, iStats, iSelfTest;
	TInt iConsole;								// TVmCon
	TBool iNet;
	TInt iForwards;
	TVmForward iForward[KMaxForwards];
	TBuf<KPheVmNameMax> iName;					// what the system knows the machine by: its folder
	TBuf<KPheVmNameMax> iTitle;					// what people read
	TInt iNewDisk, iGrow;						// GB
	TInt iScreenW, iScreenH;					// 0: no screen
	};

static TVmConfig Cfg;
static RPheHv Hv;
static RFs Fs;
static TUint8* Ram;
static RMutex Lock;							// the devices
static RSemaphore Done;						// a thread has something for the main one
static volatile TInt End;					// TVmEnd
static TInt FailedWith = KErrGeneral;		// why a guest did not start: the exit reason of this program
static TUint StartTick;
struct TMachine;

// ---- the console thread: it empties a ring of messages and guest output into the line and brings characters back. It alone
// uses the serial port (the driver completes every request to the thread that opened it), and a slow line holds no processor

const TInt KRing = 0x10000, KRingHigh = 0x4000;
static TUint8 Ring[KRing];
static volatile TInt RingHead, RingTail;
static RFastLock RingLock;
static RThread ConThread;
static TRequestStatus ConWake;
static volatile TUint32 ConArmed;
static volatile TInt LineWanted;				// EVmConSerial, EVmConTty, EVmConWindow = open it
static TInt VmState, VmTty;					// what other programs see (phevmstate.h); VmTty: the console's terminal, 0 = none
static TBool Named;							// the machine has a name and the properties
static volatile TInt LineResult = KRequestPending;
static TMachine* volatile InputTo;			// the guest that takes characters (under Lock)
static volatile TInt LastOut;				// the console it wrote to last (0 PL011, 1 virtio): what is typed goes there

static TInt Queued() { const TInt n = RingHead - RingTail; return n < 0 ? n + KRing : n; }

static void WakeConsole()
	{
	if (!__atomic_exchange_n(&ConArmed, 0, __ATOMIC_SEQ_CST)) return;
	TRequestStatus* s = &ConWake;
	ConThread.RequestComplete(s, KErrNone);
	}

static void Queue(const TUint8* aData, TInt aLen)
	{
	RingLock.Wait();
	TInt h = RingHead;
	for (TInt i = 0; i < aLen; ++i)
		{
		const TInt next = (h + 1) % KRing;
		if (next == RingTail) break;		// (WaitForLine keeps a guest from getting here)
		Ring[h] = aData[i];
		h = next;
		}
	__atomic_store_n(&RingHead, h, __ATOMIC_RELEASE);
	RingLock.Signal();
	WakeConsole();
	}

// a guest that prints faster than the line waits here, with no lock held
static void WaitForLine() { while (Queued() > KRingHigh) User::After(5000); }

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

static void Publish() { if (Named) RProperty::Set(KPheVmCategory, PheVmStateKey(RProcess().Id()), VmState | VmTty << 8 | (Cfg.iScreenW ? KPheVmScreen : 0)); }

static void DrainOutput() { for (TInt i = 0; i < 100 && Queued(); ++i) User::After(20000); User::After(20000); }
static TInt Ms() { return (TInt)(User::NTickCount() - StartTick); }		// (the nanokernel's tick: 1 ms)

class TConsoleOut : public MVmOut { public: void Out(const TVm8* aData, int aLen) { LastOut = iWhich; Queue(aData, aLen); } TInt iWhich; };
class TLine : public MVmLine { public: void Line(bool aLevel) { Hv.SetIrq(iLine, aLevel); } TInt iLine; };

// ---- the disks

class TFileDisk : public MVmDisk
	{
public:
	TInt Open(const TDesC& aName, TVm64& aSize, TBool& aReadOnly)
		{
		aReadOnly = EFalse;
		const TBool cd = aName.Right(4).CompareF(_L(".iso")) == 0;		// never written; several machines may have it
		TInt r = cd ? KErrAccessDenied : iFile.Open(Fs, aName, EFileWrite | EFileShareExclusive);
		if (r != KErrNone) { aReadOnly = ETrue; r = iFile.Open(Fs, aName, EFileRead | EFileShareReadersOnly); }
		TInt64 size = 0;
		if (r == KErrNone) r = iFile.Size(size);
		aSize = iSize = (TVm64)size;
		return r;
		}
	void Close() { iFile.Close(); }
	bool Read(TVm64 aPos, TVm8* aTo, TVm32 aLen)
		{ TPtr8 p(aTo, 0, (TInt)aLen); return iFile.Read((TInt64)aPos, p, (TInt)aLen) == KErrNone && p.Length() == (TInt)aLen; }
	bool Write(TVm64 aPos, const TVm8* aFrom, TVm32 aLen)
		{
		// data that begins behind the end would go to the end instead (RFile::Write): the gap is filled with zeros first
		while (aPos > iSize) if (!Put(iSize, KZeros, aPos - iSize < sizeof(KZeros) ? (TVm32)(aPos - iSize) : (TVm32)sizeof(KZeros))) return false;
		return Put(aPos, aFrom, aLen);
		}
	bool Flush() { return iFile.Flush() == KErrNone; }
private:
	bool Put(TVm64 aPos, const TVm8* aFrom, TVm32 aLen)
		{
		if (iFile.Write((TInt64)aPos, TPtrC8(aFrom, (TInt)aLen)) != KErrNone) return false;
		if (aPos + aLen > iSize) iSize = aPos + aLen;
		return true;
		}
	static const TVm8 KZeros[0x4000];
	RFile64 iFile;								// (a FAT drive holds files of up to 4 GB)
	TVm64 iSize;
	};
const TVm8 TFileDisk::KZeros[0x4000] = { 0 };

static bool Inflate(const TVm8* aIn, int aInLen, TVm8* aOut, int aOutLen)		// a raw stream, for the clusters of a qcow2 disk
	{
	z_stream z;
	Mem::FillZ(&z, sizeof(z));
	if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return false;
	z.next_in = (Bytef*)aIn; z.avail_in = aInLen; z.next_out = aOut; z.avail_out = aOutLen;
	inflate(&z, Z_FINISH);
	const bool ok = z.avail_out == 0;
	inflateEnd(&z);
	return ok;
	}

struct TClock : public MVmClock
	{
	TVm32 Seconds()
		{
		TTime t;
		t.UniversalTime();
		return (TVm32)((t.Int64() - TTime(TDateTime(1970, EJanuary, 0, 0, 0, 0, 0)).Int64()) / 1000000);
		}
	};

// everything a guest talks to; made anew for each start
// the network card's other side (phevmnet.dll). Its thread brings frames, the guest's processors send them (under Lock)
class TNetLink : public MVmFrames, public MVmNetSink
	{
public:
	TNetLink() : iNet(NULL), iCard(NULL) {}
	TInt Open(TVirtioNet& aCard);
	void Close() { if (iNet) iNet->Stop(); iNet = NULL; iDll.Close(); }		// not under Lock: the thread may wait for it
	void Send(const TVm8* aFrame, int aLen) { if (iNet) iNet->Send(aFrame, aLen); }
	TBool Frame(const TUint8* aData, TInt aLen) { Lock.Wait(); const TBool r = iCard->Frame(aData, aLen); Lock.Signal(); return r; }
	void Message(const TDesC8& aText) { Print(_L8("%S"), &aText); }
private:
	RLibrary iDll;
	MVmNet* iNet;
	TVirtioNet* iCard;
	};

// ---- the screen: the graphics device's picture is copied into a chunk that a program of its own shows (phevmscreen.h). A thread of the
// monitor starts that program, takes its keys and touches, and starts it again when it is asked to

class TScreenLink : public MVmScreen
	{
public:
	TScreenLink() : iBase(NULL), iSize(0), iMachine(NULL) {}
	TInt Open(TMachine& aMachine);
	void Close();
	void Ask() { iWanted = ETrue; Wake(); }			// show the window
	void Mode(int aWidth, int aHeight)
		{
		const TInt need = KVmPixels + aWidth * aHeight * 4;
		if (need > iSize)
			{
			if (need > KPictureMax || iPicture.Adjust(need) != KErrNone) aWidth = aHeight = 0;
			else iSize = need;
			}
		TVmPicture& p = *(TVmPicture*)iBase;
		p.iWidth = p.iHeight = 0;					// (the window does not read rows of the old length)
		p.iHeight = aHeight;
		__atomic_store_n(&p.iWidth, aWidth, __ATOMIC_RELEASE);
		iW = aWidth;
		Say(0, 0, 0, 0);
		}
	void Show(const TVm8* aPixels, int aStride, int aX, int aY, int aWidth, int aHeight)
		{
		if (!iW) return;
		TUint8* t = iBase + KVmPixels + (aY * iW + aX) * 4;
		for (TInt y = 0; y < aHeight; ++y, t += iW * 4, aPixels += aStride) Mem::Copy(t, aPixels, aWidth * 4);
		Say(aX, aY, aWidth, aHeight);
		}
	void Pointer(const TVm8*, int, int) {}				// (a touch or the mouse of this device shows its place itself)
	void PointerAt(int, int) {}
private:
	void Say(TInt aX, TInt aY, TInt aWidth, TInt aHeight)
		{
		const TVmChange c = { aX, aY, aWidth, aHeight };
		if (iChanges.Send(c) != KErrNone) ((TVmPicture*)iBase)->iAll = 1;
		}
	void Wake()
		{
		if (!__atomic_exchange_n(&iArmed, 0, __ATOMIC_SEQ_CST)) return;
		TRequestStatus* s = &iWake;
		iThread.RequestComplete(s, KErrNone);
		}
	static TInt Thread(TAny* aThis) { ((TScreenLink*)aThis)->Serve(); return KErrNone; }
	void Serve();
	TInt Start(RProcess& aView);
	void Take(const TVmInput& aIn);

	RChunk iPicture;
	RMsgQueue<TVmChange> iChanges;
	RMsgQueue<TVmInput> iInput;
	TUint8* iBase;
	TInt iSize, iW;
	RThread iThread;
	TRequestStatus iWake;
	volatile TUint32 iArmed;
	volatile TBool iWanted, iStop;
	TMachine* iMachine;
	};

struct TMachine
	{
	TMachine() : iKeys(TVirtioInput::EKeyboard), iPointer(TVirtioInput::EPointer) {}
	TVirtioGpu iGpu;
	TVirtioInput iKeys, iPointer;
	TScreenLink iScreen;
	TConsoleOut iOut[2];
	TLine iUartLine, iLines[KMaxVirtio];
	TClock iClock;
#ifdef __x86_64__
	TPcPorts iPorts;
	TVmDevice& Uart() { return iPorts.Uart(); }
#else
	TPl011 iUart;
	TPl031 iRtc;
	TFwCfg iFwCfg;
	TVmDevice& Uart() { return iUart; }
#endif
	TVirtioConsole iCon;
	TVirtioBlk iBlk[KMaxDisks];
	TVirtioNet iCard;
	TNetLink iNet;
	TVirtioPowerKey iPower;
	TFileDisk iFiles[KMaxDisks];
	TQcow2 iQcow2[KMaxDisks];					// used for the disks in that format
	TVirtioMmio* iVirtio[KMaxVirtio];
	TInt iCount, iOpen;
	};
static TMachine* M;

TInt TNetLink::Open(TVirtioNet& aCard)
	{
	iCard = &aCard;
	TInt r = iDll.Load(KPheVmNetDll);
	if (r != KErrNone) return r;
	const TNewVmNet make = (TNewVmNet)iDll.Lookup(1);
	r = make ? make(iNet, *this, Cfg.iForward, Cfg.iForwards) : KErrNotSupported;
	if (r != KErrNone) { iDll.Close(); return r; }
	// an address of our own making ("locally administered"), always the same for the same machine
	TUint32 c = 0;
	Mem::Crc32(c, Cfg.iDisk[0].Ptr(), Cfg.iDisk[0].Size());
	Mem::Crc32(c, Cfg.iName.Ptr(), Cfg.iName.Size());
	const TUint8 mac[6] = { 0x02, 'P', 'h', (TUint8)(c >> 16), (TUint8)(c >> 8), (TUint8)c };
	aCard.SetNet(this, mac);
	return KErrNone;
	}

static TVmDevice* Device(TUint64 aAddr, TUint& aOff)
	{
	aOff = (TUint)aAddr & (KVmWindow - 1);
#ifndef __x86_64__
	if (aAddr - KVmUart < KVmWindow) return &M->iUart;
	if (aAddr - KVmRtc < KVmWindow) return &M->iRtc;
	if (aAddr - KVmFwCfg < KVmWindow) return &M->iFwCfg;
#endif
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
				WaitForLine();
				if (!d && ++strays <= 5)
					Print(_L8("processor %d: nothing at %Lx (%d bytes, write %d), pc %Lx"), i, e.iAddr, e.iSize, e.iWrite, e.iPc);
				break;
				}
#ifdef __x86_64__
			case EHvExitPortIo:
				{
				TPcPorts::TEnd end = TPcPorts::ENothing;
				Lock.Wait();
				if (e.iWrite) end = M->iPorts.Write((TUint)e.iAddr, e.iSize, e.iData); else e.iData = M->iPorts.Read((TUint)e.iAddr, e.iSize);
				Lock.Signal();
				if (end != TPcPorts::ENothing) Finish(end == TPcPorts::EOff ? EVmOff : EVmReset);
				WaitForLine();
				break;
				}
#endif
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

// what is typed goes to the console the guest last wrote to. The number of characters it took
static TInt Input(const TDesC8& aText)
	{
	TInt n = aText.Length();
	Lock.Wait();
	TMachine* m = InputTo;
	if (m) n = LastOut ? m->iCon.Input(aText.Ptr(), aText.Length()) : m->Uart().Input(aText.Ptr(), aText.Length());
	Lock.Signal();
	return n;
	}

// the power button: the guest shuts itself down if it listens to it
static void PressPower()
	{
	Lock.Wait();
	const bool ok = InputTo && InputTo->iPower.Press();
	Lock.Signal();
	Print(ok ? _L8("power button pressed") : _L8("power button: the guest does not listen to it"));
	if (ok) { VmState = EPheVmStopping; Publish(); }
	}

static TInt OpenSerial(RBusDevComm& aComm)
	{
	User::LoadPhysicalDevice(_L("EUART"));			// (built into many kernels: the errors say nothing)
	User::LoadLogicalDevice(_L("ECOMM"));
	TInt r = aComm.Open(0);
	if (r != KErrNone) return r;
	TCommConfig cfg;
	aComm.Config(cfg);
	TCommConfigV01& c = cfg();
	c.iRate = EBps115200; c.iDataBits = EData8; c.iStopBits = EStop1; c.iParity = EParityNone; c.iHandshake = 0; c.iTerminatorCount = 0;
	r = aComm.SetConfig(cfg);
	if (r != KErrNone) aComm.Close();
	return r;
	}

// the terminal of the shell that started this program (os/src/phetty); aId = its number
static TInt OpenTty(RPheTty& aTty, TInt& aId)
	{
	TInt r = aTty.ConnectNoStart();
	if (r != KErrNone) return r;
	// (a shell gives a program to its terminal just after it has started it)
	for (TInt i = 0; (aId = aTty.TtyOf((TUint)RProcess().Id())) == KErrNotFound && i < 25; ++i) User::After(20000);
	if (aId < 0) aTty.Close();
	return aId < 0 ? aId : KErrNone;
	}

// a terminal tab of its own, with the machine's name; closing the tab does not end the machine
static TInt OpenWindow(RPheTty& aTty, TInt& aId)
	{
	TInt r = aTty.Handle() ? KErrNone : aTty.Connect();
	if (r != KErrNone) return r;
	aId = aTty.New(0, 0, EPheShellNone);
	if (aId > 0) aTty.ConTitle(aId, Cfg.iTitle.Length() ? Cfg.iTitle : Cfg.iName);
	return aId < 0 ? aId : KErrNone;
	}

// a key as the bytes an xterm sends for it (as os/src/phestdio, raw mode)
static void KeyBytes(TUint aCode, TDes8& aTo)
	{
	static const struct { TUint iCode; const char* iText; } KKeys[] = {
		{ EKeyUpArrow, "\x1b[A" }, { EKeyDownArrow, "\x1b[B" }, { EKeyRightArrow, "\x1b[C" }, { EKeyLeftArrow, "\x1b[D" }, { EKeyHome, "\x1b[H" },
		{ EKeyEnd, "\x1b[F" }, { EKeyPageUp, "\x1b[5~" }, { EKeyPageDown, "\x1b[6~" }, { EKeyDelete, "\x1b[3~" }, { EKeyInsert, "\x1b[2~" },
		{ EKeyBackspace, "\x7f" } };
	for (TUint i = 0; i < sizeof(KKeys) / sizeof(KKeys[0]); ++i)
		if (KKeys[i].iCode == aCode) { aTo.Append(TPtrC8((const TUint8*)KKeys[i].iText)); return; }
	if (aCode < 0x80) aTo.Append((TUint8)aCode);
	else if (aCode < 0x800) { aTo.Append((TUint8)(0xC0 | aCode >> 6)); aTo.Append((TUint8)(0x80 | (aCode & 0x3F))); }
	else if (aCode < 0xE000 || (aCode >= 0xF900 && aCode < 0x10000))		// (between them: Symbian's own key codes)
		{
		aTo.Append((TUint8)(0xE0 | aCode >> 12));
		aTo.Append((TUint8)(0x80 | (aCode >> 6 & 0x3F)));
		aTo.Append((TUint8)(0x80 | (aCode & 0x3F)));
		}
	}

static TInt ConsoleThread(TAny*)
	{
	RBusDevComm comm;
	RPheTty tty;
	TPheKeyBuf key;
	TInt ttyId = -1;							// 0.. = the terminal is open
	RProperty cmd;								// what other programs ask for (phevmstate.h)
	TRequestStatus asked(KErrNone);
	TBool open = EFalse, reading = EFalse, writing = EFalse, escape = EFalse;
	TRequestStatus rd(KErrNone), wr(KErrNone);
	TBuf8<64> in, typed;
	TInt sent = 0;
	for (;;)
		{
		ConWake = KRequestPending;
		__atomic_store_n(&ConArmed, 1, __ATOMIC_SEQ_CST);
		if (LineWanted && LineResult == KRequestPending)
			{
			TInt id = -1;
			const TInt r = LineWanted == EVmConTty ? OpenTty(tty, id) : LineWanted == EVmConWindow ? OpenWindow(tty, id) : OpenSerial(comm);
			if (r == KErrNone && LineWanted != EVmConSerial) { ttyId = id; VmTty = id; Publish(); }
			open = r == KErrNone && LineWanted == EVmConSerial;
			LineResult = r;
			}
		if (Named && !cmd.Handle() && cmd.Attach(KPheVmCategory, PheVmCommandKey(RProcess().Id())) == KErrNone) cmd.Subscribe(asked);
		if (cmd.Handle() && asked != KRequestPending)
			{
			TInt what = 0;
			cmd.Subscribe(asked);
			cmd.Get(what);
			if (what) cmd.Set(0);
			TInt id = -1;
			if (what == EPheVmPower) PressPower();
			else if (what == EPheVmCut) Finish(EVmUser);
			else if (what == EPheVmShow) { Lock.Wait(); if (InputTo && Cfg.iScreenW) InputTo->iScreen.Ask(); Lock.Signal(); }
			else if (what == EPheVmConsole && ttyId < 0 && OpenWindow(tty, id) == KErrNone) { ttyId = id; VmTty = id; Publish(); }
			}
		if (writing && wr != KRequestPending)
			{
			writing = EFalse;
			__atomic_store_n(&RingTail, (RingTail + sent) % KRing, __ATOMIC_RELEASE);
			}
		while (!writing)
			{
			const TInt head = __atomic_load_n(&RingHead, __ATOMIC_ACQUIRE), tail = RingTail;
			if (head == tail) break;
			sent = Min(head > tail ? head - tail : KRing - tail, 128);
			const TPtrC8 text(Ring + tail, sent);
			if (open) { static TPtrC8 out; out.Set(text); comm.Write(wr, out); writing = ETrue; }
			else { if (ttyId >= 0) tty.ConWrite(ttyId, text); else RDebug::RawPrint(text); __atomic_store_n(&RingTail, (tail + sent) % KRing, __ATOMIC_RELEASE); }
			}
		if (reading && rd != KRequestPending)
			{
			reading = EFalse;
			if (ttyId >= 0) { in.Zero(); if (rd == KErrNone) KeyBytes(key().iCode, in); else { ttyId = -1; VmTty = 0; Publish(); } }
			for (TInt i = 0; rd == KErrNone && i < in.Length(); ++i)
				{
				if (escape) { escape = EFalse; if (in[i] == 'x') { Finish(EVmUser); continue; } }
				else if (in[i] == 1) { escape = ETrue; continue; }
				typed.Append(in[i]);
				}
			}
		if (typed.Length()) typed.Delete(0, Input(typed));
		if (typed.Length()) { User::After(5000); WakeConsole(); }		// the guest has not read what came before
		else if (open && !reading) { in.Zero(); comm.ReadOneOrMore(rd, in); reading = ETrue; }
		else if (ttyId >= 0 && !reading) { tty.ConRead(ttyId, key, rd); reading = ETrue; }
		User::WaitForAnyRequest();
		}
	}

// ---- the screen's thread

TInt TScreenLink::Open(TMachine& aMachine)
	{
	iMachine = &aMachine;
	iWanted = ETrue; iStop = EFalse; iArmed = 0; iW = 0;
	TInt r = iPicture.CreateGlobal(KNullDesC, KVmPixels, KPictureMax);
	if (r == KErrNone) r = iChanges.CreateGlobal(KNullDesC, KVmChanges);
	if (r == KErrNone) r = iInput.CreateGlobal(KNullDesC, KVmInputs);
	if (r != KErrNone) return r;
	iBase = iPicture.Base();
	iSize = KVmPixels;
	Mem::FillZ(iBase, sizeof(TVmPicture));			// (new memory is not empty here)
	TVmPicture& p = *(TVmPicture*)iBase;
	p.iMonitor = (TUint32)RProcess().Id();
	TPtr title(p.iTitle, KVmTitle);
	title.Copy((Cfg.iTitle.Length() ? Cfg.iTitle : Cfg.iName).Left(KVmTitle));
	p.iTitleLength = title.Length();
	aMachine.iGpu.SetScreen(this, Cfg.iScreenW, Cfg.iScreenH, KPictureMemory);
	r = iThread.Create(_L("vmscreen"), &Thread, KVmStack, NULL, this);
	if (r == KErrNone) iThread.Resume();
	return r;
	}

void TScreenLink::Close()			// (no guest runs any more)
	{
	if (iThread.Handle() && iMachine)
		{
		TRequestStatus s;
		iThread.Logon(s);
		iStop = ETrue;
		while (s == KRequestPending) { Wake(); User::After(2000); }
		User::WaitForRequest(s);
		iThread.Close();
		iMachine->iGpu.SetScreen(NULL, 0, 0, 0);
		}
	iInput.Close();
	iChanges.Close();
	iPicture.Close();
	}

TInt TScreenLink::Start(RProcess& aView)
	{
	TInt r = aView.Create(KPheVmView, KNullDesC);
	if (r != KErrNone) return r;
	r = aView.SetParameter(KVmSlotPicture, iPicture);
	if (r == KErrNone) r = aView.SetParameter(KVmSlotChanges, iChanges);
	if (r == KErrNone) r = aView.SetParameter(KVmSlotInput, iInput);
	if (r != KErrNone) { aView.Kill(r); aView.Close(); return r; }
	((TVmPicture*)iBase)->iAll = 1;
	aView.Resume();
	return KErrNone;
	}

void TScreenLink::Take(const TVmInput& aIn)
	{
	if (aIn.iKind == EVmPowerKey) { PressPower(); return; }
	Lock.Wait();
	const TBool down = aIn.iKind == EVmKeyDown;
	if (aIn.iKind == EVmPointerTo) iMachine->iPointer.MoveTo(aIn.iA & 0x7FFF, aIn.iB & 0x7FFF);
	else if (down || aIn.iKind == EVmKeyUp) (aIn.iA >= TVirtioInput::KLeft ? iMachine->iPointer : iMachine->iKeys).Key(aIn.iA, down);
	Lock.Signal();
	}

void TScreenLink::Serve()
	{
	RProcess view;
	TBool shown = EFalse;
	TRequestStatus ended(KErrNone), data(KErrNone);
	iInput.NotifyDataAvailable(data);
	for (;;)
		{
		iWake = KRequestPending;
		__atomic_store_n(&iArmed, 1, __ATOMIC_SEQ_CST);
		if (iStop) break;
		if (shown && ended != KRequestPending) { view.Close(); shown = EFalse; }
		if (iWanted)
			{
			iWanted = EFalse;
			TInt r = KErrNone;
			if (shown) { TVmChange c = { 0, 0, -1, 0 }; iChanges.Send(c); }		// (it comes to the front)
			else if ((r = Start(view)) == KErrNone) { ended = KRequestPending; view.Logon(ended); shown = ETrue; }
			if (r != KErrNone) Print(_L8("the window for the screen: error %d"), r);
			}
		if (data != KRequestPending)
			{
			TVmInput in;
			while (iInput.Receive(in) == KErrNone) Take(in);
			iInput.NotifyDataAvailable(data);
			}
		User::WaitForAnyRequest();
		}
	iInput.CancelDataAvailable();
	if (shown) { view.LogonCancel(ended); view.Close(); }			// (the window sees the monitor or the picture go)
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

// a gzip stream in a file, unpacked in pieces
class TGunzip
	{
public:
	TGunzip() : iIn(NULL), iOpen(EFalse), iFileOpen(EFalse) {}
	~TGunzip() { Close(); }
	TInt Open(const TDesC& aName, TInt64 aAt, TInt64 aLen)
		{
		iAt = aAt; iLeft = iAll = aLen; iEnd = EFalse;
		iIn = (TUint8*)User::Alloc(KIn);
		TInt r = iIn ? iFile.Open(Fs, aName, EFileRead | EFileShareReadersOnly) : KErrNoMemory;
		if (r != KErrNone) return r;
		iFileOpen = ETrue;
		Mem::FillZ(&iZ, sizeof(iZ));
		if (inflateInit2(&iZ, 16 + MAX_WBITS) != Z_OK) return KErrNoMemory;		// (16: with gzip's header and check sum)
		iOpen = ETrue;
		return KErrNone;
		}
	// aGot is less than aLen only at the end
	TInt Read(TUint8* aTo, TInt aLen, TInt& aGot)
		{
		iZ.next_out = aTo; iZ.avail_out = aLen;
		TInt r = KErrNone;
		while (iZ.avail_out && !iEnd && r == KErrNone)
			{
			if (!iZ.avail_in)
				{
				const TInt n = (TInt)Min(iLeft, (TInt64)KIn);
				if (!n) { r = KErrEof; break; }
				TPtr8 p(iIn, 0, n);
				r = iFile.Read(iAt, p, n);
				if (r == KErrNone && p.Length() != n) r = KErrEof;
				if (r != KErrNone) break;
				iAt += n; iLeft -= n;
				iZ.next_in = iIn; iZ.avail_in = n;
				}
			const int z = inflate(&iZ, Z_NO_FLUSH);
			if (z == Z_STREAM_END)
				{
				// some programs write a file as several streams; anything else behind the end is padding
				if (iZ.avail_in > 1 && iZ.next_in[0] == 0x1F && iZ.next_in[1] == 0x8B) { if (inflateReset(&iZ) != Z_OK) r = KErrCorrupt; }
				else if (!iZ.avail_in && iLeft > 18) { if (inflateReset(&iZ) != Z_OK) r = KErrCorrupt; }
				else iEnd = ETrue;
				}
			else if (z == Z_MEM_ERROR) r = KErrNoMemory;
			else if (z != Z_OK && z != Z_BUF_ERROR) r = KErrCorrupt;
			}
		aGot = aLen - iZ.avail_out;
		return r;
		}
	TInt Percent() const { return iAll ? (TInt)((iAll - iLeft) * 100 / iAll) : 100; }
	void Close()
		{
		if (iOpen) inflateEnd(&iZ);
		if (iFileOpen) iFile.Close();
		User::Free(iIn);
		iIn = NULL; iOpen = iFileOpen = EFalse;
		}
private:
	enum { KIn = 0x10000 };
	RFile64 iFile;
	z_stream iZ;
	TUint8* iIn;
	TInt64 iAt, iLeft, iAll;
	TBool iOpen, iFileOpen, iEnd;
	};

#ifndef __x86_64__
// the kernel's compressed forms; aSize becomes the unpacked size (the stream's last 4 bytes), aHead the unpacked file's first 64 bytes
static TInt OpenKernel(TInt64 aAt, TInt64 aLen, TInt& aSize, TUint8* aHead)
	{
	RFile f;
	TInt r = f.Open(Fs, Cfg.iKernel, EFileRead | EFileShareReadersOnly);
	if (r != KErrNone) return r;
	TUint32 size = 0;
	TPtr8 p((TUint8*)&size, 0, 4);
	r = f.Read((TInt)(aAt + aLen - 4), p, 4);
	f.Close();
	if (r == KErrNone && (p.Length() != 4 || size < 64 || size > 0x40000000)) r = KErrCorrupt;
	if (r != KErrNone) return r;
	aSize = (TInt)size;
	TGunzip z;
	TInt got = 0;
	r = z.Open(Cfg.iKernel, aAt, aLen);
	if (r == KErrNone) r = z.Read(aHead, 64, got);
	return r != KErrNone ? r : got == 64 ? KErrNone : KErrCorrupt;
	}

static TInt UnpackKernel(TInt64 aAt, TInt64 aLen, TInt aSize, TUint8* aTo)
	{
	TGunzip z;
	TInt got = 0;
	TInt r = z.Open(Cfg.iKernel, aAt, aLen);
	if (r == KErrNone) r = z.Read(aTo, aSize, got);
	TUint8 more;
	if (r == KErrNone && got == aSize) { r = z.Read(&more, 1, got); if (r == KErrNone && got) r = KErrCorrupt; }		// (reads the check sum too)
	else if (r == KErrNone) r = KErrCorrupt;
	return r;
	}

#endif

// a disk that is there only as "<name>.gz" is unpacked at the first start. The packed file stays: without the disk the machine starts anew from it
static TInt UnpackDisk(const TDesC& aName)
	{
	if (aName.Length() > KMaxFileName - 5) return KErrNotFound;
	TFileName packed(aName), part(aName);
	packed.Append(_L(".gz")); part.Append(_L(".part"));
	RFile64 f;
	TInt64 len = 0;
	TInt r = f.Open(Fs, packed, EFileRead | EFileShareReadersOnly);
	if (r != KErrNone) return KErrNotFound;
	r = f.Size(len);
	TUint32 size = 0;
	TPtr8 p((TUint8*)&size, 0, 4);
	if (r == KErrNone) r = len < 18 ? KErrCorrupt : f.Read(len - 4, p, 4);
	f.Close();
	if (r != KErrNone) return r;
	TInt drive;
	TVolumeInfo volume;
	if (Fs.CharToDrive(aName[0], drive) == KErrNone && Fs.Volume(volume, drive) == KErrNone && volume.iFree < (TInt64)size)
		{
		Print(_L8("the disk needs %d MB, %d MB are free"), (TInt)(size >> 20), (TInt)(volume.iFree >> 20));
		return KErrDiskFull;
		}
	const TInt KPiece = 0x80000;
	TUint8* b = (TUint8*)User::Alloc(KPiece);
	if (!b) return KErrNoMemory;
	TGunzip z;
	r = z.Open(packed, 0, len);
	RFile64 out;
	if (r == KErrNone) r = out.Replace(Fs, part, EFileWrite | EFileShareExclusive);
	if (r == KErrNone)
		{
		Print(_L8("first start: unpacking the disk (%d MB)"), (TInt)(size >> 20));
		TInt got = KPiece, said = 0;
		while (r == KErrNone && got == KPiece)
			{
			r = z.Read(b, KPiece, got);
			if (r == KErrNone && got) r = out.Write(TPtrC8(b, got));
			if (z.Percent() >= said + 25 && z.Percent() < 100) { said = z.Percent() / 25 * 25; Print(_L8("  %d %%"), said); }
			}
		if (r == KErrNone) r = out.Flush();
		out.Close();
		if (r == KErrNone) r = Fs.Rename(part, aName);
		if (r != KErrNone) Fs.Delete(part);
		}
	User::Free(b);
	if (r != KErrNone) Print(_L8("unpacking the disk: error %d"), r);
	return r;
	}

// an empty disk for a new machine: a small file that grows with what the guest writes
static TInt MakeDisk(const TDesC& aName)
	{
	RFile64 f;
	TInt r = f.Create(Fs, aName, EFileWrite | EFileShareExclusive);
	if (r != KErrNone) return r;
	f.Close();
	TFileDisk d;
	TVm64 size; TBool ro;
	r = d.Open(aName, size, ro);
	if (r != KErrNone) return r;
	Print(_L8("a new disk of %d GB"), Cfg.iNewDisk);
	if (!TQcow2::Create(d, (TVm64)Cfg.iNewDisk << 30)) r = KErrDiskFull;
	d.Close();
	if (r != KErrNone) Fs.Delete(aName);
	return r;
	}

#ifdef __x86_64__
// the kernel and the tables of its machine; processor 0 starts at its 64-bit entry
static TInt LoadGuest()
	{
	TInt size, initrd = 0;
	TInt r = SizeOf(Cfg.iKernel, size, NULL);
	if (r != KErrNone) { Print(_L8("kernel: error %d"), r); return r; }
	static TUint64 head[KPcHeadSize / 8];
	RFile f;
	r = f.Open(Fs, Cfg.iKernel, EFileRead | EFileShareReadersOnly);
	if (r != KErrNone) return r;
	TPtr8 h((TUint8*)head, 0, sizeof(head));
	r = f.Read(0, h, sizeof(head));
	TPcImage image;
	const TUint64 ram = (TUint64)Cfg.iMem << 20;
	if (r == KErrNone && (h.Length() != (TInt)sizeof(head) || !PcImageCheck((const TVm8*)head, (TUint)size, image))) { Print(_L8("kernel: not a 64-bit x86 \"bzImage\"")); r = KErrNotSupported; }
	if (r == KErrNone && Cfg.iInitrd.Length() && (r = SizeOf(Cfg.iInitrd, initrd, NULL)) != KErrNone) Print(_L8("initrd: error %d"), r);
	const TVm64 at = r == KErrNone ? PcInitrdAt(ram, image, (TUint)initrd) : 0;
	if (r == KErrNone && !at) { Print(_L8("%d MB are too little for this guest"), Cfg.iMem); r = KErrNoMemory; }
	if (r == KErrNone)
		{
		TPtr8 to(Ram + image.iLoad, 0, size - (TInt)image.iSetup);
		r = f.Read((TInt)image.iSetup, to);
		if (r == KErrNone && to.Length() != size - (TInt)image.iSetup) r = KErrCorrupt;
		}
	f.Close();
	if (r == KErrNone && initrd) r = Load(Cfg.iInitrd, initrd, Ram + at);
	if (r != KErrNone) { Print(_L8("reading the guest: error %d"), r); return r; }
	TPcBoot b;
	b.iRamSize = ram; b.iCpus = Cfg.iCpus; b.iVirtio = M->iCount;
	b.iInitrd = initrd ? at : 0; b.iInitrdSize = (TUint)initrd;
	b.iCmdLine = (const char*)Cfg.iCmdLine.PtrZ();
	for (TUint i = 0; i < sizeof(b.iSeed); ++i) b.iSeed[i] = (TUint8)Math::Random();
	if (!PcPrepare(Ram, (const TVm8*)head, b)) return KErrOverflow;
	const struct { TUint iReg; TUint64 iValue; } start[] = { { EHvX64Rip, image.iLoad + 0x200 }, { EHvX64Rax + 6, KPcZeroPage }, { EHvX64Rax + 4, KPcZeroPage },
		{ EHvX64Cr0, 0x80000033 }, { EHvX64Cr3, KPcTables }, { EHvX64Cr4, 0x20 }, { EHvX64Efer, 0x500 } };
	for (TUint i = 0; i < sizeof(start) / sizeof(start[0]) && r == KErrNone; ++i) r = Hv.SetReg(0, start[i].iReg, start[i].iValue);
	return r;
	}
#else
static TInt LoadGuest()
	{
	TUint64 head[8];
	TInt size, initrd = 0;
	TInt r = SizeOf(Cfg.iKernel, size, (TUint8*)head);
	if (r != KErrNone) { Print(_L8("kernel: error %d"), r); return r; }
	TVm64 offset, mem, stream = 0, packed = 0;
	TArmImage kind = ArmImageCheck((const TVm8*)head, (TUint)size, offset, mem);
	if (kind == EArmImageCompressed)
		{
		if (!ArmImageStream((const TVm8*)head, (TUint)size, stream, packed)) { Print(_L8("kernel: compressed, and not with gzip")); return KErrNotSupported; }
		r = OpenKernel((TInt64)stream, (TInt64)packed, size, (TUint8*)head);
		if (r != KErrNone) { Print(_L8("unpacking the kernel: error %d"), r); return r; }
		kind = ArmImageCheck((const TVm8*)head, (TUint)size, offset, mem);
		}
	if (kind != EArmImageOk) { Print(_L8("kernel: not an arm64 \"Image\"")); return KErrNotSupported; }
	if (Cfg.iInitrd.Length() && (r = SizeOf(Cfg.iInitrd, initrd, NULL)) != KErrNone) { Print(_L8("initrd: error %d"), r); return r; }
	TArmLayout at;
	const TUint64 ram = (TUint64)Cfg.iMem << 20;
	if (!ArmPlace(ram, offset, mem, (TUint)initrd, at)) { Print(_L8("%d MB are too little for this guest"), Cfg.iMem); return KErrNoMemory; }
	TUint8* const to = Ram + (at.iKernel - KVmRamBase);
	r = packed ? UnpackKernel((TInt64)stream, (TInt64)packed, size, to) : Load(Cfg.iKernel, size, to);
	if (r == KErrNone && initrd) r = Load(Cfg.iInitrd, initrd, Ram + (at.iInitrd - KVmRamBase));
	if (r != KErrNone) { Print(_L8("reading the guest: error %d"), r); return r; }
	TArmBoot b;
	b.iRamSize = ram; b.iCpus = Cfg.iCpus; b.iVirtio = M->iCount;
	b.iInitrd = at.iInitrd; b.iInitrdSize = (TUint)initrd;
	b.iCmdLine = (const char*)Cfg.iCmdLine.PtrZ();
	b.iScreen = Cfg.iScreenW != 0;
	for (TUint i = 0; i < sizeof(b.iSeed); ++i) b.iSeed[i] = (TUint8)Math::Random();
	if (ArmDeviceTree(Ram + (at.iDtb - KVmRamBase), 0x10000, b) < 0) return KErrOverflow;
	r = Hv.SetReg(0, EHvArm64Pc, at.iKernel);
	return r == KErrNone ? Hv.SetReg(0, EHvArm64X0, at.iDtb) : r;
	}
#endif

// ---- one life of the guest: from its first instruction to power off

static TInt CreateDevices()
	{
	M = new TMachine;
	if (!M) return KErrNoMemory;
	M->iUartLine.iLine = KVmUartLine;
#ifdef __x86_64__
	M->iPorts.Uart().Set(&M->iOut[0], &M->iUartLine);
	M->iPorts.Set(&M->iClock);
#else
	M->iUart.Set(&M->iOut[0], &M->iUartLine);
	M->iRtc.Set(&M->iClock);
#endif
	TGuestMem g;
	g.iHost = Ram; g.iBase = KVmRamBase; g.iSize = (TUint64)Cfg.iMem << 20;
	M->iCon.SetOut(&M->iOut[1]);
	M->iOut[0].iWhich = 0; M->iOut[1].iWhich = 1;
	M->iVirtio[0] = &M->iCon;
	M->iCount = 1; M->iOpen = 0;
	for (TInt i = 0; i < Cfg.iDisks; ++i)
		{
		TVm64 size; TBool ro;
		TInt r = M->iFiles[i].Open(Cfg.iDisk[i], size, ro);
		if (r == KErrNotFound && UnpackDisk(Cfg.iDisk[i]) == KErrNone) r = M->iFiles[i].Open(Cfg.iDisk[i], size, ro);
		if (r == KErrNotFound && Cfg.iNewDisk && Cfg.iDisk[i].Right(6).CompareF(_L(".qcow2")) == 0)
			{
			r = MakeDisk(Cfg.iDisk[i]);
			if (r == KErrNone) r = M->iFiles[i].Open(Cfg.iDisk[i], size, ro);
			}
		if (r != KErrNone) { Print(_L8("disk %d: error %d"), i, r); return r; }
		M->iOpen = i + 1;
		MVmDisk* disk = &M->iFiles[i];
		TVm8 head[4];
		if (size >= 512 && disk->Read(0, head, 4) && TQcow2::Is(head))
			{
			TQcow2& q = M->iQcow2[i];
			const TQcow2::TState state = q.Open(*disk, size, ro, &Inflate);
			if (state != TQcow2::EOk)
				{
				Print(_L8("disk %d: %S"), i, state == TQcow2::EUnsupported ? &_L8("this kind of qcow2 file is not supported (a backing file, encryption, snapshots or zstd)")
					: state == TQcow2::ENoMemory ? &_L8("too little memory") : &_L8("the qcow2 file is damaged"));
				return state == TQcow2::ENoMemory ? KErrNoMemory : state == TQcow2::EBroken ? KErrCorrupt : KErrNotSupported;
				}
			if (i == 0 && Cfg.iGrow && !q.Grow((TVm64)Cfg.iGrow << 30)) Print(_L8("disk 0 cannot be made larger"));
			disk = &q; size = q.Size(); ro = q.ReadOnly();
			}
		Print(_L8("disk %d: %d MB%S%S"), i, (TInt)(size >> 20), disk == &M->iFiles[i] ? &KNullDesC8() : &_L8(", qcow2"), ro ? &_L8(", read only") : &KNullDesC8());
		M->iBlk[i].SetDisk(disk, size, ro);
		M->iVirtio[M->iCount++] = &M->iBlk[i];
		}
	if (Cfg.iNet)
		{
		const TInt r = M->iNet.Open(M->iCard);
		if (r != KErrNone) { Print(_L8("network: error %d"), r); return r; }
		M->iVirtio[M->iCount++] = &M->iCard;
		}
	M->iVirtio[M->iCount++] = &M->iPower;
#ifndef __x86_64__
	M->iFwCfg.Set(g, Cfg.iCpus);
#endif
	if (Cfg.iScreenW)
		{
		const TInt r = M->iScreen.Open(*M);
		if (r != KErrNone) { Print(_L8("the screen: error %d"), r); return r; }
		M->iVirtio[M->iCount++] = &M->iGpu;
		M->iVirtio[M->iCount++] = &M->iKeys;
		M->iVirtio[M->iCount++] = &M->iPointer;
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

static void OpenLine(TBool aLoaded);

static TVmEnd RunOnce()
	{
	RChunk ram;
	THvMachineInfo info;
	Mem::FillZ(&info, sizeof(info));
	info.iRamBase = KVmRamBase; info.iRamSize = (TUint64)Cfg.iMem << 20; info.iVcpus = Cfg.iCpus;
	End = EVmRunning;
	TInt r = Hv.Open();
	if (r == KErrNotSupported || r == KErrNotFound) r = KErrHardwareNotAvailable;	// (no driver, or a processor without it: not the fault of a file of the machine)
	if (r == KErrNone) r = Hv.Create(info, ram);
	if (r == KErrNoMemory) Print(_L8("%d MB are too much for this machine now: %d MB can be used"), Cfg.iMem, Hv.RoomMb());
	if (r != KErrNone) { Print(_L8("no machine: error %d"), r); Hv.Close(); FailedWith = r; return EVmFailed; }
	Ram = ram.Base();
	RThread t[KHvMaxVcpus];
	TInt64 last[KHvMaxVcpus];
	TInt threads = 0;
	r = CreateDevices();
	if (r == KErrNone) r = LoadGuest();
	if (r == KErrNone) OpenLine(ETrue);
	if (r == KErrNone) Print(_L8("%d MB, %d processors; the guest starts %d ms after the monitor"), Cfg.iMem, Cfg.iCpus, Ms());
	for (TInt i = 0; i < Cfg.iCpus && r == KErrNone; ++i)
		{
		TBuf<8> n;
		n.Format(_L("vcpu%d"), i);
		last[i] = 0;
		r = t[i].Create(n, &VcpuThread, KVmStack, NULL, (TAny*)(TIntPtr)i);
		if (r == KErrNone) { ++threads; t[i].SetPriority(KVcpuPriority); t[i].Resume(); }
		}
	if (r != KErrNone) { Print(_L8("the guest was not started: error %d"), r); End = EVmFailed; FailedWith = r; }
	InputTo = M;
	if (r == KErrNone) { VmState = EPheVmRunning; Publish(); }
	while (End == EVmRunning)
		{
		if (!Cfg.iStats) { Done.Wait(); continue; }
		if (Done.Wait(Cfg.iStats * 1000000) == KErrTimedOut) PrintStats(t, threads, last, Cfg.iStats);
		}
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
	Lock.Wait(); InputTo = NULL; Lock.Signal();
	if (M && Cfg.iScreenW) M->iScreen.Close();
	if (M) { const TInt lost = M->iCard.Lost(); M->iNet.Close(); if (lost) Print(_L8("network: %d frames found no room in the guest"), lost); }
	Hv.Close();						// the machine ends here; the memory with the last handle
	ram.Close();
	if (M) { for (TInt i = 0; i < M->iOpen; ++i) { M->iQcow2[i].Flush(); M->iFiles[i].Close(); } }
	delete M;
	M = NULL;
	return (TVmEnd)End;
	}

// ---- the drivers: files that this program loads and frees. The physical ones that do not fit the machine refuse it

#ifdef __x86_64__
static const TText8* const KPdds[] = { (const TText8*)"vmx" };		// phehv_<name>.pdd
#else
static const TText8* const KPdds[] = { (const TText8*)"arm64" };
#endif
const TInt KPddCount = sizeof(KPdds) / sizeof(KPdds[0]);

static TInt FreeRamKB()
	{
	TMemoryInfoV1Buf b;
	return UserHal::MemoryInfo(b) == KErrNone ? (TInt)(b().iFreeRamInBytes >> 10) : 0;
	}
static TInt RamBefore;
static TBool Loaded;

static TInt LoadBackEnds()
	{
	RamBefore = FreeRamKB();
	Loaded = ETrue;
	TInt any = KErrNotFound;
	for (TInt i = 0; i < KPddCount; ++i)
		{
		TBuf<32> n(_L("phehv_"));
		TBuf<16> a; a.Copy(TPtrC8(KPdds[i]));
		n.Append(a);
		const TInt r = User::LoadPhysicalDevice(n);
		if (r == KErrNone || r == KErrAlreadyExists) any = KErrNone; else if (any == KErrNotFound) any = r;
		}
	if (any != KErrNone) Print(_L8("no driver for this architecture (phehv_*.pdd): error %d"), any);
	return any;
	}

static TInt LoadMachineDriver()
	{
	const TInt r = User::LoadLogicalDevice(_L("phehv"));
	if (r == KErrNone || r == KErrAlreadyExists) return KErrNone;
	Print(_L8("the driver phehv.ldd: error %d"), r);
	return r;
	}

static void FreeDrivers()			// (another monitor may still use them: they stay then)
	{
	if (!Loaded) return;
	Loaded = EFalse;
	TInt r = User::FreeLogicalDevice(KPheHvName);
	for (TInt i = 0; i < KPddCount; ++i)
		{
		TBuf<32> n(KPheHvName), a;
		a.Copy(TPtrC8(KPdds[i]));
		a[0] = (TText)User::UpperCase(a[0]);
		n.Append('.');
		n.Append(a);
		const TInt p = User::FreePhysicalDevice(n);
		if (r == KErrNone) r = p;
		}
	Print(_L8("drivers freed: %d; free RAM %d KB, before %d KB"), r, FreeRamKB(), RamBefore);
	}

// ---- the settings

static TPtrC Base;							// the settings file's drive and folder, while it is read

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
	if (name)
		{
		const TPtrC base(val.Locate(':') < 0 ? Base : TPtrC());
		if (base.Length() + val.Length() > name->MaxLength()) return KErrOverflow;
		TFileName v;
		if (CnvUtfConverter::ConvertToUnicodeFromUtf8(v, val) != 0) v.Copy(val);
		*name = base;
		name->Append(v);
		return KErrNone;
		}
	if (Is(key, _L8("name"))) { if (!val.Length()) return KErrArgument; CnvUtfConverter::ConvertToUnicodeFromUtf8(Cfg.iTitle, val); return KErrNone; }
	if (Is(key, _L8("screen")))
		{
		TInt h = 0;
		if (val == _L8("no")) { Cfg.iScreenW = Cfg.iScreenH = 0; return KErrNone; }
		if (val == _L8("yes")) { Cfg.iScreenW = 640; Cfg.iScreenH = 480; return KErrNone; }
		if (!number || lex.Get() != 'x' || lex.Val(h) != KErrNone || !lex.Eos() || n < 320 || h < 200 || n > 8192 || h > 4320) return KErrArgument;
		Cfg.iScreenW = n; Cfg.iScreenH = h;
		return KErrNone;
		}
	if (Is(key, _L8("cmdline"))) { if (val.Length() >= Cfg.iCmdLine.MaxLength()) return KErrOverflow; Cfg.iCmdLine = val; return KErrNone; }
	if (Is(key, _L8("console")))
		{
		Cfg.iConsole = val == _L8("serial") ? EVmConSerial : val == _L8("debug") ? EVmConDebug : val == _L8("tty") ? EVmConTty
			: val == _L8("window") ? EVmConWindow : EVmConAuto;
		return Cfg.iConsole != EVmConAuto ? KErrNone : KErrArgument;
		}
	if (Is(key, _L8("net")))
		{
		Cfg.iNet = val == _L8("yes") || val == _L8("1");
		return Cfg.iNet || val == _L8("no") || val == _L8("0") ? KErrNone : KErrArgument;
		}
	if (Is(key, _L8("forward")))
		{
		TInt to = 0;
		if (!number || lex.Get() != ':' || lex.Val(to) != KErrNone || !lex.Eos() || n < 1 || n > 65535 || to < 1 || to > 65535) return KErrArgument;
		if (Cfg.iForwards == KMaxForwards) return KErrOverflow;
		TVmForward& f = Cfg.iForward[Cfg.iForwards++];
		f.iHost = (TUint16)n; f.iGuest = (TUint16)to;
		Cfg.iNet = ETrue;
		return KErrNone;
		}
	if (!number) return KErrArgument;
	if (Is(key, _L8("mem"))) { if (n < 16 || n > 2047) return KErrArgument; Cfg.iMem = n; return KErrNone; }
	if (Is(key, _L8("newdisk"))) { if (n < 1 || n > 1000) return KErrArgument; Cfg.iNewDisk = n; return KErrNone; }
	if (Is(key, _L8("grow"))) { if (n < 1 || n > 1000) return KErrArgument; Cfg.iGrow = n; return KErrNone; }
	if (Is(key, _L8("cpus"))) { if (n < 1 || n > KHvMaxVcpus) return KErrArgument; Cfg.iCpus = n; return KErrNone; }
	if (Is(key, _L8("stats"))) { if (n < 0 || n > 1000) return KErrArgument; Cfg.iStats = n; return KErrNone; }
	if (Is(key, _L8("selftest"))) { Cfg.iSelfTest = n; return KErrNone; }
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
	Base.Set(aName.Left(aName.LocateReverse('\\') + 1));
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
	Base.Set(KNullDesC);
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
	if (r != KErrNone) Print(_L8("no virtual machines on this device: error %d"), r);
	else Print(_L8("virtual machines: architecture %d, up to %d processors, %d address bits, %d interrupt lines"), c.iArch, c.iMaxVcpus, c.iPhysBits, c.iIrqLines);
	return r;
	}

static TInt SelfTest()
	{
	RPheHvTest t;
	if (User::FreeLogicalDevice(KPheHvName) == KErrInUse)	// (left by a monitor that was killed: it goes; in use: it stays)
		{
		Print(_L8("a virtual machine is running: end it first"));
		return KErrInUse;
		}
	TInt r = User::LoadLogicalDevice(_L("phehvtest"));		// (it stands in for phehv.ldd: not while that is loaded)
	if (r == KErrNotFound) { Print(_L8("this image has no phehvtest.ldd")); return r; }
	if (r == KErrNone)
		{
		r = t.Open();
		if (r != KErrNone) Print(_L8("no virtual machines on this device: error %d"), r);
		else
			{
			r = t.Run();
			if (r == KErrNone) Print(_L8("self test passed"));
			else Print(_L8("self test: error %d (the kernel's log has the details)"), r);
			}
		t.Close();
		}
	else Print(_L8("the driver phehvtest.ldd: error %d"), r);
	User::FreeLogicalDevice(KPheHvName);
	return r;
	}

// messages and the guest's console go to the chosen line from here on
static void OpenLine(TBool aLoaded)
	{
	if (Cfg.iConsole == EVmConDebug || LineWanted) return;
	if (Cfg.iConsole == EVmConWindow && !aLoaded) return;			// (started from the application: it says what went wrong, a terminal would close with this program)
	if (Cfg.iConsole == EVmConWindow && Cfg.iScreenW) return;		// (the screen is the window; the terminal comes when it is asked for)
	LineWanted = Cfg.iConsole == EVmConAuto ? EVmConTty : Cfg.iConsole;
	WakeConsole();
	while (LineResult == KRequestPending) User::After(1000);
	const TInt r = LineResult;
	if (r != KErrNone && Cfg.iConsole != EVmConAuto)
		Print(_L8("the %S: error %d; output goes to the debug port"), Cfg.iConsole == EVmConSerial ? &_L8("serial port") : &_L8("terminal"), r);
	}

// this process gets the machine's name; KErrAlreadyExists = the machine runs
static TInt TakeName()
	{
	PheVmPlainName(Cfg.iName);
	TFindProcess f(KPheVmPattern);
	TBuf<KPheVmNameMax> other;
	TUint process;
	TInt state;
	while (PheVmNext(f, other, process, state) == KErrNone)
		if (other.CompareF(Cfg.iName) == 0) return KErrAlreadyExists;
	TBuf<KPheVmNameMax + 8> n(KPheVmPrefix);
	n.Append(Cfg.iName);
	TInt r = User::RenameProcess(n);
	_LIT_SECURITY_POLICY_PASS(KAll);
	_LIT_SECURITY_POLICY_C1(KDevice, ECapabilityWriteDeviceData);	// (who may open the driver may stop a machine)
	const TUint id = RProcess().Id();
	if (r == KErrNone) r = RProperty::Define(PheVmStateKey(id), RProperty::EInt, KAll, KDevice);
	if (r == KErrNone) r = RProperty::Define(PheVmCommandKey(id), RProperty::EInt, KAll, KDevice);
	if (r != KErrNone) return r;
	VmState = EPheVmStarting;
	Named = ETrue;
	Publish();
	return KErrNone;
	}

static void DropName()
	{
	if (!Named) return;
	RProperty::Delete(PheVmStateKey(RProcess().Id()));
	RProperty::Delete(PheVmCommandKey(RProcess().Id()));
	}

static TInt List()
	{
	TFindProcess f(KPheVmPattern);
	TBuf<KPheVmNameMax> n;
	TUint id;
	TInt state, count = 0;
	for (; PheVmNext(f, n, id, state) == KErrNone; ++count)
		{
		TBuf8<KPheVmNameMax> n8;
		n8.Copy(n);
		state &= 0xFF;
		Print(_L8("%S: %S, process %u"), &n8, state == EPheVmStarting ? &_L8("starting") : state == EPheVmStopping ? &_L8("switching off") : &_L8("running"), id);
		}
	if (!count) Print(_L8("no machine runs"));
	return KErrNone;
	}

static TInt Run()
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
			if (w == _L8("--selftest") || w == _L8("--caps"))
				{
				OpenLine(EFalse);
				TInt e = LoadBackEnds();
				if (e == KErrNone && w == _L8("--selftest")) return SelfTest();
				if (e == KErrNone) e = LoadMachineDriver();
				return e != KErrNone ? e : ShowCaps();
				}
			if (w == _L8("--list") || w.Left(7) == _L8("--stop=") || w.Left(6) == _L8("--cut="))
				{
				OpenLine(EFalse);
				if (w == _L8("--list")) return List();
				const TBool cut = w[2] == 'c';
				TBuf<KPheVmNameMax> n;
				n.Copy(w.Mid(cut ? 6 : 7).Left(KPheVmNameMax));
				r = PheVmCommand(n, cut ? EPheVmCut : EPheVmPower);
				if (r != KErrNone) Print(r == KErrNotFound ? _L8("no such machine runs") : _L8("error %d"), r);
				return r;
				}
			if (w.Left(9) == _L8("--config=")) { if (w.Length() - 9 <= config.MaxLength()) config.Copy(w.Mid(9)); }
			else if (w.Left(2) != _L8("--"))
				{
				if (config.Length() && !pass) r = KErrArgument;		// (a machine's name, once)
				else if (!pass)
					{
					TBuf<KPheVmNameMax> n;
					TInt size;
					if (w.Length() > n.MaxLength()) return KErrArgument;
					n.Copy(w);
					r = Fs.Handle() ? KErrNone : Fs.Connect();
					config.Format(KPheVmConfig, 'E', &n);
					if (r == KErrNone && SizeOf(config, size, NULL) != KErrNone) config[0] = 'C';
					}
				}
			else if (pass)
				{
				if (!disks && w.Left(7) == _L8("--disk=")) { Cfg.iDisks = 0; disks = ETrue; }
				r = Setting(w.Mid(2));
				}
			if (r != KErrNone) { Print(_L8("not understood (%d): %S"), r, &w); return r; }
			}
		if (pass) break;
		TInt r = Fs.Handle() ? KErrNone : Fs.Connect();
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
			TPtrC dir(config.Left(Max(0, config.LocateReverse('\\'))));
			if (!Cfg.iName.Length()) Cfg.iName = dir.Mid(dir.LocateReverse('\\') + 1).Left(KPheVmNameMax);
			}
		}
	delete args;
	delete word;
	if (!Cfg.iKernel.Length() && Cfg.iDisks)		// a disk alone: the firmware starts what is on it
		{
		_LIT(KDrives, "ECZ");
		TInt size;
		for (TInt i = 0; i < 3 && !Cfg.iKernel.Length(); ++i)
			{
			Cfg.iKernel.Format(_L("%c:\\resource\\phevmm\\uefi.fd"), KDrives()[i]);
			if (SizeOf(Cfg.iKernel, size, NULL) != KErrNone) Cfg.iKernel.Zero();
			}
		if (!Cfg.iKernel.Length()) { OpenLine(EFalse); Print(_L8("the firmware uefi.fd is not installed")); return KErrNotFound; }
		}
	if (Cfg.iKernel.Length())
		{
		if (!Cfg.iName.Length()) Cfg.iName = Cfg.iTitle.Length() ? TPtrC(Cfg.iTitle) : TPtrC(_L("guest"));
		const TInt n = TakeName();
		if (n != KErrNone)
			{
			OpenLine(EFalse);
			if (n == KErrAlreadyExists) Print(_L8("this machine is running already")); else Print(_L8("the machine's name: error %d"), n);
			return n;
			}
		}
	OpenLine(EFalse);
	if (!Cfg.iKernel.Length() && Cfg.iSelfTest < 2) { Print(_L8("no guest: give --kernel=, or a \\phevmm\\guest.cfg")); return KErrArgument; }
	TInt l = KErrNone;
	for (TInt n = 1; n < Cfg.iSelfTest; ++n)
		{
		l = LoadBackEnds();
		if (l == KErrNone) l = SelfTest();
		FreeDrivers();
		if (l != KErrNone || n == Cfg.iSelfTest - 1) return l;
		}
	l = LoadBackEnds();
	if (l == KErrNone && Cfg.iSelfTest) l = SelfTest();
	if (l == KErrNone) l = LoadMachineDriver();
	if (l != KErrNone) return l;
	TVmEnd e;
	do {
		e = RunOnce();
		Print(e == EVmOff ? _L8("the guest switched itself off") : e == EVmReset ? _L8("the guest starts again")
			: e == EVmUser ? _L8("ended from the console") : _L8("the guest stopped with an error"));
		} while (e == EVmReset);
	return e == EVmFailed ? FailedWith : KErrNone;
	}

TInt E32Main()
	{
	RProcess::Rendezvous(KErrNone);				// posix_spawn (zsh) waits for this before the program gets its terminal
	StartTick = User::NTickCount();
	Lock.CreateLocal();
	Done.CreateLocal(0);
	RingLock.CreateLocal();
	TInt r = ConThread.Create(_L("vmconsole"), &ConsoleThread, KVmStack, NULL, NULL);
	if (r != KErrNone) return r;
	ConThread.Resume();
	r = Run();
	FreeDrivers();
	DrainOutput();
	DropName();
	return r;
	}
