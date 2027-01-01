// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// cbalert.h -- official warnings the network sends to every phone in an area (cell broadcast, 3GPP TS 23.041): the pages of a message are put together,
// the text is decoded (TS 23.038), and a repetition is told from a new or changed message. The network repeats a warning for as long as it is valid.
#ifndef CBALERT_H
#define CBALERT_H

// ---- what the channel (message identifier) says, TS 23.041 9.4.1.2.2
struct TCbChannel
	{
	enum TKind { ENone, EEarthquake, ETsunami, EEarthquakeTsunami, EOther, ENational, EExtreme, ESevere, EMissingChild, EPublicSafety, ETest };
	static TKind Kind(TInt aId)
		{
		switch (aId)
			{
			case 4352: return EEarthquake;
			case 4353: return ETsunami;
			case 4354: return EEarthquakeTsunami;
			case 4355: return ETest;
			case 4356: return EOther;
			case 4396: case 4397: return EPublicSafety;
			case 4398: case 4399: return ETest;
			default: break;
			}
		if (aId < 4370 || aId > 4395)
			return ENone;
		switch (aId <= 4382 ? aId : aId - 13)			// 4383 to 4395: the same in a further language
			{
			case 4370: return ENational;
			case 4371: case 4372: return EExtreme;
			case 4379: return EMissingChild;
			case 4380: case 4381: case 4382: return ETest;		// monthly test, exercise, the operator's own
			default: return ESevere;
			}
		}
	// the user cannot switch these off
	static TBool Always(TInt aId) { const TKind k = Kind(aId); return k == ENational || (k >= EEarthquake && k <= EOther); }
	// the same text in another language, for those who read it: the message in the country's language comes on a channel of its own
	static TBool Further(TInt aId) { return (aId >= 4383 && aId <= 4395) || aId == 4397 || aId == 4399; }
	};

// ---- one page as the modem hands it on: 88 octets
struct TCbPage
	{
	enum { KOctets = 88, KHeader = 6, KText = KOctets - KHeader, KPages = 15 };
	TInt iSerial, iId, iDcs, iPage, iPages;
	TBool Read(const TDesC8& aOctets)
		{
		if (aOctets.Length() < KHeader || aOctets.Length() > KOctets)
			return EFalse;
		iSerial = Word(aOctets, 0);
		iId = Word(aOctets, 2);
		iDcs = Octet(aOctets, 4);
		iPages = Octet(aOctets, 5) & 15;
		iPage = Octet(aOctets, 5) >> 4;
		if (!iPages || !iPage)						// "exactly the same as page parameter 0001 0001"
			iPages = iPage = 1;
		return iPage <= iPages;
		}
	static TInt Octet(const TDesC8& a, TInt i) { return (TUint8)a[i]; }
	static TInt Word(const TDesC8& a, TInt i) { return Octet(a, i) << 8 | Octet(a, i + 1); }
	};

// ---- text, TS 23.038 section 5
struct TCbText
	{
	enum TAlphabet { ESeven, EEight, ETwo };
	static TAlphabet Alphabet(TInt aDcs, TBool& aLanguageFirst)
		{
		aLanguageFirst = aDcs == 0x10 || aDcs == 0x11;		// the text begins with the language
		if (aDcs == 0x11)
			return ETwo;
		const TInt group = aDcs >> 4;
		if ((group >= 4 && group <= 7) || group == 9)
			{
			const TInt a = (aDcs >> 2) & 3;
			return a == 2 ? ETwo : a == 1 ? EEight : ESeven;
			}
		if (group == 15)
			return aDcs & 4 ? EEight : ESeven;
		return ESeven;
		}
	// one page's text behind aTo. Padding at the end (carriage returns) is left out
	static void Append(const TDesC8& aText, TInt aDcs, TDes& aTo)
		{
		TBool language = EFalse;
		const TAlphabet a = Alphabet(aDcs, language);
		const TInt before = aTo.Length();
		if (a == ETwo)
			for (TInt i = language ? 2 : 0; i + 1 < aText.Length(); i += 2)
				Put(aTo, TCbPage::Word(aText, i));
		else if (a == ESeven)
			{
			TBool escape = EFalse;
			const TInt n = aText.Length() * 8 / 7;
			for (TInt i = 0; i < n; i++)
				{
				const TInt bit = i * 7, at = bit >> 3, shift = bit & 7;
				TInt c = TCbPage::Octet(aText, at) >> shift;
				if (shift > 1 && at + 1 < aText.Length())
					c |= TCbPage::Octet(aText, at + 1) << (8 - shift);
				c &= 127;
				if (language && i < 3)				// two letters and a carriage return
					continue;
				if (escape)
					{
					escape = EFalse;
					Put(aTo, Extended(c));
					}
				else if (c == 27)
					escape = ETrue;
				else
					Put(aTo, Basic(c));
				}
			}
		// (8 bit data has no text)
		TInt end = aTo.Length();
		while (end > before && (aTo[end - 1] == '\r' || aTo[end - 1] == 0))
			--end;
		aTo.SetLength(end);
		}

	// the language of a page as two letters (first << 8 | second), 0 = not said: TS 23.038 section 5
	static TInt Language(const TDesC8& aPage)
		{
		if (aPage.Length() < TCbPage::KHeader + 2)
			return 0;
		const TInt dcs = TCbPage::Octet(aPage, 4);
		if (dcs == 0x10 || dcs == 0x11)					// two letters, 7 bit, in front of the text
			{
			const TInt a = TCbPage::Octet(aPage, 6), b = TCbPage::Octet(aPage, 7);
			return (a & 127) << 8 | (a >> 7 | (b & 63) << 1);
			}
		static const char K[] = "deenitfresnlsvdaptfinoeltrhupl", K2[] = "cshearruis";
		if (dcs < 15)
			return K[dcs * 2] << 8 | K[dcs * 2 + 1];
		if (dcs >= 0x20 && dcs <= 0x24)
			return K2[(dcs - 0x20) * 2] << 8 | K2[(dcs - 0x20) * 2 + 1];
		return 0;
		}

private:
	static void Put(TDes& aTo, TInt aChar)
		{
		if (aTo.Length() < aTo.MaxLength())
			aTo.Append((TText)aChar);
		}
	static TInt Basic(TInt c)
		{
		static const unsigned short K[128] = {
			'@', 0xA3, '$', 0xA5, 0xE8, 0xE9, 0xF9, 0xEC, 0xF2, 0xC7, '\n', 0xD8, 0xF8, '\r', 0xC5, 0xE5,
			0x394, '_', 0x3A6, 0x393, 0x39B, 0x3A9, 0x3A0, 0x3A8, 0x3A3, 0x398, 0x39E, ' ', 0xC6, 0xE6, 0xDF, 0xC9,
			' ', '!', '"', '#', 0xA4, '%', '&', '\'', '(', ')', '*', '+', ',', '-', '.', '/',
			'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', ':', ';', '<', '=', '>', '?',
			0xA1, 'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O',
			'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z', 0xC4, 0xD6, 0xD1, 0xDC, 0xA7,
			0xBF, 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o',
			'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z', 0xE4, 0xF6, 0xF1, 0xFC, 0xE0 };
		return K[c & 127];
		}
	static TInt Extended(TInt c)
		{
		switch (c)
			{
			case 0x0A: return '\n';
			case 0x14: return '^';
			case 0x28: return '{';
			case 0x29: return '}';
			case 0x2F: return '\\';
			case 0x3C: return '[';
			case 0x3D: return '~';
			case 0x3E: return ']';
			case 0x40: return '|';
			case 0x65: return 0x20AC;
			default: return Basic(c);
			}
		}
	};

// ---- the pages of the messages that are arriving, and what was shown already
class TCbMessages
	{
public:
	enum { KOpen = 4, KShown = 24, KChars = TCbPage::KPages * 93 };
	enum TResult { EWaits, EComplete, ERepeated, EDamaged };
	TCbMessages() : iClock(0), iShownAt(0)
		{
		for (TInt i = 0; i < KOpen; i++)
			iOpen[i].iUsed = 0;
		for (TInt i = 0; i < KShown; i++)
			iShown[i].iId = 0;
		}
	// EComplete: aId, aSerial and aText are the whole message. aNow in seconds
	TResult Add(const TDesC8& aOctets, TInt aNow, TInt& aId, TInt& aSerial, TDes& aText)
		{
		TCbPage p;
		if (!p.Read(aOctets))
			return EDamaged;
		aId = p.iId;
		aSerial = p.iSerial;
		for (TInt i = 0; i < KShown; i++)
			if (iShown[i].iId == p.iId && iShown[i].iSerial == p.iSerial && aNow - iShown[i].iTime < KDay)
				{
				iShown[i].iTime = aNow;				// as long as it is being sent it stays the same message
				return ERepeated;
				}
		TOpen& o = Find(p, aNow);
		if (o.iPages != p.iPages || o.iDcs != p.iDcs)
			return EDamaged;
		TPart& part = o.iPart[p.iPage - 1];
		part.iLength = aOctets.Length() - TCbPage::KHeader;
		for (TInt i = 0; i < part.iLength; i++)
			part.iText[i] = (TUint8)TCbPage::Octet(aOctets, TCbPage::KHeader + i);
		o.iGot |= 1 << (p.iPage - 1);
		o.iTime = aNow;
		if (o.iGot != (1 << o.iPages) - 1)
			return EWaits;
		aText.SetLength(0);
		for (TInt i = 0; i < o.iPages; i++)
			TCbText::Append(TPtrC8(o.iPart[i].iText, o.iPart[i].iLength), o.iDcs, aText);
		o.iUsed = 0;
		iShown[iShownAt].iId = p.iId;
		iShown[iShownAt].iSerial = p.iSerial;
		iShown[iShownAt].iTime = aNow;
		iShownAt = (iShownAt + 1) % KShown;
		return EComplete;
		}

private:
	enum { KDay = 24 * 3600, KPagesWait = 600 };
	struct TPart { TInt iLength; TUint8 iText[TCbPage::KText]; };
	struct TOpen { TInt iUsed, iId, iSerial, iDcs, iPages, iGot, iTime; TPart iPart[TCbPage::KPages]; };
	struct TShown { TInt iId, iSerial, iTime; };
	// the message this page belongs to; a new one takes the place that was used longest ago
	TOpen& Find(const TCbPage& aP, TInt aNow)
		{
		TInt old = 0;
		for (TInt i = 0; i < KOpen; i++)
			{
			TOpen& o = iOpen[i];
			if (o.iUsed && aNow - o.iTime >= KPagesWait)
				o.iUsed = 0;
			if (o.iUsed && o.iId == aP.iId && o.iSerial == aP.iSerial)
				{
				o.iUsed = ++iClock;
				return o;
				}
			if (o.iUsed < iOpen[old].iUsed)
				old = i;
			}
		TOpen& n = iOpen[old];
		n.iUsed = ++iClock;
		n.iId = aP.iId;
		n.iSerial = aP.iSerial;
		n.iDcs = aP.iDcs;
		n.iPages = aP.iPages;
		n.iGot = 0;
		n.iTime = aNow;
		return n;
		}
	TOpen iOpen[KOpen];
	TShown iShown[KShown];
	TInt iClock, iShownAt;
	};

#endif
