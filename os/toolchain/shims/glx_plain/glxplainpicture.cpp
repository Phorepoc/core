/*
* Copyright (c) 2026 Phorepoc contributors.
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of "Eclipse Public License v1.0"
* which accompanies this distribution, and is available
* at the URL "http://www.eclipse.org/legal/epl-v10.html".
*/
// glxplainpicture.cpp -- OURS: a full-screen picture without ALFRED: fitted to the screen on black, a swipe or the left / right key for the previous / next
// one, a tap goes to the owner. The pictures come from the media list, as in the grid.

#include <aknutils.h>
#include <mpxmediageneraldefs.h>
#include <glxattributecontext.h>
#include <glxmedia.h>
#include <glxthumbnailattributeinfo.h>
#include <glxthumbnailcontext.h>
#include <glxthumbnailinfo.h>
#include <glxuistd.h>
#include <glxuiutility.h>
#include <mglxmedialist.h>
#include "glxplainpicture.h"

const TInt KPlainTapSlack = 16;		// a pointer that moves less than this is a tap
const TInt KPlainNeighbours = 1;	// pictures fetched on either side of the shown one

CGlxPlainPicture* CGlxPlainPicture::NewL(MGlxMediaList& aList, CGlxUiUtility& aUtility, MGlxPlainPictureObserver& aObserver)
	{
	CGlxPlainPicture* self = new (ELeave) CGlxPlainPicture(aList, aUtility, aObserver);
	CleanupStack::PushL(self);
	self->ConstructL();
	CleanupStack::Pop(self);
	return self;
	}

CGlxPlainPicture::CGlxPlainPicture(MGlxMediaList& aList, CGlxUiUtility& aUtility, MGlxPlainPictureObserver& aObserver)
	: iList(aList), iUtility(aUtility), iObserver(aObserver)
	{
	}

void CGlxPlainPicture::ConstructL()
	{
	CreateWindowL();
	Window().SetBackgroundColor(KRgbBlack);
	SetExtentToWholeScreen();
	if (AknLayoutUtils::PenEnabled())
		{
		EnableDragEvents();
		}
	iList.AddMediaListObserverL(this);
	iObserving = ETrue;
	iAttributes = CGlxDefaultAttributeContext::NewL();
	iAttributes->SetRangeOffsets(KPlainNeighbours, KPlainNeighbours);
	iAttributes->AddAttributeL(KMPXMediaGeneralUri);
	iAttributes->AddAttributeL(KMPXMediaGeneralCategory);
	iList.AddContextL(iAttributes, KGlxFetchContextPriorityNormal);
	iAttributesAdded = ETrue;
	AddThumbnailContextL();
	ActivateL();
	// behind the softkeys and the toolbar, which are windows of the same group
	DrawableWindow()->SetOrdinalPosition(-1);
	}

CGlxPlainPicture::~CGlxPlainPicture()
	{
	RemoveThumbnailContext();
	if (iAttributesAdded)
		{
		iList.RemoveContext(iAttributes);
		}
	delete iAttributes;
	if (iObserving)
		{
		iList.RemoveMediaListObserver(this);
		}
	}

/** Pictures of the size of the screen, the shown one first; made again when the screen turns. */
void CGlxPlainPicture::AddThumbnailContextL()
	{
	iThumbnails = CGlxDefaultThumbnailContext::NewL();
	iThumbnails->SetRangeOffsets(KPlainNeighbours, KPlainNeighbours);
	const TSize size = iUtility.DisplaySize();
	iThumbnails->SetDefaultSpec(size.iWidth, size.iHeight);
	iList.AddContextL(iThumbnails, KGlxFetchContextPriorityNormal);
	iThumbnailsAdded = ETrue;
	}

void CGlxPlainPicture::RemoveThumbnailContext()
	{
	if (iThumbnailsAdded)
		{
		iList.RemoveContext(iThumbnails);
		iThumbnailsAdded = EFalse;
		}
	delete iThumbnails;
	iThumbnails = NULL;
	}

/** The index a step away from the shown picture; the list is a ring, as in the original view. */
TInt CGlxPlainPicture::Neighbour(TInt aStep) const
	{
	const TInt count = iList.Count();
	const TInt focus = iList.FocusIndex();
	if (count <= 0 || focus < 0)
		{
		return KErrNotFound;
		}
	return (focus + aStep + count) % count;
	}

void CGlxPlainPicture::StepL(TInt aStep)
	{
	const TInt index = Neighbour(aStep);
	if (index >= 0 && iList.Count() > 1)
		{
		iList.SetFocusL(NGlxListDefs::EAbsolute, index);
		iObserver.PlainMovedL();
		}
	DrawDeferred();
	}

void CGlxPlainPicture::Draw(const TRect& /*aRect*/) const
	{
	CWindowGc& gc = SystemGc();
	gc.SetPenStyle(CGraphicsContext::ENullPen);
	gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
	gc.SetBrushColor(KRgbBlack);
	gc.DrawRect(Rect());
	const TInt focus = Neighbour(0);
	if (focus < 0)
		{
		return;
		}
	DrawItem(gc, focus, iShift);
	if (iShift && iList.Count() > 1)
		{
		DrawItem(gc, Neighbour(iShift < 0 ? 1 : -1), iShift + (iShift < 0 ? Size().iWidth : -Size().iWidth));
		}
	gc.SetPenStyle(CGraphicsContext::ENullPen);
	gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
	gc.SetBrushColor(TRgb(0, 0, 0, 0x90));
	if (!iShadeKeys.IsEmpty())
		{
		gc.DrawRect(iShadeKeys);
		}
	if (!iShadeBar.IsEmpty())
		{
		gc.DrawRect(iShadeBar);
		}
	}

static TRect ScreenRect(const CCoeControl* aControl)
	{
	return aControl ? TRect(aControl->PositionRelativeToScreen(), aControl->Size()) : TRect();
	}

void CGlxPlainPicture::SetShade(const CCoeControl* aSoftkeys, const CCoeControl* aToolbar)
	{
	const TRect keys(ScreenRect(aSoftkeys));
	const TRect bar(ScreenRect(aToolbar));
	if (keys != iShadeKeys || bar != iShadeBar)
		{
		iShadeKeys = keys;
		iShadeBar = bar;
		DrawDeferred();
		}
	}

/** One picture, fitted into the screen (never enlarged beyond it) and centred, with its left edge of the page at aLeft. */
void CGlxPlainPicture::DrawItem(CWindowGc& aGc, TInt aIndex, TInt aLeft) const
	{
	const TGlxMedia& item = iList.Item(aIndex);
	const TSize screen = Size();
	TPoint centre(aLeft + screen.iWidth / 2, screen.iHeight / 2);
	TMPXAttribute attribute;
	if (item.GetClosestThumbnail(attribute, screen, ETrue))
		{
		const CGlxThumbnailAttribute* thumbnail = item.ThumbnailAttribute(attribute);
		if (thumbnail && thumbnail->iBitmap)
			{
			const TSize size = thumbnail->iBitmap->SizeInPixels();
			if (size.iWidth > 0 && size.iHeight > 0)
				{
				TSize fit(screen.iWidth, (TInt)((TInt64)size.iHeight * screen.iWidth / size.iWidth));
				if (fit.iHeight > screen.iHeight)
					{
					fit = TSize((TInt)((TInt64)size.iWidth * screen.iHeight / size.iHeight), screen.iHeight);
					}
				const TRect to(TPoint(centre.iX - fit.iWidth / 2, centre.iY - fit.iHeight / 2), fit);
				aGc.DrawBitmap(to, thumbnail->iBitmap);
				}
			}
		}
	if (item.Category() == EMPXVideo)
		{
		DrawPlayMark(aGc, centre);
		}
	}

/** A film is played by a tap: a white triangle in a dark disc says so. */
void CGlxPlainPicture::DrawPlayMark(CWindowGc& aGc, const TPoint& aCentre) const
	{
	const TInt r = Min(Size().iWidth, Size().iHeight) / 10;
	aGc.SetBrushColor(TRgb(0x30, 0x30, 0x30));
	aGc.DrawEllipse(TRect(aCentre - TPoint(r, r), TSize(2 * r, 2 * r)));
	TPoint mark[3];
	mark[0] = aCentre + TPoint(-r / 3, -r / 2);
	mark[1] = aCentre + TPoint(-r / 3, r / 2);
	mark[2] = aCentre + TPoint(r / 2, 0);
	aGc.SetBrushColor(KRgbWhite);
	aGc.DrawPolygon(mark, 3);
	}

void CGlxPlainPicture::HandlePointerEventL(const TPointerEvent& aEvent)
	{
	const TInt x = aEvent.iPosition.iX;
	switch (aEvent.iType)
		{
	case TPointerEvent::EButton1Down:
		iDown = ETrue;
		iDownX = x;
		iShift = 0;
		break;
	case TPointerEvent::EDrag:
		if (iDown && iList.Count() > 1 && (iShift || Abs(x - iDownX) > KPlainTapSlack))
			{
			iShift = x - iDownX;
			DrawDeferred();
			}
		break;
	case TPointerEvent::EButton1Up:
		{
		if (!iDown)
			{
			break;
			}
		iDown = EFalse;
		const TInt moved = x - iDownX;
		iShift = 0;
		if (Abs(moved) <= KPlainTapSlack)
			{
			iObserver.PlainTapL();
			}
		else if (Abs(moved) > Size().iWidth / 6)
			{
			StepL(moved < 0 ? 1 : -1);
			}
		else
			{
			DrawDeferred();		// not far enough: back to its place
			}
		break;
		}
	default:
		break;
		}
	}

TKeyResponse CGlxPlainPicture::OfferKeyEventL(const TKeyEvent& aKeyEvent, TEventCode aType)
	{
	if (aType != EEventKey)
		{
		return EKeyWasNotConsumed;
		}
	switch (aKeyEvent.iCode)
		{
	case EKeyLeftArrow:
		StepL(-1);
		return EKeyWasConsumed;
	case EKeyRightArrow:
		StepL(1);
		return EKeyWasConsumed;
	case EKeyUpArrow:
	case EKeyDownArrow:
	case EKeyOK:
	case EKeyEnter:
		iObserver.PlainTapL();
		return EKeyWasConsumed;
	default:
		return EKeyWasNotConsumed;
		}
	}

void CGlxPlainPicture::HandleResourceChange(TInt aType)
	{
	CCoeControl::HandleResourceChange(aType);
	if (aType == KEikDynamicLayoutVariantSwitch)
		{
		SetExtentToWholeScreen();
		RemoveThumbnailContext();
		TRAP_IGNORE(AddThumbnailContextL());
		DrawDeferred();
		}
	}

void CGlxPlainPicture::HandleItemRemovedL(TInt, TInt, MGlxMediaList*)
	{
	DrawDeferred();
	if (!iList.Count())
		{
		iObserver.PlainListEmptyL();
		}
	}

void CGlxPlainPicture::HandleAttributesAvailableL(TInt aIndex, const RArray<TMPXAttribute>&, MGlxMediaList*)
	{
	if (aIndex == Neighbour(0) || iShift)
		{
		DrawDeferred();
		}
	}
