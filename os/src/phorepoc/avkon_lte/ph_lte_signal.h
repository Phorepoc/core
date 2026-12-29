// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// The LTE states of the signal pane. avkon.hrh ends with HSDPA (0x500...0x506); these follow in the same block and the same order,
// so they travel through the functions for HSDPA (CAknSignalNotify::SetHsdpaStateL, CAknSignalPane::ShowHsdpaIcon) unchanged.
#ifndef PH_LTE_SIGNAL_H
#define PH_LTE_SIGNAL_H

enum
	{
	EPheSignalLteIndicatorOff = 0x510,
	EPheSignalLteIndicatorAvailable,
	EPheSignalLteIndicatorAttached,
	EPheSignalLteIndicatorEstablishingContext,
	EPheSignalLteIndicatorContext,
	EPheSignalLteIndicatorSuspended,
	EPheSignalLteIndicatorMultipdp
	};

#endif
