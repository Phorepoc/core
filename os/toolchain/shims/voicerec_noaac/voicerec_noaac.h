/*
* Copyright (c) 2026 Phorepoc contributors.
* SPDX-License-Identifier: EPL-1.0
*
* Voice Recorder: the 2010 product variant declares an AAC encoder (__AAC_ENCODER_PLUGIN) that was never published. With it the application
* offers "High" as an .mp4 recording, which no controller can make ("Feature is not supported"). Without it "High" is a .wav recording, the
* application's own choice for a product without the encoder (voicerecorder.hrh). Included ahead of every source file of the application.
*/
#ifndef VOICEREC_NOAAC_H
#define VOICEREC_NOAAC_H
#include <bldvariant.hrh>
#undef __AAC_ENCODER_PLUGIN
#endif
