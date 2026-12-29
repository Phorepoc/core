// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL aknsignal.cpp; the last state it accepts is the last one of LTE (ph_lte_signal.h), and the sign blinks while
// an LTE connection is being set up, as it does for HSDPA.
#include <avkon.hrh>
#include "ph_lte_signal.h"
#define EAknSignalHsdpaIndicatorMultipdp EPheSignalLteIndicatorMultipdp
#define EAknSignalHsdpaIndicatorEstablishingContext \
	( aHsdpaIconState == EPheSignalLteIndicatorEstablishingContext ? aHsdpaIconState : EAknSignalHsdpaIndicatorEstablishingContext )
#include <symbian-rcl3/oss.FCL.sf.mw.classicui/uifw/AvKon/src/aknsignal.cpp>
