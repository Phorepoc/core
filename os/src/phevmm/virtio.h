// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// virtio.h -- virtio devices for a guest over the memory-mapped transport (version 2): the split queue, the transport's
// registers, a disk, a network card, a console and a power button. Free of operating system calls (vmdev.h); the monitor holds one lock around every call.
// Provenance: basis: the OASIS specification "Virtual I/O Device (VIRTIO) Version 1.2": 2.7 (split virtqueues), 4.2 (MMIO),
//   5.1 (network), 5.2 (block), 5.3 (console), 5.8 (input). derived: new code (Phorepoc). not-read: kvmtool, KVM, QEMU (GPL).
#ifndef __PHEVMM_VIRTIO_H__
#define __PHEVMM_VIRTIO_H__
#include "vmdev.h"

struct TVmSeg { TVm8* iPtr; TVm32 iLen; bool iWrite; };		// iWrite: the device writes it

const int KVirtioQueueMax = 128;
const int KVirtioSegs = KVirtioQueueMax;

class TVirtQueue
	{
public:
	void Reset() { iNum = 0; iReady = false; iDesc = iAvail = iUsed = 0; iLast = 0; }

	bool Start(const TGuestMem& aMem)			// the driver says it is ready: check the three areas
		{
		iReady = false;
		if (!iNum || iNum > (TVm32)KVirtioQueueMax || (iNum & (iNum - 1))) return false;
		if ((iDesc & 15) || (iAvail & 1) || (iUsed & 3)) return false;
		iD = aMem.At(iDesc, 16 * iNum);
		iA = aMem.At(iAvail, 6 + 2 * iNum);
		iU = aMem.At(iUsed, 6 + 8 * iNum);
		iLast = 0;
		return iReady = iD && iA && iU;
		}

	// the next request: its head, or -1 = none, -2 = the driver broke the rules
	int Pop(const TGuestMem& aMem, TVmSeg* aSegs, int& aCount)
		{
		aCount = 0;
		if (!iReady) return -1;
		const TVm16 avail = __atomic_load_n((TVm16*)(iA + 2), __ATOMIC_ACQUIRE);
		if (avail == iLast) return -1;
		if ((TVm16)(avail - iLast) > iNum) return -2;
		const TVm32 head = *(volatile TVm16*)(iA + 4 + 2 * (iLast & (iNum - 1)));
		TVm32 d = head;
		bool in = false;
		for (;;)
			{
			if (d >= iNum || aCount == KVirtioSegs) return -2;			// (a loop ends at the segment limit)
			const TVm8* p = iD + 16 * d;
			const TVm64 addr = *(const volatile TVm64*)p;
			const TVm32 len = *(const volatile TVm32*)(p + 8);
			const TVm16 flags = *(const volatile TVm16*)(p + 12), next = *(const volatile TVm16*)(p + 14);
			TVmSeg& s = aSegs[aCount++];
			s.iPtr = aMem.At(addr, len);
			s.iLen = len;
			s.iWrite = (flags & 2) != 0;
			if (!s.iPtr || (flags & 4) || (in && !s.iWrite)) return -2;	// indirect was not offered; readable parts come first
			in = s.iWrite;
			if (!(flags & 1)) break;
			d = next;
			}
		++iLast;
		return (int)head;
		}

	void Push(int aHead, TVm32 aLen)
		{
		const TVm16 idx = *(volatile TVm16*)(iU + 2);
		TVm8* e = iU + 4 + 8 * (idx & (iNum - 1));
		*(volatile TVm32*)e = (TVm32)aHead;
		*(volatile TVm32*)(e + 4) = aLen;
		__atomic_store_n((TVm16*)(iU + 2), (TVm16)(idx + 1), __ATOMIC_RELEASE);
		}

	bool WantsInterrupt() const
		{
		__atomic_thread_fence(__ATOMIC_SEQ_CST);
		return !(*(volatile TVm16*)iA & 1);
		}
public:
	TVm32 iNum;
	bool iReady;
	TVm64 iDesc, iAvail, iUsed;
private:
	TVm8 *iD, *iA, *iU;
	TVm16 iLast;
	};

class TVirtioMmio : public TVmDevice
	{
public:
	enum { KQueues = 2, KNeedsReset = 64 };
	TVirtioMmio(TVm32 aId, int aQueues) : iId(aId), iQueues(aQueues), iLine(0) { iMem.iHost = 0; iMem.iBase = iMem.iSize = 0; Reset(); }
	void Set(const TGuestMem& aMem, MVmLine* aLine) { iMem = aMem; iLine = aLine; }

	TVm64 Read(TVm32 aOff, int aSize)
		{
		if (aOff >= 0x100) return Config(aOff - 0x100, aSize);
		TVirtQueue* q = iSel < (TVm32)iQueues ? &iQ[iSel] : 0;
		switch (aOff)
			{
			case 0x000: return 0x74726976;			// "virt"
			case 0x004: return 2;
			case 0x008: return iId;
			case 0x00C: return 0x50484F52;			// a vendor of our own
			case 0x010: { const TVm64 f = Features() | (1ull << 32); return (TVm32)(iFeatSel == 0 ? f : iFeatSel == 1 ? f >> 32 : 0); }
			case 0x034: return q ? KVirtioQueueMax : 0;
			case 0x044: return q && q->iReady;
			case 0x060: return iIsr;
			case 0x070: return iStatus;
			case 0x0B0: case 0x0B4: case 0x0B8: case 0x0BC: return 0xFFFFFFFF;		// no shared memory (0 would be a region of no size)
			default: return 0;						// 0x0FC, the configuration's generation: it never changes
			}
		}

	void Write(TVm32 aOff, int aSize, TVm64 aVal)
		{
		const TVm32 v = (TVm32)aVal;
		if (aOff >= 0x100) { SetConfig(aOff - 0x100, aSize, v); return; }
		if (aSize != 4) return;
		TVirtQueue* q = iSel < (TVm32)iQueues ? &iQ[iSel] : 0;
		switch (aOff)
			{
			case 0x014: iFeatSel = v; return;
			case 0x020: if (iDrvSel < 2) iDrv[iDrvSel] = v; return;
			case 0x024: iDrvSel = v; return;
			case 0x030: iSel = v; return;
			case 0x050: if (v < (TVm32)iQueues && (iStatus & 4) && !(iStatus & KNeedsReset)) Notify((int)v); return;
			case 0x064: iIsr &= ~v; Update(); return;
			case 0x070:
				if (!v) { Reset(); Restart(); return; }
				// FEATURES_OK stays only if the driver took VERSION_1 and nothing that was not offered
				if ((v & 8) && !(iStatus & 8) && (!(iDrv[1] & 1) || (((TVm64)iDrv[1] << 32 | iDrv[0]) & ~(Features() | (1ull << 32)))))
					{ iStatus |= v & ~8u; return; }
				iStatus |= v;
				return;
			default: break;
			}
		if (!q) return;
		if (aOff == 0x044)
			{
			if (!(v & 1)) q->iReady = false;
			else if (!q->Start(iMem)) Broken();
			return;
			}
		if (q->iReady) return;
		switch (aOff)
			{
			case 0x038: q->iNum = v ? v : KVirtioQueueMax; break;		// (UEFI writes 0 when its driver leaves the size as it is)
			case 0x080: Low(q->iDesc, v); break;
			case 0x084: High(q->iDesc, v); break;
			case 0x090: Low(q->iAvail, v); break;
			case 0x094: High(q->iAvail, v); break;
			case 0x0A0: Low(q->iUsed, v); break;
			case 0x0A4: High(q->iUsed, v); break;
			default: break;
			}
		}
protected:
	virtual TVm64 Features() = 0;
	virtual TVm64 Config(TVm32 aOff, int aSize) = 0;
	virtual void SetConfig(TVm32, int, TVm32) {}
	virtual void Restart() {}						// the driver starts the device anew
	virtual void Notify(int aQueue) = 0;			// the driver put something into a queue

	void Reset()
		{
		iStatus = iIsr = iFeatSel = iDrvSel = iDrv[0] = iDrv[1] = iSel = 0;
		for (int i = 0; i < KQueues; ++i) iQ[i].Reset();
		Update();
		}
	void Used(TVirtQueue& aQ) { if (aQ.WantsInterrupt()) { iIsr |= 1; Update(); } }
	void Broken() { iStatus |= KNeedsReset; if (iStatus & 4) { iIsr |= 2; Update(); } }
	void Update() { if (iLine) iLine->Line(iIsr != 0); }
	static void Low(TVm64& aTo, TVm32 aV) { aTo = (aTo >> 32 << 32) | aV; }
	static void High(TVm64& aTo, TVm32 aV) { aTo = (TVm32)aTo | (TVm64)aV << 32; }
protected:
	TVm32 iId;
	int iQueues;
	TGuestMem iMem;
	MVmLine* iLine;
	TVirtQueue iQ[KQueues];
	TVm32 iStatus, iIsr, iFeatSel, iDrvSel, iDrv[2], iSel;
	TVmSeg iSegs[KVirtioSegs];
	};

// ---- the disk

class MVmDisk
	{
public:
	virtual bool Read(TVm64 aPos, TVm8* aTo, TVm32 aLen) = 0;
	virtual bool Write(TVm64 aPos, const TVm8* aFrom, TVm32 aLen) = 0;
	virtual bool Flush() = 0;
	};

class TVirtioBlk : public TVirtioMmio
	{
public:
	TVirtioBlk() : TVirtioMmio(2, 1), iDisk(0), iBytes(0), iReadOnly(false) {}
	void SetDisk(MVmDisk* aDisk, TVm64 aBytes, bool aReadOnly) { iDisk = aDisk; iBytes = aBytes & ~511ull; iReadOnly = aReadOnly; }
protected:
	TVm64 Features() { return (1u << 2) | (1u << 6) | (1u << 9) | (iReadOnly ? 1u << 5 : 0); }		// SEG_MAX, BLK_SIZE, FLUSH, RO
	TVm64 Config(TVm32 aOff, int aSize)
		{
		TVm8 c[24];
		for (int i = 0; i < 24; ++i) c[i] = 0;
		for (int i = 0; i < 8; ++i) c[i] = (TVm8)((iBytes >> 9) >> (8 * i));
		c[12] = KVirtioSegs - 2;
		c[21] = 512 >> 8;
		TVm64 v = 0;
		for (int i = 0; i < aSize; ++i) if (aOff + i < 24) v |= (TVm64)c[aOff + i] << (8 * i);
		return v;
		}
	void Notify(int)
		{
		int n, head;
		bool any = false;
		while ((head = iQ[0].Pop(iMem, iSegs, n)) >= 0)
			{
			// header (16 bytes, readable), the data, one status byte (the last writable byte)
			if (n < 2 || iSegs[0].iWrite || iSegs[0].iLen != 16 || !iSegs[n-1].iWrite || iSegs[n-1].iLen != 1) { head = -2; break; }
			TVm32 done = 0;
			const TVm8 status = Do(*(TVm32*)iSegs[0].iPtr, *(TVm64*)(iSegs[0].iPtr + 8), iSegs + 1, n - 2, done);
			*iSegs[n-1].iPtr = status;
			iQ[0].Push(head, done + 1);
			any = true;
			}
		if (any) Used(iQ[0]);
		if (head == -2) Broken();
		}
private:
	enum { KOk = 0, KIoErr = 1, KUnsupported = 2 };
	TVm8 Do(TVm32 aType, TVm64 aSector, TVmSeg* aSegs, int aCount, TVm32& aDone)
		{
		if (aType == 4) return iDisk && iDisk->Flush() ? KOk : KIoErr;
		if (aType == 8)								// GET_ID: 20 bytes
			{
			static const char KId[] = "phevmm";
			if (aCount != 1 || !aSegs[0].iWrite) return KIoErr;
			for (TVm32 i = 0; i < aSegs[0].iLen && i < 20; ++i) aSegs[0].iPtr[i] = i < sizeof(KId) ? (TVm8)KId[i] : 0;
			aDone = aSegs[0].iLen < 20 ? aSegs[0].iLen : 20;
			return KOk;
			}
		if (aType > 1) return KUnsupported;
		if (aType == 1 && iReadOnly) return KIoErr;
		if (aSector > iBytes >> 9) return KIoErr;
		TVm64 pos = aSector << 9;
		for (int i = 0; i < aCount; ++i)
			{
			TVmSeg& s = aSegs[i];
			if (s.iWrite != (aType == 0) || (s.iLen & 511) || s.iLen > iBytes - pos) return KIoErr;
			if (!iDisk || !(aType == 0 ? iDisk->Read(pos, s.iPtr, s.iLen) : iDisk->Write(pos, s.iPtr, s.iLen))) return KIoErr;
			pos += s.iLen;
			if (aType == 0) aDone += s.iLen;
			}
		return KOk;
		}
	MVmDisk* iDisk;
	TVm64 iBytes;
	bool iReadOnly;
	};

// ---- the console: queue 0 to the guest, queue 1 from it

class TVirtioConsole : public TVirtioMmio
	{
public:
	TVirtioConsole() : TVirtioMmio(3, 2), iOut(0) {}
	void SetOut(MVmOut* aOut) { iOut = aOut; }
	int Input(const TVm8* aData, int aLen)
		{
		int taken = 0, n, head = 0;
		if (!(iStatus & 4) || (iStatus & KNeedsReset)) return 0;
		while (taken < aLen && (head = iQ[0].Pop(iMem, iSegs, n)) >= 0)
			{
			TVm32 put = 0;
			for (int i = 0; i < n; ++i)
				for (TVm32 k = 0; iSegs[i].iWrite && k < iSegs[i].iLen && taken < aLen; ++k, ++put) iSegs[i].iPtr[k] = aData[taken++];
			iQ[0].Push(head, put);
			if (!put) { head = -2; break; }
			}
		if (taken) Used(iQ[0]);
		if (head == -2) Broken();
		return taken;
		}
protected:
	TVm64 Features() { return 0; }
	TVm64 Config(TVm32, int) { return 0; }
	void Notify(int aQueue)
		{
		if (aQueue != 1) return;
		int n, head;
		bool any = false;
		while ((head = iQ[1].Pop(iMem, iSegs, n)) >= 0)
			{
			for (int i = 0; i < n; ++i) if (!iSegs[i].iWrite && iOut) iOut->Out(iSegs[i].iPtr, (int)iSegs[i].iLen);
			iQ[1].Push(head, 0);
			any = true;
			}
		if (any) Used(iQ[1]);
		if (head == -2) Broken();
		}
private:
	MVmOut* iOut;
	};

// ---- the network card: queue 0 to the guest, queue 1 from it; every frame stands behind a header of 12 bytes

class MVmFrames { public: virtual void Send(const TVm8* aFrame, int aLen) = 0; };		// where the guest's frames go

class TVirtioNet : public TVirtioMmio
	{
public:
	enum { KHeader = 12, KFrame = 1514 };
	TVirtioNet() : TVirtioMmio(1, 2), iOut(0), iLost(0) { for (int i = 0; i < 6; ++i) iMac[i] = 0; }
	void SetNet(MVmFrames* aOut, const TVm8* aMac) { iOut = aOut; for (int i = 0; i < 6; ++i) iMac[i] = aMac[i]; }
	bool Frame(const TVm8* aData, int aLen)			// a frame for the guest; false: it offers no room for it, the frame is lost
		{
		int n;
		if (!(iStatus & 4) || (iStatus & KNeedsReset)) return false;
		const int head = iQ[0].Pop(iMem, iSegs, n);
		if (head == -1) { ++iLost; return false; }
		TVm32 put = 0;
		const TVm32 all = KHeader + (TVm32)aLen;
		for (int i = 0; head >= 0 && i < n; ++i)
			for (TVm32 k = 0; iSegs[i].iWrite && k < iSegs[i].iLen && put < all; )
				{
				if (put < KHeader) { iSegs[i].iPtr[k++] = put == 10 ? 1 : 0; ++put; continue; }		// no offloads; one buffer
				TVm32 c = iSegs[i].iLen - k;
				if (c > all - put) c = all - put;
				__builtin_memcpy(iSegs[i].iPtr + k, aData + (put - KHeader), c);
				k += c; put += c;
				}
		if (put < all) { Broken(); return false; }
		iQ[0].Push(head, put);
		Used(iQ[0]);
		return true;
		}
	int Lost() const { return iLost; }
protected:
	TVm64 Features() { return (1u << 3) | (1u << 5) | (1u << 16); }		// MTU, MAC, STATUS
	TVm64 Config(TVm32 aOff, int aSize)
		{
		// the address, status (1: the line is up), pairs of queues, the largest packet
		const TVm8 c[12] = { iMac[0], iMac[1], iMac[2], iMac[3], iMac[4], iMac[5], 1, 0, 1, 0, 1500 & 255, 1500 >> 8 };
		TVm64 v = 0;
		for (int i = 0; i < aSize; ++i) if (aOff + i < sizeof(c)) v |= (TVm64)c[aOff + i] << (8 * i);
		return v;
		}
	void Notify(int aQueue)
		{
		if (aQueue != 1) return;
		int n, head;
		bool any = false;
		while ((head = iQ[1].Pop(iMem, iSegs, n)) >= 0)
			{
			TVm32 skip = KHeader, len = 0;
			bool fits = true;
			for (int i = 0; i < n; ++i)
				{
				if (iSegs[i].iWrite) { fits = false; break; }
				const TVm32 s = iSegs[i].iLen < skip ? iSegs[i].iLen : skip;
				const TVm32 c = iSegs[i].iLen - s;
				skip -= s;
				if (c > KFrame - len) { fits = false; break; }
				__builtin_memcpy(iFrame + len, iSegs[i].iPtr + s, c);
				len += c;
				}
			if (fits && len && iOut) iOut->Send(iFrame, (int)len);
			iQ[1].Push(head, 0);
			any = true;
			}
		if (any) Used(iQ[1]);
		if (head == -2) Broken();
		}
private:
	MVmFrames* iOut;
	int iLost;
	TVm8 iMac[6];
	TVm8 iFrame[KFrame];
	};

// ---- an input device with one key, the power button: queue 0 = events to the guest, queue 1 = lights from it

class TVirtioPowerKey : public TVirtioMmio
	{
public:
	TVirtioPowerKey() : TVirtioMmio(18, 2), iSelect(0), iSubSel(0) {}
	bool Press()									// down and up; false: the guest has no driver for it (yet)
		{
		static const TVm16 KEv[4][3] = { { 1, KPower, 1 }, { 0, 0, 0 }, { 1, KPower, 0 }, { 0, 0, 0 } };		// type, code, value
		if (!(iStatus & 4) || (iStatus & KNeedsReset)) return false;
		int sent = 0, n, head = 0;
		while (sent < 4 && (head = iQ[0].Pop(iMem, iSegs, n)) >= 0)
			{
			const bool fits = n == 1 && iSegs[0].iWrite && iSegs[0].iLen >= 8;
			if (fits)
				{
				TVm8* p = iSegs[0].iPtr;
				for (int i = 0; i < 8; ++i) p[i] = 0;
				p[0] = (TVm8)KEv[sent][0]; p[2] = (TVm8)KEv[sent][1]; p[4] = (TVm8)KEv[sent][2];
				++sent;
				}
			iQ[0].Push(head, fits ? 8 : 0);
			if (!fits) { head = -2; break; }
			}
		if (sent) Used(iQ[0]);
		if (head == -2) Broken();
		return sent == 4;
		}
protected:
	enum { KPower = 116 };
	TVm64 Features() { return 0; }
	// select, subsel, size, 5 reserved bytes, then what was asked for: its name (1), or the bits of an event type (0x11)
	TVm64 Config(TVm32 aOff, int aSize)
		{
		TVm64 v = 0;
		for (int i = 0; i < aSize && i < 8; ++i) v |= (TVm64)Byte(aOff + (TVm32)i) << (8 * i);
		return v;
		}
	void SetConfig(TVm32 aOff, int aSize, TVm32 aVal)
		{
		for (int i = 0; i < aSize; ++i, aVal >>= 8)
			{
			if (aOff + (TVm32)i == 0) iSelect = (TVm8)aVal;
			else if (aOff + (TVm32)i == 1) iSubSel = (TVm8)aVal;
			}
		}
	void Notify(int aQueue)
		{
		if (aQueue != 1) return;
		int n, head;
		bool any = false;
		while ((head = iQ[1].Pop(iMem, iSegs, n)) >= 0) { iQ[1].Push(head, 0); any = true; }
		if (any) Used(iQ[1]);
		if (head == -2) Broken();
		}
private:
	TVm8 Byte(TVm32 aAt) const
		{
		static const char KName[] = "power button";
		const bool name = iSelect == 1 && !iSubSel, keys = iSelect == 0x11 && iSubSel == 1;
		if (aAt == 0) return iSelect;
		if (aAt == 1) return iSubSel;
		if (aAt == 2) return name ? (TVm8)(sizeof(KName) - 1) : keys ? (TVm8)(KPower / 8 + 1) : 0;
		if (name && aAt >= 8 && aAt < 8 + sizeof(KName) - 1) return (TVm8)KName[aAt - 8];
		return keys && aAt == 8 + KPower / 8 ? 1 << (KPower & 7) : 0;
		}
	TVm8 iSelect, iSubSel;
	};
#endif
