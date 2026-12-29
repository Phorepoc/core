// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheklog.h -- the kernel's recent messages, readable by programs with ReadDeviceData; and the size of the memory for everybody.
#ifndef PHEKLOG_H
#define PHEKLOG_H
#include <e32cmn.h>

_LIT(KPheKLogName, "PheKLog");

/** What RPheKLog asks of the driver. */
enum TPheKLogControl
	{
	EPheKLogOldest,		// a1 = TUint32*: the position of the oldest message still kept
	EPheKLogRead,		// a1 = TDes8*, a2 = TUint32*: text from that position on; the position moves behind it
	EPheKLogMemory		// a1 = TPheMemory*
	};

/** Bytes. The HAL's figures are 32 bits wide and end at 2 GB. */
struct TPheMemory
	{
	TUint64 iTotal;
	TUint64 iFree;
	};

#ifndef __KERNEL_MODE__
#include <e32std.h>
/**
Positions count the bytes logged since the start. Text that was overwritten before it was read is skipped: the position then moves
by more than the length of the text returned.
*/
class RPheKLog : public RBusLogicalChannel
	{
public:
	TInt Open()										{ return DoCreate(KPheKLogName, TVersion(1, 0, 0), KNullUnit, NULL, NULL); }
	TInt Oldest(TUint32& aPos)						{ return DoControl(EPheKLogOldest, &aPos); }
	/** Never waits: an empty descriptor means that nothing new was logged. */
	TInt Read(TDes8& aText, TUint32& aPos)			{ return DoControl(EPheKLogRead, &aText, &aPos); }
	/** The only call that needs no capability. */
	TInt Memory(TPheMemory& aMemory)				{ return DoControl(EPheKLogMemory, &aMemory); }
	};
#else
/** Starts to keep messages; possible as soon as the kernel can print. */
void PheKLogHook();
/** Installs the device. Thread context. */
TInt PheKLogInstall();
#endif
#endif
