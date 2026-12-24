/*
* Copyright (c) 2026 Phorepoc contributors.
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of "Eclipse Public License v1.0"
* which accompanies this distribution, and is available
* at the URL "http://www.eclipse.org/legal/epl-v10.html".
*/
// shwplainslideshowview.h -- OURS: the slide show of Photos without ALFRED (Classic renderer)

#ifndef SHWPLAINSLIDESHOWVIEW_H
#define SHWPLAINSLIDESHOWVIEW_H

#include <glxviewbase.h>
#include <mglxmedialistobserver.h>
#include "glxplainpicture.h"
#include "shwconstants.h"

class CMPXCollectionPath;
class CShwPlainMusic;
class CShwSlideshowBackLightTimer;

/**
The pictures of a list one after the other, each for the time of the slide show settings, in the order of the settings. A tap shows the softkeys (Pause / Continue
and End), a swipe or the left / right key goes to another picture. The music of the settings plays while the pictures run. No effects: those are ALFRED's.
*/
NONSHARABLE_CLASS(CShwPlainSlideshowView) : public CGlxViewBase, public MGlxPlainPictureObserver, public MGlxMediaListObserver
	{
public:
	static CShwPlainSlideshowView* NewLC();
	~CShwPlainSlideshowView();
private:
	CShwPlainSlideshowView();
	void ConstructL();
	void ReadMessageL(const TDesC8& aMessage);
	void MakePlayListL();
	void BeginL();
	void Advance();
	void RunTimer();
	TBool ShownFails() const;
	void ShowKeysL(TBool aShow);
	void CloseLists();
	static TInt Start(TAny* aSelf);
	static TInt NextPicture(TAny* aSelf);
	static TInt HideKeys(TAny* aSelf);
	// MGlxPlainPictureObserver
	void PlainTapL();
	void PlainMovedL();
	void PlainListEmptyL();
	// CAknView, CGlxViewBase
	TUid Id() const;
	void HandleForegroundEventL(TBool aForeground);
	void ProcessCommandL(TInt aCommand);
	void DoViewActivateL(const TVwsViewId& aPrevViewId, TUid aCustomMessageId, const TDesC8& aCustomMessage);
	void DoViewDeactivate();
	// MGlxMediaListObserver
	void HandleItemAddedL(TInt, TInt, MGlxMediaList*) {}
	void HandleMediaL(TInt, MGlxMediaList*) {}
	void HandleItemRemovedL(TInt, TInt, MGlxMediaList*) {}
	void HandleItemModifiedL(const RArray<TInt>&, MGlxMediaList*) {}
	void HandleAttributesAvailableL(TInt, const RArray<TMPXAttribute>&, MGlxMediaList*) {}
	void HandleFocusChangedL(NGlxListDefs::TFocusChangeType, TInt, TInt, MGlxMediaList*) {}
	void HandleItemSelectedL(TInt, TBool, MGlxMediaList*) {}
	void HandleMessageL(const CMPXMessage&, MGlxMediaList*) {}
	void HandlePopulatedL(MGlxMediaList* aList);
private:
	TInt iResource;
	CMPXCollectionPath* iPath;
	MGlxMediaList* iAll;		// the list the slide show was started from
	MGlxMediaList* iPlay;		// its pictures in playing order
	TBool iAllObserved;
	TBool iPlayObserved;
	CAsyncCallBack* iStart;
	CPeriodic* iNext;
	CPeriodic* iKeysOff;
	CShwSlideshowBackLightTimer* iBackLight;
	CGlxPlainPicture* iPicture;
	CShwPlainMusic* iMusic;		// NULL when the settings have none
	NShwSlideshow::TPlayDirection iDirection;
	TInt iDelay;			// microseconds a picture stays
	TInt iPassed;			// files passed over in a row
	TBool iKeysOn;
	TBool iPaused;
	TBool iInFront;
	};

#endif
