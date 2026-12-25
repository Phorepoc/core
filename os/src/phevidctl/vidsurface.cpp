// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// vidsurface.cpp -- OURS: see vidsurface.h
#include <e32debug.h>
#include <hal.h>
#include <pixelformats.h>

#include "vidsurface.h"

TVidSurface::TVidSurface()
	: iId(TSurfaceId::CreateNullId()), iStride(0), iScreen(0), iNext(0), iManagerOpen(EFalse), iUpdateOpen(EFalse), iOpen(EFalse)
	{
	}

TInt TVidSurface::Create(const TSize& aPicture, TInt aScreen)
	{
	if (iOpen)
		return KErrAlreadyExists;
	if (aPicture.iWidth <= 0 || aPicture.iHeight <= 0)
		return KErrArgument;
	// more pixels than the display has would only be converted to be thrown away by the composer
	TInt x = 0, y = 0;
	HAL::Get(HAL::EDisplayXPixels, x);
	HAL::Get(HAL::EDisplayYPixels, y);
	const TInt longSide = Max(x, y), shortSide = Min(x, y);
	iSize = aPicture;
	if (shortSide > 0)
		{
		const TInt maxW = iSize.iWidth >= iSize.iHeight ? longSide : shortSide;
		const TInt maxH = iSize.iWidth >= iSize.iHeight ? shortSide : longSide;
		if (iSize.iWidth > maxW)
			iSize = TSize(maxW, iSize.iHeight * maxW / iSize.iWidth);
		if (iSize.iHeight > maxH)
			iSize = TSize(iSize.iWidth * maxH / iSize.iHeight, maxH);
		}
	iSize.iWidth = Max(2, iSize.iWidth & ~1);
	iSize.iHeight = Max(2, iSize.iHeight & ~1);
	const TInt r = DoCreate(aScreen);
	RDebug::Printf("PH: vc surface %dx%d for a picture of %dx%d r=%d", iSize.iWidth, iSize.iHeight, aPicture.iWidth, aPicture.iHeight, r);
	if (r != KErrNone)
		Close();
	return r;
	}

TInt TVidSurface::DoCreate(TInt aScreen)
	{
	TInt r = iManager.Open();
	if (r != KErrNone)
		return r;
	iManagerOpen = ETrue;
	RSurfaceManager::TSurfaceCreationAttributesBuf buf;
	RSurfaceManager::TSurfaceCreationAttributes& a = buf();
	a.iSize = iSize;
	a.iBuffers = EBuffers;
	a.iPixelFormat = EUidPixelFormatXRGB_8888;
	// whole 16x16 tiles, as tiled GPUs need of an imported buffer
	a.iStride = 4 * ((iSize.iWidth + 15) & ~15);
	a.iOffsetToFirstBuffer = 0;
	a.iOffsetBetweenBuffers = a.iStride * ((iSize.iHeight + 15) & ~15);
	a.iAlignment = RSurfaceManager::EPageAligned;
	a.iContiguous = ETrue;
	a.iCacheAttrib = RSurfaceManager::ECached;
	a.iMappable = ETrue;
	a.iHintCount = 0;
	a.iSurfaceHints = NULL;
	r = iManager.CreateSurface(buf, iId);
	if (r != KErrNone)
		{
		iId = TSurfaceId::CreateNullId();
		return r;
		}
	r = iManager.MapSurface(iId, iChunk);
	if (r != KErrNone)
		return r;
	for (TInt b = 0; b < EBuffers; ++b)
		{
		r = iManager.GetBufferOffset(iId, b, iOffset[b]);
		if (r != KErrNone)
			return r;
		}
	r = iUpdate.Connect();
	if (r != KErrNone)
		return r;
	iUpdateOpen = ETrue;
	iStride = a.iStride;
	iScreen = aScreen;
	iNext = 0;
	iOpen = ETrue;
	return KErrNone;
	}

TInt TVidSurface::Submit()
	{
	iManager.SynchronizeCache(iId, iNext, RSurfaceManager::ESyncBeforeNonCPURead);
	const TInt r = iUpdate.SubmitUpdate(iScreen, iId, iNext);
	iNext = (iNext + 1) % EBuffers;
	return r;
	}

void TVidSurface::Close()
	{
	if (iUpdateOpen)
		iUpdate.Close();
	iUpdateOpen = EFalse;
	iChunk.Close();
	if (!iId.IsNull())
		iManager.CloseSurface(iId);			// (the window server holds its own reference while the surface is on a window)
	iId = TSurfaceId::CreateNullId();
	if (iManagerOpen)
		iManager.Close();
	iManagerOpen = EFalse;
	iOpen = EFalse;
	}
