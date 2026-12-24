// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL sanimctrl.cpp (the control that shows the start-up / shutdown animation) in the start-up picture's background colour.
// Its own colour is the animation plug-in's, and white while no animation is loaded: one white frame before the home screen.
#include <w32std.h>
#include <coecntrl.h>
#include "ph_startup_colour.h"
#define SetBrushColor(aColour) SetBrushColor(PH_STARTUP_BACKGROUND)
#include <symbian-rcl3/oss.FCL.sf.mw.appsupport/startupservices/startupanimation/sanimctrl/src/sanimctrl.cpp>
