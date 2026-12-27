// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// fwcfg.h -- the configuration device of QEMU's machines (fw_cfg), which UEFI firmware built for them expects. A guest selects an item and
// reads its bytes, through the data register or by a transfer into its memory. There are no files in it yet.
// Free of operating system calls (the host test compiles this file). What a guest asks for is untrusted: every address goes through TGuestMem.
// Provenance: basis: "QEMU Firmware Configuration (fw_cfg) Device" (QEMU's documentation, docs/specs/fw_cfg.rst; interface, no code taken).
//   derived: new code (Phorepoc). not-read: QEMU's hw/nvram/fw_cfg.c.
#ifndef __PHEVMM_FWCFG_H__
#define __PHEVMM_FWCFG_H__
#include "vmdev.h"

class TFwCfg : public TVmDevice
	{
public:
	enum { ESignature = 0, EVersion = 1, ECpus = 5, EMaxCpus = 15, EFiles = 0x19 };
	TFwCfg() : iKey(ESignature), iAt(0), iCpus(1), iHigh(0) { iMem.iHost = 0; iMem.iBase = iMem.iSize = 0; }
	void Set(const TGuestMem& aMem, int aCpus) { iMem = aMem; iCpus = aCpus; }

	TVm64 Read(TVm32 aOff, int aSize)
		{
		TVm64 v = 0;
		if (aOff < 8) for (int i = 0; i < aSize && i < 8; ++i) v |= (TVm64)Next() << (8 * i);		// the bytes in their order
		else if (aOff >= 0x10 && aOff < 0x18)
			for (int i = 0; i < aSize && aOff - 0x10 + i < 8; ++i) v |= (TVm64)(TVm8)"QEMU CFG"[aOff - 0x10 + i] << (8 * i);
		return v;
		}
	void Write(TVm32 aOff, int aSize, TVm64 aVal)			// (big-endian registers)
		{
		if (aOff == 0x08 && aSize == 2) Select((TVm32)(aVal & 0xFF) << 8 | (TVm32)(aVal >> 8 & 0xFF));
		else if (aOff == 0x10 && aSize == 8) Transfer(Swap64(aVal));
		else if (aOff == 0x10 && aSize == 4) iHigh = Swap32((TVm32)aVal);
		else if (aOff == 0x14 && aSize == 4) { const TVm64 at = (TVm64)iHigh << 32 | Swap32((TVm32)aVal); iHigh = 0; Transfer(at); }
		}
private:
	enum { EDmaError = 1, EDmaRead = 2, EDmaSkip = 4, EDmaSelect = 8, EDmaWrite = 16 };
	static TVm32 Swap32(TVm32 v) { return __builtin_bswap32(v); }
	static TVm64 Swap64(TVm64 v) { return __builtin_bswap64(v); }
	void Select(TVm32 aKey) { iKey = aKey & 0xBFFF; iAt = 0; }		// (bit 14: for writing, which nothing here allows)
	TVm8 Next()								// behind the end of an item: zeroes
		{
		TVm32 v = 0, n = 0;
		switch (iKey)
			{
			case ESignature: v = 0x554D4551; n = 4; break;		// "QEMU"
			case EVersion: v = 3; n = 4; break;					// the registers, and transfers
			case ECpus: case EMaxCpus: v = (TVm32)iCpus; n = 2; break;
			case EFiles: n = 4; break;							// how many: none
			}
		return iAt < n ? (TVm8)(v >> (8 * iAt++)) : 0;
		}
	void Transfer(TVm64 aAt)				// aAt: control, length (32 bits each), address (64 bits), big-endian
		{
		TVm8* const p = iMem.At(aAt, 16);
		if (!p) return;						// (no place for an answer)
		TVm32 w[4];
		__builtin_memcpy(w, p, 16);
		const TVm32 control = Swap32(w[0]), len = Swap32(w[1]);
		const TVm64 to = (TVm64)Swap32(w[2]) << 32 | Swap32(w[3]);
		TVm32 result = 0;
		if (control & EDmaSelect) Select(control >> 16);
		if (control & EDmaRead)
			{
			TVm8* const t = iMem.At(to, len);
			if (t) for (TVm32 i = 0; i < len; ++i) t[i] = Next();
			else result = EDmaError;
			}
		else if (control & EDmaWrite) result = EDmaError;
		else if (control & EDmaSkip) for (TVm32 i = 0; i < len && i < 16; ++i) Next();		// (no item is longer)
		result = Swap32(result);
		__atomic_thread_fence(__ATOMIC_RELEASE);
		__builtin_memcpy(p, &result, 4);
		}

	TGuestMem iMem;
	TVm32 iKey, iAt;
	int iCpus;
	TVm32 iHigh;
	};
#endif
