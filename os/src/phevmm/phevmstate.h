// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// phevmstate.h -- the virtual machines as other programs see them. A machine is a folder \Machines\<name> on E: or C: with a
// machine.cfg (phevmm.cpp lists the settings). A machine that runs is a process phevmm-<name>; two properties of it, by its
// process id, tell its state and take a command. Reading is free; a command needs WriteDeviceData, as the driver does.
#ifndef __PHEVMSTATE_H__
#define __PHEVMSTATE_H__
#include <e32std.h>
#include <e32property.h>

_LIT(KPheVmExe, "phevmm.exe");
_LIT(KPheVmPrefix, "phevmm-");
_LIT(KPheVmFolder, "%c:\\Machines\\");
_LIT(KPheVmConfig, "%c:\\Machines\\%S\\machine.cfg");
const TInt KPheVmNameMax = 32;
const TUid KPheVmCategory = { 0xE7017202 };

// the state: the low byte; above it, 8 bits, the terminal (os/src/phetty) with the machine's console, 0 = none; then a bit: it has a screen
enum TPheVmState { EPheVmNone = 0, EPheVmStarting, EPheVmRunning, EPheVmStopping };
const TInt KPheVmScreen = 0x10000;
inline TInt PheVmTty(TInt aState) { return aState >> 8 & 0xFF; }
// commands: press the power button (the guest shuts down by itself), end the machine at once, open a terminal for the console, show the screen
enum TPheVmCommand { EPheVmPower = 1, EPheVmCut, EPheVmConsole, EPheVmShow };

inline TUint PheVmStateKey(TUint aProcess) { return aProcess << 1; }
inline TUint PheVmCommandKey(TUint aProcess) { return aProcess << 1 | 1; }

// the next running machine: KErrNone, or KErrNotFound when there is no other. aFind starts as TFindProcess(KPheVmPattern)
_LIT(KPheVmPattern, "phevmm-*");
inline TInt PheVmNext(TFindProcess& aFind, TDes& aName, TUint& aProcess, TInt& aState)
	{
	TFullName full;
	while (aFind.Next(full) == KErrNone)
		{
		RProcess p;
		if (p.Open(aFind) != KErrNone) continue;
		aProcess = p.Id();
		const TBool lives = p.ExitType() == EExitPending;
		p.Close();
		aState = 0;
		if (!lives || RProperty::Get(KPheVmCategory, PheVmStateKey(aProcess), aState) != KErrNone) continue;
		const TInt from = KPheVmPrefix().Length(), end = full.Locate('[');
		if (end <= from || end - from > aName.MaxLength()) continue;
		aName = full.Mid(from, end - from);
		return KErrNone;
		}
	return KErrNotFound;
	}

// as a process name has it: letters, digits, - and _
inline void PheVmPlainName(TDes& aName)
	{
	for (TInt i = 0; i < aName.Length(); ++i)
		{
		const TChar c = aName[i];
		if (!(c < 0x80 && c.IsAlphaDigit()) && c != '-') aName[i] = '_';
		}
	}

inline TInt PheVmCommand(const TDesC& aName, TInt aCommand)
	{
	TFindProcess f(KPheVmPattern);
	TBuf<KPheVmNameMax> n, plain(aName.Left(KPheVmNameMax));
	PheVmPlainName(plain);
	TUint id;
	TInt state, r;
	while ((r = PheVmNext(f, n, id, state)) == KErrNone)
		if (n.CompareF(plain) == 0) return RProperty::Set(KPheVmCategory, PheVmCommandKey(id), aCommand);
	return r;
	}
#endif
