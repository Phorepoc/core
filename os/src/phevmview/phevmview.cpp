// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// phevmview.cpp -- OURS: the screen of a virtual machine in a window. The monitor (os/src/phevmm) starts this program and gives it the
// picture, a queue of its changes and a queue back (phevmscreen.h). The picture is shown point for point, and a drag moves it when it is larger
// than the window; or it is fitted into the window. A tap is a click, a long tap the right button; an on-screen keyboard for a device without
// one. Closing the window leaves the machine running.
#include <eikstart.h>
#include <aknapp.h>
#include <akndoc.h>
#include <aknappui.h>
#include <avkon.hrh>
#include <coecntrl.h>
#include <eikenv.h>
#include <eikmenup.h>
#include <apgwgnam.h>
#include <fbs.h>
#include <w32std.h>
#include <phevmview.rsg>
#include "phevmview.hrh"
#include "phekeyboard.h"
#include "../phevmm/phevmscreen.h"

const TUid KUidPheVmView = { 0xE7017211 };
const TInt KLeft = 0x110, KRight = 0x111;
const TInt KSlack = 8;							// a finger that moves less than this has not moved
const TInt KLongTap = 600000;
const TInt KAwake = 120000;						// ms: for so long after a touch or a key the system does not lock itself; people read what a machine prints
const TInt KAwakeEvery = 5000000;

// what the monitor gave: the picture, its changes, the way back
class TLink : public MPheKeys
	{
public:
	TInt Open()
		{
		TInt r = iPicture.Open(KVmSlotPicture, EOwnerProcess);
		if (r == KErrNone) r = iChanges.Open(KVmSlotChanges, EOwnerProcess);
		if (r == KErrNone) r = iInput.Open(KVmSlotInput, EOwnerProcess);
		return r;
		}
	void Close() { iInput.Close(); iChanges.Close(); iPicture.Close(); }
	TVmPicture& Picture() const { return *(TVmPicture*)iPicture.Base(); }
	const TUint32* Pixels() const { return (const TUint32*)(iPicture.Base() + KVmPixels); }
	void Say(TInt aKind, TInt aA, TInt aB) { const TVmInput in = { aKind, aA, aB }; iInput.Send(in); }
	void Key(TInt aCode, TBool aDown) { Say(aDown ? EVmKeyDown : EVmKeyUp, aCode, 0); }
	RMsgQueue<TVmChange> iChanges;
private:
	RChunk iPicture;
	RMsgQueue<TVmInput> iInput;
	};

class CScreenView : public CCoeControl
	{
public:
	explicit CScreenView(TLink& aLink) : iLink(aLink) {}
	~CScreenView() { delete iLong; delete iBitmap; }
	void ConstructL(const CCoeControl& aParent)
		{
		SetContainerWindowL(aParent);
		iLong = CPeriodic::NewL(CActive::EPriorityStandard);
		}
	TBool Fitted() const { return iFit; }
	void Fit(TBool aFit) { iFit = aFit; Layout(); }
	void Layout()									// the picture or the window has another size
		{
		const TVmPicture& p = iLink.Picture();
		iPic = TSize(p.iWidth, p.iHeight);
		const TSize w = Size();
		if (!iPic.iWidth || !iPic.iHeight || w.iWidth < 1 || w.iHeight < 1) iShown = TSize(0, 0);
		else if (!iFit) iShown = TSize(Min(w.iWidth, iPic.iWidth), Min(w.iHeight, iPic.iHeight));
		else if ((TInt64)w.iWidth * iPic.iHeight <= (TInt64)w.iHeight * iPic.iWidth) iShown = TSize(w.iWidth, Max(1, w.iWidth * iPic.iHeight / iPic.iWidth));
		else iShown = TSize(Max(1, w.iHeight * iPic.iWidth / iPic.iHeight), w.iHeight);
		iAt = Position() + TPoint((w.iWidth - iShown.iWidth) / 2, (w.iHeight - iShown.iHeight) / 2);
		if (iWas.iHeight) iFrom.iY += iWas.iHeight - iShown.iHeight;		// (the lower edge stays when the keyboard comes and goes: people type there)
		iWas = iShown;
		Clamp();
		if (iShown.iWidth && (!iBitmap || iBitmap->SizeInPixels() != iShown))
			{
			delete iBitmap;
			iBitmap = new CFbsBitmap;
			if (iBitmap && iBitmap->Create(iShown, EColor16MU) != KErrNone) { delete iBitmap; iBitmap = NULL; }
			}
		Update(TRect(iPic));
		if (DrawableWindow()) DrawDeferred();
		}
	// a part of the guest's picture changed
	void Update(const TRect& aPart)
		{
		const TVmPicture& p = iLink.Picture();
		TRect part(aPart);
		part.Intersection(TRect(iPic));
		if (!iBitmap || part.IsEmpty() || p.iWidth != iPic.iWidth || p.iHeight != iPic.iHeight) return;
		TRect to;
		if (!iFit)
			{
			to = part;
			to.Move(-iFrom);
			}
		else
			to = TRect(part.iTl.iX * iShown.iWidth / iPic.iWidth, part.iTl.iY * iShown.iHeight / iPic.iHeight,
				part.iBr.iX * iShown.iWidth / iPic.iWidth + 1, part.iBr.iY * iShown.iHeight / iPic.iHeight + 1);
		to.Intersection(TRect(iShown));
		if (to.IsEmpty()) return;
		iBitmap->LockHeap();
		TUint8* const base = (TUint8*)iBitmap->DataAddress();
		const TInt stride = iBitmap->DataStride();
		const TUint32* const from = iLink.Pixels();
		for (TInt y = to.iTl.iY; y < to.iBr.iY; ++y)
			{
			TUint32* t = (TUint32*)(base + y * stride) + to.iTl.iX;
			if (!iFit) Mem::Copy(t, from + (y + iFrom.iY) * iPic.iWidth + to.iTl.iX + iFrom.iX, to.Width() * 4);
			else Average(t, from, y, to.iTl.iX, to.iBr.iX);
			}
		iBitmap->UnlockHeap();
		to.Move(iAt);
		Window().Invalidate(to);
		}
	void HandlePointerEventL(const TPointerEvent& aEvent)
		{
		const TPoint at = aEvent.iPosition;
		switch (aEvent.iType)
			{
			case TPointerEvent::EButton1Down:
				iStart = iLast = at;
				iTouch = ETouched;
				iLong->Cancel();
				iLong->Start(KLongTap, KLongTap, TCallBack(&LongTap, this));
				To(at);
				break;
			case TPointerEvent::EDrag:
				if (iTouch == ENone) break;
				if (iTouch == ETouched && Abs(at.iX - iStart.iX) < KSlack && Abs(at.iY - iStart.iY) < KSlack) break;
				if (iTouch == ETouched)
					{
					iLong->Cancel();
					// a picture larger than the window is moved; otherwise the guest gets the drag
					iTouch = !iFit && (iPic.iWidth > iShown.iWidth || iPic.iHeight > iShown.iHeight) ? EMoving : EDragging;
					if (iTouch == EDragging) { To(iStart); iLink.Key(KLeft, ETrue); }
					}
				if (iTouch == EMoving) { iFrom -= at - iLast; Clamp(); Update(TRect(iPic)); }
				else if (iTouch == EDragging) To(at);
				iLast = at;
				break;
			case TPointerEvent::EButton1Up:
				iLong->Cancel();
				if (iTouch == ETouched) { To(at); iLink.Key(KLeft, ETrue); iLink.Key(KLeft, EFalse); }
				else if (iTouch == EDragging) { To(at); iLink.Key(KLeft, EFalse); }
				iTouch = ENone;
				break;
			default: break;
			}
		}
private:
	enum TTouch { ENone, ETouched, EMoving, EDragging };
	static TInt LongTap(TAny* aThis)
		{
		CScreenView& v = *static_cast<CScreenView*>(aThis);
		v.iLong->Cancel();
		if (v.iTouch == ETouched) { v.iLink.Key(KRight, ETrue); v.iLink.Key(KRight, EFalse); v.iTouch = ENone; }
		return 0;
		}
	void Clamp()
		{
		if (iFit) { iFrom = TPoint(); return; }
		iFrom.iX = Max(0, Min(iFrom.iX, iPic.iWidth - iShown.iWidth));
		iFrom.iY = Max(0, Min(iFrom.iY, iPic.iHeight - iShown.iHeight));
		}
	void To(const TPoint& aAt)						// the guest's pointer goes to a place of the window
		{
		if (!iShown.iWidth) return;
		TPoint p = aAt - iAt;
		if (!iFit) p += iFrom; else p = TPoint(p.iX * iPic.iWidth / iShown.iWidth, p.iY * iPic.iHeight / iShown.iHeight);
		p.iX = Max(0, Min(p.iX, iPic.iWidth - 1));
		p.iY = Max(0, Min(p.iY, iPic.iHeight - 1));
		iLink.Say(EVmPointerTo, (p.iX * 32767 + iPic.iWidth / 2) / Max(1, iPic.iWidth - 1) & 0x7FFF, (p.iY * 32767 + iPic.iHeight / 2) / Max(1, iPic.iHeight - 1) & 0x7FFF);
		}
	// one row of the fitted picture: each point is the average of the guest's points it stands for
	void Average(TUint32* aTo, const TUint32* aFrom, TInt aY, TInt aX, TInt aEnd) const
		{
		const TInt y0 = aY * iPic.iHeight / iShown.iHeight, y1 = Max(y0 + 1, Min(iPic.iHeight, (aY + 1) * iPic.iHeight / iShown.iHeight));
		for (TInt x = aX; x < aEnd; ++x)
			{
			const TInt x0 = x * iPic.iWidth / iShown.iWidth, x1 = Max(x0 + 1, Min(iPic.iWidth, (x + 1) * iPic.iWidth / iShown.iWidth));
			TUint rb = 0, g = 0, b = 0;
			for (TInt sy = y0; sy < y1; ++sy)
				for (const TUint32 *s = aFrom + sy * iPic.iWidth + x0, *e = s + (x1 - x0); s < e; ++s)
					{ rb += *s >> 16 & 0xFF; g += *s >> 8 & 0xFF; b += *s & 0xFF; }
			const TUint n = (TUint)((x1 - x0) * (y1 - y0));
			*aTo++ = 0xFF000000 | rb / n << 16 | g / n << 8 | b / n;
			}
		}
	void Draw(const TRect& aRect) const
		{
		CWindowGc& gc = SystemGc();
		const TRect pic(iAt, iShown);
		gc.SetPenStyle(CGraphicsContext::ENullPen);
		gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
		gc.SetBrushColor(KRgbBlack);
		if (!iBitmap || !iShown.iWidth) { gc.DrawRect(Rect()); return; }
		DrawUtilsAround(gc, Rect(), pic);
		TRect r(aRect);
		r.Intersection(pic);
		if (r.IsEmpty()) return;
		TRect part(r);
		part.Move(-iAt);
		gc.BitBlt(r.iTl, iBitmap, part);
		}
	static void DrawUtilsAround(CWindowGc& aGc, const TRect& aAll, const TRect& aHole)
		{
		aGc.DrawRect(TRect(aAll.iTl, TPoint(aAll.iBr.iX, aHole.iTl.iY)));
		aGc.DrawRect(TRect(TPoint(aAll.iTl.iX, aHole.iBr.iY), aAll.iBr));
		aGc.DrawRect(TRect(aAll.iTl.iX, aHole.iTl.iY, aHole.iTl.iX, aHole.iBr.iY));
		aGc.DrawRect(TRect(aHole.iBr.iX, aHole.iTl.iY, aAll.iBr.iX, aHole.iBr.iY));
		}

	TLink& iLink;
	CFbsBitmap* iBitmap;
	CPeriodic* iLong;
	TBool iFit;
	TSize iPic, iShown, iWas;					// the guest's picture; what of the window it takes, and took before
	TPoint iAt, iFrom;							// where in the window; which part of the picture is at its corner
	TPoint iStart, iLast;
	TInt iTouch;
	};

class CView : public CCoeControl					// the picture, and the keyboard under it
	{
public:
	~CView() { delete iKeyboard; delete iScreen; }
	void ConstructL(const TRect& aRect, TLink& aLink)
		{
		CreateWindowL();
		iScreen = new (ELeave) CScreenView(aLink);
		iScreen->ConstructL(*this);
		iKeyboard = new (ELeave) CPheKeyboard;
		iKeyboard->ConstructL(*this, &aLink);
		iKeyboard->MakeVisible(EFalse);
		SetRect(aRect);
		ActivateL();
		}
	CScreenView& Screen() { return *iScreen; }
	void Keyboard()
		{
		iKeyboard->Release();
		iKeyboard->MakeVisible(!iKeyboard->IsVisible());
		SizeChanged();
		DrawDeferred();
		}
	TInt CountComponentControls() const { return iKeyboard ? 2 : 0; }
	CCoeControl* ComponentControl(TInt aIndex) const { return aIndex ? (CCoeControl*)iKeyboard : iScreen; }
	void SizeChanged()
		{
		if (!iKeyboard) return;
		TRect r = Rect();
		if (iKeyboard->IsVisible())
			{
			const TInt h = CPheKeyboard::HeightFor(Size());
			iKeyboard->SetRect(TRect(r.iTl.iX, r.iBr.iY - h, r.iBr.iX, r.iBr.iY));
			r.iBr.iY -= h;
			}
		iScreen->SetRect(r);
		iScreen->Layout();
		}
private:
	CScreenView* iScreen;
	CPheKeyboard* iKeyboard;
	};

class MChanges { public: virtual void ChangesL() = 0; virtual void MonitorGone() = 0; };

class CChanges : public CActive						// the guest drew something
	{
public:
	CChanges(TLink& aLink, MChanges& aTo) : CActive(EPriorityLow), iLink(aLink), iTo(aTo) { CActiveScheduler::Add(this); }
	~CChanges() { Cancel(); }
	void Start() { iLink.iChanges.NotifyDataAvailable(iStatus); SetActive(); }
private:
	void RunL() { iTo.ChangesL(); Start(); }
	void DoCancel() { iLink.iChanges.CancelDataAvailable(); }
	TInt RunError(TInt) { Start(); return KErrNone; }
	TLink& iLink;
	MChanges& iTo;
	};

class CMonitorEnd : public CActive
	{
public:
	explicit CMonitorEnd(MChanges& aTo) : CActive(EPriorityStandard), iTo(aTo) { CActiveScheduler::Add(this); }
	~CMonitorEnd() { Cancel(); iMonitor.Close(); }
	void StartL(TUint aId) { User::LeaveIfError(iMonitor.Open(TProcessId(aId))); iMonitor.Logon(iStatus); SetActive(); }
private:
	void RunL() { iTo.MonitorGone(); }
	void DoCancel() { iMonitor.LogonCancel(iStatus); }
	RProcess iMonitor;
	MChanges& iTo;
	};

class CPheVmViewAppUi : public CAknAppUi, public MChanges
	{
public:
	void ConstructL()
		{
		BaseConstructL(EAknEnableSkin);
		User::LeaveIfError(iLink.Open());
		StatusPane()->MakeVisible(EFalse);
		iView = new (ELeave) CView;
		iView->ConstructL(ClientRect(), iLink);
		AddToStackL(iView, ECoeStackFlagRefusesFocus);
		TitleL();
		iChanges = new (ELeave) CChanges(iLink, *this);
		iEnd = new (ELeave) CMonitorEnd(*this);
		iEnd->StartL(iLink.Picture().iMonitor);
		iChanges->Start();
		iTouched = User::NTickCount();
		iAwake = CPeriodic::NewL(CActive::EPriorityStandard);
		iAwake->Start(KAwakeEvery, KAwakeEvery, TCallBack(StayAwake, this));
		}
	~CPheVmViewAppUi()
		{
		delete iAwake;
		delete iEnd;
		delete iChanges;
		if (iView) RemoveFromStack(iView);
		delete iView;
		iLink.Close();
		}
	void ChangesL()
		{
		TVmChange c;
		TRect all;
		TBool size = EFalse;
		while (iLink.iChanges.Receive(c) == KErrNone)
			{
			if (c.iWidth < 0) iCoeEnv->RootWin().SetOrdinalPosition(0);		// the monitor was asked to show the screen
			else if (!c.iWidth) size = ETrue;
			else
				{
				const TRect r(TPoint(c.iX, c.iY), TSize(c.iWidth, c.iHeight));
				if (all.IsEmpty()) all = r; else all.BoundingRect(r);
				}
			}
		if (__atomic_exchange_n(&iLink.Picture().iAll, 0, __ATOMIC_ACQ_REL)) size = ETrue;
		if (size) iView->Screen().Layout(); else iView->Screen().Update(all);
		}
	void MonitorGone() { Exit(); }
	void HandleResourceChangeL(TInt aType)
		{
		CAknAppUi::HandleResourceChangeL(aType);
		if (iView && aType == KEikDynamicLayoutVariantSwitch) iView->SetRect(ClientRect());
		}
	void DynInitMenuPaneL(TInt aResource, CEikMenuPane* aPane)
		{
		if (aResource != R_PHEVMVIEW_MENU) return;
		aPane->SetItemDimmed(EPheViewFit, iView->Screen().Fitted());
		aPane->SetItemDimmed(EPheViewFull, !iView->Screen().Fitted());
		}
	void HandleCommandL(TInt aCommand)
		{
		switch (aCommand)
			{
			case EPheViewKeys: iView->Keyboard(); break;
			case EPheViewFit: iView->Screen().Fit(ETrue); break;
			case EPheViewFull: iView->Screen().Fit(EFalse); break;
			case EPheViewPower: iLink.Say(EVmPowerKey, 0, 0); break;
			case EPheViewCad:
				{
				const TInt keys[] = { 29, 56, 111 };
				for (TInt i = 0; i < 3; ++i) iLink.Key(keys[i], ETrue);
				for (TInt i = 2; i >= 0; --i) iLink.Key(keys[i], EFalse);
				break;
				}
			case EAknSoftkeyExit: case EEikCmdExit: Exit(); break;
			default: break;
			}
		}
	// a real keyboard: keys go down and up as they do on it
	void HandleWsEventL(const TWsEvent& aEvent, CCoeControl* aTarget)
		{
		const TInt type = aEvent.Type();
		if (type == EEventPointer || type == EEventKeyDown || type == EEventFocusGained) iTouched = User::NTickCount();
		if ((type == EEventKeyDown || type == EEventKeyUp) && !IsDisplayingMenuOrDialog())
			{
			const TInt code = Evdev(aEvent.Key()->iScanCode);
			if (code) { iLink.Key(code, type == EEventKeyDown); }
			}
		CAknAppUi::HandleWsEventL(aEvent, aTarget);
		}
private:
	static TInt StayAwake(TAny* aThis)
		{
		const CPheVmViewAppUi& ui = *static_cast<CPheVmViewAppUi*>(aThis);
		if (ui.IsForeground() && User::NTickCount() - ui.iTouched < (TUint32)KAwake) User::ResetInactivityTime();
		return 0;
		}
	void TitleL()								// the list of open applications shows the machine's name
		{
		const TVmPicture& p = iLink.Picture();
		const TPtrC name(p.iTitle, Max(0, Min(p.iTitleLength, KVmTitle)));
		if (!name.Length()) return;
		CApaWindowGroupName* n = CApaWindowGroupName::NewLC(iCoeEnv->WsSession(), iCoeEnv->RootWin().Identifier());
		n->SetCaptionL(name);
		n->SetWindowGroupName(iCoeEnv->RootWin());
		CleanupStack::PopAndDestroy(n);
		}
	static TInt Evdev(TInt aScan)				// TStdScanCode -> evdev; softkeys and call keys stay with the system
		{
		static const TUint8 KLetters[26] = { 30, 48, 46, 32, 18, 33, 34, 35, 23, 36, 37, 38, 50, 49, 24, 25, 16, 19, 31, 20, 22, 47, 17, 45, 21, 44 };
		if (aScan >= 'A' && aScan <= 'Z') return KLetters[aScan - 'A'];
		if (aScan >= '1' && aScan <= '9') return aScan - '1' + 2;
		if (aScan == '0') return 11;
		if (aScan >= EStdKeyF1 && aScan <= EStdKeyF4) return 59 + aScan - EStdKeyF1;
		switch (aScan)
			{
			case EStdKeyBackspace: return 14; case EStdKeyTab: return 15; case EStdKeyEnter: return 28; case EStdKeyEscape: return 1;
			case EStdKeySpace: return 57; case EStdKeyHome: return 102; case EStdKeyEnd: return 107; case EStdKeyPageUp: return 104;
			case EStdKeyPageDown: return 109; case EStdKeyInsert: return 110; case EStdKeyDelete: return 111; case EStdKeyLeftArrow: return 105;
			case EStdKeyRightArrow: return 106; case EStdKeyUpArrow: return 103; case EStdKeyDownArrow: return 108; case EStdKeyLeftShift: return 42;
			case EStdKeyRightShift: return 54; case EStdKeyLeftAlt: return 56; case EStdKeyRightAlt: return 100; case EStdKeyLeftCtrl: return 29;
			case EStdKeyRightCtrl: return 97; case EStdKeyCapsLock: return 58; case EStdKeyComma: return 51; case EStdKeyFullStop: return 52;
			case EStdKeyForwardSlash: return 53; case EStdKeyBackSlash: return 43; case EStdKeySemiColon: return 39; case EStdKeySingleQuote: return 40;
			case EStdKeyHash: return 43; case EStdKeySquareBracketLeft: return 26; case EStdKeySquareBracketRight: return 27; case EStdKeyMinus: return 12;
			case EStdKeyEquals: return 13; case EStdKeyNkpEnter: return 96;
			default: return 0;
			}
		}

	TLink iLink;
	CView* iView;
	CChanges* iChanges;
	CMonitorEnd* iEnd;
	CPeriodic* iAwake;
	TUint32 iTouched;							// when the user last did something here
	};

class CPheVmViewDocument : public CAknDocument
	{
public:
	CPheVmViewDocument(CEikApplication& aApp) : CAknDocument(aApp) {}
	CEikAppUi* CreateAppUiL() { return new (ELeave) CPheVmViewAppUi; }
	};

class CPheVmViewApplication : public CAknApplication
	{
public:
	TUid AppDllUid() const { return KUidPheVmView; }
	CApaDocument* CreateDocumentL() { return new (ELeave) CPheVmViewDocument(*this); }
	};

LOCAL_C CApaApplication* NewApplication() { return new CPheVmViewApplication; }
GLDEF_C TInt E32Main() { return EikStart::RunApplication(NewApplication); }
