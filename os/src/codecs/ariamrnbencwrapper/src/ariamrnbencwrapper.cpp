// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// ariamrnbencwrapper.cpp -- OURS (audio): the AMR narrow-band encoder library the release's Aricent plug-in links
// (oss.FCL.sf.adapt.codecs.aricent/amrnb_enc: only its MMF plug-in and this API's header were published). It implements that API
// (ariamrnbencwrapper.h) with opencore-amr (third_party/opencore-amr, Apache 2.0).
//
// The contract, as ariamrnbencmmfcodec.cpp drives it:
//   Reset(param)                   a TAmrNbEncParam: { TInt16 mode 0..7 (4.75 .. 12.2 kbit/s), TInt16 dtx, TInt16 file format }
//   Encode(src, used, dst, dlen)   one 20 ms frame: 160 samples of 16-bit PCM at 8 kHz (320 bytes) in, one frame of the .amr file
//                                  format out: its header byte, then the speech bits
#include <e32base.h>
#include <stddef.h>
#include "ariamrnbencwrapper.h"
#include "interf_enc.h"

// the library's memory (oscl/oscl_mem.h: malloc / free): the calling thread's heap, without the C library
extern "C" void* malloc(size_t aSize)	{ return User::Alloc(TInt(aSize)); }
extern "C" void free(void* aCell)		{ User::Free(aCell); }
// the compiler makes this one out of a malloc and the memset behind it
extern "C" void* calloc(size_t aCount, size_t aSize)
	{
	return (aSize && aCount > size_t(KMaxTInt) / aSize) ? NULL : User::AllocZ(TInt(aCount * aSize));
	}

namespace
{
const TInt KFrameBytes = 320;				// 20 ms
const TInt KMaxAmrFrame = 32;				// 12.2 kbit/s: 1 + 31 bytes
struct TEncParam { TInt16 iMode; TInt16 iDtx; TInt16 iFileFormat; };	// = TAmrNbEncParam (ariamrnbencmmfcodec.h)

class CEncoder : public CAriAmrNbEncWrapper
	{
public:
	~CEncoder()
		{
		if (iState)
			Encoder_Interface_exit(iState);
		}
	TInt Reset(TAny* aParam)
		{
		const TEncParam* const p = static_cast<const TEncParam*>(aParam);
		if (p->iMode < MR475 || p->iMode > MR122)
			return KErrArgument;
		if (iState)
			Encoder_Interface_exit(iState);
		iMode = p->iMode;
		iState = Encoder_Interface_init(p->iDtx);
		return iState ? KErrNone : KErrNoMemory;
		}
	TInt Encode(TInt* aSrcBuf, TInt& aSrcLen, TUint8* aDstBuf, TInt& aDstLen)
		{
		if (!iState)
			return KErrNotReady;
		if (aSrcLen < KFrameBytes || aDstLen < KMaxAmrFrame)
			return KErrArgument;
		const int n = Encoder_Interface_Encode(iState, static_cast<Mode>(iMode), reinterpret_cast<const short*>(aSrcBuf), aDstBuf, 0);
		if (n <= 0)
			return KErrGeneral;
		aSrcLen = KFrameBytes;
		aDstLen = n;
		return KErrNone;
		}
private:
	void* iState;
	TInt iMode;
	};
}

CAriAmrNbEncWrapper::~CAriAmrNbEncWrapper()
	{
	}

EXPORT_C CAriAmrNbEncWrapper* CAriAmrNbEncWrapper::NewL()
	{
	return new (ELeave) CEncoder;
	}
