/*
* Copyright (c) 2026 Phorepoc contributors.
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of "Eclipse Public License v1.0"
* which accompanies this distribution, and is available
* at the URL "http://www.eclipse.org/legal/epl-v10.html".
*/
// glxplainpicture.h -- OURS: a full-screen picture without ALFRED, for the picture view and the slide show of Photos

#ifndef GLXPLAINPICTURE_H
#define GLXPLAINPICTURE_H

#include <coecntrl.h>
#include <mglxmedialistobserver.h>

class CGlxDefaultAttributeContext;
class CGlxDefaultThumbnailContext;
class CGlxUiUtility;
class MGlxMediaList;

/** What the picture control asks of its view. */
class MGlxPlainPictureObserver
	{
public:
	virtual void PlainTapL() = 0;
	virtual void PlainMovedL() = 0;
	virtual void PlainListEmptyL() = 0;
	};

/** The picture: one full-screen window. */
NONSHARABLE_CLASS(CGlxPlainPicture) : public CCoeControl, public MGlxMediaListObserver
	{
public:
	static CGlxPlainPicture* NewL(MGlxMediaList& aList, CGlxUiUtility& aUtility, MGlxPlainPictureObserver& aObserver);
	~CGlxPlainPicture();
	void StepL(TInt aStep);
	/** The parts of the screen under softkeys and toolbar, shaded so that their white is readable; empty = none. */
	void SetShade(const CCoeControl* aSoftkeys, const CCoeControl* aToolbar);
private:
	CGlxPlainPicture(MGlxMediaList& aList, CGlxUiUtility& aUtility, MGlxPlainPictureObserver& aObserver);
	void ConstructL();
	void AddThumbnailContextL();
	void RemoveThumbnailContext();
	void DrawItem(CWindowGc& aGc, TInt aIndex, TInt aLeft) const;
	void DrawPlayMark(CWindowGc& aGc, const TPoint& aCentre) const;
	TInt Neighbour(TInt aStep) const;
	// CCoeControl
	void Draw(const TRect& aRect) const;
	void HandlePointerEventL(const TPointerEvent& aEvent);
	TKeyResponse OfferKeyEventL(const TKeyEvent& aKeyEvent, TEventCode aType);
	void HandleResourceChange(TInt aType);
	// MGlxMediaListObserver
	void HandleItemAddedL(TInt, TInt, MGlxMediaList*) { DrawDeferred(); }
	void HandleMediaL(TInt, MGlxMediaList*) {}
	void HandleItemRemovedL(TInt, TInt, MGlxMediaList*);
	void HandleItemModifiedL(const RArray<TInt>&, MGlxMediaList*) { DrawDeferred(); }
	void HandleAttributesAvailableL(TInt aIndex, const RArray<TMPXAttribute>&, MGlxMediaList*);
	void HandleFocusChangedL(NGlxListDefs::TFocusChangeType, TInt, TInt, MGlxMediaList*) { DrawDeferred(); }
	void HandleItemSelectedL(TInt, TBool, MGlxMediaList*) {}
	void HandleMessageL(const CMPXMessage&, MGlxMediaList*) {}
private:
	MGlxMediaList& iList;
	CGlxUiUtility& iUtility;
	MGlxPlainPictureObserver& iObserver;
	CGlxDefaultThumbnailContext* iThumbnails;
	CGlxDefaultAttributeContext* iAttributes;
	TBool iObserving;
	TBool iThumbnailsAdded;
	TBool iAttributesAdded;
	TBool iDown;
	TInt iDownX;
	TRect iShadeKeys;
	TRect iShadeBar;
	TInt iShift;	// how far the finger has moved the picture
	};

#endif
