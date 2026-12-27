// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
// phevmscreen.h -- between the monitor (phevmm, one per machine) and the program that shows the guest's screen (os/src/phevmview).
// The monitor starts that program and gives it three nameless handles as process parameters: the picture (a chunk: TVmPicture, the pixels
// from KVmPixels on, 32 bits each, blue lowest, rows without gaps), a queue of changes, and a queue back for keys, pointer and window.
// No other program can get at them. The window may close and open again; the machine goes on.
#ifndef __PHEVMSCREEN_H__
#define __PHEVMSCREEN_H__
#include <e32std.h>
#include <e32msgqueue.h>

_LIT(KPheVmView, "phevmview.exe");
const TInt KVmSlotPicture = 8, KVmSlotChanges = 9, KVmSlotInput = 10;
const TInt KVmPixels = 0x1000;
const TInt KVmTitle = 64;

struct TVmPicture
	{
	volatile TInt iWidth, iHeight;			// 0: the guest shows nothing now
	volatile TInt iAll;						// a change was lost, the queue was full: everything has to be drawn
	volatile TUint32 iMonitor;				// the monitor's process id: when it ends, the window closes
	TInt iTitleLength;						// the machine's name
	TText iTitle[KVmTitle];
	};

struct TVmChange { TInt iX, iY, iWidth, iHeight; };		// iWidth 0: the picture has another size
const TInt KVmChanges = 64;

enum TVmInputKind { EVmKeyDown = 1, EVmKeyUp, EVmPointerTo, EVmPowerKey };
struct TVmInput { TInt iKind, iA, iB; };	// key: evdev's number (0x110 .. 0x112: the pointer's buttons); pointer: 0 .. 32767 each way
const TInt KVmInputs = 64;
#endif
