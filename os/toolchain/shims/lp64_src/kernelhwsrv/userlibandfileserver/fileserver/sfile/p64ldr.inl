// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// p64ldr.inl -- the loader's RAM path for 64-bit (LP64) images (pdk tools/emitter/p64image.py), included into the 2010
// sf_lepoc.cpp (its LP64 shim beside this file). The 2010 loader keeps import-site lists, exporter pointers and export
// entries in 32-bit words; a 64-bit image carries:
//   * relocation types 0x4000 (64-bit word + code delta) / 0x5000 (64-bit word + data delta) in the 4K-page blocks
//   * its own import section: [u32 block count] then per DLL [u32 name length][name, 4-aligned][u32 n]
//     [n x (u32 site, u32 ordinal)]; site = code offset, bit 31 = data offset; the 64-bit word there holds the addend
//   * 8-byte export-directory entries (relocated by the code relocations, ELF import format)
// These helpers implement those three; the hooks in sf_lepoc.cpp call them for an image whose header has KImageLP64.

#include <e32property.h>

const TUint32 KP64ImageFlag = 0x00008000u;	// KImageLP64 (p64image.py FLAG_LP64)
const TUint32 KSop64CodeSegAttr = 0x01000000u;	// SoP64: = kern_priv.h KCodeSegAttSop64 (a 32-bit ARM module)

// SoP64: how a 32-bit process runs (the developer menu's "32-bit apps"). The kernel publishes what the SoC offers and
// holds the chosen mode (the 64-bit kernel's SoP64 support; src/phedevmenu/phedevmenu.h has the same keys):
// caps bit 0 = native AArch32 at EL0, bit 1 = translation; mode 0 Auto (native when there is, else translation),
// 1 Native, 2 Translate. A mode the SoC cannot serve refuses the image (KErrNotSupported) with a line on the debug port,
// rather than letting a 32-bit process start on a CPU that cannot run it.
const TInt KSop64CapsKey = 0xE7015A64;
const TInt KSop64ModeKey = 0xE7015A65;
const TInt KSop64CapNative = 1, KSop64CapTranslate = 2;
const TInt KSop64ModeAuto = 0, KSop64ModeNative = 1, KSop64ModeTranslate = 2;

// SoP64: the smallest main-thread stack a 32-bit process gets (sf_lepoc.cpp E32Image::Construct)
const TInt KSop64MinStackSize = 0x10000;

static TInt Sop64CheckMode()
	{
	TInt caps = 0, mode = KSop64ModeAuto;
	if (RProperty::Get(KUidSystemCategory, KSop64CapsKey, caps) != KErrNone)
		caps = KSop64CapNative;		// a kernel without the property: the native path, as before it existed
	RProperty::Get(KUidSystemCategory, KSop64ModeKey, mode);
	const TInt need = mode == KSop64ModeNative ? KSop64CapNative : mode == KSop64ModeTranslate ? KSop64CapTranslate
		: KSop64CapNative | KSop64CapTranslate;
	if (caps & need)
		return KErrNone;
	RDebug::Printf("[sop64] 32-bit image refused: mode %d, this SoC offers %d (1 native AArch32, 2 translation)", mode, caps);
	return KErrNotSupported;
	}

static inline TBool P64Image(const E32Image& a)
	{
	return a.iHeader && (a.iHeader->iFlags & KP64ImageFlag);
	}

static inline const TUint32* P64Count(const TUint32* aBlock)	// -> the n word
	{
	return aBlock + 1 + ((aBlock[0] + 3) >> 2);
	}

static inline const TUint32* P64Next(const TUint32* aBlock)
	{
	const TUint32* c = P64Count(aBlock);
	return c + 1 + 2 * c[0];
	}

// 64-bit relocation in a 4K-page block: called from svRelocateSection (supervisor mode)
static inline void P64Relocate(TLinAddr aAddr, TUint aType, const E32Image& aImg)
	{
	TUint64* p = (TUint64*)aAddr;
	*p += (aType == 0x4000) ? (TUint64)aImg.iCodeDelta : (TUint64)aImg.iDataDelta;
	}

// The PLT stubs reach .got.plt PC-relatively (adrp), i.e. at the data section's LINK distance from the code, while
// the process's writable data runs elsewhere. As in the ROM (aboot BuildRomFiles puts a copy there), the RAM code
// segment gets a read-only copy of the fixed-up data image at that distance: the code size grows to cover it
// (Construct), and P64CopyDataImage fills it after the imports are fixed up (before the kernel seals the code).
static inline void P64WidenCode(E32Image& a)
	{
	if (!P64Image(a) || !a.iHeader->iDataSize)
		return;
	TUint32 w = a.iHeader->iDataBase - a.iHeader->iCodeBase + a.iHeader->iDataSize;
	w = (w + 7) & ~7u;
	if (w > (TUint32)a.iCodeSize)
		a.iCodeSize = w;
	}

static inline void P64CopyDataImage(E32Image& a)
	{
	// the window at the data's link distance: inside the (widened or emitter-padded) code, past the text. p64image.py
	// pads the code section over it whenever the image has data (its export directory follows), so an unwidened code
	// size does not mean "no copy": skipping it left every data-section import slot of such an image at its addend
	// (a SIS-installed DLL's PLT jumped to 0)
	const TUint32 at = a.iHeader->iDataBase - a.iHeader->iCodeBase;
	if (!a.iHeader->iDataSize || at < (TUint32)a.iHeader->iTextSize || at + a.iHeader->iDataSize > (TUint32)a.iCodeSize)
		return;
	a.MemCopy((TAny*)(a.iCodeLoadAddress + (a.iHeader->iDataBase - a.iHeader->iCodeBase)),
	          (const TAny*)a.iDataLoadAddress, a.iHeader->iDataSize);
	}

// ReadImportData for a P64Image: validate the import section, size the per-exporter list and the exporter table
TInt P64ReadImportData(E32Image& a)
	{
	if (!a.iHeader->iImportOffset)
		return KErrNone;
	TUint off = a.iHeader->iImportOffset - a.iConversionOffset;
	if (off > a.iRestOfFileSize || a.iRestOfFileSize - off < 4 || (off & 3))
		return KErrCorrupt;
	const TUint32* s = (const TUint32*)(a.iRestOfFileData + off);
	const TUint8* end = a.iRestOfFileData + a.iRestOfFileSize;
	if ((TInt)s[0] != a.iDepCount)
		return KErrCorrupt;
	const TUint32* b = s + 1;
	TUint32 biggest = 1;
	for (TInt i = 0; i < a.iDepCount; ++i)
		{
		if ((const TUint8*)(b + 1) > end || b[0] == 0 || b[0] > (TUint)KMaxKernelName)
			return KErrCorrupt;
		const TUint32* c = P64Count(b);
		if ((const TUint8*)(c + 1) > end || c[0] > 65535 || (const TUint8*)(c + 1 + 2 * c[0]) > end)
			return KErrCorrupt;
		if (c[0] > biggest)
			biggest = c[0];
		b = c + 1 + 2 * c[0];
		}
	a.iImportData = (TUint32*)s;
	a.iCurrentImportList = (TUint32*)User::Alloc(biggest * sizeof(TUint32));
	a.iP64Exp = (E32Image**)User::AllocZ(a.iDepCount * sizeof(E32Image*));
	if (!a.iCurrentImportList || !a.iP64Exp)
		return KErrNoMemory;
	return KErrNone;
	}

static inline TPtrC8 P64DllName(const E32Image& a, const E32ImportBlock* aBlock)
	{
	if (P64Image(a))
		return TPtrC8((const TText8*)((const TUint32*)aBlock + 1), ((const TUint32*)aBlock)[0]);
	return TPtrC8((const TText8*)((TLinAddr)a.iImportData + aBlock->iOffsetOfDllName));
	}

// GetCurrentImportList for a P64Image: the ordinals this block imports
TInt P64GetCurrentImportList(E32Image& a, const E32ImportBlock* aBlock)
	{
	const TUint32* c = P64Count((const TUint32*)aBlock);
	TUint32 n = c[0];
	for (TUint32 j = 0; j < n; ++j)
		a.iCurrentImportList[j] = c[2 + 2 * j];
	a.iCurrentImportCount = n;
	a.iCurrentImportListSorted = (TUint8)EFalse;
	a.iNextImportPos += n;
	return KErrNone;
	}

struct SP64FixupInfo
	{
	E32Image* iImp;
	E32Image* iExp;
	const TUint32* iPairs;
	TUint32 iCount;
	};

// supervisor mode: write each import site (the 64-bit addend there + the export's run address)
TInt svP64FixupImports(TAny* aPtr)
	{
	SP64FixupInfo& f = *(SP64FixupInfo*)aPtr;
	E32Image& x = *f.iExp;
	E32Image& m = *f.iImp;
	const TLinAddr* ed = (const TLinAddr*)x.iExportDirLoad;
	for (TUint32 i = 0; i < f.iCount; ++i)
		{
		TUint32 site = f.iPairs[2 * i], ord = f.iPairs[2 * i + 1];
		if (ord < 1 || ord > (TUint32)x.iExportDirCount || !ed[ord - 1])
			return KErrNotSupported;	// an absent ordinal (fail closed)
		TLinAddr v = ed[ord - 1] + x.iExportDirEntryDelta;
		TLinAddr a;
		if (site & 0x80000000u)
			{
			site &= 0x7fffffffu;
			if (site + 8 > (TUint32)m.iDataSize) return KErrCorrupt;
			a = m.iDataLoadAddress + site;
			}
		else
			{
			if (site + 8 > (TUint32)m.iCodeSize) return KErrCorrupt;
			a = m.iCodeLoadAddress + site;
			}
		*(TUint64*)a += v;
		}
	return KErrNone;
	}

// FixupDlls for one P64 importer
TInt P64FixupImports(E32Image& aImp)
	{
	const TUint32* b = (const TUint32*)aImp.iImportData + 1;
	for (TInt k = 0; k < aImp.iDepCount; ++k, b = P64Next(b))
		{
		E32Image* exp = aImp.iP64Exp[k];
		if (!exp)
			return KErrCorrupt;
		TInt r = exp->ReadExportDirLoad();
		if (r != KErrNone)
			return r;
		const TUint32* c = P64Count(b);
		SP64FixupInfo f = { &aImp, exp, c + 1, c[0] };
		r = ExecuteInSupervisorMode(&svP64FixupImports, &f);
		__IF_DEBUG(Printf("P64FixupImports: %S block %d: %d sites -> %d", &exp->iFileName, k, c[0], r));
		if (r != KErrNone)
			return r;
		}
	P64CopyDataImage(aImp);		// (no imports: ProcessImports / FixupDlls call it, f32_fixes.py)
	return KErrNone;
	}
