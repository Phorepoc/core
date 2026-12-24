/*
* Copyright (c) 2006 Nokia Corporation and/or its subsidiary(-ies). 
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of the Eclipse Public License v2.0, available at
* https://www.eclipse.org/legal/epl-2.0/ (relicensed from v1.0 under
* section 7 of the Eclipse Public License v1.0).
* This Source Code may also be made available under the following Secondary
* Licenses when the conditions for such availability set forth in the Eclipse
* Public License, v. 2.0 are satisfied: GNU General Public License, version 2
* or later.
*
* Initial Contributors:
* Nokia Corporation - initial contribution.
*
* Contributors:
* The Phorepoc Authors
*
* Description:  The functions in this module implements the common behavior
*                for the audio output base class. Audio output provides the
*                interface between the controller and the sound device.
*
*/


// INCLUDE FILES
#include "MP3AudioPlayControllerDecoder.h"
#include "DebugMacros.h"

#include <mmfcodec.h>

// ============================ MEMBER FUNCTIONS ===============================

// -----------------------------------------------------------------------------
// C++ default constructor can NOT contain any code, that
// might leave.
// -----------------------------------------------------------------------------
//
CMP3AudioPlayControllerDecoder::CMP3AudioPlayControllerDecoder()
    :   CAdvancedAudioDecoder(CActive::EPriorityStandard)
    {
    DP0(_L("CMP3AudioPlayControllerDecoder::CMP3AudioPlayControllerDecoder()"));
    }

// -----------------------------------------------------------------------------
// CMP3AudioPlayControllerDecoder::ConstructL
// Symbian 2nd phase constructor can leave.
// -----------------------------------------------------------------------------
//
void CMP3AudioPlayControllerDecoder::ConstructL()
    {
    DP0(_L("CMP3AudioPlayControllerDecoder::ConstructL()"));
	iSoftCodec = CMMFCodec::NewL(TFourCC(' ','M','P','3'), TFourCC(' ','P','1','6'));

    iFrameTable = CFrameTable::NewL();
    
   	InitCodecConfigs();

   	CActiveScheduler::Add(this);
    }

// -----------------------------------------------------------------------------
// C++ default constructor can NOT contain any code, that
// might leave.
// -----------------------------------------------------------------------------
//
CMP3AudioPlayControllerDecoder* CMP3AudioPlayControllerDecoder::NewL()
    {
    DP0(_L("CMP3AudioPlayControllerDecoder::NewL()"));
    CMP3AudioPlayControllerDecoder* self = new(ELeave) CMP3AudioPlayControllerDecoder();
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
    }

// Destructor
CMP3AudioPlayControllerDecoder::~CMP3AudioPlayControllerDecoder()
	{
    DP0(_L("CMP3AudioPlayControllerDecoder::~CMP3AudioPlayControllerDecoder()"));

    delete iSoftCodec;
    delete iFrameTable;
	}

void CMP3AudioPlayControllerDecoder::InitCodecConfigs()
	{
	iRenderEnableConfig.Reset();
	iRenderEnableConfig.Append(0); // [0]
	iRenderEnableConfig.Append(0); // [1]
	iRenderEnableConfig.Append(0); // [2]
	iRenderEnableConfig.Append(0); // [3]
	iRenderEnableConfig.Append(0); // [4]
	iRenderEnableConfig.Append(0); // [5]
	iRenderEnableConfig.Append(0); // [6]
	iRenderEnableConfig.Append(1); // [7] render enabled
	iRenderEnableConfig.Append(0); // [8]
	iRenderEnableConfig.Append(0); // [9]
	iRenderEnableConfig.Append(0); // [10]

	iRenderDisableConfig.Reset();
	iRenderDisableConfig.Append(0); // [0]
	iRenderDisableConfig.Append(0); // [1]
	iRenderDisableConfig.Append(0); // [2]
	iRenderDisableConfig.Append(0); // [3]
	iRenderDisableConfig.Append(0); // [4]
	iRenderDisableConfig.Append(0); // [5]
	iRenderDisableConfig.Append(0); // [6]
	iRenderDisableConfig.Append(2); // [7] render disable
	iRenderDisableConfig.Append(0); // [8]
	iRenderDisableConfig.Append(0); // [9]
	iRenderDisableConfig.Append(0); // [10]
	
	iMarkPlayEndConfig.Reset();
	iMarkPlayEndConfig.Append(0); // [0]
	iMarkPlayEndConfig.Append(0); // [1]
	iMarkPlayEndConfig.Append(0); // [2]
	iMarkPlayEndConfig.Append(0); // [3]
	iMarkPlayEndConfig.Append(0); // [4]
	iMarkPlayEndConfig.Append(0); // [5]
	iMarkPlayEndConfig.Append(0); // [6]
	iMarkPlayEndConfig.Append(0); // [7]
	iMarkPlayEndConfig.Append(0); // [8]
	iMarkPlayEndConfig.Append(1); // [9] mark play end
	iMarkPlayEndConfig.Append(0); // [10]
	
	iUnMarkPlayEndConfig.Reset();
	iUnMarkPlayEndConfig.Append(0); // [0]
	iUnMarkPlayEndConfig.Append(0); // [1]
	iUnMarkPlayEndConfig.Append(0); // [2]
	iUnMarkPlayEndConfig.Append(0); // [3]
	iUnMarkPlayEndConfig.Append(0); // [4]
	iUnMarkPlayEndConfig.Append(0); // [5]
	iUnMarkPlayEndConfig.Append(0); // [6]
	iUnMarkPlayEndConfig.Append(0); // [7]
	iUnMarkPlayEndConfig.Append(0); // [8]
	iUnMarkPlayEndConfig.Append(2); // [9] unmark play end
	iUnMarkPlayEndConfig.Append(0); // [10]
	
	iEnableConfig.Reset();
	iEnableConfig.Append(0); // [0]
	iEnableConfig.Append(0); // [1]
	iEnableConfig.Append(0); // [2]
	iEnableConfig.Append(0); // [3]
	iEnableConfig.Append(0); // [4]
	iEnableConfig.Append(0); // [5]
	iEnableConfig.Append(0); // [6]
	iEnableConfig.Append(0); // [7]
	iEnableConfig.Append(0); // [8]
	iEnableConfig.Append(0); // [9] 
	iEnableConfig.Append(1); // [10] enable
	
	iDisableConfig.Reset();
	iDisableConfig.Append(0); // [0]
	iDisableConfig.Append(0); // [1]
	iDisableConfig.Append(0); // [2]
	iDisableConfig.Append(0); // [3]
	iDisableConfig.Append(0); // [4]
	iDisableConfig.Append(0); // [5]
	iDisableConfig.Append(0); // [6]
	iDisableConfig.Append(0); // [7]
	iDisableConfig.Append(0); // [8]
	iDisableConfig.Append(0); // [9] 
	iDisableConfig.Append(2); // [10] disable
	
	RenderEnable();
	UnMarkPlayEnd();
	Enable();
	}

// -----------------------------------------------------------------------------
// CMP3AudioPlayControllerDecoder::CodecConfig
// Sets configuration data and configures the codec.
// -----------------------------------------------------------------------------
//
TInt CMP3AudioPlayControllerDecoder::CodecConfig(RArray<TInt>& aCodecConfigData)
	{
	TInt stat;
//	RArray<TInt>& codecArrayConfigData = reinterpret_cast<RArray<TInt>&>(aCodecConfigData);
//   	codecArrayConfigData[6] = reinterpret_cast<TInt>(iFrameTable);
	// PHOREPOC: the elements are 32 bits wide, an address of a 64-bit system is not: the low half as before, the high half in [11],
	// which the 2010 array does not have. The codec (src/phorepoc/mp3codec) puts them together
	const TUint64 table = reinterpret_cast<__UINTPTR_TYPE__>(iFrameTable);
	while (aCodecConfigData.Count() < 12)
		{
		if (aCodecConfigData.Append(0) != KErrNone)
			return KErrNoMemory;
		}
	aCodecConfigData[6] = TInt(I64LOW(table));
	aCodecConfigData[11] = TInt(I64HIGH(table));
	TRAP(stat, iSoftCodec->ConfigureL(KUidConfig, reinterpret_cast<TDesC8&>(aCodecConfigData)));
	return stat;
	}

// -----------------------------------------------------------------------------
// CMP3AudioPlayControllerDecoder::IsHwAccelerated
// Always return true since soft codec is used.
// -----------------------------------------------------------------------------
//
TBool CMP3AudioPlayControllerDecoder::IsHwAccelerated()
	{
	return CAdvancedAudioDecoder::IsHwAccelerated();
	}

void CMP3AudioPlayControllerDecoder::ResetL()
	{
	iByteHeld = EFalse;
	CAdvancedAudioDecoder::ResetL();
	}

TCodecProcessResult CMP3AudioPlayControllerDecoder::ProcessL(CMMFBuffer& aSrc, CMMFBuffer& aDst)
	{
	// PHOREPOC: the codec takes up to 1440 bytes ahead of what it has decoded. CAdvancedAudioDecoder::HandleFillBufferL ends the clip
	// as soon as the last source buffer is used up, also when the codec answers "more to come" (EProcessIncomplete): the frames
	// still inside the codec were never played (0.09 s at 128 kbit/s, 0.36 s at 32 kbit/s).
	// The last byte is therefore reported as used only when the codec has nothing left.
	const TInt length = static_cast<CMMFDataBuffer&>(aSrc).Data().Length();
	if (iByteHeld && aSrc.LastBuffer() && TInt(aSrc.Position()) == length - 1)	// not after a seek
		aSrc.SetPosition(length);
	iByteHeld = EFalse;
	TCodecProcessResult result = CAdvancedAudioDecoder::ProcessL(aSrc, aDst);
	if (result.iStatus == TCodecProcessResult::EProcessIncomplete && aSrc.LastBuffer() && length > 0 &&
		TInt(aSrc.Position()) + TInt(result.iSrcBytesProcessed) == length)
		{
		iByteHeld = ETrue;
		if (result.iSrcBytesProcessed > 0)
			--result.iSrcBytesProcessed;
		else
			aSrc.SetPosition(length - 1);
		}
	return result;
	}

TInt CMP3AudioPlayControllerDecoder::CodecCmd(TCodecCmd aCmd)
	{
	return CAdvancedAudioDecoder::CodecCmd(aCmd);
	}

// -----------------------------------------------------------------------------
// CMP3AudioPlayControllerDecoder::SeekSync
// Implemented for hw codec
// -----------------------------------------------------------------------------
TInt CMP3AudioPlayControllerDecoder::SeekSync(TUint8* /*aBuf*/, TInt /*aBufLen*/)
    {
    return KErrNotSupported;
    }

// -----------------------------------------------------------------------------
// CMP3AudioPlayControllerDecoder::FrameLength
// Implemented for hw codec
// -----------------------------------------------------------------------------
TInt CMP3AudioPlayControllerDecoder::FrameLength(const TUint8* /*aBuf*/, TInt /*aBufLen*/, TInt& /*aFrameLength*/)
	{
    return KErrNotSupported;
	}



// End of file
