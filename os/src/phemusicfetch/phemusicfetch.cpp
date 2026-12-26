// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phemusicfetch.cpp -- OURS: "select a sound" for every application that asks the media fetch library (MGFetch::RunL with EAudioFile or EMusicFile):
// the track of a Photos slide show, a sound to attach. The plug-in for sounds was never published (Photos brings the one for pictures and
// films), so such a request ended with KErrNotSupported. The list is the one of the profile settings (CMediaFileList).
#include <badesca.h>
#include <ecom/implementationproxy.h>
#include <mediafetchimplementation.h>
#include <mediafilelist.h>
#include <mgfetch.h>
#include <mmgfetchverifier.h>

NONSHARABLE_CLASS(CPheMusicFetch) : public CMediaFetchImplementation
	{
public:
	static CPheMusicFetch* NewL() { return new (ELeave) CPheMusicFetch; }
	~CPheMusicFetch() { delete iHeading; }
private:
	// CMediaFetchImplementation
	void SetMultiSelectionL(TBool) {}				// the list gives one sound
	void SetMimeTypesL(const MDesCArray&) {}
	void SetSelectionSoftkeyL(const TDesC&) {}
	void SetHeadingL(const TDesC& aHeading);
	void SetVerifierL(MMGFetchVerifier& aVerifier) { iVerifier = &aVerifier; }
	void GetCancelerL(MMGFetchCanceler*& aCanceler) { aCanceler = NULL; }
	TBool LaunchL(CDesCArray& aSelectedFiles, TMediaFileType aMediaType);
private:
	HBufC* iHeading;
	MMGFetchVerifier* iVerifier;	// not owned
	};

void CPheMusicFetch::SetHeadingL(const TDesC& aHeading)
	{
	HBufC* heading = aHeading.AllocL();
	delete iHeading;
	iHeading = heading;
	}

/** Shows the list once: ETrue = a sound is chosen and the caller accepts it. A sound the caller refuses ends the selection: the caller
has just shown a note that says why, and a list opened again would cover it. */
TBool CPheMusicFetch::LaunchL(CDesCArray& aSelectedFiles, TMediaFileType /*aMediaType*/)
	{
	HBufC* name = HBufC::NewLC(KMaxFileName);
	CMediaFileList* list = CMediaFileList::NewL();		// good for one showing: its dialog deletes itself
	CleanupStack::PushL(list);
	if (iHeading)
		{
		list->SetAttrL(CMediaFileList::EAttrTitle, *iHeading);
		}
	list->SetAttrL(CMediaFileList::EAttrExcludeFolder, CMediaFileList::EFolderVideos);
	TPtr file = name->Des();
	TInt nullItem = KErrNotFound;
	TBool chosen = list->ShowMediaFileListL(&file, &nullItem, NULL, NULL);
	CleanupStack::PopAndDestroy(list);
	if (chosen)
		{
		aSelectedFiles.Reset();
		aSelectedFiles.AppendL(*name);
		if (iVerifier && !iVerifier->VerifySelectionL(&aSelectedFiles))
			{
			aSelectedFiles.Reset();
			chosen = EFalse;
			}
		}
	CleanupStack::PopAndDestroy(name);
	return chosen;
	}

const TImplementationProxy KPheMusicFetchTable[] =
	{
	IMPLEMENTATION_PROXY_ENTRY(0xE7015D11, CPheMusicFetch::NewL)
	};

EXPORT_C const TImplementationProxy* ImplementationGroupProxy(TInt& aTableCount)
	{
	aTableCount = sizeof(KPheMusicFetchTable) / sizeof(TImplementationProxy);
	return KPheMusicFetchTable;
	}
