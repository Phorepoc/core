#!/usr/bin/env python3
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

"""The LP64 fixes the 2010 neutral nkern / nkernsmp (and the headers they include) need, applied to a COPY of the
baseline tree at build time (rungs L3, L4). Every fix is guarded or type-neutral, so the ILP32 build is unchanged.
This list IS the record (file, cause, fix per F-number; core docs/lp64.md section 4).

Provenance:
  basis:   oss.FCL.sf.os.kernelhwsrv kernel/eka (Symbian 2010, EPL-1.0): the edited lines are baseline text
  derived: adapted (minimal, guarded edits; our own)
  not-read: n/a
Usage: lp64_fixes.py <copied eka dir>   (files that are not in the copy are skipped)
"""
import os
import re
import sys

FIXES = []   # (id, relative file, cause, function(text) -> text)


def fix(fid, rel, cause):
    def deco(fn):
        FIXES.append((fid, rel, cause, fn))
        return fn
    return deco


def sub1(s, old, new):
    if s.count(old) < 1:
        raise SystemExit("fix pattern not found: %r" % old[:80])
    return s.replace(old, new)


def guard(old, new_lp64):
    """old text -> '#if LP64 new #else old #endif' (each on its own lines)."""
    return "#if defined(__SYMBIAN_LP64__)\n" + new_lp64 + "\n#else\n" + old + "\n#endif"


# F1: placement new/new[] take TUint. C++ requires size_t first, which is 64-bit under LP64.
def _f1(s):
    return re.sub(r"(operator new(?:\[\])?\()TUint(\s)", r"\1TSizeT\2", s)


for _rel in ("include/nkern/nklib.h", "include/nkernsmp/nklib.h", "include/e32cmn.h", "include/e32cmn.inl",
             "include/kernel/klib.h", "include/heap_hybrid.h", "common/heap_hybrid.cpp", "kernel/sproperty.cpp",
             "klib/dbase.cpp", "include/e32base.h", "include/e32base.inl", "include/e32std.h", "include/e32std.inl"):
    fix("F1", _rel, "operator new/new[] declared with a TUint size: C++ requires size_t (64-bit under LP64)")(_f1)


def _f2(s):
    for sig in ("inline static TUint32 SafeSwap(TUint32 aNewValue, TUint32& aPtr)",
                "inline static TBool CompareAndSwap(TUint32& aPtr, TUint32 aExpected, TUint32 aNew)"):
        i = s.index(sig)
        ls = s.rindex("\n", 0, i) + 1
        e = s.index("\n", s.index("\n", i) + 1) + 1          # the declaration line + its body line
        s = s[:ls] + "#ifndef __SYMBIAN_LP64__\n" + s[ls:e] + "#endif\n" + s[e:]
    return s


for _rel in ("include/nkern/nkern.h", "include/nkernsmp/nkern.h"):
    fix("F2", _rel, "NKern::SafeSwap/CompareAndSwap overloaded on TUint32 and TUint: identical types once TUint32 "
        "is int")(_f2)


@fix("F3", "include/e32atomics.h",
     "the __e32_atomic_*_ptr macros map pointers onto the 32-bit atomics (T_UintPtr* passed as TUint32*)")
def _f3(s):
    lines = s.split("\n")
    idx = [i for i, l in enumerate(lines) if re.match(r"#define\s+__e32_atomic_\w+_ptr\(", l)]
    a, b = idx[0], idx[-1]
    lp = [l.replace("32(", "64(").replace("T_UintPtr*", "TUint64*") if l.startswith("#define") else l
          for l in lines[a:b + 1]]
    return "\n".join(lines[:a] + ["#if defined(__SYMBIAN_LP64__)"] + lp + ["#else"] + lines[a:b + 1] + ["#endif"]
                     + lines[b + 1:])


@fix("F4", "include/e32cmn.inl",
     "pointers packed into 32-bit slots: RPointerArray<T> unsigned-key searches ((TUint)anEntry) and TIpcArgs "
     "Set/Assign ((TInt)aValue). Real fix = L6 (D3: TIpcArgs slots become TIntPtr; RPointerArrayBase 64-bit keys); "
     "now LP64_UNPORTED_PTR_TO_INT = link error on use")
def _f4(s):
    s = re.sub(r"\(TUint\)anEntry", "(TUint)LP64_UNPORTED_PTR_TO_INT(anEntry)", s)
    s = re.sub(r"\(TInt\)aValue;", "LP64_UNPORTED_PTR_TO_INT(aValue);", s)
    return s


def _f5(s):
    s = sub1(s, "a3 = (TUint32)aData;", "a3 = (TUint32)(TUintPtr)aData; /* LP64: truncated, L5 */")
    s = sub1(s, "aDataSize,a1,(TUint32)aData,traceId,aPc);",
             "aDataSize,a1,(TUint32)(TUintPtr)aData,traceId,aPc); /* LP64: L5 */")
    return s


for _rel in ("nkern/nkerns.cpp", "nkernsmp/nkerns.cpp"):
    fix("F5", _rel, "BTrace::OutBig passes a data POINTER through the TUint32 trace-handler arguments (a3, the "
        "multipart word). Real fix = L5 (handler ABI with TUintPtr words); now an explicit (TUintPtr) truncation, "
        "BTrace is off")(_f5)


@fix("F6", "include/e32btrace.h",
     "BTrace::NextRecord advances a pointer through *(TUint*)&ptr: only the low 32 bits move (a carry past 4 GB is "
     "lost). Found by -Wstrict-aliasing, not by an error")
def _f6(s):
    return sub1(s, "*(TUint*)&aCurrentRecord", "*(TUintPtr*)&aCurrentRecord")


@fix("F7", "include/e32btrace.h",
     "the BTraceN macros cast their word arguments with (TUint32)(aN); callers pass pointers (NSchedulable*, "
     "TDfc* ...). Real fix = L5 with F5; now (TUint32)(TUintPtr)(aN)")
def _f7(s):
    return re.sub(r"\(TUint32\)\((a\w*)\)", r"(TUint32)(TUintPtr)(\1)", s)


TKPTR32 = """#if defined(__SYMBIAN_LP64__)
/* LP64 (fix F8): a kernel pointer stored in 32 bits, as an offset from the kernel VA base, so it still
   fits a 64-bit atomic word next to flags. POD (no ctor), so it may sit in a union. */
#ifndef KLp64KernelVaBase
#define KLp64KernelVaBase 0xFFFFFF8000000000UL
#endif
template <class T> struct TKPtr32
	{
	volatile TUint32 iOff;
	/* Kernel design rule (core docs/lp64.md section 2): every kernel object lives in the 4 GB kernel-object window
	   [KLp64KernelVaBase, +4 GB). The window is VIRTUAL only; physical RAM is not limited. Outside = trap. */
	static TUint32 Pack(const volatile void* p)
		{
		if (!p) return 0;
		TUintPtr d = (TUintPtr)p - KLp64KernelVaBase;
		if (d >> 32) __builtin_trap();
		return (TUint32)d;
		}
	static T* Unpack(TUint32 o) { return o ? (T*)(KLp64KernelVaBase + o) : 0; }
	operator T*() const volatile { return iOff ? (T*)(KLp64KernelVaBase + iOff) : 0; }
	T* operator->() const volatile { return (T*)*this; }
	void operator=(T* p) volatile { iOff = Pack(p); }
	};
/* The ONE helper pair for every kernel-object pointer kept in a 32-bit field (decided 2026-11-16): message handles,
   handle-table iObjR, process environment slots, iChunkHandle, the code-seg find key, the kernel-heap offset.
   KPack32 traps outside the window (TKPtr32::Pack); KUnpack32 adds the window base back (0 <-> NULL). */
inline TUint32 KPack32(const volatile void* p) { return TKPtr32<TAny>::Pack(p); }
template <class T> inline T* KUnpack32(TUint32 o) { return TKPtr32<T>::Unpack(o); }
#endif
"""


@fix("F8", "include/nkernsmp/nk_priv.h",
     "NThreadWaitState packs flags + a POINTER (iWtObj / iKillDfc) into one 64-bit atomic word (iWtSt64); an LP64 "
     "pointer does not fit. Now: under LP64 it is stored as a 32-bit offset from the kernel VA base (TKPtr32), so "
     "kernel objects must live in the 4 GB kernel-object window (decided 2026-11-16: keep the offset, no 128-bit CAS; Pack traps outside it)")
def _f8(s):
    old = "\t\t\tTAny* volatile\t\tiWtObj;\n\t\t\tvolatile TInt\t\tiRetVal;\n\t\t\tTDfc* volatile\t\tiKillDfc;"
    new = "\t\t\tTKPtr32<TAny>\t\tiWtObj;\n\t\t\tvolatile TInt\t\tiRetVal;\n\t\t\tTKPtr32<TDfc>\t\tiKillDfc;"
    s = sub1(s, old, guard(old, new))
    i = s.index("class NThreadWaitState")
    i = s.rindex("\n", 0, i) + 1
    return s[:i] + TKPTR32 + s[i:]


@fix("F8", "nkernsmp/nkern.cpp", "F8, the writer: SetUpWait packs the wait object with (TUint32)aWaitObj")
def _f8b(s):
    old = "\tTUint64 ws64 = (TUint32)aWaitObj;"
    s = sub1(s, old, guard(old, "\tTUint64 ws64 = TKPtr32<TAny>::Pack(aWaitObj);"))
    old = "\tTUint64 exp = TUint32(aWaitObj);"       # UnBlockT compares against the same packed form
    s = sub1(s, old, guard(old, "\tTUint64 exp = TKPtr32<TAny>::Pack(aWaitObj);"))
    old = "\taWaitObj = (TAny*)I64HIGH(ws64);"       # ReleaseT reads it back (found by -Wint-to-pointer-cast)
    return sub1(s, old, guard(old, "\taWaitObj = TKPtr32<TAny>::Unpack(I64HIGH(ws64));"))


@fix("F9", "include/nkernsmp/nk_priv.h",
     "exact size asserts tuned for 32-bit pointers: sizeof(TSubScheduler)==1<<KSubSchedulerShift (1024) and "
     "sizeof(TScheduler)==1024. KSubSchedulerShift indexes per-CPU data only in the ARM .cia backend. Now: under "
     "LP64 the shift is 11 and both asserts are <= 2048")
def _f9(s):
    o1 = "const TInt KSubSchedulerShift = 10;"
    s = sub1(s, o1, guard(o1, "const TInt KSubSchedulerShift = 11;"))
    o2 = "__ASSERT_COMPILE(sizeof(TSubScheduler)==(1<<KSubSchedulerShift));"
    s = sub1(s, o2, guard(o2, "__ASSERT_COMPILE(sizeof(TSubScheduler)<=(1<<KSubSchedulerShift));"))
    o3 = "__ASSERT_COMPILE(sizeof(TScheduler)==1024);"
    return sub1(s, o3, guard(o3, "__ASSERT_COMPILE(sizeof(TScheduler)<=2048);"))


@fix("F10", "include/nkernsmp/nk_irq.h",
     "sizeof(NIrq)==64 and sizeof(NIrqHandler)==64 (padding computed for 4-byte pointers). Now: under LP64 <= 128")
def _f10(s):
    for t in ("NIrq", "NIrqHandler"):
        o = "__ASSERT_COMPILE(sizeof(%s)==64);" % t
        s = sub1(s, o, guard(o, "__ASSERT_COMPILE(sizeof(%s)<=128);" % t))
    return s


U32EXEC_ARM64 = """#elif defined(__CPU_ARM64)
// LP64 (fixes F11 + F56): the AArch64 executive-call stubs = the SVC ABI (core docs/lp64.md section 3):
// svc #0, call number in w8 (bit 31 set = slow exec), arguments already in x0-x3 (extra ones: a block at x4),
// result in x0. GCC has no naked functions here (as x86, cpudefs.h): the stub is a leaf whose body is only this asm,
// so -O2 -fomit-frame-pointer emits no frame and the 'ret' returns straight to the caller.
#define EXECUTIVE_FAST	0x00000000
#define EXECUTIVE_SLOW	0x80000000
#define __A64_DISPATCH(n)	asm("movz w8, #%0\\n\\tmovk w8, #%1, lsl #16\\n\\tsvc #0\\n\\tret" : : "i"((n)&0xffff), "i"(((n)>>16)&0xffff));
#define	FAST_EXEC0(n)	__A64_DISPATCH((n)|EXECUTIVE_FAST)
#define	FAST_EXEC1(n)	__A64_DISPATCH((n)|EXECUTIVE_FAST)
#define	SLOW_EXEC0(n)	__A64_DISPATCH((n)|EXECUTIVE_SLOW)
#define	SLOW_EXEC1(n)	__A64_DISPATCH((n)|EXECUTIVE_SLOW)
#define	SLOW_EXEC2(n)	__A64_DISPATCH((n)|EXECUTIVE_SLOW)
#define SLOW_EXEC3(n)	__A64_DISPATCH((n)|EXECUTIVE_SLOW)
#define SLOW_EXEC4(n)	__A64_DISPATCH((n)|EXECUTIVE_SLOW)
// kernel-side callers (K*): an svc from EL1 is not handled yet (vectors.S sync_el1h): A64_TODO, trap meanwhile
#define __A64_EXEC_TODO(n)	asm("brk #0x6c36");
#define	KFAST_EXEC0(n)	__A64_EXEC_TODO(n)
#define	KFAST_EXEC1(n)	__A64_EXEC_TODO(n)
#define	KSLOW_EXEC0(n)	__A64_EXEC_TODO(n)
#define	KSLOW_EXEC1(n)	__A64_EXEC_TODO(n)
#define	KSLOW_EXEC2(n)	__A64_EXEC_TODO(n)
#define KSLOW_EXEC3(n)	__A64_EXEC_TODO(n)
#define KSLOW_EXEC4(n)	__A64_EXEC_TODO(n)
"""


@fix("F11", "include/u32exec.h",
     "the executive-call stub macros (FAST_EXEC0.. SLOW_EXEC4, K*) exist only for WINS / X86 / ARM: '#error Unknown "
     "CPU'. Now: an __CPU_ARM64 branch. F56 (L6 slice 3): the user stubs are the svc ABI (w8 = call number, bit 31 = "
     "slow); the kernel-side K* stubs still trap (brk)")
def _f11(s):
    old = "#else\n#error Unknown CPU"
    if s.count(old) != 1:
        raise SystemExit("F11 pattern")
    return s.replace(old, U32EXEC_ARM64 + old)


def lp64_typedef(name, lp64, ilp32):
    """A guarded typedef: the only text that differs between the ILP32 and LP64 builds."""
    return ("#if defined(__SYMBIAN_LP64__)\ntypedef %s %s;\n#else\ntypedef %s %s;\n#endif\n"
            % (lp64, name, ilp32, name))


@fix("F12", "include/u32std.h",
     "TPlatSecDiagnostic carries a pointer (&aString, DProcess*, DThread*, RMessageK*) or an int in TInt iArg1/iArg2 "
     "and its TInt constructor arguments. Now: those are TPlatSecArg = TIntPtr under LP64 (TInt otherwise: the ILP32 "
     "text is identical)")
def _f12(s):
    a = s.index("class TPlatSecDiagnostic")
    a = s.rindex("\n", 0, a) + 1
    b = s.rindex("TPlatSecDiagnostic d(")
    b = s.index("\n", b) + 1
    r = s[a:b]
    r = re.sub(r"\bTInt (aInt1|aInt2|aInt|iArg1|iArg2)\b", r"TPlatSecArg \1", r)
    r = re.sub(r"\(TInt\)(&a\w+|aViolatingProcess|aViolatingThread|aProcess|aThread|aMessage\))", r"(TPlatSecArg)\1", r)
    return s[:a] + lp64_typedef("TPlatSecArg", "TIntPtr", "TInt") + r + s[b:]


EXECS_ARM64 = """#elif defined(__CPU_ARM64)

// LP64 (fix F13): the exec tables as C arrays of 64-bit words (the x86 form, TUint32 -> TUintPtr).
// Same layout as SFastExecTable / SSlowExecTable under LP64: every field (count, flags, TLinAddr) takes an
// 8-byte slot (a TInt / TUint32 field is padded to the next TLinAddr; little-endian, so the low word holds it).

#define	FAST_EXEC_BEGIN	\\
	GLDEF_D const TUintPtr EpocFastExecTable[] =		\\
		{

#define FAST_EXEC_END	\\
		0				\\
		};

#define DECLARE_WORD(n)				(TUintPtr)(n),
#define	DECLARE_FUNC(f)				TLinAddr(&f),
#define	DECLARE_FAST_EXEC_INVALID	DECLARE_FUNC(InvalidFastExec)

#define	SLOW_EXEC_BEGIN	\\
	GLDEF_D const TUintPtr EpocSlowExecTable[] =		\\
		{

#define SLOW_EXEC_END	\\
		0				\\
		};

#define DECLARE_INVALID_EXEC_HANDLER		DECLARE_FUNC(InvalidExecHandler)
#define	DECLARE_EXEC_PREPROCESS_HANDLER		DECLARE_FUNC(PreprocessHandler)

#define	DECLARE_FLAGS_FUNC(flags, func)					(TUintPtr)(flags), DECLARE_FUNC(func)
#define	DECLARE_FLAGS_ASMFUNC(flags, asmfunc, cppfunc)	(TUintPtr)(flags), DECLARE_FUNC(cppfunc)
#define	DECLARE_SLOW_EXEC_INVALID			0, DECLARE_FUNC(InvalidExecHandler)

"""


@fix("F13", "include/kernel/execs.h",
     "the exec-table macros (FAST_EXEC_BEGIN, DECLARE_FUNC ...) exist for WINS/X86/ARM only: '#error Unknown CPU'. "
     "Now: an __CPU_ARM64 branch = the x86 C-array form with TUintPtr words (matches the LP64 SFastExecTable/"
     "SSlowExecTable layout)")
def _f13(s):
    old = "#else\n#error Unknown CPU"
    if s.count(old) != 1:
        raise SystemExit("F13 pattern")
    return s.replace(old, EXECS_ARM64 + old)


@fix("F14", "memmodel/epoc/flexible/mmu/mpager.cpp",
     "DPager::InitCache sizes the minimum young-page list per CPU (ARM / X86, else '#error Unknown CPU'). AArch64: "
     "the ARM worst case holds (one instruction page + a load/store pair straddling: 4 pages), so the ARM branch")
def _f14(s):
    return sub1(s, "#if defined(__CPU_ARM)\n\n/** Minimum number of young pages",
                "#if defined(__CPU_ARM) || defined(__CPU_ARM64)\n\n/** Minimum number of young pages")


@fix("F15", "include/kernel/kernel.h",
     "TThreadMessage::Int0()..Int3() return (TInt)iArg[n] (iArg = TAny*[]): a pointer-sized slot read as an int. "
     "D3 (IPC slots are pointer-sized): under LP64 they return TIntPtr")
def _f15(s):
    for n in range(4):
        old = "\tinline TInt Int%d() const {return (TInt)iArg[%d];}" % (n, n)
        s = sub1(s, old, guard(old, "\tinline TIntPtr Int%d() const {return (TIntPtr)iArg[%d];}" % (n, n)))
    return s


@fix("F16", "include/e32rom.h",
     "TRomHeader must be KRomHeaderSize (0x200); its 13 TLinAddr fields grow to 8 bytes (+ alignment), 592 bytes "
     "under LP64. ROM format v64: the header stays 0x200 and the natural LP64 layout eats spare words, "
     "iSpare[36] -> iSpare[16] (rombuild's v64 writer must use the same layout)")
def _f16(s):
    old = "\tTUint32 iSpare[36];   // spare : force size to be correct"
    return sub1(s, old, guard(old, "\tTUint32 iSpare[16];   // LP64 (ROM v64): the TLinAddr fields took 80 bytes"))


@fix("F34", "include/e32rom.h",
     "TRomImageHeader::iDataBssLinearBase is TUint32 while the other addresses are TLinAddr: the kernel's data "
     "address (KKernelDataBase in the K window) was truncated, so sinit.cpp's KPack32 trapped. ROM v64: TLinAddr "
     "(the header has no fixed size; rombuild's v64 writer uses the same layout)")
def _f34(s):
    old = "\tTUint32 iDataBssLinearBase;"
    return sub1(s, old, guard(old, "\tTLinAddr iDataBssLinearBase;"))


@fix("F17", "include/dla.h",
     "dlmalloc's header declares its own 'typedef unsigned int size_t' (LACKS_SYS_TYPES_H) and IS_ALIGNED casts the "
     "address to unsigned int. Now: under LP64 size_t is the compiler's (__SIZE_TYPE__, 64-bit) and IS_ALIGNED "
     "uses TUintPtr")
def _f17(s):
    old = "typedef unsigned int size_t;"
    s = sub1(s, old, guard(old, "typedef __SIZE_TYPE__ size_t;"))
    old = "#define IS_ALIGNED(A)       (((unsigned int)((A)) & (CHUNK_ALIGN_MASK)) == 0)"
    return sub1(s, old, guard(old, "#define IS_ALIGNED(A)       (((TUintPtr)((A)) & (CHUNK_ALIGN_MASK)) == 0)"))


@fix("F18", "include/heap_hybrid.h",
     "the address helpers Floor/Ceiling/LowBits/Offset do unsigned(addr): the pointer truncated to 32 bits (and "
     "~(aln-1) is a 32-bit mask). Now: under LP64 TUintPtr(addr) and ~TUintPtr(aln-1)")
def _f18(s):
    pairs = [
        ("{return T((unsigned(addr))&~(aln-1));}", "{return T((TUintPtr(addr))&~TUintPtr(aln-1));}"),
        ("{return T((unsigned(addr)+(aln-1))&~(aln-1));}", "{return T((TUintPtr(addr)+(aln-1))&~TUintPtr(aln-1));}"),
        ("{return unsigned(addr)&(aln-1);}", "{return unsigned(TUintPtr(addr)&(aln-1));}"),
        ("{return T(unsigned(addr)+ofs);}", "{return T(TUintPtr(addr)+TIntPtr(int(ofs)));}"),
    ]
    for o, n in pairs:
        s = sub1(s, o, guard(o, n))
    return s


@fix("F19", "include/kernel/kern_priv.h",
     "RMessageK::OpenRef poisons iServerLink with (SDblQueLink*)~TUint32(this): a pointer truncated, then inverted. "
     "Now: under LP64 ~TUintPtr(this) (the poison stays a non-canonical, faulting address)")
def _f19(s):
    for v in ("this", "aServerProcess"):
        fld = "iNext" if v == "this" else "iPrev"
        o = "\tiServerLink.%s = (SDblQueLink*)~TUint32(%s);" % (fld, v)
        s = sub1(s, o, guard(o, "\tiServerLink.%s = (SDblQueLink*)~TUintPtr(%s);" % (fld, v)))
    return s


_DL_MEMBERS = ("DoCheckMallocedChunk", "TraverseAndCheck", "TmallocSmall", "InitTop", "InsertSmallChunk",
               "InsertChunk", "UnlinkSmallChunk", "UnlinkChunk", "DoComputeTreeIndex", "ComputeTreeIndex",
               "InsertLargeChunk", "ReplaceDv", "SysTrim", "SysAlloc", "InitDlMalloc", "DlMalloc", "DlRealloc",
               "DlInfo", "TmallocLarge")


@fix("F20", "include/heap_hybrid.h",
     "RHybridHeap declares its dlmalloc members with TUint sizes; heap_hybrid.cpp/debugfunction.cpp define them with "
     "size_t ('no declaration matches' once size_t is 64-bit). Now: those declarations use TDlSize = size_t under "
     "LP64 (TUint otherwise: identical to size_t on ILP32)")
def _f20(s):
    out = []
    for line in s.split("\n"):
        if re.search(r"\b(%s)\(" % "|".join(_DL_MEMBERS), line) and ";" in line:
            line = re.sub(r"\bTUint\b", "TDlSize", line)
        out.append(line)
    s = "\n".join(out)
    i = s.index("class RHybridHeap")
    i = s.rindex("\n", 0, i) + 1
    return s[:i] + lp64_typedef("TDlSize", "__SIZE_TYPE__", "TUint") + s[i:]


@fix("F21", "memmodel/epoc/flexible/mmu/mmu.h",
     "SPageInfo::PhysAddr() = ((TPhysAddr)this)<<KPageInfosPerPageShift: relies on the 32-bit wrap to shift the "
     "KPageInfoLinearBase bits out. Now: under LP64 the explicit form (index in the SPageInfo array) << KPageShift")
def _f21(s):
    o = "\treturn ((TPhysAddr)this)<<KPageInfosPerPageShift;"
    return sub1(s, o, guard(o, "\treturn (TPhysAddr)((((TUintPtr)this-KPageInfoLinearBase)>>KPageInfoShift)<<KPageShift);"))


@fix("F22", "memmodel/epoc/flexible/mmu/mmu.h",
     "SPageInfo (32 bytes on ILP32) and SPageTableInfo (16) must be powers of two (KPageInfoShift, "
     "KPageTableInfoShift; arrays indexed by shift). Under LP64 their pointers make them 56 and 24 bytes. Now: "
     "aligned to 64 and 32 (KPageInfoShift 6 in the arm64 mmboot.h, KPageTableInfoShift 5 here; KPtBlockShift "
     "KPageShift-5 in mmboot.h)")
def _f22(s):
    for name, al in (("SPageInfo", 64), ("SPageTableInfo", 32)):
        o = "struct %s\n\t{" % name
        s = sub1(s, o, guard("struct %s" % name, "struct __attribute__((aligned(%d))) %s" % (al, name)) + "\n\t{")
    o = "const TInt KPageTableInfoShift = 4;"
    return sub1(s, o, guard(o, "const TInt KPageTableInfoShift = 5;"))


@fix("F24", "include/kernel/kern_priv.h",
     "RMessageK slots are KMessageSize = 128 bytes (sizeof(RMessageK) rounded up to a power of 2); RMessageK is "
     "bigger under LP64. Decided 2026-11-16: grow the slot, keep the struct: KMessageSize = 256 under LP64")
def _f24(s):
    o = "\tenum { KMessageSize = 128 };"
    return sub1(s, o, guard(o, "\tenum { KMessageSize = 256 };\t\t// LP64: sizeof(RMessageK) rounded up to a power of 2"))


@fix("F25", "include/kernel/kernel.h",
     "TPhysAddr is TUint32 (and KPhysAddrInvalid 0xFFFFFFFF): physical RAM capped at 4 GB. Decided 2026-11-16: "
     "64-bit under LP64 (real targets have > 4 GB; QEMU virt RAM above 3 GB crosses 4 GB physical)")
def _f25(s):
    o = "typedef TUint32 TPhysAddr;"
    s = sub1(s, o, guard(o, "typedef TUint64 TPhysAddr;"))
    o = "const TPhysAddr KPhysAddrInvalid=0xFFFFFFFFu;"
    return sub1(s, o, guard(o, "const TPhysAddr KPhysAddrInvalid=0xFFFFFFFFFFFFFFFFull;"))


@fix("F26", "include/kernel/kernel.h",
     "TClientBuffer::iPtr (TUint32) holds a descriptor pointer that is a USER address (client thread) or a KERNEL "
     "address (no client thread), so neither the window offset nor a plain cast fits. Now: TUintPtr under LP64")
def _f26(s):
    o = "\tTUint32 iPtr;\n\tTDesHeader iHeader;"
    return sub1(s, o, guard("\tTUint32 iPtr;", "\tTUintPtr iPtr;") + "\n\tTDesHeader iHeader;")


def _f27(s):
    out, hit = [], 0
    for line in s.split("\n"):
        if "PhysicalAddress(" in line and ("TUint32& aPhysicalAddress" in line or "TUint32* aP" in line):
            nl = line.replace("TUint32& aPhysicalAddress", "TPhysAddr& aPhysicalAddress")
            nl = nl.replace("TUint32* aPhysicalPageList", "TPhysAddr* aPhysicalPageList")
            nl = nl.replace("TUint32* aPageList", "TPhysAddr* aPageList")
            out += ["#if defined(__SYMBIAN_LP64__)", nl, "#else", line, "#endif"]
            hit += 1
        elif line.strip() == "TUint32* pageList = aPhysicalPageList;":
            out += ["#if defined(__SYMBIAN_LP64__)", line.replace("TUint32*", "TPhysAddr*"), "#else", line, "#endif"]
            hit += 1
        else:
            out.append(line)
    if not hit:
        raise SystemExit("F27 pattern")
    return "\n".join(out)


for _rel in ("include/kernel/kernel.h", "include/kernel/kern_priv.h", "include/memmodel/epoc/flexible/memmodel.h",
             "memmodel/epoc/flexible/mchunk.cpp", "kernel/skernel.cpp", "memmodel/epoc/flexible/mmu/mpagearray.cpp"):
    fix("F27", _rel, "the chunk physical-address API (Kern::ChunkPhysicalAddress, DChunk::PhysicalAddress) returns "
        "physical addresses as TUint32& / TUint32* page lists. With F25 they are TPhysAddr under LP64")(_f27)


@fix("F28", "include/kernel/kern_priv.h",
     "kern_priv.h declares the exec tables TUint32[]; F13 defines them as TUintPtr[] (function addresses) under LP64")
def _f28(s):
    o = "GLREF_D const TUint32 EpocFastExecTable[];\nGLREF_D const TUint32 EpocSlowExecTable[];"
    return sub1(s, o, guard(o, o.replace("TUint32", "TUintPtr")))


@fix("F29", "memmodel/epoc/flexible/mmu/mmu.cpp",
     "Mmu::Init2Common inventories the boot mappings by walking PageDirectory(KKernelOsAsid) for the whole 4 GB. "
     "Under LP64 the kernel lives in its own window with its own PD, PageDirectory(KNumOsAsids) (ekern/mm/xmmu.h "
     "PageDirectoryEntry): walk that one, else every boot page table stays 'unused' and lands on the free list")
def _f29(s):
    o = "\tTPde* pd = Mmu::PageDirectory(KKernelOsAsid);\n\tfor(i=0; i<(1<<(32-KChunkShift)); ++i)"
    return sub1(s, o, guard("\tTPde* pd = Mmu::PageDirectory(KKernelOsAsid);",
                            "\tTPde* pd = Mmu::PageDirectory(KNumOsAsids);") + "\n\tfor(i=0; i<(1<<(32-KChunkShift)); ++i)")


@fix("F30", "memmodel/epoc/flexible/mmu/mmapping.cpp",
     "DMemoryMappingBase::AllocateVirtualMemory keeps the requested address in a TUint (implicit narrowing: no "
     "census error). A kernel-window address lost its top 32 bits and the virtual allocation failed. Now TLinAddr")
def _f30(s):
    return sub1(s, "\t\tTUint allocAddr = aAddr;", guard("\t\tTUint allocAddr = aAddr;", "\t\tTLinAddr allocAddr = aAddr;"))




@fix("F31", "include/heap_hybrid.h",
     "dlmalloc's CHUNK_OVERHEAD is sizeof(TUint) (4) while its chunk head is a size_t (8 under LP64, F17): every "
     "allocation came out 4 bytes short and the next chunk's head overwrote the last word (found as a RAM-allocator "
     "bitmap with a stray 0x7f9b: no free RAM at boot). Now sizeof(TUintPtr)")
def _f31(s):
    o = "#define CHUNK_OVERHEAD      (sizeof(TUint))"
    return sub1(s, o, guard(o, "#define CHUNK_OVERHEAD      (sizeof(TUintPtr))"))


@fix("F32", "memmodel/epoc/flexible/mmu/mobject.cpp",
     "DFineMemory::ClaimInitialPages walks ONE page table. Under LP64 the page-directory region is 257 x 16 KB "
     "(4.1 MB, KNumOsAsids 256 + the kernel window PD) and spans 3 chunks: continue in the next chunk's page table")
def _f32(s):
    o = "\t\t++pteIndex;\n\t\t__NK_ASSERT_ALWAYS(pteIndex<(KChunkSize>>KPageShift));"
    n = ("\t\t++pteIndex;\n"
         "#if defined(__SYMBIAN_LP64__)\n"
         "\t\tif(pteIndex==(TUint)(KChunkSize>>KPageShift) && pageIndex+1<iSizeInPages)\n"
         "\t\t\t{\n"
         "\t\t\tpteIndex = 0;\n"
         "\t\t\t++pPde;\n"
         "\t\t\tpPte = Mmu::PageTableFromPde(*pPde);\n"
         "\t\t\t__NK_ASSERT_ALWAYS(pPte);\n"
         "\t\t\tpti = SPageTableInfo::FromPtPtr(pPte);\n"
         "\t\t\tpageTableOk = pti->ClaimFine(aBase+((TLinAddr)(pageIndex+1)<<KPageShift),KKernelOsAsid);\n"
         "\t\t\t__NK_ASSERT_ALWAYS(pageTableOk);\n"
         "\t\t\t}\n"
         "#endif\n"
         "\t\t__NK_ASSERT_ALWAYS(pteIndex<(KChunkSize>>KPageShift));")
    return sub1(s, o, n)


@fix("F33", "memmodel/epoc/flexible/mmu/mpdalloc.cpp",
     "The kernel's own page directory (the TTBR1 window) is PageDirectory(KNumOsAsids) under LP64 (xmmu.h, F29); "
     "ASID 0's PD stays the kernel PROCESS's user directory (TTBR0, and the source of the global part). Claim the "
     "whole PD region (with gaps) so the window PD is inside it, and give its pages to the PD memory object too")
def _f33(s):
    o = "KPageDirectoryBase, KPageDirectoryEnd, KPageDirectorySize, EMemoryObjectHardware"
    s = sub1(s, o, "KPageDirectoryBase, KPageDirectoryEnd, LP64_PD_CLAIM, EMemoryObjectHardware")
    o = "\tAssignPages(KKernelOsAsid*(KPageDirectorySize>>KPageShift),KPageDirectorySize>>KPageShift,kernelPd);"
    n = guard(o, o + "\n\tAssignPages(KNumOsAsids*(KPageDirectorySize>>KPageShift),KPageDirectorySize>>KPageShift,"
                     "Mmu::LinearToPhysical((TLinAddr)Mmu::PageDirectory(KNumOsAsids)));")
    s = sub1(s, o, n)
    return ("#if defined(__SYMBIAN_LP64__)\n#define LP64_PD_CLAIM ((KPageDirectoryEnd-KPageDirectoryBase)|1)\n#else\n"
            "#define LP64_PD_CLAIM KPageDirectorySize\n#endif\n") + s


# ---- F23: the per-site truncation fixes (L5 census). Each entry: (file, exact old text, LP64 text, class).
# A line-level guard keeps the ILP32 line verbatim; a line ending in '\' (inside a macro) cannot take an #if, so
# there the replacement is type-neutral (TUintPtr == TUint32 on ILP32). Classes (F23):
#   align  - alignment/low-bit test on an address: TIntPtr/TUintPtr
#   tag    - pointer with tag bits in its low bits: the arithmetic in TUintPtr
#   arg    - an int value carried in a TAny* argument (HAL/Kern::Exec style): (TInt)(TIntPtr), narrowing on purpose
#   arith  - pointer difference/offset done in TInt: TIntPtr/TUintPtr
#   trace  - BTrace words, debug dumps, object-name hex: explicit (TUint32)(TUintPtr) truncation. Lossless for
#            kernel objects by the 4 GB window rule (the low 32 bits ARE the window offset); traces are off (F5/F7)
#   key    - a kernel-object pointer used as an integer key (shared-pool client maps, RPointerArray search): the
#            window offset, lossless and order-preserving by the window rule; the real 64-bit keys are L6 with F4
SITES = [
    ("common/array.cpp", "TInt h=(TInt)iEntries[m];", "TInt h=(TInt)(TIntPtr)iEntries[m];", "key"),
    ("common/array.cpp", "TUint h=(TUint)iEntries[m];", "TUint h=(TUint)(TUintPtr)iEntries[m];", "key"),
    ("common/debugfunction.cpp", "(TUint32)t, (TUint32)p, (TUint32)l);", "(TUint32)(TUintPtr)t, (TUint32)(TUintPtr)p, (TUint32)l);", "trace"),
    ("common/debugfunction.cpp", "r = _ALIGN_UP((TInt)a1, iAlign);", "r = (TInt)_ALIGN_UP((TIntPtr)a1, iAlign);", "arg"),
    ("common/heap_hybrid.cpp", "BTrace::EHeapCorruption, (TUint32)this, (TUint32)P, (TUint32)0)", "BTrace::EHeapCorruption, (TUint32)(TUintPtr)this, (TUint32)(TUintPtr)P, (TUint32)0)", "trace"),
    ("common/heap_hybrid.cpp", "BTraceContextN(BTrace::ETest1, 90, (TUint32)this, 11,", "BTraceContextN(BTrace::ETest1, 90, (TUint32)(TUintPtr)this, 11,", "trace"),
    ("common/heap_hybrid.cpp", "BTrace::EHeapAlloc, (TUint32)this, (TUint32)addr,", "BTrace::EHeapAlloc, (TUint32)(TUintPtr)this, (TUint32)(TUintPtr)addr,", "trace"),
    ("common/heap_hybrid.cpp", "BTrace::EHeapAllocFail, (TUint32)this,", "BTrace::EHeapAllocFail, (TUint32)(TUintPtr)this,", "trace"),
    ("common/heap_hybrid.cpp", "BTrace::EHeapFree, (TUint32)this, (TUint32)__GET_USER_DATA_BFR(aPtr),", "BTrace::EHeapFree, (TUint32)(TUintPtr)this, (TUint32)(TUintPtr)__GET_USER_DATA_BFR(aPtr),", "trace"),
    ("common/heap_hybrid.cpp", "traceData[2] = (TUint32)aPtr;", "traceData[2] = (TUint32)(TUintPtr)aPtr;", "trace"),
    ("common/heap_hybrid.cpp", "BTrace::EHeapReAlloc,(TUint32)this, (TUint32)retval,", "BTrace::EHeapReAlloc,(TUint32)(TUintPtr)this, (TUint32)(TUintPtr)retval,", "trace"),
    ("common/heap_hybrid.cpp", "BTrace::EHeapReAllocFail, (TUint32)this, (TUint32)aPtr,", "BTrace::EHeapReAllocFail, (TUint32)(TUintPtr)this, (TUint32)(TUintPtr)aPtr,", "trace"),
    ("common/heap_hybrid.cpp", "BTraceContextN(BTrace::ETest1, 90, (TUint32)this, 33,", "BTraceContextN(BTrace::ETest1, 90, (TUint32)(TUintPtr)this, 33,", "trace"),
    ("common/mem.cpp", "if (((TInt)pT32&3)==0 && ((TInt)pS32&3)==0)", "if (((TIntPtr)pT32&3)==0 && ((TIntPtr)pS32&3)==0)", "align"),
    ("common/mem.cpp", "if (((TInt)aTrg&3)==0)", "if (((TIntPtr)aTrg&3)==0)", "align"),
    ("kernel/object.cpp", "aName.AppendNumFixedWidth((TInt)this,EHex,8);", "aName.AppendNumFixedWidth((TUint32)(TUintPtr)this,EHex,8);", "trace"),
    ("kernel/object.cpp", "aName.AppendNumFixedWidth((TUint)this,EHex,8);", "aName.AppendNumFixedWidth((TUint32)(TUintPtr)this,EHex,8);", "trace"),
    ("kernel/object.cpp", "TInt(pE)-TInt(pO)", "TInt(TIntPtr(pE)-TIntPtr(pO))", "arith"),
    ("kernel/power.cpp", "iTestMode = (TInt) a1;", "iTestMode = (TInt)(TIntPtr)a1;", "arg"),
    ("kernel/sbtrace.cpp", "if((TUint)oldFilter==1u && !aValue)", "if((TUintPtr)oldFilter==1u && !aValue)", "tag"),
    ("kernel/sbtrace.cpp", "return (TUint)oldFilter>1u ? -1 : (TInt)oldFilter;", "return (TUintPtr)oldFilter>1u ? -1 : (TInt)(TIntPtr)oldFilter;", "tag"),
    ("kernel/sbtrace.cpp", "aGlobalFilter = (TBool)filter;", "aGlobalFilter = (TBool)(TIntPtr)filter;", "tag"),
    ("kernel/sbtrace.cpp", "if((TUint)filter>1u)", "if((TUintPtr)filter>1u)", "tag"),
    ("kernel/sbtrace.cpp", "TUint global = (TUint)iFilter2;", "TUint global = (TUint)(TUintPtr)iFilter2;", "tag"),
    ("kernel/sbtrace.cpp", "? (TBool)oldFilter : oldFilter->Check(aUid);", "? (TBool)(TIntPtr)oldFilter : oldFilter->Check(aUid);", "tag"),
    ("kernel/sbtrace.cpp", "? (TBool)filter : filter->Check(aUid);", "? (TBool)(TIntPtr)filter : filter->Check(aUid);", "tag"),
    ("kernel/sbtrace.cpp", "context = (TUint32)NKern::CurrentThread();", "context = (TUint32)(TUintPtr)NKern::CurrentThread();", "trace"),
    ("kernel/sbtrace.cpp", "TUint32 a3 = aDataSize<=4 ? data[0] : (TUint32)&data;", "TUint32 a3 = aDataSize<=4 ? data[0] : (TUint32)(TUintPtr)&data;", "trace"),
    ("kernel/sbtrace.cpp", "TUint32 dataPtr = (TUint32)&data;", "TUint32 dataPtr = (TUint32)(TUintPtr)&data;", "trace"),
    ("kernel/scodeseg.cpp", "aDes.AppendNumFixedWidth((TUint32)this, EHex, 8);", "aDes.AppendNumFixedWidth((TUint32)(TUintPtr)this, EHex, 8);", "trace"),
    ("kernel/sproperty.cpp", "(TInt)(aSubs->iProcess) & TPropertySubsRequest::KScheduledForCompletion", "(TIntPtr)(aSubs->iProcess) & TPropertySubsRequest::KScheduledForCompletion", "tag"),
    ("kernel/sproperty.cpp", "(DProcess*)((TInt)aSubs->iProcess & ~TPropertySubsRequest::KProcessPtrMask)", "(DProcess*)((TIntPtr)aSubs->iProcess & ~(TIntPtr)TPropertySubsRequest::KProcessPtrMask)", "tag"),
    ("kernel/sproperty.cpp", "(DProcess*)((TInt)aSubs->iProcess | TPropertySubsRequest::KScheduledForCompletion)", "(DProcess*)((TIntPtr)aSubs->iProcess | TPropertySubsRequest::KScheduledForCompletion)", "tag"),
    ("kernel/sutils.cpp", "aDes.AppendNumFixedWidth((TUint)pM,EHex,8);", "aDes.AppendNumFixedWidth((TUint32)(TUintPtr)pM,EHex,8);", "trace"),
    ("kernel/sutils.cpp", "aDes.AppendNumFixedWidth((TUint)pS,EHex,8);", "aDes.AppendNumFixedWidth((TUint32)(TUintPtr)pS,EHex,8);", "trace"),
    ("kernel/sutils.cpp", "aDes.AppendNumFixedWidth((TUint)pN,EHex,8);", "aDes.AppendNumFixedWidth((TUint32)(TUintPtr)pN,EHex,8);", "trace"),
    ("kernel/sutils.cpp", "aDes.AppendNumFixedWidth((TUint)pG,EHex,8);", "aDes.AppendNumFixedWidth((TUint32)(TUintPtr)pG,EHex,8);", "trace"),
    ("kernel/sutils.cpp", "TInt64 offset = (TInt)a1;", "TInt64 offset = (TInt)(TIntPtr)a1;", "arg"),
    ("kernel/sutils.cpp", "TInt timeout = (TInt)a1;", "TInt timeout = (TInt)(TIntPtr)a1;", "arg"),
    ("kernel/sutils.cpp", "TUint32 cpuId = (TUint32)a1;", "TUint32 cpuId = (TUint32)(TUintPtr)a1;", "arg"),
    ("kernel/sutils.cpp", "TInt n = (TInt)a1;", "TInt n = (TInt)(TIntPtr)a1;", "arg"),
    ("kernel/sutils.cpp", "TUint32 r=(TUint32(aPtr)-TUint32(K::HeapInfo.iBase))>>2;", "TUint32 r=TUint32((TUintPtr(aPtr)-TUintPtr(K::HeapInfo.iBase))>>2);", "arith"),
    ("kernel/sutils.cpp", "return (const TAny*)(TUint32(K::HeapInfo.iBase)+(aCPtr<<2));", "return (const TAny*)(TUintPtr(K::HeapInfo.iBase)+(TUintPtr(aCPtr)<<2));", "arith"),
    ("kernel/sutils.cpp", "if (!pS || (TInt(pS)&3)!=0)", "if (!pS || (TIntPtr(pS)&3)!=0)", "align"),
    ("kernel/sshbuf.cpp", "Find(reinterpret_cast<TUint>(aProcess))", "Find(KPack32(aProcess))", "kobj"),
    ("kernel/sshbuf.cpp", "Find(reinterpret_cast<TUint>(pP))", "Find(KPack32(pP))", "kobj"),
    ("memmodel/epoc/flexible/mshbuf.cpp", "Find(reinterpret_cast<TUint>(aProcess))", "Find(KPack32(aProcess))", "kobj"),
    ("memmodel/epoc/flexible/mshbuf.cpp", "Add(reinterpret_cast<TUint>(aProcess), client)", "Add(KPack32(aProcess), client)", "kobj"),
    ("memmodel/epoc/flexible/mshbuf.cpp", "Remove(reinterpret_cast<TUint>(aProcess))", "Remove(KPack32(aProcess))", "kobj"),
    ("memmodel/epoc/flexible/mmu/mcodepaging.cpp", "TInt drive = (TInt)aArg1;", "TInt drive = (TInt)(TIntPtr)aArg1;", "arg"),
    ("memmodel/epoc/flexible/mmu/mmu.cpp", "(DMemModelThread*)((TInt)next-_FOFF(DMemModelThread,iAliasLink))", "(DMemModelThread*)((TIntPtr)next-_FOFF(DMemModelThread,iAliasLink))", "arith"),
    ("memmodel/epoc/flexible/mmu/mpager.cpp", "if(((TUint)pi&(0xf<<KPageInfoShift))==0)", "if(((TUintPtr)pi&(0xf<<KPageInfoShift))==0)", "align"),
    ("memmodel/epoc/flexible/mmu/mpager.cpp", "TUint min = TUint(a1)>>KPageShift;", "TUint min = TUint(TUintPtr(a1))>>KPageShift;", "arg"),
    ("memmodel/epoc/flexible/mmu/mpager.cpp", "if(TUint(a1)&KPageMask)", "if(TUintPtr(a1)&KPageMask)", "arg"),
    ("memmodel/epoc/flexible/mmu/mpager.cpp", "TUint max = TUint(a2)>>KPageShift;", "TUint max = TUint(TUintPtr(a2))>>KPageShift;", "arg"),
    ("memmodel/epoc/flexible/mmu/mpager.cpp", "if(TUint(a2)&KPageMask)", "if(TUintPtr(a2)&KPageMask)", "arg"),
    ("memmodel/epoc/flexible/mmu/mpager.cpp", "SetThresholds((TUint)a1, (TUint)a2);", "SetThresholds((TUint)(TUintPtr)a1, (TUint)(TUintPtr)a2);", "arg"),
    ("memmodel/epoc/flexible/mmu/mpager.cpp", "if ((TUint)a1 > 1)", "if ((TUintPtr)a1 > 1)", "arg"),
    ("memmodel/epoc/flexible/mmu/mpager.cpp", "SetUsePhysicalAccess((TBool)a1);", "SetUsePhysicalAccess((TBool)(TIntPtr)a1);", "arg"),
    ("memmodel/epoc/flexible/mmu/mpager.cpp", "return SetDataWriteSize((TUint)a1);", "return SetDataWriteSize((TUint)(TUintPtr)a1);", "arg"),
    ("memmodel/epoc/flexible/mmu/mpagearray.cpp", "return (TBool)Delete(s);", "return Delete(s)!=0;", "arith"),
    ("memmodel/epoc/flexible/mmu/mrom.cpp", "(SRomPageInfo*)((TInt)&romHeader+romHeader.iRomPageIndex)", "(SRomPageInfo*)((TLinAddr)&romHeader+romHeader.iRomPageIndex)", "arith"),
    ("memmodel/epoc/mmubase/ramalloc.cpp", "TUint zoneIndex = (TUint)a1;", "TUint zoneIndex = (TUint)(TUintPtr)a1;", "arg"),
    ("memmodel/epoc/mmubase/ramalloc.cpp", "zone->iId = (TUint)bank;", "zone->iId = (TUint)(TUintPtr)bank;", "trace"),
    ("memmodel/epoc/pcodeseg.cpp", "if ((TInt) iLoaderCookie&1)", "if ((TIntPtr) iLoaderCookie&1)", "tag"),
    ("memmodel/epoc/pcodeseg.cpp", "( ((TInt) iLoaderCookie) & ~1)", "( ((TIntPtr) iLoaderCookie) & ~(TIntPtr)1)", "tag"),
    ("memmodel/epoc/pcodeseg.cpp", "( ((TInt) iLoaderCookie) | 1)", "( ((TIntPtr) iLoaderCookie) | 1)", "tag"),
    ("memmodel/epoc/putils.cpp", "TUint32 x=(TUint32)aFn;", "TUint32 x=(TUint32)(TUintPtr)aFn;", "trace"),
    # kobj: a kernel-object pointer in a 32-bit field -> KPack32 / KUnpack32 (the window offset; decided 2026-11-16)
    ("kernel/sipc.cpp", "iHandle = (TInt)&a;", "iHandle = (TInt)KPack32(&a);", "kobj"),
    ("kernel/sipc.cpp", "RMessageK::MessageK((TInt)aMsg);", "RMessageK::MessageK((TInt)KPack32(aMsg));", "kobj"),
    ("kernel/sipc.cpp", "RMessageK& m = *(RMessageK*)aMsgHandle;", "RMessageK& m = *KUnpack32<RMessageK>((TUint32)aMsgHandle);", "kobj"),
    ("kernel/sipc.cpp", "TUint32(lnk.iNext) != ~TUint32(&m)", "TUintPtr(lnk.iNext) != ~TUintPtr(&m)", "kobj"),
    ("kernel/sipc.cpp", "TUint32(lnk.iPrev) != ~TUint32(aThread->iOwningProcess))", "TUintPtr(lnk.iPrev) != ~TUintPtr(aThread->iOwningProcess))", "kobj"),
    ("kernel/objectix.cpp", "slot->iUsed.iObjR = TUint32(aObj) | (aAttr>>31);", "slot->iUsed.iObjR = KPack32(aObj) | (aAttr>>31);", "kobj"),
    ("include/kernel/kern_priv.h", "{ return (DObject*)(aS->iUsed.iObjR & EObjRObjMask); }", "{ return KUnpack32<DObject>(aS->iUsed.iObjR & EObjRObjMask); }", "kobj"),
    ("kernel/sexec.cpp", "= (TInt)pObject | EHandle;", "= (TInt)KPack32(pObject) | EHandle;", "kobj"),
    ("kernel/sexec.cpp", "= (TInt)pBuf | EBinaryData;", "= (TInt)KPack32(pBuf) | EBinaryData;", "kobj"),
    ("kernel/sexec.cpp", "DObject* pObject = (DObject*)(data&~3);", "DObject* pObject = KUnpack32<DObject>(data&~3);", "kobj"),
    ("kernel/sexec.cpp", "HBuf8* p = (HBuf8*)(data&~3);", "HBuf8* p = KUnpack32<HBuf8>(data&~3);", "kobj"),
    ("kernel/sexec.cpp", "const HBuf8* p = (const HBuf8*)(data&~3);", "const HBuf8* p = KUnpack32<const HBuf8>(data&~3);", "kobj"),
    ("kernel/sexec.cpp", "return (TInt)aObj;", "return (TInt)KPack32(aObj);", "kobj"),
    ("memmodel/epoc/flexible/minit.cpp", "iChunkHandle = (TInt)K::HeapInfo.iChunk;", "iChunkHandle = (TInt)KPack32(K::HeapInfo.iChunk);", "kobj"),
    # (x64 X64L.13) the readers of that packed handle: the kernel heap's grow/shrink (heap_hybrid.cpp, __KERNEL_MODE__) --
    # first reached by a >1-page Kern::Alloc (the x86 display's shadow framebuffer), (DChunk*)iChunkHandle = a truncated pointer
    ("common/heap_hybrid.cpp", "TInt r = ((DChunk*)iChunkHandle)->Adjust(iChunkSize + iOffset + sz);", "TInt r = KUnpack32<DChunk>((TUint32)iChunkHandle)->Adjust(iChunkSize + iOffset + sz);", "kobj"),
    ("common/heap_hybrid.cpp", "((DChunk*)iChunkHandle)->Adjust(iChunkSize + iOffset - sz);", "KUnpack32<DChunk>((TUint32)iChunkHandle)->Adjust(iChunkSize + iOffset - sz);", "kobj"),
    ("kernel/scodeseg.cpp", "find.iProcess=(TInt)pP;", "find.iProcess=(TInt)KPack32(pP);", "kobj"),
    ("kernel/scodeseg.cpp", "DProcess* pP = (DProcess*)aFind.iProcess;", "DProcess* pP = KUnpack32<DProcess>((TUint32)aFind.iProcess);", "kobj"),
    # the kernel's data address lives in the K window; TCodeSegCreateInfo::iDataRunAddress (a TUint32 in the user-loader ABI) truncates it: take it from the ROM header (F35)
    ("kernel/sinit.cpp", "TInt kheap_offset = TInt(kern_heap_addr) - TInt(kpinfo.iDataRunAddress);", "TInt kheap_offset = TInt(TLinAddr(kern_heap_addr) - Epoc::RomHeader().iKernDataAddress);", "kobj"),
    ("kernel/sinit.cpp", "pP->iDataBssRunAddress=kpinfo.iDataRunAddress;", "pP->iDataBssRunAddress=Epoc::RomHeader().iKernDataAddress;", "kobj"),
    # kobj decode sites (found by -Wint-to-pointer-cast after the census went clean)
    ("kernel/objectix.cpp", "pO = (DObject*)(objr & EObjRObjMask);", "pO = KUnpack32<DObject>(objr & EObjRObjMask);", "kobj"),
    ("kernel/objectix.cpp", "aObj = (DObject*)(objr & EObjRObjMask);", "aObj = KUnpack32<DObject>(objr & EObjRObjMask);", "kobj"),
    ("kernel/sprocess.cpp", "delete (HBuf8*)(data);", "delete KUnpack32<HBuf8>(data);", "kobj"),
    ("kernel/sprocess.cpp", "((DObject*)data)->Close(NULL);", "KUnpack32<DObject>(data)->Close(NULL);", "kobj"),
    ("memmodel/epoc/flexible/mshbuf.cpp", "pP = (DMemModelProcess*)(entry->iKey);", "pP = KUnpack32<DMemModelProcess>(entry->iKey);", "kobj"),
    # user: a user-window address (low 4 GB, lossless) kept in a TUint
    # (L8: these two once kept the address in a TUint, 'user addresses are in the low 4 GB'; since D4 they are not --
    # both destinations are TLinAddr fields, so the address goes in whole)
    ("kernel/ssharedio.cpp", "iUserAddress = (TUint)iChunk->Base(aUserProcess);", "iUserAddress = (TLinAddr)iChunk->Base(aUserProcess);", "user"),
    ("kernel/sshbuf.cpp", "bs.iBase = reinterpret_cast<TUint>(", "bs.iBase = reinterpret_cast<TLinAddr>(", "user"),
    ("kernel/sthread.cpp", "aCount = (TInt)h[0];", "aCount = (TInt)(TIntPtr)h[0];", "user"),
    ("memmodel/epoc/flexible/mchunk.cpp", "(TPhysAddr)aExtraArg);", "(TPhysAddr)(TUintPtr)aExtraArg);", "arg"),
    ("kernel/sutils.cpp", "iPtr = (TUint32)aDesPtr;", "iPtr = (TUintPtr)aDesPtr;", "widen"),
    ("kernel/scodeseg.cpp", "void ExecHandler::CodeSegReadExportDir(TAny* aHandle, TUint32* aDest)", "void ExecHandler::CodeSegReadExportDir(TAny* aHandle, TLinAddr* aDest)", "decl"),
    ("kernel/scodeseg.cpp", "pS->ReadExportDir(aDest);", "pS->ReadExportDir((TUint32*)aDest);   /* LP64: 8-byte P64Image exports = L6 */", "decl"),
    # euser census (L6, 2026-11-16)
    ("common/array.cpp", "si = (TInt)iEntries[sh];", "si = (TInt)(TIntPtr)iEntries[sh];", "key"),
    ("common/array.cpp", "si = (TInt)iEntries[ss];", "si = (TInt)(TIntPtr)iEntries[ss];", "key"),
    ("common/array.cpp", "TInt(iEntries[jj-1])>TInt(iEntries[jj])", "TInt(TIntPtr(iEntries[jj-1]))>TInt(TIntPtr(iEntries[jj]))", "key"),
    ("common/array.cpp", "TInt(iEntries[jj])<=si", "TInt(TIntPtr(iEntries[jj]))<=si", "key"),
    ("common/des8.cpp", "STD_CLASS::Alloc(_FOFF(HBufC8,iBuf[aMaxLength]))", "STD_CLASS::Alloc(_FOFF(HBufC8,iBuf)+aMaxLength*sizeof(TText8))", "arith"),
    ("common/des8.cpp", "!((ml|(TInt)s0)&1)", "!((ml|(TInt)(TIntPtr)s0)&1)", "align"),
    ("common/des8.cpp", "!((l|ml|(TInt)d)&1)", "!((l|ml|(TInt)(TIntPtr)d)&1)", "align"),
    ("common/heap_hybrid.cpp", "if ( ((TUint32)P & 0x3) ||", "if ( ((TUintPtr)P & 0x3) ||", "align"),
    ("common/heap_hybrid.cpp", "if ( ((TUint32)P &  ((1 << iPageSize)-1)) ||", "if ( ((TUintPtr)P &  ((1 << iPageSize)-1)) ||", "align"),
    ("common/heap_hybrid.cpp", "BTrace::EHeapCorruption, (TUint32)this, (TUint32)P, (TUint32)S)", "BTrace::EHeapCorruption, (TUint32)(TUintPtr)this, (TUint32)(TUintPtr)P, (TUint32)(TUintPtr)S)", "trace"),
    ("common/heap_hybrid.cpp", "BTraceContextN(BTrace::ETest1, 90, (TUint32)this, 0,", "BTraceContextN(BTrace::ETest1, 90, (TUint32)(TUintPtr)this, 0,", "trace"),
    ("common/heap_hybrid.cpp", "BTrace::EHeapCreate,(TUint32)aHeap,", "BTrace::EHeapCreate,(TUint32)(TUintPtr)aHeap,", "trace"),
    ("common/heap_hybrid.cpp", "BTrace::EHeapChunkCreate, (TUint32)aHeap,", "BTrace::EHeapChunkCreate, (TUint32)(TUintPtr)aHeap,", "trace"),
    ("euser/cbase/ub_act.cpp", "if (TUint(owner) > TUint(KLoopNoOwner))", "if (TUintPtr(owner) > TUintPtr(KLoopNoOwner))", "tag"),
    ("euser/cbase/ub_obj.cpp", "TInt(pE)-TInt(pS)-sizeof(", "TInt((TUint8*)pE-(TUint8*)pS)-sizeof(", "arith"),
    ("euser/cbase/ub_obj.cpp", "n.AppendNumFixedWidth((TInt)anObj,EHex,8);", "n.AppendNumFixedWidth((TInt)(TUintPtr)anObj,EHex,8);", "trace"),
    ("euser/epoc/up_utl.cpp", "TUint a = (TUint)aPtr;", "TLinAddr a = (TLinAddr)aPtr;", "user"),  # L8: whole (D4), with F68
    ("euser/us_des.cpp", "aDataPtr = (TUint8*)(((TInt)aDataPtr+alignMask)&~alignMask);", "aDataPtr = (TUint8*)(((TIntPtr)aDataPtr+alignMask)&~(TIntPtr)alignMask);", "align"),
    ("euser/us_htab.cpp", "return Integer((TInt)aPtr);", "return Integer((TInt)(TIntPtr)aPtr);", "key"),
    ("include/slab.h", "return reinterpret_cast<page*>((unsigned(s))&~(PAGESIZE-1));", "return reinterpret_cast<page*>((TUintPtr(s))&~TUintPtr(PAGESIZE-1));", "align"),
    # F89 (round 7): the slab's "used-4" limit is SLABSIZE - sizeof(slabhdr) (1008 << 18 on ILP32). The LP64 header
    # is 32 bytes, so the constant let the last cell run 16 bytes past the slab -- for slab 3 into the next page
    # (uncommitted: the CenRep server's fault). Test: tests/lp64/heapslab
    ("include/slab.h", "#define MAXUSEDM4BITS   0x0fc00000", "#define MAXUSEDM4BITS   ((unsigned)(SLABSIZE - sizeof(slabhdr)) << 18)\t// LP64 F89", "size"),
    ("common/debugfunction.cpp", "(TUint32)(TUintPtr)p, (TUint32)l);", "(TUint32)(TUintPtr)p, (TUint32)(TUintPtr)l);", "trace"),
    ("common/des16.cpp", "STD_CLASS::Alloc(_FOFF(HBufC16,iBuf[aMaxLength]))", "STD_CLASS::Alloc(_FOFF(HBufC16,iBuf)+aMaxLength*sizeof(TText16))", "arith"),
    ("common/des16.cpp", ".Fold((TInt)aConv,", ".Fold((TInt)(TIntPtr)aConv,", "arg"),
    ("euser/us_exec.cpp", "Exec::IMB_Range(aStart,(TUint32)aEnd-(TUint32)aStart);", "Exec::IMB_Range(aStart,(TUint32)((TUintPtr)aEnd-(TUintPtr)aStart));", "arith"),
    ("include/e32cmn.h", "\t((TUint8)(int)(", "\t((TUint8)(TIntPtr)(", "arith"),
]


def _guard_lines(s, old, new):
    """Replace `old` -> `new` on every line containing it, keeping the ILP32 line under #else (or type-neutral when
    the line continues a macro)."""
    lines = s.split("\n")
    out, hit = [], 0
    for k, line in enumerate(lines):
        prev_cont = k > 0 and lines[k - 1].rstrip().endswith(chr(92))
        if old in line:
            hit += 1
            nl = line.replace(old, new)
            if prev_cont or line.rstrip().endswith(chr(92)) or line.lstrip().startswith("*/"):
                out.append(nl)          # inside a macro / closing a comment: no #if possible, type-neutral text
            else:
                out += ["#if defined(__SYMBIAN_LP64__)", nl, "#else", line, "#endif"]
        else:
            out.append(line)
    if not hit:
        raise SystemExit("F23 site not found: %r" % old[:80])
    return "\n".join(out)


def _sites_for(rel):
    def fn(s):
        for f, o, n, c in SITES:
            if f == rel:
                s = _guard_lines(s, o, n)
        return s
    return fn


for _rel in sorted(set(f for f, o, n, c in SITES)):
    fix("F23", _rel, "per-site pointer truncations (the SITES table, classes align/tag/arg/arith/trace/key)")(
        _sites_for(_rel))


@fix("F35", "memmodel/epoc/mmubase/ramalloc.cpp",
     "ZoneFindPages lets TBitMapAllocator::AllocList write TInt bit indices straight into the TPhysAddr page list "
     "((TInt*)aPageList) and reads them back as TPhysAddr: with a 64-bit TPhysAddr two indices share a slot (TBMA "
     "322). Now: under LP64 widen the indices in place, last first, before the loop")
def _f35(s):
    o = "\tTInt got = bmaAll.AllocList(aNumPages, (TInt*)aPageList);\n"
    n = o + ("#if defined(__SYMBIAN_LP64__)\n"
             "\tfor (TInt w = got-1; w >= 0; --w)\n"
             "\t\taPageList[w] = (TPhysAddr)((TInt*)aPageList)[w];\n"
             "#endif\n")
    return sub1(s, o, n)


@fix("F36", "memmodel/epoc/flexible/mmu/mvalloc.cpp",
     "TVirtualSlab's constructor takes the slab base as TUint (its iBase is a TLinAddr): a kernel-window slab "
     "(K+...) lost its top half, so sub-chunk kernel allocations (supervisor stacks) got a low address and "
     "DMemoryMapping::Map refused them (-21). Now: under LP64 TLinAddr")
def _f36(s):
    o = "TVirtualSlab(SDblQue& aHead, TUint aBase, TUint aSlabType)"
    n = "TVirtualSlab(SDblQue& aHead, TLinAddr aBase, TUint aSlabType)"
    assert s.count(o) == 2
    return s.replace(o, n)


@fix("F37", "memmodel/epoc/flexible/mmu/maddressspace.cpp",
     "LP64 kernel window: the kernel section starts at the primary I/O region (K+0, devices mapped at K+PA) and "
     "the bootstrap's RAM linear map with the kernel image follows at K+1 GB (KKernelImageBase). Reserve the image "
     "region next to the I/O region, else the allocator hands it out (supervisor stacks over the kernel text)")
def _f37(s):
    o = "\tr = KernelAddressSpace.AllocateVirtualMemory(addr,size,KPrimaryIOBase,KPrimaryIOEnd-KPrimaryIOBase,0);\n\t__NK_ASSERT_ALWAYS(r==KErrNone);\n"
    n = o + ("#if defined(__SYMBIAN_LP64__)\n"
             "\tr = KernelAddressSpace.AllocateVirtualMemory(addr,size,KKernelImageBase,KKernelDataBase-KKernelImageBase,0);\n"
             "\t__NK_ASSERT_ALWAYS(r==KErrNone);\n"
             "#endif\n")
    return sub1(s, o, n)


@fix("F38", "memmodel/epoc/flexible/mmu/mvalloc.cpp",
     "RVirtualAllocator::Alloc turns the slab index into an address with iBase+(r<<KVirtualAllocSlabShift), r a "
     "TInt: past 2 GB into a region the shift overflows and the offset sign-extends (a 3.7 GB kernel section gave "
     "K-2 GB). Now: under LP64 the index is widened to TLinAddr first (a region > 2 GB is the same bug on ILP32: "
     "a TUint cast serves there)")
def _f38(s):
    o = "\t\t\taAddr = iBase+(r<<KVirtualAllocSlabShift);"
    return sub1(s, o, guard(o, "\t\t\taAddr = iBase+((TLinAddr)r<<KVirtualAllocSlabShift);"))


# F39 (REMOVED in L6 slice 4): the L5 stand-in that skipped the ROM memory object while the ROM was the kernel image
# in the K window. The ROM now lives at KRomLinearBase (user window, D4) and takes the normal mrom.cpp path.


@fix("F40", "include/e32ldr_private.h",
     "narrowing audit (clang -Wshorten-64-to-32): TCodeSegCreateInfo keeps every code/data/export/entry address in a "
     "TUint32 (35 hits in pcodeseg/pprocess/putils): a ROM in the K window (the kernel itself; iCodeLoadAddress = "
     "&TRomImageHeader) is truncated. The struct is the loader <-> kernel ABI and both sides are LP64: TLinAddr under "
     "LP64 (ILP32 unchanged)")
def _f40(s):
    for f in ("iEntryPtVeneer", "iFileEntryPoint", "iExportDir", "iCodeLoadAddress", "iCodeRunAddress",
              "iDataLoadAddress", "iDataRunAddress", "iExceptionDescriptor"):
        import re
        m = re.search(r"\tTUint32 %s;[^\n]*" % f, s)
        assert m, f
        old = m.group(0)
        s = sub1(s, old, guard(old, old.replace("TUint32 ", "TLinAddr ", 1)))
    return s


@fix("F41", "memmodel/epoc/flexible/mmu/maddrcont.cpp",
     "narrowing audit: RAddressedContainer::FindIndex's binary search reads each key as TUint32 x = iAddress and "
     "compares it with the full 64-bit address: every K-window key compares low, so the search always ran to the end "
     "(kernel-address containers: the virtual-allocator slabs, mappings). TLinAddr under LP64")
def _f41(s):
    o = "\t\tTUint32 x = list[m].iAddress;"
    return sub1(s, o, guard(o, "\t\tTLinAddr x = list[m].iAddress;"))


@fix("F42", "memmodel/epoc/flexible/mmu/mpagearray.cpp",
     "narrowing audit: the physically-contiguous check keeps the next expected page in a TUint32 (nextPhys): wrong "
     "for RAM above 4 GB. TPhysAddr")
def _f42(s):
    o = "\tTUint32 nextPhys = physStart+KPageSize;"
    return sub1(s, o, guard(o, "\tTPhysAddr nextPhys = physStart+KPageSize;"))


@fix("F43", "include/kernel/kernel.h",
     "narrowing audit: TDesHeader keeps the descriptor data pointer in iData[2] (TUint32): a kernel-side descriptor "
     "(K window) loses its top half. Under LP64 the pointer gets its own TLinAddr member (iData is private to "
     "the class)")
def _f43(s):
    o = "\tTUint32 iData[3];\n\t};"
    s = sub1(s, o, guard("\tTUint32 iData[3];", "\tTUint32 iData[2];\n\tTLinAddr iDataPtr;") + "\n\t};")
    o = "\tiData[2] = aDataPtr;"
    s = sub1(s, o, guard(o, "\tiDataPtr = aDataPtr;"))
    o = "\treturn (TLinAddr)iData[2];"
    return sub1(s, o, guard(o, "\treturn iDataPtr;"))


@fix("F44", "include/kernel/kernboot.h",
     "RAM above 4 GB: SRamBank is TUint32 base/size (a bank above 4 GB or larger than 4 GB cannot be described) and "
     "SSuperPageBase::iTotalRamSize is a TInt (2 GB). Under LP64: TPhysAddr bank fields, TUint64 total "
     "(ILP32 variant: TUint size reaches 4 GB - 4 KB; bases stay 32-bit)")
def _f44(s):
    o = "\tTUint32\tiBase;\t\t\t\t\t\t/**< physical base address of block*/\n\tTUint32 iSize;\t\t\t\t\t\t/**< size of block in bytes*/"
    s = sub1(s, o, guard(o, "\tTPhysAddr iBase;\t\t\t\t\t/**< physical base address of block*/\n\tTPhysAddr iSize;\t\t\t\t\t/**< size of block in bytes*/"))
    o = "\tTInt\t\tiTotalRamSize;\t\t\t\t\t\t\t\t\t\t\t/**< total size of RAM, excluding simulated ROM*/"
    return sub1(s, o, guard(o, "\tTUint64\t\tiTotalRamSize;\t\t\t/**< LP64: 64-bit (RAM above 2 GB) */"))


@fix("F45", "memmodel/epoc/mmubase/ramalloc.cpp",
     "RAM above 4 GB: TotalBankSize / total_ram_size are TUint32, and SetPhysicalRamState takes a TInt size, so "
     "a > 2 GB bank cannot be freed in one call. Under LP64: 64-bit sums, and the boot banks are freed in 1 GB "
     "pieces (ILP32 variant: TUint sums to 4 GB)")
def _f45(s):
    o = "TUint32 TotalBankSize(const SRamBank* aBankList)\n\t{\n\tTUint32 size=0;"
    s = sub1(s, o, "#if defined(__SYMBIAN_LP64__)\nTPhysAddr TotalBankSize(const SRamBank* aBankList)\n\t{\n\tTPhysAddr size=0;\n#else\n" + o + "\n#endif")
    o = "\tTUint32 total_ram_size=TotalBankSize(aInfo.iBanks);"
    s = sub1(s, o, guard(o, "\tTPhysAddr total_ram_size=TotalBankSize(aInfo.iBanks);"))
    o = "\t\tSetPhysicalRamState(bank->iBase, bank->iSize, ETrue, EPageUnknown);"
    n = ("\t\tfor (TPhysAddr off = 0; off < bank->iSize; off += 0x40000000u)\n"
         "\t\t\tSetPhysicalRamState(bank->iBase + off, (TInt)Min(bank->iSize - off, (TPhysAddr)0x40000000u), ETrue, EPageUnknown);")
    return sub1(s, o, guard(o, n))


@fix("F46", "memmodel/epoc/flexible/mmu/mmu.cpp",
     "RAM above 4 GB: Init2Common's bank walks copy SRamBank into TUint32 base/size; Init2FinalCommon pins free RAM "
     "below 2 GB (allocates EPageFixed pages until < 2 GB are free) and clamps iTotalRamSize (a phone's 2 GB "
     "limit). Under LP64: TPhysAddr locals, no pinning, no clamp; K::MaxFreeRam (a TInt, user HAL, L6) saturates "
     "(ILP32 variant: TUint sizes and pinning at 4 GB)")
def _f46(s):
    for o in ("\t\tTUint32 base = bank->iBase;\n\t\tTUint32 size = bank->iSize;",):
        assert s.count(o) == 2
        s = s.replace(o, guard(o, "\t\tTPhysAddr base = bank->iBase;\n\t\tTPhysAddr size = bank->iSize;"))
    o = "\t// Reduce free memory to <2GB...\n"
    s = sub1(s, o, "#if !defined(__SYMBIAN_LP64__)\n" + o)
    o = "\t\tTheSuperPage().iTotalRamSize = 0x80000000-KPageSize;\n"
    s = sub1(s, o, o + "#endif\n")
    o = "__ASSERT_COMPILE((KPageInfoLinearEnd-KPageInfoLinearBase)/sizeof(SPageInfo)==(1<<(32-KPageShift)));"
    s = sub1(s, o, guard(o, "__ASSERT_COMPILE((KPageInfoLinearEnd-KPageInfoLinearBase)/sizeof(SPageInfo)>=(1<<(32-KPageShift))); // LP64: the window covers > 4 GB of RAM"))
    o = "\tK::MaxFreeRam = maxFreePages*KPageSize;"
    return sub1(s, o, guard(o, "\tK::MaxFreeRam = maxFreePages>(TUint)(KMaxTInt>>KPageShift) ? KMaxTInt : (TInt)(maxFreePages*KPageSize);"))


@fix("F47", "memmodel/epoc/flexible/mmu/mmu.h",
     "narrowing audit, RAM above 4 GB: SPageInfo::iPagingManagerData is a TUint32 holding a page-array entry "
     "(physical address | flags) across a page-in. Under LP64: TPhysAddr (SPageInfo stays 64 bytes)")
def _f47(s):
    o = "\tTUint32 iPagingManagerData;"
    s = sub1(s, o, guard(o, "\tTPhysAddr iPagingManagerData;"))
    # keep 64 bytes: iIndex moves into the padding after the four TUint8 fields
    o = "\tTUint32 iIndex;\n"
    s = sub1(s, o, "#if !defined(__SYMBIAN_LP64__)\n" + o + "#endif\n")
    o = "\tTUint8 iFlags2;\n"
    s = sub1(s, o, o + "#if defined(__SYMBIAN_LP64__)\n\tTUint32 iIndex;\n#endif\n")
    o = "\tvoid SetPagingManagerData(TUint32 aPagingManagerData)"
    s = sub1(s, o, guard(o, "\tvoid SetPagingManagerData(TPhysAddr aPagingManagerData)"))
    o = "\tTUint32 PagingManagerData()"
    return sub1(s, o, guard(o, "\tTPhysAddr PagingManagerData()"))


@fix("F48", "include/kernel/kern_priv.h",
     "narrowing audit: DSharedIoBuffer::DoCreate takes the physical address as TUint32 (New takes a TPhysAddr). "
     "TPhysAddr")
def _f48(s):
    o = "\tTInt DoCreate(TUint32 aPhysAddr, TUint32 aSize, TUint aAttribs);"
    return sub1(s, o, "\tTInt DoCreate(TPhysAddr aPhysAddr, TUint32 aSize, TUint aAttribs);")


@fix("F48b", "kernel/ssharedio.cpp", "F48's definition")
def _f48b(s):
    return sub1(s, "TInt DSharedIoBuffer::DoCreate(TUint32 aPhysAddr, TUint32 aSize, TUint aAttribs)",
                "TInt DSharedIoBuffer::DoCreate(TPhysAddr aPhysAddr, TUint32 aSize, TUint aAttribs)")


@fix("F49", "memmodel/epoc/mmubase/ramalloc.cpp",
     "RAM above 4 GB: zone page offsets (TInt offset/ix, TUint32 runStart) are shifted by KPageShift in 32 bits, so "
     "an offset 2 GB or more into a zone overflows (SetPhysicalRamState returned KErrArgument for the RAM above "
     "PA 0xC0400000; free RAM stopped at 1.9 GB). Under LP64 widen before the shift (ILP32 variant: a TUint cast "
     "serves up to 4 GB zones); FreeRamInBytes (TInt) saturates")
def _f49(s):
    import re
    assert s.count("	TUint32 pageMask = KPageSize-1;") == 2
    s = s.replace("	TUint32 pageMask = KPageSize-1;", "	TPhysAddr pageMask = KPageSize-1;	// LP64: ~pageMask must not clear PA bits 32+")
    s, n = re.subn(r"\((offset|ix|runStart) << KPageShift\)", r"((TPhysAddr)\1 << KPageShift)", s)
    assert n >= 5, n
    o = "\treturn iTotalFreeRamPages<<KPageShift;"
    return sub1(s, o, guard(o, "\treturn iTotalFreeRamPages>(TUint)(KMaxTInt>>KPageShift) ? KMaxTInt : (TInt)(iTotalFreeRamPages<<KPageShift);"))


@fix("F50", "include/e32std.h",
     "euser census (L6): TLex8/TLex16 declare Val(TInt32&) and an inline Val(TInt&) (same for TUint32/TUint): one "
     "type under LP64 (TInt32 = int). Under LP64 the inline TInt/TUint forms go and Val(TUint32&,TRadix) takes the "
     "inline form's EDecimal default (the exported signatures are unchanged)")
def _f50(s):
    o = "\tinline TInt Val(TInt& aVal);\n"
    assert s.count(o) == 2
    s = s.replace(o, "#if !defined(__SYMBIAN_LP64__)\n" + o + "#endif\n")
    o = "\tinline TInt Val(TUint& aVal,TRadix aRadix=EDecimal);\n"
    assert s.count(o) == 2
    s = s.replace(o, "#if !defined(__SYMBIAN_LP64__)\n" + o + "#endif\n")
    o = "\tIMPORT_C TInt Val(TUint32& aVal,TRadix aRadix);\n"
    assert s.count(o) == 2
    return s.replace(o, guard(o.rstrip("\n"), "\tIMPORT_C TInt Val(TUint32& aVal,TRadix aRadix=EDecimal);") + "\n")


@fix("F50b", "include/e32std.inl", "F50's inline definitions")
def _f50b(s):
    import re
    s, n = re.subn(r"(inline TInt TLex(?:8|16)::Val\((?:TInt|TUint) &aVal(?:,TRadix aRadix)?\)\n/\*\*.*?\*/\n\t\{[^\n]*\}\n)",
                   r"#if !defined(__SYMBIAN_LP64__)\n\1#endif\n", s, flags=re.S)
    assert n == 4, n
    return s


@fix("F51", "euser/us_decode.cpp",
     "euser census: TBitInput::Set keeps the input pointer in a TUint to split it into a word address and a bit "
     "offset. TUintPtr")
def _f51(s):
    o = "\tTUint p=(TUint)aPtr;"
    return sub1(s, o, "\tTUintPtr p=(TUintPtr)aPtr;")


@fix("F52", "euser/epoc/up_std.h",
     "euser census: MODULE_HANDLE is the DLL entry point's address as a TInt (a user-window code address, < 4 GB "
     "under LP64: lossless). Explicit (TInt)(TUintPtr), D-decision 'explicit user casts'")
def _f52(s):
    return sub1(s, "#define MODULE_HANDLE ((TInt)_E32Dll)", "#define MODULE_HANDLE ((TInt)(TUintPtr)_E32Dll)")


@fix("F53", "include/e32hashtab.h",
     "euser census: RHashTableBase::Defaults is specialised for TInt and TInt32 (and TUint/TUint32, pointers too): "
     "one type under LP64 (TInt32 = int). Under LP64 the TInt32/TUint32 specialisations go")
def _f53(s):
    import re
    s, n = re.subn(r"(/\*\*\n@internalComponent\n\*/\nTEMPLATE_SPECIALIZATION class RHashTableBase::Defaults<(?:TInt32|TUint32)\*?, "
                   r"RHashTableBase::EDefaultSpecifier_Normal>\n.*?::Id\(\)\n\t\{[^\n]*\}\n)",
                   r"#if !defined(__SYMBIAN_LP64__)\n\1#endif\n", s, flags=re.S)
    assert n == 4, n
    return s


@fix("F54", "include/e32std.inl",
     "euser census: Mem::Compare is inline unless GCC32 && __MARM__, but common/mem.cpp exports it for every GCC32 "
     "user build: arm64 (GCC32, not MARM) is the exporting case")
def _f54(s):
    o = "#if !(defined(__GCC32__) && defined(__MARM__))\ninline TInt Mem::Compare("
    return sub1(s, o, "#if !(defined(__GCC32__) && (defined(__MARM__) || defined(__CPU_ARM64)))\ninline TInt Mem::Compare(")


F55_LP64_MANAGER = r'''
// LP64 (AArch64, F55): the AAPCS64 va_list is a struct (general + FP register save areas and the stack); an argument
// is reachable only through va_arg with its type class, never as "a pointer into an argument array". Each format
// directive keeps a va_list copy positioned at its first argument; a parameter is fetched by copying that list and
// doing one va_arg per preceding parameter of the directive. Parameter info (5 bits): size (bits 2-4), bit 0 = 8-byte
// aligned, bit 1 = floating point (TReal goes in the FP registers).
static void Lp64VaFetch(VA_LIST& aAp, TInt aInfo, TAny* aTarget)
	{
	const TInt size=aInfo&0x1C;
	if (aInfo&2)
		{ TReal v=__builtin_va_arg(aAp,TReal); if (aTarget) Mem::Copy(aTarget,&v,sizeof(v)); }
	else if (size<=4)
		{ TInt v=__builtin_va_arg(aAp,TInt); if (aTarget) Mem::Copy(aTarget,&v,sizeof(v)); }
	else if (size==8)
		{ TInt64 v=__builtin_va_arg(aAp,TInt64); if (aTarget) Mem::Copy(aTarget,&v,sizeof(v)); }
	else
		{ struct S12 { TUint32 iW[3]; }; S12 v=__builtin_va_arg(aAp,S12); if (aTarget) Mem::Copy(aTarget,&v,12); }
	}

static inline TInt Lp64ParamInfo(TUint aSizes, TInt aIndex)
	{
	return (aSizes>>(aIndex*5))&0x1F;
	}

TInt TParameterManager::PrepareToExtractNextParameter(VA_LIST aList)
	{
	const TInt n=iNumberOfFormatDirectives;
	if (n==0)
		{
		__builtin_va_copy(iLists[0],aList);
		iListValid[0]=1;
		return KErrNone;
		}
	const TInt previous=n-1;
	if (!iListValid[previous] || !FormatDirectiveIsSet(previous))
		return KErrNotReady;
	__builtin_va_copy(iLists[n],iLists[previous]);
	const TFormatDirective& fd=iFormatDirectives[previous];
	for (TInt i=0; i<fd.NumberOfParameters(); ++i)
		Lp64VaFetch(iLists[n],Lp64ParamInfo(fd.iSizesOfParametersInBytes,i),NULL);
	iListValid[n]=1;
	return KErrNone;
	}

void TParameterManager::PrepareToExtractParameters(VA_LIST aList)
	{
	VA_LIST cur;
	__builtin_va_copy(cur,aList);
	for (TInt i=0; i<iNumberOfFormatDirectives; ++i)
		{
		__ASSERT_ALWAYS(FormatDirectiveIsSet(i), Panic(EFormatDirectiveNotYetSet));
		__builtin_va_copy(iLists[i],cur);
		iListValid[i]=1;
		const TFormatDirective& fd=iFormatDirectives[i];
		for (TInt j=0; j<fd.NumberOfParameters(); ++j)
			Lp64VaFetch(cur,Lp64ParamInfo(fd.iSizesOfParametersInBytes,j),NULL);
		}
	__builtin_va_end(cur);
	}

TInt TParameterManager::ExtractParameter(TAny* aTarget, TInt aSizeOfParameterInBytes, TInt aFormatDirectiveIndex, TInt aParameterIndexWithinFormatDirective, const TFormatDirective* aNextFormatDirective)
	{
	__ASSERT_DEBUG(aFormatDirectiveIndex<EMaximumNumberOfFormatDirectives, Panic(EFormatDirectiveIndexOutOfRange));
	const TFormatDirective* formatDirective=NULL;
	if (aFormatDirectiveIndex<iNumberOfFormatDirectives)
		{
		if (!FormatDirectiveIsSet(aFormatDirectiveIndex))
			return KErrNotReady;
		formatDirective=&iFormatDirectives[aFormatDirectiveIndex];
		}
	else
		{
		if (aFormatDirectiveIndex>iNumberOfFormatDirectives)
			return KErrNotReady;
		formatDirective=aNextFormatDirective;
		}
	(void)aSizeOfParameterInBytes;
	if (!iListValid[aFormatDirectiveIndex])
		return KErrNotReady;
	VA_LIST ap;
	__builtin_va_copy(ap,iLists[aFormatDirectiveIndex]);
	for (TInt j=0; j<aParameterIndexWithinFormatDirective; ++j)
		Lp64VaFetch(ap,Lp64ParamInfo(formatDirective->iSizesOfParametersInBytes,j),NULL);
	Lp64VaFetch(ap,Lp64ParamInfo(formatDirective->iSizesOfParametersInBytes,aParameterIndexWithinFormatDirective),aTarget);
	__builtin_va_end(ap);
	return KErrNone;
	}
'''


@fix("F55", "euser/us_des.cpp",
     "L6: TParameterManager walks the VA_LIST as a pointer into an argument array (EABI-style: the first word of the "
     "va_list). The AAPCS64 va_list is a struct and register arguments are not in memory. Under LP64: one va_list "
     "copy per format directive plus one va_arg per parameter, with a floating-point class bit for TReal")
def _f55(s):
    a = s.index("TInt TParameterManager::PrepareToExtractNextParameter(VA_LIST aList)\n")
    end = "\tMem::Copy(aTarget, dataPointer, aSizeOfParameterInBytes);\n\treturn KErrNone;\n\t}\n"
    b = s.index(end, a) + len(end)
    s = s[:a] + "#if !defined(__SYMBIAN_LP64__)\n" + s[a:b] + "#else\n" + F55_LP64_MANAGER + "#endif\n" + s[b:]
    o = "\tTFixedArray<const TUint8*, EMaximumNumberOfFormatDirectives> iFormatDirectiveDataPointers;\n"
    s = sub1(s, o, guard(o.rstrip("\n"), "\tVA_LIST iLists[EMaximumNumberOfFormatDirectives];\n"
                         "\tTUint8 iListValid[EMaximumNumberOfFormatDirectives];") + "\n")
    o = "\t\tiFormatDirectiveDataPointers[i]=NULL;\n"
    s = sub1(s, o, guard(o.rstrip("\n"), "\t\tiListValid[i]=0;") + "\n")
    o = "\tswitch(aParameterAlignment)\n"
    s = sub1(s, o, "#if defined(__SYMBIAN_LP64__)\n\tif (aParameterAlignment&0x100)\n\t\t{\n"
                   "\t\taSizeOfParameterInBytes|=2;\t// floating-point class (F55)\n"
                   "\t\taParameterAlignment&=0xFF;\n\t\t}\n#endif\n" + o)
    import re
    s, n = re.subn(r"sizeof\(TReal\), KAlignTReal\)", "sizeof(TReal), KAlignTReal|LP64_FP_CLASS)", s)
    assert n == 3, n
    return "#if defined(__SYMBIAN_LP64__)\n#define LP64_FP_CLASS 0x100\n#else\n#define LP64_FP_CLASS 0\n#endif\n" + s


@fix("F57", "memmodel/epoc/flexible/mmu/mm.cpp",
     "MM::MemoryNew carries a custom memory manager (mptalloc.cpp: &ThePageTableMemoryManager) in the TMemoryObjectType "
     "enum (32 bits): the pointer lost its top half and the call went to the low address. Masked until L6 by the "
     "bootstrap's TTBR0 identity map (the low 32 bits of a kernel-image address ARE its physical address); found when "
     "TTBR0 switched to ASID 0's page directory. Now: the window rule (F8) rebuilds the kernel-window address")
def _f57(s):
    o = "		manager = (DMemoryManager*)aType;"
    return sub1(s, o, guard(o, "		manager = (DMemoryManager*)(KLp64KernelVaBase|(TUint32)aType);"))


@fix("F58", "include/e32rom.h",
     "TRomEntry::iAddressLin and TRomImageHeader::iEntryPoint/iCodeAddress/iDataAddress/iExportDir are TUint32: every "
     "ROM image and entry address in the K window was truncated (assignments narrow silently). Masked by the "
     "bootstrap identity TTBR0 (the low half of an image VA is its PA); found when it was dropped (P::CreateVariant). "
     "ROM v64: TLinAddr (rombuild's v64 writer uses the same layout). iHcrFileAddress stays (fixed-size TRomHeader, "
     "no HCR on this port)")
def _f58(s):
    for f in ("iAddressLin", "iEntryPoint", "iCodeAddress", "iDataAddress", "iExportDir"):
        o = "	TUint32 %s;" % f
        s = sub1(s, o, guard(o, "	TLinAddr %s;" % f))
    return s


@fix("F59", "memmodel/epoc/flexible/mmu/mcleanup.cpp",
     "TMemoryCleanup::Add enqueues CleanupDfc before TMemoryCleanup::Init2 gave it a queue. Our PD-region claim "
     "(F33: 257 PDs with gaps) releases empty page-array segments during PageDirectoryAllocator::Init2, so a cleanup "
     "is queued that early; TDfc::DoEnque then reads NULL->iThread. Masked by the identity TTBR0 (PA 0 = zeros: a "
     "'free' spin lock at 0x38); found when it was dropped (spin in NSchedulable::AcqSLock). Now: Add only links the "
     "item until Init2 has set the queue; Init2 enqueues the DFC if items wait")
def _f59(s):
    return _f59_body(s)


@fix("F60", "memmodel/epoc/flexible/mmu/mpdalloc.cpp",
     "decision D4: the LP64 user window is [4 GB, 8 GB) (mmboot.h KUserWindowBase), and a user PD is indexed by the "
     "window offset (xmmu.h). The PD allocator turns a PDE offset into an address and the global part's start into a "
     "PDE offset assuming the window starts at 0: add / subtract KUserWindowBase")
def _f60(s):
    o = "\tTLinAddr addr = (TLinAddr(aPde)&KPageDirectoryMask)*(KChunkSize/sizeof(TPde));"
    s = sub1(s, o, guard(o, o[:-1] + "+KUserWindowBase;"))
    o = "\t\t\tconst TUint globalOffset = (KGlobalMemoryBase>>KChunkShift)*sizeof(TPde); // start of global part"
    return sub1(s, o, guard(o, "\t\t\tconst TUint globalOffset = ((KGlobalMemoryBase-KUserWindowBase)>>KChunkShift)*sizeof(TPde);"))


@fix("F61", "memmodel/epoc/flexible/mmu/mmu.cpp",
     "after F29: the bootstrap also maps the ROM (L6, D4: at KRomLinearBase in the user window) through a page "
     "table in ASID 0's directory, the global part every process copies. Mmu::Init2Common's inventory walks one PD; "
     "walk the kernel window PD and then ASID 0's, or the ROM's page table stays 'free' and is handed out again")
def _f61(s):
    o = "\tTPde* pd = Mmu::PageDirectory(KNumOsAsids);\n"
    s = sub1(s, o, "\tTInt lp64Pass = 0;\nlp64_pd_walk:\n\tTPde* pd = Mmu::PageDirectory(lp64Pass ? (TInt)KKernelOsAsid : (TInt)KNumOsAsids);\n")
    o = "\t\t\tpti->Boot(np);\n\t\t\t}\n\t\t}\n\n\tTInt r = K::MutexCreate(iRamAllocatorMutex"
    n = ("\t\t\tpti->Boot(np);\n\t\t\t}\n\t\t}\n#if defined(__SYMBIAN_LP64__)\n\tif(++lp64Pass<2)\n\t\tgoto lp64_pd_walk;\n#endif\n\n"
         "\tTInt r = K::MutexCreate(iRamAllocatorMutex")
    return sub1(s, o, n)


def _f59_body(s):
    # Init2 runs before sinit.cpp creates K::SvMsgQ (SetDfcQ(NULL)) and the queue's thread comes later still: enqueue
    # only once the queue has its thread; items added before stay linked and run with the next Add.
    o = "\t\t__SPIN_UNLOCK_IRQ(CleanupLock);\n\t\tCleanupDfc.Enque();"
    n = ("\t\t__SPIN_UNLOCK_IRQ(CleanupLock);\n#if defined(__SYMBIAN_LP64__)\n"
         "\t\tif(!CleanupDfc.iDfcQ) CleanupDfc.SetDfcQ(K::SvMsgQ);\n"
         "\t\tif(CleanupDfc.iDfcQ && CleanupDfc.iDfcQ->iThread)\n#endif\n"
         "\t\tCleanupDfc.Enque();")
    return sub1(s, o, n)



@fix("F62", "include/e32cmn.h",
     "TTrap::iState is TInt[0x10] = 64 bytes, sized for the ILP32 register sets the ARM/x86 TTrap::Trap saves. "
     "AArch64 saves x19-x30 + sp + d8-d15 = 21 x 8 bytes (euser ua_arm64.cpp). Now: EMaxState 0x30 TInts (192 bytes) "
     "under LP64; ILP32 text unchanged")
def _f62(s):
    return sub1(s, "\tenum {EMaxState=0x10};",
                "#if defined(__SYMBIAN_LP64__)\n\tenum {EMaxState=0x30};\n#else\n\tenum {EMaxState=0x10};\n#endif")



# F95 (round 24): TTrap::Trap is a setjmp (F62: ua_arm64.cpp saves x19-x30 / sp / d8-d15 and User::Leave longjmps
# back), but GCC was not told: on the second return it assumes everything it knew before the call still holds. A
# local set before TRAP and written through a reference inside it reads back the OLD value on the leave path --
# F32's TDrive::FileOpen: `pS=NULL; TRAPD(r, FileOpenL(..., pS))` -> pS still NULL after a leave from
# CMountCB::FileOpenL (file not found), so CheckSubClose never removed the new share: every failed open left its
# handle and CFileShare behind, the file stayed "open", and the next RFs::Replace of it answered KErrInUse
# (CenRep's .cre commits, eiksrvs -14). `returns_twice` = the setjmp contract: no such assumption across it.
@fix("F95", "include/e32cmn.h", "TTrap::Trap returns twice (it is a setjmp)")
def _f95(s):
    return sub1(s, "\tIMPORT_C TInt Trap(TInt& aResult);",
                "#if defined(__SYMBIAN_LP64__)\n\tIMPORT_C TInt Trap(TInt& aResult) __attribute__((returns_twice));\t// LP64 F95\n"
                "#else\n\tIMPORT_C TInt Trap(TInt& aResult);\n#endif")


@fix("F96", "include/e32cmn.inl",
     "SSecureId / SVendorId -> const T*Id& returned a reference to a TEMPORARY ((const TSecureId&)iId builds one through "
     "TSecureId(TUint32)); modern GCC turns that into NULL -> every _LIT_SECURE_ID passed as const TSecureId& was a null "
     "reference (hwrmserver FAR 0 in CHWRMPolicy::AddPolicyClientL(.., KAllPolicySid, ..)). The object itself, as their "
     "operator&() -- the x86 build's toolchain/overlay/e32cmn.inl fix")
def _f96(s):
    s = sub1(s, "inline SSecureId::operator const TSecureId&() const\n\t{ /* coverity[return_local_addr] */ return (const TSecureId&)iId; }",
             "inline SSecureId::operator const TSecureId&() const\n\t{ return *(const TSecureId*)this; }\t// LP64 F96")
    s = sub1(s, "inline SVendorId::operator const TVendorId&() const\n\t{ /* coverity[return_local_addr] */ return (const TVendorId&)iId; }",
             "inline SVendorId::operator const TVendorId&() const\n\t{ return *(const TVendorId*)this; }\t// LP64 F96")
    return s


@fix("F63", "include/e32svr.h",
     "UserSvr::RomHeaderAddress / RomRootDirectoryAddress are declared TUint32 (ILP32: TLinAddr), but the generated "
     "exec layer (exec_user.h, from execs.txt) defines them returning TLinAddr: no declaration matches under LP64. "
     "Now: TLinAddr (identical text under ILP32, where TLinAddr is TUint32)")
def _f63(s):
    s = sub1(s, "IMPORT_C static TUint32 RomHeaderAddress();", "IMPORT_C static TLinAddr RomHeaderAddress();")
    return sub1(s, "IMPORT_C static TUint32 RomRootDirectoryAddress();", "IMPORT_C static TLinAddr RomRootDirectoryAddress();")


@fix("F64", "include/e32ldr_private.h",
     "E32Loader::ReadExportDir(TAny*, TUint32* aDest): the export directory is an array of addresses (the kernel "
     "copies TLinAddr entries, generated exec_user.h declares TLinAddr*). Now: TLinAddr*")
def _f64(s):
    return sub1(s, "IMPORT_C static void ReadExportDir(TAny* aHandle, TUint32* aDest);",
                "IMPORT_C static void ReadExportDir(TAny* aHandle, TLinAddr* aDest);")



@fix("F65", "include/e32btrace.h",
     "BTrace::SExecExtension (the BTrace exec's argument block) carries the trace data POINTER in TUint32 iA3 and the "
     "caller's PC in TUint32 iPc (euser uc_exec.cpp: ext.iA3 = (TUint32)aData). Now: TUintPtr iA3 / iPc under LP64; "
     "iA2 stays 32-bit (a trace word)")
def _f65(s):
    return sub1(s, "\t\tTUint32 iA2;\n\t\tTUint32 iA3;\n\t\tTUint32 iPc;\n",
                "\t\tTUint32 iA2;\n#if defined(__SYMBIAN_LP64__)\n\t\tTUintPtr iA3;\n\t\tTUintPtr iPc;\n#else\n"
                "\t\tTUint32 iA3;\n\t\tTUint32 iPc;\n#endif\n")



@fix("F66", "klib/kdes8.cpp",
     "Kern::KUDesInfo walks a (user) descriptor header in units of TAny* (const TAny** pA; pA+1, pA+2): the ILP32 "
     "layout, where every header word is pointer-sized. Under LP64 TDesC8 is 4 bytes, TDes8 8, and the TPtr/TPtrC "
     "pointer sits at offset 8: a TBuf8's text was read 8 bytes late (L7: RDebug::Printf lost its first 8 characters). "
     "Now: byte offsets (sizeof(TDesC8) / sizeof(TDes8) / the pointer slot), as K::ParseDesHeader does; ILP32 values "
     "unchanged")
def _f66(s):
    o = ("\t\tcase EBufC: p=(const TUint8*)(pA+1); return p;\n"
         "\t\tcase EPtrC: kumemget32(&p,pA+1,sizeof(TAny*)); return p;\n"
         "\t\tcase EPtr: kumemget32(&p,pA+2,sizeof(TAny*)); break;\n"
         "\t\tcase EBuf: p=(const TUint8*)(pA+2); break;\n"
         "\t\tcase EBufCPtr: kumemget32(&p,pA+2,sizeof(TAny*)); p+=sizeof(TDesC8); break;\n")
    n = ("#if defined(__SYMBIAN_LP64__)\n"
         "\t\tcase EBufC: p=(const TUint8*)&aSrc+sizeof(TDesC8); return p;\n"
         "\t\tcase EPtrC: kumemget32(&p,pA+1,sizeof(TAny*)); return p;\t// the pointer slot: offset 8\n"
         "\t\tcase EPtr: kumemget32(&p,(const TUint8*)&aSrc+sizeof(TDes8),sizeof(TAny*)); break;\n"
         "\t\tcase EBuf: p=(const TUint8*)&aSrc+sizeof(TDes8); break;\n"
         "\t\tcase EBufCPtr: kumemget32(&p,(const TUint8*)&aSrc+sizeof(TDes8),sizeof(TAny*)); p+=sizeof(TDesC8); break;\n"
         "#else\n" + o + "#endif\n")
    s = sub1(s, o, n)
    return sub1(s, "\tkumemget32(&aMaxLength,pA+1,sizeof(TInt));",
                "#if defined(__SYMBIAN_LP64__)\n\tkumemget32(&aMaxLength,(const TUint8*)&aSrc+sizeof(TDesC8),sizeof(TInt));\n"
                "#else\n\tkumemget32(&aMaxLength,pA+1,sizeof(TInt));\n#endif")



@fix("F67", "kernel/sthread.cpp",
     "RUserAllocator::GetHandleList reads RAllocator's iHandleCount and iHandles as ONE two-pointer block "
     "(kumemget32(h, &iHandleCount, sizeof(TInt*[2]))): ILP32's adjacent 4-byte fields. Under LP64 iHandleCount is "
     "a 4-byte field at offset 12 and iHandles an 8-byte one at 16, so h[1] got the pointer's high half + the next "
     "field (L7: the exiting thread's heap close read 'handles' at address 1). Now: the two fields read separately")
def _f67(s):
    o = "\tTInt* h[2] = {NULL, NULL};\n\tif (Close())\n\t\tkumemget32(h, &iHandleCount, sizeof(h));\n"
    n = ("\tTInt* h[2] = {NULL, NULL};\n#if defined(__SYMBIAN_LP64__)\n\tif (Close())\n\t\t{\n\t\tTInt c = 0;\n"
         "\t\tkumemget32(&c, &iHandleCount, sizeof(c));\n\t\th[0] = (TInt*)(TIntPtr)c;\n"
         "\t\tkumemget32(&h[1], &iHandles, sizeof(h[1]));\n\t\t}\n#else\n"
         "\tif (Close())\n\t\tkumemget32(h, &iHandleCount, sizeof(h));\n#endif\n")
    return sub1(s, o, n)



@fix("F68", "euser/epoc/up_utl.cpp",
     "UserSvr::IsRomAddress keeps the ROM header / root directory / extension-ROM addresses in TUint (ILP32: the ROM "
     "is in the low 4 GB). Since D4 the ROM is at KRomLinearBase (6 GB): truncated. Now: TLinAddr")
def _f68(s):
    for v in ("main_start = UserSvr::RomHeaderAddress();", "main_end = main_start +", "rda = UserSvr::RomRootDirectoryAddress();",
              "ext_start = rda", "ext_base = ((TExtensionRomHeader*)", "ext_end = ext_start +"):
        s = sub1(s, "TUint " + v, "TLinAddr " + v)
    return s


# F69 (L8, D3): the IPC argument slots are pointer-sized. TIpcArgs::iArgs, RMessage2::iArgs, the kernel's
# RMessageK::TMsgArgs::iArgs and RMessageU2 (the kernel -> user RMessage2 image) become TIntPtr, so a descriptor
# pointer above 4 GB (D4: every user address) survives the trip; the TIpcArgs block the svc dispatcher copies is
# then 5 x 8 bytes (EF_A, xa_exec.cpp), with the flags in the low half of the fifth word.
@fix("F69", "include/e32cmn.h",
     "TIpcArgs::iArgs / RMessage2::iArgs are TInt[4]: a pointer argument (descriptor, TAny*) truncates (D3)")
def _f69h(s):
    s = sub1(s, "    */\n\tTInt iArgs[KMaxMessageArguments];\n\t\n\t/**\n\tThe location where the flag bits",
             "    */\n\tTIntPtr iArgs[KMaxMessageArguments];\t// LP64 (D3, F69): pointer-sized slots\n\t\n\t/**\n\tThe location where the flag bits")
    s = sub1(s, "\tA copy of the message arguments.\n\t*/\n\tTInt iArgs[KMaxMessageArguments];",
             "\tA copy of the message arguments.\n\t*/\n\tTIntPtr iArgs[KMaxMessageArguments];\t// LP64 (D3, F69)")
    s = s.replace("inline static void Assign(TInt&", "inline static void Assign(TIntPtr&")
    return s


@fix("F69", "include/e32cmn.inl",
     "TIpcArgs::Set / Assign store pointers into the (now TIntPtr, F69) slots: F4's link-time marker becomes the cast")
def _f69i(s):
    s = sub1(s, "iArgs[aIndex] = LP64_UNPORTED_PTR_TO_INT(aValue);", "iArgs[aIndex] = (TIntPtr)aValue;")
    s = sub1(s, "aArg = LP64_UNPORTED_PTR_TO_INT(aValue);", "aArg = (TIntPtr)aValue;")
    s = s.replace("inline void TIpcArgs::Assign(TInt&", "inline void TIpcArgs::Assign(TIntPtr&")
    return s


@fix("F69", "include/kernel/kern_priv.h",
     "RMessageK::TMsgArgs::iArgs TInt[4], Arg() TInt, ReadDesHeaders / DSession::Send(Sync) take const TInt* (D3)")
def _f69k(s):
    s = sub1(s, "\t\tTInt\t\tiArgs[KMaxMessageArguments];\t// the arguments themselves",
             "\t\tTIntPtr\t\tiArgs[KMaxMessageArguments];\t// the arguments themselves (LP64: D3, F69)")
    s = sub1(s, "void ReadDesHeaders(const TInt aArgsPtr[KMaxMessageArguments+1]);",
             "void ReadDesHeaders(const TIntPtr aArgsPtr[KMaxMessageArguments+1]);")
    s = sub1(s, "\tinline TInt Arg(TInt aParam) const;", "\tinline TIntPtr Arg(TInt aParam) const;")
    s = sub1(s, "inline TInt RMessageK::Arg(TInt aParam) const", "inline TIntPtr RMessageK::Arg(TInt aParam) const")
    s = s.replace("TInt aFunction, const TInt* aPtr, TRequestStatus* aStatus)", "TInt aFunction, const TIntPtr* aPtr, TRequestStatus* aStatus)")
    return s


@fix("F69", "kernel/sipc.cpp",
     "RMessageU2::iArgs TInt[4]; ReadDesHeaders / DSession::Send(Sync) take const TInt* (D3)")
def _f69s(s):
    s = sub1(s, "\tTInt iFunction;\n\tTInt iArgs[KMaxMessageArguments];", "\tTInt iFunction;\n\tTIntPtr iArgs[KMaxMessageArguments];\t// LP64: D3, F69")
    s = sub1(s, "void RMessageK::TMsgArgs::ReadDesHeaders(const TInt aArgsPtr[KMaxMessageArguments+1])",
             "void RMessageK::TMsgArgs::ReadDesHeaders(const TIntPtr aArgsPtr[KMaxMessageArguments+1])")
    s = s.replace("TInt aFunction, const TInt* aPtr, TRequestStatus* aStatus)", "TInt aFunction, const TIntPtr* aPtr, TRequestStatus* aStatus)")
    s = s.replace("(aHandle, aFunction, (const TInt*)aPtr, aStatus);", "(aHandle, aFunction, (const TIntPtr*)aPtr, aStatus);")
    return s


# F70 (L8): descriptor headers are parsed as 32-bit words (TRawDesHeader iData[3], LengthLookup {4,8,12,8,12}):
# under LP64 the pointer-carrying headers (TPtrC: length + pad + ptr; TPtr / RBuf: length + max + ptr) are 16 bytes
# and the data pointer is words 2-3. The send-side parse kept the low half only: every descriptor IPC to a user
# address above 4 GB (D4: all of them) aliased a truncated address -> KErrBadDescriptor.
LP64_DES_LOOKUP = "static const TUint8 LengthLookup[16]={4,16,16,8,16,0,0,0,0,0,0,0,0,0,0,0};\t// LP64 (F70)"
@fix("F70", "include/kernel/kern_priv.h",
     "TRawDesHeader holds 3 words: an LP64 TPtr/TPtrC/RBuf header is 4 (the pointer is words 2-3)")
def _f70k(s):
    o = "\tTUint32 iData[3];\n\t};\n\n/********************************************\n * Functions defined in kernel layer 1"
    return sub1(s, o, o.replace("TUint32 iData[3];", "TUint32 iData[4];\t// LP64 (F70): 16-byte pointer headers"))


@fix("F70", "kernel/sutils.cpp",
     "USafeReadAndParseDesHeader / ParseDesHeader: 32-bit header words, the pointer = word 1 or 2 (LP64: words 2-3)")
def _f70s(s):
    s = sub1(s, "\tstatic const TUint8 LengthLookup[16]={4,8,12,8,12,0,0,0,0,0,0,0,0,0,0,0};\n\tTRawDesHeader header;",
             "\t" + LP64_DES_LOOKUP + "\n\tTRawDesHeader header;")
    s = sub1(s, "\t\tcase EPtrC:\t\tp=(TLinAddr)aIn[1]; break;\n\t\tcase EPtr:\t\tp=(TLinAddr)aIn[2]; max=(TInt)aIn[1]; break;",
             "\t\tcase EPtrC:\t\tp=(TLinAddr)aIn[2] | ((TLinAddr)aIn[3] << 32); break;\t// LP64 (F70)\n"
             "\t\tcase EPtr:\t\tp=(TLinAddr)aIn[2] | ((TLinAddr)aIn[3] << 32); max=(TInt)aIn[1]; break;")
    s = sub1(s, "\t\tcase EBufCPtr:\tp=(TLinAddr)aIn[2]+sizeof(TDesC); max=(TInt)aIn[1]; break;",
             "\t\tcase EBufCPtr:\tp=((TLinAddr)aIn[2] | ((TLinAddr)aIn[3] << 32))+sizeof(TDesC); max=(TInt)aIn[1]; break;")
    return s


@fix("F70", "memmodel/epoc/flexible/mprocess.cpp",
     "DThread::ReadAndParseDesHeader: 32-bit header lengths, and 12 doubles as the 'first word not read' sentinel "
     "(an LP64 16-byte header reaches 12 after the first word): sentinel 20")
def _f70m(s):
    s = sub1(s, "\tstatic const TUint8 LengthLookup[16]={4,8,12,8,12,0,0,0,0,0,0,0,0,0,0,0};\n\n\tCHECK_PAGING_SAFE;",
             "\t" + LP64_DES_LOOKUP + "\n\n\tCHECK_PAGING_SAFE;")
    s = sub1(s, "\tTInt length = 12;\n\tTInt type = KErrBadDescriptor;", "\tTInt length = 20;\t// LP64 (F70): the sentinel\n\tTInt type = KErrBadDescriptor;")
    s = sub1(s, "TInt l = length == 12 ? sizeof(TUint32) : Min(length, alias_size);", "TInt l = length == 20 ? sizeof(TUint32) : Min(length, alias_size);")
    s = sub1(s, "\t\tif (length == 12)  \n", "\t\tif (length == 20)\n")
    return s


@fix("F71", "include/e32cmn.inl",
     "RPointerArray<T> address-order operations key on (TUint)pointer (F4 left a link error): use the general "
     "TGeneralLinearOrder variants with an address comparator (the array passes the stored pointers themselves)")
def _f71(s):
    if s.count("(TUint)LP64_UNPORTED_PTR_TO_INT(anEntry)") != 12:
        raise SystemExit("F71: expected 12 sites")
    s = s.replace("(TUint)LP64_UNPORTED_PTR_TO_INT(anEntry)", "anEntry, &__Lp64AddressOrder")
    for k in ("FindIsq", "BinarySearch", "InsertIsq"):
        s = s.replace("RPointerArrayBase::%sUnsigned(anEntry, &__Lp64AddressOrder" % k, "RPointerArrayBase::%s(anEntry, &__Lp64AddressOrder" % k)
    # BinarySearch's argument order is (entry, index, order[, mode])
    s = re.sub(r"BinarySearch\(anEntry, &__Lp64AddressOrder,\s*anIndex", "BinarySearch(anEntry, anIndex, &__Lp64AddressOrder", s)
    if "Unsigned(anEntry, &__Lp64" in s or "BinarySearch(anEntry, &__Lp64" in s:
        raise SystemExit("F71: a site left")
    a = s.index("// Class RPointerArray") if "// Class RPointerArray" in s else 0
    return s[:a] + ("#if defined(__SYMBIAN_LP64__)\n/* LP64 (F71): pointer address order */\n"
                    "inline TInt __Lp64AddressOrder(const TAny* a, const TAny* b) { return a < b ? -1 : (a > b ? 1 : 0); }\n"
                    "#endif\n") + s[a:]


@fix("F72", "kernel/sthread.cpp",
     "bring-up (not an LP64 bug): a release kernel faults on a system-critical thread's panic (ESystemThreadPanic) "
     "before any death hook sees it; print the exit first (the KPANIC trace a debug kernel would give)")
def _f72(s):
    s = sub1(s, "void DThread::Exit()", "extern \"C\" void Arm64_DumpUserCaller();\t// LP64 bring-up (F72): xa_exec.cpp\nvoid DThread::Exit()")
    return sub1(s, "\tif (iExitType!=EExitKill && (iFlags & (KThreadFlagSystemPermanent|KThreadFlagSystemCritical)))\n\t\tK::Fault(K::ESystemThreadPanic);",
                "\tif (iExitType!=EExitKill || iExitReason!=KErrNone)\n\t\t{\n\t\tKern::Printf(\"[exit] thread %O exit type %d reason %d %S\",this,iExitType,iExitReason,&iExitCategory);\n"
                "\t\tArm64_DumpUserCaller();\n\t\t}\n"
                "\tif (iExitType!=EExitKill && (iFlags & (KThreadFlagSystemPermanent|KThreadFlagSystemCritical)))\n\t\tK::Fault(K::ESystemThreadPanic);")


@fix("F74", "memmodel/epoc/flexible/mmu/mvalloc.cpp",
     "KVirtualAllocSlabMask is a TUint: aAddr&~KVirtualAllocSlabMask zero-extends ~mask and clears the upper 32 bits "
     "of a user address (NewSlab for the ROM DLL data area at 0x1_7FE0_0000 -> 0x7FE0_0000, 'not in range', -4)")
def _f74(s):
    return sub1(s, "const TUint KVirtualAllocSlabMask = KVirtualAllocSlabSize-1;",
                "const TLinAddr KVirtualAllocSlabMask = KVirtualAllocSlabSize-1;\t// LP64 (F74)")


@fix("F75", "drivers/locmedia/locmedia.cpp",
     "plan L7: the local-drive request reads integer arguments out of TAny* slots as (TInt)a1, and the remote "
     "descriptor address as (TUint32)RemoteDes()")
def _f75(s):
    s = s.replace("(TInt)a1", "(TInt)(TIntPtr)a1").replace("(TInt)a2", "(TInt)(TIntPtr)a2")
    return sub1(s, "(TUint32)RemoteDes()", "(TLinAddr)RemoteDes()")


@fix("F76", "drivers/locmedia/dmasupport.h", "the DMA helper keeps the chunk's physical address in TUint32 (TPhysAddr is 64-bit)")
def _f76(s):
    return sub1(s, "\tTUint32 iPhysAddr;", "\tTPhysAddr iPhysAddr;\t// LP64 (F76)")


@fix("F77", "../generated/exec_user.h",
     "plan L8: the locale's global user data (Exec::Get/SetGlobalUserData) carries the LCharSet POINTERS in TInt: "
     "User::Fold etc. dereferenced a truncated, sign-extended address (ESTART's first folded compare). Now: TIntPtr "
     "values (exec layer, sexec.cpp's store, euser's callers)")
def _f77u(s):
    s = sub1(s, "static TInt GetGlobalUserData(TInt);", "static TIntPtr GetGlobalUserData(TInt);")
    s = sub1(s, "static TInt SetGlobalUserData(TInt, TInt);", "static TInt SetGlobalUserData(TInt, TIntPtr);")
    s = sub1(s, "__EXECDECL__ TInt Exec::GetGlobalUserData(TInt)", "__EXECDECL__ TIntPtr Exec::GetGlobalUserData(TInt)")
    return sub1(s, "__EXECDECL__ TInt Exec::SetGlobalUserData(TInt, TInt)", "__EXECDECL__ TInt Exec::SetGlobalUserData(TInt, TIntPtr)")


@fix("F77", "../generated/exec_kernel.h", "the kernel side of F77")
def _f77k(s):
    s = sub1(s, "static TInt GetGlobalUserData(TInt);", "static TIntPtr GetGlobalUserData(TInt);")
    return sub1(s, "static TInt SetGlobalUserData(TInt, TInt);", "static TInt SetGlobalUserData(TInt, TIntPtr);")


@fix("F77", "kernel/sexec.cpp", "F77: the GlobalUserData store")
def _f77s(s):
    s = sub1(s, "static TInt GlobalUserData[EMaxGlobalUserData] = {0};", "static TIntPtr GlobalUserData[EMaxGlobalUserData] = {0};")
    s = sub1(s, "TInt ExecHandler::GetGlobalUserData(TInt aIndex)", "TIntPtr ExecHandler::GetGlobalUserData(TInt aIndex)")
    return sub1(s, "TInt ExecHandler::SetGlobalUserData(TInt aIndex,TInt aValue)", "TInt ExecHandler::SetGlobalUserData(TInt aIndex,TIntPtr aValue)")


@fix("F77", "euser/us_exec.cpp", "F77: euser's setters")
def _f77e(s):
    s = sub1(s, "(TInt)iDefaultCharSet);", "(TIntPtr)iDefaultCharSet);")	# (the cast-table rows that kept these
    s = sub1(s, "(TInt)iPreferredCharSet);", "(TIntPtr)iPreferredCharSet);")	# truncating are gone)
    return sub1(s, "TInt charSet = (TInt)GetLocaleDefaultCharSet();", "TIntPtr charSet = (TIntPtr)GetLocaleDefaultCharSet();")


@fix("F78", "euser/cbase/ub_cons.cpp",
     "plan L8: Console::NewL calls the console DLL's ordinal 1 through TLibraryFunction (TInt (*)()) and casts the "
     "TInt result to the console object: the pointer comes back truncated. Now: called as TAny* (*)()")
def _f78(s):
    return sub1(s, "iConsole=(CColorConsoleBase*)(iLib.Lookup(1)());",
                "iConsole=(CColorConsoleBase*)(((TAny* (*)())iLib.Lookup(1))());	// LP64 (F78)")


@fix("F79", "include/e32ldr_private.h",
     "G9 (the loader's RAM path): TCodeSegCreateInfo::iCodeDelta / iDataDelta (run address - link base) are TUint32; "
     "a RAM code seg runs above 4 GB. TLinAddr under LP64 (the F40 pattern)")
def _f79(s):
    for f in ("iCodeDelta", "iDataDelta"):
        old = "	TUint32 %s;" % f
        s = sub1(s, old, guard(old, old.replace("TUint32 ", "TLinAddr ", 1)))
    return s


@fix("F80", "drivers/ecomm/d_comm.cpp",
     "plan L8 (ECOMM.LDD): DChannelComm::Request casts the TAny* control arguments a1/a2 to TUint/TInt (signal masks, "
     "buffer length, turnaround time) and compares a1 < 0; under LP64 the casts lose precision. Through TIntPtr")
def _f80(s):
    for old, new in (("TUint set=(TUint)a1;", "TUint set=(TUint)(TIntPtr)a1;"),
                     ("TUint clear=(TUint)a2;", "TUint clear=(TUint)(TIntPtr)a2;"),
                     ("r=SetRxBufferSize((TInt)a1);", "r=SetRxBufferSize((TInt)(TIntPtr)a1);"),
                     ("if (a1<0)", "if ((TIntPtr)a1<0)"),
                     ("iTurnaroundMicroSeconds = (TUint)a1;", "iTurnaroundMicroSeconds = (TUint)(TIntPtr)a1;"),
                     ("TUint newTurnaroundMilliSeconds = (TUint)a1/1000;", "TUint newTurnaroundMilliSeconds = (TUint)(TIntPtr)a1/1000;")):
        s = sub1(s, old, new)
    return s


@fix("F81", "ewsrv/ws_main.cpp",
     "plan L9 (EWSRV): CNotifierSession::iClientId (TInt) = (TInt)this. The id only tells sessions apart (notifier "
     "ownership); the low 32 bits of a heap address above 4 GB still do. Through TIntPtr (a deliberate truncation)")
def _f81(s):
    return sub1(s, "iClientId=(TInt)this;", "iClientId=(TInt)(TIntPtr)this;\t// LP64 F81: an id, not a pointer")


@fix("F82", "drivers/edisp/epoc/generic/wd_generic.cpp",
     "plan L9 (EDISP): CScreenDriverTemplate keeps the screen address in a TInt and reads it through HAL "
     "EDisplayMemoryAddress (a TInt HAL attribute): the framebuffer above 2 GB came out sign-extended "
     "(user data abort at 0xffffffff80800000). LP64: a TLinAddr, read from UserSvr::ScreenInfo (TScreenInfoV01::"
     "iScreenAddress is a TAny*); the HAL attribute stays TInt (API-level, A64_TODO for other HAL readers)")
def _f82(s):
    old = "\tTInt iScreenAddress;"
    s = sub1(s, old, guard(old, "\tTLinAddr iScreenAddress;"))
    old = "\tr = HAL::Get(HAL::EDisplayMemoryAddress,iScreenAddress);"
    new = ("\t{\t// LP64 F82: the 64-bit address from the screen info, not the TInt HAL attribute\n"
           "\tTPckgBuf<TScreenInfoV01> si;\n\tUserSvr::ScreenInfo(si);\n"
           "\tiScreenAddress = (TLinAddr)si().iScreenAddress;\n"
           "\tr = si().iScreenAddressValid ? KErrNone : KErrNotSupported;\n\t}")
    s = sub1(s, old, guard(old, new))
    return sub1(s, "\tiScreenAddress = NULL;", "\tiScreenAddress = 0;")


@fix("F83", "include/e32ktran.h",
     "plan L9 (WSERV capture keys): TCaptureKey::iApp / iHandle and TKeyData::iApp / iHandle carry the window "
     "server's CWsWindowGroup* / CWsCaptureKey* (WSERV casts iApp back to the group, EVENT.CPP). Real pointers -> "
     "TUintPtr / TIntPtr, and the CCaptureKeys handle arguments with them. The RArray key (_FOFF iHandle, a TInt "
     "compare) sees the low 32 bits: unique, every handle object is in WSERV's one heap chunk")
def _f83(s):
    for old, new in (("\tTUint iApp;\n\tTUint iHandle;", "\tTUintPtr iApp;\n\tTUintPtr iHandle;"),
                     ("\tTInt  iApp;\n\tTInt  iHandle;", "\tTIntPtr iApp;\n\tTIntPtr iHandle;"),
                     ("	IMPORT_C void SetCaptureKey(TUint32 aHandle, const TCaptureKey &aCaptureKey);",
                      "	IMPORT_C void SetCaptureKey(TUintPtr aHandle, const TCaptureKey &aCaptureKey);"),
                     ("	IMPORT_C void SetCaptureKey(TUint32 aHandle, const TCaptureKey &aCaptureKey, TUint8 aPriority);",
                      "	IMPORT_C void SetCaptureKey(TUintPtr aHandle, const TCaptureKey &aCaptureKey, TUint8 aPriority);"),
                     ("	IMPORT_C void CancelCaptureKey(TUint32 aHandle);", "	IMPORT_C void CancelCaptureKey(TUintPtr aHandle);"),
                     ("	IMPORT_C void CancelAllCaptureKeys(TUint32 aApp);", "	IMPORT_C void CancelAllCaptureKeys(TUintPtr aApp);")):
        s = sub1(s, old, guard(old, new))
    return s


@fix("F83", "ewsrv/ky_capt.cpp", "CCaptureKeys handle arguments: TUintPtr (F83, e32ktran.h)")
def _f83b(s):
    for old in ("EXPORT_C void CCaptureKeys::SetCaptureKey(TUint32 aHandle, const TCaptureKey& aCaptureKey)\n",
                "EXPORT_C void CCaptureKeys::SetCaptureKey(TUint32 aHandle, const TCaptureKey& aCaptureKey, TUint8 aPriority)\n",
                "EXPORT_C void CCaptureKeys::CancelCaptureKey(TUint32 aHandle)\n",
                "EXPORT_C void CCaptureKeys::CancelAllCaptureKeys(TUint32 aApp)\n"):
        s = sub1(s, old, guard(old.rstrip("\n"), old.rstrip("\n").replace("TUint32", "TUintPtr")) + "\n")
    return s


@fix("F84", "include/e32hashtab.h",
     "plan L9 (found by the graphics census's -Wint-to-pointer-cast audit): RHashTableBase::GetKey reads a pointer "
     "key as ((TUint32*)aElement)[1] (offset 4, 32 bits); PtrInsertL stores it as ((const TAny**)e)[1] (offset 8 "
     "under LP64). LP64: the pointer slot, the same one PtrInsertL writes")
def _f84(s):
    old = "\t\t{return iKeyOffset ? ((TUint8*)aElement + iKeyOffset) : (TAny*)((TUint32*)aElement)[1];}"
    return sub1(s, old, guard(old, "\t\t{return iKeyOffset ? ((TUint8*)aElement + iKeyOffset) : ((TAny* const*)aElement)[1];}"))


@fix("F84", "euser/us_htab.cpp",
     "RHashTableBase::PtrInsert(L) store the value pointer when the element is >= 12 bytes (= hash + key + value "
     "pointers on ILP32). LP64: a pointer SET element is 16 bytes (hash, pad, key) -- the test wrote e[2] past it. "
     "The test is 3 pointer slots")
def _f84b(s):
    old = "\tif (iElementSize>=12)\n"
    return sub1(s, old, guard(old.rstrip("\n"), "\tif (iElementSize>=3*(TInt)sizeof(TAny*))\t// LP64 F84") + "\n")


@fix("F85", "euser/epoc/up_dll_tls.cpp",
     "plan L9 (minigui ROM: ECOM's Dll::Tls faulted at 0xffffffff8009a570): Dll::Tls / SetTls read the DLL UID as "
     "*(((TInt*)MODULE_HANDLE)+3) -- the 4th word after an ARM entry point, through the handle as a pointer. Under "
     "LP64 the handle is a 32-bit KEY (F52) of an entry point above 4 GB (the ROM at 0x1_8000_0000), and our AArch64 "
     "_E32Dll (euser/ua_dll.cpp) has no UID word. LP64: KDllUid_Special (-1), the emulator's value: the kernel keys "
     "the TLS on the handle and checks the same UID it stored (sthread.cpp DThread::Tls)")
def _f85(s):
    for f in ("return UserSvr::DllSetTls(MODULE_HANDLE, *(((TInt*)MODULE_HANDLE)+3), aPtr);",
              "return UserSvr::DllTls(MODULE_HANDLE, *(((TInt*)MODULE_HANDLE)+3));"):
        s = sub1(s, "\t" + f, guard("\t" + f, "\t" + f.replace("*(((TInt*)MODULE_HANDLE)+3)", "KDllUid_Special")))
    return s


@fix("F86", "common/mem.cpp",
     "plan L9 (minigui ROM: ESHELL through econswserv panicked W32 10 with two equal TIpcArgs): the portable "
     "Mem::Compare (8-bit) calls memcompare() WITHOUT 'return' -- on ARM RVCT the callee's r0 survived; GCC -O2 "
     "folds the function into CActive::RunError's body ('return aLeftL'), so every 8-bit Mem::Compare returned the "
     "left length. Add the return (a source bug, not an LP64 type issue)")
def _f86(s):
    o = "\t{\n\tmemcompare(aLeft, aLeftL, aRight, aRightL);\n\t}"
    return sub1(s, o, guard(o, "\t{\n\treturn memcompare(aLeft, aLeftL, aRight, aRightL);\n\t}"))


def _f87_block(ty, sign):
    """the generic RArray<T> <sign>-key-order methods for the RArray<TInt>/<TUint> specialisation, delegating to its
    native order (the specialisation's own compare IS that sign's order)"""
    k, e = sign + "KeyOrder", "const %s& anEntry" % ty
    m = ["\tinline TInt FindIn%s(%s) const {return FindInOrder(anEntry);}" % (k, e),
         "\tinline TInt FindIn%s(%s, TInt& anIndex) const {return FindInOrder(anEntry, anIndex);}" % (k, e),
         "\tinline TInt SpecificFindIn%s(%s, TInt aMode) const {return SpecificFindInOrder(anEntry, aMode);}" % (k, e),
         "\tinline TInt SpecificFindIn%s(%s, TInt& anIndex, TInt aMode) const {return SpecificFindInOrder(anEntry, anIndex, aMode);}" % (k, e),
         "\tinline TInt InsertIn%s(%s) {return InsertInOrder(anEntry);}" % (k, e),
         "\tinline TInt InsertIn%sAllowRepeats(%s) {return InsertInOrderAllowRepeats(anEntry);}" % (k, e),
         "#ifndef __KERNEL_MODE__",
         "\tinline TInt FindIn%sL(%s) const {return FindInOrderL(anEntry);}" % (k, e),
         "\tinline void FindIn%sL(%s, TInt& anIndex) const {FindInOrderL(anEntry, anIndex);}" % (k, e),
         "\tinline TInt SpecificFindIn%sL(%s, TInt aMode) const {return SpecificFindInOrderL(anEntry, aMode);}" % (k, e),
         "\tinline void SpecificFindIn%sL(%s, TInt& anIndex, TInt aMode) const {SpecificFindInOrderL(anEntry, anIndex, aMode);}" % (k, e),
         "\tinline void InsertIn%sL(%s) {InsertInOrderL(anEntry);}" % (k, e),
         "\tinline void InsertIn%sAllowRepeatsL(%s) {InsertInOrderAllowRepeatsL(anEntry);}" % (k, e),
         "#endif"]
    return "\n".join(m) + "\n"


@fix("F87", "include/e32cmn.h",
     "plan L11 census (CenRep server: RArray<TUint32>::InsertInUnsignedKeyOrder not a member): under ILP32 TUint32 is "
     "unsigned long, so RArray<TUint32> / RArray<TInt32> are the GENERIC RArray<T> with its key-order methods; under "
     "LP64 TUint32 = unsigned int = TUint and they hit the RArray<TUint> / RArray<TInt> specialisations, which lack "
     "them. LP64: the same-sign key-order methods on the specialisations, delegating to their native order (the "
     "other sign is left out: on purpose a compile error, it would sort differently)")
def _f87(s):
    for ty, sign, tail in (("TInt", "Signed", "\tinline TArray<TInt> Array() const;\n#endif\n\t};"),
                           ("TUint", "Unsigned", "\tinline TArray<TUint> Array() const;\n#endif\n\t};")):
        # (no guard(): the tail's #endif closes the class's __KERNEL_MODE__ block; the LP64 block goes after it)
        new = tail[:-3] + "#if defined(__SYMBIAN_LP64__)\t// LP64 F87\n" + _f87_block(ty, sign) + "#endif\n\t};"
        s = sub1(s, tail, new)
    return s


def _kdll(s):
    # bring-up (KDLLTRACE=1 in the environment): the code-seg / DLL KTRACE lines always on in a release kernel
    if not os.environ.get("KDLLTRACE"):
        return s
    for pre in ("__KTRACE_OPT(KDLL,Kern::Printf(", "__KTRACE_OPT2(KEXEC,KDLL,Kern::Printf(", "__KTRACE_OPT(KDLL, Kern::Printf("):
        s = s.replace(pre, "(Kern::Printf(")
    s = re.sub(r"(?<![A-Za-z_])TRACE2?\(\(", "(Kern::Printf(", s)
    return s


for _rel in ("kernel/scodeseg.cpp", "memmodel/epoc/flexible/mprocess.cpp", "memmodel/epoc/flexible/mcodeseg.cpp",
             "memmodel/epoc/pcodeseg.cpp", "memmodel/epoc/flexible/mmu/mmapping.cpp",
             "memmodel/epoc/flexible/mmu/maddressspace.cpp", "memmodel/epoc/flexible/mmu/mvalloc.cpp"):
    fix("F73", _rel, "bring-up: KDLLTRACE=1 = the KDLL trace on in a release kernel")(_kdll)



# F88 (round 5, DBMS UT_ORDER: Align4(TUint8*) / Align4(TUint32*)): Align4<T> rounds through a TUint cast, which
# truncates a pointer T under LP64 -> round through TUintPtr (same result for every integer T EKA2 passes)
@fix("F88", "include/e32cmn.h", "Align4<T> casts its (pointer) argument to TUint")
def _f88(s):
    return sub1(s, "{return((T)((((TUint)aValue)+sizeof(TUint32)-1)&~(sizeof(TUint32)-1)));}",
                "{return((T)((((TUintPtr)aValue)+sizeof(TUint32)-1)&~(TUintPtr)(sizeof(TUint32)-1)));}")

# F91 (round 17, the ui set: NVG's byte-pointer Align2): Align2<T> -- F88's twin
@fix("F91", "include/e32cmn.h", "Align2<T> casts its (pointer) argument to TUint")
def _f91(s):
    return sub1(s, "{return((T)((((TUint)aValue)+sizeof(TUint16)-1)&~(sizeof(TUint16)-1)));}",
                "{return((T)((((TUintPtr)aValue)+sizeof(TUint16)-1)&~(TUintPtr)(sizeof(TUint16)-1)));}")

# F92 (round 18, the ui set: DRM's Min/Max of two TUint32): under ILP32 TUint32 is unsigned long, so Min(TUint32,
# TUint32) matched only the Min(T,T) template; under LP64 TUint32 = TUint and it ties with Min(T,TUint) -- every
# Min/Max of two TUints is ambiguous. LP64: non-template TUint overloads (they win over both templates) with Min(T,T)'s
# plain compare, the ILP32 result
@fix("F92", "include/e32cmn.h", "Min/Max of two TUint32 ambiguous (TUint32 = TUint under LP64)")
def _f92(s):
    tail = "inline T Max(T aLeft,TUint aRight)\n\t{return(aLeft<(TInt)aRight ? (TInt)aRight : aLeft);}\n"
    add = ("#if defined(__SYMBIAN_LP64__)\t// LP64 F92\n"
           "inline TUint Min(TUint aLeft,TUint aRight)\n\t{return(aLeft<aRight ? aLeft : aRight);}\n"
           "inline TUint Max(TUint aLeft,TUint aRight)\n\t{return(aLeft<aRight ? aRight : aLeft);}\n"
           "#endif\n")
    return sub1(s, tail, tail + add)

# F93 (round 22, a diagnostic): the stray-signal panic (E32USER-CBase 46) names no object -- before it, print the
# scheduler's queue (each CActive's address, vtable and iStatus value / flags) so the request completed on a
# non-pending status can be told from the log (RDebug: euser's own; the panic itself is unchanged)
@fix("F93", "euser/cbase/ub_act.cpp", "stray-signal panic: print the active-object queue first")
def _f93(s):
    old = "\t\t\t__ASSERT_ALWAYS(pR!=NULL,Panic(EReqStrayEvent));\n"
    new = ("\t\t\tif (pR==NULL)\t// LP64 F93\n\t\t\t\t{\n"
           "\t\t\t\tTDblQueIter<CActive> d(iActiveQ); CActive* a;\n"
           "\t\t\t\twhile ((a=d++)!=NULL)\n"
           "\t\t\t\t\tRDebug::Printf(\"[stray] AO %x vtbl %x status %d flags %x\", (TUint)(TUintPtr)a, (TUint)(TUintPtr)*(TAny**)a, a->iStatus.Int(), a->iStatus.iFlags);\n"
           "\t\t\t\t}\n"
           + old)
    s = sub1(s, "#include <e32atomics.h>\n", "#include <e32atomics.h>\n#include <e32debug.h>\t// LP64 F93\n")
    return sub1(s, old, new)

# F94 (round 22, a diagnostic, the arm64 sibling of x86 LEAVE_TRACE): a leave with KErrNotFound prints its caller
# (the full return address; addr2img names the image) -- akncapserver dies in CEikonEnv::HandleError(-1) at start
_F94_FN = ("static void LeaveTrace(TInt aReason, TAny* aLr)\t// LP64 F94\n\t{\n"
           "\tif (aReason==KErrNotFound || aReason==KErrInUse)\n"
           "\t\tRDebug::Printf(\"[LEAVE] %d lr=%x%08x\", aReason, (TUint)((TUintPtr)aLr>>32), (TUint)(TUintPtr)aLr);\n"
           "\t}\n\n")


@fix("F94", "euser/us_trp.cpp", "leave trace: KErrNotFound leaves print their caller")
def _f94(s):
    s = sub1(s, '#include "us_data.h"\n', '#include "us_data.h"\n#include <e32debug.h>\t// LP64 F94\n\n' + _F94_FN)
    s = sub1(s, "#ifdef __USERSIDE_THREAD_DATA__\n\tExec::LeaveStart();",
             "\tLeaveTrace(aReason, __builtin_return_address(0));\t// LP64 F94\n#ifdef __USERSIDE_THREAD_DATA__\n\tExec::LeaveStart();")
    return sub1(s, "\tif (aReason<0)\n\t\tUser::Leave(aReason);\n\treturn(aReason);",
                "\tif (aReason<0)\n\t\t{\n\t\tLeaveTrace(aReason, __builtin_return_address(0));\t// LP64 F94\n"
                "\t\tUser::Leave(aReason);\n\t\t}\n\treturn(aReason);")


# F90 (round 14, decision: size_t is 64-bit everywhere on LP64): the nanokernel C byte routines take an
# `unsigned int` length, but GCC's builtin memcpy/memset/memmove (and Open C's string.h) take __SIZE_TYPE__ = unsigned
# long on aarch64. A 32-bit parameter leaves x2's upper half undefined for the callee and clashes with every
# size_t declaration -> TSizeT (__SIZE_TYPE__) under LP64, declarations AND the portable definitions
_F90_RX = re.compile(r"^(.*\b(?:wordmove|memclr|memset|memcpy|memmove)\(.*)\bunsigned int aLength\)(.*)$", re.M)


def _f90(s):
    def one(m):
        o = m.group(0)
        return guard(o, m.group(1) + "TSizeT aLength)" + m.group(2) + "\t// LP64 F90")
    t, n = _F90_RX.subn(one, s)
    if n < 1:
        raise SystemExit("F90 pattern not found")
    # mem.cpp: the word counts are TInt (aLength>>2): a copy past 8 GiB truncates -> TSizeT (the byte tail stays TInt)
    for o in ("\tTInt aLen32=0;", "\tTInt len=aLength>>2;"):
        if o in t:
            t = t.replace(o, guard(o, o.replace("TInt ", "TSizeT ", 1) + "\t// LP64 F90"))
    return t


for _rel in ("include/e32cmn.h", "common/mem.cpp"):
    fix("F90", _rel, "the C byte routines' `unsigned int` length: size_t (64-bit) under LP64")(_f90)



# F97..F98 (round 40, NGA step 1): the 2010 surface manager driver (graphicscompositionref/surfacemgrcommon), run on the
# census's private copy ($OUT/sm/surfmgr, the tree root = surfacemgrcommon).
# F97: the physical page lists handed to Kern::ChunkPhysicalAddress are TUint32[]; the kernel's list is TPhysAddr[]
# (64-bit on AArch64, whose RAM can sit above 4 GiB) -> TPhysAddr, in both places the driver allocates one.
def _f97(s):
    o = "\tTUint32* physAddr2 = new TUint32[pageList];"
    s = sub1(s, o, guard(o, "\tTPhysAddr* physAddr2 = new TPhysAddr[pageList];\t// LP64 F97"))
    # ... and the first-page address beside it (TPhysAddr&), and SynchronizeCache's kernel address (TLinAddr&)
    o = "\tTUint32 physAddr;"
    s = sub1(s, o, guard(o, "\tTPhysAddr physAddr;\t// LP64 F97"))
    o = "\tTUint32 kernAddr;"
    return sub1(s, o, guard(o, "\tTLinAddr kernAddr;\t// LP64 F97"))


fix("F97", "src/extension.cpp", "TUint32 physical / linear addresses where Kern::ChunkPhysicalAddress takes TPhysAddr / TLinAddr (64-bit)")(_f97)


# F98: the buffer number / creation flag travel in a TAny* (the channel's a2, TDeviceParam::iBuffer) and are read back
# with (TInt) casts, an error under LP64 -> through TIntPtr (the value is a small integer either way).
def _f98a(s):
    for o in ("\tTInt buffer = (TInt)param.iBuffer;", "\tTInt bufferNumber = (TInt) param.iBuffer;"):
        s = sub1(s, o, guard(o, o.replace("(TInt)param", "(TInt)(TIntPtr)param").replace("(TInt) param", "(TInt)(TIntPtr)param") + "\t// LP64 F98"))
    return s


def _f98b(s):
    o = "(TInt)a2);"
    assert s.count(o) == 1, "F98 surfacemanagerdriver: (TInt)a2 count"
    return s.replace(o, "(TInt)(TIntPtr)a2);\t// LP64 F98", 1)


fix("F98", "src/extension.cpp", "a TAny*-carried buffer number cast to TInt (loses precision under LP64)")(_f98a)
fix("F98", "src/surfacemanagerdriver.cpp", "a TAny*-carried creation argument cast to TInt")(_f98b)


# F99 (round 42, NGA): RDisplayChannel::PostUserBuffer passes the update region POINTER in a TInt[2] request argument.
# LP64: a TIntPtr[2] (the driver side would read it the same way; no display channel LDD exists on the AArch64 board,
# libWFC there composes into the display HAL chunk: the PC board's phewfcdisp)
def _f99(s):
    o = "	TInt arg[2] = {aBufferId, reinterpret_cast<const TInt>(aRegion)};"
    return sub1(s, o, guard(o, "	TIntPtr arg[2] = {aBufferId, reinterpret_cast<TIntPtr>(aRegion)};	// LP64 F99"))


fix("F99", "include/dispchannel.inl", "a region pointer in a TInt request argument")(_f99)

@fix("F100", "kernel/skernel.cpp",
     "TThreadWaitList untags its list pointer with iWaitPtr&~EFlagList. The enum also holds 0xfffffffcu, so it is "
     "unsigned int and ~EFlagList is the 32-bit 0xfffffffe: the AND drops the top half of a kernel-window heap pointer "
     "(0xFFFFFF80_8xxxxxxx). Reached once a mutex has two waiters (SMP contention); found on x86-64 (X64L.8). "
     "~(TLinAddr)EFlagList is the same value under ILP32, so no guard")
def _f100(s):
    return sub1(s, "(iWaitPtr&~EFlagList)", "(iWaitPtr&~(TLinAddr)EFlagList)")


@fix("F102", "include/e32ldr_private.h",
     "X64L.27: KMaxLibraryEntryPoints 0x100 -> 0x200. A process start lists every code segment of its import closure "
     "(DCodeSeg::ListDeps); phoneui's is 351 (279 with data even under rombuild's trimming: GCC gives most UI DLLs "
     "dynamic initialisers + .bss where RVCT folded them) -> KERN-EXEC 39 ETooManyEntryPoints. The user-side arrays "
     "(us_std.h, us_ksvr.cpp) are 4 KB on LP64")
def _f102(s):
    return sub1(s, "const TInt KMaxLibraryEntryPoints=0x100;", "const TInt KMaxLibraryEntryPoints=0x200;\t// LP64 F102")


@fix("F104d", "euser/us_utl.cpp",
     "(diagnostic, X64L.27) a USER panic prints its number and the code-looking words on the stack (the theme server's "
     "USER 23 ETDes8Overflow has no other trace); remove with the other d rows once Normal is reached")
def _f104d(s):
    return sub1(s, "\t{\n\n\tUser::Panic(_L(\"USER\"),aPanic);\n\t}",
                "\t{\n\t{\t// LP64 F104d\n\tTUint64* sp = (TUint64*)__builtin_frame_address(0);\n"
                "\tRDebug::Printf(\"[USERPANIC] %d ret %p\", aPanic, __builtin_return_address(0));\n"
                "\tfor (TInt i = 0, n = 0; i < 160 && n < 14; ++i)\n"
                "\t\tif (sp[i] >= 0x180000000ull && sp[i] < 0x1a0000000ull) { RDebug::Printf(\"[USERPANIC]  %lx\", sp[i]); ++n; }\n\t}\n"
                "\tUser::Panic(_L(\"USER\"),aPanic);\n\t}").replace('#include "us_std.h"\n', '#include "us_std.h"\n#include <e32debug.h>\t// LP64 F104d\n', 1)


@fix("F103", "euser/epoc/up_lib.cpp",
     "X64L.27: with F102 RLibrary::InitL's TEntryPointList is 4 KB on the stack: a library load from a small-stack "
     "thread (mmfaudioserverstart's MMRCServer) overflowed it. The list goes on the heap (alive across CallEPs, as the "
     "nested-load TLS chain needs; a leave from a constructor panics in Init anyway)")
def _f103(s):
    s = sub1(s, """	TEntryPointList eplist;
	eplist.iNumEPs=KMaxLibraryEntryPoints;
	E32Loader::LibraryAttach(iHandle, eplist.iNumEPs, eplist.iEPs);
	if (eplist.iNumEPs==0)
		return KErrNone;
	TInt r = eplist.CallEPs();
	if (r != KErrNone)
		return r;
	return E32Loader::LibraryAttached(iHandle);""", """	TEntryPointList* epl = (TEntryPointList*)User::Alloc(sizeof(TEntryPointList));	// LP64 F103
	if (!epl)
		return KErrNoMemory;
	TEntryPointList& eplist = *epl;
	eplist.iNumEPs=KMaxLibraryEntryPoints;
	E32Loader::LibraryAttach(iHandle, eplist.iNumEPs, eplist.iEPs);
	if (eplist.iNumEPs==0)
		{
		User::Free(epl);
		return KErrNone;
		}
	TInt r = eplist.CallEPs();
	User::Free(epl);
	if (r != KErrNone)
		return r;
	return E32Loader::LibraryAttached(iHandle);""")
    return s


@fix("F101", "euser/us_exec.cpp",
     "X64L.27: the locale DLLs' table exports are called through TLibraryFunction (TInt (*)()) and the TInt cast to "
     "the table pointer (the day/month names, the message table, the char set, the date formats): the upper half is "
     "lost. Now called as TAny* (*)(). Found when SYMBIAN_DISTINCT_LOCALE_MODEL made the 3-DLL LoadLocale real")
def _f101(s):
    s2, n = re.subn(r"\(((?:const )?[A-Za-z0-9_]+\s*\*(?: const\*)?)\)\s*(aExportList|data)\[(\w+)\]\(\)",
                    r"(\1)(((TAny* (*)())\2[\3])())", s)
    if n < 20:
        raise SystemExit("F101: only %d casts" % n)
    return s2


@fix("F106", "drivers/soundsc/soundldd.cpp",
     "2026-11-24 (the LP64 sound pair, make_ekern_m64.sh SOUND_M64): the Request handler's int arguments carried in "
     "TAny* (truncating is right; LP64 GCC wants the pointer-wide step), and the record buffer's address used as its "
     "transfer ID (TUint: the low 32 bits of a kernel heap address, unique within the heap)")
def _f106(s):
    s = sub1(s, "ReleaseBuffer((TInt)a1)", "ReleaseBuffer((TInt)(TLinAddr)a1)")
    s = sub1(s, "CustomConfig((TInt)a1,a2)", "CustomConfig((TInt)(TLinAddr)a1,a2)")
    s = sub1(s, "SetBufferConfig((TInt)a2,", "SetBufferConfig((TInt)(TLinAddr)a2,")
    s = sub1(s, "SetVolume((TInt)a1)", "SetVolume((TInt)(TLinAddr)a1)")
    # the locals the kernel API's LP64 reference types want: the contiguous commit's physical address (TUint32&) and
    # the chunk's kernel address (TLinAddr&)
    s = sub1(s, "	TPhysAddr physicalAddress;", "	TUint32 physicalAddress;	// LP64 F106")	# (one each; the file is CRLF)
    s = sub1(s, "		TUint32 kernAddr;", "		TLinAddr kernAddr;	// LP64 F106")
    return sub1(s, "Init((TUint)buf,", "Init((TUint)(TLinAddr)buf,")


@fix("F107", "drivers/soundsc/soundldd.cpp",
     "2026-11-24 (X64L.30g/h, a race, not an LP64 type issue): DoCompletePlayRequest woke the client BEFORE returning "
     "the request object to the free list. mdasoundadapter keeps KPlaySharedChunkBuffers = 8 transfers in flight, the "
     "LDD holds KMaxSndScRequestsPending = 8: a client that resubmitted before the Free found no free request -> "
     "PlayData KErrGeneral (-2), playback ended part-way (1 of 3 boots passed; 5 of 5 with this order)")
def _f107(s):
    a = "\tCompleteRequest(aReq->iOwningThread,NULL,aReq->iCompletionReason,aReq->iClientRequest);\r\n\tiReqQueue->Free(aReq);"
    b = ("\t{\t// LP64 F107: free the request object before waking the client\r\n"
         "\tDThread* t=aReq->iOwningThread; TInt reason=aReq->iCompletionReason; TClientRequest* cr=aReq->iClientRequest;\r\n"
         "\tiReqQueue->Free(aReq);\r\n\tCompleteRequest(t,NULL,reason,cr);\r\n\t}")
    if "\r\n" not in s:     # the arm64 base tree is LF, the baseline / x64 copies CRLF
        a, b = a.replace("\r\n", "\n"), b.replace("\r\n", "\n")
    return sub1(s, a, b)


@fix("F108", "include/e32const.h",
     "2026-11-26 (P64-14; was x64_lp64_fixes X6): KDefaultStackSize is 16 KB on x86 GCC (__X86GCC__), 8 KB elsewhere; "
     "LP64's 8-byte pointers/slots outgrow 8 KB: -m64 overflowed in ssmutilsrv's !SusAdaptionSrv (X64L.21), arm64 in "
     "eiksrvs's MMFControllerProxyServer thread (SP_EL0 == FAR, boot 3168). Both LP64 ports get x86's 16 KB")
def _f108(s):
    a = "#ifdef __X86GCC__"
    b = "#if defined(__X86GCC__) || defined(__x86_64__) || defined(__aarch64__)\t// LP64 F108: 16 KB on both LP64 ports"
    i = s.find("const TInt KDefaultStackSize=0x4000;")
    if "LP64 F108" in s:
        return s
    j = s.rfind(a, max(0, i - 80), i)
    if i < 0 or j < 0:
        raise SystemExit("F108: KDefaultStackSize block not found")
    return s[:j] + b + s[j + len(a):]


@fix("F109", "memmodel/epoc/flexible/mkernel.cpp",
     "2026-11-26 (P64-15, boot 3235): the x32 kernel's AllocateUserStack floor (tools/phorepoc-x86/port/x64mm/mkernel.cpp): "
     "thread stacks the code asks for are sized for 32-bit frames; sensorserver's SSY thread (KSensrvDefaultSsyStackSize "
     "4096) overflowed its one page (SP_EL0 == FAR). A request below two pages gets 0x5000; larger ones stay as asked")
def _f109(s):
    return sub1(s, "\taSize = MM::RoundToPageSize(aSize);\n\tif(aSize>PP::MaxUserThreadStack)",
                "\tif(aSize<0x2000)\t// LP64 F109: the x32 floor for 32-bit-sized thread stacks\n\t\taSize = 0x5000;\n"
                "\taSize = MM::RoundToPageSize(aSize);\n\tif(aSize>PP::MaxUserThreadStack)")


@fix("F110", "common/heap_hybrid.cpp",
     "2026-11-28 (phone boot 3308, an always-on HEAP_ASSERT build): slab_ext_frag[] is 16 + (1008 % size) -- the "
     "32-bit slabhdr (16 bytes) and payload (1008). Under LP64 slabhdr is 32 bytes (three pointers), the payload 992: "
     "SlabFullInfo's 'used + ext_frag == 1024' check fails on every full slab (USER 42 in a debug heap) and the heap "
     "statistics (SlabPartialInfo free bytes) are off. Now from sizeof(slabhdr) and KMaxSlabPayload (slab.h)")
def _f110(s):
    n = s.count("\t16 + (1008 % ")
    assert n == 15, n
    return s.replace("\t16 + (1008 % ", "\tsizeof(slabhdr) + (KMaxSlabPayload % ")


def main():
    root = sys.argv[1]
    done = []
    for fid, rel, cause, fn in FIXES:
        if fid.endswith("d") and os.environ.get("LP64_DIAG") != "1":	# diagnostic rows: opt-in (X64L.27)
            continue
        p = os.path.join(root, rel)
        if not os.path.exists(p):
            continue
        s = open(p, encoding="latin-1", newline="").read()
        crlf = "\r\n" in s
        t = fn(s.replace("\r\n", "\n"))
        if crlf:
            t = t.replace("\n", "\r\n")
        open(p, "w", encoding="latin-1", newline="").write(t)
        done.append(fid + " " + rel)
    print("lp64_fixes: applied %d: %s" % (len(done), ", ".join(done)))


if __name__ == "__main__":
    main()

