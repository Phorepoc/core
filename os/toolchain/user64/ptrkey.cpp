// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
// ptrkey.cpp -- definitions for the LP64 type model's link-time markers (e32def.h LP64_UNPORTED_PTR_TO_INT, a TU of
// its own: the definitions must come before any instantiation). RPointerArray's unsigned-key operations on pointer
// entries (FindInUnsignedKeyOrder and friends, used by us_mes / us_ksvr) still pass the pointer as a 32-bit key.
// Until RPointerArrayBase takes 64-bit keys, such a call panics instead of truncating the pointer.
// (defined under the mangled names: an explicit specialisation would come after e32std.h's instantiations)
#include <e32std.h>
extern "C" int Lp64PtrKeyTodoTDes8(TDes8*) __asm__("_Z26__lp64_unported_ptr_to_intIP5TDes8EiT_");
extern "C" int Lp64PtrKeyTodoTDes8(TDes8*)
	{
	User::Panic(_L("LP64 ptrkey"), 0);
	return 0;
	}
extern "C" int Lp64PtrKeyTodoTDesC16c(const TAny*) __asm__("_Z26__lp64_unported_ptr_to_intIPK7TDesC16EiT_");
extern "C" int Lp64PtrKeyTodoTDesC16c(const TAny*)
	{
	User::Panic(_L("LP64 ptrkey"), 1);
	return 0;
	}
extern "C" int Lp64PtrKeyTodoTDesC8c(const TAny*) __asm__("_Z26__lp64_unported_ptr_to_intIPK6TDesC8EiT_");
extern "C" int Lp64PtrKeyTodoTDesC8c(const TAny*)
	{
	User::Panic(_L("LP64 ptrkey"), 1);
	return 0;
	}
extern "C" int Lp64PtrKeyTodoTAnyc(const TAny*) __asm__("_Z26__lp64_unported_ptr_to_intIPKvEiT_");
extern "C" int Lp64PtrKeyTodoTAnyc(const TAny*)
	{
	User::Panic(_L("LP64 ptrkey"), 1);
	return 0;
	}
