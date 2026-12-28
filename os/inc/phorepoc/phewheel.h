// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phewheel.h -- OURS: the wheel of a mouse.
//
// Programs that know nothing of a wheel need nothing: over a window that takes drag events the window server turns each step into a short drag at the
// pointer, which lists, pages and menus scroll with; over any other window nothing happens. A program that wants the steps themselves calls PheWheel::Take() for its session. It gets no drags for them any more, but events
// of the type EEventPheWheel at its window group: in CCoeAppUi::HandleWsEventL(), with *PheWheel::Event(aEvent).
//
// A driver reports the wheel as a raw event: TRawEvent::Set((TRawEvent::TType)KPheRawWheel, x, y, steps), x and y as in EPointerMove.
#ifndef PHOREPOC_PHEWHEEL_H
#define PHOREPOC_PHEWHEEL_H

#include <w32std.h>

const TInt KPheRawWheel = 0x57;				// (a raw event keeps its type in 8 bits)
const TInt EEventPheWheel = 0x5057;			// TWsEvent::Type()

// Pointer events of such a drag carry this modifier. A control that does something else than scrolling with a drag (a text field marks text) can tell
// them from a finger's or a mouse's.
const TUint EPheModifierWheel = 0x80000000;

struct TPheWheelEvent
	{
	TPoint iPosition;						// in the window under the pointer
	TPoint iScreen;							// on the screen
	TUint iWindow;							// that window's client handle
	TUint iModifiers;						// as in a pointer event
	TInt iSteps;							// notches; > 0 = towards the user, the content moves up
	};

enum TPheWheelMessage
	{
	EPheWheelTake = 0x504A					// 0: ETrue = this session wants the steps, EFalse = drags again
	};

class PheWheel : public RWsSession
	{
public:
	static TInt Take(RWsSession& aWs, TBool aSteps = ETrue)
		{
		return static_cast<PheWheel&>(aWs).SendReceive(EPheWheelTake, TIpcArgs(aSteps));
		}
	static const TPheWheelEvent* Event(const TWsEvent& aEvent)
		{
		return aEvent.Type() == EEventPheWheel ? reinterpret_cast<const TPheWheelEvent*>(aEvent.EventData()) : NULL;
		}
	};

#endif
