// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// screen.h -- a guest's screen, keyboard and pointer: the virtio graphics device (2D, one screen) and the virtio input device. Free of
// operating system calls (vmdev.h); the monitor holds one lock around every call. Everything a guest gives is untrusted: sizes, rectangles
// and offsets are checked against the resource, and each piece of its memory goes through TGuestMem when it is used.
// Provenance: basis: the OASIS specification "Virtual I/O Device (VIRTIO) Version 1.2": 5.7 (GPU), 5.8 (input).
//   derived: new code (Phorepoc). not-read: QEMU's virtio-gpu, virglrenderer, Linux' virtio-gpu driver.
#ifndef __PHEVMM_SCREEN_H__
#define __PHEVMM_SCREEN_H__
#include "virtio.h"

// where the picture goes. Pixels are 32 bits, blue in the lowest byte
class MVmScreen
	{
public:
	virtual void Mode(int aWidth, int aHeight) = 0;		// 0, 0: the guest shows nothing
	virtual void Show(const TVm8* aPixels, int aStride, int aX, int aY, int aWidth, int aHeight) = 0;	// aPixels: the rectangle's first one
	virtual void Pointer(const TVm8* aPixels, int aHotX, int aHotY) = 0;		// 64 x 64 with alpha; NULL: none
	virtual void PointerAt(int aX, int aY) = 0;
	};

class TVirtioGpu : public TVirtioMmio
	{
public:
	enum { KSide = 8192, KResources = 64, KPieces = 65536, KPointer = 64 };
	TVirtioGpu() : TVirtioMmio(16, 2), iOut(0), iWidth(0), iHeight(0), iEvents(0), iTotal(0), iLimit(0), iOn(-1), iX(0), iY(0), iW(0), iH(0)
		{ for (int i = 0; i < KResources; ++i) { iRes[i].iId = 0; iRes[i].iPixels = 0; iRes[i].iPieces = 0; } }
	~TVirtioGpu() { FreeAll(); }
	// the size the guest is told, and how much memory its pictures may take here
	void SetScreen(MVmScreen* aOut, int aWidth, int aHeight, TVm32 aLimit) { iOut = aOut; iWidth = aWidth; iHeight = aHeight; iLimit = aLimit; }
	void Resize(int aWidth, int aHeight)		// the guest asks for the new size when it wants to follow
		{
		if (aWidth == iWidth && aHeight == iHeight) return;
		iWidth = aWidth; iHeight = aHeight;
		iEvents |= 1;
		if (iStatus & 4) { iIsr |= 2; Update(); }
		}
	void Again()								// the whole picture once more, for a window that has just opened
		{
		if (iOn < 0 || !iOut) return;
		iOut->Mode((int)iW, (int)iH);
		Out(iX, iY, iW, iH);
		}
protected:
	TVm64 Features() { return 0; }
	TVm64 Config(TVm32 aOff, int)
		{
		return aOff == 0 ? iEvents : aOff == 8 ? 1 : 0;		// events, (clear), screens, sets of 3D abilities
		}
	void SetConfig(TVm32 aOff, int, TVm32 aVal) { if (aOff == 4) iEvents &= ~aVal; }
	void Restart() { FreeAll(); }
	void Notify(int aQueue)
		{
		int n, head;
		bool any = false;
		while ((head = iQ[aQueue].Pop(iMem, iSegs, n)) >= 0)
			{
			iSegCount = n;
			iQ[aQueue].Push(head, Command(aQueue));
			any = true;
			}
		if (any) Used(iQ[aQueue]);
		if (head == -2) Broken();
		}
private:
	enum
		{
		EDisplayInfo = 0x100, ECreate2d, EUnref, ESetScanout, EFlush, ETransfer, EAttach, EDetach,
		EUpdateCursor = 0x300, EMoveCursor,
		EOk = 0x1100, EOkDisplayInfo, EErrUnspec = 0x1200, EErrMemory, EErrScanout, EErrResource, EErrContext, EErrParameter
		};
	struct TPiece { TVm64 iAddr; TVm32 iLen, iSpare; };
	struct TResource { TVm32 iId, iFormat, iW, iH; TVm8* iPixels; TPiece* iPieces; TVm32 iCount; };

	// the request's bytes from aAt on, over the pieces the driver made of it
	bool Take(TVm32 aAt, void* aTo, TVm32 aLen)
		{
		TVm8* t = (TVm8*)aTo;
		for (int i = 0; i < iSegCount && aLen; ++i)
			{
			const TVmSeg& s = iSegs[i];
			if (s.iWrite) break;
			if (aAt >= s.iLen) { aAt -= s.iLen; continue; }
			const TVm32 n = s.iLen - aAt < aLen ? s.iLen - aAt : aLen;
			__builtin_memcpy(t, s.iPtr + aAt, n);
			t += n; aLen -= n; aAt = 0;
			}
		return !aLen;
		}
	TVm32 Give(const TVm8* aFrom, TVm32 aLen)		// the answer; how much of it had room
		{
		TVm32 done = 0;
		for (int i = 0; i < iSegCount && done < aLen; ++i)
			{
			const TVmSeg& s = iSegs[i];
			if (!s.iWrite) continue;
			const TVm32 n = s.iLen < aLen - done ? s.iLen : aLen - done;
			__builtin_memcpy(s.iPtr, aFrom + done, n);
			done += n;
			}
		return done;
		}

	TVm32 Command(int aQueue)
		{
		TVm32 w[16], answer[6 + 16 * 6];		// (a header of 24 bytes, then the screens)
		TVm32 len = 24;
		for (unsigned i = 0; i < sizeof(answer) / 4; ++i) answer[i] = 0;
		if (!Take(0, w, 24)) return 0;
		TVm32 r = EErrUnspec;
		const TVm32 c = w[0];
		if (aQueue == 0 && c == EDisplayInfo)
			{
			answer[6 + 2] = (TVm32)iWidth; answer[6 + 3] = (TVm32)iHeight; answer[6 + 4] = 1;
			r = EOkDisplayInfo; len = sizeof(answer);
			}
		else if (aQueue == 0 && c > EDisplayInfo && c <= EDetach)
			{
			static const TVm8 KLen[] = { 40, 32, 48, 48, 56, 32, 32 };		// ECreate2d ...
			r = Take(24, w + 6, KLen[c - ECreate2d] - 24u) ? Do(c, w + 6) : (TVm32)EErrParameter;
			}
		else if (aQueue == 1 && (c == EUpdateCursor || c == EMoveCursor))
			r = Take(24, w + 6, 32) ? Cursor(c, w + 6) : (TVm32)EErrParameter;
		answer[0] = r;
		if (w[1] & 1) { answer[1] = 1; answer[2] = w[2]; answer[3] = w[3]; }		// a fence: everything is done already
		return Give((const TVm8*)answer, len);
		}

	TVm32 Do(TVm32 aCommand, const TVm32* a)
		{
		if (aCommand == ECreate2d) return Create(a[0], a[1], a[2], a[3]);
		if (aCommand == ESetScanout) return Scanout(a);
		const TVm32 id = aCommand == EFlush ? a[4] : aCommand == ETransfer ? a[6] : a[0];
		TResource* q = Find(id);
		if (!q) return EErrResource;
		switch (aCommand)
			{
			case EUnref: Free(*q); return EOk;
			case EAttach: return Attach(*q, a[1]);
			case EDetach: delete[] q->iPieces; q->iPieces = 0; q->iCount = 0; return EOk;
			case ETransfer: return Inside(*q, a) ? Transfer(*q, a, (TVm64)a[5] << 32 | a[4]) : (TVm32)EErrParameter;
			default:			// EFlush
				if (!Inside(*q, a)) return EErrParameter;
				if (iOn >= 0 && q == &iRes[iOn]) Out(a[0], a[1], a[2], a[3]);
				return EOk;
			}
		}

	static bool Inside(const TResource& aQ, const TVm32* a)
		{ return a[0] <= aQ.iW && a[1] <= aQ.iH && a[2] <= aQ.iW - a[0] && a[3] <= aQ.iH - a[1]; }
	TResource* Find(TVm32 aId)
		{
		if (aId) for (int i = 0; i < KResources; ++i) if (iRes[i].iId == aId) return &iRes[i];
		return 0;
		}
	void Free(TResource& aQ)
		{
		if (iOn >= 0 && &aQ == &iRes[iOn]) { iOn = -1; if (iOut) iOut->Mode(0, 0); }
		if (aQ.iPixels) iTotal -= aQ.iW * aQ.iH * 4;
		delete[] aQ.iPixels; delete[] aQ.iPieces;
		aQ.iPixels = 0; aQ.iPieces = 0; aQ.iId = 0; aQ.iCount = 0;
		}
	void FreeAll() { for (int i = 0; i < KResources; ++i) if (iRes[i].iId) Free(iRes[i]); }

	TVm32 Create(TVm32 aId, TVm32 aFormat, TVm32 aW, TVm32 aH)
		{
		if (!aId || Find(aId)) return EErrResource;
		if (!aW || !aH || aW > (TVm32)KSide || aH > (TVm32)KSide || Order(aFormat) < 0) return EErrParameter;
		const TVm32 size = aW * aH * 4;
		TResource* q = 0;
		for (int i = 0; i < KResources && !q; ++i) if (!iRes[i].iId) q = &iRes[i];
		if (!q || size > iLimit - iTotal) return EErrMemory;
		q->iPixels = new TVm8[size];
		if (!q->iPixels) return EErrMemory;
		__builtin_memset(q->iPixels, 0, size);
		q->iId = aId; q->iFormat = aFormat; q->iW = aW; q->iH = aH; q->iPieces = 0; q->iCount = 0;
		iTotal += size;
		return EOk;
		}
	TVm32 Attach(TResource& aQ, TVm32 aCount)
		{
		if (aQ.iPieces || !aCount || aCount > (TVm32)KPieces) return EErrParameter;
		TPiece* p = new TPiece[aCount];
		if (!p) return EErrMemory;
		if (!Take(32, p, aCount * (TVm32)sizeof(TPiece))) { delete[] p; return EErrParameter; }
		aQ.iPieces = p; aQ.iCount = aCount;
		return EOk;
		}
	TVm32 Scanout(const TVm32* a)				// rectangle, screen, resource
		{
		if (a[4] != 0) return EErrScanout;
		if (!a[5])
			{
			if (iOn >= 0 && iOut) iOut->Mode(0, 0);
			iOn = -1;
			return EOk;
			}
		TResource* q = Find(a[5]);
		if (!q) return EErrResource;
		if (!a[2] || !a[3] || !Inside(*q, a)) return EErrParameter;
		const bool same = iOn >= 0 && iW == a[2] && iH == a[3];
		iOn = (int)(q - iRes); iX = a[0]; iY = a[1]; iW = a[2]; iH = a[3];
		if (!same && iOut) iOut->Mode((int)iW, (int)iH);
		return EOk;
		}

	// where a format keeps blue, green, red (2 bits each); -1: not one of the specification's
	static int Order(TVm32 aFormat)
		{
		switch (aFormat)
			{
			case 1: case 2: return 0 | 1 << 2 | 2 << 4;			// B8G8R8A8, B8G8R8X8
			case 3: case 4: return 3 | 2 << 2 | 1 << 4;			// A8R8G8B8, X8R8G8B8
			case 67: case 134: return 2 | 1 << 2 | 0 << 4;		// R8G8B8A8, R8G8B8X8
			case 68: case 121: return 1 | 2 << 2 | 3 << 4;		// X8B8G8R8, A8B8G8R8
			default: return -1;
			}
		}
	TVm32 Transfer(TResource& aQ, const TVm32* a, TVm64 aOffset)
		{
		if (!aQ.iPieces) return EErrUnspec;
		const TVm32 stride = aQ.iW * 4;
		TVm32 piece = 0;
		TVm64 start = 0;						// where that piece begins in the resource's memory
		for (TVm32 y = 0; y < a[3]; ++y)
			{
			TVm64 at = aOffset + (TVm64)y * stride;
			if (at < aOffset) return EErrParameter;
			TVm8* const row = aQ.iPixels + (a[1] + y) * stride + a[0] * 4;
			for (TVm32 left = a[2] * 4, done = 0; left; )
				{
				while (piece < aQ.iCount && at - start >= aQ.iPieces[piece].iLen) start += aQ.iPieces[piece++].iLen;
				if (piece == aQ.iCount) return EErrParameter;
				const TPiece& p = aQ.iPieces[piece];
				const TVm64 in = at - start;
				const TVm32 n = p.iLen - in < left ? (TVm32)(p.iLen - in) : left;
				const TVm8* f = iMem.At(p.iAddr + in, n);
				if (!f || p.iAddr + in < p.iAddr) return EErrParameter;
				__builtin_memcpy(row + done, f, n);
				at += n; done += n; left -= n;
				}
			const int o = Order(aQ.iFormat);
			if (o != (0 | 1 << 2 | 2 << 4))
				for (TVm32 x = 0; x < a[2]; ++x)
					{
					TVm8* const p = row + x * 4;
					const TVm8 c[4] = { p[0], p[1], p[2], p[3] };
					const int b = o & 3, g = o >> 2 & 3, r = o >> 4;
					p[0] = c[b]; p[1] = c[g]; p[2] = c[r]; p[3] = c[6 - b - g - r];
					}
			}
		return EOk;
		}
	void Out(TVm32 aX, TVm32 aY, TVm32 aW, TVm32 aH)		// a part of the shown resource: what of it is on the screen
		{
		const TVm32 x0 = aX > iX ? aX : iX, y0 = aY > iY ? aY : iY;
		const TVm32 x1 = aX + aW < iX + iW ? aX + aW : iX + iW, y1 = aY + aH < iY + iH ? aY + aH : iY + iH;
		if (!iOut || x0 >= x1 || y0 >= y1) return;
		const TResource& q = iRes[iOn];
		iOut->Show(q.iPixels + (y0 * q.iW + x0) * 4, (int)q.iW * 4, (int)(x0 - iX), (int)(y0 - iY), (int)(x1 - x0), (int)(y1 - y0));
		}
	TVm32 Cursor(TVm32 aCommand, const TVm32* a)			// screen, x, y, spare, resource, hot x, hot y
		{
		if (a[0] != 0) return EErrScanout;
		if (aCommand == EUpdateCursor)
			{
			const TResource* q = Find(a[4]);
			if (a[4] && (!q || q->iW != (TVm32)KPointer || q->iH != (TVm32)KPointer)) return EErrResource;
			if (iOut) iOut->Pointer(q ? q->iPixels : 0, (int)(a[5] & 63), (int)(a[6] & 63));
			}
		if (iOut) iOut->PointerAt((int)(a[1] & 0xFFFF), (int)(a[2] & 0xFFFF));
		return EOk;
		}

	MVmScreen* iOut;
	int iWidth, iHeight;
	TVm32 iEvents, iTotal, iLimit;
	int iOn;									// the resource on the screen, -1 = none; the part of it
	TVm32 iX, iY, iW, iH;
	int iSegCount;
	TResource iRes[KResources];
	};

// ---- a keyboard, or a pointer that says where on the screen it is

class TVirtioInput : public TVirtioMmio
	{
public:
	enum TKind { EKeyboard, EPointer };
	enum { KSync = 0, KKey = 1, KAxis = 3, KLeft = 0x110, KRight = 0x111, KMiddle = 0x112, KRange = 32767 };		// (evdev's numbers)
	explicit TVirtioInput(TKind aKind) : TVirtioMmio(18, 2), iKind(aKind), iSelect(0), iSubSel(0), iHead(0), iTail(0) {}
	bool Key(int aCode, bool aDown)					// a key by its evdev number, or a button of the pointer
		{
		const TEv e[2] = { { KKey, (TVm16)aCode, aDown }, { KSync, 0, 0 } };
		return aCode > 0 && aCode < 0x120 && Add(e, 2);
		}
	bool MoveTo(int aX, int aY)						// 0 .. KRange
		{
		const TEv e[3] = { { KAxis, 0, (TVm32)aX }, { KAxis, 1, (TVm32)aY }, { KSync, 0, 0 } };
		return Add(e, 3);
		}
protected:
	TVm64 Features() { return 0; }
	void Restart() { iHead = iTail = 0; }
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
		if (aQueue == 0) { Send(); return; }
		int n, head;							// the lights of the keyboard: there are none here
		bool any = false;
		while ((head = iQ[1].Pop(iMem, iSegs, n)) >= 0) { iQ[1].Push(head, 0); any = true; }
		if (any) Used(iQ[1]);
		if (head == -2) Broken();
		}
private:
	enum { KRing = 256 };
	struct TEv { TVm16 iType, iCode; TVm32 iValue; };
	// events wait here until the guest offers room; a group goes in whole or not at all
	bool Add(const TEv* aE, int aCount)
		{
		if (!(iStatus & 4) || (iStatus & KNeedsReset) || KRing - 1 - ((iHead - iTail + KRing) % KRing) < aCount) return false;
		for (int i = 0; i < aCount; ++i) { iRing[iHead] = aE[i]; iHead = (iHead + 1) % KRing; }
		Send();
		return true;
		}
	void Send()
		{
		int n, head = 0;
		bool any = false;
		while (iTail != iHead && (head = iQ[0].Pop(iMem, iSegs, n)) >= 0)
			{
			const bool fits = iSegs[0].iWrite && iSegs[0].iLen >= sizeof(TEv);
			if (fits) { __builtin_memcpy(iSegs[0].iPtr, &iRing[iTail], sizeof(TEv)); iTail = (iTail + 1) % KRing; }
			iQ[0].Push(head, fits ? (TVm32)sizeof(TEv) : 0);
			any = true;
			if (!fits) { head = -2; break; }
			}
		if (any) Used(iQ[0]);
		if (head == -2) Broken();
		}
	// select, subsel, size, 5 reserved bytes, then what was asked for
	TVm8 Byte(TVm32 aAt) const
		{
		static const char KNames[2][20] = { "Phorepoc keyboard", "Phorepoc pointer" };
		const bool keys = iKind == EKeyboard;
		TVm8 size = 0, v = 0;
		const TVm32 at = aAt - 8;
		if (iSelect == 1 && !iSubSel) { size = keys ? 17 : 16; if (at < size) v = (TVm8)KNames[!keys][at]; }
		else if (iSelect == 3 && !iSubSel)			// bus (virtual), vendor, product, version
			{
			static const TVm8 KIds[8] = { 6, 0, 'P', 'h', 1, 0, 1, 0 };
			size = 8; if (at < 8) v = at == 4 && !keys ? 2 : KIds[at];
			}
		else if (iSelect == 0x11 && iSubSel == KKey)
			{
			if (keys) { size = 31; v = at == 0 ? 0xFE : 0xFF; }				// 1 .. 247
			else { size = KLeft / 8 + 1; v = at == KLeft / 8 ? 7 : 0; }
			}
		else if (iSelect == 0x11 && iSubSel == 0x14 && keys) { size = 1; v = 3; }		// the guest repeats held keys
		else if (iSelect == 0x11 && iSubSel == KAxis && !keys) { size = 1; v = 3; }		// x and y
		else if (iSelect == 0x12 && iSubSel < 2 && !keys)			// lowest, highest, noise, dead zone, resolution
			{
			size = 20; v = at == 4 ? KRange & 255 : at == 5 ? KRange >> 8 : 0;
			}
		if (aAt == 0) return iSelect;
		if (aAt == 1) return iSubSel;
		if (aAt == 2) return size;
		return aAt >= 8 && at < size ? v : 0;
		}

	TKind iKind;
	TVm8 iSelect, iSubSel;
	TEv iRing[KRing];
	int iHead, iTail;
	};
#endif
