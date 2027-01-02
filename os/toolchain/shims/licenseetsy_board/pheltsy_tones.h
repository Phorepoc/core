// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-1.0

// pheltsy_tones.h -- a string of keys sent during a call (DTMF), cut into what goes to the modem in one command (AT+VTS, 3GPP TS 27.007 C.2.11), pauses
// ('p' or ',': 3 seconds, 3GPP TS 22.101 A.21) and places where the user has to say "go on" ('w').
#ifndef PHELTSY_TONES_H
#define PHELTSY_TONES_H

struct TPheTones
	{
	enum TPart { ETones, EPause, EWait, EEnd };
	enum { KRun = 16 };
	static TInt Tone(TInt aCh)								// the key as the modem wants it, 0 = none
		{
		if ((aCh >= '0' && aCh <= '9') || aCh == '*' || aCh == '#' || (aCh >= 'A' && aCh <= 'D'))
			return aCh;
		return aCh >= 'a' && aCh <= 'd' ? aCh - 'a' + 'A' : 0;
		}
	// the part at aAt, which moves behind it. Anything else in the string (blanks, dashes) is passed over
	static TPart Next(const TDesC& aText, TInt& aAt, TDes8& aRun)
		{
		aRun.Zero();
		for (; aAt < aText.Length(); ++aAt)
			{
			const TInt ch = aText[aAt], tone = Tone(ch);
			if (tone)
				{
				if (aRun.Length() == KRun)
					return ETones;
				aRun.Append((TUint8)tone);
				}
			else if (ch == 'p' || ch == 'P' || ch == ',' || ch == 'w' || ch == 'W')
				{
				if (aRun.Length())
					return ETones;
				++aAt;
				return ch == 'w' || ch == 'W' ? EWait : EPause;
				}
			}
		return aRun.Length() ? ETones : EEnd;
		}
	static void Command(const TDesC8& aRun, TDes8& aCmd)
		{
		aCmd.Copy(_L8("AT+VTS=\""));
		aCmd.Append(aRun);
		aCmd.Append('"');
		}
	// one more key into a command that has not gone out yet
	static TBool Add(TDes8& aCmd, TInt aTone)
		{
		if (aCmd.Length() >= 8 + KRun + 1 || aCmd.Length() < 9)
			return EFalse;
		aCmd.SetLength(aCmd.Length() - 1);
		aCmd.Append((TUint8)aTone);
		aCmd.Append('"');
		return ETrue;
		}
	};

#endif
