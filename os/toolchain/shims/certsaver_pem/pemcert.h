// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// pemcert.h -- the first certificate of a file in the text form (PEM) becomes its binary form (DER), in place. Anything else
// is left alone.
#ifndef PHOREPOC_PEMCERT_H
#define PHOREPOC_PEMCERT_H

#include <e32std.h>

inline TInt PemDigit(TUint aChar)
	{
	if (aChar >= 'A' && aChar <= 'Z')
		return aChar - 'A';
	if (aChar >= 'a' && aChar <= 'z')
		return aChar - 'a' + 26;
	if (aChar >= '0' && aChar <= '9')
		return aChar - '0' + 52;
	return aChar == '+' ? 62 : aChar == '/' ? 63 : -1;
	}

inline void PemToDer(TDes8& aFile)
	{
	_LIT8(KBegin, "-----BEGIN CERTIFICATE-----");
	_LIT8(KEnd, "-----END");
	const TInt begin = aFile.Find(KBegin);
	if (begin < 0)
		return;
	TInt from = begin + KBegin().Length();
	const TInt end = aFile.Mid(from).Find(KEnd);
	if (end < 0)
		return;
	TInt to = 0;				// (three bytes for four digits: never overtakes `from`)
	TUint bits = 0;
	TInt have = 0;
	for (const TInt stop = from + end; from < stop && aFile[from] != '='; ++from)
		{
		const TInt digit = PemDigit(aFile[from]);
		if (digit < 0)
			continue;			// (line ends)
		bits = (bits << 6) | digit;
		have += 6;
		if (have >= 8)
			{
			have -= 8;
			aFile[to++] = static_cast<TUint8>(bits >> have);
			}
		}
	aFile.SetLength(to);
	}

#endif
