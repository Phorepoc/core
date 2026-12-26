/*
* Copyright (c) 2006-2007 Nokia Corporation and/or its subsidiary(-ies). 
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
* Description:  Image thumbnail decoder
*
* Changed by The Phorepoc Authors: a JPEG, and the preview its camera put into it, is turned upright as the camera noted it (EXIF
* orientation); the release showed it lying on its side. The finished small bitmap is turned, not the picture while it is decoded:
* the decoder's own EOptionAutoRotate needs 21 s for 12 megapixels where the plain decoding needs less than 0.1 s.
 *
*/



//INCLUDE FILES
#include <e32base.h>
#include <imageconversion.h>
#include <ExifRead.h>
#include <e32math.h>

#include <IclExtJpegApi.h>
#include "thumbnailimagedecoder.h"
#include "thumbnaillog.h"
#include "thumbnailpanic.h"
#include "OstTraceDefinitions.h"
#ifdef OST_TRACE_COMPILER_IN_USE
#include "thumbnailimagedecoderTraces.h"
#endif


const TUid KImageTypeSVGUid = 
    {
    0x102073E7
};

// CImageDecoder supports up to 1/8 size reduction if EFullyScaleable is
// not set.
const TInt KMaximumReductionFactor = 8;

// Matchers for recognizing JPEG files
_LIT( KJpegMime, "image/jpeg" );

// Matcher for recognizing SVG files
_LIT( KSvgMime, "image/svg+xml" );



// ============================ MEMBER FUNCTIONS ===============================

_LIT8( KExifHead, "Exif\0\0" );

// ---------------------------------------------------------------------------
// CThumbnailImageDecoder::CThumbnailImageDecoder()
// C++ default constructor can NOT contain any code, that might leave.
// ---------------------------------------------------------------------------
//
CThumbnailImageDecoder::CThumbnailImageDecoder( RFs& aFs ): 
    CActive(EPriorityStandard ), iBitmap( NULL ), iJpegReadBuffer( NULL ),  
    iExifThumbImage( NULL ), iFs( aFs ), iBuffer( NULL ), iOrientation( 1 )
    {
    CActiveScheduler::Add( this );
    }


// ---------------------------------------------------------------------------
// CThumbnailImageDecoder::~CThumbnailImageDecoder()
// Destructor.
// ---------------------------------------------------------------------------
//
CThumbnailImageDecoder::~CThumbnailImageDecoder()
    {
    Release();
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::CreateL()
// Creates thumbnail of image
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::CreateL( RFile64& aFile, MThumbnailProviderObserver&
    aObserver, const CThumbnailManager::TThumbnailQualityPreference aQualityPreference, const
    TDataType& aMimeType, const TSize& aSize)
    {
    TN_DEBUG1( "CThumbnailImageDecoder::CreateL() start" );
    OstTrace0( TRACE_NORMAL, CTHUMBNAILIMAGEDECODER_CREATEL, "CThumbnailImageDecoder::CreateL - start" );

    iBuffer = NULL;
    iSize = aSize;
    iMimeType = aMimeType;
    iObserver = &aObserver;
    iFile = aFile;

    CreateDecoderL( aQualityPreference );

    const TFrameInfo info( iDecoder->FrameInfo());
    if (( info.iOverallSizeInPixels.iWidth < 1 ) || (
        info.iOverallSizeInPixels.iHeight < 1 ))
        {
        User::Leave( KErrCorrupt );
        }
    iFrameInfoFlags = info.iFlags;
    iOriginalSize = info.iOverallSizeInPixels;
    if ( iOrientation >= 5 )
        {
        // from here on all sizes are those of the upright picture
        iOriginalSize.SetSize( info.iOverallSizeInPixels.iHeight, info.iOverallSizeInPixels.iWidth );
        }
    
    TN_DEBUG1( "CThumbnailImageDecoder::CreateL() end" );
    OstTrace0( TRACE_NORMAL, DUP1_CTHUMBNAILIMAGEDECODER_CREATEL, "CThumbnailImageDecoder::CreateL - end" );
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::CreateL()
// Creates thumbnail of image
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::CreateL( const TDesC8* aBuffer, MThumbnailProviderObserver&
    aObserver, const CThumbnailManager::TThumbnailQualityPreference aQualityPreference, const
    TDataType& aMimeType, const TSize& aSize)
    {
    TN_DEBUG1( "CThumbnailImageDecoder::CreateL() start" );
    OstTrace0( TRACE_NORMAL, DUP2_CTHUMBNAILIMAGEDECODER_CREATEL, "CThumbnailImageDecoder::CreateL - start" );

    iSize = aSize;
    iMimeType = aMimeType;
    iObserver = &aObserver;
    iBuffer = aBuffer;
    
    CreateDecoderL( aQualityPreference );

    const TFrameInfo info( iDecoder->FrameInfo());
    if (( info.iOverallSizeInPixels.iWidth < 1 ) || (
        info.iOverallSizeInPixels.iHeight < 1 ))
        {
        User::Leave( KErrCorrupt );
        }
    iFrameInfoFlags = info.iFlags;
    iOriginalSize = info.iOverallSizeInPixels;
    if ( iOrientation >= 5 )
        {
        // from here on all sizes are those of the upright picture
        iOriginalSize.SetSize( info.iOverallSizeInPixels.iHeight, info.iOverallSizeInPixels.iWidth );
        }
    
    TN_DEBUG1( "CThumbnailImageDecoder::CreateL() end" );
    OstTrace0( TRACE_NORMAL, DUP3_CTHUMBNAILIMAGEDECODER_CREATEL, "CThumbnailImageDecoder::CreateL - end" );
    }

// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::DecodeL()
// Decode the thumbnail image
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::DecodeL( const TDisplayMode aDisplayMode, const CThumbnailManager::TThumbnailFlags aFlags)
    {
    TN_DEBUG1( "CThumbnailImageDecoder::DecodeL() start" );
    OstTrace0( TRACE_NORMAL, CTHUMBNAILIMAGEDECODER_DECODEL, "CThumbnailImageDecoder::DecodeL - start" );
    
    // Create the bitmap
    if ( !iBitmap )
        {
        iBitmap = new( ELeave )CFbsBitmap();
        }
    
    TN_DEBUG3( "CThumbnailImageDecoder::DecodeL() %d x %d", iSize.iWidth, iSize.iHeight );
    OstTraceExt2( TRACE_NORMAL, DUP1_CTHUMBNAILIMAGEDECODER_DECODEL, "CThumbnailImageDecoder::DecodeL;iSize.iWidth=%d;iSize.iHeight=%d", iSize.iWidth, iSize.iHeight );
    if( iOriginalSize.iWidth < iOriginalSize.iHeight )
        {
        TInt height = iSize.iHeight;
        iSize.iHeight = iSize.iWidth;
        iSize.iWidth = height;
        iPortrait = ETrue;
        TN_DEBUG3( "CThumbnailImageDecoder::DecodeL() %d x %d", iSize.iWidth, iSize.iHeight );
        OstTraceExt2( TRACE_NORMAL, DUP2_CTHUMBNAILIMAGEDECODER_DECODEL, "CThumbnailImageDecoder::DecodeL;iSize.iWidth=%d;iSize.iHeight=%d", iSize.iWidth, iSize.iHeight );
        }
    else
        {
        iPortrait = EFalse;
        }
    
    TN_DEBUG3( "CThumbnailImageDecoder::DecodeL() iOriginalSize = %d x %d", iOriginalSize.iWidth, iOriginalSize.iHeight );
    OstTraceExt2( TRACE_NORMAL, DUP3_CTHUMBNAILIMAGEDECODER_DECODEL, "CThumbnailImageDecoder::DecodeL;iOriginalSize.iWidth=%d;iOriginalSize.iHeight=%d", iOriginalSize.iWidth, iOriginalSize.iHeight );

    //Size in both x and y dimension must be non-zero, positive value
    TSize loadSize( iOriginalSize) ;
    
    if(iOriginalSize.iHeight < iSize.iHeight || iOriginalSize.iWidth < iSize.iWidth )
        {
        loadSize = iOriginalSize;
        TN_DEBUG1( "CThumbnailImageDecoder::DecodeL() LoadSize is OriginalSize" );
        OstTrace0( TRACE_NORMAL, DUP4_CTHUMBNAILIMAGEDECODER_DECODEL, "CThumbnailImageDecoder::DecodeL - LoadSize is OriginalSize" );
        }
    else if((iFrameInfoFlags& TFrameInfo::EFullyScaleable || IsSvg()) && aFlags == !CThumbnailManager::ECropToAspectRatio)
        {
        loadSize = iSize;
        TN_DEBUG1( "CThumbnailImageDecoder::DecodeL() EFullyScaleable start" );
        OstTrace0( TRACE_NORMAL, DUP5_CTHUMBNAILIMAGEDECODER_DECODEL, "CThumbnailImageDecoder::DecodeL - EFullyScaleable start" );
        const TReal32 srcAspect = static_cast < TReal32 > (
              iOriginalSize.iWidth ) / iOriginalSize.iHeight;

          // set loadsize to maximum size within target size 
          if ( (loadSize.iHeight * srcAspect) <= loadSize.iWidth )
              {
              TReal trg = 0;
              TReal src( loadSize.iHeight * srcAspect );
              Math::Round( trg, src, 0 );
              loadSize.SetSize( trg, loadSize.iHeight );
              }
          else
              {
              TReal trg;
              TReal src( loadSize.iWidth / srcAspect );
              Math::Round( trg, src, 0 );
              loadSize.SetSize( loadSize.iWidth, trg );
              }
        
        TN_DEBUG3( "CThumbnailImageDecoder::DecodeL() EFullyScaleable loadSize = %d x %d", loadSize.iWidth, loadSize.iHeight );
        OstTraceExt2( TRACE_NORMAL, DUP6_CTHUMBNAILIMAGEDECODER_DECODEL, "CThumbnailImageDecoder::DecodeL - EFullyScaleable;loadSize.iWidth=%d;loadSize.iHeight=%d", loadSize.iWidth, loadSize.iHeight );
        }
    else 
        {
        
        // Size reduction factor. 1/1, 1/2, 1/4, and 1/8 are possible values for all
        // plug-ins. SVG graphics can be rendered at any size.
        TInt reductionFactor = 1;
        while ( reductionFactor < KMaximumReductionFactor && ( iSize.iWidth <
            loadSize.iWidth / 2 ) && ( iSize.iHeight < loadSize.iHeight / 2 ))
            {
            // magic: use loadSize that is half of previous size
            loadSize.iWidth /= 2;
            loadSize.iHeight /= 2;
            reductionFactor *= 2;
            }
        // If original size is not an exact multiple of reduction factor,
        // we need to round loadSize up
        if ( reductionFactor && iOriginalSize.iWidth % reductionFactor )
            {
            loadSize.iWidth++;
            }
        if ( reductionFactor && iOriginalSize.iHeight % reductionFactor )
            {
            loadSize.iHeight++;
            }
        TN_DEBUG4( 
            "CThumbnailImageDecoder::DecodeL() - loadSize = (%d,%d) reduction = 1/%d ", loadSize.iWidth, loadSize.iHeight, reductionFactor );
        OstTraceExt3( TRACE_NORMAL, DUP7_CTHUMBNAILIMAGEDECODER_DECODEL, "CThumbnailImageDecoder::DecodeL;loadSize.iWidth=%d;loadSize.iHeight=%d;reductionFactor=%d", loadSize.iWidth, loadSize.iHeight, reductionFactor );
        }

    if ( iOrientation >= 5 )
        {
        loadSize.SetSize( loadSize.iHeight, loadSize.iWidth );    // decoded as stored, turned in RunL
        }
    TInt err = iBitmap->Create( loadSize, aDisplayMode );
    if (err != KErrNone)
        {
        delete iBitmap;
        iBitmap = NULL;
        User::Leave(err);
        }

    iDecoder->Convert( &iStatus, * iBitmap );
    
    SetActive();
    
    TN_DEBUG1( "CThumbnailImageDecoder::DecodeL() end" );
    OstTrace0( TRACE_NORMAL, DUP8_CTHUMBNAILIMAGEDECODER_DECODEL, "CThumbnailImageDecoder::DecodeL - end" );
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::Release()
// Releases resources
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::Release()
    {
    Cancel();
   
    delete iDecoder;
    iDecoder = NULL;
    
    delete iBitmap;
    iBitmap = NULL;
    delete iJpegReadBuffer;
    iJpegReadBuffer = NULL;
    delete iExifThumbImage;
    iExifThumbImage = NULL;
    
    iBuffer = NULL; // we don't own the buffer
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::DoCancel()
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::DoCancel()
    {
    if ( iDecoder )
        {
        iDecoder->Cancel();
        delete iDecoder;
        iDecoder = NULL;
        }
    
    delete iBitmap;
    iBitmap = NULL;
    delete iJpegReadBuffer;
    iJpegReadBuffer = NULL;
    delete iExifThumbImage;
    iExifThumbImage = NULL;
    
    iBuffer = NULL; // we don't own the buffer
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::RunL()
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::RunL()
    {
    TInt status( iStatus.Int() );
    if ( status == KErrNone && iOrientation > 1 )
        {
        TRAP( status, TurnL() );
        }
    // This call takes ownership of iBitmap
    iObserver->ThumbnailProviderReady( status, iBitmap, iOriginalSize, iEXIF, iPortrait );

    iBitmap = NULL; // owned by server now
    iBuffer = NULL; // we don't own the buffer
    
    Release();
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::IsJpeg()
// -----------------------------------------------------------------------------
//
TBool CThumbnailImageDecoder::IsJpeg()
    {
    __ASSERT_DEBUG(( iMimeType.Des() != KNullDesC ), ThumbnailPanic(
        EThumbnailEmptyDescriptor ));

    if ( KJpegMime() == iMimeType.Des())
        {
        return ETrue;
        }
    return EFalse;
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::IsSvg()
// -----------------------------------------------------------------------------
//
TBool CThumbnailImageDecoder::IsSvg()
    {
    __ASSERT_DEBUG(( iMimeType.Des() != KNullDesC ), ThumbnailPanic(
        EThumbnailEmptyDescriptor ));

    if ( KSvgMime() == iMimeType.Des())
        {
        return ETrue;
        }
    return EFalse;
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::CreateDecoderL
// Creates image decoder
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::CreateDecoderL( CThumbnailManager::TThumbnailQualityPreference
    aFlags )
    {
    TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() start" );
    OstTrace0( TRACE_NORMAL, CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - start" );
    
    TBool thumbFound( EFalse );
    iOrientation = 1;
    if ( IsJpeg() )
        {
        TRAP_IGNORE( ReadOrientationL() );    // most files have none
        }
    
    // If the image is in jpeg format, try to get thumbnail from EXIF data (if EOptimizeForQuality not set)
    if ( IsJpeg() && !( aFlags == CThumbnailManager::EOptimizeForQuality ))
        {
        TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() create exif decoder" );
        OstTrace0( TRACE_NORMAL, DUP1_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - create exif decoder" );
        TRAPD( err, CreateExifDecoderL( aFlags ));
        thumbFound = ( err == KErrNone );
        iEXIF = ETrue;
        }

    if ( !thumbFound )
        {
        iEXIF = EFalse;
        TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() create normal decoder" );
        OstTrace0( TRACE_NORMAL, DUP2_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - create normal decoder" );
        
        delete iDecoder;
        iDecoder = NULL;
        
        TFileName fullName;
        if ( !iBuffer )
            {
            iFile.FullName( fullName );
            }
        
        CImageDecoder::TOptions options;
        if ( aFlags == CThumbnailManager::EOptimizeForQuality )
            {
            options = ( CImageDecoder::TOptions )( CImageDecoder
                ::EOptionNoDither );
            }
        else
            {
            options  = ( CImageDecoder::TOptions )( CImageDecoder
                ::EOptionNoDither | CImageDecoder::EPreferFastDecode );
            }

        if ( IsSvg())
            {
            if ( !iBuffer )
                {
                iDecoder = CImageDecoder::FileNewL( iFile, ContentAccess::EPeek, 
                        options, KImageTypeSVGUid, KNullUid, KNullUid );
                
                TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder created" );
                OstTrace0( TRACE_NORMAL, DUP3_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder created" );
                }
            else
                {
                TRAPD( decErr, iDecoder = CImageDecoder::DataNewL( iFs, *iBuffer, options, KImageTypeSVGUid ) );
                
                if ( decErr != KErrNone )
                    {
                    TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - error 1" );
                    OstTrace0( TRACE_NORMAL, DUP4_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - error 1" );
                    
                    User::Leave( decErr );
                    }
                
                TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder created" );
                OstTrace0( TRACE_NORMAL, DUP5_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder created" );
                }
            }
        else if ( !IsJpeg())
            {
            if ( !iBuffer )
                {
                iDecoder = CImageDecoder::FileNewL( iFile, ContentAccess::EPeek, options );
                
                TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder created" );
                OstTrace0( TRACE_NORMAL, DUP6_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder created" );
                }
            else
                {
                TRAPD( decErr, iDecoder = CImageDecoder::DataNewL( iFs, *iBuffer, iMimeType.Des8(), options) );
                
                if ( decErr != KErrNone )
                    {                        
                    TN_DEBUG2( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder error %d", decErr );
                    OstTrace1( TRACE_NORMAL, DUP7_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder error;decErr=%d", decErr );
                    LeaveIfCorruptL(decErr);
                    
                    // don't force any mime type
                    TRAPD( decErr, iDecoder = CImageDecoder::DataNewL( iFs, *iBuffer, options ) );
                    
                    if ( decErr != KErrNone )
                        {                        
                        TN_DEBUG2( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder no mime error %d", decErr );
                        OstTrace1( TRACE_NORMAL, DUP8_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder no mime error;decErr=%d", decErr );
                        
                        User::Leave( decErr );
                        }
                    }
                
                TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder created" );
                OstTrace0( TRACE_NORMAL, DUP9_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder created" );
                }
            }
        else
            {
            if ( !iBuffer )
                {
                TRAPD( decErr, iDecoder = CExtJpegDecoder::FileNewL(
                        CExtJpegDecoder::EHwImplementation, iFs, fullName, options) );
                
                if ( decErr != KErrNone )
                    {
                    TN_DEBUG2( "CThumbnailImageDecoder::CreateDecoderL() - HW CExtJpegDecoder failed %d", decErr);
                    OstTrace1( TRACE_NORMAL, DUP10_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL;decErr=%d - HW CExtJpegDecoder failed ", decErr );
                    LeaveIfCorruptL(decErr);
                    
                    TRAP( decErr, iDecoder = CExtJpegDecoder::FileNewL(
                            CExtJpegDecoder::ESwImplementation, iFs, fullName, options) );
                    
                    if ( decErr != KErrNone )
                        {
                        TN_DEBUG2( "CThumbnailImageDecoder::CreateDecoderL() - SW CExtJpegDecoder failed %d", decErr);
                        OstTrace1( TRACE_NORMAL, DUP11_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - SW CExtJpegDecoder failed;decErr=%d", decErr );
                        LeaveIfCorruptL(decErr);
                        
                        TRAP( decErr, iDecoder = CImageDecoder::FileNewL( iFile, ContentAccess::EPeek, options ));
                        
                        if( decErr != KErrNone)
                            {
                            TN_DEBUG2( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder failed %d", decErr);
                            OstTrace1( TRACE_NORMAL, DUP12_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder failed ;decErr=%d", decErr );
                            User::Leave( decErr );
                            }
                        
                        TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder created" );
                        OstTrace0( TRACE_NORMAL, DUP13_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder created" );
                        }
                    else
                        {
                        TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - SW CExtJpegDecoder created" );
                        OstTrace0( TRACE_NORMAL, DUP14_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - SW CExtJpegDecoder created" );
                        }
                    }
                else 
                    {
                    TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - HW CExtJpegDecoder created" );
                    OstTrace0( TRACE_NORMAL, DUP15_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL" );
                    }
                }
            else
                {
                TRAPD( decErr, iDecoder = CExtJpegDecoder::DataNewL(
                        CExtJpegDecoder::EHwImplementation, iFs, *iBuffer, options ));
                
                if ( decErr != KErrNone )
                    {
                    TN_DEBUG2( "CThumbnailImageDecoder::CreateDecoderL() - HW CExtJpegDecoder failed %d", decErr);
                    OstTrace1( TRACE_NORMAL, DUP16_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - HW CExtJpegDecoder failed;decErr=%d", decErr );
                    LeaveIfCorruptL(decErr);
                    
                    TRAP( decErr, iDecoder = CExtJpegDecoder::DataNewL(
                            CExtJpegDecoder::ESwImplementation, iFs, *iBuffer, options ));
                    
                    if ( decErr != KErrNone )
                        {                       
                        TN_DEBUG2( "CThumbnailImageDecoder::CreateDecoderL() - SW CExtJpegDecoder failed %d", decErr);
                        OstTrace1( TRACE_NORMAL, DUP17_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - SW CExtJpegDecoder failed;decErr=%d", decErr );
                        LeaveIfCorruptL(decErr);
                        TRAPD( decErr, iDecoder = CImageDecoder::DataNewL( iFs, *iBuffer, iMimeType.Des8(), options) );
                        
                        if ( decErr != KErrNone )
                            {                        
                            TN_DEBUG2( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder failed %d", decErr);
                            OstTrace1( TRACE_NORMAL, DUP18_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder failed;decErr=%d", decErr );
                            LeaveIfCorruptL(decErr);
                            // don't force any mime type
                            TRAPD( decErr, iDecoder = CImageDecoder::DataNewL( iFs, *iBuffer, options ) );

                            if ( decErr != KErrNone )
                                {                                
                                TN_DEBUG2( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder no mime failed %d", decErr);
                                OstTrace1( TRACE_NORMAL, DUP19_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder no mime failed;decErr=%d", decErr );
                                User::Leave( decErr );
                                }
                            }
                        
                        TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - CImageDecoder created" );
                        OstTrace0( TRACE_NORMAL, DUP20_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - CImageDecoder created" );
                        }
                    else
                        {
                        TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - SW CExtJpegDecoder created" );
                        OstTrace0( TRACE_NORMAL, DUP21_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - SW CExtJpegDecoder created" );
                        }               
                    }
                else
                    {
                    TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() - HW CExtJpegDecoder created" );
                    OstTrace0( TRACE_NORMAL, DUP22_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - HW CExtJpegDecoder created" );
                    }               
                }
            }
        }
    
    TN_DEBUG1( "CThumbnailImageDecoder::CreateDecoderL() end" );
    OstTrace0( TRACE_NORMAL, DUP23_CTHUMBNAILIMAGEDECODER_CREATEDECODERL, "CThumbnailImageDecoder::CreateDecoderL - end" );
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::CreateExifDecoderL()
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::CreateExifDecoderL( CThumbnailManager
    ::TThumbnailQualityPreference aFlags )
    {
    TN_DEBUG1( "CThumbnailImageDecoder::CreateExifDecoderL() start" );
    OstTrace0( TRACE_NORMAL, CTHUMBNAILIMAGEDECODER_CREATEEXIFDECODERL, "CThumbnailImageDecoder::CreateExifDecoderL - start" );
    
    // If the image is in jpeg format, try to get thumbnail from EXIF data.
    CExifRead* reader = NULL;
    
    if ( !iBuffer )
        {    
        TInt64 size( 0 );
        User::LeaveIfError( iFile.Size( size ));
    
        TInt readSize = Min( size, KJpegLoadBufferSize );
    
        delete iJpegReadBuffer;
        iJpegReadBuffer = NULL;
        iJpegReadBuffer = HBufC8::NewL( readSize );
        TPtr8 localBuffer = iJpegReadBuffer->Des();
    
        User::LeaveIfError( iFile.Read( localBuffer, readSize ));
        reader = CExifRead::NewL( localBuffer, CExifRead::ENoJpeg );
        }
    else
        {
        reader = CExifRead::NewL( *iBuffer, CExifRead::ENoJpeg );
        }
    
    CleanupStack::PushL( reader );

    iExifThumbImage = reader->GetThumbnailL();
    CleanupStack::PopAndDestroy( reader );

    User::LeaveIfNull( iExifThumbImage );

    delete iDecoder;
    iDecoder = NULL;

    CImageDecoder::TOptions options;
    if ( aFlags == CThumbnailManager::EOptimizeForQuality )
        {
        options = ( CImageDecoder::TOptions )( CImageDecoder::EOptionNoDither );
        }
    else
        {
        options = ( CImageDecoder::TOptions )( CImageDecoder::EOptionNoDither |
            CImageDecoder::EPreferFastDecode  );
        }

    TRAPD( err, iDecoder = CExtJpegDecoder::DataNewL( iFs, * iExifThumbImage, options ));

    if ( err == KErrNotFound || err == KErrNotSupported )
        {
        delete iDecoder;
        iDecoder = NULL;

        iDecoder = CImageDecoder::DataNewL( iFs, * iExifThumbImage, options );
        }
    else
        {
        TN_DEBUG2( "CThumbnailImageDecoder::CreateExifDecoderL() - CExtJpegDecoder err == %d", err );
        User::LeaveIfError( err );
        }

    TN_DEBUG1( "CThumbnailImageDecoder::CreateExifDecoderL() end" );
    OstTrace0( TRACE_NORMAL, DUP1_CTHUMBNAILIMAGEDECODER_CREATEEXIFDECODERL, "CThumbnailImageDecoder::CreateExifDecoderL - end" );
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::CreateExifDecoderL()
// Returns size of original image
// -----------------------------------------------------------------------------
//
const TSize& CThumbnailImageDecoder::OriginalSize()const
    {
    return iOriginalSize;
    }

// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::LeaveIfCorruptL()
// Leave is image is corrupted
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::LeaveIfCorruptL(const TInt aError )
    {
    //no sense to try other codecs if image is corrupted
    if( aError == KErrCorrupt || aError == KErrUnderflow)
        {
        User::Leave( aError );
        }
    }

// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::ReadOrientationL()
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::ReadOrientationL()
    {
    if ( iBuffer )
        {
        iOrientation = Orientation( *iBuffer );
        return;
        }
    TInt64 size( 0 );
    User::LeaveIfError( iFile.Size( size ) );
    const TInt readSize = Min( size, KJpegLoadBufferSize );
    HBufC8* head = HBufC8::NewLC( readSize );
    TPtr8 ptr( head->Des() );
    User::LeaveIfError( iFile.Read( 0, ptr, readSize ) );
    // CreateExifDecoderL reads on from the start of the file
    TInt64 start( 0 );
    User::LeaveIfError( iFile.Seek( ESeekStart, start ) );
    iOrientation = Orientation( *head );
    CleanupStack::PopAndDestroy( head );
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::Orientation()
// Looks for the one tag in the start of a JPEG file. CExifRead is no help here: it refuses a file without the Exif directory or
// (by default) without every mandatory tag, and many edited pictures have only the orientation.
// -----------------------------------------------------------------------------
//
TUint16 CThumbnailImageDecoder::Orientation( const TDesC8& aJpeg )
    {
    const TInt length( aJpeg.Length() );
    TInt pos( 2 );    // behind the SOI marker
    while ( pos + 4 <= length && aJpeg[pos] == 0xFF )
        {
        const TInt marker( aJpeg[pos + 1] );
        const TInt segment( aJpeg[pos + 2] << 8 | aJpeg[pos + 3] );
        if ( marker == 0xDA || segment < 2 )
            {
            break;    // the picture itself starts, or nonsense
            }
        if ( marker == 0xE1 && pos + 18 <= length && aJpeg.Mid( pos + 4, 6 ) == KExifHead() )
            {
            const TPtrC8 tiff( aJpeg.Mid( pos + 10, Min( segment - 8, length - pos - 10 ) ) );
            if ( tiff.Length() < 8 )
                {
                break;
                }
            const TBool little( tiff[0] == 'I' );
            const TUint32 first( Number( tiff, 4, 4, little ) );
            if ( first > TUint32( tiff.Length() - 2 ) )
                {
                break;
                }
            const TInt tags( Number( tiff, first, 2, little ) );
            for ( TInt i = 0; i < tags; ++i )
                {
                const TInt tag( first + 2 + i * 12 );
                if ( tag + 12 > tiff.Length() )
                    {
                    break;
                    }
                if ( Number( tiff, tag, 2, little ) == 0x0112 )
                    {
                    const TUint32 value( Number( tiff, tag + 8, 2, little ) );
                    return value >= 1 && value <= 8 ? value : 1;
                    }
                }
            break;
            }
        pos += 2 + segment;
        }
    return 1;
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::Number()
// A number of the TIFF structure; the caller has checked that it lies inside.
// -----------------------------------------------------------------------------
//
TUint32 CThumbnailImageDecoder::Number( const TDesC8& aData, TInt aPos, TInt aBytes, TBool aLittle )
    {
    TUint32 value( 0 );
    for ( TInt i = 0; i < aBytes; ++i )
        {
        value = value << 8 | aData[aLittle ? aPos + aBytes - 1 - i : aPos + i];
        }
    return value;
    }


// -----------------------------------------------------------------------------
// CThumbnailImageDecoder::TurnL()
// Each pixel of the decoded bitmap goes to its place in the upright one. EXIF: 2 = mirrored, 3 = upside down, 4 = both,
// 5 = mirrored and lying, 6 = to be turned clockwise, 7 = mirrored and lying the other way, 8 = to be turned anticlockwise
// -----------------------------------------------------------------------------
//
void CThumbnailImageDecoder::TurnL()
    {
    TInt bytes( 0 );
    switch ( iBitmap->DisplayMode() )
        {
        case EColor4K:
        case EColor64K:
            bytes = 2;
            break;
        case EColor16M:
            bytes = 3;
            break;
        case EColor16MU:
        case EColor16MA:
        case EColor16MAP:
            bytes = 4;
            break;
        default:
            User::Leave( KErrNotSupported );
        }
    const TSize from( iBitmap->SizeInPixels() );
    const TBool lying( iOrientation >= 5 );
    CFbsBitmap* turned = new( ELeave )CFbsBitmap();
    CleanupStack::PushL( turned );
    User::LeaveIfError( turned->Create( lying ? TSize( from.iHeight, from.iWidth ) : from, iBitmap->DisplayMode() ) );
    const TInt fromStride( iBitmap->DataStride() );
    const TInt toStride( turned->DataStride() );
    const TInt right( from.iWidth - 1 );
    const TInt bottom( from.iHeight - 1 );
    // where the pixel (0,0) goes, and the steps for the next pixel and the next line
    TPoint origin;
    TPoint stepX;
    TPoint stepY;
    switch ( iOrientation )
        {
        case 2: origin.SetXY( right, 0 );      stepX.SetXY( -1, 0 ); stepY.SetXY( 0, 1 );  break;
        case 3: origin.SetXY( right, bottom ); stepX.SetXY( -1, 0 ); stepY.SetXY( 0, -1 ); break;
        case 4: origin.SetXY( 0, bottom );     stepX.SetXY( 1, 0 );  stepY.SetXY( 0, -1 ); break;
        case 5: origin.SetXY( 0, 0 );          stepX.SetXY( 0, 1 );  stepY.SetXY( 1, 0 );  break;
        case 6: origin.SetXY( bottom, 0 );     stepX.SetXY( 0, 1 );  stepY.SetXY( -1, 0 ); break;
        case 7: origin.SetXY( bottom, right ); stepX.SetXY( 0, -1 ); stepY.SetXY( -1, 0 ); break;
        default: origin.SetXY( 0, right );     stepX.SetXY( 0, -1 ); stepY.SetXY( 1, 0 );  break;
        }
    iBitmap->BeginDataAccess();
    turned->BeginDataAccess();
    const TUint8* source = reinterpret_cast<const TUint8*>( iBitmap->DataAddress() );
    TUint8* target = reinterpret_cast<TUint8*>( turned->DataAddress() );
    const TInt nextPixel( stepX.iX * bytes + stepX.iY * toStride );
    for ( TInt y = 0; y < from.iHeight; ++y )
        {
        const TUint8* read = source + y * fromStride;
        TUint8* write = target + ( origin.iX + y * stepY.iX ) * bytes + ( origin.iY + y * stepY.iY ) * toStride;
        for ( TInt x = 0; x < from.iWidth; ++x )
            {
            for ( TInt i = 0; i < bytes; ++i )
                {
                write[i] = read[i];
                }
            read += bytes;
            write += nextPixel;
            }
        }
    turned->EndDataAccess();
    iBitmap->EndDataAccess( ETrue );
    CleanupStack::Pop( turned );
    delete iBitmap;
    iBitmap = turned;
    }

//End of file
