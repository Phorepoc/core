// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// phhal.h -- the HAL functions Phorepoc's own components call on a board, beyond Symbian's (the interface a SoC
// adaptation implements in its variant's HAL handler, docs/layering.md in the pdk). A board without the hardware
// returns KErrNotSupported, and the callers carry on without it.

#ifndef PHHAL_H
#define PHHAL_H

// EHalGroupPower functions
enum TPhHalPowerFunction
	{
	// the UI's liveness ping for the kernel's hang guard (the HWRM power-state plug-in sends it while WSERV and the
	// home screen answer); a1, a2 unused
	EPhHalPowerGuardPing = 0x5047,
	// the battery: a1 = a TDes8 for TInt[4] = { fuel gauge % (-1 = not known), charging, battery mV, external power };
	// KErrNotReady before the first reading
	EPhHalPowerBattery = 0x5048,
	// the boot hang guard's timeout: a1 = seconds (30..3600)
	EPhHalPowerGuardTimeout = 0x5049,
	// the vibration motor: a1 = on (non-zero) / off
	EPhHalPowerVibra = 0x5056,
	// the WLAN chip's MAC address: a1 = a TDes8 for 6 bytes; KErrNotReady before the chip is probed
	EPhHalPowerWlanMac = 0x574C,
	// a status LED: a1 = its number (0, 1 ...), a2 = the colour to show from now on, 0x00RRGGBB (0 = dark), or KPhLedQuery
	// to change nothing. Returns the channels this LED has, as 0x00RRGGBB (> 0); KErrArgument = no LED of that number,
	// KErrNotSupported = no LED at all. An LED without brightness steps shows the nearest full colour. Setting needs
	// WriteDeviceData. The kernel does not touch an LED before the first colour is set: until then it keeps what the
	// start-up code left in it. The numbers: KPhLedStatus and KPhLedTorch below, each only where the device has it.
	EPhHalPowerLed = 0x4C45
	};

const TUint32 KPhLedQuery = 0xFFFFFFFF;			// EPhHalPowerLed: only ask
const TInt KPhLedStatus = 0;						// EPhHalPowerLed: the status LED
const TInt KPhLedTorch = 1;							// EPhHalPowerLed: the bright white LED beside the camera, steady


// EHalGroupDisplay functions
enum TPhHalDisplayFunction
	{
	// the part of the display that is on screen, for a board with a run-time resolution (the window server's screen then
	// follows it): a1 = a TInt[3] = { active width, active height, generation (counts
	// the changes) }; KErrNotSupported on a fixed-size display
	EPhHalDisplayActive = 0x7101,
	// ask for another display size: a1 = width, a2 = height (a board without a settable mode ignores or refuses it)
	EPhHalDisplayRequest = 0x7102
	};

// the display-change notification of a board with a run-time resolution: a P&S property in the system category
// (KUidSystemCategory) holding the generation of EPhHalDisplayActive, published by the display driver at every change;
// defined on the first EPhHalDisplayActive call (read: anyone; write: the kernel only)
const TInt KPhDisplayGenKey = (TInt)0xE7017101;

#endif
