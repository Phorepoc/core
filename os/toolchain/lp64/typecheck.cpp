// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// LP64 type-model check (core docs/lp64.md section 1, rung L0): compiled with aarch64-linux-gnu-g++ against the
// generated e32def.h overlay. Prints the sizes; the overlay's own asserts fail the compile if the model is wrong.
// Provenance:
//   basis:   our own test; includes the 2010 e32def.h (EPL-1.0) through the overlay
//   derived: n/a (new)
//   not-read: n/a
#include <e32def.h>

#if !defined(__SYMBIAN_LP64__)
#error "__SYMBIAN_LP64__ not set: the overlay was not picked up"
#endif

static_assert(sizeof(TInt) == 4, "TInt");
static_assert(sizeof(TUint) == 4, "TUint");
static_assert(sizeof(TInt32) == 4, "TInt32");
static_assert(sizeof(TUint32) == 4, "TUint32");
static_assert(sizeof(TInt64) == 8, "TInt64");
static_assert(sizeof(TIntPtr) == 8, "TIntPtr");
static_assert(sizeof(TUintPtr) == 8, "TUintPtr");
static_assert(sizeof(TLinAddr) == 8, "TLinAddr");
static_assert(sizeof(TAny*) == 8, "pointer");
static_assert(sizeof(TBool) == 4, "TBool");

extern "C" { extern int lp64_sizes[]; }
int lp64_sizes[] = {
    (int)sizeof(TInt32), (int)sizeof(TUint32), (int)sizeof(TIntPtr), (int)sizeof(TLinAddr), (int)sizeof(TInt64)};
