// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// phebootanim.cpp -- OURS: the start-up animation (Etesian's, see NOTICE), in place of the release's SplashScreen.
// The loop runs while the system starts. When Startup says that the start-up picture is to go (KPSSplashShutdown), the end is played once,
// over whatever comes up below it; a tap ends it at once. A question for a PIN takes the picture away too: then the window
// goes, and the end is played when the question has been answered.
// Settings, central repository 0xE7015840: 1 = animation (0: only the word, standing, and no end), 2 = the word (empty: the one in the data),
// A UI shell from a package may bring its own animation, and a program that goes with the end of it (phedevmenu/pheshells.h: bootanim, bootend).
#include "bootanim_app.h"
#include "../phedevmenu/pheshells.h"

_LIT(KFolder, "z:\\resource\\phebootanim\\");
_LIT(KData, "bootanim.dat");
_LIT(KGroupName, "S60SplashScreenGroup");
const TUid KSettings = { TInt(0xE7015840) };
const TInt KLongest = 120;											// seconds: the picture never stays longer (as in the release)
const TInt KEndWait = 700000, KStandingFrame = 30, KFadeFrames = 8;

class CPheBootAnim;
class CPheWatch : public CActive									// a property of Startup's
	{
public:
	CPheWatch(CPheBootAnim& aOwner, TUint aKey) : CActive(EPriorityHigh), iOwner(aOwner), iKey(aKey) { CActiveScheduler::Add(this); }
	~CPheWatch() { Cancel(); iProperty.Close(); }
	void Start() { if (iProperty.Attach(KPSUidStartup, iKey) == KErrNone) { iProperty.Subscribe(iStatus); SetActive(); } }
	TInt Value() { TInt v = 0; iProperty.Get(v); return v; }
private:
	void RunL();
	void DoCancel() { iProperty.Cancel(); }
	CPheBootAnim& iOwner; TUint iKey; RProperty iProperty;
	};

class CPheEnd : public CActive									// the program that goes with the end: waits until it is ready
	{
public:
	CPheEnd(CPheBootAnim& aOwner) : CActive(EPriorityHigh), iOwner(aOwner) { CActiveScheduler::Add(this); }
	~CPheEnd() { Cancel(); iProcess.Close(); }
	TInt Start(const TDesC& aProgram)
		{
		TInt e = iProcess.Create(aProgram, KNullDesC);
		if (e)
			return e;
		iProcess.Rendezvous(iStatus); SetActive();
		iProcess.Resume();
		return KErrNone;
		}
private:
	void RunL();
	void DoCancel() { iProcess.RendezvousCancel(iStatus); }
	CPheBootAnim& iOwner; RProcess iProcess;
	};

class CPheEvents : public CActive									// the window server's events
	{
public:
	CPheEvents(CPheBootAnim& aOwner, RWsSession& aWs) : CActive(EPriorityHigh), iOwner(aOwner), iWs(aWs) { CActiveScheduler::Add(this); }
	~CPheEvents() { Cancel(); }
	void Start() { iWs.EventReady(&iStatus); SetActive(); }
private:
	void RunL();
	void DoCancel() { iWs.EventReadyCancel(); }
	CPheBootAnim& iOwner; RWsSession& iWs;
	};

class CPheBootAnim : public CTimer
	{
public:
	CPheBootAnim() : CTimer(EPriorityStandard), iSplash(*this, KPSSplashShutdown), iPhase(*this, KPSStartupUiPhase), iAnimated(1) { CActiveScheduler::Add(this); }
	~CPheBootAnim();
	void ConstructL();
	void Changed(TUint aKey);
	void Event(const TWsEvent& aEvent);
	void Begin();
private:
	enum TState { ELoop, EHidden, EWaitEnd, EEnd };
	void RunL();
	void SizeL();
	void LoadL();
	void ShellL(RFs& aFs, TFileName& aFolder);
	void UserWordL(const TDesC& aWord);
	void Paint();
	void Finale();
	TInt Ticks() const { return TInt(TInt64(User::NTickCount() - iStart) * iTick * iAnim->Fps() / 1000000); }	// frames since iStart

	RWsSession iWs; CWsScreenDevice* iScreen; CWindowGc* iGc; RWindowGroup iGroup; RWindow iWindow; CPheEvents* iEvents;
	CPheWatch iSplash, iPhase;
	TPheBootFrame* iAnim; HBufC8* iData; CFbsBitmap* iBitmap; HBufC* iWord; HBufC* iEndProgram; CPheEnd* iEnd;
	TState iState; TUint32 iStart; TInt iTick, iAnimated, iFrames, iMode; TUint32 iBegun, iAsked;
	};

void CPheWatch::RunL()
	{
	iProperty.Subscribe(iStatus); SetActive();
	iOwner.Changed(iKey);
	}

void CPheEnd::RunL()
	{
	iOwner.Begin();
	}

void CPheEvents::RunL()
	{
	TWsEvent event;
	iWs.GetEvent(event);
	Start();
	iOwner.Event(event);
	}

CPheBootAnim::~CPheBootAnim()
	{
	Cancel();
	delete iEnd; delete iEndProgram; delete iEvents;
	iWindow.Close(); iGroup.Close();
	delete iBitmap; delete iGc; delete iScreen; delete iAnim; delete iData; delete iWord;
	iWs.Close();
	}

void CPheBootAnim::ConstructL()
	{
	CTimer::ConstructL();
	HAL::Get(HAL::ENanoTickPeriod, iTick);
	iBegun = User::NTickCount();
	RProperty::Define(KPSUidStartup, KPSSplashShutdown, RProperty::EInt, TSecurityPolicy(ECapabilityReadDeviceData), TSecurityPolicy(ECapabilityWriteDeviceData));
	RProperty::Set(KPSUidStartup, KPSSplashShutdown, ESplashRunning);
	iSplash.Start();

	User::LeaveIfError(iWs.Connect());
	iScreen = new (ELeave) CWsScreenDevice(iWs);
	User::LeaveIfError(iScreen->Construct(0));
	User::LeaveIfError(iScreen->CreateContext(iGc));
	iMode = iScreen->CurrentScreenMode();
	iGroup = RWindowGroup(iWs);
	User::LeaveIfError(iGroup.Construct((TUint32)(TAny*)this, ETrue));
	iGroup.SetName(KGroupName);
	iGroup.EnableScreenChangeEvents();
	iWindow = RWindow(iWs);
	User::LeaveIfError(iWindow.Construct(iGroup, (TUint32)(TAny*)&iWindow));
	iWindow.SetBackgroundColor(KRgbBlack);
	iWindow.SetExtent(TPoint(0, 0), iScreen->SizeInPixels());
	iWindow.Activate();
	iWindow.BeginRedraw(); iWindow.EndRedraw();
	iGroup.SetOrdinalPosition(0, ECoeWinPriorityAlwaysAtFront + 1);					// in front of the status bar
	iEvents = new (ELeave) CPheEvents(*this, iWs);
	iEvents->Start();
	iWs.Flush();

	TRAPD(e, LoadL());
	if (e)
		RDebug::Printf("PH: [bootanim] no animation: %d", e);						// a black screen until the system is up
	iStart = User::NTickCount();
	After(1000);
	}

void CPheBootAnim::LoadL()
	{
	CRepository* settings = NULL;
	TFileName folder;
	TRAPD(e, settings = CRepository::NewL(KSettings));
	if (!e)
		{
		TBuf<32> word;
		settings->Get(1, iAnimated);
		if (settings->Get(2, word) == KErrNone && word.Length())
			iWord = word.Alloc();
		delete settings;
		}
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	TRAP_IGNORE(ShellL(fs, folder));
	RFile file;
	if (folder.Length() && folder.Length() + KData().Length() < KMaxFileName)
		{ folder.Append(KData); e = file.Open(fs, folder, EFileRead | EFileShareReadersOnly); }
	else
		e = KErrNotFound;
	if (e)
		{ folder = KFolder; folder.Append(KData); User::LeaveIfError(file.Open(fs, folder, EFileRead | EFileShareReadersOnly)); }
	CleanupClosePushL(file);
	TInt size = 0;
	User::LeaveIfError(file.Size(size));
	iData = HBufC8::NewL(size);
	TPtr8 p(iData->Des());
	User::LeaveIfError(file.Read(p));
	CleanupStack::PopAndDestroy(2);
	SizeL();
	}

// The UI shell in use: its own animation, if it has one
void CPheBootAnim::ShellL(RFs& aFs, TFileName& aFolder)
	{
	CRepository* repo = CRepository::NewLC(KPheDevMenuRepoUid);
	TBuf<64> id;
	repo->Get(KPheDevKeyShellId, id);
	CleanupStack::PopAndDestroy(repo);
	if (!id.Length() || id.CompareF(KPheShellIdS3) == 0)
		return;
	RPheShells shells;
	TRAPD(e, PheListShellsL(aFs, shells));
	for (TInt i = 0; !e && i < shells.Count(); i++)
		if (shells[i]->Id().CompareF(id) == 0)
			{
			if (shells[i]->iBootAnim && shells[i]->iBootAnim->Length() < KMaxFileName)
				aFolder = *shells[i]->iBootAnim;
			if (shells[i]->iBootEnd)
				iEndProgram = shells[i]->iBootEnd->Alloc();
			}
	PheShellsClose(shells);
	}

// The size of the screen, at the start and after a turn
void CPheBootAnim::SizeL()
	{
	const TSize size = iScreen->SizeInPixels();
	iWindow.SetExtent(TPoint(0, 0), size);
	delete iAnim; iAnim = NULL;
	delete iBitmap; iBitmap = NULL;
	CFbsBitmap* bitmap = new (ELeave) CFbsBitmap;
	CleanupStack::PushL(bitmap);
	User::LeaveIfError(bitmap->Create(size, EColor16MU));
	TPheBootFrame* anim = new (ELeave) TPheBootFrame;
	if (!anim->Init(iData->Ptr(), iData->Length(), size.iWidth, size.iHeight))
		{ delete anim; User::Leave(KErrCorrupt); }
	CleanupStack::Pop(bitmap);
	iBitmap = bitmap; iAnim = anim;
	if (iWord)
		TRAP_IGNORE(UserWordL(*iWord));
	}

// A word of the user's, in the data's typeface when the system has it
void CPheBootAnim::UserWordL(const TDesC& aWord)
	{
	const TInt high = 110;
	CFbsBitmap* bitmap = new (ELeave) CFbsBitmap;
	CleanupStack::PushL(bitmap);
	User::LeaveIfError(bitmap->Create(TSize(high * (aWord.Length() + 1), high * 3 / 2), EGray256));
	CFbsBitmapDevice* device = CFbsBitmapDevice::NewL(bitmap);
	CleanupStack::PushL(device);
	CFbsBitGc* gc = NULL;
	User::LeaveIfError(device->CreateContext(gc));
	CleanupStack::PushL(gc);
	TFontSpec spec(_L("Fira Sans"), high);
	spec.iFontStyle.SetStrokeWeight(EStrokeWeightBold);
	spec.iFontStyle.SetBitmapType(EAntiAliasedGlyphBitmap);
	CFont* font = NULL;
	User::LeaveIfError(device->GetNearestFontToDesignHeightInPixels(font, spec));
	gc->SetBrushColor(KRgbBlack); gc->SetBrushStyle(CGraphicsContext::ESolidBrush); gc->Clear();
	gc->SetPenColor(KRgbWhite); gc->UseFont(font);
	const TInt base = high * 6 / 5;
	TInt x = 4;
	for (TInt i = 0; i < aWord.Length(); i++)
		{
		gc->DrawText(aWord.Mid(i, 1), TPoint(x, base));
		x += font->CharWidthInPixels(aWord[i]) + 4;
		}
	TOpenFontCharMetrics m; const TUint8* bits; TSize box;							// the height of the capitals
	TInt cap = high * 7 / 10;
	if (font->GetCharacterData('E', m, bits, box) != CFont::ENoCharacterData && m.HorizBearingY() > 0)
		cap = m.HorizBearingY();
	gc->DiscardFont(); device->ReleaseFont(font);
	const TInt w = Min(x + 4, bitmap->SizeInPixels().iWidth), top = Max(base - cap - (high * 3 / 2 - base), 0), h = high * 3 / 2 - top;	// the capitals in the middle
	HBufC8* grey = HBufC8::NewLC(w * h);
	TPtr8 out(grey->Des());
	for (TInt y = 0; y < h; y++)
		{
		TPtr8 line((TUint8*)out.Ptr() + y * w, w);
		bitmap->GetScanLine(line, TPoint(0, top + y), w, EGray256);
		}
	if (!iAnim->SetWord(grey->Ptr(), w, h, cap))
		User::Leave(KErrNoMemory);
	CleanupStack::PopAndDestroy(4);
	}

void CPheBootAnim::Paint()
	{
	iWindow.Invalidate();
	iWindow.BeginRedraw();
	iGc->Activate(iWindow);
	iGc->BitBlt(TPoint(0, 0), iBitmap);
	iGc->Deactivate();
	iWindow.EndRedraw();
	iWs.Finish();																	// the bitmap is free again
	}

void CPheBootAnim::Event(const TWsEvent& aEvent)
	{
	if (aEvent.Type() == EEventPointer && iState == EEnd && aEvent.Pointer()->iType == TPointerEvent::EButton1Down)
		{
		RDebug::Printf("PH: [bootanim] ended by a tap");
		Cancel(); CActiveScheduler::Stop();
		}
	else if (aEvent.Type() == EEventScreenDeviceChanged && iScreen->CurrentScreenMode() != iMode)
		{
		iMode = iScreen->CurrentScreenMode();
		iScreen->SetAppScreenMode(iMode);
		if (iData)
			TRAP_IGNORE(SizeL());
		if (iState != EHidden)
			iGroup.SetOrdinalPosition(0, ECoeWinPriorityAlwaysAtFront + 1);
		}
	}

void CPheBootAnim::RunL()
	{
	if (iState != EHidden && TInt64(User::NTickCount() - iBegun) * iTick > TInt64(KLongest) * 1000000)
		{ CActiveScheduler::Stop(); return; }
	if (!iAnim || iState == EHidden)
		{
		if (iState == EEnd) { CActiveScheduler::Stop(); return; }
		After(200000); return;
		}
	if (iState == EWaitEnd && TInt64(User::NTickCount() - iAsked) * iTick > KEndWait)
		{ Begin(); return; }
	const TInt loop = iAnim->LoopFrames(), last = iAnim->Frames() - loop;
	TInt n = Ticks(), fade = 256, frame;
	if (iState == EEnd)
		{
		if (n >= last)
			{
			RDebug::Printf("PH: [bootanim] %d of %d frames", iFrames, last);
			CActiveScheduler::Stop(); return;
			}
		frame = loop + n;
		if (n > last - KFadeFrames)
			fade = (last - 1 - n) * 256 / KFadeFrames;							// the last one is black
		}
	else
		frame = iAnimated ? n % loop : KStandingFrame;
	iBitmap->LockHeap();
	iAnim->Draw(frame, (uint32_t*)iBitmap->DataAddress(), iBitmap->DataStride(), fade);
	iBitmap->UnlockHeap();
	Paint();
	iFrames++;
	// the next frame's time; the slow loop needs half of them only: the processor has other work now
	const TInt64 next = TInt64(n + (iState == EEnd ? 1 : iAnimated ? 2 : loop)) * 1000000 / iAnim->Fps(), now = TInt64(User::NTickCount() - iStart) * iTick;
	After(TInt(Max(next - now, TInt64(1000))));
	}

void CPheBootAnim::Finale()
	{
	TInt state = 0;
	RProperty::Get(KPSUidStartup, KPSGlobalSystemState, state);
	if (!iAnimated || !iAnim || state == ESwStateCharging || state == ESwStateAlarm || state == ESwStateFatalStartupError || state == ESwStateShuttingDown)
		{ CActiveScheduler::Stop(); return; }
	if (state == ESwStateSecurityCheck && iState == ELoop)							// a PIN is asked for
		{
		iState = EHidden;
		iWindow.SetVisible(EFalse); iGroup.SetOrdinalPosition(-1, ECoeWinPriorityNormal); iWs.Flush();
		iPhase.Start();
		return;
		}
	if (iState == EHidden)
		{ iWindow.SetVisible(ETrue); iGroup.SetOrdinalPosition(0, ECoeWinPriorityAlwaysAtFront + 1); }
	iGroup.EnableReceiptOfFocus(EFalse);											// what comes up below gets the keys
	if (iEndProgram)
		{
		iEnd = new CPheEnd(*this);
		if (iEnd && iEnd->Start(*iEndProgram) == KErrNone)
			{ iState = EWaitEnd; iAsked = User::NTickCount(); Cancel(); After(1000); return; }
		}
	Begin();
	}

void CPheBootAnim::Begin()
	{
	if (iState == EEnd)
		return;
	RDebug::Printf("PH: [bootanim] the end; the loop drew %d frames", iFrames);
	iState = EEnd; iStart = User::NTickCount(); iFrames = 0;
	Cancel(); After(1000);
	}

void CPheBootAnim::Changed(TUint aKey)
	{
	if (aKey == KPSSplashShutdown ? iState == ELoop && iSplash.Value() == ESplashShutdown : iState == EHidden && iPhase.Value() >= EStartupUiPhaseSystemWelcomeDone)
		Finale();
	}

static void MainL()
	{
	CActiveScheduler* scheduler = new (ELeave) CActiveScheduler;
	CleanupStack::PushL(scheduler);
	CActiveScheduler::Install(scheduler);
	CPheBootAnim* anim = new (ELeave) CPheBootAnim;
	CleanupStack::PushL(anim);
	anim->ConstructL();
	CActiveScheduler::Start();
	CleanupStack::PopAndDestroy(2);
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	TRAPD(e, MainL());
	if (e)
		RDebug::Printf("PH: [bootanim] ended with %d", e);
	delete cleanup;
	return e;
	}
