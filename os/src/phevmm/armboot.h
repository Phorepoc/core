// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// armboot.h -- starting an arm64 Linux kernel: the header of its "Image", where things go in the guest's memory, and the
// device tree that describes the machine. Free of operating system calls (the host test compiles this file).
// Provenance: basis: the Devicetree Specification v0.4 ch. 5 (flattened format); the arm64 boot protocol and the bindings
//   as published in the Linux documentation (Documentation/arch/arm64/booting.rst; interfaces, no code taken).
//   derived: new code (Phorepoc). not-read: kvmtool (GPL).
#ifndef __PHEVMM_ARMBOOT_H__
#define __PHEVMM_ARMBOOT_H__
#include "vmdev.h"

// a flattened device tree, written front to back
class TFdt
	{
public:
	TFdt(TVm8* aBuf, int aSize) : iBuf(aBuf), iSize(aSize), iPos(56), iNames(0), iOk(aSize >= 64) {}
	void Begin(const char* aName) { Put32(1); PutStr(aName); }
	void End() { Put32(2); }
	void Prop(const char* aName, const void* aData, int aLen)
		{
		Put32(3); Put32((TVm32)aLen); Put32((TVm32)Name(aName));
		const TVm8* d = (const TVm8*)aData;
		for (int i = 0; i < aLen; ++i) Put8(d[i]);
		Align();
		}
	void Str(const char* aName, const char* aVal) { int n = 0; while (aVal[n]) ++n; Prop(aName, aVal, n + 1); }
	void Empty(const char* aName) { Prop(aName, "", 0); }
	void Cells(const char* aName, const TVm32* aCells, int aCount)
		{
		Put32(3); Put32((TVm32)(4 * aCount)); Put32((TVm32)Name(aName));
		for (int i = 0; i < aCount; ++i) Put32(aCells[i]);
		}
	void U32(const char* aName, TVm32 aVal) { Cells(aName, &aVal, 1); }
	void U64(const char* aName, TVm64 aVal) { const TVm32 c[2] = { (TVm32)(aVal >> 32), (TVm32)aVal }; Cells(aName, c, 2); }
	void Reg(TVm64 aBase, TVm64 aSize)
		{
		const TVm32 c[4] = { (TVm32)(aBase >> 32), (TVm32)aBase, (TVm32)(aSize >> 32), (TVm32)aSize };
		Cells("reg", c, 4);
		}
	int Finish()			// the size, or -1 = the buffer was too small
		{
		Put32(9);
		const int strings = iPos, structure = iPos - 56;
		for (int i = 0; i < iNames; ++i) Put8((TVm8)iName[i]);
		Align();
		if (!iOk) return -1;
		const int total = iPos;
		iPos = 0;
		Put32(0xD00DFEED); Put32((TVm32)total); Put32(56); Put32((TVm32)strings); Put32(40);
		Put32(17); Put32(16); Put32(0); Put32((TVm32)iNames); Put32((TVm32)structure);
		Put32(0); Put32(0); Put32(0); Put32(0);		// no memory reservations
		iPos = total;
		return total;
		}
private:
	void Put8(TVm8 aV) { if (iPos < iSize) iBuf[iPos] = aV; else iOk = false; ++iPos; }
	void Put32(TVm32 aV) { for (int s = 24; s >= 0; s -= 8) Put8((TVm8)(aV >> s)); }
	void Align() { while (iPos & 3) Put8(0); }
	void PutStr(const char* aS) { do Put8((TVm8)*aS); while (*aS++); Align(); }
	int Name(const char* aName)
		{
		for (int i = 0; i < iNames; )
			{
			int k = 0;
			while (iName[i + k] && iName[i + k] == aName[k]) ++k;
			if (!iName[i + k] && !aName[k]) return i;
			while (iName[i]) ++i;
			++i;
			}
		const int at = iNames;
		do { if (iNames == (int)sizeof(iName)) { iOk = false; return 0; } iName[iNames++] = *aName; } while (*aName++);
		return at;
		}
	TVm8* iBuf;
	int iSize, iPos, iNames;
	bool iOk;
	char iName[512];
	};

// ---- the machine a guest finds

const TVm64 KVmGicd = 0x08000000, KVmGicc = 0x08010000;		// (the kernel's: phehv.h KHvArm64Gicd, KHvArm64Gicc)
const TVm64 KVmUart = 0x09000000, KVmRtc = 0x09010000, KVmFwCfg = 0x09020000, KVmVirtio = 0x0A000000;
const TVm32 KVmWindow = 0x1000;								// each device's registers
const int KVmUartLine = 1, KVmVirtioLine = 16;				// the first device's interrupt line; the next one's follows
const TVm64 KVmRamBase = 0x40000000;

struct TArmBoot
	{
	TVm64 iRamSize;
	int iCpus, iVirtio;				// how many virtio devices
	TVm64 iInitrd, iInitrdSize;		// guest address, 0 = none
	const char* iCmdLine;
	bool iScreen;					// the guest has a screen: its console goes there, not to the serial port
	TVm8 iSeed[32];					// for the guest's random numbers
	};

inline int ArmDeviceTree(TVm8* aBuf, int aSize, const TArmBoot& aB)
	{
	TFdt f(aBuf, aSize);
	f.Begin("");
	f.U32("#address-cells", 2); f.U32("#size-cells", 2); f.U32("interrupt-parent", 1);
	f.Str("compatible", "linux,dummy-virt"); f.Str("model", "phevmm");
	f.Begin("chosen");
	f.Str("bootargs", aB.iCmdLine); if (!aB.iScreen) f.Str("stdout-path", "/pl011@9000000");
	if (aB.iInitrd) { f.U64("linux,initrd-start", aB.iInitrd); f.U64("linux,initrd-end", aB.iInitrd + aB.iInitrdSize); }
	f.Prop("rng-seed", aB.iSeed, sizeof(aB.iSeed));
	f.End();
	f.Begin("memory@40000000"); f.Str("device_type", "memory"); f.Reg(KVmRamBase, aB.iRamSize); f.End();
	f.Begin("cpus");
	f.U32("#address-cells", 1); f.U32("#size-cells", 0);
	for (int i = 0; i < aB.iCpus; ++i)
		{
		char n[] = "cpu@0"; n[4] = (char)('0' + i);
		f.Begin(n); f.Str("device_type", "cpu"); f.Str("compatible", "arm,armv8"); f.U32("reg", (TVm32)i); f.Str("enable-method", "psci"); f.End();
		}
	f.End();
	f.Begin("psci"); f.Prop("compatible", "arm,psci-1.0\0arm,psci-0.2", 26); f.Str("method", "hvc"); f.End();
	f.Begin("intc@8000000");
	f.Str("compatible", "arm,cortex-a15-gic"); f.U32("#interrupt-cells", 3); f.Empty("interrupt-controller");
	const TVm32 gic[8] = { 0, (TVm32)KVmGicd, 0, 0x1000, 0, (TVm32)KVmGicc, 0, 0x2000 };
	f.Cells("reg", gic, 8); f.U32("phandle", 1);
	f.End();
	f.Begin("timer");
	f.Str("compatible", "arm,armv8-timer"); f.Empty("always-on");
	const TVm32 cpus = ((1u << aB.iCpus) - 1) << 8 | 4;		// level, high; the secure, physical, virtual, hypervisor timer
	const TVm32 t[12] = { 1, 13, cpus, 1, 14, cpus, 1, 11, cpus, 1, 10, cpus };
	f.Cells("interrupts", t, 12);
	f.End();
	f.Begin("apb-pclk"); f.Str("compatible", "fixed-clock"); f.U32("#clock-cells", 0); f.U32("clock-frequency", 24000000); f.U32("phandle", 2); f.End();
	f.Begin("pl011@9000000");
	f.Prop("compatible", "arm,pl011\0arm,primecell", 24); f.Reg(KVmUart, KVmWindow);
	const TVm32 ui[3] = { 0, (TVm32)KVmUartLine, 4 }, clk[2] = { 2, 2 };
	f.Cells("interrupts", ui, 3); f.Cells("clocks", clk, 2); f.Prop("clock-names", "uartclk\0apb_pclk", 17);
	f.End();
	f.Begin("pl031@9010000");			// no interrupt: it has no alarm
	f.Prop("compatible", "arm,pl031\0arm,primecell", 24); f.Reg(KVmRtc, KVmWindow); f.U32("clocks", 2); f.Str("clock-names", "apb_pclk");
	f.End();
	f.Begin("fw-cfg@9020000"); f.Str("compatible", "qemu,fw-cfg-mmio"); f.Reg(KVmFwCfg, 0x18); f.Empty("dma-coherent"); f.End();
	for (int i = 0; i < aB.iVirtio; ++i)
		{
		char n[] = "virtio@a000000"; n[10] = (char)('0' + i);
		const TVm32 vi[3] = { 0, (TVm32)(KVmVirtioLine + i), 4 };
		f.Begin(n); f.Str("compatible", "virtio,mmio"); f.Reg(KVmVirtio + (TVm64)i * KVmWindow, KVmWindow); f.Cells("interrupts", vi, 3); f.End();
		}
	f.End();
	return f.Finish();
	}

// ---- the kernel file

enum TArmImage { EArmImageOk, EArmImageCompressed, EArmImageBad };
struct TArmLayout { TVm64 iKernel, iDtb, iInitrd; };

// aHead: the file's first 64 bytes. aMemSize: what the kernel takes in memory, its zeroed data included
inline TArmImage ArmImageCheck(const TVm8* aHead, TVm64 aFileSize, TVm64& aOffset, TVm64& aMemSize)
	{
	const TVm32 w1 = *(const TVm32*)(aHead + 4);
	if ((aHead[0] == 0x1F && aHead[1] == 0x8B) || w1 == 0x676D697A) return EArmImageCompressed;		// gzip, "zimg" (EFI zboot)
	if (aFileSize < 64 || *(const TVm32*)(aHead + 56) != 0x644D5241) return EArmImageBad;			// "ARM\x64"
	aOffset = *(const TVm64*)(aHead + 8);
	aMemSize = *(const TVm64*)(aHead + 16);
	const TVm64 flags = *(const TVm64*)(aHead + 24);
	if (!aMemSize) { aOffset = 0x80000; aMemSize = aFileSize + 0x400000; }		// before Linux 3.17
	if ((flags & 1) || aOffset >= 0x200000 || aMemSize < aFileSize || aMemSize > 0x40000000) return EArmImageBad;
	return EArmImageOk;
	}

// a compressed kernel (EArmImageCompressed): where in the file its gzip stream is. Two forms: the file is the stream ("Image.gz"), or an
// EFI program around it (the kernel's "zboot": "MZ", at 4 "zimg", at 8 the stream's place and length, at 24 the name of the method)
inline bool ArmImageStream(const TVm8* aHead, TVm64 aFileSize, TVm64& aAt, TVm64& aLen)
	{
	if (aHead[0] == 0x1F && aHead[1] == 0x8B) { aAt = 0; aLen = aFileSize; return aFileSize >= 18; }
	if (*(const TVm32*)(aHead + 4) != 0x676D697A) return false;
	if (*(const TVm32*)(aHead + 24) != 0x70697A67 || *(const TVm32*)(aHead + 28)) return false;		// "gzip"
	aAt = *(const TVm32*)(aHead + 8);
	aLen = *(const TVm32*)(aHead + 12);
	return aAt >= 64 && aLen >= 18 && aAt < aFileSize && aLen <= aFileSize - aAt;
	}

// kernel at the bottom, the device tree in the last 2 MB, the initial RAM disk below it
inline bool ArmPlace(TVm64 aRamSize, TVm64 aOffset, TVm64 aMemSize, TVm64 aInitrdSize, TArmLayout& aL)
	{
	const TVm64 K2M = 0x200000;
	if (aRamSize < 2 * K2M || aInitrdSize > aRamSize) return false;
	const TVm64 end = aRamSize - K2M, kernelEnd = aOffset + aMemSize;
	if (kernelEnd > end || aInitrdSize > end - kernelEnd) return false;
	aL.iKernel = KVmRamBase + aOffset;
	aL.iDtb = KVmRamBase + end;
	const TVm64 at = (end - aInitrdSize) & ~0xFFFull;
	if (at < kernelEnd) return false;
	aL.iInitrd = aInitrdSize ? KVmRamBase + at : 0;
	return true;
	}
#endif
