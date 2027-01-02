// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// pheltsy_lock.h -- the phone's lock code. Its dialogs and the locking itself belong to the system; what is kept here is whether a code is asked for at all, a
// salted hash of the code, and the count of wrong ones, which outlives a restart. After five wrong codes in a row every further try has to wait.
#ifndef PHELTSY_LOCK_H
#define PHELTSY_LOCK_H

class MPheLockHost
	{
public:
	virtual TInt PheLockHash(const TDesC8& aIn, TDes8& aOut) = 0;	// SHA-256, 32 bytes
	virtual void PheLockSave(const TDesC8& aData) = 0;
	virtual TUint PheLockRandom() = 0;
	virtual void PheLockWait() = 0;									// WaitOver() in five minutes, please. Again before that: from now on
	};

class TPheLock
	{
public:
	enum { KLeast = 5, KMost = 10, KFree = 5, KRounds = 2000, KVersion = 1, KBytes = 48 };
	TPheLock(MPheLockHost& aHost) : iHost(aHost) { Reset(); }
	// what was saved. Anything damaged is as good as nothing: the code of a new phone. With five wrong codes the waiting time starts again
	void Load(const TDesC8& aData)
		{
		Reset();
		if (aData.Length() != KBytes || (TUint8)aData[0] != KVersion || (TUint8)aData[1] > 1 || (TUint8)aData[2] > 1)
			return;
		iOn = (TUint8)aData[1];
		iSet = (TUint8)aData[2];
		iWrong = (TUint8)aData[3];
		iSalt.Copy(aData.Mid(8, 8));
		iHash.Copy(aData.Mid(16, 32));
		Wait();
		}
	void WaitOver() { iWaiting = EFalse; }
	TBool On() const { return iOn; }
	TBool Shut() const { return iOn && !iOpened; }			// the code has not been given since the phone was started: the start asks for it
	// KErrNone, KErrAccessDenied = wrong, KErrLocked = not now
	TInt Verify(const TDesC& aCode)
		{
		if (iWaiting)
			return KErrLocked;
		TBool same = EFalse;
		if (iSet)
			{
			TBuf8<32> h;
			const TInt r = Hash(aCode, h);
			if (r != KErrNone)
				return r;
			TInt differs = 0;
			for (TInt i = 0; i < 32; ++i)			// (always all of them: the time tells nothing)
				differs |= (TUint8)h[i] ^ (TUint8)iHash[i];
			same = !differs;
			}
		else
			same = aCode == _L("12345");			// the code of a phone nobody has given one yet
		if (same)
			{
			iOpened = ETrue;
			if (iWrong)
				{
				iWrong = 0;
				Save();
				}
			return KErrNone;
			}
		if (iWrong < 255)
			++iWrong;
		Save();
		Wait();
		return KErrAccessDenied;
		}
	TInt SetOn(TBool aOn, const TDesC& aCode)
		{
		const TInt r = Verify(aCode);
		if (r == KErrNone && !iOn != !aOn)
			{
			iOn = aOn ? 1 : 0;
			Save();
			}
		return r;
		}
	TInt Change(const TDesC& aOld, const TDesC& aNew)
		{
		const TInt r = Verify(aOld);
		if (r != KErrNone)
			return r;
		if (aNew.Length() < KLeast || aNew.Length() > KMost)
			return KErrArgument;
		const TBuf8<8> old(iSalt);
		iSalt.Zero();
		for (TInt i = 0; i < 8; ++i)
			iSalt.Append((TUint8)(iHost.PheLockRandom() >> 7));
		TBuf8<32> h;
		const TInt e = Hash(aNew, h);
		if (e != KErrNone)
			{
			iSalt.Copy(old);
			return e;
			}
		iHash.Copy(h);
		iSet = 1;
		Save();
		return KErrNone;
		}

private:
	void Reset()
		{
		iOn = iSet = iWrong = 0;
		iWaiting = iOpened = EFalse;
		iSalt.Zero();
		iHash.Zero();
		}
	void Wait()
		{
		if (iWrong < KFree)
			return;
		iWaiting = ETrue;
		iHost.PheLockWait();
		}
	TInt Hash(const TDesC& aCode, TDes8& aOut)
		{
		TBuf8<32 + 8 + 2 * KMost> in;
		aOut.Zero();
		TInt r = KErrNone;
		for (TInt k = 0; k < KRounds && r == KErrNone; ++k)
			{
			in.Copy(aOut);
			in.Append(iSalt);
			for (TInt i = 0; i < aCode.Length() && i < KMost; ++i)
				{
				in.Append((TUint8)(aCode[i] & 0xFF));
				in.Append((TUint8)(aCode[i] >> 8));
				}
			r = iHost.PheLockHash(in, aOut);
			if (r == KErrNone && aOut.Length() != 32)
				r = KErrGeneral;
			}
		in.FillZ();
		return r;
		}
	void Save()
		{
		TBuf8<KBytes> d;
		d.Append((TUint8)KVersion);
		d.Append((TUint8)iOn);
		d.Append((TUint8)iSet);
		d.Append((TUint8)iWrong);
		while (d.Length() < 8)
			d.Append((TUint8)0);
		d.Append(iSalt);
		while (d.Length() < 16)
			d.Append((TUint8)0);
		d.Append(iHash);
		while (d.Length() < KBytes)
			d.Append((TUint8)0);
		iHost.PheLockSave(d);
		}
	MPheLockHost& iHost;
	TInt iOn, iSet, iWrong;
	TBool iWaiting, iOpened;
	TBuf8<8> iSalt;
	TBuf8<32> iHash;
	};

#endif
