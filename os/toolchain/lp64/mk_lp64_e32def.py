#!/usr/bin/env python3
# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

"""Make the LP64 overlay of the 2010 e32def.h (core docs/lp64.md section 1, rung L0).

Provenance:
  basis:   baseline/kernelhwsrv/kernel/eka/include/e32def.h (Symbian 2010, EPL-1.0) -- transformed, not copied
           into the repo; the overlay is generated into the build dir at build time
  derived: adapted (typedef rewrite under __LP64__ only; the ILP32 path stays byte-identical)
  not-read: n/a (no other source consulted)

The one header trap: TInt32/TUint32 are `long int` in 2010. Under LP64 `long` is 64 bits, so every
"32-bit" field in every format would widen silently. Under __LP64__:
  TInt32/TUint32 -> int/unsigned int; TIntPtr/T_IntPtr -> long; TUintPtr/T_UintPtr -> unsigned long
  (TLinAddr follows T_UintPtr, so it becomes 64-bit with no edit); __SYMBIAN_LP64__ is defined;
  static asserts pin the model.
Usage: mk_lp64_e32def.py <in e32def.h> <out e32def.h>
"""
import re
import sys

REPL = [
    (r"^typedef long int TInt32;\s*$",
     "#if defined(__LP64__)\ntypedef int TInt32;\n#else\ntypedef long int TInt32;\n#endif"),
    (r"^typedef unsigned long int TUint32;\s*$",
     "#if defined(__LP64__)\ntypedef unsigned int TUint32;\n#else\ntypedef unsigned long int TUint32;\n#endif"),
    (r"^typedef TInt32 T_IntPtr;\s*\ntypedef TInt32 TIntPtr;\s*$",
     "#if defined(__LP64__)\ntypedef long T_IntPtr;\ntypedef long TIntPtr;\n#else\n"
     "typedef TInt32 T_IntPtr;\ntypedef TInt32 TIntPtr;\n#endif"),
    (r"^typedef TUint32 T_UintPtr;\s*\ntypedef TUint32 TUintPtr;\s*$",
     "#if defined(__LP64__)\ntypedef unsigned long T_UintPtr;\ntypedef unsigned long TUintPtr;\n#else\n"
     "typedef TUint32 T_UintPtr;\ntypedef TUint32 TUintPtr;\n#endif"),
]

TAIL = """
/* core docs/lp64.md section 1: TSizeT = size_t (operator new, Mem::, heap). Same type as TUint on ILP32 GCC. */
typedef __SIZE_TYPE__ TSizeT;   /* not "TSize": that name is the 2010 geometry class (e32cmn.h) */
#if defined(__LP64__)
#define __SYMBIAN_LP64__ 1
/* core docs/lp64.md section 1: the type model, pinned. */
typedef char __lp64_assert_TInt32[sizeof(TInt32) == 4 ? 1 : -1];
typedef char __lp64_assert_TUint32[sizeof(TUint32) == 4 ? 1 : -1];
typedef char __lp64_assert_TInt[sizeof(TInt) == 4 ? 1 : -1];
typedef char __lp64_assert_TIntPtr[sizeof(TIntPtr) == sizeof(void*) ? 1 : -1];
typedef char __lp64_assert_TLinAddr[sizeof(TLinAddr) == sizeof(void*) ? 1 : -1];
typedef char __lp64_assert_TInt64[sizeof(TInt64) == 8 ? 1 : -1];
#endif
/* A pointer packed into a 32-bit API slot (TIpcArgs, RPointerArray's unsigned search...) that is not ported yet.
 * LP64: declared, never defined, so any USE is a link error naming the site (no silent truncation). ILP32: the
 * original (TInt) cast. Sites are listed in core docs/lp64.md section 4. */
#if defined(__LP64__) && defined(__cplusplus)
template <class T> int __lp64_unported_ptr_to_int(T);
#define LP64_UNPORTED_PTR_TO_INT(p) __lp64_unported_ptr_to_int(p)
#else
#define LP64_UNPORTED_PTR_TO_INT(p) ((TInt)(p))
#endif
"""


def main():
    src = open(sys.argv[1], encoding="latin-1", newline="").read()
    crlf = "\r\n" in src
    s = src.replace("\r\n", "\n")
    for pat, rep in REPL:
        s, n = re.subn(pat, rep, s, flags=re.M)
        if n != 1:
            sys.exit("mk_lp64_e32def: pattern not found exactly once: %s (%d)" % (pat, n))
    # the asserts need TInt/TLinAddr/TInt64: put them before the private include at the end -- OUTSIDE its
    # "#ifndef SYMBIAN_ENABLE_SPLIT_HEADERS" (plan L11: the S60 variant hrh defines that macro, and TSizeT and
    # __SYMBIAN_LP64__ vanished for every TU built with it)
    marker = "#ifndef SYMBIAN_ENABLE_SPLIT_HEADERS\n#include <e32def_private.h>"
    if s.count(marker) != 1:
        sys.exit("mk_lp64_e32def: e32def_private.h include not found")
    s = s.replace(marker, TAIL + marker)
    if crlf:
        s = s.replace("\n", "\r\n")
    open(sys.argv[2], "w", encoding="latin-1", newline="").write(s)


if __name__ == "__main__":
    main()
