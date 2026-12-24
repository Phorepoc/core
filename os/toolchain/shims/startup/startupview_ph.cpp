// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL startupview.cpp (the Startup application's empty view, in front for a moment between the start-up picture and the
// home screen) with the start-up picture's background colour where it had white: the colour of its window until it has
// drawn, and the colour it clears with while no skin is loaded.
#include <aknappui.h>
#include <AknsBasicBackgroundControlContext.h>
#include <AknsDrawUtils.h>
#include "../splashscreen/ph_startup_colour.h"
#undef KRgbWhite
#define KRgbWhite PH_STARTUP_BACKGROUND
#define CreateWindowL() CreateWindowL(); Window().SetBackgroundColor(PH_STARTUP_BACKGROUND)
#include <symbian-rcl3/oss.FCL.sf.mw.appsupport/startupservices/Startup/src/startupview.cpp>
