// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// mem_user.cpp -- the memory functions of the arm64 euser: common/mem.cpp with the copy and the fill of mem_user.h (x32 and x64: xu_mem.cpp)
#include "common.h"
// memmove, memcpy, memset and memclr come from mem_user.h; the C ones of mem.cpp are left out or, where it has no switch for that, renamed
#define __MEMMOVE_MACHINE_CODED__
#define memset PhMemSetC
#define memclr PhMemClrC
#if defined(__SYMBIAN_LP64__)
extern "C" TAny* PhMemSetC(TAny* aTrg, TInt aValue, TSizeT aLength);
#else
extern "C" TAny* PhMemSetC(TAny* aTrg, TInt aValue, unsigned int aLength);
#endif
#include "../shims/lp64_eka/common/mem.cpp"
#undef memset
#undef memclr
#define PH_MEM_USER_EXPORTS
#include "mem_user.h"
