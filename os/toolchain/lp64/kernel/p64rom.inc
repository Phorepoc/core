// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// p64rom.inc -- the LP64 ROM builder, shared by the 64-bit kernels (arm64 board/aboot.cpp, the amd64 xboot.cpp):
// the ROM header records, the P64Image placement and relocation, the ROM file system from the PORF list
// (rom/romfiles.py). Included by a file that provides: RomArea + RomVa(), KUserRomSize, KHelloCodeOffset and the
// other code offsets, _binary_romfiles_bin_start (the PORF list), kputs/kputdec/kputhex/Trace/Die, the P64Image
// loader (p64loader.h) and the kernel headers; optionally BOARD_ROM_LIST_MAX (list only the first images).
// Provenance: cut out of aboot.cpp unchanged (our own; the ROM formats from e32rom.h, EPL-1.0).

static void SetName(TRomEntry& e, const char* n)
	{ TInt i = 0; for (; n[i]; ++i) e.iName[i<<1] = (TUint8)n[i]; e.iNameLength = (TUint8)i; }

// (round 12) a ROM DLL's data block: whole pages rounded up to a power of two, placed at a multiple of that size.
// Each process maps it with EMappingCreateCommonVirtual through the flexible model's buddy virtual allocator
// (mvalloc.cpp RVirtualAllocator::AdjustRegion), which widens a request to the aligned power-of-two block around
// it: a 2-page block at an odd page also claimed its neighbour's page (KErrAlreadyExists on the next DLL's data,
// esocksvr + esockmessagesimpl, Open C round 12)
static u32 DllDataPow2(u32 aBytes)
	{
	u32 n = (aBytes + KPageMask) & ~(u32)KPageMask, p = KPageSize;
	while (p < n) p <<= 1;
	return p;
	}
static u32 DllDataPlace(u32 aOffset, u32 aBytes)
	{
	const u32 p = DllDataPow2(aBytes);
	return (aOffset + p - 1) & ~(p - 1);
	}

// ---- L9: the ROM file system, rombuild's job for a list of files (rom/romfiles.py packs them: path, kind, data).
// Images (P64Image DLLs and EXEs) are relocated XIP into the ROM in list order (dependencies first), their imports
// resolved against the DLLs already placed (by name), and each gets a TRomImageHeader with its iDllRefTable. A DLL
// with static data gets its run address in the ROM DLL data area just below KUserLocalDataEnd (iTotalUserDataSize,
// DAddressSpace::Init reserves it; MapCodeSeg commits it per process); euser.dll keeps its (read-only after
// relocation) data in the ROM as at L8. Then the directory tree: TRomDir records, entries 8-aligned under LP64 (the
// TLinAddr iAddressLin; f32 G7), each followed by its TRomDirSortInfo (subdirectories then files, case-insensitive).
struct SRomFile { char iPath[96]; TUint32 iKind, iFlags, iOffset, iSize; };	// romfiles.py; kind 0 file, 1 exe, 2 dll
// (round 43) kind 3: a device driver LINKED INTO the kernel, as the x86 port's built-in devices (tools/rombuild.py
// add_builtin_device + xboot.cpp): a real TRomImageHeader -- uid1 DLL, uid2 LDD, KRomImageFlagDevice, one export -- so
// F32's loader finds Sys\Bin\<x>.ldd in the Z: tree and ExecHandler::DeviceLoad calls export 1 (the factory), as for a
// device in a phone ROM. The file's data = the device id; the export slot = the linked factory.
DLogicalDevice* CreateLogicalDevice_surfmgr() __attribute__((weak));	// id 9: surfacemanagerdriver.ldd (x86 device 9)
extern "C" TAny* X64CreateLdd_soundsc() __attribute__((weak));		// id 3: esoundsc.ldd (x86 device 3; the x64 LP64 kernel, SOUND_M64)
extern "C" TAny* X64CreatePdd_sound() __attribute__((weak));		// id 4: soundsc.pdd (AC'97 / HD Audio, x86 device 4)
extern "C" TInt Arm64DeviceEntry(TInt) { return KErrNone; }			// the module entry of a built-in device (no-op)
const TUint32 KRomFileSecondary = 1;
// (X64L.21) the image tables are sized by the ROM's own entry count, from the ROM area (RomAlloc): their bound is that
// area (KUserRomSize), not a fixed cap (512 stopped the phone boot set: 591 images)
static u32 RomCursor;
static TUint8* RomAlloc(u32 aSize, u32 aAlign)
	{
	RomCursor = (RomCursor + aAlign - 1) & ~(aAlign - 1);
	TUint8* p = RomArea + RomCursor;
	RomCursor += aSize;
	if (RomCursor > KUserRomSize) Die("ROM full");
	return p;
	}
const TInt KMaxRomRefs = 96;	// the DLLs one image imports from (round 19: 24 -> 96, the ui set: eikcoctl imports 48)
struct SRomImage
	{
	const char* iLeaf; TUint8* iCode; SP64Info iInfo; TRomImageHeader* iHdr;
	const TUint8* iImg; u32 iImgSize; TUint8* iDataInit; const char* iPath;	// for the import pass
	TRomImageHeader* iRefs[KMaxRomRefs]; TInt iRefCount;
	};
static SRomImage* RomImages; static TInt RomImageMax;
// (P64-14) each ROM image's code range + leaf name in aboot's own .data (still mapped after the hand-off, unlike the
// bootstrap ROM view): the exit dump names the DLL + offset of a panicking thread's PC without the code-seg mutex
struct SRomWhere { u32 iBase, iSize; char iLeaf[24]; };
// (2026-11-27) 1024 -> 4096: the parity phone set has 1759 images (names past the table were silently not printed);
// a full table still only costs the [where] naming, and says so once
static SRomWhere RomWhere[4096]; static TInt RomWhereCount;
extern "C" void A64RomWhere(const char* aWhat, TUint64 aAddr)
	{
	for (TInt i = 0; i < RomWhereCount; ++i)
		if ((u32)aAddr - RomWhere[i].iBase < RomWhere[i].iSize && (aAddr >> 32) == (KRomLinearBase >> 32))
			{ kputs("  [where] "); kputs(aWhat); kputs(" = "); kputs(RomWhere[i].iLeaf); kputs("+"); kputhex((u32)aAddr - RomWhere[i].iBase); kputs("\n"); return; }
	}
static TInt RomImageCount;
static TRomImageHeader** RomRefs;
static TInt RomRefCount;
static TBool NameEq(const char* a, const char* b)
	{ for (;; ++a, ++b) { char x = *a, y = *b; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32;
	  if (x != y) return EFalse; if (!x) return ETrue; } }
static const char* Leaf(const char* aPath)
	{ const char* l = aPath; for (const char* c = aPath; *c; ++c) if (*c == 0x5c) l = c + 1; return l; }
static p64_u64 RomResolve(const char* aDll, p64_u32 aOrd, void*)
	{
	for (TInt i = 0; i < RomImageCount; ++i)
		if (NameEq(aDll, RomImages[i].iLeaf))
			{
			TInt k = 0;
			while (k < RomRefCount && RomRefs[k] != RomImages[i].iHdr) ++k;
			if (k == RomRefCount && RomRefCount < RomImageMax) RomRefs[RomRefCount++] = RomImages[i].iHdr;
			return P64Export(RomImages[i].iCode, RomImages[i].iInfo, aOrd);
			}
	kputs("  [aboot] unresolved import from "); kputs(aDll); kputs("\n");
	return 0;
	}
struct SRomNode { const char* iName; TInt iNameLen; TInt iParent; TBool iDir; TLinAddr iAddr; TInt iSize; TUint8 iAtt; };
// (2026-11-27) the node tables are sized by the ROM's own paths (one root + one node per path component: the exact upper
// bound), from the ROM area as the image tables (X64L.21) -- 256 dirs + 4096 files stopped the parity phone set
// ("ROM directory tree too big", phone boot 3260); used while the bootstrap builds the tree only
static SRomNode* RomNodes; static TInt* RomKids; static u32* RomOffs; static TInt* RomOrder;
static TInt RomNodeCount, RomNodeMax;
static TInt RomChild(TInt aParent, const char* aName, TInt aLen, TBool aDir)
	{
	for (TInt i = 1; i < RomNodeCount; ++i)
		if (RomNodes[i].iParent == aParent && RomNodes[i].iNameLen == aLen && RomNodes[i].iDir == aDir)
			{	// (X64L.19) case-folded as rombuild and F32 (Private\200113DD\content + private\200113dd\x were two dirs:
				// the lookup found the one without content -> MCS read no menu data, matrixmenu's root folder was empty)
			TInt k = 0;
			for (; k < aLen; ++k)
				{
				char x = RomNodes[i].iName[k], y = aName[k];
				if (x >= 'A' && x <= 'Z') x += 32;
				if (y >= 'A' && y <= 'Z') y += 32;
				if (x != y) break;
				}
			if (k == aLen) return i;
			}
	if (RomNodeCount >= RomNodeMax) Die("ROM directory tree too big");	// cannot happen: RomNodeMax is the bound
	SRomNode& n = RomNodes[RomNodeCount];
	n.iName = aName; n.iNameLen = aLen; n.iParent = aParent; n.iDir = aDir; n.iAddr = 0; n.iSize = 0; n.iAtt = aDir ? 0x10 : 0;
	return RomNodeCount++;
	}
static TInt CmpFold(const SRomNode& a, const SRomNode& b)
	{
	for (TInt i = 0; ; ++i)
		{
		if (i == a.iNameLen || i == b.iNameLen) return a.iNameLen - b.iNameLen;
		char x = a.iName[i], y = b.iName[i]; if (x >= 'A' && x <= 'Z') x += 32; if (y >= 'A' && y <= 'Z') y += 32;
		if (x != y) return (TUint8)x - (TUint8)y;
		}
	}
static u32 RomEntrySize(TInt aNameLen) { return (u32)(KRomEntrySize + 2 * aNameLen + 7) & ~7u; }
// emit the directory aDir (its subdirectories first, post-order, so their addresses are known); returns its VA
static TLinAddr RomEmitDir(TInt aDir)
	{
	// (round 48) the subdirectories first, THEN this directory's lists in static scratch: nothing below recurses, so
	// one set of tables serves every level (they were three 4-KB arrays per level on the boot stack; the x86 ROM's
	// 194 icon files outgrew the old 1024-node table)
	for (TInt i = 1; i < RomNodeCount; ++i)
		if (RomNodes[i].iParent == aDir && RomNodes[i].iDir) RomEmitDir(i);
	TInt* const kids = RomKids; TInt nk = 0, nsub = 0;
	for (TInt i = 1; i < RomNodeCount; ++i)
		if (RomNodes[i].iParent == aDir) kids[nk++] = i;
	u32 size = 0;
	for (TInt i = 0; i < nk; ++i) size += RomEntrySize(RomNodes[kids[i]].iNameLen);
	TUint8* p = RomAlloc((u32)_FOFF(TRomDir, iEntry) + size + 4 + 2 * nk + 8, 8);
	TRomDir& d = *(TRomDir*)p;
	d.iSize = (TInt)size;
	TUint8* e = (TUint8*)&d.iEntry;
	u32* const off = RomOffs;
	for (TInt i = 0; i < nk; ++i)
		{
		const SRomNode& n = RomNodes[kids[i]];
		TRomEntry& re = *(TRomEntry*)e;
		re.iSize = n.iSize; re.iAddressLin = n.iAddr; re.iAtt = n.iAtt; re.iNameLength = (TUint8)n.iNameLen;
		for (TInt k = 0; k < n.iNameLen; ++k) { re.iName[2 * k] = (TUint8)n.iName[k]; re.iName[2 * k + 1] = 0; }
		off[i] = (u32)(e - (TUint8*)&d.iEntry);
		e += RomEntrySize(n.iNameLen);
		if (n.iDir) ++nsub;
		}
	// the sort info: [subdirectories sorted][files sorted], scaled offsets (/4) from &iEntry
	if (size > 0x3FFFCu || nk > 0xFFFF) Die("ROM directory too big for its 16-bit sort table");	// (the TRomDir format bound)
	TUint16* s = (TUint16*)((TUint8*)&d.iEntry + ((size + 3) & ~3u));
	s[0] = (TUint16)nsub; s[1] = (TUint16)(nk - nsub);
	TUint16* t = s + 2;
	for (TInt pass = 0; pass < 2; ++pass)
		{
		TInt* const o = RomOrder; TInt no = 0;
		for (TInt i = 0; i < nk; ++i)
			if ((TBool)RomNodes[kids[i]].iDir == (pass == 0)) o[no++] = i;
		for (TInt a = 1; a < no; ++a)		// insertion sort
			for (TInt b = a; b > 0 && CmpFold(RomNodes[kids[o[b - 1]]], RomNodes[kids[o[b]]]) > 0; --b)
				{ TInt x = o[b]; o[b] = o[b - 1]; o[b - 1] = x; }
		for (TInt i = 0; i < no; ++i) *t++ = (TUint16)(off[o[i]] >> 2);
		}
	const TLinAddr va = RomVa(p);
	if (aDir) { RomNodes[aDir].iAddr = va; RomNodes[aDir].iSize = (TInt)size; }
	return va;
	}
// returns the secondary's TRomEntry (VA), fills the root directory list
static TLinAddr BuildRomFiles(TRomHeader& rh, TRomRootDirectoryList& aRoot)
	{
	const TUint8* base = _binary_romfiles_bin_start;
	if (*(const TUint32*)base != 0x46524f50u) Die("romfiles: bad magic");	// "PORF"
	const TInt count = (TInt)((const TUint32*)base)[1];
	const SRomFile* files = (const SRomFile*)(base + 8);
	RomCursor = KHelloCodeOffset;
	RomImageMax = count;
	RomImages = (SRomImage*)RomAlloc(count * sizeof(SRomImage), 16);
	RomRefs = (TRomImageHeader**)RomAlloc(count * sizeof(TRomImageHeader*), 16);
	for (u32 i = 0; i < count * sizeof(SRomImage); ++i) ((TUint8*)RomImages)[i] = 0;
	RomNodeMax = 1;
	for (TInt f = 0; f < count; ++f)
		{ ++RomNodeMax; for (const char* c = files[f].iPath; *c; ++c) if (*c == 0x5c) ++RomNodeMax; }
	RomNodes = (SRomNode*)RomAlloc(RomNodeMax * sizeof(SRomNode), 16);
	RomKids = (TInt*)RomAlloc(RomNodeMax * sizeof(TInt), 8); RomOffs = (u32*)RomAlloc(RomNodeMax * sizeof(u32), 8);
	RomOrder = (TInt*)RomAlloc(RomNodeMax * sizeof(TInt), 8);
	RomNodeCount = 1; RomNodes[0].iName = 0; RomNodes[0].iNameLen = 0; RomNodes[0].iParent = -1; RomNodes[0].iDir = ETrue;
	RomNodes[0].iAddr = 0; RomNodes[0].iSize = 0; RomNodes[0].iAtt = 0x10;
	TLinAddr dllData = 0;			// running offset into the ROM DLL data area
	u32 dllDataTotal = 0;
	for (TInt f = 0; f < count; ++f)	// the DLL data area size first: its base = KUserLocalDataEnd - total
		if (files[f].iKind == 2 && !NameEq("euser.dll", Leaf(files[f].iPath)))
			{
			SP64Info i; if (P64Parse(base + files[f].iOffset, files[f].iSize, i) != EP64Ok) Die("romfiles: bad DLL");
			if (i.iDataSize + i.iBssSize) dllDataTotal = DllDataPlace(dllDataTotal, i.iDataSize + i.iBssSize) + DllDataPow2(i.iDataSize + i.iBssSize);
			}
	// rombuild rounds the area to the MMU chunk (1 MB on ARM; 2 MB = one page table here): the virtual allocator
	// reserves it in whole chunks (DAddressSpace::Init, maddressspace.cpp:128 asserts on a partial chunk)

	dllDataTotal = (dllDataTotal + KChunkMask) & ~(u32)KChunkMask;
	const TLinAddr dllDataBase = KUserLocalDataEnd - dllDataTotal;
	TLinAddr secondary = 0;
	for (TInt f = 0; f < count; ++f)
		{
		const SRomFile& rf = files[f];
		const TUint8* img = base + rf.iOffset;
		// the path's nodes: dirs, then the leaf
		TInt parent = 0; const char* seg = rf.iPath; const char* leaf = rf.iPath;
		for (const char* c = rf.iPath; *c; ++c)
			if (*c == '\\') { parent = RomChild(parent, seg, (TInt)(c - seg), ETrue); seg = c + 1; }
		leaf = seg;
		TInt len = 0; while (leaf[len]) ++len;
		const TInt node = RomChild(parent, leaf, len, EFalse);
		SRomNode& n = RomNodes[node];
		n.iSize = (TInt)rf.iSize;
		n.iAtt = 0x01;		// KEntryAttReadOnly
		if (rf.iKind == 0)
			{
			TUint8* d = RomAlloc(rf.iSize, 8);
			for (u32 i = 0; i < rf.iSize; ++i) d[i] = img[i];
			n.iAddr = RomVa(d);
			continue;
			}
		if (rf.iKind == 3)
			{
			const TUint32 id = *(const TUint32*)img;
			TLinAddr f = 0;
			if (id == 9) f = (TLinAddr)&CreateLogicalDevice_surfmgr;
			if (id == 3) f = (TLinAddr)&X64CreateLdd_soundsc;
			if (id == 4) f = (TLinAddr)&X64CreatePdd_sound;
			if (!f) Die("romfiles: unknown (or not linked) built-in device");
			TRomImageHeader& d = *(TRomImageHeader*)RomAlloc(sizeof(TRomImageHeader) + sizeof(TLinAddr), 16);
			for (u32 i = 0; i < sizeof(TRomImageHeader); ++i) ((TUint8*)&d)[i] = 0;
			TLinAddr* exp = (TLinAddr*)(&d + 1);
			*exp = f;
			d.iUid1 = 0x10000079u; d.iUid2 = id == 4 ? 0x100039D0u : 0x100000AFu;	// KDynamicLibraryUid, KPhysical/KLogicalDeviceDriverUid
			d.iEntryPoint = (TLinAddr)&Arm64DeviceEntry;
			d.iCodeAddress = RomVa(exp); d.iCodeSize = d.iTextSize = sizeof(TLinAddr);
			d.iExportDir = RomVa(exp); d.iExportDirCount = 1;
			d.iFlags = KRomImageFlagDevice | 0x20u | 0x1u;		// | Eka2 entry | KImageDll (rombuild.py)
			d.iS.iCaps[0] = 0xFFFFFFFFu; d.iS.iCaps[1] = 0xFFFFFFFFu;
			d.iHardwareVariant = 0x01000000u;
			d.iModuleVersion = 0x000A0000u;
			n.iAddr = RomVa(&d);
			n.iAtt |= 0x80;		// KEntryAttXIP
			kputs("  [aboot] ROM "); kputs(rf.iPath); kputs(" = built-in device "); kputdec(id); kputs("\n");
			continue;
			}
		if (RomImageCount >= RomImageMax) Die("romfiles: too many images");
		SRomImage& ri = RomImages[RomImageCount];
		TInt r = P64Parse(img, rf.iSize, ri.iInfo);
		if (r != EP64Ok) { Trace("P64Parse error", (u64)(TInt64)r); Die(rf.iPath); }
		const SP64Info& hi = ri.iInfo;
		TRomImageHeader& h = *(TRomImageHeader*)RomAlloc(sizeof(TRomImageHeader), 16);
		ri.iLeaf = leaf; ri.iHdr = &h;
		// the initial .data sits at its LINK distance from the code (as at L8): the PLT reaches .got.plt PC-relative
		// (adrp), so the resolved GOT is read from this ROM copy; absolute data references are relocated to the run
		// address. The loader copies the initial .data to the run address (InitData).
		const u32 dataDist = hi.iDataBase - hi.iCodeBase;
		if (dataDist < hi.iTextSize) Die("image data overlaps its text");
		if ((hi.iDataSize || hi.iBssSize) && hi.iCodeSize < dataDist + hi.iDataSize + hi.iBssSize)
			{ kputs("  [aboot] "); kputs(rf.iPath); kputs("\n"); Die("image exports overlap its data (an old p64image)"); }
		const u32 span = dataDist + hi.iDataSize + hi.iBssSize + 8;
		ri.iCode = RomAlloc(span > hi.iCodeSize ? span : hi.iCodeSize, KPageSize);
		const TBool isDll = rf.iKind == 2, romData = isDll && NameEq(leaf, "euser.dll");
		TUint8* dataInit = ri.iCode + dataDist;
		TLinAddr dataRun = KUserLocalDataBase;			// an EXE: its .data/.bss chunk
		if (romData) dataRun = RomVa(dataInit);
		else if (isDll && hi.iDataSize + hi.iBssSize)
			{ dllData = DllDataPlace(dllData, hi.iDataSize + hi.iBssSize); dataRun = dllDataBase + dllData; dllData += DllDataPow2(hi.iDataSize + hi.iBssSize); }
		if (romData && hi.iBssSize) Die("euser.dll has .bss");
		r = P64Load(img, hi, ri.iCode, RomVa(ri.iCode), dataInit, dataRun);
		if (r != EP64Ok) { Trace("P64Load error", (u64)(TInt64)r); Die(rf.iPath); }
		// imports: resolved in a second pass once every image is placed (fntstr.dll and fbscli.dll import each other)
		ri.iImg = img; ri.iImgSize = rf.iSize; ri.iDataInit = dataInit; ri.iPath = rf.iPath;
		h.iUid1 = hi.iUid1; h.iUid2 = hi.iUid2; h.iUid3 = hi.iUid3;
		h.iEntryPoint = (TLinAddr)P64Entry(hi, RomVa(ri.iCode));
		h.iCodeAddress = RomVa(ri.iCode);
		h.iCodeSize = hi.iCodeSize; h.iTextSize = hi.iTextSize;
		static TBool whereFullSaid;
		if (RomWhereCount == (TInt)(sizeof(RomWhere) / sizeof(RomWhere[0])) && !whereFullSaid)
			{ kputs("  [aboot] RomWhere full: later images are not named in exit dumps\n"); whereFullSaid = ETrue; }
		if (RomWhereCount < (TInt)(sizeof(RomWhere) / sizeof(RomWhere[0])))
			{
			SRomWhere& w = RomWhere[RomWhereCount++];
			w.iBase = (u32)RomVa(ri.iCode); w.iSize = hi.iCodeSize;
			TInt n = 0; for (const char* c = leaf; *c && n < 23; ++c) w.iLeaf[n++] = *c; w.iLeaf[n] = 0;
			}
		if (hi.iExportDirCount)
			{ h.iExportDir = RomVa(ri.iCode + (hi.iExportDirOffset - hi.iCodeOffset)); h.iExportDirCount = (TInt)hi.iExportDirCount; }
		// (2026-11-27) the image's exception descriptor (code offset | 1, as rombuild): DCodeSeg::ExceptionDescriptor of
		// an XIP segment returns it, UserSvr::ExceptionDescriptor(pc) hands it to pheeh's _dl_find_object (C++ unwinding)
		h.iExceptionDescriptor = hi.iExceptionDescriptor ? (RomVa(ri.iCode + (hi.iExceptionDescriptor & ~1u)) | 1) : 0;
		if (!romData)
			{
			h.iDataAddress = hi.iDataSize ? RomVa(dataInit) : 0;
			h.iDataSize = hi.iDataSize; h.iBssSize = hi.iBssSize;
			h.iTotalDataSize = hi.iDataSize + hi.iBssSize;
			h.iDataBssLinearBase = h.iTotalDataSize ? dataRun : 0;
			}
		h.iFlags = isDll ? 0x00000001u : 0;		// KImageDll (f32image.h)
		// rombuild's data flags (e32rom.h): the loader skips images whose tree has no data (E32Image::AlwaysLoaded),
		// so without them a DLL's static data is never committed in a process
		if (h.iTotalDataSize) h.iFlags |= KRomImageFlagData | KRomImageFlagDataInit | KRomImageFlagDataPresent;
		if (!isDll)
			{
			// (round 31) the image header's EPOCHEAPSIZE / EPOCSTACKSIZE (build_gfx_lp64.sh's LP64 stack scale), with
			// the old fixed values as floors: every EXE used to get a 16 KB stack whatever it asked for
			// (akncapserver: 0x8000 in its mmp, overflowed at 16 KB in CdlEngine::GetData)
			h.iHeapSizeMin = hi.iHeapMin > 0x1000 ? hi.iHeapMin : 0x1000;
			h.iHeapSizeMax = hi.iHeapMax > 0x400000 ? hi.iHeapMax : 0x400000;
			h.iStackSize = hi.iStackSize > 0x4000 ? hi.iStackSize : 0x4000;
			h.iPriority = EPriorityForeground;
			}
		h.iS.iSecureId = hi.iUid3;
		h.iS.iCaps[0] = 0xFFFFFFFFu; h.iS.iCaps[1] = 0xFFFFFFFFu;
		h.iHardwareVariant = 0x01000000u;
		h.iModuleVersion = 0x000A0000u;
		n.iAddr = RomVa(&h);
		n.iAtt |= 0x80;		// KEntryAttXIP
		++RomImageCount;
#ifdef BOARD_ROM_LIST_MAX
		// a board with a small boot log lists only the first images (BOARD_ROM_LIST_MAX; a 60 KB RAM log: the
		// Avkon ROM's ~400 image lines alone filled it)
		if (RomImageCount <= BOARD_ROM_LIST_MAX
#ifdef ROM_FIND		// (P64-12) -DROM_FIND=a,b,..: also the images whose code holds one of these addresses (a [LEAVE] lr)
			|| ({ static const u64 f[] = { ROM_FIND }; TBool hit = FALSE;
				for (u64 a : f) hit |= a >= h.iCodeAddress && a < h.iCodeAddress + (u64)h.iCodeSize; hit; })
#endif
			)
#endif
			{
			kputs("  [aboot] ROM "); kputs(rf.iPath); kputs(" code "); kputhex(h.iCodeAddress);
			if (h.iDataBssLinearBase) { kputs(" data "); kputhex(h.iDataBssLinearBase); }
			kputs("\n");
			}
		if (rf.iFlags & KRomFileSecondary) secondary = node;
		}
	// pass 2: every image's imports against all the placed images, its TDllRefTable
	for (TInt i = 0; i < RomImageCount; ++i)
		{
		SRomImage& ri = RomImages[i];
		RomRefCount = 0;
		TInt r = P64Import(ri.iImg, ri.iImgSize, ri.iInfo, ri.iCode, ri.iDataInit, RomResolve, NULL);
		if (r != EP64Ok) { Trace("P64Import error", (u64)(TInt64)r); Die(ri.iPath); }
		if (RomRefCount)
			{
			TDllRefTable& t = *(TDllRefTable*)RomAlloc((u32)_FOFF(TDllRefTable, iEntry) + 8 * RomRefCount, 8);
			t.iFlags = 0; t.iNumberOfEntries = (TUint16)RomRefCount;
			for (TInt k = 0; k < RomRefCount; ++k) t.iEntry[k] = (TRomImageHeader*)RomVa(RomRefs[k]);
			ri.iHdr->iDllRefTable = (TDllRefTable*)RomVa(&t);
			}
		if (RomRefCount > KMaxRomRefs) Die("romfiles: an image imports from too many DLLs");
		ri.iRefCount = RomRefCount;
		for (TInt k = 0; k < RomRefCount; ++k) ri.iRefs[k] = RomRefs[k];
		}
	// rombuild's data flags propagate up the import tree (an image whose dependencies have data is "data present"):
	// to a fixed point, as the import graph may have cycles
	for (TBool changed = ETrue; changed; )
		{
		changed = EFalse;
		for (TInt i = 0; i < RomImageCount; ++i)
			{
			TRomImageHeader& h = *RomImages[i].iHdr;
			for (TInt k = 0; k < RomImages[i].iRefCount; ++k)
				{
				const TUint32 add = RomImages[i].iRefs[k]->iFlags & (KRomImageFlagDataInit | KRomImageFlagDataPresent);
				if ((h.iFlags | add) != h.iFlags) { h.iFlags |= add; changed = ETrue; }
				}
			}
		}
	rh.iTotalUserDataSize = (TInt)dllDataTotal;
	aRoot.iNumRootDirs = 1;
	aRoot.iRootDir[0].iHardwareVariant = 0x01000000u;
	aRoot.iRootDir[0].iAddressLin = RomEmitDir(0);
	if (!secondary) Die("romfiles: no secondary");
	// the secondary TRomEntry: the kernel reads it through rh.iSecondaryFile; a standalone copy in the ROM
	TRomEntry& se = *(TRomEntry*)RomAlloc(RomEntrySize(RomNodes[secondary].iNameLen), 8);
	se.iSize = RomNodes[secondary].iSize; se.iAddressLin = RomNodes[secondary].iAddr; se.iAtt = RomNodes[secondary].iAtt;
	se.iNameLength = (TUint8)RomNodes[secondary].iNameLen;
	for (TInt k = 0; k < se.iNameLength; ++k) se.iName[2 * k] = (TUint8)RomNodes[secondary].iName[k];
	Trace("ROM used", RomCursor); Trace("ROM DLL data area", dllDataBase);
	return RomVa(&se);
	}

