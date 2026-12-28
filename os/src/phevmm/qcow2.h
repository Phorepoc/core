// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// qcow2.h -- a disk in the qcow2 format: the file holds only what was written, and most ready-made system images come in it. Free of
// operating system calls (the host test compiles this file and compares with qemu-img).
// Can: versions 2 and 3, clusters of 512 bytes to 2 MB, compressed clusters (deflate), zero clusters, making a new empty disk,
// making a disk larger.
// Only read: disks with tiny clusters (below 4 KB) that may outgrow their table of counts, disks marked as damaged.
// Cannot, and says so: a backing file, encryption, snapshots, external data, extended tables, compression with zstd.
// The file is untrusted: every offset in it is checked. New data goes to the end of the file; the space of a compressed cluster that was
// written over is not used again.
// Tables are kept in memory until Flush(), then written in the order counts, tables, first table, so that a power cut in between leaves
// the disk as it was at the last Flush() of the guest.
// Provenance: basis: "Qcow2 Image File Format" (QEMU's documentation of the format, docs/interop/qcow2.rst; interface, no code taken).
//   derived: new code (Phorepoc). not-read: QEMU's block/qcow2*.c.
#ifndef __PHEVMM_QCOW2_H__
#define __PHEVMM_QCOW2_H__
#include "virtio.h"

class TQcow2 : public MVmDisk
	{
public:
	enum TState { EOk, ENotQcow2, EUnsupported, EBroken, ENoMemory };
	typedef bool (*TInflate)(const TVm8* aIn, int aInLen, TVm8* aOut, int aOutLen);		// a raw deflate stream; all of aOut or false

	TQcow2() : iFile(0), iInflate(0), iL1(0), iRefTable(0), iBuf(0), iPacked(0), iPlain(0), iPlainOf(0), iTick(0), iL1Dirty(false), iRefTableDirty(false), iMarks(false), iOk(false)
		{ for (int i = 0; i < KSlots; ++i) { iL2[i].iData = 0; iRef[i].iData = 0; } }
	~TQcow2() { Close(); }
	static bool Is(const TVm8* aHead) { return Get32(aHead) == 0x514649FB; }
	TVm64 Size() const { return iSize; }

	TState Open(MVmDisk& aFile, TVm64 aFileSize, bool aReadOnly, TInflate aInflate)
		{
		iFile = &aFile; iFileSize = aFileSize; iReadOnly = aReadOnly; iInflate = aInflate;
		TVm8 h[112];
		for (unsigned i = 0; i < sizeof(h); ++i) h[i] = 0;
		if (aFileSize < 72 || !aFile.Read(0, h, aFileSize < sizeof(h) ? (TVm32)aFileSize : (TVm32)sizeof(h)) || !Is(h)) return ENotQcow2;
		const TVm32 version = Get32(h + 4), bits = Get32(h + 20), l1 = Get32(h + 36), refClusters = Get32(h + 56);
		if (version != 2 && version != 3) return EUnsupported;
		if (Get64(h + 8) || Get32(h + 32) || Get32(h + 60)) return EUnsupported;		// a backing file, encryption, snapshots
		if (version == 3)
			{
			if (Get64(h + 72) & ~3ull) return EUnsupported;		// (0: closed without its counts, 1: marked as damaged)
			if (Get64(h + 72) || Get32(h + 96) != 4) iReadOnly = true;
			iMarks = Get64(h + 88) != 0;
			}
		if (bits < 9 || bits > 21) return EUnsupported;
		iBits = bits; iCluster = 1u << bits; iPerTable = iCluster / 8;
		iSize = Get64(h + 24);
		iL1At = Get64(h + 40); iRefTableAt = Get64(h + 48);
		const TVm64 covers = (TVm64)iCluster * iPerTable, need = iSize / covers + (iSize % covers != 0);
		if (iSize > 1ull << 50 || l1 < need || l1 > 0x80000 || !Good(iL1At) || !Good(iRefTableAt) || !iL1At) return EBroken;
		if (iL1At >= aFileSize || iRefTableAt >= aFileSize || !refClusters || (TVm64)refClusters << bits > 0x400000) return EBroken;
		iL1Count = l1; iRefCount = refClusters * iPerTable;
		iEnd = (aFileSize + iCluster - 1) & ~(TVm64)(iCluster - 1);
		// the table of counts does not grow here. It is large enough for 16 TB with the usual clusters of 64 KB; with tiny ones a disk that could
		// outgrow it is only read
		if (((TVm64)iRefCount * (iCluster / 2)) << bits < iEnd + iSize + (iSize >> 4)) iReadOnly = true;
		iSlots = bits <= 16 ? KSlots : 2;
		iL1 = new TVm8[(iL1Count ? iL1Count : 1) * 8];
		iRefTable = new TVm8[iRefCount * 8];
		iBuf = new TVm8[iCluster]; iPlain = new TVm8[iCluster]; iPacked = new TVm8[2 * iCluster + 512];
		if (!iL1 || !iRefTable || !iBuf || !iPlain || !iPacked) return ENoMemory;
		for (int i = 0; i < iSlots; ++i)
			{
			iL2[i].iData = new TVm8[iCluster]; iRef[i].iData = new TVm8[iCluster];
			if (!iL2[i].iData || !iRef[i].iData) return ENoMemory;
			iL2[i].iAt = iRef[i].iAt = 0; iL2[i].iDirty = iRef[i].iDirty = false; iL2[i].iUsed = iRef[i].iUsed = 0;
			}
		if (!FileRead(iL1At, iL1, iL1Count * 8) || !FileRead(iRefTableAt, iRefTable, iRefCount * 8)) return EBroken;
		iOk = true;
		return EOk;
		}
	bool ReadOnly() const { return iReadOnly; }

	// makes the disk larger (never smaller), right after Open(): the first table gets more entries, in the clusters it has. With the usual
	// clusters of 64 KB they have room for 4 TB
	bool Grow(TVm64 aSize)
		{
		if (aSize <= iSize) return true;
		if (!iOk || iReadOnly || aSize > 1ull << 50 || (aSize & 511)) return false;
		const TVm64 covers = (TVm64)iCluster * iPerTable, need = aSize / covers + (aSize % covers != 0);
		const TVm64 room = (((TVm64)iL1Count * 8 + iCluster - 1) & ~(TVm64)(iCluster - 1)) / 8;
		if (need > room || ((TVm64)iRefCount * (iCluster / 2)) << iBits < iEnd + aSize + (aSize >> 4) || !Unmark()) return false;
		if (need > iL1Count)
			{
			const TVm32 had = iL1Count * 8, more = (TVm32)need * 8 - had;
			TVm8* l1 = new TVm8[had + more];
			if (!l1) return false;
			Copy(l1, iL1, had);
			Zero(l1 + had, more);
			if (!FileWrite(iL1At + had, l1 + had, more)) { delete[] l1; return false; }
			delete[] iL1;
			iL1 = l1; iL1Count = (TVm32)need;
			}
		TVm8 h[16];
		Put64(h, aSize); Put32(h + 8, 0); Put32(h + 12, iL1Count);		// size, no encryption, entries: one write within one sector
		if (!iFile->Flush() || !FileWrite(24, h, 16) || !iFile->Flush()) return false;
		iSize = aSize;
		return true;
		}

	void Close()			// (Flush() first)
		{
		delete[] iL1; delete[] iRefTable; delete[] iBuf; delete[] iPlain; delete[] iPacked;
		iL1 = iRefTable = iBuf = iPlain = iPacked = 0;
		iOk = false;
		for (int i = 0; i < KSlots; ++i) { delete[] iL2[i].iData; delete[] iRef[i].iData; iL2[i].iData = iRef[i].iData = 0; }
		}

	bool Read(TVm64 aPos, TVm8* aTo, TVm32 aLen)
		{
		if (aPos > iSize || aLen > iSize - aPos) return false;
		TVm64 from = 0; TVm8* to = 0; TVm32 run = 0;			// neighbours in the file are read at once
		while (aLen)
			{
			const TVm32 in = (TVm32)aPos & (iCluster - 1), n = Min(aLen, iCluster - in);
			TVm64 e;
			if (!Entry(aPos, e)) return false;
			const TVm64 at = Plain(e);
			if (at == KBad) return false;
			if (at && run && at + in == from + run) run += n;
			else
				{
				if (run && !FileRead(from, to, run)) return false;
				run = 0;
				if (at) { from = at + in; to = aTo; run = n; }
				else if (e & KPackedBit) { if (!Unpack(e)) return false; Copy(aTo, iPlain + in, n); }
				else Zero(aTo, n);
				}
			aPos += n; aTo += n; aLen -= n;
			}
		return !run || FileRead(from, to, run);
		}

	bool Write(TVm64 aPos, const TVm8* aFrom, TVm32 aLen)
		{
		if (iReadOnly || aPos > iSize || aLen > iSize - aPos || !Unmark()) return false;
		while (aLen)
			{
			const TVm32 in = (TVm32)aPos & (iCluster - 1), n = Min(aLen, iCluster - in);
			TTable* t = Table(aPos, true);
			if (!t) return false;
			TVm8* const p = t->iData + ((aPos >> iBits) & (iPerTable - 1)) * 8;
			const TVm64 e = Get64(p), at = Plain(e);
			if (at == KBad) return false;
			if (at && (e & KOwnBit)) { if (!FileWrite(at + in, aFrom, n)) return false; }
			else
				{
				const TVm8* whole = aFrom;
				if (n != iCluster)
					{
					if (at) { if (!FileRead(at, iBuf, iCluster)) return false; }
					else if (e & KPackedBit) { if (!Unpack(e)) return false; Copy(iBuf, iPlain, iCluster); }
					else Zero(iBuf, iCluster);
					Copy(iBuf + in, aFrom, n);
					whole = iBuf;
					}
				const TVm64 fresh = New();
				if (!fresh || !FileWrite(fresh, whole, iCluster)) return false;
				Put64(p, fresh | KOwnBit);
				t->iDirty = true;
				}
			aPos += n; aFrom += n; aLen -= n;
			}
		return true;
		}

	bool Flush() { return !iOk || (Sync() && iFile->Flush()); }

	// a new empty disk
	static bool Create(MVmDisk& aFile, TVm64 aSize)
		{
		const TVm32 K = 0x10000;
		const TVm64 covers = (TVm64)K * (K / 8), l1 = aSize / covers + (aSize % covers != 0);
		if (!aSize || l1 > K / 8) return false;
		TVm8* b = new TVm8[K];
		if (!b) return false;
		bool ok = true;
		for (int part = 3; part >= 0; --part)		// the header last: before that the file is no disk
			{
			Zero(b, K);
			if (part == 2) for (int i = 0; i < 4; ++i) b[2 * i + 1] = 1;		// four clusters are in use
			if (part == 1) Put64(b, 2 * K);
			if (part == 0)
				{
				Put32(b, 0x514649FB); Put32(b + 4, 3); Put32(b + 20, 16); Put64(b + 24, aSize);
				Put32(b + 36, (TVm32)l1); Put64(b + 40, 3 * K); Put64(b + 48, K); Put32(b + 56, 1);
				Put32(b + 96, 4); Put32(b + 100, 104);
				}
			ok = ok && aFile.Write((TVm64)part * K, b, K);
			}
		delete[] b;
		return ok && aFile.Flush();
		}
private:
	enum { KSlots = 8 };
	static const TVm64 KBad = ~0ull, KPackedBit = 1ull << 62, KOwnBit = 1ull << 63, KOffset = 0x00FFFFFFFFFFFE00ull;
	struct TTable { TVm64 iAt; TVm8* iData; bool iDirty; TVm32 iUsed; };		// iAt 0: free

	static TVm32 Get32(const TVm8* p) { return (TVm32)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
	static TVm64 Get64(const TVm8* p) { return (TVm64)Get32(p) << 32 | Get32(p + 4); }
	static void Put32(TVm8* p, TVm32 v) { p[0] = (TVm8)(v >> 24); p[1] = (TVm8)(v >> 16); p[2] = (TVm8)(v >> 8); p[3] = (TVm8)v; }
	static void Put64(TVm8* p, TVm64 v) { Put32(p, (TVm32)(v >> 32)); Put32(p + 4, (TVm32)v); }
	static TVm32 Min(TVm32 a, TVm32 b) { return a < b ? a : b; }
	static void Zero(TVm8* p, TVm32 n) { __builtin_memset(p, 0, n); }
	static void Copy(TVm8* t, const TVm8* f, TVm32 n) { __builtin_memcpy(t, f, n); }
	bool Good(TVm64 aAt) const { return !(aAt & (iCluster - 1)) && aAt < 1ull << 56; }

	bool FileRead(TVm64 aAt, TVm8* aTo, TVm32 aLen)		// (behind the end of the file: zeroes)
		{
		const TVm32 n = aAt >= iFileSize ? 0 : iFileSize - aAt < aLen ? (TVm32)(iFileSize - aAt) : aLen;
		if (n < aLen) Zero(aTo + n, aLen - n);
		return !n || iFile->Read(aAt, aTo, n);
		}
	bool FileWrite(TVm64 aAt, const TVm8* aFrom, TVm32 aLen)
		{
		if (!iFile->Write(aAt, aFrom, aLen)) return false;
		if (aAt + aLen > iFileSize) iFileSize = aAt + aLen;
		return true;
		}

	// a table through a small cache; aNew: it is made, empty, and not read
	TTable* Slot(TTable* aCache, TVm64 aAt, bool aNew)
		{
		TTable* t = &aCache[0];
		for (int i = 0; i < iSlots; ++i)
			{
			if (aCache[i].iAt == aAt) { aCache[i].iUsed = ++iTick; return &aCache[i]; }
			if (aCache[i].iUsed < t->iUsed) t = &aCache[i];
			}
		if (t->iDirty && !Sync()) return 0;
		t->iAt = 0; t->iUsed = 0;
		if (aNew) Zero(t->iData, iCluster);
		else if (!FileRead(aAt, t->iData, iCluster)) return 0;
		t->iAt = aAt; t->iDirty = aNew; t->iUsed = ++iTick;
		return t;
		}

	// the table that names the cluster at a place of the disk; NULL also when there is none and aMake is not set (aNone tells)
	TTable* Table(TVm64 aPos, bool aMake, bool* aNone = 0)
		{
		TVm8* const p = iL1 + (aPos >> iBits) / iPerTable * 8;
		const TVm64 e = Get64(p), at = e & KOffset;
		if (at) return Good(at) && (!aMake || (e & KOwnBit)) ? Slot(iL2, at, false) : 0;
		if (aNone) *aNone = true;
		if (!aMake) return 0;
		const TVm64 fresh = New();
		TTable* t = fresh ? Slot(iL2, fresh, true) : 0;
		if (t) { Put64(p, fresh | KOwnBit); iL1Dirty = true; }
		return t;
		}

	bool Entry(TVm64 aPos, TVm64& aEntry)
		{
		bool none = false;
		aEntry = 0;
		const TTable* t = Table(aPos, false, &none);
		if (!t) return none;
		aEntry = Get64(t->iData + ((aPos >> iBits) & (iPerTable - 1)) * 8);
		return true;
		}

	// where an ordinary cluster is; 0: nowhere (zeroes, or compressed)
	TVm64 Plain(TVm64 aEntry) const
		{
		if ((aEntry & KPackedBit) || (aEntry & 1)) return 0;
		const TVm64 at = aEntry & KOffset;
		return Good(at) ? at : KBad;
		}

	bool Unpack(TVm64 aEntry)			// into iPlain
		{
		if (iPlainOf == aEntry) return true;
		const int x = 62 - (int)(iBits - 8);
		const TVm64 at = aEntry & ((1ull << x) - 1);
		const TVm32 len = (TVm32)(((aEntry & (KPackedBit - 1)) >> x) + 1) * 512 - ((TVm32)at & 511);
		iPlainOf = 0;
		if (!iInflate || at >= iFileSize || len > 2 * iCluster + 512 || !FileRead(at, iPacked, len) || !iInflate(iPacked, (int)len, iPlain, (int)iCluster)) return false;
		iPlainOf = aEntry;
		return true;
		}

	// marks of additions that are only right as long as nobody else writes (bitmaps of changes): the format asks to clear them
	bool Unmark()
		{
		static const TVm8 KNone[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
		if (iMarks && !FileWrite(88, KNone, 8)) return false;
		iMarks = false;
		return true;
		}

	TVm64 New()							// a cluster at the end of the file, counted; 0: none
		{
		for (;;)
			{
			const TVm64 at = iEnd, index = at >> iBits, block = index / (iCluster / 2);
			if (block >= iRefCount) return 0;
			const TVm64 where = Get64(iRefTable + block * 8);
			if (!Good(where)) return 0;
			TTable* t = Slot(iRef, where ? where : at, !where);
			if (!t) return 0;
			t->iData[(index % (iCluster / 2)) * 2] = 0;
			t->iData[(index % (iCluster / 2)) * 2 + 1] = 1;
			t->iDirty = true;
			iEnd += iCluster;
			if (where) return at;
			Put64(iRefTable + block * 8, at);		// this cluster became the block of counts itself
			iRefTableDirty = true;
			}
		}

	bool Tables(TTable* aCache)
		{
		for (int i = 0; i < iSlots; ++i)
			if (aCache[i].iDirty)
				{
				if (!FileWrite(aCache[i].iAt, aCache[i].iData, iCluster)) return false;
				aCache[i].iDirty = false;
				}
		return true;
		}
	bool Sync()
		{
		bool counts = iRefTableDirty, tables = iL1Dirty;
		for (int i = 0; i < iSlots; ++i) { counts |= iRef[i].iDirty; tables |= iL2[i].iDirty; }
		if (counts)
			{
			if (!Tables(iRef) || (iRefTableDirty && !FileWrite(iRefTableAt, iRefTable, iRefCount * 8))) return false;
			iRefTableDirty = false;
			}
		if (!tables) return true;
		if (!iFile->Flush() || !Tables(iL2)) return false;
		if (iL1Dirty && (!iFile->Flush() || !FileWrite(iL1At, iL1, iL1Count * 8))) return false;
		iL1Dirty = false;
		return true;
		}

	MVmDisk* iFile;
	TInflate iInflate;
	TVm64 iFileSize, iSize, iEnd, iL1At, iRefTableAt;
	TVm32 iBits, iCluster, iPerTable, iL1Count, iRefCount;
	bool iReadOnly;
	int iSlots;
	TVm8 *iL1, *iRefTable, *iBuf, *iPacked, *iPlain;
	TVm64 iPlainOf;
	TVm32 iTick;
	TTable iL2[KSlots], iRef[KSlots];
	bool iL1Dirty, iRefTableDirty, iMarks, iOk;
	};
#endif
