// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL cmdreqswpchange.cpp (the start-up list's "request a system-wide property change") with its state manager session
// non-blocking, see ph_ssm_call.h: connect, request and cancel no longer wait for the state manager's thread. Nothing outside this file
// reads the class's fields.
#include <s32strm.h>
#include <barsread2.h>
#include "ssmdeferrablecommand.h"
#include "ph_ssm_call.h"
#define RSsmStateManager RPhSsm
#include "cmdreqswpchange.h"
#undef RSsmStateManager
#include <symbian-2010/oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstatemgr/cmd/src/cmdreqswpchange.cpp>
