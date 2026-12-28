// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// ph_fatcase.h -- OURS: small letters in short FAT names. Windows and Linux store a name such as "readme.txt" as a short entry in capitals and write
// no long name for it: byte 12 of the entry says which part is in small letters. Without that byte such files of a card written on a PC were listed
// in capitals, and a program that compares names with case did not find them.
#ifndef PH_FATCASE_H
#define PH_FATCASE_H

#include "sl_std.h"

const TInt KPhFatCaseByte = 12;
const TUint8 KPhFatNameSmall = 0x08;
const TUint8 KPhFatExtSmall = 0x10;

// aName: the short name of aEntry, converted to Unicode already (in some code pages a byte that looks like a letter is half a character)
inline void PhFatCase(const TFatDirEntry& aEntry, TDes& aName)
	{
	const TUint8 flags = reinterpret_cast<const TUint8*>(&aEntry)[KPhFatCaseByte];
	if (!(flags & (KPhFatNameSmall | KPhFatExtSmall)))
		return;
	TInt dot = aName.LocateReverse('.');
	if (dot == KErrNotFound)
		dot = aName.Length();
	if (flags & KPhFatNameSmall)
		aName.LeftTPtr(dot).LowerCase();
	if (flags & KPhFatExtSmall)
		aName.MidTPtr(dot).LowerCase();
	}

// an entry that gets another name must not keep the letters of the old one
inline void PhFatCaseNone(TFatDirEntry& aEntry)
	{
	reinterpret_cast<TUint8*>(&aEntry)[KPhFatCaseByte] &= (TUint8)~(KPhFatNameSmall | KPhFatExtSmall);
	}

#endif
