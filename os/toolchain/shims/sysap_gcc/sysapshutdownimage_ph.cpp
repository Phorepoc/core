// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL SysApShutdownImage.cpp with one addition, as in ../splashscreen/splashscreen_ph.cpp: the window around the
// shutdown picture is cleared in the picture's background colour, not in the default white. The brush is set after each
// BeginRedraw(). The window has that colour from its creation on (the one CreateWindowL()), and Draw() clears with it instead of its
// own white: the picture is read after the first drawing, so every shutdown began with a white frame.
#include <aknappui.h>
#include <AknIconUtils.h>
#include <AknUtils.h>
#include <coemain.h>
#include <w32std.h>
#include "../splashscreen/ph_startup_colour.h"
#undef KRgbWhite
#define KRgbWhite PH_STARTUP_BACKGROUND
#define BeginRedraw(...) BeginRedraw(__VA_ARGS__); gc.SetBrushColor(PH_STARTUP_BACKGROUND)
#define CreateWindowL() CreateWindowL(); Window().SetBackgroundColor(PH_STARTUP_BACKGROUND)
#include <symbian-rcl3/oss.FCL.sf.mw.appsupport/coreapplicationuis/SysAp/Src/SysApShutdownImage.cpp>
