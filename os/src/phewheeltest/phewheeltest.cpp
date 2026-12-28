// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phewheeltest.cpp -- OURS: the test of the mouse wheel (phorepoc/phewheel.h). A window over the whole screen, turned with the wheel by whoever tests:
// first as a program that takes the steps (three of them, no pointer press may come), then as one that knows no wheel (one step must come as a press,
// moves and a release at the place of the press). Every event goes to the log, PASS or FAIL at the end; 60 s without an end is a FAIL.
#include <e32std.h>
#include <e32base.h>
#include <e32debug.h>
#include <w32std.h>
#include <phorepoc/phewheel.h>

static TInt TestL()
	{
	RWsSession ws;
	User::LeaveIfError(ws.Connect());
	CleanupClosePushL(ws);
	CWsScreenDevice* const screen = new(ELeave) CWsScreenDevice(ws);
	CleanupStack::PushL(screen);
	User::LeaveIfError(screen->Construct());
	RWindowGroup group(ws);
	User::LeaveIfError(group.Construct(1, ETrue));
	CleanupClosePushL(group);
	RBlankWindow window(ws);
	User::LeaveIfError(window.Construct(group, 2));
	CleanupClosePushL(window);
	window.SetColor(TRgb(0x406080));
	window.SetExtent(TPoint(), screen->SizeInPixels());
	window.PointerFilter(EPointerFilterDrag, 0);
	window.Activate();
	User::LeaveIfError(PheWheel::Take(ws));
	ws.Flush();
	RDebug::Printf("PH: [wheel] ready: three steps, please");

	RTimer timer;
	User::LeaveIfError(timer.CreateLocal());
	CleanupClosePushL(timer);
	TRequestStatus late, event;
	timer.After(late, 60000000);
	TInt steps = 0, presses = 0, moves = 0, result = KErrNone;
	TBool done = EFalse;
	TPoint pressed;
	while (!done)
		{
		ws.EventReady(&event);
		User::WaitForRequest(event, late);
		if (late != KRequestPending)
			{
			result = KErrTimedOut;
			ws.EventReadyCancel();
			User::WaitForRequest(event);
			break;
			}
		TWsEvent e;
		ws.GetEvent(e);
		if (const TPheWheelEvent* const w = PheWheel::Event(e))
			{
			RDebug::Printf("PH: [wheel] step %d at %d,%d in window %x (screen %d,%d), modifiers %x", w->iSteps, w->iPosition.iX, w->iPosition.iY, w->iWindow,
				w->iScreen.iX, w->iScreen.iY, w->iModifiers);
			if (steps >= 3)
				result = KErrGeneral;			// they are switched off
			if (++steps == 3)
				{
				User::LeaveIfError(PheWheel::Take(ws, EFalse));
				RDebug::Printf("PH: [wheel] ready: one step as a drag, please");
				}
			}
		else if (e.Type() == EEventPointer)
			{
			const TPointerEvent& p = *e.Pointer();
			if (steps < 3)
				result = KErrGeneral;			// a program that takes the steps gets no press for them
			if (p.iType == TPointerEvent::EButton1Down)
				{
				++presses;
				pressed = p.iPosition;
				RDebug::Printf("PH: [wheel] press at %d,%d", pressed.iX, pressed.iY);
				}
			else if (p.iType == TPointerEvent::EDrag)
				++moves;
			else if (p.iType == TPointerEvent::EButton1Up)
				{
				RDebug::Printf("PH: [wheel] release %d,%d further after %d moves", p.iPosition.iX - pressed.iX, p.iPosition.iY - pressed.iY, moves);
				if (presses != 1 || !moves || p.iPosition.iX != pressed.iX || Abs(p.iPosition.iY - pressed.iY) < 40)
					result = KErrGeneral;
				done = ETrue;
				}
			}
		}
	timer.Cancel();
	CleanupStack::PopAndDestroy(5);				// timer, window, group, screen, ws
	return result;
	}

TInt E32Main()
	{
	CTrapCleanup* const cleanup = CTrapCleanup::New();
	TInt result = KErrNoMemory;
	TRAPD(err, result = TestL());
	if (err)
		result = err;
	RDebug::Printf("PH: [wheel] %s (%d)", result ? "FAIL" : "PASS", result);
	delete cleanup;
	return result;
	}
