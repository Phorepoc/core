/*
* Copyright (c) 2026 The Phorepoc Authors.
* This program and the accompanying materials are made available under the terms of the Eclipse Public License v2.0,
* available at https://www.eclipse.org/legal/epl-2.0/
* This Source Code may also be made available under the following Secondary Licenses when the conditions for such
* availability set forth in the Eclipse Public License, v. 2.0 are satisfied: GNU General Public License, version 2 or later.
*
* SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
*
* Description: see pictureturn.h. The finished small bitmap is turned, not the picture while it is decoded: the JPEG decoder's
* own EOptionAutoRotate needs 21 s for 12 megapixels where the plain decoding needs less than 0.1 s.
*/

#include "pictureturn.h"
#include <e32base.h>
#include <f32file.h>
#include <fbs.h>

const TInt KStartOfFile = 64 * 1024;
_LIT8(KExifHead, "Exif\0\0");

TInt PictureTurn::Orientation(RFile& aFile)
	{
	TInt orientation = 1;
	TRAP_IGNORE(orientation = FileOrientationL(aFile));
	return orientation;
	}

TInt PictureTurn::Orientation(RFs& aFs, const TDesC& aName)
	{
	RFile file;
	if (file.Open(aFs, aName, EFileRead | EFileShareReadersOnly) != KErrNone && file.Open(aFs, aName, EFileRead | EFileShareAny) != KErrNone)
		{
		return 1;
		}
	const TInt orientation = Orientation(file);
	file.Close();
	return orientation;
	}

TInt PictureTurn::FileOrientationL(RFile& aFile)
	{
	TInt position = 0;
	User::LeaveIfError(aFile.Seek(ESeekCurrent, position));
	HBufC8* start = HBufC8::NewLC(KStartOfFile);
	TPtr8 ptr(start->Des());
	const TInt err = aFile.Read(0, ptr, KStartOfFile);
	User::LeaveIfError(aFile.Seek(ESeekStart, position));
	User::LeaveIfError(err);
	const TInt orientation = Orientation(*start);
	CleanupStack::PopAndDestroy(start);
	return orientation;
	}

// Looks for the one tag. CExifRead is no help here: it refuses a file without the Exif directory or (by default) without every
// mandatory tag, and many edited pictures have only the orientation.
TInt PictureTurn::Orientation(const TDesC8& aStart)
	{
	const TInt length = aStart.Length();
	if (length < 4 || aStart[0] != 0xFF || aStart[1] != 0xD8)
		{
		return 1;	// not a JPEG
		}
	TInt pos = 2;
	while (pos + 4 <= length && aStart[pos] == 0xFF)
		{
		const TInt marker = aStart[pos + 1];
		const TInt segment = aStart[pos + 2] << 8 | aStart[pos + 3];
		if (marker == 0xDA || segment < 2)
			{
			break;	// the picture itself starts, or nonsense
			}
		if (marker == 0xE1 && segment >= 16 && pos + 18 <= length && aStart.Mid(pos + 4, 6) == KExifHead())
			{
			const TPtrC8 tiff(aStart.Mid(pos + 10, Min(segment - 8, length - pos - 10)));
			const TBool little = tiff[0] == 'I';
			const TUint32 first = Number(tiff, 4, 4, little);
			if (first > TUint32(tiff.Length() - 2))
				{
				break;
				}
			const TInt tags = Number(tiff, first, 2, little);
			for (TInt i = 0; i < tags; ++i)
				{
				const TInt tag = first + 2 + i * 12;
				if (tag + 12 > tiff.Length())
					{
					break;
					}
				if (Number(tiff, tag, 2, little) == 0x0112)
					{
					const TInt value = Number(tiff, tag + 8, 2, little);
					return value >= 1 && value <= 8 ? value : 1;
					}
				}
			break;
			}
		pos += 2 + segment;
		}
	return 1;
	}

// A number of the TIFF structure; the caller has checked that it lies inside.
TUint32 PictureTurn::Number(const TDesC8& aData, TInt aPos, TInt aBytes, TBool aLittle)
	{
	TUint32 value = 0;
	for (TInt i = 0; i < aBytes; ++i)
		{
		value = value << 8 | aData[aLittle ? aPos + aBytes - 1 - i : aPos + i];
		}
	return value;
	}

// Each pixel goes to its place in the upright bitmap. EXIF: 2 = mirrored, 3 = upside down, 4 = both, 5 = mirrored and lying,
// 6 = to be turned clockwise, 7 = mirrored and lying the other way, 8 = to be turned anticlockwise.
void PictureTurn::TurnL(CFbsBitmap& aBitmap, TInt aOrientation)
	{
	if (aOrientation < 2 || aOrientation > 8)
		{
		return;
		}
	TInt bytes = 0;
	switch (aBitmap.DisplayMode())
		{
	case EGray256:
		bytes = 1;
		break;
	case EColor4K:
	case EColor64K:
		bytes = 2;
		break;
	case EColor16M:
		bytes = 3;
		break;
	case EColor16MU:
	case EColor16MA:
	case EColor16MAP:
		bytes = 4;
		break;
	default:
		User::Leave(KErrNotSupported);
		}
	const TSize from(aBitmap.SizeInPixels());
	CFbsBitmap* turned = new (ELeave) CFbsBitmap();
	CleanupStack::PushL(turned);
	User::LeaveIfError(turned->Create(Lying(aOrientation) ? TSize(from.iHeight, from.iWidth) : from, aBitmap.DisplayMode()));
	const TInt fromStride = aBitmap.DataStride();
	const TInt toStride = turned->DataStride();
	const TInt right = from.iWidth - 1;
	const TInt bottom = from.iHeight - 1;
	// where the pixel (0,0) goes, and the steps for the next pixel and the next line
	TPoint origin;
	TPoint stepX;
	TPoint stepY;
	switch (aOrientation)
		{
	case 2: origin.SetXY( right, 0 );      stepX.SetXY( -1, 0 ); stepY.SetXY( 0, 1 );  break;
	case 3: origin.SetXY( right, bottom ); stepX.SetXY( -1, 0 ); stepY.SetXY( 0, -1 ); break;
	case 4: origin.SetXY( 0, bottom );     stepX.SetXY( 1, 0 );  stepY.SetXY( 0, -1 ); break;
	case 5: origin.SetXY( 0, 0 );          stepX.SetXY( 0, 1 );  stepY.SetXY( 1, 0 );  break;
	case 6: origin.SetXY( bottom, 0 );     stepX.SetXY( 0, 1 );  stepY.SetXY( -1, 0 ); break;
	case 7: origin.SetXY( bottom, right ); stepX.SetXY( 0, -1 ); stepY.SetXY( -1, 0 ); break;
	default: origin.SetXY( 0, right );     stepX.SetXY( 0, -1 ); stepY.SetXY( 1, 0 );  break;
		}
	aBitmap.BeginDataAccess();
	turned->BeginDataAccess();
	const TUint8* source = reinterpret_cast<const TUint8*>(aBitmap.DataAddress());
	TUint8* target = reinterpret_cast<TUint8*>(turned->DataAddress());
	const TInt nextPixel = stepX.iX * bytes + stepX.iY * toStride;
	for (TInt y = 0; y < from.iHeight; ++y)
		{
		const TUint8* read = source + y * fromStride;
		TUint8* write = target + (origin.iX + y * stepY.iX) * bytes + (origin.iY + y * stepY.iY) * toStride;
		for (TInt x = 0; x < from.iWidth; ++x)
			{
			for (TInt i = 0; i < bytes; ++i)
				{
				write[i] = read[i];
				}
			read += bytes;
			write += nextPixel;
			}
		}
	turned->EndDataAccess();
	aBitmap.EndDataAccess(ETrue);
	aBitmap.Reset();
	User::LeaveIfError(aBitmap.Duplicate(turned->Handle()));
	CleanupStack::PopAndDestroy(turned);
	}
