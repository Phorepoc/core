// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// ph_place.h -- OURS: the bridge command for a window group's place (phorepoc/phewgplace.h), from the window tree's model to the visuals.
// int 1 = the group's node, int 2 = x << 16 | y (signed), pointer = width << 16 | height; 0 = no place. It continues TAlfDecoderServerBindings.
#ifndef PH_PLACE_H
#define PH_PLACE_H
const TInt KPhAlfPlaceGroup = 0x5048;
// ... and for the scale of an enlarged group (phorepoc/phewgzoom.h), before its place: int 1 = the group's node, int 2 = x << 16 | y (signed), the program's
// 0,0 on the display; pointer = the scale, KPhZoomOne = no longer enlarged
const TInt KPhAlfZoomGroup = 0x5049;
// The flag of an enlarged group's root visual, a bit that THuiVisualFlag does not use. Its transformation is two steps, a move and the scale
const TInt KPhVisualFlagZoom = 0x8000;
// the enlarged group's root above a visual, NULL: its group is not enlarged (CHuiVisual is known where this is used)
template<class V> inline V* PhZoomRoot(const V* aVisual)
	{
	V* root = NULL;
	for (V* up = aVisual->Layout(); up; up = up->Layout())
		root = up;
	return root && (root->Flags() & KPhVisualFlagZoom) ? root : NULL;
	}
#endif
