// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL windowserverplugins/openwfc/src/directgdigcwrapper.cpp with a visible text cursor (phtextcursor.h). DrawTextCursor has the
// only two uses of KRgbBlack in the file.
#include "directgdigcwrapper.h"
#include <s32mem.h>
#include <graphics/lookuptable.h>
#include <graphics/directgdidriver.h>
#include <graphics/directgdidrawablesource.h>
#include <graphics/sgresourceinternal.h>
#include "../phtextcursor.h"
#define KRgbBlack PH_TEXT_CURSOR_COLOR
// ... and the only use of iCursorRect, the stage's DrawRect(aTextCursorInfo.iCursorRect): the black half follows it
#define iCursorRect iCursorRect); PhDrawTextCursorEdge(*iContext, aTextCursorInfo.iTextCursorType, aTextCursorInfo.iCursorRect
#include <symbian-2010/oss.FCL.sf.os.graphics/windowing/windowserverplugins/openwfc/src/directgdigcwrapper.cpp>
