// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// phebootanim.cpp -- OURS: the start-up animation (Etesian's, see NOTICE), in place of the release's SplashScreen.
// The loop runs while the system starts. The end is played once, as soon as the home screen is up (KPSIdlePhase1Ok). Startup says a little later
// that the start-up picture is to go (KPSSplashShutdown): only then the last picture fades, and from then on a tap ends it at once. A home screen
// that is not up yet by then (a shell from a package draws its icons at its first start) gets KHomeWait more seconds of the loop. A question for
// a PIN takes the picture away too: then the window goes, and the end is played when the question has been answered.
// Settings, central repository 0xE7015840: 1 = animation (0: only the word, standing, and no end), 2 = the word (empty: the one in the data).
// A UI shell from a package may bring its own animation, and a program that goes with the end of it (phedevmenu/pheshells.h: bootanim, bootend).
#include "bootanim_app.h"
#include "../phedevmenu/pheshells.h"
#include "../../toolchain/shims/wserv_board/ph_renderer.h"

_LIT(KFolder, "z:\\resource\\phebootanim\\");
_LIT(KData, "bootanim.dat");
_LIT(KGroupName, "S60SplashScreenGroup");
_LIT(KWsIni, "z:\\system\\data\\wsini.ini");
_LIT(KNativeLine, "NATIVE:");
_LIT(KScaledLine, "SCALED:");
_LIT(KHwMode, "S60_HWSTATE_SCREENMODE0");
_LIT(KHwAltMode, "S60_HWSTATE_ALT_SCREENMODE0");
const TUid KSettings = { TInt(0xE7015840) };
const TUint32 KOrientation = 13;									// pheorient.h, KPheDevKeyOrientation
const TInt KLongest = 120;											// seconds: the picture never stays longer (as in the release)
const TInt KHomeWait = 20;													// seconds for a home screen that is later than Startup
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
	CPheBootAnim() : CTimer(EPriorityStandard), iSplash(*this, KPSSplashShutdown), iPhase(*this, KPSStartupUiPhase), iIdle(*this, KPSIdlePhase1Ok), iAnimated(1) { CActiveScheduler::Add(this); }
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
	void TurnL();
	void ShellL(RFs& aFs, TFileName& aFolder);
	void UserWordL(const TDesC& aWord);
	void Paint();
	void Finale();
	void Play();
	TBool Special() const;
	TInt Ticks() const { return TInt(TInt64(User::NTickCount() - iStart) * iTick * iAnim->Fps() / 1000000); }	// frames since iStart

	RWsSession iWs; CWsScreenDevice* iScreen; CWindowGc* iGc; RWindowGroup iGroup; RWindow iWindow; CPheEvents* iEvents;
	CPheWatch iSplash, iPhase, iIdle;
	TPheBootFrame* iAnim; HBufC8* iData; CFbsBitmap* iBitmap; CFbsBitmap* iShown; HBufC* iWord; HBufC* iEndProgram; CPheEnd* iEnd;
	TState iState; TUint32 iStart; TInt iTick, iAnimated, iFrames, iMode; TBool iGone, iHeld, iLate, iBlack; TUint32 iBegun, iAsked, iLateSince;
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
	delete iBitmap; delete iShown; delete iGc; delete iScreen; delete iAnim; delete iData; delete iWord;
	iWs.Close();
	}

void CPheBootAnim::ConstructL()
	{
	CTimer::ConstructL();
	HAL::Get(HAL::ENanoTickPeriod, iTick);
	iBegun = User::NTickCount();
	RProperty::Define(KPSUidStartup, KPSSplashShutdown, RProperty::EInt, TSecurityPolicy(ECapabilityReadDeviceData), TSecurityPolicy(ECapabilityWriteDeviceData));
	RProperty::Set(KPSUidStartup, KPSSplashShutdown, ESplashRunning);
	iSplash.Start(); iIdle.Start();

	User::LeaveIfError(iWs.Connect());
	iScreen = new (ELeave) CWsScreenDevice(iWs);
	User::LeaveIfError(iScreen->Construct(0));
	User::LeaveIfError(iScreen->CreateContext(iGc));
	TRAP_IGNORE(TurnL());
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

// The number behind a keyword of wsini.ini. A line that starts "NATIVE:" or "SCALED:" counts only when the display shows its own size, or the enlarged
// small screen (the window server's inifile_board.cpp); of the lines that count, the first one does, as there.
static TInt IniNumber(const TDesC& aIni, const TDesC& aKey, TBool aNative)
	{
	for (TInt at = 0; at < aIni.Length();)
		{
		TPtrC line(aIni.Mid(at));
		const TInt end = line.Locate('\n');
		if (end >= 0)
			line.Set(line.Left(end));
		at += line.Length() + 1;
		if (line.Length() && line[0] == 0xFEFF)
			line.Set(line.Mid(1));
		const TBool native = line.Left(7).CompareF(KNativeLine) == 0;
		if (native || line.Left(7).CompareF(KScaledLine) == 0)
			{
			if (native != aNative)
				continue;
			line.Set(line.Mid(7));
			}
		TLex16 lex(line);
		TInt value = 0;
		if (lex.NextToken().CompareF(aKey) == 0)
			{ lex.SkipSpace(); return lex.Val(value) == KErrNone ? value : 0; }
		}
	return 0;
	}

// The window server starts in its first screen mode, which is portrait; the status pane server turns the screen some seconds later when the device's
// normal state (Avkon's hardware state 0 in wsini.ini) or the user's choice is landscape. The animation begins the way the screen ends up.
void CPheBootAnim::TurnL()
	{
	RFs fs;
	User::LeaveIfError(fs.Connect());
	CleanupClosePushL(fs);
	RFile file;
	User::LeaveIfError(file.Open(fs, KWsIni, EFileRead | EFileShareReadersOnly));
	CleanupClosePushL(file);
	TInt size = 0;
	User::LeaveIfError(file.Size(size));
	HBufC8* text = HBufC8::NewLC(size);
	TPtr8 raw(text->Des());
	User::LeaveIfError(file.Read(raw));
	const TPtrC16 ini((const TUint16*)raw.Ptr(), raw.Length() / 2);						// UTF-16
	TInt native = 0;
	RProperty::Get(TUid::Uid(PH_RENDERER_PS_CATEGORY), PH_RESOLUTION_PS_KEY, native);
	const TInt modes[2] = { IniNumber(ini, KHwMode, native == 1), IniNumber(ini, KHwAltMode, native == 1) };	// 1 .. n: of state 0, and its alternate
	CleanupStack::PopAndDestroy(3);
	TInt choice = 0;																	// pheorient.h: 0 automatic, 1 portrait, 2 landscape
	CRepository* repo = NULL;
	TRAPD(e, repo = CRepository::NewL(KPheDevMenuRepoUid));
	if (!e)
		repo->Get(KOrientation, choice);
	delete repo;
	for (TInt i = 0; i < 2; i++)
		{
		if (modes[i] < 1 || modes[i] > iScreen->NumScreenModes())
			continue;
		TPixelsTwipsAndRotation m;
		iScreen->GetScreenModeSizeAndRotation(modes[i] - 1, m);
		if (choice && (m.iPixelSize.iWidth > m.iPixelSize.iHeight) != (choice == 2))
			continue;
		if (native == 1 || modes[i] - 1 != iScreen->CurrentScreenMode())				// at the display's own size this is the program's mode, not the screen's
			iScreen->SetScreenMode(modes[i] - 1);
		iScreen->SetAppScreenMode(modes[i] - 1);										// what SizeInPixels() follows
		return;
		}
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
	delete iShown; iShown = NULL;
	iShown = new (ELeave) CFbsBitmap;
	User::LeaveIfError(iShown->Create(size, EColor16MU));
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
	iWs.Flush();
	// The next picture goes into the other bitmap: this one may still be read. (Not RWsSession::Finish(): the window server then waits for the
	// compositor, and the system's start stands still when that one waits for the window server, as it does with its first picture.)
	CFbsBitmap* shown = iBitmap; iBitmap = iShown; iShown = shown;
	}

void CPheBootAnim::Event(const TWsEvent& aEvent)
	{
	if (aEvent.Type() == EEventPointer && iState != EHidden && iGone && aEvent.Pointer()->iType == TPointerEvent::EButton1Down)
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
	// The start is not a time without use: the light would go off while the animation runs, or as soon as it ends.
	if (iState != EHidden)
		User::ResetInactivityTime();
	if (iState != EHidden && TInt64(User::NTickCount() - iBegun) * iTick > TInt64(KLongest) * 1000000)
		{ CActiveScheduler::Stop(); return; }
	if (!iAnim || iState == EHidden)
		{
		if (iState == EEnd) { CActiveScheduler::Stop(); return; }
		After(200000); return;
		}
	if (iState == EWaitEnd && TInt64(User::NTickCount() - iAsked) * iTick > KEndWait)
		{ Begin(); return; }
	if (iState == ELoop && iLate && TInt64(User::NTickCount() - iLateSince) * iTick > TInt64(KHomeWait) * 1000000)
		{ iLate = EFalse; Play(); return; }
	const TInt loop = iAnim->LoopFrames(), last = iAnim->Frames() - loop;
	TInt n = Ticks(), fade = 256, frame;
	if (iState == EEnd)
		{
		if (n >= last)
			{
			if (iBlack)
				{
				RDebug::Printf("PH: [bootanim] %d of %d frames", iFrames, last);
				CActiveScheduler::Stop(); return;
				}
			n = last - 1;																// a slow machine leaves pictures out, never the black one: the last picture stays until the home screen draws
			}
		const TInt hold = last - KFadeFrames;
		if (n > hold && !iGone)															// Startup is not ready: the last picture stays
			{
			n = hold;
			iStart = User::NTickCount() - TUint32(TInt64(hold) * 1000000 / iAnim->Fps() / iTick);
			if (iHeld)
				{ After(50000); return; }
			iHeld = ETrue;
			}
		frame = loop + n;
		if (n > last - KFadeFrames)
			fade = (last - 1 - n) * 256 / KFadeFrames;							// the last one is black
		iBlack = n == last - 1;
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

TBool CPheBootAnim::Special() const									// a start that does not lead to the home screen
	{
	TInt state = 0;
	RProperty::Get(KPSUidStartup, KPSGlobalSystemState, state);
	return state == ESwStateCharging || state == ESwStateAlarm || state == ESwStateFatalStartupError || state == ESwStateShuttingDown;
	}

// Startup wants the picture to go
void CPheBootAnim::Finale()
	{
	if (!iAnimated || !iAnim || Special())
		{ CActiveScheduler::Stop(); return; }
	TInt state = 0;
	RProperty::Get(KPSUidStartup, KPSGlobalSystemState, state);
	if (state == ESwStateSecurityCheck && iState != EHidden)						// a PIN is asked for
		{
		iState = EHidden; iHeld = EFalse;
		delete iEnd; iEnd = NULL;
		iWindow.SetVisible(EFalse); iGroup.SetOrdinalPosition(-1, ECoeWinPriorityNormal); iWs.Flush();
		iPhase.Start();
		return;
		}
	if (iState == EHidden)
		{ iWindow.SetVisible(ETrue); iGroup.SetOrdinalPosition(0, ECoeWinPriorityAlwaysAtFront + 1); }
	iGone = ETrue;
	iGroup.EnableReceiptOfFocus(EFalse);											// what comes up below gets the keys
	if (iState != ELoop && iState != EHidden)
		return;
	if (iIdle.Value() != EIdlePhase1Ok)
		{
		RDebug::Printf("PH: [bootanim] the home screen is not up yet: the loop goes on");
		iState = ELoop; iLate = ETrue; iLateSince = User::NTickCount();
		return;
		}
	Play();
	}

// The end, with the program that goes with it
void CPheBootAnim::Play()
	{
	if (iEndProgram)
		{
		delete iEnd;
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
	if (aKey == KPSSplashShutdown ? iState != EHidden && !iGone && iSplash.Value() == ESplashShutdown : aKey == KPSStartupUiPhase && iState == EHidden && iPhase.Value() >= EStartupUiPhaseSystemWelcomeDone)
		Finale();
	else if (aKey == KPSIdlePhase1Ok && iState == ELoop && iIdle.Value() == EIdlePhase1Ok && iAnimated && iAnim && !Special())
		Play();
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
