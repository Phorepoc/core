// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL mpxpodcastdbplugin.cpp (podcast database plug-in) with its file server session closed last, see ph_fs_at_end.h. The
// headers mpxpodcastdbplugin.h includes come first: only its own member gets the other type.
#include <badesca.h>
#include <mpxcommonframeworkdefs.h>
#include <mpxcollectionframeworkdefs.h>
#include <mpxcollectionplugin.h>
#include <mpxcollectionpath.h>
#include <mpxmediageneraldefs.h>
#include <mpxpodcastdefs.h>
#include <mpxmessage2.h>
#include "mpxdbactivetask.h"
#include "ph_fs_at_end.h"
#define RFs RPhFsAtEnd
#include "mpxpodcastdbplugin.h"
#undef RFs
#include <symbian-rcl3/oss.FCL.sf.app.musicplayer/mpxplugins/serviceplugins/collectionplugins/mpxsqlitepodcastdbplugin/src/mpxpodcastdbplugin.cpp>
