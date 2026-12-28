// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// xu_dll_own.cpp -- OURS: what every library needs of its own on x86-64 (x32 and 64 bit): its entry point, its word of thread-local storage and its
// file name. Written from the interface between the loader and the user library. A component with own_entry=True gets it in place of xu_dll.cpp,
// up_dll_tls.cpp and up_dll_file.cpp, for ported libraries whose licence allows no EPL-only code in them.
//
// The interface:
//   - the loader keeps the identifier of the library's code in the word 8 bytes behind the entry point and reads the library's third UID in the word
//     after it; the code goes on at byte 16;
//   - the user library calls the entry point with a reason when the library comes into a process, leaves it, or a thread does;
//   - thread-local storage is one word for each thread and library: the address of the entry point is the library, the third UID proves that the word is
//     still that library's when another one has been loaded at the same place.
// Built with -fcf-protection=none: the entry point has to be the first byte.
#include <u32std.h>
#include <e32std.h>
#include <e32svr.h>

#ifndef DLL_UID3
#error the builder gives the third UID of the library
#endif
#ifdef PH_DLL_EH
#error own_entry and eh do not go together yet
#endif
#define PH_TEXT_(x) #x
#define PH_TEXT(x) PH_TEXT_(x)

typedef void (*TStaticConstructor)();
extern "C" TStaticConstructor const __init_array_start[];
extern "C" TStaticConstructor const __init_array_end[];
extern "C" TInt _E32Dll(TInt aReason);

extern "C" __attribute__((used)) TInt PheLibraryEntry(TInt aReason)
	{
	if (aReason == KModuleEntryReasonProcessAttach)
		for (const TStaticConstructor* c = __init_array_start; c != __init_array_end; ++c)
			(*c)();
	return KErrNone;
	}

extern "C" __attribute__((naked, section(".text.entry"))) TInt _E32Dll(TInt /*aReason*/)
	{
	__asm__("9: .byte 0xeb, 16 - 2			\n"		// a short jump to byte 16
			".org 9b + 8, 0				\n"
			".long 0						\n"		// + 8: the loader's
			".long " PH_TEXT(DLL_UID3) "	\n"		// + 12
			"jmp PheLibraryEntry			\n");	// the reason is the first parameter already
	}

static inline TInt Library()
	{
	return (TInt)(TUintPtr)&_E32Dll;
	}

TInt Dll::SetTls(TAny* aPtr)
	{
	return UserSvr::DllSetTls(Library(), (TInt)DLL_UID3, aPtr);
	}

TAny* Dll::Tls()
	{
	return UserSvr::DllTls(Library(), (TInt)DLL_UID3);
	}

void Dll::FreeTls()
	{
	UserSvr::DllFreeTls(Library());
	}

void Dll::FileName(TFileName& aFileName)
	{
	UserSvr::DllFileName(Library(), aFileName);
	}
