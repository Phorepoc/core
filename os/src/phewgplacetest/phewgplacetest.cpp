// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phewgplacetest.cpp -- OURS: the test of a place per window group (phorepoc/phewgplace.h), a small desktop: it starts Clock and Calculator, gives each a
// rectangle and a title bar, puts them beside each other and over each other, moves one, and then leaves them to the mouse: a title bar drags its
// program, a press on a program or its bar brings it to the front. Each step and its times go to the log. Started as a UI shell's launcher.
#include <e32std.h>
#include <e32base.h>
#include <e32debug.h>
#include <e32hal.h>
#include <hal.h>
#include <w32std.h>
#include <apgcli.h>
#include <apgtask.h>
#include <apacmdln.h>
#include <phorepoc/phewgplace.h>

const TInt KBar = 24;
const TInt KPrograms = 2;
const TUid KPrograms_[KPrograms] = { { 0x10005903 }, { 0x10005902 } };		// Clock, Calculator
_LIT(KFont, "Series 60 Sans");

class CDesk : public CBase
	{
public:
	void RunL();

private:
	struct TProgram
		{
		TInt iGroup;			// the program's window group
		TRect iRect;			// its place
		RWindowGroup* iBarGroup;
		RWindow* iBar;
		TBuf<32> iName;
		};
	TSize WholeScreenL();
	void StartL(TInt aIndex);
	TInt Find(TInt aIndex);
	void BarL(TInt aIndex);
	void DrawBar(TInt aIndex);
	void PlaceL(TInt aIndex, const TPoint& aPos);
	void Raise(TInt aIndex);
	void SizesL();
	void EnlargeL(TInt aIndex, const TRect& aRect, TInt aScale);
	void Events(TInt aMilliseconds);
	void Event(const TWsEvent& aEvent);
	void Report(const TDesC8& aStep);

	RWsSession iWs;
	CWsScreenDevice* iScreen;
	CWindowGc* iGc;
	CFont* iFont;
	RWindowGroup iGroup;
	RWindow iBack;
	TSize iSize;				// the screen
	TSize iProgram;				// a program's window
	TProgram iPrograms[KPrograms];
	TInt iFront;
	TInt iDragged;
	TPoint iGrip;
	TRequestStatus iEvent;
	};

void CDesk::Report(const TDesC8& aStep)
	{
	TInt ram = 0;
	HAL::Get(HAL::EMemoryRAMFree, ram);
	RDebug::Printf("[place] +%u ms: %S; free RAM %d kB", User::NTickCount(), &aStep, ram / 1024);
	}

// With wsini LEGACY_APPMODE every program starts in the phone's screen mode, also on a larger screen. The desktop takes the mode that is as large as the
// display, for the whole system and for itself; the programs keep theirs.
TSize CDesk::WholeScreenL()
	{
	TSize display;
	User::LeaveIfError(HAL::Get(HAL::EDisplayXPixels, display.iWidth));
	User::LeaveIfError(HAL::Get(HAL::EDisplayYPixels, display.iHeight));
	const TSize size = iScreen->SizeInPixels();
	const TInt modes = iScreen->NumScreenModes();
	for (TInt i = 0; i < modes; ++i)
		{
		TPixelsTwipsAndRotation mode;
		iScreen->GetScreenModeSizeAndRotation(i, mode);
		if (mode.iPixelSize == display && display.iWidth * display.iHeight > size.iWidth * size.iHeight)
			{
			RDebug::Printf("[place] screen mode %d in place of %d", i, iScreen->CurrentScreenMode());
			iScreen->SetScreenMode(i);
			iScreen->SetAppScreenMode(i);
			return display;
			}
		}
	return size;
	}

void CDesk::StartL(TInt aIndex)
	{
	RApaLsSession ls;
	User::LeaveIfError(ls.Connect());
	CleanupClosePushL(ls);
	TApaAppInfo info;
	TInt err = KErrNotReady;
	for (TInt i = 0; i < 60 && err; ++i)		// the list of applications is not there yet at the start
		{
		ls.GetAllApps();
		err = ls.GetAppInfo(info, KPrograms_[aIndex]);
		if (err)
			User::After(500000);
		}
	User::LeaveIfError(err);
	CApaCommandLine* line = CApaCommandLine::NewLC();
	line->SetExecutableNameL(info.iFullName);
	line->SetCommandL(EApaCommandRun);
	User::LeaveIfError(ls.StartApp(*line));
	iPrograms[aIndex].iName = info.iCaption.Left(32);
	CleanupStack::PopAndDestroy(2);
	}

TInt CDesk::Find(TInt aIndex)
	{
	TApaTaskList list(iWs);
	TApaTask task = list.FindApp(KPrograms_[aIndex]);
	return task.Exists() ? task.WgId() : KErrNotFound;
	}

void CDesk::BarL(TInt aIndex)
	{
	TProgram& p = iPrograms[aIndex];
	p.iBarGroup = new (ELeave) RWindowGroup(iWs);
	User::LeaveIfError(p.iBarGroup->Construct(100 + aIndex, EFalse));
	p.iBar = new (ELeave) RWindow(iWs);
	User::LeaveIfError(p.iBar->Construct(*p.iBarGroup, 200 + aIndex));
	p.iBar->SetExtent(TPoint(0, 0), TSize(iProgram.iWidth, KBar));
	p.iBar->SetBackgroundColor(TRgb(40, 60, 60));
	p.iBar->PointerFilter(EPointerFilterDrag, 0);
	p.iBar->SetPointerGrab(ETrue);
	p.iBar->Activate();
	DrawBar(aIndex);
	}

void CDesk::DrawBar(TInt aIndex)
	{
	RWindow& w = *iPrograms[aIndex].iBar;
	const TRect all(TSize(iProgram.iWidth, KBar));
	w.Invalidate(all);
	w.BeginRedraw(all);
	iGc->Activate(w);
	iGc->SetBrushStyle(CGraphicsContext::ESolidBrush);
	iGc->SetBrushColor(aIndex == iFront ? TRgb(20, 110, 110) : TRgb(50, 60, 60));
	iGc->SetPenStyle(CGraphicsContext::ENullPen);
	iGc->DrawRect(all);
	iGc->SetPenStyle(CGraphicsContext::ESolidPen);
	iGc->SetBrushStyle(CGraphicsContext::ENullBrush);
	iGc->SetPenColor(KRgbWhite);
	if (iFont)
		{
		iGc->UseFont(iFont);
		iGc->DrawText(iPrograms[aIndex].iName, TPoint(8, KBar - 7));
		iGc->DiscardFont();
		}
	iGc->Deactivate();
	w.EndRedraw();
	}

// the program at aPos with its bar above it
void CDesk::PlaceL(TInt aIndex, const TPoint& aPos)
	{
	TProgram& p = iPrograms[aIndex];
	p.iRect = TRect(aPos, iProgram);
	const TInt err = PheWgPlace::Place(iWs, p.iGroup, p.iRect);
	const TInt err2 = PheWgPlace::Place(iWs, p.iBarGroup->Identifier(), TRect(aPos - TPoint(0, KBar), TSize(iProgram.iWidth, KBar)));
	if (err || err2)
		{
		RDebug::Printf("[place] group %d: %d, bar %d", p.iGroup, err, err2);
		User::Leave(err ? err : err2);
		}
	}

void CDesk::Raise(TInt aIndex)
	{
	iWs.SetWindowGroupOrdinalPosition(iPrograms[aIndex].iGroup, 0);
	iPrograms[aIndex].iBarGroup->SetOrdinalPosition(0);
	const TInt before = iFront;
	iFront = aIndex;
	DrawBar(aIndex);
	if (before != aIndex)
		DrawBar(before);
	iWs.Flush();
	}

void CDesk::Event(const TWsEvent& aEvent)
	{
	const TInt type = aEvent.Type();
	const TInt bar = aEvent.Handle() - 200;
	if (type == EEventPointer && bar >= 0 && bar < KPrograms)
		{
		const TPointerEvent& e = *aEvent.Pointer();
		if (e.iType == TPointerEvent::EButton1Down)
			{
			iDragged = bar;
			iGrip = e.iPosition;
			Raise(bar);
			RDebug::Printf("[place] bar %d pressed at %d,%d", bar, e.iPosition.iX, e.iPosition.iY);
			}
		else if (iDragged == bar)
			{
			// the position is relative to the bar, which moves along
			TRect now;
			PheWgPlace::Rect(iWs, iPrograms[bar].iGroup, now);
			TRAP_IGNORE(PlaceL(bar, now.iTl + e.iPosition - iGrip));
			if (e.iType == TPointerEvent::EButton1Up)
				{
				iDragged = -1;
				RDebug::Printf("[place] bar %d dropped, program at %d,%d", bar, iPrograms[bar].iRect.iTl.iX, iPrograms[bar].iRect.iTl.iY);
				}
			}
		}
	else if (type == EEventWindowGroupsChanged || type == EEventFocusGroupChanged)
		{
		// a press on a program: the window server has brought it to the front, its bar follows
		const TInt focus = iWs.GetFocusWindowGroup();
		for (TInt i = 0; i < KPrograms; ++i)
			if (i != iFront && iPrograms[i].iBar && iPrograms[i].iGroup == focus)
				{
				RDebug::Printf("[place] program %d came to the front", i);
				Raise(i);
				}
		}
	}

void CDesk::Events(TInt aMilliseconds)
	{
	RTimer timer;
	timer.CreateLocal();
	TRequestStatus due = KRequestPending;
	if (aMilliseconds >= 0)
		timer.After(due, aMilliseconds * 1000);
	while (due == KRequestPending)
		{
		User::WaitForRequest(iEvent, due);
		if (iEvent != KRequestPending)
			{
			TWsEvent e;
			iWs.GetEvent(e);
			Event(e);
			iWs.EventReady(&iEvent);
			iWs.Flush();
			}
		}
	timer.Close();
	}

// Another screen size for each program: the one behind (0, Clock) first, then the one in front (1, Calculator). Seven seconds each, for a picture
void CDesk::SizesL()
	{
	const TSize sizes[] = { TSize(800, 450), TSize(480, 300), TSize(360, 640), TSize(1000, 600), iProgram };
	const TInt n = sizeof(sizes) / sizeof(sizes[0]);
	for (TInt i = 0; i < KPrograms; ++i)
		{
		for (TInt k = 0; k < n; ++k)
			{
			const TPoint at(i ? 100 : 20, i ? 80 : 40);
			const TInt err = PheWgPlace::Screen(iWs, iPrograms[i].iGroup, sizes[k]);
			const TInt err2 = PheWgPlace::Place(iWs, iPrograms[i].iGroup, TRect(at, sizes[k]));
			PheWgPlace::Place(iWs, iPrograms[i].iBarGroup->Identifier(), TRect(at - TPoint(0, KBar), TSize(iProgram.iWidth, KBar)));
			TBuf8<64> step;
			step.Format(_L8("size %d of %d: %dx%d (%d %d)"), k, i, sizes[k].iWidth, sizes[k].iHeight, err, err2);
			Report(step);
			Events(7000);
			}
		if (!i)
			Raise(0);			// ... and the one that took them behind, in front
		Report(_L8("the first in front"));
		Events(4000);
		if (!i)
			Raise(1);
		}
	}

// a program larger than it is, for a picture
void CDesk::EnlargeL(TInt aIndex, const TRect& aRect, TInt aScale)
	{
	const TInt err = PheWgPlace::Enlarge(iWs, iPrograms[aIndex].iGroup, aRect, aScale);
	const TInt err2 = PheWgPlace::Place(iWs, iPrograms[aIndex].iBarGroup->Identifier(), TRect(aRect.iTl - TPoint(0, KBar), TSize(iProgram.iWidth, KBar)));
	TRect now;
	const TInt err3 = PheWgPlace::Rect(iWs, iPrograms[aIndex].iGroup, now);
	Raise(aIndex);
	TBuf8<96> step;
	step.Format(_L8("enlarge %d: %d/65536 at %d,%d %dx%d (%d %d %d %d)"), aIndex, aScale, aRect.iTl.iX, aRect.iTl.iY, aRect.Width(), aRect.Height(), err, err2, err3,
		now == aRect);
	Report(step);
	Events(7000);
	}

void CDesk::RunL()
	{
	User::LeaveIfError(iWs.Connect());
	iScreen = new (ELeave) CWsScreenDevice(iWs);
	User::LeaveIfError(iScreen->Construct());
	User::LeaveIfError(iScreen->CreateContext(iGc));
	const TSize program = iScreen->SizeInPixels();
	iSize = WholeScreenL();
	TFontSpec spec(KFont, 200);
	iScreen->GetNearestFontToDesignHeightInPixels(iFont, TFontSpec(KFont, 16));
	iDragged = -1;
	iGroup = RWindowGroup(iWs);
	User::LeaveIfError(iGroup.Construct(1, EFalse));
	iBack = RWindow(iWs);
	User::LeaveIfError(iBack.Construct(iGroup, 2));
	iBack.SetExtent(TPoint(0, 0), iSize);
	iBack.SetBackgroundColor(TRgb(30, 40, 90));
	iBack.Activate();
	iBack.Invalidate();
	iBack.BeginRedraw();
	iGc->Activate(iBack);
	iGc->Clear();
	iGc->Deactivate();
	iBack.EndRedraw();
	iGroup.EnableGroupListChangeEvents();
	iGroup.EnableFocusChangeEvents();
	iWs.EventReady(&iEvent);
	iWs.Flush();
	RProcess::Rendezvous(KErrNone);

	// a program is as large as the phone's screen; on a screen of that size itself it is cut
	iProgram = program != iSize ? program : TSize(iSize.iWidth / 2 - 8, iSize.iHeight - 2 * KBar);
	RDebug::Printf("[place] screen %dx%d, a program's screen %dx%d", iSize.iWidth, iSize.iHeight, program.iWidth, program.iHeight);
	for (TInt i = 0; i < KPrograms; ++i)
		{
		StartL(i);
		for (TInt n = 0; n < 100 && (iPrograms[i].iGroup = Find(i)) < 0; ++n)
			User::After(200000);
		RDebug::Printf("[place] program %d is window group %d", i, iPrograms[i].iGroup);
		User::LeaveIfError(iPrograms[i].iGroup);
		Events(4000);
		}
	Report(_L8("both on the whole screen, 10 s"));
	Events(10000);

	const TPoint left(4, KBar + 8), right(iSize.iWidth - iProgram.iWidth - 4, KBar + 8);
	for (TInt i = 0; i < KPrograms; ++i)
		{
		BarL(i);
		PlaceL(i, i ? right : left);
		}
	Raise(0);
	Raise(1);
	Report(_L8("beside each other, 10 s"));
	Events(10000);

	PlaceL(1, left + TPoint(iProgram.iWidth / 3, iProgram.iHeight / 4));
	iWs.Finish();
	Report(_L8("over each other, 10 s"));
	Events(10000);

	const TUint32 t = User::NTickCount();
	const TInt steps = 200;
	for (TInt i = 0; i < steps; ++i)
		{
		PlaceL(1, TPoint(left.iX + (iSize.iWidth - iProgram.iWidth - 8) * (i % 100) / 100, left.iY + (i % 50) * 2));
		Events(16);
		}
	const TUint32 ms = User::NTickCount() - t;
	RDebug::Printf("[place] %d moves in %u ms", steps, ms);
	PlaceL(1, left + TPoint(iProgram.iWidth / 3, iProgram.iHeight / 4));
	Raise(1);
	SizesL();
	EnlargeL(0, TRect(TPoint(40, 40), TSize(800, 450)), 5 * KPheWgPlaceOne / 4);
	EnlargeL(1, TRect(TPoint(0, 0), iSize), 2 * KPheWgPlaceOne);
	EnlargeL(1, TRect(TPoint(200, 120), TSize(960, 540)), 3 * KPheWgPlaceOne / 2);
	PlaceL(1, TPoint(300, 200));
	Report(_L8("its own size again"));
	Events(4000);
	EnlargeL(1, TRect(TPoint(200, 120), TSize(960, 540)), 3 * KPheWgPlaceOne / 2);
	Report(_L8("over each other, for the mouse"));
	Events(-1);
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	CDesk* desk = new CDesk;
	TInt err = desk ? KErrNone : KErrNoMemory;
	if (desk)
		{
		TRAP(err, desk->RunL());
		}
	RDebug::Printf("[place] ended: %d", err);
	delete desk;
	delete cleanup;
	return err;
	}
