// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL AknSkinnableClock.cpp; the clock goes on while its program is in the background, so that its live view among the
// open applications shows the time and not the moment it was left. It draws once a minute and still stops with the display's light.
#include <avkon.hrh>
#include <AknDef.h>
const TInt KPheNoSuchMessage = KMinTInt;
#undef KAknFullOrPartialForegroundLost
#define KAknFullOrPartialForegroundLost KPheNoSuchMessage
#include <symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/src/AknSkinnableClock.cpp>
