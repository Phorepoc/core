// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// pheled.cpp -- the status LED's service: from a finished start on the LED belongs to it, and it shows what waits for the user
// (pheledlogic.h: the events and their order).
//
//  - Until the home screen is up it sets no colour: a start that hangs or fails keeps the colours of the start-up code.
//  - Its sources are the system's own state, by notification, nothing is polled: the power state (battery, charger), the log
//    engine's count of new missed calls, the message store's inbox, the mail indicator, a program's light (pheled.h).
//  - Only a flashing LED uses a timer: one wake-up for each on and each off. It is an ordinary timer of the system's tick, so
//    that a stopped tick stays stopped in between.
//  - A device without an LED: the service ends at once.
// Started by the system state manager (the non-critical list).
#include <e32base.h>
#include <e32property.h>
#include <e32debug.h>
#include <e32svr.h>
#include <u32hal.h>
#include <centralrepository.h>
#include <msvapi.h>
#include <msvids.h>
#include <startupdomainpskeys.h>
#include <hwrmpowerstatesdkpskeys.h>
#include <coreapplicationuisdomainpskeys.h>
#include <logsdomaincrkeys.h>

#include "../phorepoc/inc/phhal.h"
#include "pheled.h"

const TInt KLed = 0;							// the first LED; others are left alone
const TInt KReopenUs = 10000000;				// the message server went away: when to look for it again, and how often
const TInt KReopenTimes = 10;

static TInt LedHal(TUint32 aColour)
	{
	return UserSvr::HalFunction(EHalGroupPower, EPhHalPowerLed, (TAny*)KLed, (TAny*)(TUintPtr)aColour);
	}

class MWatcher
	{
public:
	virtual void Changed() = 0;
	};

// a P&S value, defined or not (the subscription waits for the definition)
class CValue : public CActive
	{
public:
	CValue(MWatcher& aOwner, TUid aCategory, TUint aKey, TInt aUnknown)
		: CActive(EPriorityStandard), iOwner(aOwner), iUnknown(aUnknown)
		{
		CActiveScheduler::Add(this);
		if (iProperty.Attach(aCategory, aKey) == KErrNone)
			Subscribe();
		}
	~CValue() { Cancel(); iProperty.Close(); }
	TInt Get()
		{
		TInt v;
		return iProperty.Handle() && iProperty.Get(v) == KErrNone ? v : iUnknown;
		}
	RProperty iProperty;
private:
	void Subscribe() { iProperty.Subscribe(iStatus); SetActive(); }
	void RunL()
		{
		if (iStatus != KErrNone && iStatus != KErrNotFound)
			return;
		Subscribe();
		iOwner.Changed();
		}
	void DoCancel() { iProperty.Cancel(); }
	MWatcher& iOwner;
	const TInt iUnknown;
	};

// one key of a repository, or all of them (aMask 0); a repository that is not in the image never changes
class CSetting : public CActive
	{
public:
	CSetting(MWatcher& aOwner, TUid aRepository, TUint32 aKey, TUint32 aMask)
		: CActive(EPriorityStandard), iOwner(aOwner), iKey(aKey), iMask(aMask)
		{
		CActiveScheduler::Add(this);
		TRAP_IGNORE(iRepository = CRepository::NewL(aRepository));
		if (iRepository)
			Listen();
		}
	~CSetting() { Cancel(); delete iRepository; }
	TInt Get(TUint32 aKey, TInt aDefault)
		{
		TInt v;
		return iRepository && iRepository->Get(aKey, v) == KErrNone ? v : aDefault;
		}
private:
	void Listen()
		{
		if (iRepository->NotifyRequest(iKey, iMask, iStatus) == KErrNone)
			SetActive();
		}
	void RunL()
		{
		if (iStatus.Int() < 0 && iStatus.Int() != KErrNotFound)
			return;
		Listen();
		iOwner.Changed();
		}
	void DoCancel() { iRepository->NotifyCancel(iKey, iMask); }
	MWatcher& iOwner;
	CRepository* iRepository;
	const TUint32 iKey, iMask;
	};

// unread messages in the inbox
class CInbox : public CTimer, public MMsvSessionObserver
	{
public:
	CInbox(MWatcher& aOwner) : CTimer(EPriorityLow), iOwner(aOwner) {}
	void ConstructL()
		{
		CTimer::ConstructL();
		CActiveScheduler::Add(this);
		After(0);
		}
	~CInbox() { Cancel(); delete iSession; }
	TBool Unread() const { return iUnread; }
private:
	enum TNext { EOpen, ECount };
	void Next(TNext aWhat, TInt aUs) { Cancel(); iNext = aWhat; After(aUs); }
	void HandleSessionEventL(TMsvSessionEvent aEvent, TAny* /*aArg1*/, TAny* aArg2, TAny* aArg3)
		{
		switch (aEvent)
			{
		case EMsvEntriesCreated:
		case EMsvEntriesChanged:
		case EMsvEntriesDeleted:
		case EMsvEntriesMoved:
			if ((aArg2 && *(TMsvId*)aArg2 == KMsvGlobalInBoxIndexEntryIdValue)
				|| (aEvent == EMsvEntriesMoved && aArg3 && *(TMsvId*)aArg3 == KMsvGlobalInBoxIndexEntryIdValue))
				CountSoon();
			break;
		case EMsvServerReady:
			iReady = ETrue;
			CountSoon();
			break;
		case EMsvMediaChanged:
		case EMsvMediaAvailable:
		case EMsvCorruptedIndexRebuilt:
			CountSoon();
			break;
		case EMsvServerFailedToStart:
		case EMsvCloseSession:
		case EMsvServerTerminated:
			// the session is closed by RunL: it is on the stack here
			iReady = EFalse;
			OpenLater();
			break;
		default:
			break;
			}
		}
	void OpenLater()
		{
		if (iTries++ < KReopenTimes)
			Next(EOpen, KReopenUs);
		}
	// several changes in a row (messages received together, a folder emptied) are counted once
	void CountSoon()
		{
		if (iReady && !(IsActive() && iNext == ECount))
			Next(ECount, 200000);
		}
	void RunL()
		{
		if (iNext == EOpen)
			{
			delete iSession;
			iSession = NULL;
			iNext = ECount;
			iSession = CMsvSession::OpenAsyncL(*this);		// EMsvServerReady follows
			return;
			}
		if (!iReady)
			return;
		TBool unread = EFalse;
		CMsvEntry* inbox = iSession->GetEntryL(KMsvGlobalInBoxIndexEntryIdValue);
		for (TInt i = inbox->Count(); --i >= 0 && !unread; )
			{
			const TMsvEntry& e = (*inbox)[i];
			unread = e.Unread() && e.Visible() && !e.InPreparation();
			}
		delete inbox;
		if (unread != iUnread)
			{
			iUnread = unread;
			iOwner.Changed();
			}
		}
	TInt RunError(TInt aError)
		{
		RDebug::Printf("PH: [led] messages: %d", aError);		// not known: no light for them until the next change
		if (!iSession)
			OpenLater();
		return KErrNone;
		}
	MWatcher& iOwner;
	CMsvSession* iSession;
	TNext iNext;
	TInt iTries;
	TBool iReady, iUnread;
	};

// the LED: dark, steady or flashing
class CLed : public CTimer
	{
public:
	CLed(TUint32 aChannels) : CTimer(EPriorityStandard), iChannels(aChannels) {}
	void ConstructL()
		{
		CTimer::ConstructL();
		CActiveScheduler::Add(this);
		}
	~CLed() { Cancel(); }
	void Show(TPheLedShow aShow)
		{
		aShow.iColour = PheLedFit(aShow.iColour, iChannels);
		if (iOwned && aShow == iShow)
			return;
		RDebug::Printf("PH: [led] colour %06x, on %d ms, off %d ms", aShow.iColour, aShow.iOnMs, aShow.iOffMs);
		Cancel();
		iOwned = ETrue;
		iShow = aShow;
		iLit = EFalse;
		Turn();
		}
private:
	void Turn()
		{
		const TBool flash = iShow.iColour && iShow.iOffMs;
		iLit = !iLit;
		LedHal(iLit ? iShow.iColour : 0);
		if (flash)
			{
			// longer times than a timer takes are of no use here
			const TInt ms = Min(iLit ? iShow.iOnMs : iShow.iOffMs, 1000000);
			After(ms * 1000);
			}
		}
	void RunL() { Turn(); }
	const TUint32 iChannels;
	TPheLedShow iShow;
	TBool iOwned, iLit;
	};

class CLedService : public CBase, public MWatcher
	{
public:
	CLedService(TUint32 aChannels) : iChannels(aChannels) {}
	~CLedService()
		{
		delete iHome; delete iBattery; delete iCharger; delete iMail; delete iProgram; delete iCalls; delete iSettings;
		delete iInbox; delete iLed;
		}
	void ConstructL()
		{
		iLed = new (ELeave) CLed(iChannels);
		iLed->ConstructL();
		iHome = new (ELeave) CValue(*this, KPSUidStartup, KPSIdlePhase1Ok, 0);
		Changed();
		}
private:
	void Changed()
		{
		if (iHome)
			{
			if (iHome->Get() != EIdlePhase1Ok)
				return;
			if (!iWatching)
				{
				iWatching = ETrue;
				RDebug::Printf("PH: [led] the home screen is up");
				TRAPD(r, WatchL());				// a source that is missing gives no light; the LED goes dark all the same
				if (r != KErrNone)
					RDebug::Printf("PH: [led] sources: %d", r);
				}
			}
		Update();
		}
	void WatchL()
		{
		iSettings = new (ELeave) CSetting(*this, KPheLedRepository, 0, 0);
		iBattery = new (ELeave) CValue(*this, KPSUidHWRMPowerState, KHWRMBatteryStatus, EBatteryStatusUnknown);
		iCharger = new (ELeave) CValue(*this, KPSUidHWRMPowerState, KHWRMChargingStatus, EChargingStatusError);
		iMail = new (ELeave) CValue(*this, KPSUidCoreApplicationUIs, KCoreAppUIsNewEmailStatus, 0);
		iProgram = new (ELeave) CValue(*this, KPheLedCategory, KPheLedKeyRequest, 0);
		iCalls = new (ELeave) CSetting(*this, KCRUidLogs, KLogsNewMissedCalls, 0xFFFFFFFF);
		iInbox = new (ELeave) CInbox(*this);
		iInbox->ConstructL();
		}
	void Update()
		{
		TPheLedSettings s;
		PheLedDefaults(s);
		if (iSettings)
			{
			s.iOn = iSettings->Get(KPheLedKeyOn, s.iOn) != 0;
			for (TInt e = 0; e < EPheLedEvents; ++e)
				s.iColour[e] = iSettings->Get(KPheLedKeyColour + e, s.iColour[e]);
			}
		TUint active = 0;
		if (iBattery && iCharger)
			active |= PheLedBatteryEvents(iBattery->Get(), iCharger->Get());
		if (iCalls && iCalls->Get(KLogsNewMissedCalls, 0) > 0)
			active |= 1u << EPheLedCall;
		if ((iInbox && iInbox->Unread()) || (iMail && iMail->Get() == ECoreAppUIsNewEmail))
			active |= 1u << EPheLedMessage;
		TPheLedShow program = { 0, 0, 0 };
		TPheLedRequest req;
		TPckg<TPheLedRequest> pk(req);
		if (iProgram && iProgram->iProperty.Get(pk) == KErrNone && pk.Length() == sizeof(req) && req.iState != TPheLedRequest::EOff)
			{
			active |= 1u << EPheLedProgram;
			program.iColour = req.iColour;
			program.iOnMs = req.iOnMs;
			program.iOffMs = req.iState == TPheLedRequest::EOn ? -1 : req.iOffMs;
			}
		iLed->Show(PheLedChoose(s, active, program));
		}
	const TUint32 iChannels;
	CLed* iLed;
	CValue* iHome;
	CValue* iBattery;
	CValue* iCharger;
	CValue* iMail;
	CValue* iProgram;
	CSetting* iCalls;
	CSetting* iSettings;
	CInbox* iInbox;
	TBool iWatching;
	};

static void RunL(TUint32 aChannels)
	{
	CActiveScheduler* scheduler = new (ELeave) CActiveScheduler;
	CleanupStack::PushL(scheduler);
	CActiveScheduler::Install(scheduler);
	CLedService* service = new (ELeave) CLedService(aChannels);
	CleanupStack::PushL(service);
	service->ConstructL();
	CActiveScheduler::Start();
	CleanupStack::PopAndDestroy(2);
	}

GLDEF_C TInt E32Main()
	{
	const TInt channels = LedHal(KPhLedQuery);
	if (channels <= 0)
		return KErrNone;
	// only the hardware resource manager may ask for a program's light: it takes the light back when the program ends
	const TInt r = RProperty::Define(KPheLedCategory, KPheLedKeyRequest, RProperty::EByteArray, TSecurityPolicy(TSecurityPolicy::EAlwaysPass),
									 TSecurityPolicy(TSecureId(0x101F7A02)), sizeof(TPheLedRequest));
	if (r != KErrNone && r != KErrAlreadyExists)
		RDebug::Printf("PH: [led] property: %d", r);
	CTrapCleanup* cleanup = CTrapCleanup::New();
	if (!cleanup)
		return KErrNoMemory;
	TRAPD(err, RunL(channels));
	delete cleanup;
	return err;
	}
