// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// ph_wheel.cpp -- OURS: the wheel of a mouse (phorepoc/phewheel.h). A session that has asked for the steps gets them as events. For every other
// program a step is a drag at the pointer: button 1 goes down, the pointer moves in small parts, and the button comes up when no further step has
// come for a moment. It is held still before that, so that nothing flies on. A window that has not asked for drag events (they are filtered out unless
// a program wants them) cannot be scrolled that way and would only see a press and a release, a tap on whatever is there: it gets nothing.
#include <e32base.h>
#include <e32debug.h>
#include "EVENT.H"
#include "W32STD.H"
#include "server.h"
#include "windowgroup.h"
#include "rootwin.h"
#include "ScrDev.H"
#include "wstop.h"
#include "screen.h"
#include "pointer.h"
#include <phorepoc/phewheel.h>

static RPointerArray<CWsClient>* TheTakers = NULL;

TInt PhWheelTake(CWsClient* aClient, TBool aSteps)
	{
	if (!TheTakers && (TheTakers = new RPointerArray<CWsClient>(4)) == NULL)
		return KErrNoMemory;
	const TInt i = TheTakers->Find(aClient);
	if (aSteps)
		return i >= 0 ? KErrNone : TheTakers->Append(aClient);
	if (i >= 0)
		TheTakers->Remove(i);
	return KErrNone;
	}

void PhWheelGone(CWsClient* aClient)
	{
	const TInt i = TheTakers ? TheTakers->Find(aClient) : KErrNotFound;
	if (i >= 0)
		TheTakers->Remove(i);
	}

class CPhWheel : public CTimer
	{
public:
	static CPhWheel* New();
	TBool Filter(const TRawEvent& aEvent);
private:
	CPhWheel() : CTimer(EPriorityStandard) {}
	void Wheel(const TPoint& aPos, TInt aSteps);
	void Drag(const TPoint& aPos, TInt aSteps);
	void Down(const TPoint& aPos, TInt aWay);
	void Move(TInt aPixels);
	void Send(TRawEvent::TType aType, const TPoint& aPos);
	void End();
	void RunL();
private:
	enum { KStep = 60, KStart = 24, KPart = 12, KPartUs = 12000, KHoldUs = 160000 };	// (24: more than any list needs to take a press for a drag)
	TBool iDown;							// our button is down
	TBool iButton;							// the user's own is
	TPoint iAt, iMouse;						// where the drag is, where the mouse is, as the driver counts
	TPoint iDir;							// one pixel down on the screen, as the driver counts: the screen may be turned
	TInt iLeft;								// still to go, pixels: < 0 = up
	TInt iHeld;								// 1/1000000 s without a step since the last move
	};

static CPhWheel* TheWheel = NULL;
static TInt TheModifier = 0;

// what a pointer event that is being made carries (event_nga.cpp MousePress)
TInt PhWheelModifier()
	{
	return TheModifier;
	}

CPhWheel* CPhWheel::New()
	{
	CPhWheel* const w = new CPhWheel;
	if (w)
		{
		TRAPD(r, w->ConstructL());
		if (r != KErrNone)
			{
			delete w;
			return NULL;
			}
		CActiveScheduler::Add(w);
		}
	return w;
	}

void CPhWheel::Wheel(const TPoint& aPos, TInt aSteps)
	{
	if (iDown)
		{
		Drag(aPos, aSteps);
		return;
		}
	if (!CWsTop::Screen())
		return;
	TPoint at(aPos), in, parent;
	TWsPointer::TranslateCoordsOnRotation(at);
	const CWsWindow* original = NULL;
	const CWsWindow* const win = CWsTop::Screen()->RootWindow()->PointerWindow(at, &in, &parent, NULL, original, NULL);
	CWsWindowGroup* const group = win ? const_cast<CWsWindow*>(win)->WinGroup() : NULL;
	if (!group || !group->WsOwner())
		return;
	if (!TheTakers || TheTakers->Find(group->WsOwner()) < 0)
		{
		if (!(win->PointerFilter() & EPointerFilterDrag))
			Drag(aPos, aSteps);
		return;
		}
	TWsEvent event;
	event.SetType(EEventPheWheel);
	event.SetHandle(group->ClientHandle());
	event.SetTimeNow();
	__ASSERT_COMPILE(sizeof(TPheWheelEvent) <= TWsEvent::EWsEventDataSize);
	TPheWheelEvent& w = *reinterpret_cast<TPheWheelEvent*>(event.EventData());
	w.iPosition = in;
	w.iScreen = at;
	w.iWindow = win->ClientHandle();
	w.iModifiers = TWindowServerEvent::GetModifierState();
	w.iSteps = aSteps;
	group->EventQueue()->QueueEvent(event, EEventPriorityHigh);
	}

void CPhWheel::Send(TRawEvent::TType aType, const TPoint& aPos)
	{
	TRawEvent e;
	e.Set(aType, aPos.iX, aPos.iY, 0);
	TheModifier = (TInt)EPheModifierWheel;
	if (TWsPointer::PreProcessDriverEvent(e))
		TWindowServerEvent::ProcessRawEvent(e);
	TheModifier = 0;
	}

void CPhWheel::Move(TInt aPixels)
	{
	iAt += TPoint(iDir.iX * aPixels, iDir.iY * aPixels);
	Send(TRawEvent::EPointerMove, iAt);
	}

void CPhWheel::Down(const TPoint& aPos, TInt aWay)
	{
	TPoint zero, x(1, 0), y(0, 1);
	TWsPointer::TranslateCoordsOnRotation(zero);
	TWsPointer::TranslateCoordsOnRotation(x);
	TWsPointer::TranslateCoordsOnRotation(y);
	iDir = x.iY != zero.iY ? TPoint(x.iY > zero.iY ? 1 : -1, 0) : TPoint(0, y.iY >= zero.iY ? 1 : -1);
	iDown = ETrue;
	iAt = aPos;
	Send(TRawEvent::EButton1Down, iAt);
	Move(aWay * KStart);
	}

void CPhWheel::Drag(const TPoint& aPos, TInt aSteps)
	{
	const TInt way = aSteps > 0 ? -1 : 1;						// towards the user: the content goes up, as with a finger
	if (iDown && iLeft && (iLeft > 0) != (way > 0))
		iLeft = 0;											// the other way: at once
	if (!iDown)
		{
		iMouse = aPos;
		iLeft = 0;
		Down(aPos, way);
		}
	iLeft += way * KStep * Min(Abs(aSteps), 8);
	iHeld = 0;
	if (!IsActive())
		After(KPartUs);
	}

void CPhWheel::RunL()
	{
	if (!iDown)
		return;
	if (iLeft)
		{
		const TInt part = iLeft > 0 ? Min(iLeft, Max(TInt(KPart), iLeft / 4)) : Max(iLeft, Min(-TInt(KPart), iLeft / 4));
		iLeft -= part;
		Move(part);
		TPoint at(iAt);
		TWsPointer::TranslateCoordsOnRotation(at);
		if (at.iY <= 0 || at.iY >= CWsTop::Screen()->DrawableArea().Height() - 1)	// at the edge: take hold again where the mouse is
			{
			const TInt left = iLeft;
			End();
			if (left)
				{
				iLeft = left;
				Down(iMouse, left > 0 ? 1 : -1);
				After(KPartUs);
				}
			return;
			}
		}
	else if ((iHeld += KPartUs * 2) >= KHoldUs)
		{
		End();
		return;
		}
	After(iLeft ? KPartUs : KPartUs * 2);
	}

void CPhWheel::End()
	{
	Cancel();
	iDown = EFalse;
	iLeft = 0;
	Send(TRawEvent::EButton1Up, iAt);
	if (iMouse != iAt)
		Send(TRawEvent::EPointerMove, iMouse);
	}

// ETrue: the event is done with
TBool CPhWheel::Filter(const TRawEvent& aEvent)
	{
	switch ((TInt)aEvent.Type())
		{
	case KPheRawWheel:
		{
		const TInt steps = aEvent.Pos3D().iZ;
		if (steps && !iButton)								// (not while the user drags something)
			Wheel(aEvent.Pos(), steps);
		return ETrue;
		}
	case TRawEvent::EPointerMove:
		if (!iDown)
			return EFalse;
		iMouse = aEvent.Pos();								// the drag stays where it began
		return ETrue;
	case TRawEvent::EButton1Down:
	case TRawEvent::EButton2Down:
	case TRawEvent::EButton3Down:
		if (iDown)
			End();
		iButton = ETrue;
		return EFalse;
	case TRawEvent::EButton1Up:
	case TRawEvent::EButton2Up:
	case TRawEvent::EButton3Up:
		iButton = EFalse;
		return EFalse;
	default:
		return EFalse;
		}
	}

TBool PhWheelFilter(const TRawEvent& aEvent)
	{
	if (!TheWheel)
		{
		if ((TInt)aEvent.Type() != KPheRawWheel)				// no wheel, no object
			return EFalse;
		TheWheel = CPhWheel::New();
		RDebug::Printf("PH: WSERV wheel at %d,%d steps %d", aEvent.Pos().iX, aEvent.Pos().iY, aEvent.Pos3D().iZ);
		}
	return TheWheel ? TheWheel->Filter(aEvent) : (TInt)aEvent.Type() == KPheRawWheel;
	}
