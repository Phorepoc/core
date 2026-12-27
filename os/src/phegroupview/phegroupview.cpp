// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// phegroupview.cpp -- the client side of phorepoc/phegroupview.h. The server runs in ALFRED (toolchain/shims/alf_fix/ph_groupview.cpp).

#include <phorepoc/phegroupview.h>
#include "phegroupviewsrv.h"

EXPORT_C TInt RPheGroupView::Connect()
	{
	const TInt r = CreateSession(KPheGroupViewServer, TVersion(KPheGroupViewMajor, KPheGroupViewMinor, 0), 2);
	return r == KErrNotFound ? KErrNotSupported : r;
	}

EXPORT_C TInt RPheGroupView::Subscribe(TInt aWindowGroupId)
	{
	return SendReceive(EPheGroupViewSubscribe, TIpcArgs(aWindowGroupId));
	}

EXPORT_C TInt RPheGroupView::Unsubscribe(TInt aWindowGroupId)
	{
	return SendReceive(EPheGroupViewUnsubscribe, TIpcArgs(aWindowGroupId));
	}

EXPORT_C void RPheGroupView::NextPicture(TPheGroupPicture& aPicture, TRequestStatus& aStatus)
	{
	iReply.Set(reinterpret_cast<TUint8*>(&aPicture), 0, sizeof(aPicture));
	SendReceive(EPheGroupViewNext, TIpcArgs(&iReply), aStatus);
	}

EXPORT_C void RPheGroupView::CancelNextPicture()
	{
	SendReceive(EPheGroupViewCancelNext);
	}

EXPORT_C void RPheGroupView::NotifyOnScreen(TInt aWindowGroupId, TBool aOnScreen, TRequestStatus& aStatus)
	{
	SendReceive(EPheGroupViewNotifyOnScreen, TIpcArgs(aWindowGroupId, aOnScreen), aStatus);
	}

EXPORT_C void RPheGroupView::CancelNotifyOnScreen()
	{
	SendReceive(EPheGroupViewCancelNotifyOnScreen);
	}
