// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL SplashScreen.cpp with one addition. The picture (os/data/icons/system/qgn_startup_screen.svg) is drawn in the
// middle of the window at its own proportions, and on a screen of another shape the original leaves the rest in the default brush
// colour, white. The window is cleared in the picture's background colour instead: the brush is set where Draw() sets its
// clipping rectangle (the one use of that call in the file), just before it clears.
#include <w32std.h>
#include "ph_startup_colour.h"
#define SetClippingRect(aRect) SetBrushColor(PH_STARTUP_BACKGROUND); gc->SetClippingRect(aRect)
#ifdef __LP64__
#include "../lp64_src/symbian-rcl3/oss.FCL.sf.mw.appsupport/startupservices/SplashScreen/src/SplashScreen.cpp"
#else
#include <symbian-rcl3/oss.FCL.sf.mw.appsupport/startupservices/SplashScreen/src/SplashScreen.cpp>
#endif
