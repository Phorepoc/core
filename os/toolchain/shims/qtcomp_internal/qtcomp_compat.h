/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */
// qtcomp_compat.h -- OURS: force-included into Qt Quick Components' symbian_internal sources. They name a few Avkon states of
// releases after the 2010 one (UMA signal states, the video-telephony recording indicator). This Avkon never sets them, so they
// get values outside every real range: the switch cases that name them are simply never taken.
#ifndef QTCOMP_COMPAT_H
#define QTCOMP_COMPAT_H
#define EAknIndicatorVtRecord                       0x7FFF0001
#define EAknSignalUmaIndicatorOff                   0x7FFF0101
#define EAknSignalUmaIndicatorAvailable             0x7FFF0102
#define EAknSignalUmaIndicatorAttached              0x7FFF0103
#define EAknSignalUmaIndicatorEstablishingContext   0x7FFF0104
#define EAknSignalUmaIndicatorContext               0x7FFF0105
#define EAknSignalUmaIndicatorMultipdp              0x7FFF0106
#define EAknSignalUmaIndicatorSuspended             0x7FFF0107
// ... and their bitmaps (avkon.mbg of the 2010 release has no UMA set): the WCDMA ones, for cases that are never taken
#define EMbmAvkonQgn_indi_signal_uma_icon EMbmAvkonQgn_indi_signal_wcdma_icon
#define EMbmAvkonQgn_indi_signal_uma_icon_mask EMbmAvkonQgn_indi_signal_wcdma_icon_mask
#define EMbmAvkonQgn_indi_signal_uma_attach EMbmAvkonQgn_indi_signal_wcdma_attach
#define EMbmAvkonQgn_indi_signal_uma_attach_mask EMbmAvkonQgn_indi_signal_wcdma_attach_mask
#define EMbmAvkonQgn_indi_signal_uma_context EMbmAvkonQgn_indi_signal_wcdma_context
#define EMbmAvkonQgn_indi_signal_uma_context_mask EMbmAvkonQgn_indi_signal_wcdma_context_mask
#define EMbmAvkonQgn_indi_signal_uma_multipdp EMbmAvkonQgn_indi_signal_wcdma_multipdp
#define EMbmAvkonQgn_indi_signal_uma_multipdp_mask EMbmAvkonQgn_indi_signal_wcdma_multipdp_mask
#define EMbmAvkonQgn_indi_signal_uma_suspended EMbmAvkonQgn_indi_signal_wcdma_suspended
#define EMbmAvkonQgn_indi_signal_uma_suspended_mask EMbmAvkonQgn_indi_signal_wcdma_suspended_mask
#endif
