// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL mpxdbplugin.cpp (music database plug-in) with its file server session closed last, see ph_fs_at_end.h. The headers
// mpxdbplugin.h includes come first: only its own member gets the other type.
#include <badesca.h>
#include <mpxcommonframeworkdefs.h>
#include <mpxcollectionframeworkdefs.h>
#include <mpxcollectionplugin.h>
#include <mpxcollectionpath.h>
#include <mpxmediageneraldefs.h>
#include <mpxmessage2.h>
#include "mpxdbactivetask.h"
#include "ph_fs_at_end.h"
#define RFs RPhFsAtEnd
#include "mpxdbplugin.h"
#undef RFs
#ifdef __LP64__
#include "../lp64_src/symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/collectionplugins/mpxsqlitedbplugin/src/mpxdbplugin.cpp"
#else
#include <symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/collectionplugins/mpxsqlitedbplugin/src/mpxdbplugin.cpp>
#endif
