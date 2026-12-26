/*
* Copyright (c) 2026 Phorepoc contributors.
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of "Eclipse Public License v1.0"
* which accompanies this distribution, and is available
* at the URL "http://www.eclipse.org/legal/epl-v10.html".
*/
// glxplainfullscreenview.cpp -- OURS: the full-screen picture view of Photos and the image viewer without ALFRED.
//
// The original view (CGlxFullScreenViewImp, glxfullscreenviewimp.cpp) is built from ALFRED widgets. ALFRED's server runs only when ALFRED is the UI renderer;
// with the Classic renderer CGlxUiUtility::Env() is NULL and the original view used it all the same: Photos was closed whenever a picture was opened
// (KERN-EXEC 3). This file replaces glxfullscreenview.cpp: the same two factory functions give the original view when there is an ALFRED environment and the
// plain view below when there is not.
//
// The plain view is one control (glxplainpicture.cpp): the picture fitted to the screen on black, a swipe or the left / right key for the previous / next one, a tap for the softkeys and
// the toolbar (they go away by themselves). The pictures come from the media list, as in the grid.

#include <avkon.hrh>
#include <aknappui.h>
#include <akntoolbar.h>
#include <aknutils.h>
#include <aknviewappui.h>
#include <glxfullscreenviewdata.rsg>
#include <eikbtgpc.h>
#include <eikcba.h>
#include <mpxcollectionpath.h>
#include <mpxmediageneraldefs.h>
#include <glxactivemedialistregistry.h>
#include <glxcollectionpluginimageviewer.hrh>
#include <glxcommandhandlers.hrh>
#include <glxdrmutility.h>
#include <glximageviewermanager.h>
#include <glxmedia.h>
#include <glxnavigationalstate.h>
#include <glxsetappstate.h>
#include <glxuiutility.h>
#include <mglxmedialist.h>
#include "glxfullscreenview.h"
#include "glxfullscreenviewimp.h"
#include "glxplainpicture.h"

const TInt KPlainSettleTime = 300000;	// the previous view closes after this one has opened, and a slide show shows the title again
const TInt KPlainUiTimeout = 5000000;	// the softkeys go away after 5 s, as in the original view

/** The view around it. */
NONSHARABLE_CLASS(CGlxPlainFullScreenView) : public CGlxFullScreenView, public MGlxPlainPictureObserver
	{
public:
	static CGlxPlainFullScreenView* NewLC(MGlxMediaListFactory* aFactory, const TFullScreenViewResourceIds& aIds, TInt aViewUid, const TDesC& aTitle);
	~CGlxPlainFullScreenView();
private:
	CGlxPlainFullScreenView(const TFullScreenViewResourceIds& aIds, TInt aViewUid);
	void ConstructL(MGlxMediaListFactory* aFactory, const TDesC& aTitle);
	void ShowUiL(TBool aShow);
	void ShowToolbar(TBool aShow);
	static TInt TimeOut(TAny* aSelf);
	// MGlxPlainPictureObserver
	void PlainTapL();
	void PlainMovedL();
	void PlainListEmptyL();
	// CAknView, CGlxViewBase, CGlxMediaListViewBase
	TUid Id() const;
	void HandleForegroundEventL(TBool aForeground);
	TBool HandleViewCommandL(TInt aCommand);
	void DoMLViewActivateL(const TVwsViewId& aPrevViewId, TUid aCustomMessageId, const TDesC8& aCustomMessage);
	void DoMLViewDeactivate();
private:
	TFullScreenViewResourceIds iIds;
	TInt iViewUid;
	CGlxPlainPicture* iPicture;
	CGlxActiveMediaListRegistry* iRegistry;
	CGlxImageViewerManager* iViewer;	// set while one file is shown for another application
	CPeriodic* iTimer;
	TBool iUiOn;
	};

CGlxPlainFullScreenView* CGlxPlainFullScreenView::NewLC(MGlxMediaListFactory* aFactory, const TFullScreenViewResourceIds& aIds, TInt aViewUid, const TDesC& aTitle)
	{
	CGlxPlainFullScreenView* self = new (ELeave) CGlxPlainFullScreenView(aIds, aViewUid);
	CleanupStack::PushL(self);
	self->ConstructL(aFactory, aTitle);
	return self;
	}

CGlxPlainFullScreenView::CGlxPlainFullScreenView(const TFullScreenViewResourceIds& aIds, TInt aViewUid)
	: iIds(aIds), iViewUid(aViewUid)
	{
	}

void CGlxPlainFullScreenView::ConstructL(MGlxMediaListFactory* aFactory, const TDesC& aTitle)
	{
	BaseConstructL(iIds.iViewId);
	ViewBaseConstructL();
	MLViewBaseConstructL(aFactory, aTitle, EFalse);
	iTimer = CPeriodic::NewL(CActive::EPriorityStandard);
	SetToolbarObserver(this);
	ShowToolbar(EFalse);
	ShowToolbarOnViewActivation(EFalse);
	iRegistry = CGlxActiveMediaListRegistry::InstanceL();
	}

CGlxPlainFullScreenView::~CGlxPlainFullScreenView()
	{
	delete iPicture;
	delete iTimer;
	if (iRegistry)
		{
		iRegistry->Close();
		}
	}

TUid CGlxPlainFullScreenView::Id() const
	{
	return TUid::Uid(iViewUid);
	}

void CGlxPlainFullScreenView::DoMLViewActivateL(const TVwsViewId&, TUid, const TDesC8&)
	{
	CGlxNavigationalState* state = CGlxNavigationalState::InstanceL();
	CleanupClosePushL(*state);
	if (!iMediaList->Count())
		{
		state->ActivatePreviousViewL();
		}
	else if (state->ViewingMode() != NGlxNavigationalState::EView)
		{
		state->SetToViewMode();
		}
	CMPXCollectionPath* path = state->StateLC();
	if (path->Id() == TMPXItemId(KGlxCollectionPluginImageViewerImplementationUid))
		{
		iViewer = CGlxImageViewerManager::InstanceL();
		}
	CleanupStack::PopAndDestroy(path);
	CleanupStack::PopAndDestroy(state);
	GlxSetAppState::SetState(EGlxInFullScreenView);
	iUiUtility->DestroyScreenClearer();
	iRegistry->RegisterActiveMediaList(iMediaList);
	iPicture = CGlxPlainPicture::NewL(*iMediaList, *iUiUtility, *this);
	iPicture->SetMopParent(this);
	AppUi()->AddToStackL(*this, iPicture);
	AppUi()->StatusPane()->MakeVisible(EFalse);
	AppUi()->Cba()->MakeVisible(EFalse);	// the application's own softkey bar lies under the view's transparent one
	ShowUiL(EFalse);
	iTimer->Start(KPlainSettleTime, KPlainSettleTime, TCallBack(TimeOut, this));
	}

void CGlxPlainFullScreenView::DoMLViewDeactivate()
	{
	iTimer->Cancel();
	ShowToolbar(EFalse);
	iUiOn = EFalse;
	if (iPicture)
		{
		AppUi()->RemoveFromViewStack(*this, iPicture);
		delete iPicture;
		iPicture = NULL;
		}
	iRegistry->DeregisterActiveMediaList(iMediaList);
	if (iViewer)
		{
		iViewer->DeleteInstance();
		iViewer = NULL;
		}
	if (!iUiUtility->IsExitingState())	// on the way out the fonts are gone already
		{
		AppUi()->StatusPane()->MakeVisible(ETrue);
		Cba()->MakeVisible(ETrue);
		}
	}

void CGlxPlainFullScreenView::ShowToolbar(TBool aShow)
	{
	CAknToolbar* toolbar = Toolbar();
	if (toolbar)
		{
		TRAP_IGNORE(toolbar->DisableToolbarL(!aShow));
		toolbar->SetToolbarVisibility(aShow);
		}
	}

void CGlxPlainFullScreenView::ShowUiL(TBool aShow)
	{
	iTimer->Cancel();
	iUiOn = aShow;
	if (!iViewer)
		{
		ShowToolbar(aShow);
		}
	CEikButtonGroupContainer* cba = Cba();
	cba->SetCommandSetL(R_GLX_FULLSCREEN_SOFTKEYS);	// the view's resource has an empty set
	// the keys of a keyboard work while the softkeys are hidden, too
	static_cast<CEikCba*>(cba->ButtonGroup())->SetButtonGroupFlags(cba->ButtonGroup()->ButtonGroupFlags() | EAknCBAFlagRespondWhenInvisible);
	cba->MakeVisible(aShow);
	if (iPicture)
		{
		iPicture->SetShade(aShow ? cba->ButtonGroup()->AsControl() : NULL, aShow && !iViewer ? Toolbar() : NULL);
		}
	if (aShow)
		{
		cba->DrawNow();
		iTimer->Start(KPlainUiTimeout, KPlainUiTimeout, TCallBack(TimeOut, this));
		}
	}

TInt CGlxPlainFullScreenView::TimeOut(TAny* aSelf)
	{
	CGlxPlainFullScreenView* self = static_cast<CGlxPlainFullScreenView*>(aSelf);
	if (self->AppUi()->StatusPane()->IsVisible())
		{
		self->AppUi()->StatusPane()->MakeVisible(EFalse);
		}
	if (!self->iUiOn)
		{
		self->iTimer->Cancel();
		}
	else if (!(self->MenuBar() && self->MenuBar()->IsDisplayed()))
		{
		TRAP_IGNORE(self->ShowUiL(EFalse));
		}
	return KErrNone;
	}

void CGlxPlainFullScreenView::PlainTapL()
	{
	const TInt focus = iMediaList->FocusIndex();
	if (focus >= 0 && iMediaList->Item(focus).Category() == EMPXVideo)
		{
		ProcessCommandL(EGlxCmdPlay);
		return;
		}
	ShowUiL(!iUiOn);
	}

void CGlxPlainFullScreenView::PlainMovedL()
	{
	if (iUiOn)
		{
		ShowUiL(EFalse);
		}
	}

void CGlxPlainFullScreenView::PlainListEmptyL()
	{
	if (IsForeground())
		{
		iUiUtility->SetViewNavigationDirection(EGlxNavigationBackwards);
		CGlxNavigationalState* state = CGlxNavigationalState::InstanceL();
		CleanupClosePushL(*state);
		state->ActivatePreviousViewL();
		CleanupStack::PopAndDestroy(state);
		}
	}

void CGlxPlainFullScreenView::HandleForegroundEventL(TBool aForeground)
	{
	CAknView::HandleForegroundEventL(aForeground);
	iUiUtility->SetForegroundStatus(aForeground);
	if (aForeground && iMediaList && !iMediaList->Count())
		{
		PlainListEmptyL();
		}
	}

TBool CGlxPlainFullScreenView::HandleViewCommandL(TInt aCommand)
	{
	switch (aCommand)
		{
	case EGlxCmdResetView:
		ShowUiL(EFalse);
		return ETrue;
	case EAknSoftkeyBack:
		ShowUiL(EFalse);
		return EFalse;		// the view base goes back
	default:
		return EFalse;
		}
	}

// ---- the factory functions of glxfullscreenview.cpp ----

static CGlxFullScreenView* FullScreenViewLC(MGlxMediaListFactory* aFactory, const TFullScreenViewResourceIds& aIds, TInt aViewUid, const TDesC& aTitle)
	{
	CGlxUiUtility* utility = CGlxUiUtility::UtilityL();
	const TBool alfred = utility->Env() != NULL;		// NULL: no ALFRED server (Classic renderer)
	utility->Close();
	if (alfred)
		{
		return CGlxFullScreenViewImp::NewLC(aFactory, aIds, aViewUid, aTitle);
		}
	return CGlxPlainFullScreenView::NewLC(aFactory, aIds, aViewUid, aTitle);
	}

EXPORT_C CGlxFullScreenView* CGlxFullScreenView::NewL(MGlxMediaListFactory* aFactory, const TFullScreenViewResourceIds& aIds, TInt aViewUid, const TDesC& aTitle)
	{
	CGlxFullScreenView* self = FullScreenViewLC(aFactory, aIds, aViewUid, aTitle);
	CleanupStack::Pop(self);
	return self;
	}

EXPORT_C CGlxFullScreenView* CGlxFullScreenView::NewLC(MGlxMediaListFactory* aFactory, const TFullScreenViewResourceIds& aIds, TInt aViewUid, const TDesC& aTitle)
	{
	return FullScreenViewLC(aFactory, aIds, aViewUid, aTitle);
	}

CGlxFullScreenView::~CGlxFullScreenView()
	{
	}
