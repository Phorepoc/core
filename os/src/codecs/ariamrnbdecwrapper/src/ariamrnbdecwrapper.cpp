// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// ariamrnbdecwrapper.cpp -- OURS (audio): the AMR narrow-band decoder library the release's Aricent plug-in links
// (oss.FCL.sf.adapt.codecs.aricent/amrnb_dec: only its MMF plug-in and this API's header were published). It implements that API
// (ariamrnbdecwrapper.h) with opencore-amr (third_party/opencore-amr, Apache 2.0).
//
// The contract, as ariamrnbdecmmfcodec.cpp drives it:
//   Reset(param)                   a new stream
//   Decode(src, used, dst, dlen)   one frame of the .amr file format (its header byte, then the speech bits) in, 160 samples of 16-bit PCM at
//                                  8 kHz out; used / dlen: in = the bytes available / the room, out = consumed / produced
#include <e32base.h>
#include <stddef.h>
#include "ariamrnbdecwrapper.h"
#include "interf_dec.h"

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
const TInt KFrameBytes = 320;				// 20 ms of PCM
// the bytes behind the header byte, by frame type (3GPP TS 26.101: 0..7 the speech modes, 8 the silence descriptor, 15 no data)
const TUint8 KSpeechBytes[16] = { 12, 13, 15, 17, 19, 20, 26, 31, 5, 0, 0, 0, 0, 0, 0, 0 };

class CDecoder : public CAriAmrNbDecWrapper
	{
public:
	~CDecoder()
		{
		if (iState)
			Decoder_Interface_exit(iState);
		}
	TInt Reset(TDecParam)
		{
		if (iState)
			Decoder_Interface_exit(iState);
		iState = Decoder_Interface_init();
		return iState ? KErrNone : KErrNoMemory;
		}
	TInt Decode(TUint8* aSrcBuf, TInt& aSrcLen, TInt* aDstBuf, TInt& aDstLen)
		{
		if (!iState)
			return KErrNotReady;
		if (aSrcLen < 1 || aDstLen < KFrameBytes)
			return KErrArgument;
		const TInt type = (aSrcBuf[0] >> 3) & 15;
		const TInt need = 1 + KSpeechBytes[type];
		if (type > 8 && type < 15)
			return KErrCorrupt;
		if (aSrcLen < need)
			return KErrUnderflow;
		Decoder_Interface_Decode(iState, aSrcBuf, reinterpret_cast<short*>(aDstBuf), 0);
		aSrcLen = need;
		aDstLen = KFrameBytes;
		return KErrNone;
		}
private:
	void* iState;
	};
}

CAriAmrNbDecWrapper::~CAriAmrNbDecWrapper()
	{
	}

EXPORT_C CAriAmrNbDecWrapper* CAriAmrNbDecWrapper::NewL()
	{
	return new (ELeave) CDecoder;
	}
