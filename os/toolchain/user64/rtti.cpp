// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
// rtti.cpp -- what the C++ RTTI runtime euser carries on the 64-bit ports (the compiler's libsupc++ type_info
// classes and __dynamic_cast) needs from a freestanding euser: strcmp (type_info equality compares the mangled
// names, since two images each hold a copy of a class's type_info), the sized operator delete the type_info
// destructors reference, the two __cxa_bad_* entry points (no C++ throw runtime in euser: a panic) and the stack
// protector's guard and failure call.
#include <e32std.h>

extern "C" EXPORT_C int strcmp(const char* aA, const char* aB)
	{
	const unsigned char* a = (const unsigned char*)aA;
	const unsigned char* b = (const unsigned char*)aB;
	while (*a && *a == *b)
		{ ++a; ++b; }
	return (int)*a - (int)*b;
	}

// operator delete(void*, size_t) (C++14 sized deallocation): euser's heap needs no size
EXPORT_C void operator delete(TAny* aPtr, TSizeT) throw()
	{
	User::Free(aPtr);
	}

// __cxa_bad_typeid: pbase_type_info.o references it for typeid of a
// null polymorphic pointer. libsupc++'s copy throws std::bad_typeid, and euser has no C++ throw runtime: a panic.
extern "C" EXPORT_C void __cxa_bad_typeid()
	{
	User::Panic(_L("bad_typeid"), 0);
	}

// __cxa_bad_cast: a failed dynamic_cast to a REFERENCE.
// libsupc++ throws std::bad_cast; euser panics
extern "C" EXPORT_C void __cxa_bad_cast()
	{
	User::Panic(_L("bad_cast"), 0);
	}

// the compiler's own libsupc++ objects are built with the stack protector: its guard word and failure call
extern "C" EXPORT_C const TUintPtr __stack_chk_guard = (TUintPtr)0x595e9fbd94fda766ULL;
extern "C" EXPORT_C void __stack_chk_fail()
	{
	User::Panic(_L("stack_chk"), 0);
	}
