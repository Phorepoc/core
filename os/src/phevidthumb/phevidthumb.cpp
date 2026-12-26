// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phevidthumb.cpp -- OURS: the preview picture of a video for the thumbnail server (ECOM interface 0x102830A9, "video/*").
// One key picture of the film is read with the player's file reader (mp4demux) and decoded by whatever DevVideo decoder the
// system has. The release's provider + engine (thumbnailvideoprovider, tneengine) are not used: they take only pictures of
// up to 20 KB, only the baseline profile of H.264, and copy the lengths found in the file without looking at the buffer.
#include <e32base.h>
#include <e32math.h>
#include <ecom/ecom.h>
#include <ecom/implementationproxy.h>
#include <f32file.h>
#include <f32file64.h>
#include <fbs.h>
#include <mmf/devvideo/devvideoplay.h>

#include "thumbnailprovider.h"
#include "mp4demux.h"
#include "pictureturn.h"

namespace
	{
	const TInt KMaxMoov = 32 * 1024 * 1024;			// as the player
	const TInt KMaxSample = 16 * 1024 * 1024;
	const TInt KMaxSide = 8192;
	const TInt KTimeLimit = 15 * 1000 * 1000;		// us for one key picture; a decoder that answers nothing
	const TInt64 KWanted = 10 * 1000 * 1000;		// us into the film, or a quarter of a shorter one: openings are often black
	const TInt KTries = 4;							// key pictures looked at before a dark one is taken after all
	const TInt KEnough = 640;						// the largest preview the server keeps is 640 wide: larger pictures are averaged down

	struct TKeyPicture
		{
		TInt64 iOffset;
		TInt iSize;
		};
	}

class CPheVidThumb : public CThumbnailProvider, public MMMFDevVideoPlayObserver
	{
public:
	static CPheVidThumb* NewL();
	~CPheVidThumb();

	// CThumbnailProvider
	void GetThumbnailL(RFs& aFs, RFile64& aFile, const TDataType& aMimeType, const CThumbnailManager::TThumbnailFlags aFlags,
		const TDisplayMode aDisplayMode, const CThumbnailManager::TThumbnailQualityPreference aQualityPreference);
	void GetThumbnailL(RFs& aFs, TDesC8* aBuffer, const TDataType& aMimeType, const CThumbnailManager::TThumbnailFlags aFlags,
		const TDisplayMode aDisplayMode, const CThumbnailManager::TThumbnailQualityPreference aQualityPreference);
	void GetThumbnailL(RFs& aFs, TDesC8& aBuffer);
	void CancelGetThumbnail();

	void Finished(TInt aTimer);

private:
	// The end of a decoding, outside of the decoder's calls. Its request is the time limit; a result cuts it short.
	class CEnd : public CActive
		{
	public:
		CEnd(CPheVidThumb& aOwner) : CActive(EPriorityStandard), iOwner(aOwner) { CActiveScheduler::Add(this); }
		~CEnd() { Cancel(); iTimer.Close(); }
		TInt Create() { return iTimer.CreateLocal(); }
		void Wait() { iTimer.After(iStatus, KTimeLimit); SetActive(); }
		void Now() { iTimer.Cancel(); }
	private:
		void RunL() { iOwner.Finished(iStatus.Int()); }
		void DoCancel() { iTimer.Cancel(); }
		CPheVidThumb& iOwner;
		RTimer iTimer;
		};

	// MMMFDevVideoPlayObserver
	void MdvpoNewBuffers() { Feed(); }
	void MdvpoReturnPicture(TVideoPicture*) {}
	void MdvpoSupplementalInformation(const TDesC8&, const TTimeIntervalMicroSeconds&, const TPictureId&) {}
	void MdvpoPictureLoss() {}
	void MdvpoPictureLoss(const TArray<TPictureId>&) {}
	void MdvpoSliceLoss(TUint, TUint, const TPictureId&) {}
	void MdvpoReferencePictureSelection(const TDesC8&) {}
	void MdvpoTimedSnapshotComplete(TInt, TPictureData*, const TTimeIntervalMicroSeconds&, const TPictureId&) {}
	void MdvpoNewPictures();
	void MdvpoFatalError(TInt aError) { Result(aError == KErrNone ? KErrGeneral : aError); }
	void MdvpoInitComplete(TInt aError);
	void MdvpoStreamEnd() { Result(KErrCorrupt); }		// (after a picture it changes nothing)

	CPheVidThumb() {}
	void ConstructL();
	static int ReadCb(void* aCtx, uint64_t aPos, uint8_t* aDst, uint32_t aLen);
	static bool SampleCb(void* aCtx, const mp4::TSample& aSample);
	void OpenL();
	void DecodeL();
	void ReadKeyL();
	void Feed();
	void Result(TInt aError);
	void TakeL(const TVideoPicture& aPicture);
	void Clear();

	CEnd* iEnd;
	RFile64 iFile;
	HBufC8* iMoov;
	mp4::TMovie iMovie;
	RArray<TKeyPicture> iKeys;			// those from the wanted time on, and the last one before it
	TInt64 iFrom;				// the wanted time in the track's units
	TInt iTry;
	HBufC8* iData;				// the key picture as the decoder wants it
	CMMFDevVideoPlay* iPlay;
	TBool iFed, iDone, iDark;
	TInt iError;
	CFbsBitmap* iBitmap;
	};

CPheVidThumb* CPheVidThumb::NewL()
	{
	CPheVidThumb* self = new (ELeave) CPheVidThumb();
	CleanupStack::PushL(self);
	self->ConstructL();
	CleanupStack::Pop(self);
	return self;
	}

void CPheVidThumb::ConstructL()
	{
	iEnd = new (ELeave) CEnd(*this);
	User::LeaveIfError(iEnd->Create());
	}

CPheVidThumb::~CPheVidThumb()
	{
	Clear();
	delete iEnd;
	REComSession::DestroyedImplementation(iDtor_ID_Key);
	}

void CPheVidThumb::Clear()
	{
	if (iEnd)
		{
		iEnd->Cancel();
		}
	delete iPlay;
	iPlay = NULL;
	delete iData;
	iData = NULL;
	delete iMoov;
	iMoov = NULL;
	delete iBitmap;
	iBitmap = NULL;
	iKeys.Reset();
	iFile.Close();
	}

void CPheVidThumb::GetThumbnailL(RFs&, RFile64& aFile, const TDataType&, const CThumbnailManager::TThumbnailFlags aFlags,
	const TDisplayMode, const CThumbnailManager::TThumbnailQualityPreference)
	{
	Clear();
	iFlags = aFlags;
	iTry = 0;
	User::LeaveIfError(iFile.Duplicate(aFile));		// (the server closes its own)
	TRAPD(r, OpenL(); DecodeL());
	if (r != KErrNone)
		{
		Clear();
		User::Leave(r);
		}
	}

void CPheVidThumb::GetThumbnailL(RFs&, TDesC8*, const TDataType&, const CThumbnailManager::TThumbnailFlags, const TDisplayMode,
	const CThumbnailManager::TThumbnailQualityPreference)
	{
	User::Leave(KErrNotSupported);					// (a video is always a file; the buffer stays the server's)
	}

void CPheVidThumb::GetThumbnailL(RFs&, TDesC8&)
	{
	User::Leave(KErrNotSupported);
	}

void CPheVidThumb::CancelGetThumbnail()
	{
	Clear();
	}

// --------------------------------------------------------------------------------------------------------------------
// the file

int CPheVidThumb::ReadCb(void* aCtx, uint64_t aPos, uint8_t* aDst, uint32_t aLen)
	{
	if (aLen > (uint32_t)KMaxTInt || aPos > (uint64_t)KMaxTInt64)
		{
		return -1;
		}
	TPtr8 to(aDst, (TInt)aLen);
	const TInt r = ((CPheVidThumb*)aCtx)->iFile.Read((TInt64)aPos, to, (TInt)aLen);
	return r == KErrNone ? to.Length() : -1;
	}

bool CPheVidThumb::SampleCb(void* aCtx, const mp4::TSample& aSample)
	{
	CPheVidThumb& me = *(CPheVidThumb*)aCtx;
	if (!aSample.iSync || !aSample.iSize || aSample.iSize > (uint32_t)KMaxSample)
		{
		return true;
		}
	if (aSample.iDts <= me.iFrom)
		{
		me.iKeys.Reset();
		}
	TKeyPicture k;
	k.iOffset = (TInt64)aSample.iOffset;
	k.iSize = (TInt)aSample.iSize;
	return me.iKeys.Append(k) == KErrNone && me.iKeys.Count() < KTries;
	}

void CPheVidThumb::OpenL()
	{
	TInt64 size = 0;
	User::LeaveIfError(iFile.Size(size));
	uint64_t pos = 0;
	uint32_t len = 0;
	if (mp4::Locate(ReadCb, this, (uint64_t)size, KMaxMoov, pos, len) != mp4::KOk || len == 0 || len > (uint32_t)KMaxMoov)
		{
		User::Leave(KErrNotSupported);
		}
	iMoov = HBufC8::NewL(len);
	TPtr8 to(iMoov->Des());
	User::LeaveIfError(iFile.Read((TInt64)pos, to, len));
	if (to.Length() != (TInt)len || iMovie.Parse(iMoov->Ptr(), len) != mp4::KOk || !iMovie.iTimescale)
		{
		User::Leave(KErrNotSupported);
		}
	iFrom = Min((TInt64)(iMovie.iDuration / 4), KWanted * (TInt64)iMovie.iTimescale / 1000000);
	(void)iMovie.Walk(SampleCb, this);				// (stopped once there are enough)
	if (iKeys.Count() == 0)
		{
		User::Leave(KErrNotSupported);
		}
	}

// The key picture of this try with its headers, in the form of a stream (start codes instead of lengths).
void CPheVidThumb::ReadKeyL()
	{
	const TKeyPicture& key = iKeys[iTry];
	HBufC8* raw = HBufC8::NewLC(key.iSize);
	TPtr8 to(raw->Des());
	User::LeaveIfError(iFile.Read(key.iOffset, to, key.iSize));
	if (to.Length() != key.iSize)
		{
		User::Leave(KErrCorrupt);
		}
	const TInt heads = (TInt)iMovie.ParameterSetsSize();
	const TInt prefix = (TInt)iMovie.iNalLenSize;		// 0 = MPEG-4 part 2 and H.263, which have start codes already
	TInt total = heads;
	for (TInt pass = 0; pass < 2; ++pass)
		{
		if (pass == 1)
			{
			delete iData;
			iData = NULL;
			iData = HBufC8::NewL(total);
			TPtr8 des(iData->Des());
			des.SetLength(heads);
			if (heads && (TInt)iMovie.ParameterSets((TUint8*)des.Ptr(), heads) != heads)
				{
				User::Leave(KErrCorrupt);
				}
			}
		if (!prefix)
			{
			if (pass == 0)
				{
				total += key.iSize;
				}
			else
				{
				iData->Des().Append(*raw);
				}
			continue;
			}
		for (TInt p = 0; p < key.iSize;)
			{
			if (prefix > key.iSize - p)
				{
				User::Leave(KErrCorrupt);
				}
			TUint32 len = 0;
			for (TInt i = 0; i < prefix; ++i)
				{
				len = (len << 8) | (*raw)[p + i];
				}
			p += prefix;
			if (len > (TUint32)(key.iSize - p))
				{
				User::Leave(KErrCorrupt);
				}
			if (pass == 0)
				{
				total += 4 + (TInt)len;
				}
			else
				{
				_LIT8(KStart, "\0\0\0\1");
				iData->Des().Append(KStart);
				iData->Des().Append(raw->Mid(p, (TInt)len));
				}
			p += (TInt)len;
			}
		}
	CleanupStack::PopAndDestroy(raw);
	}

// --------------------------------------------------------------------------------------------------------------------
// the decoder

void CPheVidThumb::DecodeL()
	{
	ReadKeyL();
	delete iPlay;
	iPlay = NULL;
	iFed = iDone = EFalse;
	iError = KErrNone;
	iPlay = CMMFDevVideoPlay::NewL(*this);
	_LIT8(KAvc, "video/H264");
	_LIT8(KMpeg4, "video/mp4v-es");
	_LIT8(KH263, "video/H263-2000");
	TPtrC8 mime(KMpeg4);
	if (iMovie.iNalLenSize)
		{
		mime.Set(KAvc);
		}
	else if (iMovie.IsH263())
		{
		mime.Set(KH263);
		}
	RArray<TUid> decoders;
	CleanupClosePushL(decoders);
	TRAPD(r, iPlay->FindDecodersL(mime, 0, decoders, EFalse));
	TBool ok = EFalse;
	THwDeviceId device(0);
	for (TInt i = 0; r == KErrNone && i < decoders.Count() && !ok; ++i)
		{
		RArray<TUncompressedVideoFormat> formats;
		CleanupClosePushL(formats);
		TRAPD(e, device = iPlay->SelectDecoderL(decoders[i]); iPlay->GetOutputFormatListL(device, formats));
		for (TInt f = 0; e == KErrNone && f < formats.Count() && !ok; ++f)
			{
			if (formats[f].iDataFormat == EYuvRawData && formats[f].iYuvFormat.iDataLayout == EYuvDataSemiPlanar)
				{
				iPlay->SetOutputFormatL(device, formats[f]);
				ok = ETrue;
				}
			}
		CleanupStack::PopAndDestroy(&formats);
		}
	CleanupStack::PopAndDestroy(&decoders);
	if (!ok)
		{
		// Not KErrNotSupported or KErrNotFound: with those the server never asks for this film again, and the codec pack may
		// be installed later.
		User::Leave(KErrHardwareNotAvailable);
		}
	CCompressedVideoFormat* format = CCompressedVideoFormat::NewL(mime);
	CleanupStack::PushL(format);
	iPlay->SetInputFormatL(device, *format, EDuCodedPicture, EDuElementaryStream, ETrue);
	CleanupStack::PopAndDestroy(format);
	iEnd->Wait();
	iPlay->Initialize();							// (MdvpoInitComplete may arrive before this returns)
	}

void CPheVidThumb::MdvpoInitComplete(TInt aError)
	{
	if (aError != KErrNone)
		{
		Result(aError);
		return;
		}
	iPlay->Start();
	Feed();
	}

void CPheVidThumb::Feed()
	{
	if (iFed || iDone || !iData)
		{
		return;
		}
	TVideoInputBuffer* buffer = NULL;
	TRAPD(r, buffer = iPlay->GetBufferL(iData->Length()));
	if (r == KErrNone && !buffer)
		{
		return;										// MdvpoNewBuffers follows
		}
	if (r == KErrNone && buffer->iData.MaxLength() < iData->Length())
		{
		r = KErrTooBig;
		}
	if (r == KErrNone)
		{
		iFed = ETrue;
		buffer->iData.Copy(*iData);
		buffer->iOptions = TVideoInputBuffer::EPresentationTimestamp;
		buffer->iPresentationTimestamp = TTimeIntervalMicroSeconds(0);
		TRAP(r, iPlay->WriteCodedDataL(buffer));
		}
	if (r != KErrNone)
		{
		Result(r);
		return;
		}
	iPlay->InputEnd();								// (a decoder that reorders pictures holds this one until then)
	}

void CPheVidThumb::MdvpoNewPictures()
	{
	for (;;)
		{
		TVideoPicture* picture = NULL;
		TRAPD(r, picture = iPlay->NextPictureL());
		if (r != KErrNone || !picture)
			{
			return;
			}
		if (!iDone)
			{
			TRAP(r, TakeL(*picture));
			}
		iPlay->ReturnPicture(picture);
		Result(r);
		}
	}

// The first answer counts. The rest is done in Finished(): the decoder cannot be deleted from its own call.
void CPheVidThumb::Result(TInt aError)
	{
	if (iDone)
		{
		return;
		}
	iDone = ETrue;
	iError = aError;
	iEnd->Now();
	}

void CPheVidThumb::Finished(TInt)
	{
	if (!iDone)
		{
		iError = KErrTimedOut;
		}
	delete iPlay;
	iPlay = NULL;
	if (iError == KErrNone && iDark && iTry + 1 < iKeys.Count())
		{
		++iTry;
		TRAPD(r, DecodeL());
		if (r == KErrNone)
			{
			return;
			}
		iEnd->Cancel();								// the dark picture will do
		}
	const TInt error = iBitmap ? KErrNone : (iError == KErrNone ? KErrGeneral : iError);
	CFbsBitmap* bitmap = iBitmap;
	iBitmap = NULL;
	const TSize size(iOriginalSize);
	Clear();
	iObserver->ThumbnailProviderReady(error, bitmap, size, EFalse, EFalse);		// (takes the bitmap)
	}

// --------------------------------------------------------------------------------------------------------------------
// the picture

static inline TUint8 Byte(TInt aValue)
	{
	return (TUint8)(aValue < 0 ? 0 : aValue > 255 ? 255 : aValue);
	}

// Rows of iDataSize.iWidth bytes, then U and V in turn at half the size.
void CPheVidThumb::TakeL(const TVideoPicture& aPicture)
	{
	const TPictureData& data = aPicture.iData;
	if (data.iDataFormat != EYuvRawData || !data.iRawData)
		{
		User::Leave(KErrNotSupported);
		}
	const TInt pitch = data.iDataSize.iWidth;
	const TInt rows = data.iDataSize.iHeight;
	TRect crop(TPoint(0, 0), data.iDataSize);
	if (aPicture.iOptions & TVideoPicture::ECropRect)
		{
		crop.Intersection(aPicture.iCropRect);
		}
	if (pitch <= 0 || rows <= 0 || pitch > KMaxSide || rows > KMaxSide || data.iRawData->Length() / pitch < rows + rows / 2 ||
		crop.Width() < 2 || crop.Height() < 2)
		{
		User::Leave(KErrCorrupt);
		}
	const TInt step = Max(1, Max(crop.Width(), crop.Height()) / KEnough);
	const TSize size(crop.Width() / step, crop.Height() / step);
	if (size.iWidth < 1 || size.iHeight < 1)
		{
		User::Leave(KErrCorrupt);
		}
	CFbsBitmap* bitmap = new (ELeave) CFbsBitmap();
	CleanupStack::PushL(bitmap);
	User::LeaveIfError(bitmap->Create(size, EColor16MU));
	const TUint8* y = data.iRawData->Ptr();
	const TUint8* uv = y + pitch * rows;
	const TInt area = step * step;
	TInt low = 255;
	TInt high = 0;
	TInt64 sum = 0;
	bitmap->LockHeap();
	TUint8* line = (TUint8*)bitmap->DataAddress();
	const TInt stride = bitmap->DataStride();
	for (TInt row = 0; row < size.iHeight; ++row, line += stride)
		{
		TUint32* to = (TUint32*)line;
		const TInt top = crop.iTl.iY + row * step;
		const TUint8* colours = uv + (top / 2) * pitch;
		for (TInt column = 0; column < size.iWidth; ++column)
			{
			const TInt left = crop.iTl.iX + column * step;
			TInt light = 0;
			for (TInt i = 0; i < step; ++i)
				{
				const TUint8* from = y + (top + i) * pitch + left;
				for (TInt j = 0; j < step; ++j)
					{
					light += from[j];
					}
				}
			light /= area;
			low = Min(low, light);
			high = Max(high, light);
			sum += light;
			const TInt c = 298 * (light - 16);
			const TInt d = colours[left & ~1] - 128;
			const TInt e = colours[left | 1] - 128;
			to[column] = 0xff000000u | (Byte((c + 409 * e + 128) >> 8) << 16) | (Byte((c - 100 * d - 208 * e + 128) >> 8) << 8) |
				Byte((c + 516 * d + 128) >> 8);
			}
		}
	bitmap->UnlockHeap();
	const TInt average = (TInt)(sum / (size.iWidth * size.iHeight));
	iDark = high - low < 24 || average < 28;			// one colour, or nearly black (16 = black)
	static const TUint8 KExif[4] = { 1, 6, 3, 8 };		// the same turns as the photos' notes count them
	const TInt turn = KExif[iMovie.iTurn & 3];
	PictureTurn::TurnL(*bitmap, turn);
	CleanupStack::Pop(bitmap);
	delete iBitmap;
	iBitmap = bitmap;
	iOriginalSize = PictureTurn::Lying(turn) ? TSize(crop.Height(), crop.Width()) : crop.Size();
	}

// --------------------------------------------------------------------------------------------------------------------

const TImplementationProxy KImplementationTable[] =
	{
	IMPLEMENTATION_PROXY_ENTRY(0xE70157D9, CPheVidThumb::NewL)
	};

EXPORT_C const TImplementationProxy* ImplementationGroupProxy(TInt& aTableCount)
	{
	aTableCount = sizeof(KImplementationTable) / sizeof(TImplementationProxy);
	return KImplementationTable;
	}
