// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// pheled.h -- the status LED for programs, and its settings
//
// A program shows a light of its own through Symbian's light interface, CHWRMLight (hwrmlight.h, hwrmlightclient.lib);
// no capability is needed. The status LED is the target KPheLedTarget:
//
//	CHWRMLight* light = CHWRMLight::NewL();
//	THWRMLightColor green = { 0, 255, 0 };
//	light->LightBlinkL(KPheLedTarget, KHWRMInfiniteDuration, 200, 1800, KHWRMDefaultIntensity, green);
//	...
//	light->LightOffL(KPheLedTarget);
//	delete light;
//
//  - LightOnL = a steady light, LightBlinkL = a flashing one (the two times are milliseconds, 0 and 0 = the usual flash).
//    Without a colour the one of the settings is used. LEDs without brightness steps ignore the intensity.
//  - The light goes off when its time is over, with LightOffL, when the CHWRMLight object is deleted and when the program ends.
//  - A device without a status LED leaves with KErrNotSupported.
//  - The LED shows one thing at a time: a low battery, missed calls and unread messages come before the light of a program.
//    The user can switch the lights of programs off: that is no error.
//  - The torch, the bright LED beside the camera, is the target KPheTorchTarget: on or off, nothing else. It goes on only
//    when it is the one target of the call, so that "all lights on" does not light it. A device without one leaves with
//    KErrNotSupported.
//  - Every flash wakes the processor twice. Prefer long pauses to short ones; times below KPheLedMinMs are made longer.
#ifndef PHELED_H
#define PHELED_H

#include <e32cmn.h>
#include "pheledlogic.h"

const TInt KPheLedTarget = 0x10;				// = CHWRMLight::ECustomTarget1
const TInt KPheTorchTarget = 0x20;				// = CHWRMLight::ECustomTarget2

// The settings: a central repository. 0 = the LED is used (1) or stays dark (0); 0x10 + TPheLedEvent = the colour of an
// event, 0x00RRGGBB, 0 = the event is not shown. Changes apply at once.
const TUid KPheLedRepository = { 0xE7015850 };
const TUint32 KPheLedKeyOn = 0;
const TUint32 KPheLedKeyColour = 0x10;

// Between the light plug-in of the hardware resource manager and the service (pheled.exe), which defines the property:
// the light programs ask for, a TPheLedRequest
const TUid KPheLedCategory = { 0xE70157B9 };	// the service's UID3
const TUint KPheLedKeyRequest = 1;

struct TPheLedRequest
	{
	enum { EOff = 0, EOn, EFlash };
	TInt32 iState;
	TUint32 iColour;							// 0x01RRGGBB, 0 = the colour of the settings
	TInt32 iOnMs, iOffMs;						// EFlash; 0 = the usual flash
	};

#endif
