// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// ph_groupview.h -- OURS: what alfbridge_ph.cpp calls to serve live pictures of window groups (ph_groupview.cpp).
#ifndef PH_GROUPVIEW_H
#define PH_GROUPVIEW_H
#include <e32std.h>

class CAlfBridge;
class CHuiVisual;

void PhGroupViewStart(CAlfBridge& aBridge);		// ALFRED's bridge is ready: the server starts in its thread
void PhGroupViewStop();
void PhGroupViewPosted(CHuiVisual& aWindow);	// drawing commands arrived for this window
void PhGroupViewRefresh();						// a frame of the display begins; it is on the display when ALFRED's thread is free again
void PhGroupViewDispatched(TBool aDrawing);		// one command of the window server is done; EFalse: it may have changed a window's place or state
#endif
