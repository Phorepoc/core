// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// OURS: the REAL AlfRenderStage/src/alfrssendbuffer.cpp with the "PH:" lines the stage lacks around starting the alf server
// (its own error line, RDebug::Print without the PH: prefix, is dropped by the kernel log filter).
#include <alfdecoderserverclient.h>
#include <e32debug.h>
struct TPhAlfStarter
	{
	static void StartL(TRequestStatus& aStatus, TBool aCreateProcess)
		{
		RDebug::Printf("PH: alf: render stage -> AlfServerStarter::StartL (process=%d)", aCreateProcess);
		TRAPD(err, AlfServerStarter::StartL(aStatus, aCreateProcess));
		RDebug::Printf("PH: alf: AlfServerStarter::StartL returned %d (the alfredserver thread is created, running)", err);
		User::LeaveIfError(err);
		}
	};
#define AlfServerStarter TPhAlfStarter
#if defined(__LP64__) || defined(__x86_64__)
// the LP64 copy: its WriteIntsL family reads the variable arguments with VA_LIST (the original walks the 32-bit
// ARM stack layout). By relative path: this include root is a system one, outside the LP64 source views.
// x32 too (__x86_64__ with 32-bit pointers): its variable arguments are in registers as well; the copy has no
// LP64-only code.
#include "../lp64_src/symbian-2010/oss.FCL.sf.mw.uiaccelerator/uiacceltk/hitchcock/AlfRenderStage/src/alfrssendbuffer.cpp"
#else
#include <symbian-2010/oss.FCL.sf.mw.uiaccelerator/uiacceltk/hitchcock/AlfRenderStage/src/alfrssendbuffer.cpp>
#endif
