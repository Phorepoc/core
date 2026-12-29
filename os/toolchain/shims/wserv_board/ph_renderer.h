/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */

// ph_renderer.h -- OURS: the UI renderer switch ("UI renderer").
// WSERV (inifile_board.cpp) reads the developer-menu CenRep key and publishes the answer here; the alf clients that must work
// without an alf server (alf_fix/alfdecoderserverclient_ph.cpp) read it.
#ifndef PH_RENDERER_H
#define PH_RENDERER_H
#include <e32std.h>
// CenRep repository of the developer menu (src/phedevmenu/phedevmenu.h), key 4 = UI renderer (0 Classic, 1 Alfred)
#define PH_DEVMENU_REPO 0xE7015A01
#define PH_DEVMENU_KEY_RENDERER 4
// P&S: category = WSERV's own SID (UID3 0x10003B20), key 'PHR1'; value 0 = Classic, 1 = Alfred. Absent = the ROM has no switch.
#define PH_RENDERER_PS_CATEGORY 0x10003B20
#define PH_RENDERER_PS_KEY 0x50485231
// key 18 = the display resolution (0 = programs and shell at 360x640 and the display enlarges them, 1 = the display's own size)
#define PH_DEVMENU_KEY_RESOLUTION 18
#define PH_DEVMENU_KEY_RESOLUTION_TRIES 19	// starts at the native size that were not confirmed good (pheshellsel clears it)
// P&S, the same category, key 'PHN1': the resolution in use since the start (0 / 1). Absent = the image carries one mode table only.
#define PH_RESOLUTION_PS_KEY 0x50484E31
#endif
