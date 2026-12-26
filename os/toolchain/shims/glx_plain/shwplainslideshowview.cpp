/*
* Copyright (c) 2026 Phorepoc contributors.
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of "Eclipse Public License v1.0"
* which accompanies this distribution, and is available
* at the URL "http://www.eclipse.org/legal/epl-v10.html".
*/
// shwplainslideshowview.cpp -- OURS: the slide show of Photos without ALFRED (Classic renderer). The lists are made as in shwslideshowview.cpp: a filter on the
// list the slide show was started from takes the pictures (or the marked ones) in the order of the settings.

#include <avkon.hrh>
#include <aknappui.h>
#include <akntoolbar.h>
#include <aknutils.h>
#include <aknviewappui.h>
#include <data_caging_path_literals.hrh>
#include <eikbtgpc.h>
#include <eikcba.h>
#include <mpxcollectionpath.h>
#include <mpxmessagegeneraldefs.h>
#include <mpxplaybackframeworkdefs.h>
#include <mpxplaybackmessage.h>
#include <mpxplaybackobserver.h>
#include <mpxplaybackutility.h>
#include <s32mem.h>
#include <glxerrormanager.h>
#include <glxfilterfactory.h>
#include <glxmedia.h>
#include <glxthumbnailattributeinfo.h>
#include <glxresourceutilities.h>
#include <glxuiutility.h>
#include <mglxmedialist.h>
#include <shwslideshowview.rsg>
#include "shwplainslideshowview.h"
#include "shwsettingsmodel.h"
#include "shwslideshowbacklighttimer.h"
#include "shwslideshowview.hrh"

_LIT(KPlainShowResource, "shwslideshowview.rsc");
const TInt KPlainShowViewId = 0x20007199;	// as CShwSlideshowView
const TInt KPlainShowKeysTime = 5000000;	// the softkeys go away after 5 s

const TInt KPlainShowPassTime = 50000;		// a file that cannot be shown is left after this

/** The track of the slide show settings, over and over, through the player framework as in the original (shwmusiccontrol.cpp). */
NONSHARABLE_CLASS(CShwPlainMusic) : public CBase, public MMPXPlaybackObserver, public MMPXPlaybackCallback
	{
public:
	static CShwPlainMusic* NewL(const TDesC& aFile);
	~CShwPlainMusic();
	void Run(TBool aRun);
private:
	void ConstructL(const TDesC& aFile);
	// MMPXPlaybackObserver
	void HandlePlaybackMessage(const CMPXMessage& aMessage);
	// MMPXPlaybackCallback
	void HandlePropertyL(TMPXPlaybackProperty, TInt, TInt) {}
	void HandleSubPlayerNamesL(TUid, const MDesCArray*, TBool, TInt) {}
	void HandleMediaL(const CMPXMedia&, TInt) {}
private:
	MMPXPlaybackUtility* iPlayer;
	TBool iReady;
	TBool iRun;
	};

CShwPlainMusic* CShwPlainMusic::NewL(const TDesC& aFile)
	{
	CShwPlainMusic* self = new (ELeave) CShwPlainMusic();
	CleanupStack::PushL(self);
	self->ConstructL(aFile);
	CleanupStack::Pop(self);
	return self;
	}

void CShwPlainMusic::ConstructL(const TDesC& aFile)
	{
	iPlayer = MMPXPlaybackUtility::NewL(KPbModeNewPlayer, this);
	RFs& fs = CCoeEnv::Static()->FsSession();
	RFile file;
	User::LeaveIfError(file.Open(fs, aFile, EFileRead | EFileShareReadersOrWriters));
	CleanupClosePushL(file);
	iPlayer->InitL(file);
	CleanupStack::PopAndDestroy(&file);
	iPlayer->SetL(EPbPropertyRepeatMode, EPbRepeatOne);
	}

CShwPlainMusic::~CShwPlainMusic()
	{
	if (iPlayer)
		{
		TRAP_IGNORE(iPlayer->RemoveObserverL(*this));
		TRAP_IGNORE(iPlayer->CommandL(EPbCmdClose));
		iPlayer->Close();
		}
	}

void CShwPlainMusic::Run(TBool aRun)
	{
	if (aRun != iRun)
		{
		iRun = aRun;
		if (iReady)
			{
			TRAP_IGNORE(iPlayer->CommandL(aRun ? EPbCmdPlay : EPbCmdPause));
			}
		}
	}

void CShwPlainMusic::HandlePlaybackMessage(const CMPXMessage& aMessage)
	{
	const TMPXPlaybackMessage::TEvent* event = aMessage.Value<TMPXPlaybackMessage::TEvent>(KMPXMessageGeneralEvent);
	if (event && *event == TMPXPlaybackMessage::EInitializeComplete)
		{
		iReady = ETrue;
		if (iRun)
			{
			TRAP_IGNORE(iPlayer->CommandL(EPbCmdPlay));
			}
		}
	}

CShwPlainSlideshowView* CShwPlainSlideshowView::NewLC()
	{
	CShwPlainSlideshowView* self = new (ELeave) CShwPlainSlideshowView();
	CleanupStack::PushL(self);
	self->ConstructL();
	return self;
	}

CShwPlainSlideshowView::CShwPlainSlideshowView()
	: CGlxViewBase(ETrue)	// synchronous activation, as CShwSlideshowView
	{
	}

void CShwPlainSlideshowView::ConstructL()
	{
	TFileName file(KDC_APP_RESOURCE_DIR);
	file.Append(KPlainShowResource);
	CGlxResourceUtilities::GetResourceFilenameL(file);
	iResource = iCoeEnv->AddResourceFileL(file);
	BaseConstructL(R_SHW_SLIDESHOW_PAUSE_VIEW);	// the one with softkeys
	ViewBaseConstructL();
	iStart = new (ELeave) CAsyncCallBack(TCallBack(Start, this), CActive::EPriorityStandard);
	iNext = CPeriodic::NewL(CActive::EPriorityStandard);
	iKeysOff = CPeriodic::NewL(CActive::EPriorityStandard);
	iBackLight = CShwSlideshowBackLightTimer::NewL();
	}

CShwPlainSlideshowView::~CShwPlainSlideshowView()
	{
	delete iPicture;
	delete iMusic;
	delete iStart;
	delete iNext;
	delete iKeysOff;
	delete iBackLight;
	CloseLists();
	if (iResource)
		{
		iCoeEnv->DeleteResourceFile(iResource);
		}
	}

TUid CShwPlainSlideshowView::Id() const
	{
	return TUid::Uid(KPlainShowViewId);
	}

void CShwPlainSlideshowView::DoViewActivateL(const TVwsViewId&, TUid, const TDesC8& aCustomMessage)
	{
	AppUi()->StatusPane()->MakeVisible(EFalse);
	AppUi()->Cba()->MakeVisible(EFalse);
	CAknToolbar* toolbar = AppUi()->PopupToolbar();
	if (toolbar)
		{
		toolbar->SetToolbarVisibility(EFalse);
		}
	iPassed = 0;
	iPaused = EFalse;
	ShowKeysL(EFalse);
	iInFront = ETrue;
	ReadMessageL(aCustomMessage);
	iBackLight->StartL();
	}

void CShwPlainSlideshowView::DoViewDeactivate()
	{
	iStart->Cancel();
	iNext->Cancel();
	iKeysOff->Cancel();
	iBackLight->Cancel();
	delete iMusic;
	iMusic = NULL;
	if (iPicture)
		{
		AppUi()->RemoveFromViewStack(*this, iPicture);
		delete iPicture;
		iPicture = NULL;
		}
	CloseLists();
	if (!iUiUtility->IsExitingState())	// on the way out the fonts are gone already
		{
		AppUi()->StatusPane()->MakeVisible(ETrue);
		}
	}

void CShwPlainSlideshowView::CloseLists()
	{
	if (iPlay)
		{
		if (iPlayObserved)
			{
			iPlay->RemoveMediaListObserver(this);
			}
		iPlay->Close();
		iPlay = NULL;
		}
	iPlayObserved = EFalse;
	if (iAll)
		{
		if (iAllObserved)
			{
			iAll->RemoveMediaListObserver(this);
			}
		iAll->Close();
		iAll = NULL;
		}
	iAllObserved = EFalse;
	delete iPath;
	iPath = NULL;
	}

/** The message of the slide show command: a direction (the settings' one is used, as in the original view) and the path of the list. */
void CShwPlainSlideshowView::ReadMessageL(const TDesC8& aMessage)
	{
	CShwSettingsModel* settings = CShwSettingsModel::NewL();
	CleanupStack::PushL(settings);
	iDirection = static_cast<NShwSlideshow::TPlayDirection>(settings->PlayOrderL());
	iDelay = Max(settings->TransDelayL(), 1) * 1000000;
	if (settings->MusicOnL())
		{
		TFileName track;
		settings->MusicNamePathL(track);
		TRAP_IGNORE(iMusic = CShwPlainMusic::NewL(track));	// a missing track does not stop the pictures
		}
	CleanupStack::PopAndDestroy(settings);
	RDesReadStream stream(aMessage);
	CleanupClosePushL(stream);
	stream.ReadInt32L();
	iPath = CMPXCollectionPath::NewL();
	iPath->InternalizeL(stream);
	CleanupStack::PopAndDestroy(&stream);
	iAll = MGlxMediaList::InstanceL(*iPath);
	if (iAll->IsPopulated())
		{
		MakePlayListL();	// now: the marks are lost when the previous view closes
		}
	else
		{
		iAll->AddMediaListObserverL(this);
		iAllObserved = ETrue;
		}
	}

void CShwPlainSlideshowView::MakePlayListL()
	{
	CMPXCollectionPath* path = iAll->PathLC();
	CleanupStack::Pop(path);	// the filter factory takes it
	CMPXFilter* filter = TGlxFilterFactory::CreateSlideShowFilterFromExistingFilterL(iAll->Filter(), path, iDirection);
	CleanupStack::PushL(filter);
	const TGlxHierarchyId hierarchy = TUid(NShwSlideshow::KEngineDllUid).iUid;
	iPlay = MGlxMediaList::InstanceL(*iPath, hierarchy, filter);
	CleanupStack::PopAndDestroy(filter);
	iPlay->AddMediaListObserverL(this);
	iPlayObserved = ETrue;
	if (iPlay->IsPopulated())
		{
		iStart->CallBack();
		}
	}

void CShwPlainSlideshowView::HandlePopulatedL(MGlxMediaList* aList)
	{
	if (aList == iAll || aList == iPlay)
		{
		iStart->CallBack();	// not from here: the list is busy
		}
	}

TInt CShwPlainSlideshowView::Start(TAny* aSelf)
	{
	CShwPlainSlideshowView* self = static_cast<CShwPlainSlideshowView*>(aSelf);
	TInt err = KErrNone;
	if (!self->iAll)
		{
		return KErrNone;
		}
	if (!self->iPlay)
		{
		TRAP(err, self->MakePlayListL());
		}
	else if (!self->iPicture)
		{
		TRAP(err, self->BeginL());
		}
	if (err != KErrNone)
		{
		TRAP_IGNORE(self->ProcessCommandL(EShwSlideshowCmdEnd));
		}
	return KErrNone;
	}

/** The first picture: the marked ones from their beginning, otherwise the one that was in focus. */
void CShwPlainSlideshowView::BeginL()
	{
	const TInt count = iPlay->Count();
	if (count < 1 || iAll->Count() < 1)
		{
		User::Leave(KErrNotFound);
		}
	TInt first = 0;
	const TInt focus = iAll->FocusIndex();
	if (!iPath->Selection().Count() && focus >= 0)
		{
		first = iPlay->Index(iAll->IdSpaceId(focus), iAll->Item(focus).Id());
		}
	iPlay->SetFocusL(NGlxListDefs::EAbsolute, first >= 0 && first < count ? first : 0);
	iPicture = CGlxPlainPicture::NewL(*iPlay, *iUiUtility, *this);
	iPicture->SetMopParent(this);
	AppUi()->AddToStackL(*this, iPicture);
	RunTimer();
	}

/** The time of a picture begins again; no time runs while the show is paused or in the background. */
void CShwPlainSlideshowView::RunTimer()
	{
	iNext->Cancel();
	const TBool run = iPicture && iInFront && !iPaused;
	if (iPicture && iInFront && AppUi()->StatusPane()->IsVisible())
		{
		// the previous view closes after this one has opened, and shows the title again
		AppUi()->StatusPane()->MakeVisible(EFalse);
		}
	if (run)
		{
		TInt delay = iDelay;
		if (ShownFails() && iPassed < iPlay->Count())
			{
			iPassed++;
			delay = KPlainShowPassTime;
			}
		else
			{
			iPassed = 0;
			}
		iNext->Start(delay, delay, TCallBack(NextPicture, this));
		}
	if (iMusic)
		{
		iMusic->Run(run);
		}
	}

/** Whether the file in focus has no picture (an empty or a damaged file). */
TBool CShwPlainSlideshowView::ShownFails() const
	{
	const TInt focus = iPlay->FocusIndex();
	TInt error = KErrNone;
	if (focus >= 0 && focus < iPlay->Count())
		{
		TRAP_IGNORE(error = GlxErrorManager::HasAttributeErrorL(iPlay->Item(focus).Properties(), KGlxMediaIdThumbnail));
		}
	return error != KErrNone;
	}

void CShwPlainSlideshowView::Advance()
	{
	if (iPicture)
		{
		TRAP_IGNORE(iPicture->StepL(1));
		}
	}

TInt CShwPlainSlideshowView::NextPicture(TAny* aSelf)
	{
	static_cast<CShwPlainSlideshowView*>(aSelf)->Advance();
	return KErrNone;
	}

void CShwPlainSlideshowView::ShowKeysL(TBool aShow)
	{
	iKeysOff->Cancel();
	iKeysOn = aShow;
	Cba()->SetCommandSetL(iPaused ? R_SHW_SOFTKEYS_END_CONTINUE : R_SHW_SOFTKEYS_END_PAUSE);
	// the keys of a keyboard work while the softkeys are hidden, too
	static_cast<CEikCba*>(Cba()->ButtonGroup())->SetButtonGroupFlags(Cba()->ButtonGroup()->ButtonGroupFlags() | EAknCBAFlagRespondWhenInvisible);
	Cba()->MakeVisible(aShow);
	if (iPicture)
		{
		iPicture->SetShade(aShow ? Cba()->ButtonGroup()->AsControl() : NULL, NULL);
		}
	if (aShow)
		{
		Cba()->DrawNow();
		if (!iPaused)
			{
			iKeysOff->Start(KPlainShowKeysTime, KPlainShowKeysTime, TCallBack(HideKeys, this));
			}
		}
	}

TInt CShwPlainSlideshowView::HideKeys(TAny* aSelf)
	{
	TRAP_IGNORE(static_cast<CShwPlainSlideshowView*>(aSelf)->ShowKeysL(EFalse));
	return KErrNone;
	}

void CShwPlainSlideshowView::PlainTapL()
	{
	ShowKeysL(!iKeysOn);
	}

void CShwPlainSlideshowView::PlainMovedL()
	{
	RunTimer();
	}

void CShwPlainSlideshowView::PlainListEmptyL()
	{
	ProcessCommandL(EShwSlideshowCmdEnd);
	}

void CShwPlainSlideshowView::HandleForegroundEventL(TBool aForeground)
	{
	CAknView::HandleForegroundEventL(aForeground);
	iInFront = aForeground;
	RunTimer();
	}

void CShwPlainSlideshowView::ProcessCommandL(TInt aCommand)
	{
	switch (aCommand)
		{
	case EShwSlideshowCmdPause:
	case EShwSlideshowCmdContinue:
		iPaused = aCommand == EShwSlideshowCmdPause;
		RunTimer();
		ShowKeysL(iPaused);
		return;
	case EShwSlideshowCmdEnd:
		aCommand = EAknSoftkeyBack;	// the back command handler goes to the previous view
		break;
	default:
		break;
		}
	CGlxViewBase::ProcessCommandL(aCommand);
	}
