// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phecxxtest.cpp -- OURS: the C++ exception runtime test (pheeh.dll). A class object thrown from a frame two calls
// deep (not inlined) is caught by type; the destructor of a local in the unwound frame runs; a catch (...) takes an
// int; a rethrow reaches the outer handler. On the 64-bit targets the unwinder finds this image's .eh_frame through
// pheeh's _dl_find_object (the P64Image exception descriptor), so a PASS proves the descriptor path end to end.
#include <e32std.h>
#include <e32debug.h>

class TPheErr
	{
public:
	explicit TPheErr(TInt aCode) : iCode(aCode) {}
	TInt iCode;
	};

static volatile TInt Destructed = 0;

class TPheGuard
	{
public:
	~TPheGuard() { ++Destructed; }
	};

__attribute__((noinline)) static void Inner(TInt aCode)
	{
	TPheGuard g;
	if (aCode)
		throw TPheErr(aCode);
	}

__attribute__((noinline)) static void Middle(TInt aCode)
	{
	TPheGuard g;
	Inner(aCode);
	}

__attribute__((noinline)) static TInt Rethrow()
	{
	try { throw 7; }
	catch (...) { throw; }
	return 0;
	}

GLDEF_C TInt E32Main()
	{
	TInt typed = 0, any = 0, outer = 0;
	try { Middle(42); }
	catch (const TPheErr& e) { typed = e.iCode; }
	const TInt dtors = Destructed;
	try { throw 5; }
	catch (...) { any = 1; }
	try { Rethrow(); }
	catch (TInt v) { outer = v; }
	if (typed == 42 && dtors == 2 && any == 1 && outer == 7)
		RDebug::Printf("PHECXXTEST PASS: typed %d, destructors %d, catch-all %d, rethrow %d", typed, dtors, any, outer);
	else
		RDebug::Printf("PHECXXTEST FAIL: typed %d, destructors %d, catch-all %d, rethrow %d", typed, dtors, any, outer);
	return KErrNone;
	}
