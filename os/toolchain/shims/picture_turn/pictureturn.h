/*
* Copyright (c) 2026 The Phorepoc Authors.
* This program and the accompanying materials are made available under the terms of the Eclipse Public License v2.0,
* available at https://www.eclipse.org/legal/epl-2.0/
* This Source Code may also be made available under the following Secondary Licenses when the conditions for such
* availability set forth in the Eclipse Public License, v. 2.0 are satisfied: GNU General Public License, version 2 or later.
*
* SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
*
* Description: which way up a camera held a JPEG (EXIF orientation), and turning a decoded bitmap upright. Compiled into each
* user (the corrected copies of the thumbnail decoder and of the image processor of Messages).
*/

#ifndef PICTURETURN_H
#define PICTURETURN_H

#include <e32std.h>

class CFbsBitmap;
class RFile;
class RFs;

NONSHARABLE_CLASS(PictureTurn)
	{
public:
	/** 1..8 as EXIF counts them; 1 = as stored, also for a file without the tag or of another type.
	    @param aStart the start of the file; 64 KB hold the tag in every valid JPEG */
	static TInt Orientation(const TDesC8& aStart);
	/** The same of an open file; its position is kept. 1 if it cannot be read. */
	static TInt Orientation(RFile& aFile);
	static TInt Orientation(RFs& aFs, const TDesC& aName);
	/** Whether width and height change places. */
	static inline TBool Lying(TInt aOrientation) { return aOrientation >= 5; }
	/** Turns a bitmap that was decoded as stored; it stays the same object with a new size. Leaves it alone on a leave. */
	static void TurnL(CFbsBitmap& aBitmap, TInt aOrientation);
private:
	static TInt FileOrientationL(RFile& aFile);
	static TUint32 Number(const TDesC8& aData, TInt aPos, TInt aBytes, TBool aLittle);
	};

#endif
