// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// sistestdll.cpp -- OURS: the smallest DLL that proves an x32 DLL loads FROM DISK (a SIS install) under the real
// F32 loader: an export (the in-code export directory, relocated), writable data and a data pointer (data
// relocations), called from sistest.exe. It is built with own_entry=True: SisTestStart() checks that start-up file (xu_dll_own.cpp on x86-64):
// static objects, the word of thread-local storage and the file name of the library.
#include <e32std.h>

static TInt gValue = 40;
static TInt* gValuePtr = &gValue;

EXPORT_C TInt SisTestAnswer()
	{
	return *gValuePtr + 2;
	}

class TStatic
	{
public:
	TStatic() : iValue(gValue + 1) {}
	TInt iValue;
	};
static TStatic gStatic;

// 0 = all right, else the number of the check that failed.
EXPORT_C TInt SisTestStart(TFileName& aName)
	{
	if (gStatic.iValue != 41)
		return 1;
	if (Dll::Tls() != NULL)
		return 2;
	if (Dll::SetTls(&gValue) != KErrNone)
		return 3;
	if (Dll::Tls() != &gValue)
		return 4;
	Dll::FreeTls();
	if (Dll::Tls() != NULL)
		return 5;
	Dll::FileName(aName);
	return aName.Right(14).CompareF(_L("sistestdll.dll")) == 0 ? 0 : 6;
	}
