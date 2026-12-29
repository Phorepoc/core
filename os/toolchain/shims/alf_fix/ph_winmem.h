/* Copyright The Phorepoc Authors
 * SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later */

// ph_winmem.h -- OURS: the memory a window surface of the reference EGL draws into, given by the window's owner. eglSwapBuffers looks at the native
// window's bitmap pointer: with bit 0 set it is a TPhWinMem, and instead of copying the picture into a bitmap the surface goes on in that memory (the
// other buffer of the window, phvgwindow.h). What the surface held before is not carried over.
#ifndef PH_WINMEM_H
#define PH_WINMEM_H
#include <e32def.h>

struct TPhWinMem
	{
	TUint8* iTop;		// the first byte of the top row, sARGB_8888 premultiplied; NULL = memory of the surface's own again
	TInt iStride;		// bytes from a row to the one below it
	TInt iResult;		// KErrNone, or the surface stays where it was
	};

#endif
