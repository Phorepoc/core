// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// xu_mem.cpp -- Phorepoc amd64/x32 euser: the baseline's common/mem.cpp with the copy and the fill of user64/mem_user.h.
// mem.cpp carries an out-of-line Mem::Compare under `__GCC32__ && !__KERNEL_MODE__` that was written
// for GCC/ARM, where e32std.inl suppresses the inline one. On GCC/x86 (a user-side configuration the
// 2010 tree never built: real x86 euser uses cmem.cia) both exist -> redefinition. Hide __GCC32__
// from the TU body only; every header it needs is already included (and guarded) by then.
#include "common.h"
#undef __GCC32__
// memmove, memcpy, memset and memclr come from mem_user.h; the C ones of mem.cpp are left out or, where it has no switch for that, renamed
#define __MEMMOVE_MACHINE_CODED__
#define memset PhMemSetC
#define memclr PhMemClrC
#if defined(__SYMBIAN_LP64__)
extern "C" TAny* PhMemSetC(TAny* aTrg, TInt aValue, TSizeT aLength);
#else
extern "C" TAny* PhMemSetC(TAny* aTrg, TInt aValue, unsigned int aLength);
#endif
#include <kernelhwsrv/kernel/eka/common/mem.cpp>
#undef memset
#undef memclr
#define PH_MEM_USER_EXPORTS
#include "../../user64/mem_user.h"
