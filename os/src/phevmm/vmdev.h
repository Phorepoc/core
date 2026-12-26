// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// vmdev.h -- what a guest's devices need, free of any operating system call, so that the host test compiles this file:
// the view of the guest's memory, a device's register window, its interrupt line, and the PL011 serial port.
// Everything a guest writes is untrusted: each address and length it gives is checked here before it is used.
// Provenance: basis: Arm PrimeCell UART (PL011) TRM, DDI 0183. derived: new code (Phorepoc). not-read: kvmtool, KVM (GPL).
#ifndef __PHEVMM_VMDEV_H__
#define __PHEVMM_VMDEV_H__

typedef unsigned char TVm8;
typedef unsigned short TVm16;
typedef unsigned int TVm32;
typedef unsigned long long TVm64;

// the guest's memory as the monitor sees it
struct TGuestMem
	{
	TVm8* iHost;
	TVm64 iBase, iSize;
	TVm8* At(TVm64 aGpa, TVm64 aLen) const		// NULL unless all of it is memory
		{
		if (aGpa < iBase || aGpa - iBase > iSize || aLen > iSize - (aGpa - iBase)) return 0;
		return iHost + (aGpa - iBase);
		}
	};

class MVmLine { public: virtual void Line(bool aLevel) = 0; };		// an interrupt line of the guest
class MVmOut { public: virtual void Out(const TVm8* aData, int aLen) = 0; };	// where a console's characters go

class TVmDevice
	{
public:
	virtual TVm64 Read(TVm32 aOff, int aSize) = 0;
	virtual void Write(TVm32 aOff, int aSize, TVm64 aVal) = 0;
	virtual int Input(const TVm8*, int) { return 0; }		// characters for a console: how many it took
	};

class TPl011 : public TVmDevice
	{
public:
	TPl011() : iOut(0), iLine(0), iHead(0), iTail(0), iImsc(0), iTx(0), iCr(0x300), iLcr(0), iIbrd(0), iFbrd(0), iIfls(0x12), iLevel(false) {}
	void Set(MVmOut* aOut, MVmLine* aLine) { iOut = aOut; iLine = aLine; }

	TVm64 Read(TVm32 aOff, int)
		{
		switch (aOff & 0xFFC)
			{
			case 0x000:
				{
				if (iHead == iTail) return 0;
				const TVm8 c = iBuf[iTail];
				iTail = (iTail + 1) % KSize;
				Update();
				return c;
				}
			case 0x018: return (1u << 7) | (iHead == iTail ? 1u << 4 : 0);		// TXFE: sending never waits; RXFE
			case 0x024: return iIbrd;
			case 0x028: return iFbrd;
			case 0x02C: return iLcr;
			case 0x030: return iCr;
			case 0x034: return iIfls;
			case 0x038: return iImsc;
			case 0x03C: return Ris();
			case 0x040: return Ris() & iImsc;
			case 0xFE0: return 0x11;		// the identification: PL011, revision r1p5, PrimeCell
			case 0xFE4: return 0x10;
			case 0xFE8: return 0x34;
			case 0xFF0: return 0x0D;
			case 0xFF4: return 0xF0;
			case 0xFF8: return 0x05;
			case 0xFFC: return 0xB1;
			default: return 0;
			}
		}

	void Write(TVm32 aOff, int, TVm64 aVal)
		{
		const TVm32 v = (TVm32)aVal;
		switch (aOff & 0xFFC)
			{
			case 0x000:
				{
				const TVm8 c = (TVm8)v;
				if (iOut) iOut->Out(&c, 1);
				iTx = 1u << 5;				// the FIFO went through its trigger level
				break;
				}
			case 0x024: iIbrd = v & 0xFFFF; break;
			case 0x028: iFbrd = v & 0x3F; break;
			case 0x02C: iLcr = v & 0xFF; break;
			case 0x030: iCr = v & 0xFFFF; break;
			case 0x034: iIfls = v & 0x3F; break;
			case 0x038: iImsc = v & 0x7FF; break;
			case 0x044: if (v & (1u << 5)) iTx = 0; break;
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
	TVm32 Ris() const { return (iHead != iTail ? (1u << 4) | (1u << 6) : 0) | iTx; }	// receive, receive timeout, transmit
	void Update()
		{
		const bool l = (Ris() & iImsc) != 0;
		if (l != iLevel) { iLevel = l; if (iLine) iLine->Line(l); }
		}
	enum { KSize = 256 };
	MVmOut* iOut;
	MVmLine* iLine;
	TVm8 iBuf[KSize];
	int iHead, iTail;
	TVm32 iImsc, iTx, iCr, iLcr, iIbrd, iFbrd, iIfls;
	bool iLevel;
	};

// the real-time clock PL031: seconds since 1970, no alarm. A guest that sets it moves its own clock, never the device's
class MVmClock { public: virtual TVm32 Seconds() = 0; };
class TPl031 : public TVmDevice
	{
public:
	TPl031() : iClock(0), iOffset(0) {}
	void Set(MVmClock* aClock) { iClock = aClock; }
	TVm64 Read(TVm32 aOff, int)
		{
		switch (aOff & 0xFFC)
			{
			case 0x000: return (TVm32)(iClock->Seconds() + iOffset);
			case 0x00C: return 1;			// running
			case 0xFE0: return 0x31;		// the identification: PL031, PrimeCell
			case 0xFE4: return 0x10;
			case 0xFE8: return 0x04;
			case 0xFF0: return 0x0D;
			case 0xFF4: return 0xF0;
			case 0xFF8: return 0x05;
			case 0xFFC: return 0xB1;
			default: return 0;
			}
		}
	void Write(TVm32 aOff, int, TVm64 aVal) { if ((aOff & 0xFFC) == 0x008) iOffset = (TVm32)aVal - iClock->Seconds(); }
private:
	MVmClock* iClock;
	TVm32 iOffset;
	};
#endif
