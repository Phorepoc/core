// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0
//
// phealert.cpp -- shows the official warnings the network sends to every phone in an area (cell broadcast, 3GPP TS 23.041).
//
//  - It waits for pages from the telephony server and does nothing else until one comes; cbalert.h puts them together.
//  - A warning stands above everything, the lock screen included, until it is confirmed: the system's global message query, and the
//    same state the alarm clock sets while it rings, so that every lock screen steps aside.
//  - It sounds the attention signal of public warnings (853 and 960 Hz together; one long and two short tones, twice) and vibrates.
//    A national warning, an earthquake and an extreme threat sound in the silent profile too, the others only vibrate there.
//  - The settings (repository 0xE70157BD) switch the kinds on and off; the national one and earthquakes cannot be switched off.
// Started by the system state manager (the non-critical list). Without a modem that hands on warnings it ends.
#include <e32base.h>
#include <e32property.h>
#include <e32debug.h>
#include <etelmm.h>
#include <mmtsy_names.h>
#include <centralrepository.h>
#include <aknglobalmsgquery.h>
#include <aknquerydialog.h>
#include <avkon.hrh>
#include <avkon.rsg>
#include <mdaaudiotoneplayer.h>
#include <mda/common/audio.h>
#include <audiopreference.h>
#include <hwrmvibra.h>
#include <coreapplicationuisdomainpskeys.h>
#include <profileenginesdkcrkeys.h>

#include "cbalert.h"
#include "alertlog.h"

const TUid KSettings = { 0xE70157BD };			// key = TCbChannel::TKind: 0 = not shown
const TInt KRetryUs = 20000000;					// the telephony server is not up yet, or went away
const TInt KRetries = 30;
const TInt KSilent = 4;							// KProEngActiveRingingType
const TInt KAwakeSeconds = 60;					// how long an unconfirmed warning keeps the display on

static TInt Seconds() { return (TInt)(User::NTickCount() / 1000); }

// the attention signal and the vibration
class CSignal : public CTimer, public MMdaAudioToneObserver
	{
public:
	CSignal() : CTimer(EPriorityStandard) {}
	void ConstructL()
		{
		CTimer::ConstructL();
		CActiveScheduler::Add(this);
		}
	~CSignal() { Stop(); delete iTone; delete iVibra; }
	void Start(TBool aSound)
		{
		Stop();
		iStep = 0;
		iSound = aSound;
		if (!iVibra)
			TRAP_IGNORE(iVibra = CHWRMVibra::NewL());
		if (aSound && !iTone)
			TRAP_IGNORE(iTone = CMdaAudioToneUtility::NewL(*this));
		On();
		}
	void Stop()
		{
		Cancel();
		if (iTone)
			iTone->CancelPrepare(), iTone->CancelPlay();
		if (iVibra)
			TRAP_IGNORE(iVibra->StopVibraL());
		iOn = EFalse;
		}
private:
	enum { KSteps = 6 };						// two rounds
	static TInt Length() { return 3; }
	void On()
		{
		static const TInt KMs[] = { 2000, 1000, 1000 };
		const TInt ms = KMs[iStep % Length()];
		iOn = ETrue;
		if (iVibra)
			TRAP_IGNORE(iVibra->StartVibraL(ms));
		if (iSound && iTone)
			iTone->PrepareToPlayDualTone(853, 960, TTimeIntervalMicroSeconds(ms * 1000));
		After(ms * 1000);
		}
	void RunL()
		{
		if (iOn)
			{
			iOn = EFalse;
			if (++iStep < KSteps)
				After(500000);
			return;
			}
		On();
		}
	void MatoPrepareComplete(TInt aError)
		{
		if (aError != KErrNone)
			{
			RDebug::Printf("PH: [alert] tone: %d", aError);
			return;
			}
		iTone->SetPriority(KAudioPriorityAlarm, (TMdaPriorityPreference)KAudioPrefAlarmClock);
		iTone->SetVolume(iTone->MaxVolume());
		iTone->Play();
		}
	void MatoPlayComplete(TInt aError)
		{
		if (aError != KErrNone)
			RDebug::Printf("PH: [alert] tone ended: %d", aError);
		}
	CMdaAudioToneUtility* iTone;
	CHWRMVibra* iVibra;
	TInt iStep;
	TBool iOn, iSound;
	};

// one warning after the other on the screen
class CWindow : public CActive
	{
public:
	CWindow() : CActive(EPriorityStandard) {}
	void ConstructL()
		{
		CActiveScheduler::Add(this);
		iSignal = new (ELeave) CSignal;
		iSignal->ConstructL();
		iAwake = CPeriodic::NewL(CActive::EPriorityLow);
		}
	~CWindow()
		{
		Cancel();
		delete iQuery;
		delete iSignal;
		delete iAwake;
		iNext.ResetAndDestroy();
		}
	void ShowL(TCbChannel::TKind aKind, TBool aAlways, const TDesC& aText)
		{
		TAlert* a = new (ELeave) TAlert;
		CleanupStack::PushL(a);
		a->iText = aText.AllocL();
		a->iKind = aKind;
		a->iAlways = aAlways;
		// the more serious one first, but never in place of what is being read
		TInt at = iNext.Count();
		while (at > (IsActive() ? 1 : 0) && Rank(iNext[at - 1]->iKind) > Rank(aKind))
			--at;
		iNext.InsertL(a, at);
		CleanupStack::Pop(a);
		if (!IsActive())
			OpenL();
		}
private:
	struct TAlert
		{
		TAlert() : iText(NULL) {}
		~TAlert() { delete iText; }
		HBufC* iText;
		TCbChannel::TKind iKind;
		TBool iAlways;
		};
	enum TWhat { EQuery, EAgain };
	static TInt Rank(TCbChannel::TKind aKind)
		{
		switch (aKind)
			{
			case TCbChannel::EEarthquake: case TCbChannel::ETsunami: case TCbChannel::EEarthquakeTsunami: return 0;
			case TCbChannel::ENational: case TCbChannel::EOther: return 1;
			case TCbChannel::EExtreme: return 2;
			case TCbChannel::ESevere: return 3;
			case TCbChannel::ETest: return 5;
			default: return 4;
			}
		}
	void OpenL()
		{
		if (!iNext.Count())
			return;
		const TAlert& a = *iNext[0];
		delete iQuery;
		iQuery = NULL;
		iQuery = CAknGlobalMsgQuery::NewL();
		State(ETrue);
		iWhat = EQuery;
		iQuery->ShowMsgQueryL(iStatus, *a.iText, R_AVKON_SOFTKEYS_OK_EMPTY, TAlertLog::Title(a.iKind), KNullDesC, 0, -1, CAknQueryDialog::ENoTone);
		SetActive();
		if (!iSounded)
			{
			iSounded = ETrue;
			iSignal->Start(a.iAlways || a.iKind == TCbChannel::EExtreme || !Silent());
			iLeft = KAwakeSeconds;
			iAwake->Cancel();
			iAwake->Start(0, 1000000, TCallBack(Awake, this));
			}
		}
	void RunL()
		{
		if (iWhat == EAgain)
			{
			iTimer.Close();
			OpenL();
			return;
			}
		// the answer is the number of the key, and the one of Ok is negative
		if (iStatus.Int() < 0 && iStatus.Int() != EAknSoftkeyOk)	// another query stands there, or the notifier server is not up yet
			{
			RDebug::Printf("PH: [alert] window: %d", iStatus.Int());
			State(EFalse);
			User::LeaveIfError(iTimer.CreateLocal());
			iWhat = EAgain;
			iTimer.After(iStatus, 2000000);
			SetActive();
			return;
			}
		RDebug::Printf("PH: [alert] confirmed (%d)", iStatus.Int());
		iSignal->Stop();
		iAwake->Cancel();
		State(EFalse);
		iSounded = EFalse;
		delete iNext[0];
		iNext.Remove(0);
		OpenL();
		}
	TInt RunError(TInt aError)
		{
		RDebug::Printf("PH: [alert] %d", aError);
		return KErrNone;
		}
	void DoCancel()
		{
		if (iWhat == EAgain)
			{
			iTimer.Cancel();
			iTimer.Close();
			}
		else
			iQuery->CancelMsgQuery();
		State(EFalse);
		}
	// as the alarm clock does while it rings
	static void State(TBool aShown)
		{
		RProperty::Set(KPSUidCoreApplicationUIs, KCoreAppUIsDisableKeyguard, aShown ? ECoreAppUIsDisableKeyguard : ECoreAppUIsEnableKeyguard);
		RProperty::Set(KPSUidCoreApplicationUIs, KLightsAlarmLightActive, aShown ? ELightsBlinking : ELightsNotBlinking);
		}
	static TInt Awake(TAny* aSelf)
		{
		CWindow* const self = static_cast<CWindow*>(aSelf);
		User::ResetInactivityTime();
		if (--self->iLeft <= 0)
			self->iAwake->Cancel();
		return 0;
		}
	static TBool Silent()
		{
		TInt type = 0;
		TRAP_IGNORE(
			CRepository* r = CRepository::NewLC(KCRUidProfileEngine);
			r->Get(KProEngActiveRingingType, type);
			CleanupStack::PopAndDestroy(r);
			);
		return type == KSilent;
		}
	RPointerArray<TAlert> iNext;					// the first one is on the screen
	CAknGlobalMsgQuery* iQuery;
	CSignal* iSignal;
	CPeriodic* iAwake;
	RTimer iTimer;
	TWhat iWhat;
	TInt iLeft;
	TBool iSounded;
	};

// the pages from the telephony server
class CReader : public CActive
	{
public:
	CReader() : CActive(EPriorityStandard), iAttributesPckg(iAttributes) {}
	void ConstructL()
		{
		CActiveScheduler::Add(this);
		User::LeaveIfError(iTimer.CreateLocal());
		iWindow = new (ELeave) CWindow;
		iWindow->ConstructL();
		iMessages = new (ELeave) TCbMessages;
		Next(Open());
		}
	~CReader()
		{
		Cancel();
		Close();
		iTimer.Close();
		delete iWindow;
		delete iMessages;
		}
private:
	TInt Open()
		{
		TInt r = iServer.Connect();
		if (r == KErrNone)
			r = iServer.LoadPhoneModule(KMmTsyModuleName);
		RTelServer::TPhoneInfo info;
		if (r == KErrNone)
			r = iServer.GetPhoneInfo(0, info);
		if (r == KErrNone)
			r = iPhone.Open(iServer, info.iName);
		if (r == KErrNone)
			r = iBroadcast.Open(iPhone);
		return r;
		}
	void Close()
		{
		iBroadcast.Close();
		iPhone.Close();
		iServer.Close();
		}
	void Next(TInt aError)
		{
		if (aError == KErrNone)
			{
			iWaiting = EFalse;
			iBroadcast.ReceiveMessage(iStatus, iPage, iAttributesPckg);
			SetActive();
			return;
			}
		RDebug::Printf("PH: [alert] telephony: %d", aError);
		if (aError == KErrNotSupported || iTries++ == KRetries)
			{
			CActiveScheduler::Stop();						// no modem, or one that does not hand on warnings
			return;
			}
		Close();
		iWaiting = ETrue;
		iTimer.After(iStatus, KRetryUs);
		SetActive();
		}
	void RunL()
		{
		if (iWaiting)
			{
			Next(Open());
			return;
			}
		const TInt r = iStatus.Int();
		if (r != KErrNone)
			{
			Next(r);
			return;
			}
		iTries = 0;
		const TPage page(iPage);
		Next(KErrNone);
		TInt id = 0, serial = 0;
		HBufC* const buf = HBufC::NewLC(TCbMessages::KChars);
		TPtr text(buf->Des());
		const TCbMessages::TResult what = iMessages->Add(page, Seconds(), id, serial, text);
		if (what == TCbMessages::EDamaged)
			RDebug::Printf("PH: [alert] a damaged page");
		if (what == TCbMessages::EComplete)
			{
			const TBool shown = Wanted(id, page) && text.Length();
			RDebug::Printf("PH: [alert] channel %d, number %04x, %d characters%s", id, serial, text.Length(), shown ? "" : ": not shown");
			if (shown)
				{
				TRAPD(kept, KeepL(TCbChannel::Kind(id), text));
				if (kept != KErrNone)
					RDebug::Printf("PH: [alert] not kept: %d", kept);
				iWindow->ShowL(TCbChannel::Kind(id), TCbChannel::Always(id), text);
				}
			}
		CleanupStack::PopAndDestroy(buf);
		}
	TInt RunError(TInt aError)
		{
		RDebug::Printf("PH: [alert] %d", aError);
		return KErrNone;
		}
	void DoCancel()
		{
		if (iWaiting)
			iTimer.Cancel();
		else
			iBroadcast.CancelAsyncRequest(EMobileBroadcastMessagingReceiveMessage);
		}
	static void KeepL(TCbChannel::TKind aKind, const TDesC& aText)
		{
		CRepository* r = CRepository::NewLC(KSettings);
		TAlertLog::AddL(*r, aKind, aText);
		CleanupStack::PopAndDestroy(r);
		}
	static TBool Wanted(TInt aId, const TDesC8& aPage)
		{
		const TCbChannel::TKind kind = TCbChannel::Kind(aId);
		if (kind == TCbChannel::ENone)
			return EFalse;
		// the same warning in another language: only for those who use the phone in it
		if (TCbChannel::Further(aId))
			{
			const TInt language = TCbText::Language(aPage);
			if (language && language != Mine())
				return EFalse;
			}
		if (TCbChannel::Always(aId))
			return ETrue;
		TInt on = kind != TCbChannel::ETest;
		TRAP_IGNORE(
			CRepository* r = CRepository::NewLC(KSettings);
			r->Get(kind, on);
			CleanupStack::PopAndDestroy(r);
			);
		return on != 0;
		}
	// the phone's language as TCbText::Language gives it
	static TInt Mine()
		{
		switch (User::Language())
			{
			case ELangGerman: case ELangAustrian: case ELangSwissGerman: return 'd' << 8 | 'e';
			case ELangItalian: case ELangSwissItalian: return 'i' << 8 | 't';
			case ELangFrench: case ELangSwissFrench: case ELangBelgianFrench: case ELangCanadianFrench: return 'f' << 8 | 'r';
			case ELangSpanish: case ELangLatinAmericanSpanish: return 'e' << 8 | 's';
			case ELangDutch: case ELangBelgianFlemish: return 'n' << 8 | 'l';
			case ELangSwedish: case ELangFinlandSwedish: return 's' << 8 | 'v';
			case ELangDanish: return 'd' << 8 | 'a';
			case ELangPortuguese: case ELangBrazilianPortuguese: return 'p' << 8 | 't';
			case ELangFinnish: return 'f' << 8 | 'i';
			case ELangNorwegian: return 'n' << 8 | 'o';
			case ELangGreek: case ELangCyprusGreek: return 'e' << 8 | 'l';
			case ELangTurkish: case ELangCyprusTurkish: return 't' << 8 | 'r';
			case ELangHungarian: return 'h' << 8 | 'u';
			case ELangPolish: return 'p' << 8 | 'l';
			case ELangCzech: return 'c' << 8 | 's';
			case ELangHebrew: return 'h' << 8 | 'e';
			case ELangArabic: return 'a' << 8 | 'r';
			case ELangRussian: return 'r' << 8 | 'u';
			case ELangIcelandic: return 'i' << 8 | 's';
			default: return 'e' << 8 | 'n';
			}
		}
	typedef RMobileBroadcastMessaging::TBroadcastPageData TPage;
	RTelServer iServer;
	RMobilePhone iPhone;
	RMobileBroadcastMessaging iBroadcast;
	TPage iPage;
	RMobileBroadcastMessaging::TMobileBroadcastAttributesV1 iAttributes;
	RMobileBroadcastMessaging::TMobileBroadcastAttributesV1Pckg iAttributesPckg;
	RTimer iTimer;
	CWindow* iWindow;
	TCbMessages* iMessages;
	TInt iTries;
	TBool iWaiting;
	};

static void RunL()
	{
	CActiveScheduler* scheduler = new (ELeave) CActiveScheduler;
	CleanupStack::PushL(scheduler);
	CActiveScheduler::Install(scheduler);
	CReader* reader = new (ELeave) CReader;
	CleanupStack::PushL(reader);
	reader->ConstructL();
	CActiveScheduler::Start();
	CleanupStack::PopAndDestroy(2);
	}

GLDEF_C TInt E32Main()
	{
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(err, RunL());
	delete cleanup;
	return err;
	}
