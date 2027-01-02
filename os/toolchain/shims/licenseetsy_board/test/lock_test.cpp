// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// lock_test.cpp -- host test of ../pheltsy_lock.h: the code of a new phone, a changed one, wrong ones and the waiting time, damaged files. The hash is a
// stand-in (any function that mixes will do here)
#include "shim.h"
enum { KErrGeneral = -2, KErrAccessDenied = -21, KErrLocked = -22 };
#include "../pheltsy_lock.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %d: %s\n", __LINE__, #c); fails++; } } while (0)

struct THost : public MPheLockHost
	{
	std::string iFile;
	int iSaves = 0, iHashErr = 0, iWaits = 0;
	TUint iSeed = 1;
	TInt PheLockHash(const TDesC8& aIn, TDes8& aOut)
		{
		if (iHashErr) return iHashErr;
		unsigned long long h = 1469598103934665603ull;
		for (TInt i = 0; i < aIn.Length(); ++i) h = (h ^ (TUint8)aIn[i]) * 1099511628211ull;
		aOut.Zero();
		for (int i = 0; i < 32; ++i) { h = (h ^ (h >> 29)) * 0xbf58476d1ce4e5b9ull + i; aOut.Append((TInt)(char)(h >> 40)); }
		return KErrNone;
		}
	void PheLockSave(const TDesC8& d) { iFile.assign(d.Ptr(), d.Length()); ++iSaves; }
	void PheLockWait() { ++iWaits; }
	TUint PheLockRandom() { return iSeed = iSeed * 1103515245u + 12345u; }
	};

int main()
	{
	THost h;
	{
	TPheLock l(h);
	CHECK(!l.On());
	CHECK(l.Verify(_L("12345")) == KErrNone && h.iSaves == 0);
	CHECK(l.Verify(_L("1234")) == KErrAccessDenied && l.Verify(_L("123456")) == KErrAccessDenied && l.Verify(_L("")) == KErrAccessDenied);
	CHECK(l.SetOn(ETrue, _L("00000")) == KErrAccessDenied && !l.On());
	CHECK(l.SetOn(ETrue, _L("12345")) == KErrNone && l.On() && !l.Shut());
	CHECK(l.Change(_L("12345"), _L("1234")) == KErrArgument && l.Change(_L("12345"), _L("12345678901")) == KErrArgument);
	CHECK(l.Change(_L("54321"), _L("77777")) == KErrAccessDenied);
	CHECK(l.Change(_L("12345"), _L("Moby-1851")) == KErrNone);
	CHECK(l.Verify(_L("12345")) == KErrAccessDenied && l.Verify(_L("Moby-1851")) == KErrNone && l.Verify(_L("moby-1851")) == KErrAccessDenied);
	CHECK(l.Verify(_L("Moby-1851")) == KErrNone);
	CHECK(h.iFile.size() == TPheLock::KBytes && h.iFile.find("Moby") == std::string::npos);
	}
	const std::string kept = h.iFile;
	{
	TPheLock l(h);										// after a restart
	l.Load(TDesC8(kept.data(), (TInt)kept.size()));
	CHECK(l.On() && l.Shut() && h.iWaits == 0 && l.Verify(_L("12345")) == KErrAccessDenied && l.Shut());
	CHECK(l.Verify(_L("Moby-1851")) == KErrNone && !l.Shut() && l.Verify(_L("12345")) == KErrAccessDenied);
	CHECK(l.Verify(_L("Moby-1851")) == KErrNone);
	for (int i = 0; i < 5; ++i) CHECK(h.iWaits == 0 && l.Verify(_L("00000")) == KErrAccessDenied);
	CHECK(h.iWaits == 1 && l.Verify(_L("Moby-1851")) == KErrLocked);				// also the right one
	CHECK(l.Change(_L("Moby-1851"), _L("55555")) == KErrLocked && l.SetOn(EFalse, _L("Moby-1851")) == KErrLocked && l.On() && h.iWaits == 1);
	l.WaitOver();
	CHECK(l.Verify(_L("00000")) == KErrAccessDenied && h.iWaits == 2 && l.Verify(_L("Moby-1851")) == KErrLocked);	// one more, and it waits again
	}
	const std::string five = h.iFile;
	{
	TPheLock l(h);										// switching off does not shorten the waiting time
	l.Load(TDesC8(five.data(), (TInt)five.size()));
	CHECK(h.iWaits == 3 && l.Verify(_L("Moby-1851")) == KErrLocked);
	l.WaitOver();
	CHECK(l.Verify(_L("Moby-1851")) == KErrNone && l.Verify(_L("00000")) == KErrAccessDenied && l.Verify(_L("Moby-1851")) == KErrNone && h.iWaits == 3);
	CHECK(l.SetOn(EFalse, _L("Moby-1851")) == KErrNone && !l.On());
	}
	for (size_t n = 0; n <= kept.size() + 1; ++n)						// cut or damaged: the code of a new phone, no lock
		{
		std::string d = kept + "x";
		d.resize(n);
		if (n == kept.size()) d[0] = 9;
		TPheLock l(h);
		l.Load(TDesC8(d.data(), (TInt)d.size()));
		CHECK(!l.On() && l.Verify(_L("12345")) == KErrNone);
		}
	{
	THost bad;
	TPheLock l(bad);
	CHECK(l.Change(_L("12345"), _L("55555")) == KErrNone);
	bad.iHashErr = -4;
	const int saves = bad.iSaves;
	CHECK(l.Verify(_L("55555")) == -4 && l.Change(_L("55555"), _L("66666")) == -4 && bad.iSaves == saves);	// no memory is no wrong code
	bad.iHashErr = 0;
	CHECK(l.Verify(_L("55555")) == KErrNone);
	}
	printf("RESULT: %s\n", fails ? "FAIL" : "PASS");
	return fails ? 1 : 0;
	}
