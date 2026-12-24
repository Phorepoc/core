// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL cmdcreateswp.cpp (the start-up list's "create a system-wide property") with its state manager session non-blocking, see
// ph_ssm_call.h. Execute's CompleteRequest(iStatus, iSsm.Connect()) becomes connect + register as one asynchronous call, so the mapping
// is registered just before RunL defines the property instead of just after. Nothing outside this file reads the class's fields.
#include <s32strm.h>
#include <barsread2.h>
#include <f32file.h>
#include <e32property.h>
#include "ssmcommandbase.h"
#include "ph_ssm_call.h"
#define RSsmStateManager RPhSsm
#include "cmdcreateswp.h"
#undef RSsmStateManager
#include "ssmdebug.h"
#include "ssmpanic.h"
#include "ssmcommandparameters.h"
#define CompleteRequest(aStatus, aConnect) iSsm.StartRegister(aStatus, iSwpInfo.Key(), iFileName)
#define Cancel() (iSsm.Abandon(), CActive::Cancel())
#include <symbian-2010/oss.FCL.sf.os.devicesrv/sysstatemgmt/systemstatemgr/cmd/src/cmdcreateswp.cpp>
