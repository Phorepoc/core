// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// phegroupviewsrv.h -- what the client library (phegroupview.cpp) and the server in ALFRED (alf_fix/ph_groupview.cpp) share.
#ifndef PHEGROUPVIEWSRV_H
#define PHEGROUPVIEWSRV_H

#include <e32std.h>

_LIT(KPheGroupViewServer, "PheGroupView");
const TInt KPheGroupViewMajor = 1;
const TInt KPheGroupViewMinor = 0;

enum TPheGroupViewRequest
	{
	EPheGroupViewSubscribe,		// 0: window group id
	EPheGroupViewUnsubscribe,	// 0: window group id
	EPheGroupViewNext,			// 0: TPheGroupPicture, written on completion
	EPheGroupViewCancelNext,
	EPheGroupViewNotifyOnScreen,	// 0: window group id, 1: on or off
	EPheGroupViewCancelNotifyOnScreen
	};

#endif
