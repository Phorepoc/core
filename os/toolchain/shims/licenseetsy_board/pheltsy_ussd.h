// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// pheltsy_ussd.h -- the texts of service codes (USSD: *100# and the network's answers) between the phone server, which packs them as they travel over the
// air (3GPP TS 23.038: seven bits a character, or UCS2), and a modem, which takes and gives them as text (3GPP TS 27.007 7.15, AT+CUSD with the character
// set "GSM"). The characters stay those of the GSM alphabet on both sides: the phone server has the table. Host test: test/settings_test.cpp.
#ifndef PHELTSY_USSD_H
#define PHELTSY_USSD_H

struct TPheUssd
	{
	enum { KOctets = 160, KSeptets = 182, KDcsDefault = 15 };
	enum TState { ENoAction, EAnswerWanted, ENetworkEnded, EOtherClient, ENotSupported, ENetworkTimeout, EStates };	// <m> of +CUSD

	// the coding scheme says seven bits a character (the same reading as in the phone server); otherwise the octets are what they are
	static TBool SevenBit(TInt aDcs)
		{
		if (aDcs == 0x11)
			return EFalse;
		if ((aDcs & 0xC0) == 0x40)
			return (aDcs & 0x0C) != 0x04 && (aDcs & 0x0C) != 0x08;
		return (aDcs & 0xF4) != 0xF4;
		}
	static void Pack(const TDesC8& aText, TDes8& aOctets)
		{
		aOctets.Zero();
		TUint bits = 0;
		TInt n = 0;
		const TInt len = Min(aText.Length(), (TInt)KSeptets);
		for (TInt i = 0; i < len; ++i)
			{
			bits |= (TUint)(aText[i] & 0x7F) << n;
			for (n += 7; n >= 8; n -= 8, bits >>= 8)
				aOctets.Append((TUint8)(bits & 0xFF));
			}
		if (n == 1)									// seven bits are free: a carriage return, or they would read as one more character
			bits |= 0x0D << 1;
		if (n)
			aOctets.Append((TUint8)(bits & 0xFF));
		}
	static void Unpack(const TDesC8& aOctets, TDes8& aText)
		{
		aText.Zero();
		TUint bits = 0;
		TInt n = 0;
		for (TInt i = 0; i < aOctets.Length() && aText.Length() < aText.MaxLength(); ++i)
			{
			bits |= (TUint)(TUint8)aOctets[i] << n;
			for (n += 8; n >= 7 && aText.Length() < aText.MaxLength(); n -= 7, bits >>= 7)
				aText.Append((TUint8)(bits & 0x7F));
			}
		if (aText.Length() && aText.Length() % 8 == 0 && aText[aText.Length() - 1] == 0x0D)
			aText.SetLength(aText.Length() - 1);
		}
	// AT+CUSD=1,"<text>",15. KErrArgument for a character that would end the text or the command
	static TInt Command(const TDesC8& aText, TDes8& aCmd)
		{
		if (!aText.Length() || aText.Length() > KSeptets)
			return KErrArgument;
		aCmd.Copy(_L8("AT+CUSD=1,\""));
		for (TInt i = 0; i < aText.Length(); ++i)
			{
			if (aText[i] < 0x20 || aText[i] > 0x7E || aText[i] == '"')
				return KErrArgument;
			aCmd.Append(aText[i]);
			}
		aCmd.Append(_L8("\",15"));
		return KErrNone;
		}
	// the network's text may hold line ends: a +CUSD line is over when its quotes are closed and only the coding scheme follows
	static TBool Open(const TDesC8& aLine)
		{
		if (!Starts(aLine))
			return EFalse;
		const TInt first = aLine.Locate('"'), last = aLine.LocateReverse('"');
		if (first < 0)
			return EFalse;
		if (first == last)
			return ETrue;
		const TPtrC8 rest(aLine.Mid(last + 1));
		if (!rest.Length())
			return EFalse;
		for (TInt i = 1; i < rest.Length(); ++i)
			if (rest[i] < '0' || rest[i] > '9')
				return ETrue;
		return rest[0] != ',' || rest.Length() < 2 || rest.Length() > 4;
		}
	static TBool Starts(const TDesC8& aLine) { return aLine.Length() >= 8 && aLine.Left(7).Compare(_L8("+CUSD: ")) == 0; }
	// +CUSD: <m>[,"<text>"[,<dcs>]] -> the state, the octets as they came over the air and their coding scheme; EFalse = no such line
	static TBool Parse(const TDesC8& aLine, TInt& aState, TDes8& aOctets, TInt& aDcs)
		{
		aOctets.Zero();
		aDcs = KDcsDefault;
		if (!Starts(aLine))
			return EFalse;
		aState = aLine[7] - '0';
		if (aState < 0 || aState >= EStates || (aLine.Length() > 8 && aLine[8] != ','))
			return EFalse;
		const TInt first = aLine.Locate('"'), last = aLine.LocateReverse('"');
		if (first < 0 || first == last)
			return ETrue;
		const TPtrC8 text(aLine.Mid(first + 1, last - first - 1)), rest(aLine.Mid(last + 1));
		if (rest.Length() > 1)
			{
			TInt dcs = 0;
			for (TInt i = 1; i < rest.Length() && rest[i] >= '0' && rest[i] <= '9' && dcs < 256; ++i)
				dcs = dcs * 10 + (rest[i] - '0');
			if (dcs < 256)
				aDcs = dcs;
			}
		if (SevenBit(aDcs) || !FromHex(text, aOctets))
			{
			if (!SevenBit(aDcs))
				aDcs = KDcsDefault;					// not the digits they should be: the plain text, then
			Pack(text, aOctets);
			}
		return ETrue;
		}
private:
	static TInt Digit(TInt c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }
	static TBool FromHex(const TDesC8& aHex, TDes8& aOctets)
		{
		if (aHex.Length() % 2)
			return EFalse;
		for (TInt i = 0; i < aHex.Length(); i += 2)
			{
			const TInt a = Digit(aHex[i]), b = Digit(aHex[i + 1]);
			if (a < 0 || b < 0)
				{
				aOctets.Zero();
				return EFalse;
				}
			if (aOctets.Length() < KOctets)
				aOctets.Append((TUint8)(a * 16 + b));
			}
		return ETrue;
		}
	};

#endif
