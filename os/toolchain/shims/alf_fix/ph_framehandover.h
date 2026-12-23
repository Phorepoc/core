// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// The end-of-frame hand-over between the two ALFRED threads that meet in CAlfHierarchyModel (alfhierarchymodel_ph.cpp).
//
// For every frame the window server sends one request (EAlfBridgerAsyncronousData) and waits for its completion. The streamer
// server thread receives that request; the ALFRED server thread reports that the frame's commands are processed. Either can come
// first, and whichever comes second has to complete the request. The original kept a stored message and a flag, and each
// thread tested the other's variable before it wrote its own, without a lock: with both tests before both writes the request
// was stored and the flag was set, nobody completed the request, and the window server waited for ever.
//
// Here both facts are one word, changed atomically:
//   0                 neither has come
//   KPhFrameCommitted the frame is processed, its request has not come yet
//   anything else     the handle of the request that waits for the frame
// A lock is no alternative: the ALFRED server thread calls in with the bridge's queue lock held, and the streamer server thread
// takes that lock while it holds the model's.
#ifndef PH_FRAMEHANDOVER_H
#define PH_FRAMEHANDOVER_H
#include <e32std.h>
#include <e32atomics.h>
#include "alfstreamerconsts.h"

const TUint32 KPhFrameCommitted = 1;		// never a message handle (those are aligned)

class TPhFrameRequest : public RMessagePtr2
	{
public:
	explicit TPhFrameRequest(TUint32 aHandle) { iHandle = (TInt)aHandle; }
	};

/** The request has come. ETrue: it is stored and the commit completes it. EFalse: the frame is processed already, the caller completes it. */
inline TBool PhFrameRequestStore(TBool& aWord, const RMessagePtr2& aMessage)
	{
	TUint32* const word = (TUint32*)&aWord;
	TUint32 old = __e32_atomic_load_acq32(word);
	while (!__e32_atomic_cas_ord32(word, &old, old == KPhFrameCommitted ? 0 : (TUint32)aMessage.Handle()))
		{
		}
	return old != KPhFrameCommitted;
	}

/** The frame is processed. ETrue: its request was waiting and is completed. EFalse: none was; aRemember = complete it when it comes. */
inline TBool PhFrameCommit(TBool& aWord, TBool aRemember)
	{
	TUint32* const word = (TUint32*)&aWord;
	TUint32 old = __e32_atomic_load_acq32(word);
	TUint32 next;
	do	{
		next = (old != 0 && old != KPhFrameCommitted) ? 0 : (aRemember ? KPhFrameCommitted : old);
		}
	while (!__e32_atomic_cas_ord32(word, &old, next));
	if (old == 0 || old == KPhFrameCommitted)
		return EFalse;
	TPhFrameRequest(old).Complete(EAlfBridgerAsyncronousData);
	return ETrue;
	}
#endif
