// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// alfdecoderserverclient_null.cpp — OURS (not Symbian source): a null ALF effect observer with the
// REAL alfdecoderserverclientu.def ordinal table, built from the real mmp (nosrc).
//
// RCL_3 eikcoctl (AknClearer.cpp) registers the screen clearer as ALF's "distraction window".
// No ALF server here -> the observer is an empty object, the composition client base an idle one (below).
// Everything else stays a loud unimpl stub.
#include <alf/alfcompositionutility.h>

CAlfEffectObserver::CAlfEffectObserver()
	{
	}

EXPORT_C CAlfEffectObserver* CAlfEffectObserver::NewL()
	{
	return new (ELeave) CAlfEffectObserver;
	}

EXPORT_C CAlfEffectObserver::~CAlfEffectObserver()
	{
	}

EXPORT_C TInt CAlfEffectObserver::ActiveEffectsCount()
	{
	return 0;
	}

EXPORT_C void CAlfEffectObserver::SubscribeCallbackL(MAlfEffectObserver*, TInt, TInt)
	{
	}

EXPORT_C void CAlfEffectObserver::SetDistractionWindow(const RWindowTreeNode&, TInt)
	{
	}

// The composition client base: its constructor is inline in the header, so a client that derives from it (eikcoctl)
// imports its vtable (the .def's _ZTV25CAlfCompositionClientBase). A 32-bit image resolves that ordinal to the loud
// unimpl stub; a 64-bit image needs a real entry, and the null server has no events: the object never completes.
EXPORT_C CAlfCompositionClientBase::~CAlfCompositionClientBase()
	{
	Cancel();
	}

EXPORT_C void CAlfCompositionClientBase::HandleEventL(TInt, TAny*)
	{
	}

EXPORT_C TInt CAlfCompositionClientBase::RunError(TInt)
	{
	return KErrNone;
	}

void CAlfCompositionClientBase::RunL()
	{
	}

void CAlfCompositionClientBase::DoCancel()
	{
	}
