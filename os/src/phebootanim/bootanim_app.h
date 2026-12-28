// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// bootanim_app.h -- what bootframe.h needs of a C library, from the user library: this program starts before anything that a C library asks for
#ifndef PHE_BOOTANIM_APP_H
#define PHE_BOOTANIM_APP_H
#include <e32base.h>
#include <e32math.h>
#include <e32property.h>
#include <e32debug.h>
#include <f32file.h>
#include <w32std.h>
#include <bitstd.h>
#include <bitdev.h>
#include <coedef.h>
#include <hal.h>
#include <centralrepository.h>
#include <startupdomainpskeys.h>

namespace PheBoot
	{
	inline void* Alloc(TInt a) { return User::Alloc(a); }
	inline void* AllocZ(TInt n, TInt a) { return User::AllocZ(n * a); }
	inline void Free(void* p) { User::Free(p); }
	inline float Sqrt(float a) { TReal r = 0; Math::Sqrt(r, a); return (float)r; }
	inline float Exp(float a) { TReal r = 0; Math::Exp(r, a); return (float)r; }
	}
typedef TInt8 int8_t;
typedef TInt16 int16_t;
typedef TUint8 uint8_t;
typedef TUint16 uint16_t;
typedef TUint32 uint32_t;
#define PHE_BOOT_OWN_LIB
#define PHE_ALLOC PheBoot::Alloc
#define PHE_ALLOCZ PheBoot::AllocZ
#define PHE_FREE PheBoot::Free
#define PHE_SQRT PheBoot::Sqrt
#define PHE_EXP PheBoot::Exp
#include "bootframe.h"
#endif
