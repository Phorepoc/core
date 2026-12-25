// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// vidsurface.h -- OURS: the graphics surface phevidctl shows its pictures in when the client asked for one
// (MMMFVideoPlaySurfaceSupport): the client puts the surface behind its window, so its controls are drawn over the film.
// Pictures are paced by the controller's clock, so a buffer is written again two pictures after it left the display: no
// "displayed" notification is waited for (one stays pending while nothing composes, e.g. with the display off).
#ifndef VIDSURFACE_H
#define VIDSURFACE_H

#include <e32std.h>
#include <graphics/surface.h>
#include <graphics/surfacemanager.h>
#include <graphics/surfaceupdateclient.h>

class TVidSurface
	{
public:
	TVidSurface();
	/** Creates the surface for a picture of aPicture pixels: that size, or fitted into the display when it is larger. */
	TInt Create(const TSize& aPicture, TInt aScreen);
	void Close();
	TBool IsOpen() const { return iOpen; }
	const TSurfaceId& Id() const { return iId; }
	const TSize& Size() const { return iSize; }
	TInt Stride() const { return iStride; }
	/** The buffer to write the next picture into (32 bits per pixel, XRGB). */
	TUint8* Buffer() const { return iChunk.Base() + iOffset[iNext]; }
	/** Shows the buffer just written. */
	TInt Submit();

private:
	TInt DoCreate(TInt aScreen);
	enum { EBuffers = 3 };
	RSurfaceManager iManager;
	RSurfaceUpdateSession iUpdate;
	RChunk iChunk;
	TSurfaceId iId;
	TSize iSize;
	TInt iStride;
	TInt iScreen;
	TInt iOffset[EBuffers];
	TInt iNext;
	TBool iManagerOpen;
	TBool iUpdateOpen;
	TBool iOpen;
	};

#endif
