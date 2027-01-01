// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// pcboot.h -- the x86-64 guest's machine: a PC without a BIOS and without a chipset. What it has is in ACPI tables of the "hardware
// reduced" kind: processors, an IOAPIC, a 16550 serial port, a real-time clock's registers, virtio devices in memory. A Linux kernel is started by its
// 64-bit boot protocol, in long mode with the first 4 GB mapped one to one. Free of operating system calls (the host test compiles
// this file).
// Provenance: basis: the ACPI Specification 6.4 (ch. 5 the tables, 6.4 the resource descriptors, 20 AML; 4.1 hardware reduced, 4.8.3.7 the sleep control
//   register); the x86 boot protocol and its zero page as published in the Linux documentation (Documentation/arch/x86/boot.rst and zero-page.rst;
//   interfaces, no code taken); the National Semiconductor PC16550D and Motorola MC146818A data sheets.
//   derived: new code (Phorepoc). not-read: kvmtool, KVM, QEMU (GPL).
#ifndef __PHEVMM_PCBOOT_H__
#define __PHEVMM_PCBOOT_H__
#include "vmdev.h"

// ---- the machine a guest finds (the local APICs at FEE00000h and the IOAPIC at FEC00000h are the kernel's: vapic.h there)

const TVm64 KVmRamBase = 0;
const TVm64 KVmVirtio = 0xD0000000;
const TVm32 KVmWindow = 0x1000;
const int KVmUartLine = 4, KVmVirtioLine = 8;
const TVm32 KPcUart = 0x3F8, KPcClock = 0x70, KPcSleep = 0x600, KPcReset = 0xCF9, KPcKeyboard = 0x64;

// where things lie in the guest's first MB
const TVm64 KPcZeroPage = 0x7000, KPcCmdLine = 0x8000, KPcTables = 0x9000, KPcSetupData = 0xF000, KPcLowEnd = 0x9FC00, KPcAcpi = 0xE0000, KPcHigh = 0x100000;
const int KPcCmdLineMax = 0x1000, KPcAcpiSize = 0x10000;

// a 16550 serial port: what is sent is sent at once
class T16550 : public TVmDevice
	{
public:
	T16550() : iOut(0), iLine(0), iHead(0), iTail(0), iIer(0), iLcr(0), iMcr(0), iScr(0), iFcr(0), iDll(1), iDlm(0), iSent(false), iLevel(false) {}
	void Set(MVmOut* aOut, MVmLine* aLine) { iOut = aOut; iLine = aLine; }

	TVm64 Read(TVm32 aOff, int)
		{
		switch (aOff & 7)
			{
			case 0:
				{
				if (iLcr & 0x80) return iDll;
				if (iHead == iTail) return 0;
				const TVm8 c = iBuf[iTail];
				iTail = (iTail + 1) % KSize;
				Update();
				return c;
				}
			case 1: return iLcr & 0x80 ? iDlm : iIer;
			case 2:
				{
				const TVm32 v = Cause();
				if (v == 2) { iSent = false; Update(); }		// (reading it answers "the transmitter is empty")
				return v | (iFcr & 1 ? 0xC0 : 0);
				}
			case 3: return iLcr;
			case 4: return iMcr;
			case 5: return 0x60 | (iHead != iTail ? 1 : 0);
			case 6: return iMcr & 0x10 ? ((iMcr & 1) << 5 | (iMcr & 2) << 3 | (iMcr & 4) << 4 | (iMcr & 8) << 4) : 0xB0;		// loop back; else CTS, DSR, DCD
			default: return iScr;
			}
		}

	void Write(TVm32 aOff, int, TVm64 aVal)
		{
		const TVm8 v = (TVm8)aVal;
		switch (aOff & 7)
			{
			case 0:
				if (iLcr & 0x80) { iDll = v; break; }
				if (iMcr & 0x10) Input(&v, 1); else if (iOut) iOut->Out(&v, 1);
				iSent = true;
				break;
			case 1:
				if (iLcr & 0x80) { iDlm = v; break; }
				if ((v & 2) && !(iIer & 2)) iSent = true;
				iIer = v & 15;
				break;
			case 2: iFcr = v; if (v & 2) iHead = iTail = 0; break;
			case 3: iLcr = v; break;
			case 4: iMcr = v & 0x1F; break;
			case 7: iScr = v; break;
			default: break;
			}
		Update();
		}

	int Input(const TVm8* aData, int aLen)
		{
		int n = 0;
		for (; n < aLen && (iHead + 1) % KSize != iTail; ++n) { iBuf[iHead] = aData[n]; iHead = (iHead + 1) % KSize; }
		Update();
		return n;
		}
private:
	TVm32 Cause() const { return (iIer & 1) && iHead != iTail ? 4 : (iIer & 2) && iSent ? 2 : 1; }
	void Update()
		{
		const bool l = Cause() != 1;
		if (l != iLevel) { iLevel = l; if (iLine) iLine->Line(l); }
		}
	enum { KSize = 256 };
	MVmOut* iOut;
	MVmLine* iLine;
	TVm8 iBuf[KSize];
	int iHead, iTail;
	TVm8 iIer, iLcr, iMcr, iScr, iFcr, iDll, iDlm;
	bool iSent, iLevel;
	};

// the PC's I/O ports
class TPcPorts
	{
public:
	enum TEnd { ENothing, EOff, EReset };
	TPcPorts() : iClock(0), iOffset(0), iIndex(0) {}
	void Set(MVmClock* aClock) { iClock = aClock; }
	T16550& Uart() { return iUart; }

	TVm64 Read(TVm32 aPort, int aSize)
		{
		if (aPort >= KPcUart && aPort < KPcUart + 8) return iUart.Read(aPort - KPcUart, 1);
		if (aPort == KPcClock + 1) return Clock();
		if (aPort == KPcSleep || aPort == KPcSleep + 1) return 0;
		return aSize >= 4 ? 0xFFFFFFFF : (1u << (8 * aSize)) - 1;		// nothing there
		}
	TEnd Write(TVm32 aPort, int, TVm64 aVal)
		{
		if (aPort >= KPcUart && aPort < KPcUart + 8) iUart.Write(aPort - KPcUart, 1, aVal);
		else if (aPort == KPcClock) iIndex = aVal & 0x7F;
		else if (aPort == KPcSleep && (aVal & 0x20)) return EOff;			// SLP_EN; only S5 is offered
		else if ((aPort == KPcReset && (aVal & 4)) || (aPort == KPcKeyboard && (aVal & 0xFF) == 0xFE)) return EReset;
		return ENothing;
		}
private:
	static TVm32 Bcd(TVm32 aV) { return aV / 10 << 4 | aV % 10; }
	TVm32 Clock()			// the MC146818's registers, in BCD and 24 hours. Setting it has no effect
		{
		if (iIndex == 0x0A) return 0x26;
		if (iIndex == 0x0B) return 0x02;
		if (iIndex == 0x0D) return 0x80;
		const TVm32 t = iClock ? iClock->Seconds() : 0, days = t / 86400, s = t % 86400;
		// civil date from days since 1970 (years that begin in March)
		const TVm32 z = days + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
		const TVm32 doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, day = doy - (153 * mp + 2) / 5 + 1, month = mp < 10 ? mp + 3 : mp - 9;
		const TVm32 year = yoe + era * 400 + (month <= 2 ? 1 : 0);
		switch (iIndex)
			{
			case 0: return Bcd(s % 60);
			case 2: return Bcd(s / 60 % 60);
			case 4: return Bcd(s / 3600);
			case 6: return Bcd((days + 4) % 7 + 1);
			case 7: return Bcd(day);
			case 8: return Bcd(month);
			case 9: return Bcd(year % 100);
			case 0x32: return Bcd(year / 100);
			default: return 0;
			}
		}
	T16550 iUart;
	MVmClock* iClock;
	TVm32 iOffset, iIndex;
	};

// ---- ACPI

// bytes, front to back
class TPcBytes
	{
public:
	TPcBytes(TVm8* aBuf, int aSize) : iBuf(aBuf), iSize(aSize), iPos(0), iOk(true) {}
	void B(TVm32 aV) { if (iPos < iSize) iBuf[iPos] = (TVm8)aV; else iOk = false; ++iPos; }
	void W(TVm32 aV) { B(aV); B(aV >> 8); }
	void D(TVm32 aV) { W(aV); W(aV >> 16); }
	void Q(TVm64 aV) { D((TVm32)aV); D((TVm32)(aV >> 32)); }
	void S(const char* aS, int aLen) { for (int i = 0; i < aLen; ++i) B((TVm8)aS[i]); }
	void Zero(int aTo) { while (iPos < aTo) B(0); }
	void Put32(int aAt, TVm32 aV) { for (int i = 0; i < 4; ++i) if (aAt + i < iSize) iBuf[aAt + i] = (TVm8)(aV >> 8 * i); }
	void Align() { while (iPos & 15) B(0); }

	// a table: its header, and at the end its length and check sum. Returns where it begins
	int Table(const char* aName, int aRevision)
		{
		Align();
		const int at = iPos;
		S(aName, 4); D(0); B((TVm32)aRevision); B(0); S("PHEPOC", 6); S("PHEVMM  ", 8); D(1); S("PHE ", 4); D(1);
		return at;
		}
	void EndTable(int aAt) { Put32(aAt + 4, (TVm32)(iPos - aAt)); Sum(aAt, iPos - aAt, aAt + 9); }
	void Sum(int aFrom, int aLen, int aAt)
		{
		if (aFrom + aLen > iSize) return;
		TVm8 s = 0;
		iBuf[aAt] = 0;
		for (int i = 0; i < aLen; ++i) s = (TVm8)(s + iBuf[aFrom + i]);
		iBuf[aAt] = (TVm8)-s;
		}
	// AML: a length in front of what it counts, always in its two byte form (up to 4095)
	int Package() { const int at = iPos; W(0); return at; }
	void EndPackage(int aAt)
		{
		const int n = iPos - aAt;
		if (n > 4095 || aAt + 1 >= iSize) { iOk = false; return; }
		iBuf[aAt] = (TVm8)(0x40 | (n & 15)); iBuf[aAt + 1] = (TVm8)(n >> 4);
		}
	int Device(const char* aName) { W(0x825B); const int at = Package(); S(aName, 4); return at; }
	void Name(const char* aName) { B(0x08); S(aName, 4); }
	int Resources() { Name("_CRS"); B(0x11); const int at = Package(); B(0x0A); iCount = iPos; B(0); return at; }
	void EndResources(int aAt) { W(0x0079); if (iCount < iSize) iBuf[iCount] = (TVm8)(iPos - iCount - 1); EndPackage(aAt); }
	void Interrupt(int aLine) { B(0x89); W(6); B(1); B(1); D((TVm32)aLine); }		// for this device, level, active high
	void Ports(TVm32 aFrom, int aCount) { B(0x47); B(1); W(aFrom); W(aFrom); B(1); B((TVm32)aCount); }
	void Memory(TVm32 aFrom, TVm32 aSize) { B(0x86); W(9); B(1); D(aFrom); D(aSize); }
	void Address(int aSpace, int aBits, TVm64 aAt) { B((TVm32)aSpace); B((TVm32)aBits); B(0); B(1); Q(aAt); }		// a "generic address", accessed in bytes
	int Pos() const { return iPos; }
	bool Ok() const { return iOk; }
private:
	TVm8* iBuf;
	int iSize, iPos, iCount;
	bool iOk;
	};

// the tables, for guest address aGpa; the root pointer comes first. The size, -1 = too small a buffer
inline int PcAcpi(TVm8* aBuf, int aSize, TVm64 aGpa, int aCpus, int aVirtio)
	{
	TPcBytes b(aBuf, aSize);
	b.S("RSD PTR ", 8); b.B(0); b.S("PHEPOC", 6); b.B(2); b.D(0); b.D(36);
	const int root = b.Pos();
	b.Q(0); b.D(0);

	const int dsdt = b.Table("DSDT", 2);
	b.Name("_S5_"); b.B(0x12); { const int p = b.Package(); b.B(4); b.W(0x050A); b.W(0x050A); b.B(0); b.B(0); b.EndPackage(p); }
	b.B(0x10);
	const int scope = b.Package();
	b.S("\\_SB_", 5);
		{
		const int d = b.Device("COM1");
		b.Name("_HID"); b.B(0x0C); b.D(0x0105D041);			// PNP0501
		b.Name("_UID"); b.B(0);
		const int r = b.Resources(); b.Ports(KPcUart, 8); b.Interrupt(KVmUartLine); b.EndResources(r);
		b.EndPackage(d);
		}
		{
		const int d = b.Device("RTC0");
		b.Name("_HID"); b.B(0x0C); b.D(0x000BD041);			// PNP0B00
		const int r = b.Resources(); b.Ports(KPcClock, 2); b.EndResources(r);
		b.EndPackage(d);
		}
	for (int i = 0; i < aVirtio; ++i)
		{
		char n[] = "VIO0"; n[3] = (char)(i < 10 ? '0' + i : 'A' + i - 10);
		const int d = b.Device(n);
		b.Name("_HID"); b.B(0x0D); b.S("LNRO0005", 9);
		b.Name("_UID"); b.B(0x0A); b.B((TVm32)i);
		b.Name("_CCA"); b.B(1);
		const int r = b.Resources(); b.Memory((TVm32)KVmVirtio + (TVm32)i * KVmWindow, KVmWindow); b.Interrupt(KVmVirtioLine + i); b.EndResources(r);
		b.EndPackage(d);
		}
	b.EndPackage(scope);
	b.EndTable(dsdt);

	const int fadt = b.Table("FACP", 6);
	b.Zero(fadt + 40); b.D((TVm32)aGpa + (TVm32)dsdt);
	b.Zero(fadt + 109); b.W(1 << 2);						// no VGA
	b.Zero(fadt + 112); b.D(1u << 20 | 1u << 10 | 1u << 5 | 1u << 4 | 1);		// hardware reduced, a reset register, no fixed buttons, WBINVD
	b.Address(1, 8, KPcReset); b.B(6); b.Zero(fadt + 131); b.B(4);
	b.Zero(fadt + 140); b.Q(aGpa + (TVm64)dsdt);
	b.Zero(fadt + 244); b.Address(1, 8, KPcSleep); b.Address(1, 8, KPcSleep + 1);
	b.S("Phorepoc", 8);
	b.EndTable(fadt);

	const int madt = b.Table("APIC", 5);
	b.D(0xFEE00000); b.D(0);
	for (int i = 0; i < aCpus; ++i) { b.B(0); b.B(8); b.B((TVm32)i); b.B((TVm32)i); b.D(1); }
	b.B(1); b.B(12); b.B((TVm32)aCpus); b.B(0); b.D(0xFEC00000); b.D(0);
	b.B(4); b.B(6); b.B(0xFF); b.W(0); b.B(1);				// LINT1 of every processor is the NMI
	b.EndTable(madt);

	const int xsdt = b.Table("XSDT", 1);
	b.Q(aGpa + (TVm64)fadt); b.Q(aGpa + (TVm64)madt);
	b.EndTable(xsdt);
	if (!b.Ok()) return -1;
	b.Put32(root, (TVm32)aGpa + (TVm32)xsdt); b.Put32(root + 4, 0);
	b.Sum(0, 20, 8);
	b.Sum(0, 36, 32);
	return b.Pos();
	}

// ---- the kernel file ("bzImage"): its own set-up code for real mode, which is not used, then the 64-bit program that unpacks itself

struct TPcImage
	{
	TVm32 iSetup;						// bytes before the program
	TVm64 iLoad, iMemSize, iInitrdMax;
	int iCmdLineMax;
	};
const int KPcHeadSize = 0x400;			// what PcImageCheck and PcBootParams need of the file

inline bool PcImageCheck(const TVm8* aHead, TVm64 aFileSize, TPcImage& aI)
	{
	if (aFileSize < 0x10000 || *(const TVm32*)(aHead + 0x202) != 0x53726448) return false;		// "HdrS"
	const TVm32 version = *(const TVm16*)(aHead + 0x206);
	if (version < 0x20C || !(*(const TVm16*)(aHead + 0x236) & 1)) return false;					// with an entry for 64-bit mode
	aI.iSetup = ((aHead[0x1F1] ? aHead[0x1F1] : 4u) + 1) * 512;
	aI.iLoad = *(const TVm64*)(aHead + 0x258);
	aI.iMemSize = *(const TVm32*)(aHead + 0x260);
	aI.iInitrdMax = *(const TVm32*)(aHead + 0x22C);
	aI.iCmdLineMax = (int)*(const TVm32*)(aHead + 0x238);
	const TVm64 program = aFileSize - aI.iSetup;
	if (aI.iSetup >= aFileSize || aI.iLoad < KPcHigh || (aI.iLoad & 0xFFF) || aI.iLoad > 0x40000000 || aI.iMemSize > 0x40000000) return false;
	if (aI.iMemSize < program) aI.iMemSize = program;
	return true;
	}

// where the initial RAM disk goes: as high as it may. 0 = no room
inline TVm64 PcInitrdAt(TVm64 aRamSize, const TPcImage& aI, TVm64 aSize)
	{
	TVm64 top = aRamSize;
	if (aI.iInitrdMax && top > aI.iInitrdMax + 1) top = aI.iInitrdMax + 1;
	const TVm64 low = aI.iLoad + aI.iMemSize;
	if (low > aRamSize || aSize > top) return 0;
	const TVm64 at = (top - aSize) & ~0xFFFull;
	return at >= low ? at : 0;
	}

struct TPcBoot
	{
	TVm64 iRamSize;
	int iCpus, iVirtio;
	TVm64 iInitrd, iInitrdSize;
	const char* iCmdLine;
	TVm8 iSeed[32];
	};

// everything in the first MB: the page tables, the tables, the command line, the "zero page". aRam: at least 1 MB, cleared
inline bool PcPrepare(TVm8* aRam, const TVm8* aHead, const TPcBoot& aB)
	{
	TVm64* t = (TVm64*)(aRam + KPcTables);
	t[0] = (KPcTables + 0x1000) | 3;
	for (int i = 0; i < 4; ++i) t[512 + i] = (KPcTables + 0x2000 + (TVm64)i * 0x1000) | 3;
	for (TVm64 i = 0; i < 2048; ++i) t[1024 + i] = i << 21 | 0x83;
	if (PcAcpi(aRam + KPcAcpi, KPcAcpiSize, KPcAcpi, aB.iCpus, aB.iVirtio) < 0) return false;
	int n = 0;
	for (; aB.iCmdLine[n]; ++n) { if (n == KPcCmdLineMax - 1) return false; aRam[KPcCmdLine + n] = (TVm8)aB.iCmdLine[n]; }
	aRam[KPcCmdLine + n] = 0;

	TVm8* z = aRam + KPcZeroPage;
	const int end = 0x202 + aHead[0x201];		// the header ends where its jump goes
	for (int i = 0x1F1; i < end && i < 0x290; ++i) z[i] = aHead[i];
	z[0x210] = 0xFF;							// a loader without a number
	z[0x211] |= 1;
	*(TVm32*)(z + 0x218) = (TVm32)aB.iInitrd; *(TVm32*)(z + 0x21C) = (TVm32)aB.iInitrdSize;
	*(TVm32*)(z + 0x228) = (TVm32)KPcCmdLine;
	*(TVm64*)(z + 0x70) = KPcAcpi;				// the ACPI root pointer
	TVm8* s = aRam + KPcSetupData;				// the seed for its random numbers
	*(TVm64*)s = 0; *(TVm32*)(s + 8) = 9; *(TVm32*)(s + 12) = sizeof(aB.iSeed);
	for (unsigned i = 0; i < sizeof(aB.iSeed); ++i) s[16 + i] = aB.iSeed[i];
	*(TVm64*)(z + 0x250) = KPcSetupData;
	const struct { TVm64 iFrom, iTo; TVm32 iType; } map[] = { { 0, KPcLowEnd, 1 }, { KPcAcpi, KPcAcpi + KPcAcpiSize, 3 }, { KPcAcpi + KPcAcpiSize, KPcHigh, 2 }, { KPcHigh, aB.iRamSize, 1 } };
	for (int i = 0; i < 4; ++i)
		{
		TVm8* e = z + 0x2D0 + 20 * i;
		*(TVm64*)e = map[i].iFrom; *(TVm64*)(e + 8) = map[i].iTo - map[i].iFrom; *(TVm32*)(e + 16) = map[i].iType;
		}
	z[0x1E8] = 4;
	return true;
	}
#endif
