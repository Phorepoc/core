// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// xu_heap.cpp -- Phorepoc amd64/x32 euser: the heap, with cells of 16 bytes and more on a 16-byte boundary as the x86-64 ABIs promise.
// The source is core's copy of common/heap_hybrid.cpp (toolchain/shims/lp64_eka): beside its LP64 branches it differs from the 2010 file
// in SLAB_CONFIG alone. The headers (dla.h, slab.h, heap_hybrid.h) are the 2010 ones; heap_hybrid.h leaves MALLOC_ALIGNMENT to its user.
#include "common.h"
#define MALLOC_ALIGNMENT ((TUint)16U)
typedef TUint TSizeT;			// (the LP64 type model's name for the size argument of operator new)
#include "../../shims/lp64_eka/common/heap_hybrid.cpp"
