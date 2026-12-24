// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL xnbackgroundmanager.cpp (the home screen's background: wallpaper or the theme's picture) with one addition: its
// window has the start-up picture's background colour. When the first drawing comes before the theme is loaded, nothing is
// painted, and the window was seen in its default colour for one frame, white.
#include <coecntrl.h>
#include <coemain.h>
#include <w32std.h>
#include "../splashscreen/ph_startup_colour.h"
#define CreateWindowL() CreateWindowL(); Window().SetBackgroundColor(PH_STARTUP_BACKGROUND)
#include <symbian-rcl3/oss.FCL.sf.app.homescreen/idlehomescreen/xmluirendering/uiengine/src/xnbackgroundmanager.cpp>
