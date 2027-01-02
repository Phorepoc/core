// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// pheltsy_nets.h -- the networks the modem finds (AT+COPS=?) and the choice of one of them (AT+COPS=), 3GPP TS 27.007 7.3
#ifndef PHELTSY_NETS_H
#define PHELTSY_NETS_H

struct TPheFoundNet
	{
	enum TStatus { EUnknown, EAvailable, ECurrent, EForbidden };	// <stat>
	TInt iStatus;
	TBuf8<32> iLong;
	TBuf8<16> iShort;
	TBuf8<6> iCode;							// country (3 digits) and network (2 or 3)
	TInt iAct;								// the newest radio technology it was found with, -1 = not said
	};

struct TPheNets
	{
	enum { KMax = 40 };
	// "(2,"Name","Short","23410",7),(1,...),,(0-4),(0-2)": every network once, also when it was found with several technologies. Returns how many
	static TInt Parse(const TDesC8& aArgs, RArray<TPheFoundNet>& aNets)
		{
		aNets.Reset();
		TInt at = 0;
		while (at < aArgs.Length() && aNets.Count() < KMax)
			{
			if (aArgs[at] != '(')
				{
				if (aArgs[at] == ',' && at + 1 < aArgs.Length() && aArgs[at + 1] == ',')
					break;							// what follows are the modes and formats the modem knows
				++at;
				continue;
				}
			++at;
			TPheFoundNet n;
			if (One(aArgs, at, n))
				Add(aNets, n);
			}
		return aNets.Count();
		}
	// the command for a network by its code, or for "choose yourself"
	static TInt Command(TBool aManual, const TDesC& aCountry, const TDesC& aNetwork, TDes8& aCmd)
		{
		if (!aManual)
			{
			aCmd.Copy(_L8("AT+COPS=0"));
			return KErrNone;
			}
		if (aCountry.Length() != 3 || aNetwork.Length() < 2 || aNetwork.Length() > 3 || !Digits(aCountry) || !Digits(aNetwork))
			return KErrArgument;
		aCmd.Copy(_L8("AT+COPS=1,2,\""));
		for (TInt i = 0; i < aCountry.Length(); ++i)
			aCmd.Append((TUint8)aCountry[i]);
		for (TInt i = 0; i < aNetwork.Length(); ++i)
			aCmd.Append((TUint8)aNetwork[i]);
		aCmd.Append('"');
		return KErrNone;
		}

private:
	template <class D> static TBool Digits(const D& a)
		{
		for (TInt i = 0; i < a.Length(); ++i)
			if (a[i] < '0' || a[i] > '9')
				return EFalse;
		return ETrue;
		}
	// one group from behind its "(" to behind its ")". A name can hold commas and brackets: only outside of quotes do they count
	static TBool One(const TDesC8& a, TInt& aAt, TPheFoundNet& aNet)
		{
		aNet.iStatus = 0;
		aNet.iAct = -1;
		TInt field = 0, quoted = 0;
		TBool in = EFalse, closed = EFalse;
		for (; aAt < a.Length() && !closed; ++aAt)
			{
			const TInt c = a[aAt];
			if (c == '"')
				{
				in = !in;
				quoted += in ? 1 : 0;
				}
			else if (!in && c == ',')
				++field;
			else if (!in && c == ')')
				closed = ETrue;
			else if (field == 0 || field == 4)
				{
				if (c < '0' || c > '9')
					return EFalse;					// "(0-4)"
				TInt& v = field ? aNet.iAct : aNet.iStatus;
				v = Min(99, Max(0, v) * 10 + c - '0');
				}
			else if (field == 1)
				Put(aNet.iLong, c);
			else if (field == 2)
				Put(aNet.iShort, c);
			else if (field == 3)
				Put(aNet.iCode, c);
			}
		return closed && quoted >= 1 && aNet.iCode.Length() >= 5 && Digits(aNet.iCode);
		}
	static void Put(TDes8& aTo, TInt aCh)
		{
		if (aTo.Length() < aTo.MaxLength())
			aTo.Append((TUint8)aCh);
		}
	static void Add(RArray<TPheFoundNet>& aNets, const TPheFoundNet& aNew)
		{
		for (TInt i = 0; i < aNets.Count(); ++i)
			if (aNets[i].iCode == aNew.iCode)
				{
				TPheFoundNet& n = aNets[i];
				if (Rank(aNew.iStatus) > Rank(n.iStatus))
					n.iStatus = aNew.iStatus;
				if (Newer(aNew.iAct) > Newer(n.iAct))
					n.iAct = aNew.iAct;
				return;
				}
		aNets.Append(aNew);
		}
	static TInt Rank(TInt aStatus)
		{
		return aStatus == TPheFoundNet::ECurrent ? 3 : aStatus == TPheFoundNet::EAvailable ? 2 : aStatus == TPheFoundNet::EForbidden ? 1 : 0;
		}
	// <AcT>: 7 and more LTE and its successors, 2 4 5 6 UTRAN, 0 1 3 GSM
	static TInt Newer(TInt aAct) { return aAct < 0 ? 0 : aAct >= 7 ? 3 : aAct == 2 || aAct >= 4 ? 2 : 1; }
	};

#endif
