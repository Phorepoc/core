/*
* Copyright (c) 2004 Nokia Corporation and/or its subsidiary(-ies). 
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
* Description:  This file defines the AMR Play Controller Decoder class.
*
*/



#ifndef CAMRPLAYCONTROLLERDECODER_H
#define CAMRPLAYCONTROLLERDECODER_H

// INCLUDES
#include "AdvancedAudioDecoder.h"

// FORWARD DECLARATIONS
class CMMFCodec;
class TAudioFrameInfo;

// CLASS DECLARATION

/**
*  This class defines the AMR play controller decoder.
*
*  @lib AMRAudioPlayController.lib
*  @since 3.0
*/
class CAMRAudioPlayControllerDecoder : public CAdvancedAudioDecoder
    {

	public: // Constructors and destructor

        /**
        * Two-phased constructor.
        */
        static CAMRAudioPlayControllerDecoder* NewL();

        /**
        * Destructor.
        */
        virtual ~CAMRAudioPlayControllerDecoder();

	public: // Functions from base classes

        /**
		* From CAdvancedAudioDecoder
	    * Check if the audio converter is hardware accelerated.
	    * @since 3.0
	    * @return ETrue if hardare accelerated, otherwise, EFalse.
	    */
        TBool IsHwAccelerated();
		TCodecProcessResult ProcessL(CMMFBuffer& aSrc, CMMFBuffer& aDst);
		TInt CodecConfig(RArray<TInt>& aCodecConfigData);
		TInt CodecCmd(TCodecCmd aCmd);

    private: // Functions from base classes

		void ResetL();

        /**
        * C++ default constructor.
        */
        CAMRAudioPlayControllerDecoder();

        /**
        * By default Symbian 2nd phase constructor is private.
        */
        void ConstructL();

		void InitCodecConfigs();
		TInt FrameInfo(const TUint8* aBuf,TInt aBufLen,	TAudioFrameInfo& aInfo);
		TInt SeekSync(TUint8* aBuf, TInt aBufLen);
		TInt FrameLength(const TUint8* aBuf, TInt aBufLen, TInt& aFrameLength);

    private: // Data

		// PHOREPOC: one byte of the last source buffer is still reported as unused, see ProcessL. Only this directory's
		// AMRAudioPlayControllerSwDecoder.cpp creates and destroys the object, so its size is known in one place
		TBool iByteHeld;

	};


#endif 		// CAMRPLAYCONTROLLERDECODER_H

// End of File
