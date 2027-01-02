// Copyright (c) 2002-2010 Nokia Corporation and/or its subsidiary(-ies).
// All rights reserved.
// This component and the accompanying materials are made available
// under the terms of "Eclipse Public License v1.0"
// which accompanies this distribution, and is available
// at the URL "http://www.eclipse.org/legal/epl-v10.html".
//
// Initial Contributors:
// Nokia Corporation - initial contribution.
//
// Contributors:
//
// Phorepoc board copy (OURS delta on the EPL original): the licensee TSY stub's mock handler, extended in
// telephony stage T1 with a FAKE MODEM (CFakeModem below): registration, signal,
// operator, IMEI/IMSI, mobile-originated and incoming calls, SMS loopback. Earlier deltas: the X4.72 lock info,
// the 2026-10-12 hardening (one-shot requests fail instead of hanging).

//  INCLUDE FILES

#include "OstTraceDefinitions.h"
#ifdef OST_TRACE_COMPILER_IN_USE
#include "cmmmockmesshandlerTraces.h"
#endif

#include "cmmmockmesshandler.h"
#include "cmmmessagerouter.h"
#include "cmmcustomstubext.h"
#include <pcktcs.h>
#include <mmretrieve.h>
#include <exterror.h>
#include <ctsy/serviceapi/gsmerror.h>
#include <ctsy/serviceapi/cmmcustomsecuritytsyconstants.h>
#include <ctsy/rmmcustomapi.h>
#include <ctsy/serviceapi/cmmsmsutility.h>
#include <ctsy/serviceapi/CMmUtility.h>
#include <ctsy/serviceapi/cmmgsmphonestorageutility.h>   // CStorageInfoData, CPhoneBookStoreEntry
#include <e32property.h>
#include <e32debug.h>
#include <e32math.h>
#include "../../../src/phorepoc/inc/ph_radio_access.h"
#include "pheltsy_ussd.h"
#include "pheltsy_calls.h"
#include "pheltsy_tones.h"
#include "pheltsy_nets.h"
#include "pheltsy_lock.h"
#include <hash.h>
#include <f32file.h>
#ifdef PHE_LTSY
#include "pheltsy_at.h"   // modem rung M2: the AT engine (PHELTSY=1 builds only)
#endif

// callback timer interval
const TInt KTimeInterval = 1000000;
const TUint KTmpPckgSize = 15;

// ============================================================================================================
// Phorepoc T1: the FAKE MODEM. CTSY is driven exactly as a licensee TSY drives it: requests arrive in ExtFuncL,
// answers go back through MessageManager()->Complete(ipc, package, result), and the modem's own events (boot
// ready, registration, signal, an incoming call/SMS) are completions nobody asked for. Everything is scripted
// from the constants below; answers are posted to a small event queue that a 100 ms ticker drains (CTSY
// registers the client's request handle AFTER ExtFuncL returns, so a completion made inside ExtFuncL would
// find nobody waiting). CFakeModem derives from CPeriodic only so that the mock handler's iTimer member (the
// header is unchanged) can own it.
//
// The scripted world: operator "Phorepoc Mobile" (MCC 001 / MNC 01, WCDMA), 80 % signal, a SIM with IMSI
// 001010123456789, an IMEI, any dialled number connects after ~2 s, an SMS that is submitted is delivered
// back. Extra stimuli through P&S (category 0xE7015730 = phetelprobe's SID, which defines them): key 1 = ring
// this number (descriptor), key 2 = receive this text as an SMS.
// ============================================================================================================
_LIT(KFmOperatorLong, "Phorepoc Mobile");
_LIT(KFmOperatorShort, "Phorepoc");
_LIT(KFmMcc, "001");
_LIT(KFmMnc, "01");
_LIT8(KFmImei, "356938035643809");
_LIT8(KFmImsi, "001010123456789");
_LIT(KFmSmsc, "+358508771010");
const TInt KFmTick = 100000;               // 100 ms
const TInt KFmSignalBars = 5;              // absolute bars of 7 (SysAp hands the value to the Avkon signal pane as is)
const TInt KFmSignalRssi = -67;
const TUid KFmPropCat = { 0xE7015730 };
const TUint KFmPropRing = 1;
const TUint KFmPropSms = 2;
const TUint KFmPropAlert = 4;    // an official warning: "4371 text" (channel, text), sent twice as a network does
const TUint KFmPropAct = 3;      // radio access technology, <AcT> of 27.007 as text ("" = nothing asked)

enum TFmEvent
    {
    EFmNone,
    EFmBoot,            // the modem comes up: ModemStatusReady, security, RF on
    EFmReg,             // answer GetNetworkRegistrationStatus (and announce the network)
    EFmNetwork,         // mode, current network, signal
    EFmIdent,           // IMEI / IMSI (GetPhoneId / GetSubscriberId)
    EFmOperatorName,    // CustomAPI operator name
    EFmProviderName,    // CustomAPI network provider name
    EFmDial,            // MO call: call info, Dialling
    EFmUssd,            // the simulated network answers a service code
    EFmUssdNetworkEnded,    // the network ended the conversation about a service code
    EFmUssdReleased,    // the phone ended it
    EFmNumberCheck,     // answer CustomAPI CheckEmergencyNumber: iArg = it is an emergency number
    EFmDialProgress,    // Connecting / Connected + the Dial completion
    EFmHangUp,          // Disconnecting, Idle, HangUp completion
    EFmAnswer,          // MT call: Connected + Answer completion
    EFmCallRequest,     // hold, swap, conference: the request in iCallIpc
    EFmHoldWait,        // a hold that waits for the answer to the waiting call: iArg = its turn
    EFmTones,           // the next part of the keys in iTones
    EFmSmsSent,         // SendMessage completion (msg ref + empty submit report)
    EFmSmsDeliver,      // an MT SMS (the TPDU in iSms)
    EFmAlertPage,       // the next page in iAlertPages (cell broadcast)
    EFmIccType,         // the card type (USIM); CTSY then asks for the active PIN
    EFmActivePin,       // the active PIN (PIN1)
    EFmServices,        // the card's service table: iArg = TMobilePhoneServiceTable
    EFmLockInfo,        // EMobilePhoneGetLockInfo: iArg = the code is asked for, iArg2 = it has not been given since the start
    EFmLockSet,         // EMobilePhoneSetLockSetting done
    EFmLockWait,        // the waiting time after wrong lock codes is over
    EFmNets,            // the simulated modem's network search
    EFmNetSelect,       // its answer iArg to a choice
    EFmNetChoice,       // who chooses the network: iArg = the user
    EFmNetMode,         // ECustomGetCurrentSystemNetworkModesIPC out of what is known here
    EFmIdentity,        // the simulated network's answer about a caller ID service
    EFmPbInit,          // SIM phonebook store initialisation (sizes); iArg = slot of the store name in iPbName
    EFmPbCache,         // SIM phonebook cache: the ADN entries
    EFmPbInfo,          // used-entries count (SDN / VMBX)
    EFmSmspList,        // the SIM's SMS parameter sets (one: the service centre) -- Messaging's ncnlist reads them on first boot
#ifdef PHE_LTSY
    EFmSim,             // pheltsy: the SIM state from AT+CPIN -> EMobilePhoneNotifySecurityEvent
    EFmNitz,            // pheltsy: the network time (AT+QLTS / +CTZE) -> EMobilePhoneNotifyNITZInfoChange
#endif
    EFmComplete         // a data-less completion of request iArg with result iArg2 (CTSY stores a request handle only AFTER ExtFuncL returns)
    };

struct TFmQueued
    {
    TFmEvent iEvent;
    TInt iTicks;
    TInt iArg;
    TInt iArg2;
    };

// the choice "send my caller ID" in the parameters of a dial request: a package of TMobileCallParamsV1 or of a class that begins with it
static TInt OwnNumber( const TDesC8* aParams )
    {
    if ( !aParams || aParams->Length() < (TInt)sizeof( RMobileCall::TMobileCallParamsV1 ) )
        return TPheCalls::EByNetwork;
    const RMobileCall::TMobileCallIdRestriction id = reinterpret_cast<const RMobileCall::TMobileCallParamsV1*>( aParams->Ptr() )->iIdRestrict;
    return id == RMobileCall::EDontSendMyId ? TPheCalls::EHide : id == RMobileCall::ESendMyId ? TPheCalls::EShow : TPheCalls::EByNetwork;
    }

#ifdef PHE_LTSY
class CFakeModem : public CPeriodic, public MPheCallsObserver, public MPheLockHost, public MPheAtObserver
#else
class CFakeModem : public CPeriodic, public MPheCallsObserver, public MPheLockHost
#endif
    {
public:
    ~CFakeModem()
        {
#ifdef PHE_LTSY
        delete iAt;
#endif
        delete iLock;
        }
#ifdef PHE_LTSY
    // pheltsy: the AT engine's changes become the same completions the scripted modem makes
    void PheRegChanged() { if ( iBooted ) Post( EFmReg, 1 ); }
    void PheNetChanged() { if ( iBooted ) Post( EFmNetwork, 1 ); }
    void PheSimChanged() { Post( EFmSim, iBooted ? 1 : 30 ); }
    void PheNitz() { Post( EFmNitz, iBooted ? 1 : 30 ); }
    // the network time to CTSY (CMmNetTsy::CompleteNotifyNITZInfoChange: cached for GetNITZInfo, completed to a
    // NotifyNITZInfoChange) -- the S60 clock's NITZ plugin (CClockNitzListener) sets the time from it
    void DoNitz()
        {
        if ( !iAt )
            return;
        const TPheNitz& n = iAt->Nitz();
        RMobilePhone::TMobilePhoneNITZ nitz( n.iYear, (TMonth)( n.iMonth - 1 ), n.iDay - 1, n.iHour, n.iMinute, n.iSecond, 0 );
        nitz.iNitzFieldsUsed = RMobilePhone::KCapsTimeAvailable | RMobilePhone::KCapsTimezoneAvailable | RMobilePhone::KCapsDSTAvailable;
        nitz.iTimeZone = n.iZoneQuarters;
        nitz.iDST = n.iDst;
        CMmDataPackage m;
        m.PackData( &nitz );
        Complete( EMobilePhoneNotifyNITZInfoChange, &m );
        }
    void PheCodeResult( TInt aErr )
        {
        PostComplete( EMobilePhoneVerifySecurityCode, aErr );
        // The code was right: say so now, not when the next AT+CPIN? shows it. CTSY repeats EPin1Required after a wrong code while SecUi
        // asks again by itself; the repeated request waits in SSM's queue, which only the verified event empties (ssmsecurityeventobserver.cpp).
        // A late event left a second code query on the screen after the right code.
        if ( aErr == KErrNone && ( iLastSim == EPheSimPin || iLastSim == EPheSimPuk ) )
            {
            const TInt ev = iLastSim == EPheSimPuk ? RMobilePhone::EPuk1Verified : RMobilePhone::EPin1Verified;
            iLastSim = EPheSimReady;
            SecurityEvent( ev );
            }
        }
    void SecurityEvent( TInt aEvent )
        {
        RMobilePhone::TMobilePhoneSecurityEvent ev = (RMobilePhone::TMobilePhoneSecurityEvent)aEvent;
        CMmDataPackage pkg;
        pkg.PackData( &ev );
        Complete( EMobilePhoneNotifySecurityEvent, &pkg );
        RDebug::Printf( "[pheltsy] security event %d", aEvent );
        }
    // GetSecurityCodeInfo: the tries left of PIN1 / PUK1 / PIN2 / PUK2. SecUi asks before it shows a code query, and shows none
    // if the request fails (so a PIN-locked card was never asked for its code).
    TUint iTriesAsked;                     // bit per CPheAt::TTries
    RMobilePhone::TMobilePhoneCFCondition iSsDivert;    // what the question under way is about
    RMobilePhone::TMobilePhoneCBCondition iSsBarring;
    TInt iSsIdentity;                                   // CPheAt::TSsIdentity
    static TInt TriesOf( RMobilePhone::TMobilePhoneSecurityCode aCode )
        {
        switch ( aCode )
            {
            case RMobilePhone::ESecurityCodePin1: return CPheAt::ETriesPin1;
            case RMobilePhone::ESecurityCodePuk1: return CPheAt::ETriesPuk1;
            case RMobilePhone::ESecurityCodePin2: return CPheAt::ETriesPin2;
            case RMobilePhone::ESecurityCodePuk2: return CPheAt::ETriesPuk2;
            default: return KErrNotSupported;
            }
        }
    TInt AskTries( RMobilePhone::TMobilePhoneSecurityCode aCode )
        {
        const TInt t = TriesOf( aCode );
        if ( t < 0 )
            return t;
        const TInt r = iTriesAsked ? KErrNone : iAt->ReadTries();      // one command answers all of them
        if ( r == KErrNone )
            iTriesAsked |= 1u << t;
        return r;
        }
    // ---- call divert, call waiting, call barring, their password, a new PIN: asked of the network or the SIM by the real modem. KErrNotSupported = not one
    // of these requests (or one that AT commands cannot ask)
    static TInt Reason( RMobilePhone::TMobilePhoneCFCondition aCondition )
        {
        switch ( aCondition )
            {
            case RMobilePhone::ECallForwardingUnconditional: return 0;
            case RMobilePhone::ECallForwardingBusy: return 1;
            case RMobilePhone::ECallForwardingNoReply: return 2;
            case RMobilePhone::ECallForwardingNotReachable: return 3;
            case RMobilePhone::ECallForwardingAllCases: return 4;
            case RMobilePhone::ECallForwardingAllConditionalCases: return 5;
            default: return -1;
            }
        }
    static TPtrC8 Barring( RMobilePhone::TMobilePhoneCBCondition aCondition )
        {
        switch ( aCondition )
            {
            case RMobilePhone::EBarAllIncoming: return _L8( "AI" );
            case RMobilePhone::EBarIncomingRoaming: return _L8( "IR" );
            case RMobilePhone::EBarAllOutgoing: return _L8( "AO" );
            case RMobilePhone::EBarOutgoingInternational: return _L8( "OI" );
            case RMobilePhone::EBarOutgoingInternationalExHC: return _L8( "OX" );
            case RMobilePhone::EBarAllCases: return _L8( "AB" );
            case RMobilePhone::EBarAllOutgoingServices: return _L8( "AG" );
            case RMobilePhone::EBarAllIncomingServices: return _L8( "AC" );
            default: return TPtrC8();
            }
        }
    static TInt Mode( RMobilePhone::TMobilePhoneServiceAction aAction )
        {
        switch ( aAction )
            {
            case RMobilePhone::EServiceActionRegister: return CPheAt::ESsRegister;
            case RMobilePhone::EServiceActionActivate: return CPheAt::ESsOn;
            case RMobilePhone::EServiceActionDeactivate: return CPheAt::ESsOff;
            case RMobilePhone::EServiceActionErase: return CPheAt::ESsErase;
            default: return CPheAt::ESsErase + 1;
            }
        }
    // waiting and barring know only on and off
    static TInt OnOff( RMobilePhone::TMobilePhoneServiceAction aAction )
        {
        const TInt m = Mode( aAction );
        return m == CPheAt::ESsRegister ? CPheAt::ESsOn : m == CPheAt::ESsErase ? CPheAt::ESsOff : m;
        }
    // the 27.007 class of a service; 0 = no single one: the modem's default
    static TInt Class( RMobilePhone::TMobileService aService )
        {
        switch ( aService )
            {
            case RMobilePhone::EVoiceService:
            case RMobilePhone::ETelephony: return 1;
            case RMobilePhone::ECircuitDataService: return 2;
            case RMobilePhone::EFaxService: return 4;
            case RMobilePhone::EShortMessageService: return 8;
            default: return 0;
            }
        }
    // the answer about one of the caller ID services; which numbers it has depends on the service (27.007 7.6, 7.7, 7.8)
    static RMobilePhone::TMobilePhoneIdServiceStatus Identity( TInt aWhich, TInt aStatus )
        {
        if ( aStatus == 0 )
            return RMobilePhone::EIdServiceNotProvisioned;
        if ( aStatus == 1 )
            return RMobilePhone::EIdServiceActivePermanent;
        if ( aWhich == CPheAt::ESsOwn && aStatus == 3 )
            return RMobilePhone::EIdServiceActiveDefaultRestricted;
        if ( aWhich == CPheAt::ESsOwn && aStatus == 4 )
            return RMobilePhone::EIdServiceActiveDefaultAllowed;
        return RMobilePhone::EIdServiceUnknown;
        }
    TInt AskNetwork( TInt aIpc, const CMmDataPackage* aPackage )
        {
        TBuf8<64> cmd;
        TInt r = KErrNotSupported;
        if ( aIpc == EMobilePhoneGetWaitingStatusPhase1 )
            r = CPheAt::SsWaiting( CPheAt::ESsQuery, 0, cmd );
        else if ( aIpc == ECustomGetCurrentSystemNetworkModesIPC )
            r = CPheAt::SsNetMode( CPheAt::ENetModeAsk, cmd );
        else if ( !aPackage )
            return KErrNotSupported;
        else if ( aIpc == EMobilePhoneGetIdentityServiceStatus )
            {
            RMobilePhone::TMobilePhoneIdService* service = NULL;
            aPackage->UnPackData( &service );
            iSsIdentity = !service ? -1 : *service == RMobilePhone::EIdServiceCallerPresentation ? CPheAt::ESsCallers :
                *service == RMobilePhone::EIdServiceCallerRestriction ? CPheAt::ESsOwn :
                *service == RMobilePhone::EIdServiceConnectedPresentation ? CPheAt::ESsAnswering : -1;
            if ( iSsIdentity >= 0 )                                                 // (no command asks for the others: not supported)
                r = CPheAt::SsIdentity( iSsIdentity, cmd );
            }
        else if ( aIpc == ECustomSetSystemNetworkModeIPC )
            {
            RMmCustomAPI::TNetworkModeCaps* caps = NULL;
            aPackage->UnPackData( &caps );
            r = !caps ? KErrArgument : CPheAt::SsNetMode( *caps == RMmCustomAPI::KCapsNetworkModeGsm ? CPheAt::ENetModeGsm :
                *caps == RMmCustomAPI::KCapsNetworkModeUmts ? CPheAt::ENetModeWcdma : CPheAt::ENetModeAll, cmd );
            }
        else if ( aIpc == EMobilePhoneSetCallWaitingStatus )
            {
            RMobilePhone::TMobileService* service = NULL;
            RMobilePhone::TMobilePhoneServiceAction* action = NULL;
            aPackage->UnPackData( &service, &action );
            r = service && action ? CPheAt::SsWaiting( OnOff( *action ), Class( *service ), cmd ) : KErrArgument;
            }
        else if ( aIpc == EMobilePhoneGetCallForwardingStatusPhase1 )
            {
            RMobilePhone::TMobilePhoneCFCondition* condition = NULL;
            RMobilePhone::TMobileService* service = NULL;
            aPackage->UnPackData( &condition, &service );
            iSsDivert = condition ? *condition : RMobilePhone::ECallForwardingUnspecified;
            r = CPheAt::SsDivert( Reason( iSsDivert ), CPheAt::ESsQuery, KNullDesC, 0, 0, cmd );
            }
        else if ( aIpc == EMobilePhoneSetCallForwardingStatus )
            {
            RMobilePhone::TMobilePhoneCFCondition* condition = NULL;
            RMobilePhone::TMobilePhoneCFChangeV1** at = NULL;                       // (a pointer to the pointer, here and for barring)
            aPackage->UnPackData( &condition, &at );
            const RMobilePhone::TMobilePhoneCFChangeV1* change = at ? *at : NULL;
            r = condition && change ? CPheAt::SsDivert( Reason( *condition ), Mode( change->iAction ), change->iNumber.iTelNumber, change->iTimeout,
                Class( change->iServiceGroup ), cmd ) : KErrArgument;
            }
        else if ( aIpc == EMobilePhoneGetBarringStatusPhase1 )
            {
            RMobilePhone::TMobilePhoneCBCondition* condition = NULL;
            aPackage->UnPackData( &condition );
            iSsBarring = condition ? *condition : RMobilePhone::EBarUnspecified;
            const TPtrC8 what( Barring( iSsBarring ) );
            r = what.Length() ? CPheAt::SsBarring( what, CPheAt::ESsQuery, KNullDesC, 0, cmd ) : KErrArgument;
            }
        else if ( aIpc == EMobilePhoneSetCallBarringStatus )
            {
            RMobilePhone::TMobilePhoneCBCondition* condition = NULL;
            RMobilePhone::TMobilePhoneCBChangeV1** at = NULL;
            aPackage->UnPackData( &condition, &at );
            const RMobilePhone::TMobilePhoneCBChangeV1* change = at ? *at : NULL;
            const TPtrC8 what( condition ? Barring( *condition ) : TPtrC8() );
            r = what.Length() && change ? CPheAt::SsBarring( what, OnOff( change->iAction ), change->iPassword, Class( change->iServiceGroup ), cmd ) : KErrArgument;
            }
        else if ( aIpc == EMobilePhoneSetSSPassword )
            {
            RMobilePhone::TMobilePhonePasswordChangeV2* change = NULL;
            TUint16* service = NULL;
            aPackage->UnPackData( &change, &service );
            r = !change ? KErrArgument : change->iNewPassword != change->iVerifiedPassword ? KErrGsmSSNegativePasswordCheck :
                CPheAt::SsPassword( _L8( "AB" ), change->iOldPassword, change->iNewPassword, cmd );
            }
        else if ( aIpc == EMobilePhoneChangeSecurityCode )
            {
            RMobilePhone::TMobilePhoneSecurityCode* code = NULL;
            RMobilePhone::TMobilePhonePasswordChangeV1* change = NULL;
            aPackage->UnPackData( &code, &change );
            if ( !code || !change )
                r = KErrArgument;
            else if ( *code == RMobilePhone::ESecurityCodePin1 || *code == RMobilePhone::ESecurityCodePin2 )
                r = CPheAt::SsPassword( *code == RMobilePhone::ESecurityCodePin1 ? _L8( "SC" ) : _L8( "P2" ), change->iOldPassword, change->iNewPassword, cmd );
            }
        if ( r == KErrNone )
            r = iAt->Ask( aIpc, cmd );
        cmd.FillZ();                                                                // a password or a PIN does not stay on the stack
        return r;
        }
    // the services of one line of the answer: each with an entry of its own, as the telephony server wants them. The modem names only the ones it asked about:
    // voice always has an entry
    static TInt Services( const RArray<TPheSsLine>& aLines, TInt aAt, TInt aBit )
        {
        return aLines[aAt].iClass & ( 1 << aBit );
        }
    void DivertsL( CMobilePhoneCFList& aList )
        {
        static const RMobilePhone::TMobileService KServices[] = { RMobilePhone::EVoiceService, RMobilePhone::ECircuitDataService, RMobilePhone::EFaxService };
        const RArray<TPheSsLine>& lines = iAt->SsLines();
        for ( TInt s = 0; s < 3; ++s )
            {
            RMobilePhone::TMobilePhoneCFInfoEntryV1 e;
            e.iCondition = iSsDivert;
            e.iServiceGroup = KServices[s];
            e.iStatus = RMobilePhone::ECallForwardingStatusNotRegistered;
            e.iTimeout = -1;
            TBool there = s == 0;
            for ( TInt i = 0; i < lines.Count(); ++i )
                if ( Services( lines, i, s ) )
                    {
                    there = ETrue;
                    const TPheSsLine& l = lines[i];
                    e.iStatus = l.iStatus == 1 ? RMobilePhone::ECallForwardingStatusActive : l.iNumber.Length() ? RMobilePhone::ECallForwardingStatusNotActive :
                        RMobilePhone::ECallForwardingStatusNotRegistered;
                    e.iNumber.iTelNumber.Copy( l.iNumber );
                    const TBool plus = l.iNumber.Length() && l.iNumber[0] == '+';
                    e.iNumber.iTypeOfNumber = plus ? RMobilePhone::EInternationalNumber : RMobilePhone::EUnknownNumber;
                    e.iNumber.iNumberPlan = RMobilePhone::EIsdnNumberPlan;
                    e.iTimeout = l.iTime;
                    }
            if ( there )
                aList.AddEntryL( e );
            }
        }
    template <class ENTRY, class LIST, class STATUS> void OnOffL( LIST& aList, ENTRY& aEntry, STATUS aOn, STATUS aOff )
        {
        static const RMobilePhone::TMobileService KServices[] = { RMobilePhone::EVoiceService, RMobilePhone::ECircuitDataService, RMobilePhone::EFaxService };
        const RArray<TPheSsLine>& lines = iAt->SsLines();
        for ( TInt s = 0; s < 3; ++s )
            {
            TBool there = s == 0, on = EFalse;
            for ( TInt i = 0; i < lines.Count(); ++i )
                if ( Services( lines, i, s ) )
                    {
                    there = ETrue;
                    on = lines[i].iStatus == 1;
                    }
            aEntry.iServiceGroup = KServices[s];
            aEntry.iStatus = on ? aOn : aOff;
            if ( there )
                aList.AddEntryL( aEntry );
            }
        }
    void AnswerNetworkL( TInt aIpc )
        {
        CMmDataPackage pkg;
        if ( aIpc == EMobilePhoneGetCallForwardingStatusPhase1 )
            {
            CMobilePhoneCFList* list = CMobilePhoneCFList::NewL();
            CleanupStack::PushL( list );
            DivertsL( *list );
            pkg.PackData( &list );
            Complete( aIpc, &pkg );
            CleanupStack::PopAndDestroy( list );
            }
        else if ( aIpc == EMobilePhoneGetWaitingStatusPhase1 )
            {
            CMobilePhoneCWList* list = CMobilePhoneCWList::NewL();
            CleanupStack::PushL( list );
            RMobilePhone::TMobilePhoneCWInfoEntryV1 e;
            OnOffL( *list, e, RMobilePhone::ECallWaitingStatusActive, RMobilePhone::ECallWaitingStatusNotActive );
            pkg.PackData( &list );
            Complete( aIpc, &pkg );
            CleanupStack::PopAndDestroy( list );
            }
        else
            {
            CMobilePhoneCBList* list = CMobilePhoneCBList::NewL();
            CleanupStack::PushL( list );
            RMobilePhone::TMobilePhoneCBInfoEntryV1 e;
            e.iCondition = iSsBarring;
            OnOffL( *list, e, RMobilePhone::ECallBarringStatusActive, RMobilePhone::ECallBarringStatusNotActive );
            pkg.PackData( &list );
            Complete( aIpc, &pkg );
            CleanupStack::PopAndDestroy( list );
            }
        }
    void PheUssdSent( TInt aErr )
        {
        if ( aErr != KErrNone )
            iUssdAsked = EFalse;
        Complete( iUssdIpc, aErr );
        }
    void PheUssdEnded() { UssdReleased(); }
    void PheSsDone( TInt aId, TInt aErr )
        {
        if ( aId == EMobilePhoneGetLockInfo || aId == EMobilePhoneSetLockSetting )
            {
            iLockIpc = 0;
            if ( aId == EMobilePhoneGetLockInfo )                                   // (no answer: as before, not asked for)
                LockAnswer( aId, aErr == KErrNone && iAt->SsLines().Count() && iAt->SsLines()[0].iStatus == 1, KErrNone );
            else                                                                    // +CME ERROR 16 = wrong password, 12 = blocked now
                LockAnswer( aId, iLockWanted == RMobilePhone::ELockSetEnabled, aErr == KErrGsm0707Base - 16 ? KErrAccessDenied : aErr );
            return;
            }
        if ( aId == ECustomGetCurrentSystemNetworkModesIPC )
            {
            // the page has no name for "LTE only": as "all networks". The modem did not say: what it said last
            if ( aErr == KErrNone && iAt->SsLines().Count() )
                {
                const TInt mode = iAt->SsLines()[0].iStatus;
                iNetModeCaps = mode == CPheAt::ENetModeGsm ? RMmCustomAPI::KCapsNetworkModeGsm : mode == CPheAt::ENetModeWcdma ? RMmCustomAPI::KCapsNetworkModeUmts :
                    RMmCustomAPI::KCapsNetworkModeDual;
                }
            AnswerNetMode();
            return;
            }
        if ( aId == EMobilePhoneGetIdentityServiceStatus && aErr == KErrNone )
            {
            RMobilePhone::TMobilePhoneIdServiceStatus status = iAt->SsLines().Count() ? Identity( iSsIdentity, iAt->SsLines()[0].iStatus ) :
                RMobilePhone::EIdServiceUnknown;
            CMmDataPackage pkg;
            pkg.PackData( &status );
            Complete( aId, &pkg );
            return;
            }
        const TBool list = aId == EMobilePhoneGetCallForwardingStatusPhase1 || aId == EMobilePhoneGetWaitingStatusPhase1 || aId == EMobilePhoneGetBarringStatusPhase1;
        if ( !list )
            {
            Complete( aId, aErr );
            return;
            }
        TInt r = aErr;
        if ( r == KErrNone && !iAt->SsLines().Count() )
            r = KErrNotFound;                                                       // "OK" and nothing said: not known, not "off"
        if ( r == KErrNone )
            {
            TRAP( r, AnswerNetworkL( aId ) );
            }
        if ( r == KErrNone )
            return;
        CBase* none = NULL;                                                         // the server reads the list's address in any case
        CMmDataPackage pkg;
        pkg.PackData( &none );
        Complete( aId, &pkg, r );
        }
    void PheTriesRead()
        {
        static const RMobilePhone::TMobilePhoneSecurityCode KCodes[] = { RMobilePhone::ESecurityCodePin1, RMobilePhone::ESecurityCodePuk1,
            RMobilePhone::ESecurityCodePin2, RMobilePhone::ESecurityCodePuk2 };
        const TUint asked = iTriesAsked;
        iTriesAsked = 0;
        for ( TInt t = 0; t < CPheAt::ETriesCount; ++t )
            {
            if ( !( asked & ( 1u << t ) ) )
                continue;
            RMobilePhone::TMobilePhoneSecurityCode code = KCodes[t];
            RMobilePhone::TMobilePhoneSecurityCodeInfoV5 info;
            const TInt left = iAt->Tries( t );
            RDebug::Printf( "[pheltsy] tries left of code %d: %d", (TInt)code, left );
            // a modem without the command: the full number, for which SecUi shows its query without a count
            info.iRemainingEntryAttempts = left >= 0 ? left : ( t == CPheAt::ETriesPin1 || t == CPheAt::ETriesPin2 ? 3 : 10 );
            CMmDataPackage pkg;
            pkg.PackData( &code, &info );
            Complete( EMobilePhoneGetSecurityCodeInfo, &pkg );
            }
        }
    // the SIM state as the security events CTSY's CMmSecurityTsy expects (it caches them until a client listens):
    // no card -> ENoICCFound, PIN -> EPin1Required (the S60 PIN query), PUK -> EPuk1Required, READY after a code -> EPin1Verified
    // The SIM status SSM acts on (KPSUidStartup/KPSSimStatus, the simstatus SWP) follows the startup adaptation's ESimEvent
    // (clayer startupadaptationadapter.cpp -> CSsmSimStatusObserver). On a phone the licensee adaptation raises it from the
    // modem; our adaptation is the 2010 stub, whose only event source is its P&S hook (sastubeventlistener.cpp: category
    // 0x0AA01499 key 1 = event << 16 | argument). Raise it from the modem's real state: usable only once the card answered
    // READY, not ready otherwise (no AT port, no card). Without this SSM's critical SIM check (noncriticalcmdlist
    // r_cmd_simcheck, customcmds ordinal 10) ran without an IMSI to read, failed, and SSM reset the phone every ~90 s.
    static void SimToSsm( TPheSim aSim )
        {
        // TSimEventType (startupadaptationevents.h): usable / readable (emergency calls only: PIN, PUK, blocked) /
        // not ready (disconnected but present). A missing card is not a SIM event (the header: total removal is a
        // fatal error, which shuts the phone down), so absent / unknown raise nothing.
        const TInt KStubEvent = 0x0AA01499, KSimEvent = 103, KSimUsable = 100, KSimReadable = 101;
        if ( aSim == EPheSimAbsent || aSim == EPheSimUnknown )
            {
            RDebug::Printf( "[pheltsy] SIM %d -> no startup adaptation SIM event (no card)", (TInt)aSim );
            return;
            }
        const TInt arg = aSim == EPheSimReady ? KSimUsable : KSimReadable;
        const TInt r = RProperty::Set( TUid::Uid( KStubEvent ), 1, ( KSimEvent << 16 ) | arg );
        TInt now = -1;
        RProperty::Get( TUid::Uid( 0x101F8766 ), 0x31, now );     // KPSUidStartup / KPSSimStatus, as SSM has it now
        RDebug::Printf( "[pheltsy] SIM %d -> startup adaptation SIM event %d: %d (KPSSimStatus before %d)", (TInt)aSim, arg, r, now );
        }
    void DoSim()
        {
        if ( !iAt )
            return;
        if ( iAt->Sim() != iSsmSim )
            {
            iSsmSim = iAt->Sim();
            SimToSsm( iSsmSim );
            }
        RMobilePhone::TMobilePhoneSecurityEvent ev;
        switch ( iAt->Sim() )
            {
            case EPheSimAbsent: ev = RMobilePhone::ENoICCFound; break;
            case EPheSimPin: ev = RMobilePhone::EPin1Required; break;
            case EPheSimPuk: ev = RMobilePhone::EPuk1Required; break;
            case EPheSimReady:
                if ( iLastSim != EPheSimPin && iLastSim != EPheSimPuk )
                    {
                    iLastSim = EPheSimReady;
                    return;                        // no code was asked: nothing to tell
                    }
                ev = iLastSim == EPheSimPuk ? RMobilePhone::EPuk1Verified : RMobilePhone::EPin1Verified;
                break;
            default: return;
            }
        iLastSim = iAt->Sim();
        SecurityEvent( ev );
        }
    TPheSim iLastSim;
    TPheSim iSsmSim;                       // the SIM state last told to SSM (SimToSsm); EPheSimUnknown = none yet

    // ---- M4 SMS over AT (PDU mode)
    void PheSmsSent( TInt aErr, TInt aRef )
        {
        TInt16 ref = (TInt16)aRef;
        TBuf8<RMobileSmsMessaging::KGsmTpduSize> report;
        CMmDataPackage pkg;
        pkg.PackData( &ref, &report );
        Complete( EMobileSmsMessagingSendMessage, &pkg, aErr );
        }
    void PheSmsReceived( const TDesC8& aTpdu, const TDesC& aSmsc )
        {
        iSms.iSmsMsg.Copy( aTpdu.Left( iSms.iSmsMsg.MaxLength() ) );
        FillSmsCommon();
        if ( aSmsc.Length() )
            iSms.iServiceCentre.Copy( aSmsc.Left( iSms.iServiceCentre.MaxLength() ) );
        DoSmsDeliver();
        }
    void PheAlertsOn( TInt aErr ) { PostComplete( EMobileBroadcastMessagingReceiveMessage, aErr ); }
    void PheAlertPage( const TDesC8& aPage ) { AlertPage( aPage ); }
    CPheAt* iAt;
    TBool iTickSeen;						// CBase zero-fills: EFalse until the first tick
#endif
    static CFakeModem* NewL( CMmMessageRouter* aRouter )
        {
        CFakeModem* self = new( ELeave ) CFakeModem( aRouter );
        CleanupStack::PushL( self );
        self->ConstructL();
        CleanupStack::Pop( self );
        return self;
        }
    void Post( TFmEvent aEvent, TInt aTicks, TInt aArg = 0, TInt aArg2 = 0 )
        {
        for ( TInt i = 0; i < KQueue; i++ )
            {
            if ( iQueue[i].iEvent == EFmNone )
                {
                iQueue[i].iEvent = aEvent;
                iQueue[i].iTicks = aTicks;
                iQueue[i].iArg = aArg;
                iQueue[i].iArg2 = aArg2;
                return;
                }
            }
        }
    // ---- the calls. iCalls (pheltsy_calls.h) follows the modem's lists and says what changed; this tells the telephony server. The simulated modem
    // (iSimCalls) takes the same commands and gives the same lists. The server works out the state of a conference from the states of its calls
    struct TServerCall
        {
        RMobileCall::TMobileCallStatus iStatus;         // what the server was told last; Idle = it does not know the call
        TBool iDial, iAnswer, iHangUp;                  // its open requests
        TBool iEmergency;
        TInt iOwnNumber;                                // TPheCalls::TOwnNumber
        TInt iLists;                                    // lists since the hang-up was sent
        };
    TBool Simulated() const
        {
#ifdef PHE_LTSY
        return !iAt;
#else
        return ETrue;
#endif
        }
    static TInt PackageCall( const CMmDataPackage* aPackage )
        {
        TInt id( -1 );
        RMobilePhone::TMobileService mode( RMobilePhone::EVoiceService );
        if ( aPackage )
            static_cast<const CCallDataPackage*>( aPackage )->GetCallIdAndMode( id, mode );
        return id;
        }
    TInt StartDial( const TDesC& aNumber, TBool aEmergency = EFalse, TInt aOwnNumber = TPheCalls::EByNetwork )
        {
        if ( aNumber.Length() > TPheCall::KNumber )
            return KErrArgument;
        TBuf8<TPheCall::KNumber> number;
        number.Copy( aNumber );
        const TInt id = iCalls.Dial( number );
        if ( !id )
            return KErrInUse;
        TServerCall& s = iServer[id];
        s.iStatus = RMobileCall::EStatusDialling;
        s.iAnswer = s.iHangUp = EFalse;
        s.iDial = ETrue;
        s.iEmergency = aEmergency;
        s.iOwnNumber = aOwnNumber;
        Post( EFmDial, 1, id );
        return KErrNone;
        }
    void StartHangUp( const CMmDataPackage* aPackage ) { Post( EFmHangUp, 1, PackageCall( aPackage ) ); }
    void StartAnswer( const CMmDataPackage* aPackage ) { Post( EFmAnswer, 1, PackageCall( aPackage ) ); }
    TInt StartCallRequest( TInt aIpc, const CMmDataPackage* aPackage )
        {
        if ( iCallIpc )
            return KErrServerBusy;
        iCallIpc = aIpc;
        iCallIpcId = PackageCall( aPackage );
        iCallSent = EFalse;
        Post( EFmCallRequest, 1 );
        return KErrNone;
        }

    // ---- to the modem
    TInt CallCommand( TPheCalls::TCommand aCommand, const TDesC8& aCmd )
        {
#ifdef PHE_LTSY
        if ( iAt )
            return iAt->CallCommand( aCommand, aCmd );
#endif
        PheCallCmdResult( aCommand, iSimCalls.Command( aCmd ) ? KErrNone : KErrGeneral );
        SimList();
        return KErrNone;
        }
    void DoDial( TInt aId )
        {
        const TPheCall* c = iCalls.Find( aId );
        if ( !c )
            return;
        const TPheCall call( *c );
        TBuf8<TPheCall::KNumber> shown( call.iNumber );
        if ( !Simulated() )
            PheMask( shown );
        const TInt own = iServer[aId].iOwnNumber;
        RDebug::Printf( "[fakemodem] dial %S -> call %d, own number: %d", &shown, aId, own );
        CallInfo( EMobileCallGetMobileCallInfo, call );
        CallStatus( aId, RMobileCall::EStatusDialling );
        TInt r = KErrNone;
#ifdef PHE_LTSY
        if ( iAt )                                  // ATD<number>;
            {
            r = iAt->Dial( call.iNumber, own );
            if ( r != KErrNone )
                DialFailed( r );
            return;
            }
#endif
        r = iSimCalls.Dial( call.iNumber );
        if ( r != KErrNone )
            {
            DialFailed( r );
            return;
            }
        SimList();
        Post( EFmDialProgress, 6, 0, aId );         // "ringing" after 600 ms
        }
    // the dial command itself was refused: the call is in no list
    void DialFailed( TInt aErr )
        {
        const TPheCall* c = iCalls.First( TPheCall::EDialling );
        if ( !c || c->iIndex )
            return;
        const TPheCall call( *c );
        iCalls.Forget( call.iId );
        CallGone( call, aErr );
        }
    void DoAnswer( TInt aId )
        {
        TBuf8<TPheCalls::KCommand> cmd;
        TInt r = iCalls.Answer( aId, cmd );
        if ( r == KErrNone )
            {
            iServer[aId].iAnswer = ETrue;
            iHoldWait = EFalse;
            CallStatus( aId, RMobileCall::EStatusAnswering );
            r = CallCommand( TPheCalls::EAnswer, cmd );
            if ( r != KErrNone )
                AnswerFailed( r );
            return;
            }
        CompleteCall( EEtelCallAnswer, aId, r );
        }
    void AnswerFailed( TInt aErr )
        {
        for ( TInt i = 0; i < TPheCalls::KMax; i++ )
            {
            const TPheCall* c = iCalls.Place( i );
            if ( !c || !iServer[c->iId].iAnswer )
                continue;
            const TInt id = c->iId;
            iServer[id].iAnswer = EFalse;
            CallStatus( id, RMobileCall::EStatusRinging );      // it still rings; the next list says if not
            CompleteCall( EEtelCallAnswer, id, aErr );
            }
        HoldWaitOver();
        }
    // The phone answers a waiting call in two steps: hold the active one, then answer. The modem has one command for both (AT+CHLD=2), and sent for the
    // first step it would answer a call nobody has answered yet. So the hold is only noted here, and the command goes out with the answer. Without an
    // answer the calls are as they were
    TBool HoldForAnswer()
        {
        if ( ( iCallIpc != EMobileCallHold && iCallIpc != EMobileConferenceCallSwap ) || !iCalls.Count( TPheCall::EWaiting ) ||
             !iCalls.Count( TPheCall::EActive ) || iCalls.Count( TPheCall::EHeld ) )
            return EFalse;
        for ( TInt i = 0; i < TPheCalls::KMax; i++ )
            {
            const TPheCall* c = iCalls.Place( i );
            if ( c && c->iState == TPheCall::EActive )
                CallStatus( c->iId, RMobileCall::EStatusHold );
            }
        iHoldWait = ETrue;
        Post( EFmHoldWait, 30, ++iHoldTurn );
        return ETrue;
        }
    void HoldWaitOver()
        {
        iHoldWait = EFalse;
        for ( TInt i = 0; i < TPheCalls::KMax; i++ )
            {
            const TPheCall* c = iCalls.Place( i );
            if ( c && c->iState == TPheCall::EActive && iServer[c->iId].iStatus == RMobileCall::EStatusHold )
                CallStatus( c->iId, RMobileCall::EStatusConnected );
            }
        }
    TBool Answering() const
        {
        for ( TInt id = 1; id <= TPheCalls::KMax; id++ )
            if ( iServer[id].iAnswer )
                return ETrue;
        return EFalse;
        }
    void DoHangUp( TInt aId, TInt aTries )
        {
        const TPheCall* c = iCalls.Find( aId );
        if ( !c && aId < 0 )                        // given up before the server had the number of the call
            c = iCalls.First( iCalls.Count( TPheCall::EDialling ) ? TPheCall::EDialling : TPheCall::EAlerting );
        if ( !c )
            {
            if ( aId > 0 )
                EndCall( aId, KErrGsmReleaseByUser );
            CompleteCall( EEtelCallHangUp, aId, KErrNone );
            return;
            }
        const TInt id = c->iId;
        TBuf8<TPheCalls::KCommand> cmd;
        TInt r = iCalls.End( id, cmd );
        if ( r == KErrNotReady && aTries < 10 )     // dialled beside another call and not in a list yet
            {
            Post( EFmHangUp, 5, id, aTries + 1 );
            return;
            }
        iServer[id].iHangUp = ETrue;
        iServer[id].iLists = 0;
        if ( r == KErrNone )
            r = CallCommand( TPheCalls::EEnd, cmd );
        if ( r != KErrNone )
            {
            iServer[id].iHangUp = EFalse;
            CompleteCall( EEtelCallHangUp, id, r );
            }
        }
    void DoCallRequest()
        {
        TBuf8<TPheCalls::KCommand> cmd;
        TInt r = KErrNotSupported;
        iCallIpcLists = 0;
        iCallIpcBefore = CallPicture();
        if ( iHoldWait && ( iCallIpc == EMobileCallResume || iCallIpc == EMobileConferenceCallSwap ) )
            {
            HoldWaitOver();                         // taken back before the modem heard of it
            CallRequestDone( KErrNone );
            return;
            }
        if ( HoldForAnswer() )
            {
            CallRequestDone( KErrNone );
            return;
            }
        switch ( iCallIpc )
            {
            case EMobileCallHold:
                r = iCalls.Count( TPheCall::EHeld ) ? KErrNotReady : iCalls.Swap( cmd );
                break;
            case EMobileCallResume:
                r = iCalls.Count( TPheCall::EActive ) ? KErrNotReady : iCalls.Swap( cmd );
                break;
            case EMobileCallSwap:
            case EMobileConferenceCallSwap:
                r = iCalls.Swap( cmd );
                break;
            case EMobileConferenceCallCreateConference:
            case EMobileConferenceCallAddCall:
                r = iCalls.Join( cmd );
                break;
            case EMobileCallGoOneToOne:
                r = iCalls.Private( iCallIpcId, cmd );
                break;
            case EMobileConferenceCallHangUp:
                EndConference();
                return;
            default:
                break;
            }
        if ( r == KErrNone )
            r = CallCommand( TPheCalls::ESet, cmd );
        if ( r != KErrNone && iCallIpc )
            CallRequestDone( r );
        }
    void EndConference()                            // one call after the other: the commands for several would also answer a waiting one
        {
        TInt i, r = KErrNone, members = 0;
        for ( i = 0; i < TPheCalls::KMax; i++ )
            {
            const TPheCall* c = iCalls.Place( i );
            if ( c && c->iMpty )
                members |= 1 << c->iId;
            }
        iCallIpcBefore = members;
        iCallSent = ETrue;
        if ( !members )
            {
            CallRequestDone( KErrNotReady );
            return;
            }
        for ( i = 1; i <= TPheCalls::KMax && r == KErrNone; i++ )
            {
            TBuf8<TPheCalls::KCommand> cmd;
            if ( ( members & ( 1 << i ) ) && iCalls.Find( i ) )
                {
                r = iCalls.End( i, cmd );
                if ( r == KErrNone )
                    r = CallCommand( TPheCalls::EEnd, cmd );
                }
            }
        if ( r != KErrNone && iCallIpc )
            CallRequestDone( r );
        }
    // 2 bits for each call that is up: 1 active, 2 held, 3 active in a conference
    TInt CallPicture() const
        {
        TInt p = 0;
        for ( TInt i = 0; i < TPheCalls::KMax; i++ )
            {
            const TPheCall* c = iCalls.Place( i );
            if ( c && c->iState <= TPheCall::EHeld )
                p |= ( c->iState == TPheCall::EHeld ? 2 : c->iMpty ? 3 : 1 ) << ( 2 * c->iId );
            }
        return p;
        }
    void CallRequestCheck()                         // after each list
        {
        if ( !iCallIpc || !iCallSent )
            return;
        TBool done;
        if ( iCallIpc == EMobileConferenceCallHangUp )
            {
            done = ETrue;
            for ( TInt id = 1; id <= TPheCalls::KMax; id++ )
                if ( ( iCallIpcBefore & ( 1 << id ) ) && iCalls.Find( id ) )
                    done = EFalse;
            }
        else if ( Joining() )
            {
            done = !iCalls.Count( TPheCall::EHeld );
            for ( TInt i = 0; i < TPheCalls::KMax; i++ )
                {
                const TPheCall* c = iCalls.Place( i );
                if ( c && c->iState == TPheCall::EActive && !c->iMpty )
                    done = EFalse;
                }
            }
        else
            done = CallPicture() != iCallIpcBefore;
        if ( done )
            CallRequestDone( KErrNone );
        else if ( ++iCallIpcLists >= 5 )
            CallRequestDone( KErrGeneral );
        }
    TBool Joining() const { return iCallIpc == EMobileConferenceCallCreateConference || iCallIpc == EMobileConferenceCallAddCall; }
    void CallRequestDone( TInt aErr )
        {
        const TInt ipc = iCallIpc;
        iCallIpc = 0;
        if ( !iHoldWait )
            HoldWaitOver();                                     // taken from hold, but not joined
        RDebug::Printf( "[calls] request %d: %d", ipc, aErr );
        if ( ipc == EMobileCallHold || ipc == EMobileCallResume || ipc == EMobileCallSwap || ipc == EMobileCallGoOneToOne )
            CompleteCall( ipc, iCallIpcId, aErr );
        else
            Complete( ipc, aErr );
        }

    // ---- from the modem
    void PheCallsBegin() { iCalls.Begin(); }
    void PheCallsLine( const TDesC8& aArgs ) { iCalls.Line( aArgs ); }
    TInt PheCallsListed()
        {
        iCalls.End( *this );
        CallRequestCheck();
        if ( !iCallIpc && !iCalls.Count( TPheCall::EWaiting ) && !Answering() )
            HoldWaitOver();                                     // the caller has given up
        for ( TInt i = 0; i < TPheCalls::KMax; i++ )
            {
            const TPheCall* c = iCalls.Place( i );
            if ( c && iServer[c->iId].iHangUp && ++iServer[c->iId].iLists >= 10 )
                {
                iServer[c->iId].iHangUp = EFalse;               // refused, and the call goes on
                CompleteCall( EEtelCallHangUp, c->iId, KErrGeneral );
                }
            }
        return iCalls.Count();
        }
    void PheCallCmdResult( TInt aCommand, TInt aErr )
        {
        if ( aCommand == TPheCalls::ESet && aErr == KErrNone )
            iCallSent = ETrue;
        else if ( aErr != KErrNone && aCommand == TPheCalls::EDial )
            DialFailed( KErrEtelNoCarrier );
        else if ( aErr != KErrNone && aCommand == TPheCalls::EAnswer )
            AnswerFailed( aErr );
        else if ( aErr != KErrNone && aCommand == TPheCalls::ESet && iCallIpc )
            CallRequestDone( aErr );
        // (a refused hang-up: the call may be gone already, the lists say)
        }
    void PheCallNew( const TPheCall& aCall )
        {
        TServerCall& s = iServer[aCall.iId];
        s.iDial = s.iAnswer = s.iHangUp = s.iEmergency = EFalse;
        s.iStatus = RMobileCall::EStatusIdle;
        RDebug::Printf( "[calls] call %d is new: state %d, from the other side %d", aCall.iId, aCall.iState, aCall.iMt );
        if ( !aCall.iMt )
            return;                                 // nobody asked for it here
        s.iStatus = RMobileCall::EStatusRinging;
        CallInfo( EEtelLineNotifyIncomingCall, aCall );
        CallStatus( aCall.iId, RMobileCall::EStatusRinging );
        TBuf8<TPheCall::KNumber> shown( aCall.iNumber );
        if ( !Simulated() )
            PheMask( shown );
        RDebug::Printf( "[fakemodem] incoming call from %S", &shown );
        if ( aCall.iState <= TPheCall::EHeld )
            PheCallChanged( aCall, TPheCall::EIncoming );
        }
    void PheCallChanged( const TPheCall& aCall, TInt aOldState )
        {
        const TInt id = aCall.iId;
        TServerCall& s = iServer[id];
        RDebug::Printf( "[calls] call %d: state %d, was %d, in a conference %d", id, aCall.iState, aOldState, aCall.iMpty );
        if ( s.iStatus == RMobileCall::EStatusIdle )
            return;
        if ( aCall.iState == TPheCall::EAlerting && s.iStatus == RMobileCall::EStatusDialling )
            CallStatus( id, RMobileCall::EStatusConnecting );
        else if ( aCall.iState == TPheCall::EHeld && s.iStatus != RMobileCall::EStatusHold )
            CallStatus( id, RMobileCall::EStatusHold );
        else if ( aCall.iState == TPheCall::EActive )
            {
            if ( Joining() && !aCall.iMpty )
                return;                             // the server counts a Connected for each call of the conference: not before it is in it
            if ( s.iStatus == RMobileCall::EStatusDialling )
                CallStatus( id, RMobileCall::EStatusConnecting );
            if ( s.iStatus != RMobileCall::EStatusConnected || aCall.iMpty )
                CallStatus( id, RMobileCall::EStatusConnected );
#ifdef PHE_LTSY
            if ( iAt )
                iAt->VoiceRoute( ETrue );           // the earpiece and the microphone <-> the modem's PCM
#endif
            if ( s.iDial )
                {
                s.iDial = EFalse;
                CompleteCall( EEtelCallDial, id, KErrNone );
                RDebug::Printf( "[fakemodem] call %d connected", id );
                }
            if ( s.iAnswer )
                {
                s.iAnswer = EFalse;
                CompleteCall( EEtelCallAnswer, id, KErrNone );
                RDebug::Printf( "[fakemodem] incoming call answered" );
                }
            }
        }
    void PheCallGone( const TPheCall& aCall ) { CallGone( aCall, KErrNone ); }
    // our hang-up, a failed dial, or the other side
    void CallGone( const TPheCall& aCall, TInt aErr )
        {
        const TInt id = aCall.iId;
        TServerCall& s = iServer[id];
        TInt cause = iSimCause;                     // "BUSY" / "NO ANSWER", KErrNone = not said
        iSimCause = KErrNone;
#ifdef PHE_LTSY
        if ( iAt )
            {
            cause = iAt->TakeEndCause();
            if ( !iCalls.Count( TPheCall::EActive ) && !iCalls.Count( TPheCall::EHeld ) )
                iAt->VoiceRoute( EFalse );
            }
#endif
        if ( s.iStatus == RMobileCall::EStatusIdle )
            return;
        const TBool byUser = s.iHangUp;
        const TInt failed = cause ? cause : aErr ? aErr : KErrEtelNoCarrier;
        TInt reason = KErrGsmReleaseByUser;
        if ( s.iDial && !byUser )
            reason = failed;
        else if ( byUser && !s.iAnswer && s.iStatus == RMobileCall::EStatusRinging )
            reason = KErrGsmBusyUserRequest;        // a ringing call is rejected, any other one released
        EndCall( id, reason );
        if ( s.iDial && !byUser )
            CompleteCall( EEtelCallDial, id, failed );
        if ( s.iAnswer )
            CompleteCall( EEtelCallAnswer, id, KErrGeneral );
        if ( s.iHangUp )
            CompleteCall( EEtelCallHangUp, id, KErrNone );
        s.iDial = s.iAnswer = s.iHangUp = EFalse;
        RDebug::Printf( "[fakemodem] call %d released: %d", id, reason );
        }

    // ---- to the server
    void CompleteCall( TInt aIpc, TInt aId, TInt aErr )
        {
        CCallDataPackage pkg;
        pkg.SetCallIdAndMode( aId, RMobilePhone::EVoiceService );
        Complete( aIpc, &pkg, aErr );
        }
    // aReason: why the call ends (Disconnecting and Idle). The Common TSY takes an Idle without a reason for a fault: it completes a
    // pending dial or hang-up with KErrNotReady and leaves KErrGeneral as the call's exit code, which the Phone application shows as
    // "Not allowed".
    void CallStatus( TInt aId, RMobileCall::TMobileCallStatus aStatus, TInt aReason = KErrNone )
        {
        if ( aId > 0 && aId <= TPheCalls::KMax )
            iServer[aId].iStatus = aStatus;
        CCallDataPackage pkg;
        pkg.SetCallIdAndMode( aId, RMobilePhone::EVoiceService );
        pkg.PackData( &aStatus );
        Complete( EMobileCallNotifyMobileCallStatusChange, &pkg, aReason );
        }
    void EndCall( TInt aId, TInt aReason )
        {
        CallStatus( aId, RMobileCall::EStatusDisconnecting, aReason );
        CallStatus( aId, RMobileCall::EStatusIdle, aReason );
        }
    void CallInfo( TInt aIpc, const TPheCall& aCall )
        {
        const TBool international = aCall.iMt || ( aCall.iNumber.Length() && aCall.iNumber[0] == '+' );
        RMobileCall::TMobileCallInfoV1 info;
        info.iValid = RMobileCall::KCallId | RMobileCall::KCallRemoteParty;
        info.iService = RMobilePhone::EVoiceService;
        info.iStatus = iServer[aCall.iId].iStatus;
        info.iCallId = aCall.iId;
        info.iEmergency = iServer[aCall.iId].iEmergency;
        info.iRemoteParty.iRemoteIdStatus = RMobileCall::ERemoteIdentityAvailable;
        info.iRemoteParty.iDirection = aCall.iMt ? RMobileCall::EMobileTerminated : RMobileCall::EMobileOriginated;
        info.iRemoteParty.iRemoteNumber.iTelNumber.Copy( aCall.iNumber );
        info.iRemoteParty.iRemoteNumber.iTypeOfNumber = international ? RMobilePhone::EInternationalNumber : RMobilePhone::EUnknownNumber;
        info.iRemoteParty.iRemoteNumber.iNumberPlan = RMobilePhone::EIsdnNumberPlan;
        if ( !aCall.iMt )
            {
            info.iValid |= RMobileCall::KCallDialledParty;
            info.iDialledParty = info.iRemoteParty.iRemoteNumber;
            }
        CCallDataPackage pkg;
        pkg.SetCallIdAndMode( aCall.iId, RMobilePhone::EVoiceService );
        pkg.PackData( &info );
        Complete( aIpc, &pkg );
        }

    // ---- the simulated network
    void SimList()
        {
        iSimCalls.List( iCalls );
        PheCallsListed();
        }
    void DoDialProgress( TInt aStep, TInt aId )
        {
        const TPheCall* c = iCalls.Find( aId );
        if ( !c || ( c->iState != TPheCall::EDialling && c->iState != TPheCall::EAlerting ) )
            return;                                 // given up meanwhile
        const TPtrC8 end( c->iNumber.Right( Min( 4, c->iNumber.Length() ) ) );
        if ( aStep == 0 )
            {
            iSimCalls.Alert();
            Post( EFmDialProgress, 15, 1, aId );    // answered after 1.5 s
            }
        else if ( end == _L8( "0017" ) || end == _L8( "0018" ) )
            {
            // two numbers that never answer: cause 17 (busy) and 19 (no answer) of 3GPP TS 24.008
            iSimCause = end == _L8( "0017" ) ? KErrGsmCCUserBusy : KErrGsmCCUserAlertingNoAnswer;
            RDebug::Printf( "[fakemodem] call %d not answered: %d", aId, iSimCause );
            iSimCalls.OtherSideEnds( c->iIndex );
            }
        else
            iSimCalls.AllAnswer();
        SimList();
        }
    void SimRing( const TDesC& aNumber )
        {
        if ( iCalls.Count( TPheCall::EIncoming ) || iCalls.Count( TPheCall::EWaiting ) )
            return;                                 // the network says "busy" to a second one
        TBuf8<TPheCall::KNumber> number;
        number.Copy( aNumber.Left( TPheCall::KNumber ) );
        iSimCalls.Ring( number );
        SimList();
        }
    void SimOtherSideEnds()                         // the active call first, then whichever there is
        {
        static const TInt KOrder[] = { TPheCall::EActive, TPheCall::EAlerting, TPheCall::EDialling, TPheCall::EWaiting, TPheCall::EIncoming, TPheCall::EHeld };
        for ( TUint i = 0; i < sizeof( KOrder ) / sizeof( KOrder[0] ); i++ )
            {
            const TPheCall* c = iCalls.First( KOrder[i] );
            if ( !c )
                continue;
            RDebug::Printf( "[fakemodem] call %d ended by the other side", c->iId );
            iSimCalls.OtherSideEnds( c->iIndex );
            SimList();
            return;
            }
        }
    // ---- keys pressed during a call (pheltsy_tones.h). They are never logged
    enum { KTones = 256 };                              // CMmDtmfTsy's own buffer for the rest of a string has this size, and its type
    TInt StartTone( const CMmDataPackage* aPackage )    // one key; nothing is completed. The length is the network's own
        {
        TChar* key = NULL;
        if ( aPackage )
            aPackage->UnPackData( &key );
        const TInt tone = key ? TPheTones::Tone( (TInt)(TUint)*key ) : 0;
        if ( !tone )
            return KErrArgument;
        if ( !iCalls.Count( TPheCall::EActive ) )
            return KErrEtelCallNotActive;
#ifdef PHE_LTSY
        if ( iAt )
            return iAt->SendTone( tone );
#endif
        RDebug::Printf( "[fakemodem] a key in the call" );
        return KErrNone;
        }
    TInt StartTones( const CMmDataPackage* aPackage )
        {
        TDesC* text = NULL;
        if ( aPackage )
            aPackage->UnPackData( &text );
        if ( !text || text->Length() > KTones )
            return KErrArgument;
        iTones.Copy( *text );
        iTonesAt = 0;
        Post( EFmTones, 1, ++iTonesTurn );
        return KErrNone;
        }
    TInt ContinueTones()                                // after EWait; nothing is completed
        {
        Post( EFmTones, 1, ++iTonesTurn );
        return KErrNone;
        }
    void CancelTones()
        {
        ++iTonesTurn;
        iTones.Zero();
        Post( EFmComplete, 1, EMobilePhoneSendDTMFTonesCancel, KErrNone );
        }
    void DoTones( TInt aTurn )
        {
        if ( aTurn != iTonesTurn )
            return;
        TBuf8<TPheTones::KRun> run;
        const TPheTones::TPart part = TPheTones::Next( iTones, iTonesAt, run );
        TInt r = KErrNone;
        if ( part != TPheTones::EEnd && !iCalls.Count( TPheCall::EActive ) )
            r = KErrEtelCallNotActive;
        else if ( part == TPheTones::EPause )
            {
            Post( EFmTones, 30, aTurn );
            return;
            }
        else if ( part == TPheTones::EWait )
            {
            TBuf<KTones> rest( iTones.Mid( iTonesAt ) );
            CMmDataPackage pkg;
            pkg.PackData( &rest );
            Complete( EMobilePhoneNotifyStopInDTMFString, &pkg );
            return;                                     // ContinueTones or CancelTones
            }
        else if ( part == TPheTones::ETones )
            {
            iTonesRun = run.Length();
#ifdef PHE_LTSY
            if ( iAt )
                r = iAt->SendTones( run );
            else
#endif
                {
                RDebug::Printf( "[fakemodem] %d keys in the call", iTonesRun );
                PheTonesSent( KErrNone );
                }
            if ( r == KErrNone )
                return;                                 // PheTonesSent
            }
        Complete( EMobilePhoneSendDTMFTones, r );
        }
    void PheTonesSent( TInt aErr )
        {
        if ( !iTones.Length() )
            return;                                     // given up
        if ( aErr == KErrNone )
            Post( EFmTones, 2 * iTonesRun, iTonesTurn );    // 200 ms a key, before the pause or the next ones
        else
            {
            ++iTonesTurn;
            Complete( EMobilePhoneSendDTMFTones, aErr );
            }
        }
    TInt iTonesRun;
    // ---- end of the calls
    // ---- service codes (USSD, *100#): the phone server sends the text packed as it goes over the air
    TInt SendUssd( TInt aIpc, const CMmDataPackage* aPackage )
        {
        TDes8* octets = NULL;
        TDes8** at = NULL;                                                          // the attributes: a pointer to the pointer
        if ( !aPackage )
            return KErrArgument;
        aPackage->UnPackData( &octets, &at );
        if ( !octets || !at || !*at || (*at)->Length() < (TInt)sizeof( RMobileUssdMessaging::TMobileUssdAttributesV1 ) )
            return KErrArgument;
        const RMobileUssdMessaging::TMobileUssdAttributesV1& a = *reinterpret_cast<const RMobileUssdMessaging::TMobileUssdAttributesV1*>( (*at)->Ptr() );
        if ( ( a.iFlags & RMobileUssdMessaging::KUssdMessageType ) && a.iType == RMobileUssdMessaging::EUssdMOAcknowledgement )
            {
            PostComplete( aIpc, KErrNone );                                         // the modem has acknowledged the network's notice by itself
            return KErrNone;
            }
        if ( ( a.iFlags & RMobileUssdMessaging::KUssdMessageDcs ) && !TPheUssd::SevenBit( a.iDcs ) )
            return KErrNotSupported;
        TBuf8<TPheUssd::KSeptets> text;
        TPheUssd::Unpack( *octets, text );
        TInt r = KErrNone;
#ifdef PHE_LTSY
        if ( iAt )
            r = iAt->SendUssd( text );
        else
#endif
            {
            iSimUssd = text;
            PostComplete( aIpc, KErrNone );
            Post( EFmUssd, 10 );
            }
        if ( r == KErrNone )
            {
            iUssdIpc = aIpc;
            iUssdAsked = ETrue;
            }
        return r;
        }
    TInt EndUssd()
        {
#ifdef PHE_LTSY
        if ( iAt )
            return iAt->EndUssd();
#endif
        Post( EFmUssdReleased, 1 );
        return KErrNone;
        }
    // the network's text, or its refusal
    void PheUssd( TInt aState, const TDesC8& aOctets, TInt aDcs )
        {
        const TBool asked = iUssdAsked;
        iUssdAsked = aState == TPheUssd::EAnswerWanted;
        if ( aState == TPheUssd::ENotSupported || aState == TPheUssd::ENetworkTimeout )
            Complete( EMobileUssdMessagingReceiveMessage, aState == TPheUssd::ENetworkTimeout ? KErrTimedOut : KErrGsmSSFacilityNotSupported );
        else if ( aOctets.Length() || aState == TPheUssd::EAnswerWanted )
            {
            TBuf8<TPheUssd::KOctets> octets( aOctets );
            RMobileUssdMessaging::TMobileUssdAttributesV1 a;
            a.iFlags = RMobileUssdMessaging::KUssdDataFormat | RMobileUssdMessaging::KUssdMessageType | RMobileUssdMessaging::KUssdMessageDcs;
            a.iFormat = TPheUssd::SevenBit( aDcs ) ? RMobileUssdMessaging::EFormatPackedString : RMobileUssdMessaging::EFormatUnspecified;
            a.iType = aState == TPheUssd::EAnswerWanted ? RMobileUssdMessaging::EUssdMTRequest :
                asked ? RMobileUssdMessaging::EUssdMTReply : RMobileUssdMessaging::EUssdMTNotify;
            a.iDcs = (TUint8)aDcs;
            TDes8* data = &octets;
            CMmDataPackage pkg;
            pkg.PackData( data, &a );
            Complete( EMobileUssdMessagingReceiveMessage, &pkg );
            }
        if ( aState != TPheUssd::EAnswerWanted )
            Post( EFmUssdNetworkEnded, 10 );                                        // after the text is on the screen, or the phone server adds a "Done" to it
        }
    void DoUssdNetworkEnded()
        {
        RMobilePhone::TMobilePhoneSendSSRequestV3* none = NULL;
        RMobileUssdMessaging::TMobileUssdAttributesV1* noAttributes = NULL;
        CMmDataPackage pkg;
        pkg.PackData( none, noAttributes );
        Complete( EMobileUssdMessagingNotifyNetworkRelease, &pkg );
        }
    void UssdReleased()
        {
        iUssdAsked = EFalse;
        RMobilePhone::TMobilePhoneSendSSRequestV3 nothing;
        nothing.iOpCode = 0;
        CMmDataPackage pkg;
        pkg.PackData( &nothing );
        Complete( EMobileUssdMessagingSendRelease, &pkg );
        }
    // the simulated network: *100# has an answer, *111# asks back, everything else is unknown to it
    void DoUssd()
        {
        TInt state = TPheUssd::ENoAction;
        TPtrC8 text;
        if ( iSimUssd == _L8( "*100#" ) )
            text.Set( _L8( "Simulated network\nCredit: 12.34" ) );
        else if ( iSimUssd == _L8( "*111#" ) )
            {
            text.Set( _L8( "Simulated network\n1 Credit\n2 Number" ) );
            state = TPheUssd::EAnswerWanted;
            }
        else if ( iSimUssd == _L8( "1" ) )
            text.Set( _L8( "Credit: 12.34" ) );
        else if ( iSimUssd == _L8( "2" ) )
            text.Set( _L8( "This phone has no number" ) );
        else
            state = TPheUssd::ENotSupported;
        TBuf8<TPheUssd::KOctets> octets;
        TPheUssd::Pack( text, octets );
        PheUssd( state, octets, TPheUssd::KDcsDefault );
        }
    void SmsSubmitted( const TDesC8* aTpdu, const RMobileSmsMessaging::TMobileSmsSendAttributesV1* aAttributes )
        {
        iSmsSubmit.Zero();
        iSmsCentre.iTelNumber.Zero();
        if ( aAttributes && ( aAttributes->iFlags & RMobileSmsMessaging::KGsmServiceCentre ) )
            iSmsCentre = aAttributes->iGsmServiceCentre;
        if ( aTpdu )
            iSmsSubmit.Copy( aTpdu->Left( iSmsSubmit.MaxLength() ) );
        Post( EFmSmsSent, 1 );
        }
    void BootSoon() { Post( EFmBoot, 25 ); }
    void PostIdent( TBool aImsi ) { Post( EFmIdent, 2, aImsi ); }
    void PostReg() { Post( EFmReg, 3 ); }
    // SIM phonebook (CTSY CMmPhoneBookStoreTsy): the request carries the store name; keep it for the answer
    void PostPb( TFmEvent aEvent, const CMmDataPackage* aPkg )
        {
        TName name;
        static_cast<const CPhoneBookDataPackage*>( aPkg )->GetPhoneBookName( name );
        iPbSlot = ( iPbSlot + 1 ) % KPbSlots;
        iPbName[iPbSlot] = name;
        Post( aEvent, 1, iPbSlot );
        }
    void PostComplete( TInt aIpc, TInt aResult ) { Post( EFmComplete, 1, aIpc, aResult ); }
    void PostOperatorName() { Post( EFmOperatorName, 2 ); }
    void PostProviderName() { Post( EFmProviderName, 2 ); }
    // CTSY asks before every call of a program other than the Phone application, and refuses the call when it gets no
    // answer. An ordinary dial of a number the SIM card or the network adds to this list is still set up as an
    // emergency call by the modem.
    void PostNumberCheck( const TDesC& aNumber )
        {
        iCheckNumber.Copy( aNumber.Left( iCheckNumber.MaxLength() ) );
        Post( EFmNumberCheck, 1, IsEmergency( aNumber ) );
        }
    TBool IsEmergency( const TDesC& aNumber ) const
        {
        _LIT( KAlways, " 112 911 " );                               // 3GPP TS 22.101, 10.1.1: with every card
        _LIT( KNoCard, " 000 08 110 118 119 999 " );                // only without a SIM card
        TBuf<12> word;
        if ( aNumber.Length() == 0 || aNumber.Length() > 3 )
            return EFalse;
        word.Append( ' ' );
        word.Append( aNumber );
        word.Append( ' ' );
        if ( KAlways().Find( word ) >= 0 )
            return ETrue;
        TBool noCard = EFalse;
#ifdef PHE_LTSY
        noCard = iAt && iAt->Sim() == EPheSimAbsent;
#endif
        return noCard && KNoCard().Find( word ) >= 0;
        }

private:
    enum { KAlertPages = 32 };
    TBuf8<RMobileBroadcastMessaging::KBroadcastPageSize> iAlertPages[KAlertPages];
    TInt iAlertFirst, iAlertCount, iAlertSerial;
    TBool iAlertSeen;
    enum { KQueue = 24, KPbSlots = 16 };     // (a real SIM's phone book may be answered minutes later: its name must stay)
    TInt iPbUsed;
    TName iPbName[KPbSlots];
    TInt iPbSlot;
    CFakeModem( CMmMessageRouter* aRouter )
        : CPeriodic( CActive::EPriorityStandard ), iRouter( aRouter ), iMsgRef( 0 ), iBooted( EFalse ),
          iRingSeen( EFalse ), iSmsSeen( EFalse ), iPoll( 0 ), iPhonePwr( 0 ), iNetReports( 0 ), iPbSlot( 0 )
        {
        }
    void ConstructL()
        {
        CTimer::ConstructL();
        CActiveScheduler::Add( this );
#ifdef PHE_LTSY
        RDebug::Printf( "[pheltsy] CFakeModem::ConstructL (message manager %s)", Mgr() ? "attached" : "not yet attached" );
        TRAPD( atErr, iAt = CPheAt::NewL( *this ) );
        RDebug::Printf( "[pheltsy] AT engine -> %d (registration/network/signal from the EG25-G)", atErr );
#endif
        Start( KFmTick, KFmTick, TCallBack( Tick, this ) );
        }
    static TInt Tick( TAny* aThis )
        {
        static_cast<CFakeModem*>( aThis )->DoTick();
        return ETrue;
        }
    MmMessageManagerCallback* Mgr() { return iRouter->MessageManager(); }

    // ---- the completions (each is one modem answer / unsolicited event)
    void Complete( TInt aIpc, TInt aResult = KErrNone )
        {
        if ( Mgr() )
            Mgr()->Complete( aIpc, aResult );
        }
    void Complete( TInt aIpc, CMmDataPackage* aPackage, TInt aResult = KErrNone )
        {
        if ( Mgr() )
            Mgr()->Complete( aIpc, aPackage, aResult );
        }
    void DoBoot()
        {
        iBooted = ETrue;
        RDebug::Printf( "[fakemodem] boot: modem ready" );
        TRfStateInfo rf = ERfsStateInfoNormal;     // RF on: not in flight mode
        CMmDataPackage rfPkg;
        rfPkg.PackData( &rf );
        Complete( EMmTsyBootGetRFStatusIPC, &rfPkg );
        Complete( EMmTsyBootNotifySecurityReadyIPC );
        // CTSY now asks for the registration status, SIM status, SMS routing
        Complete( EMmTsyBootNotifyModemStatusReadyIPC );
        }
    // aSearching: the modem has just come up (RF on) and is looking for its network. CTSY (CMmPhoneGsmWcdmaExt::
    // CompleteNotifyNetworkRegistrationStatusChange) forgets the network information for every status but a registered one, and
    // completes a client's pending registration request only when the status CHANGES: RF on is "searching", then "registered on
    // the home network" (the test LTSYs of cellularsrv/.../common_tsy/test do the same), and the network is announced once registered.
    void DoReg( TBool aSearching = EFalse )
        {
        RMobilePhone::TMobilePhoneRegistrationStatus reg = aSearching ? RMobilePhone::ENotRegisteredSearching : RMobilePhone::ERegisteredOnHomeNetwork;
#ifdef PHE_LTSY
        if ( iAt ) reg = iAt->Net().iReg;   // pheltsy: AT+CREG
#endif
        RMobilePhone::TMobilePhoneNetworkStatus nw = RMobilePhone::ENetworkStatusCurrent;
        CMmDataPackage pkg;
        pkg.PackData( &reg, &nw );
        Complete( EMobilePhoneNotifyNetworkRegistrationStatusChange, &pkg );
        Complete( EMobilePhoneGetNetworkRegistrationStatus );
        RDebug::Printf( aSearching ? "[fakemodem] searching for a network" : "[fakemodem] registered on the home network" );
        if ( !aSearching )
            Post( EFmNetwork, 2 );
        }
    void DoNetwork()
        {
        RMobilePhone::TMobilePhoneNetworkMode mode = RMobilePhone::ENetworkModeWcdma;
#ifdef PHE_LTSY
        if ( iAt ) mode = iAt->Net().iMode;
#endif
        CMmDataPackage m;
        m.PackData( &mode );
        Complete( EMobilePhoneNotifyModeChange, &m );

        if ( Simulated() )
            DoNetChoice( iSimManual );                          // (a real modem's mode comes through PheNetChoice)
        RMobilePhone::TMobilePhoneNetworkInfoV8 net;
        net.iMode = RMobilePhone::ENetworkModeWcdma;
        net.iStatus = RMobilePhone::ENetworkStatusCurrent;
        net.iBandInfo = RMobilePhone::EBandUnknown;
        net.iCountryCode.Copy( KFmMcc );
        net.iNetworkId.Copy( KFmMnc );
        net.iDisplayTag.Copy( KFmOperatorLong );
        net.iShortName.Copy( KFmOperatorShort );
        net.iLongName.Copy( KFmOperatorLong );
        net.iAccess = RMobilePhone::ENetworkAccessUtran;
#ifdef PHE_LTSY
        if ( iAt )                         // pheltsy: AT+COPS (numeric + long name)
            {
            const TPheNet& a = iAt->Net();
            net.iMode = a.iMode; net.iAccess = a.iAccess;
            net.iCountryCode.Copy( a.iMcc ); net.iNetworkId.Copy( a.iMnc );
            net.iDisplayTag.Copy( a.iName ); net.iShortName.Copy( a.iName.Left( net.iShortName.MaxLength() ) ); net.iLongName.Copy( a.iName );
            }
#endif
        net.iHsdpaAvailableIndicator = EFalse;
        net.iEgprsAvailableIndicator = EFalse;
        net.iHsupaAvailableIndicator = EFalse;
        RMobilePhone::TMobilePhoneLocationAreaV1 area;
        area.iAreaKnown = ETrue;
        area.iLocationAreaCode = 0x1234;
        // each later report is from the next cell (cell reselection): CTSY completes a client's pending "network changed" request only when
        // what it reports differs from what it held, and an identical repeat would reach nobody
        area.iCellId = 0x00ABCD + ( iNetReports++ & 3 );
#ifdef PHE_LTSY
        if ( iAt ) { area.iAreaKnown = iAt->Net().iLac > 0; area.iLocationAreaCode = iAt->Net().iLac; area.iCellId = iAt->Net().iCellId; }
#endif
        CMmDataPackage n;
        n.PackData( &net, &area );
        Complete( EMobilePhoneNotifyCurrentNetworkChange, &n );

        TInt8 bars = KFmSignalBars;
        TInt32 rssi = KFmSignalRssi;
#ifdef PHE_LTSY
        if ( iAt ) { bars = (TInt8)iAt->Net().iBars; rssi = iAt->Net().iRssiDbm; }   // pheltsy: AT+CSQ
#endif
        CMmDataPackage s;
        s.PackData( &bars, &rssi );
        Complete( EMobilePhoneNotifySignalStrengthChange, &s );
        RDebug::Print( _L("[fakemodem] network '%S', signal %d of 7 bars"), &KFmOperatorLong, (TInt)bars );
        }
    void DoIdent( TBool aImsi, TInt aTries = 0 )
        {
#ifdef PHE_LTSY
        if ( iAt && !( aImsi ? iAt->Imsi() : iAt->Imei() ).Length() )
            {
            // the AT engine is live but has not read the value yet (AT+CGSN after the modem answers, AT+CIMI once the SIM is
            // usable): the scripted one would be a false answer, and CTSY keeps what it is first given. Ask again every second
            // (up to a minute) while it may still come; an empty slot (IMSI) or no answer by then is KErrNotFound.
            const TInt ipc = aImsi ? EMobilePhoneGetSubscriberId : EMobilePhoneGetPhoneId;
            // A locked card gives its IMSI only after the code: waiting for it held the start-up list, and the splash screen, for a minute.
            const TBool mayCome = aImsi ? ( iAt->Sim() == EPheSimUnknown || iAt->Sim() == EPheSimReady ) : ETrue;
            if ( mayCome && aTries < 60 )
                {
                Post( EFmIdent, 10, aImsi, aTries + 1 );
                return;
                }
            // CTSY's router unpacks the identity unconditionally (CMmMessageRouterProxy: aDataPackage->UnPackData( imsi ) for
            // GetSubscriberId, the IMEI for GetPhoneId): an error completion WITHOUT a package dereferenced NULL inside the comms
            // process and faulted the phone ~75 s after boot (the 60 retries above) -- complete with an empty identity instead
            TBuf8<KTmpPckgSize> none;
            CMmDataPackage nopkg;
            nopkg.PackData( &none );
            Complete( ipc, &nopkg, KErrNotFound );
            return;
            }
#endif
        TBuf8<KTmpPckgSize> id;
        id.Copy( aImsi ? KFmImsi() : KFmImei() );
#ifdef PHE_LTSY
        if ( iAt && ( aImsi ? iAt->Imsi() : iAt->Imei() ).Length() )   // pheltsy: AT+CIMI / AT+CGSN
            id.Copy( ( aImsi ? iAt->Imsi() : iAt->Imei() ).Left( KTmpPckgSize ) );
#endif
        CMmDataPackage pkg;
        pkg.PackData( &id );
        Complete( aImsi ? EMobilePhoneGetSubscriberId : EMobilePhoneGetPhoneId, &pkg );
        }
    void DoOperatorName()
        {
        RMmCustomAPI::TOperatorNameInfo info;
        info.iType = RMmCustomAPI::EOperatorNameFlexiblePlmn;
        info.iName.Copy( KFmOperatorLong );
#ifdef PHE_LTSY
        if ( iAt )                                  // pheltsy: AT+COPS long name (empty = no operator)
            info.iName.Copy( iAt->Net().iName.Left( info.iName.MaxLength() ) );
#endif
        CMmDataPackage pkg;
        pkg.PackData( &info );
        Complete( ECustomGetOperatorNameIPC, &pkg );
        }
    void DoProviderName()
        {
        TBuf<RMobilePhone::KMaxMobileNameSize> name( KFmOperatorLong );
#ifdef PHE_LTSY
        if ( iAt )                                  // pheltsy: the SIM's SPN (AT+QSPN), else the network name
            name.Copy( iAt->Net().iSpn.Length() ? iAt->Net().iSpn : iAt->Net().iName );
#endif
        TDes* namePtr = &name;
        CMmDataPackage pkg;
        pkg.PackData( &namePtr );
        Complete( ECustomGetNetworkProviderNameIPC, &pkg );
        }
    void DoNumberCheck( TBool aEmergency )
        {
        RMmCustomAPI::TMobileTelNumber* number = aEmergency ? &iCheckNumber : NULL;     // none = an ordinary number
        CMmDataPackage pkg;
        pkg.PackData( &number );
        Complete( ECustomCheckEmergencyNumberIPC, &pkg );
        }
    void DoSmsSent()
        {
#ifdef PHE_LTSY
        if ( iAt )                                  // pheltsy: AT+CMGS in PDU mode; completed from PheSmsSent
            {
            const TInt r = iAt->SendSms( iSmsSubmit, iSmsCentre.iTelNumber == KFmSmsc ? KNullDesC() : iSmsCentre.iTelNumber,
                iSmsCentre.iTypeOfNumber == RMobilePhone::EInternationalNumber );   // (KFmSmsc: the simulated card's, kept by a system that once ran without a modem)
            if ( r != KErrNone )
                PheSmsSent( r, 0 );
            return;
            }
#endif
        TInt16 ref = ++iMsgRef;
        TBuf8<RMobileSmsMessaging::KGsmTpduSize> report;       // no submit report
        CMmDataPackage pkg;
        pkg.PackData( &ref, &report );
        Complete( EMobileSmsMessagingSendMessage, &pkg );
        RDebug::Printf( "[fakemodem] SMS submitted, ref %d (%d byte TPDU) -> looped back", (TInt)ref, iSmsSubmit.Length() );
        // loop it back as a delivery: the submit's DA becomes the OA, same PID/DCS/UDL/UD
        BuildDeliverFromSubmit();
        Post( EFmSmsDeliver, 20 );
        }
    void BuildDeliverFromSubmit()
        {
        iSms.iSmsMsg.Zero();
        if ( iSmsSubmit.Length() < 8 )
            return;
        TUint8 first = iSmsSubmit[0];
        TInt p = 2;                                             // skip first octet + MR
        TInt daLen = iSmsSubmit[p];                             // digits
        TInt daBytes = 2 + ( daLen + 1 ) / 2;                   // len + TON + digits
        if ( p + daBytes + 2 >= iSmsSubmit.Length() )
            return;
        iSms.iSmsMsg.Append( 0x04 );                            // SMS-DELIVER, no more messages
        iSms.iSmsMsg.Append( iSmsSubmit.Mid( p, daBytes ) );    // OA
        p += daBytes;
        iSms.iSmsMsg.Append( iSmsSubmit[p] );                   // PID
        iSms.iSmsMsg.Append( iSmsSubmit[p + 1] );               // DCS
        p += 2;
        TInt vpf = ( first >> 3 ) & 3;                          // validity period: none / 1 / 7 octets
        p += ( vpf == 2 ) ? 1 : ( vpf == 1 || vpf == 3 ) ? 7 : 0;
        static const TUint8 scts[7] = { 0x62, 0x01, 0x61, 0x21, 0x30, 0x00, 0x00 };    // 2026-10-16 12:03:00
        iSms.iSmsMsg.Append( scts, 7 );
        if ( p < iSmsSubmit.Length() )
            iSms.iSmsMsg.Append( iSmsSubmit.Mid( p ) );         // UDL + UD
        FillSmsCommon();
        }
    // an SMS made from text (plain 7-bit packing, ASCII only)
    void BuildDeliverFromText( const TDesC& aText )
        {
        iSms.iSmsMsg.Zero();
        iSms.iSmsMsg.Append( 0x04 );
        iSms.iSmsMsg.Append( 0x0C );                            // OA: 12 digits
        iSms.iSmsMsg.Append( 0x91 );                            // international
        static const TUint8 oa[6] = { 0x53, 0x48, 0x01, 0x21, 0x11, 0x21 };
        iSms.iSmsMsg.Append( oa, 6 );
        iSms.iSmsMsg.Append( 0x00 );                            // PID
        iSms.iSmsMsg.Append( 0x00 );                            // DCS: GSM 7-bit
        static const TUint8 scts[7] = { 0x62, 0x01, 0x61, 0x21, 0x30, 0x00, 0x00 };
        iSms.iSmsMsg.Append( scts, 7 );
        TInt n = aText.Length() > 140 ? 140 : aText.Length();
        iSms.iSmsMsg.Append( (TUint8)n );                       // UDL in septets
        TUint32 acc = 0;
        TInt bits = 0;
        for ( TInt i = 0; i < n; i++ )
            {
            acc |= ( (TUint32)( aText[i] & 0x7F ) ) << bits;
            bits += 7;
            while ( bits >= 8 )
                {
                iSms.iSmsMsg.Append( (TUint8)( acc & 0xFF ) );
                acc >>= 8;
                bits -= 8;
                }
            }
        if ( bits > 0 )
            iSms.iSmsMsg.Append( (TUint8)( acc & 0xFF ) );
        FillSmsCommon();
        }
    void FillSmsCommon()
        {
        iSms.iServiceCentre.Copy( KFmSmsc );
        iSms.iMobileScTON = RMobilePhone::EInternationalNumber;
        iSms.iMobileScNPI = RMobilePhone::EIsdnNumberPlan;
        iSms.iMessageStatus = 0;
        iSms.iLocation = 0;
        iSms.iDeleteAfterClientAck = ETrue;
        iSms.iSmsClass2 = EFalse;
        }
    // the SIM's EFsmsp: one parameter set holding the service centre. ncnlist (CMsgSimOperation -> ReadSimParamsL -> the SMS stack ->
    // RMobileSmsMessaging::GetSmspList) copies it into the SMS service settings; without one, sending asks for a service centre number
    // the card: a USIM whose PIN1 is the active PIN (CTSY: EMmTsySimGetICCType -> EMmTsySecurityGetSimActivePinStateIPC -> the lock-info query,
    // which the handler answers "unlocked, disabled")
    void DoIccType()
        {
        TInt icc = 1;                                           // CMmPhoneGsmWcdmaExt::EICCTypeSim3G
        CMmDataPackage pkg;
        pkg.PackData( &icc );
        Complete( EMmTsySimGetICCType, &pkg );
        RDebug::Printf( "[fakemodem] SIM: USIM card" );
        }
    // ---- the network mode. 0 = nobody has said yet: all networks
    TUint32 iNetModeCaps;
    void AnswerNetMode()
        {
        TUint32 caps = iNetModeCaps ? iNetModeCaps : (TUint32)RMmCustomAPI::KCapsNetworkModeDual;
        CMmDataPackage pkg;
        pkg.PackData( &caps );
        Complete( ECustomGetCurrentSystemNetworkModesIPC, &pkg );
        }

    // ---- the phone's lock code (pheltsy_lock.h), in the telephony server's private folder
    TPheLock* iLock;
    TInt iLockWaits;                       // EFmLockWait events under way: only the last one counts
    static void LockFile( TDes& aName ) { aName.Copy( _L( "c:\\private\\101f7989\\phorepoc\\lock.dat" ) ); }
    TInt PheLockHash( const TDesC8& aIn, TDes8& aOut )
        {
        CSHA2* sha = NULL;
        TRAPD( r, sha = CSHA2::NewL( E256Bit ) );
        if ( r == KErrNone )
            aOut.Copy( sha->Final( aIn ) );
        delete sha;
        return r;
        }
    TUint PheLockRandom() { return (TUint)Math::Random(); }
    void PheLockWait()
        {
        ++iLockWaits;
        Post( EFmLockWait, 3000 );
        }
    void PheLockSave( const TDesC8& aData )
        {
        // a new file beside the old one, then in its place: a phone that loses its power meanwhile keeps one of the two
        TFileName name;
        LockFile( name );
        TFileName fresh( name );
        fresh.Append( _L( ".new" ) );
        RFs fs;
        TInt r = fs.Connect();
        if ( r == KErrNone )
            {
            fs.MkDirAll( name );
            RFile f;
            r = f.Replace( fs, fresh, EFileWrite );
            if ( r == KErrNone )
                {
                r = f.Write( aData );
                if ( r == KErrNone )
                    r = f.Flush();
                f.Close();
                }
            if ( r == KErrNone )
                r = fs.Replace( fresh, name );
            fs.Close();
            }
        RDebug::Printf( "[lock] saved: %d", r );
        }
    // NULL = no memory
    TPheLock* Lock()
        {
        if ( iLock )
            return iLock;
        iLock = new TPheLock( *this );
        if ( !iLock )
            return NULL;
        TFileName name;
        LockFile( name );
        TBuf8<TPheLock::KBytes + 1> d;
        RFs fs;
        TInt r = fs.Connect();
        if ( r == KErrNone )
            {
            RFile f;
            r = f.Open( fs, name, EFileRead | EFileShareReadersOnly );
            if ( r == KErrNone )
                {
                r = f.Read( d );
                f.Close();
                }
            fs.Close();
            }
        if ( r == KErrNone )
            iLock->Load( d );
        RDebug::Printf( "[lock] read: %d, lock code asked for: %d", r, iLock->On() );
        return iLock;
        }
    TInt iLockIpc;                         // the request about the SIM's PIN query under way at the modem
    RMobilePhone::TMobilePhoneLockSetting iLockWanted;
    // aShut: SSM's DeviceSecurityCheck asks for the code at the start only when the status is "locked"
    void LockAnswer( TInt aIpc, TBool aOn, TInt aErr, TBool aShut = EFalse )
        {
        RMobilePhone::TMobilePhoneLockStatus status = aShut ? RMobilePhone::EStatusLocked : RMobilePhone::EStatusUnlocked;
        RMobilePhone::TMobilePhoneLockSetting setting = aOn ? RMobilePhone::ELockSetEnabled : RMobilePhone::ELockSetDisabled;
        CMmDataPackage pkg;
        pkg.PackData( &status, &setting );                                          // (read by the server for an error too)
        Complete( aIpc, &pkg, aErr );
        }
    TInt LockInfo( RMobilePhone::TMobilePhoneLock aLock )
        {
        if ( aLock == RMobilePhone::ELockPhoneDevice )
            {
            TPheLock* const lock = Lock();
            Post( EFmLockInfo, 1, lock && lock->On(), lock && lock->Shut() );
            return KErrNone;
            }
#ifdef PHE_LTSY
        if ( iAt && aLock == RMobilePhone::ELockICC && !iLockIpc )
            {
            TBuf8<48> cmd;
            if ( CPheAt::SsBarring( _L8( "SC" ), CPheAt::ESsQuery, KNullDesC, 0, cmd ) == KErrNone && iAt->Ask( EMobilePhoneGetLockInfo, cmd ) == KErrNone )
                {
                iLockIpc = EMobilePhoneGetLockInfo;
                return KErrNone;
                }
            }
#endif
        Post( EFmLockInfo, 1, EFalse );
        return KErrNone;
        }
    // the server has asked the user for the code already
    TInt SetLock( RMobilePhone::TMobilePhoneLock aLock, RMobilePhone::TMobilePhoneLockSetting aSetting, const TDesC& aCode )
        {
        if ( aSetting != RMobilePhone::ELockSetEnabled && aSetting != RMobilePhone::ELockSetDisabled )
            return KErrNotSupported;
        const TBool on = aSetting == RMobilePhone::ELockSetEnabled;
        if ( aLock == RMobilePhone::ELockPhoneDevice )
            {
            TPheLock* const lock = Lock();
            const TInt r = lock ? lock->SetOn( on, aCode ) : KErrNoMemory;
            if ( r == KErrNone )
                Post( EFmLockSet, 1, on );
            return r;
            }
#ifdef PHE_LTSY
        if ( iAt && aLock == RMobilePhone::ELockICC )
            {
            if ( iLockIpc )
                return KErrServerBusy;
            TBuf8<48> cmd;
            TInt r = CPheAt::SsBarring( _L8( "SC" ), on ? CPheAt::ESsOn : CPheAt::ESsOff, aCode, 0, cmd );
            if ( r == KErrNone )
                r = iAt->Ask( EMobilePhoneSetLockSetting, cmd );
            cmd.FillZ();
            if ( r == KErrNone )
                {
                iLockIpc = EMobilePhoneSetLockSetting;
                iLockWanted = aSetting;
                }
            return r;
            }
#endif
        return KErrNotSupported;
        }
    TInt DisableLock( const TDesC& aCode )
        {
        TPheLock* const lock = Lock();
        PostComplete( ECustomDisablePhoneLockIPC, lock ? lock->SetOn( EFalse, aCode ) : KErrNoMemory );
        return KErrNone;
        }
    TInt VerifyLock( const TDesC& aCode, TInt aIpc = EMobilePhoneVerifySecurityCode )
        {
        TPheLock* const lock = Lock();
        PostComplete( aIpc, lock ? lock->Verify( aCode ) : KErrNoMemory );
        return KErrNone;
        }
    TInt ChangeLock( const TDesC& aOld, const TDesC& aNew )
        {
        TPheLock* const lock = Lock();
        PostComplete( EMobilePhoneChangeSecurityCode, lock ? lock->Change( aOld, aNew ) : KErrNoMemory );
        return KErrNone;
        }

    // ---- the networks: search, choice, and who chooses
    TInt FindNetworks()
        {
#ifdef PHE_LTSY
        if ( iAt )
            return iAt->ScanNets();
#endif
        Post( EFmNets, 20 );
        return KErrNone;
        }
    // aIpc: EMobilePhoneSelectNetwork or EMobilePhoneSetNetworkSelectionSetting
    TInt SelectNetwork( TInt aIpc, TBool aManual, const TDesC& aCountry, const TDesC& aNetwork )
        {
        if ( iNetIpc )
            return KErrServerBusy;
        TBuf8<48> cmd;
        TInt r = TPheNets::Command( aManual, aCountry, aNetwork, cmd );
        if ( r != KErrNone )
            return r;
#ifdef PHE_LTSY
        if ( iAt )
            {
            r = iAt->SelectNet( cmd );
            if ( r == KErrNone )
                iNetIpc = aIpc;
            return r;
            }
#endif
        const TBool good = !aManual || ( aCountry == KFmMcc && aNetwork == KFmMnc );
        if ( good )
            iSimManual = aManual;
        iNetIpc = aIpc;
        Post( EFmNetSelect, 15, good ? KErrNone : KErrGsm0707OperationNotAllowed );
        return KErrNone;
        }
    void NetSelected( TInt aErr )
        {
        const TInt ipc = iNetIpc;
        iNetIpc = 0;
        if ( ipc )
            Complete( ipc, aErr );
        if ( Simulated() )
            DoNetChoice( iSimManual );
        }
    void DoNetChoice( TBool aManual )
        {
        RMobilePhone::TMobilePhoneNetworkSelectionV1 s;
        s.iMethod = aManual ? RMobilePhone::ENetworkSelectionManual : RMobilePhone::ENetworkSelectionAutomatic;
        CMmDataPackage pkg;
        pkg.PackData( &s );
        Complete( EMobilePhoneNotifyNetworkSelectionSettingChange, &pkg );
        }
    void DoNets()
        {
        RArray<TPheFoundNet> nets;
        TPheNets::Parse( _L8( "(2,\"Phorepoc Mobile\",\"Phorepoc\",\"00101\",7),(1,\"Phorepoc Mobile\",\"Phorepoc\",\"00101\",2),(3,\"Other Network\",\"Other\",\"00102\",0),,(0-4),(0-2)" ), nets );
        AnswerNets( nets, KErrNone );
        nets.Close();
        }
    void AnswerNets( const RArray<TPheFoundNet>& aNets, TInt aErr )
        {
        TInt r = aErr;
        if ( r == KErrNone )
            {
            TRAP( r, AnswerNetsL( aNets ) );
            }
        if ( r != KErrNone )
            Complete( EMobilePhoneGetDetectedNetworksV2Phase1, r );
        }
    void AnswerNetsL( const RArray<TPheFoundNet>& aNets )
        {
        CMobilePhoneNetworkListV2* list = CMobilePhoneNetworkListV2::NewL();
        CleanupStack::PushL( list );
        for ( TInt i = 0; i < aNets.Count(); ++i )
            {
            const TPheFoundNet& n = aNets[i];
            RMobilePhone::TMobilePhoneNetworkInfoV2 e;
            const TBool gsm = n.iAct == 0 || n.iAct == 1 || n.iAct == 3;
            e.iMode = gsm ? RMobilePhone::ENetworkModeGsm : RMobilePhone::ENetworkModeWcdma;
            e.iAccess = gsm ? RMobilePhone::ENetworkAccessGsm : RMobilePhone::ENetworkAccessUtran;
            e.iStatus = n.iStatus == TPheFoundNet::ECurrent ? RMobilePhone::ENetworkStatusCurrent : n.iStatus == TPheFoundNet::EAvailable ?
                RMobilePhone::ENetworkStatusAvailable : n.iStatus == TPheFoundNet::EForbidden ? RMobilePhone::ENetworkStatusForbidden : RMobilePhone::ENetworkStatusUnknown;
            e.iBandInfo = RMobilePhone::EBandUnknown;
            e.iCountryCode.Copy( n.iCode.Left( 3 ) );
            e.iNetworkId.Copy( n.iCode.Mid( 3 ) );
            const TPtrC8 name( n.iLong.Length() ? TPtrC8( n.iLong ) : n.iShort.Length() ? TPtrC8( n.iShort ) : TPtrC8( n.iCode ) );
            e.iLongName.Copy( name.Left( e.iLongName.MaxLength() ) );
            e.iDisplayTag.Copy( name.Left( e.iDisplayTag.MaxLength() ) );
            e.iShortName.Copy( n.iShort.Length() ? n.iShort.Left( e.iShortName.MaxLength() ) : name.Left( e.iShortName.MaxLength() ) );
            list->AddEntryL( e );
            }
        CMmDataPackage pkg;
        pkg.PackData( &list );
        Complete( EMobilePhoneGetDetectedNetworksV2Phase1, &pkg );
        CleanupStack::PopAndDestroy( list );
        }
#ifdef PHE_LTSY
    void PheNetsFound( TInt aErr ) { AnswerNets( iAt->FoundNets(), aErr ); }
    void PheNetSelected( TInt aErr ) { NetSelected( aErr ); }
    void PheNetChoice( TBool aManual ) { Post( EFmNetChoice, iBooted ? 1 : 30, aManual ); }
#endif
    TInt iNetIpc;                          // the choice under way
    TBool iSimManual;                      // the simulated modem's mode
    // numbers are shown both ways, and a call can hide its own
    void DoIdentity( TInt aService )
        {
        RMobilePhone::TMobilePhoneIdServiceStatus status = RMobilePhone::EIdServiceNotProvisioned;
        if ( aService == RMobilePhone::EIdServiceCallerRestriction )
            status = RMobilePhone::EIdServiceActiveDefaultAllowed;
        else if ( aService == RMobilePhone::EIdServiceCallerPresentation || aService == RMobilePhone::EIdServiceConnectedPresentation )
            status = RMobilePhone::EIdServiceActivePermanent;
        CMmDataPackage pkg;
        pkg.PackData( &status );
        Complete( EMobilePhoneGetIdentityServiceStatus, &pkg );
        }
    // The services of the card, as far as this module can use them: the phone book. Fixed dialling numbers, service numbers and own
    // numbers are not read from any card yet, so they are not in the list even when the card has them.
    // It has to be answered: CMmPhoneTsy::CacheServiceTablesL drops a refusal, and the contacts engine waits for the table for ever.
    void DoServices( TInt aTable )
        {
        RMobilePhone::TMobilePhoneServiceTableV1 table;
        table.iServices1To8 = aTable == RMobilePhone::EUSIMServiceTable ? RMobilePhone::KUstLocalPhBk : RMobilePhone::KSstADN;
        table.iServices9To16 = table.iServices17To24 = table.iServices25To32 = table.iServices33To40 = 0;
        table.iServices41To48 = table.iServices49To56 = 0;
        CMmDataPackage pkg;
        pkg.PackData( &table );
        Complete( EMobilePhoneGetServiceTable, &pkg );
        RDebug::Printf( "[fakemodem] SIM: service table %d answered", aTable );
        }
    void DoActivePin()
        {
        RMobilePhone::TMobilePhoneSecurityCode pin = RMobilePhone::ESecurityCodePin1;
        CMmDataPackage pkg;
        pkg.PackData( &pin );
        Complete( EMmTsySecurityGetSimActivePinStateIPC, &pkg );
        RDebug::Printf( "[fakemodem] SIM: active PIN = PIN1 (not required)" );
        }
    // ---- the SIM's phonebooks. Init answers the store sizes; the ADN cache is three contacts (the Contacts SIM store reads them
    // from CTSY's cache), or with a real modem the SIM's own; every other store is empty.
#ifdef PHE_LTSY
    // the modem still reads the phone book, or the SIM waits for its PIN: the same event comes again in a second. ETrue = later
    TBool PbLater( TFmEvent aEvent, TInt aSlot, TInt aTries, TInt& aResult )
        {
        aResult = iAt->PhoneBook();
        const TBool code = iAt->Sim() == EPheSimPin || iAt->Sim() == EPheSimPuk;
        if ( aResult != KErrNotReady || ( aTries >= 180 && !code ) )
            return EFalse;
        Post( aEvent, 10, aSlot, aTries + 1 );
        return ETrue;
        }
#endif
    void DoPbInit( TInt aSlot, TInt aTries )
        {
        CStorageInfoData info;
        TInt result = KErrNone;
        info.iADNNumOfEntries = 100;
        info.iADNTextLengthMax = 20;
        info.iADNNumberLengthMax = 20;
        info.iFDNNumOfEntries = 10;
        info.iFDNTextLengthMax = 20;
        info.iFDNNumberLengthMax = 20;
        info.iSDNNumOfEntries = 5;
        info.iSDNTextLengthMax = 20;
        info.iSDNNumberLengthMax = 20;
        info.iVMBXNumOfEntries = 1;
        info.iVMBXTextLengthMax = 20;
        info.iVMBXNumberLengthMax = 20;
        info.iMSISDNNumOfEntries = 1;
        info.iMSISDNTextLengthMax = 20;
        info.iMSISDNNumberLengthMax = 20;
        info.iMBDNNumOfEntries = 1;
        info.iMBDNTextLengthMax = 20;
        info.iMBDNNumberLengthMax = 20;
#ifdef PHE_LTSY
        if ( iAt && !iPbName[aSlot].CompareF( KETelIccAdnPhoneBook ) )      // pheltsy: AT+CPBR=?
            {
            if ( PbLater( EFmPbInit, aSlot, aTries, result ) )
                return;
            if ( result == KErrNone )
                {
                info.iADNNumOfEntries = iAt->PbPlaces();
                if ( iAt->PbNameLength() > 0 )
                    info.iADNTextLengthMax = iAt->PbNameLength();
                if ( iAt->PbNumberLength() > 0 )
                    info.iADNNumberLengthMax = iAt->PbNumberLength();
                }
            }
#else
        (void)aTries;
#endif
        CPhoneBookDataPackage pkg;
        pkg.SetPhoneBookName( iPbName[aSlot] );
        pkg.PackData( &info );
        Complete( EMmTsyPhoneBookStoreInitIPC, &pkg, result );
        RDebug::Print( _L("[fakemodem] SIM phonebook %S initialised: %d"), &iPbName[aSlot], result );
        }
    static void AddPbEntry( CArrayPtrSeg<CPhoneBookStoreEntry>* aList, TInt aLoc, const TDesC& aText, const TDesC& aNumber )
        {
        CPhoneBookStoreEntry* e = new( ELeave ) CPhoneBookStoreEntry();
        CleanupStack::PushL( e );
        e->ConstructL();
        e->iLocation = (TUint16)aLoc;
        e->iText = aText.AllocL();
        e->iNumber = aNumber.AllocL();
        aList->AppendL( e );
        CleanupStack::Pop( e );
        }
    void DoPbCache( TInt aSlot, TInt aTries )
        {
        TBool adn = !iPbName[aSlot].CompareF( KETelIccAdnPhoneBook );
        TInt result = adn ? KErrNone : KErrNotFound;
        TBool scripted = adn;
#ifdef PHE_LTSY
        if ( iAt && adn )
            {
            if ( PbLater( EFmPbCache, aSlot, aTries, result ) )
                return;
            scripted = EFalse;
            }
#else
        (void)aTries;
#endif
        CArrayPtrSeg<CPhoneBookStoreEntry>* list = new CArrayPtrSeg<CPhoneBookStoreEntry>( 16 );
        if ( !list )
            return;
#ifdef PHE_LTSY
        if ( iAt && adn && result == KErrNone )     // pheltsy: AT+CPBR, the SIM's own contacts (never logged)
            {
            const RArray<TPhePbEntry>& e = iAt->PbEntries();
            for ( TInt i = 0; i < e.Count(); i++ )
                TRAP_IGNORE( AddPbEntry( list, e[i].iPlace, e[i].iName, e[i].iNumber ) );
            iAt->ForgetPhoneBook();
            }
#endif
        if ( scripted )
            {
            TRAPD( e1, AddPbEntry( list, 1, _L("Phorepoc Support"), _L("+358401112233") ) );
            RDebug::Printf( "[fakemodem] pb entry 1 leave %d, count %d", e1, list->Count() );
            TRAP_IGNORE( AddPbEntry( list, 2, _L("Alice"), _L("+358407654321") ) );
            TRAP_IGNORE( AddPbEntry( list, 3, _L("Bob"), _L("0401234567") ) );
            }
        CPhoneBookDataPackage pkg;
        pkg.SetPhoneBookName( iPbName[aSlot] );
        pkg.PackData( &list );
        if ( adn )
            iPbUsed = list->Count();
        Complete( EMmTsyPhoneBookStoreCacheIPC, &pkg, result );
        RDebug::Print( _L("[fakemodem] SIM phonebook %S cached (%d entries): %d"), &iPbName[aSlot], list->Count(), result );
        list->ResetAndDestroy();
        delete list;
        }
    void DoPbInfo( TInt aSlot )
        {
        TInt used = iPbName[aSlot].CompareF( KETelIccAdnPhoneBook ) ? 0 : iPbUsed;
        CPhoneBookDataPackage pkg;
        pkg.SetPhoneBookName( iPbName[aSlot] );
        pkg.PackData( &used );
        Complete( EMmTsyPhoneBookStoreGetInfoIPC, &pkg );
        }
    void DoSmspList( TInt aTries = 0 )
        {
#ifdef PHE_LTSY
        if ( iAt && !iAt->SmscKnown() && aTries < 90 )
            {
            // the SIM's service centre comes from AT+CSCA? once the modem is up; the SMS stack asks at its first start, earlier.
            // Answering now would hand it the scripted number, which CTSY / the SMS settings then keep: ask again every second
            Post( EFmSmspList, 10, 0, aTries + 1 );
            return;
            }
#endif
        CArrayPtrFlat<TSmsParameters>* list = new CArrayPtrFlat<TSmsParameters>( 2 );
        if ( !list )
            return;
        TSmsParameters* p = new TSmsParameters;
        if ( p )
            {
            p->iLocationNumber = 1;
            p->iParameterIndicator = KServiceCentreAddress | KProtocolID | KDataCodingScheme | KValidityPeriod;
            p->iProtocolId = 0;
            p->iDataCodingScheme = 0;
            p->iValidityPeriod = 167;                          // 1 day (relative)
            p->iServiceCenterAddress.Copy( KFmSmsc );
#ifdef PHE_LTSY
            if ( iAt )                              // pheltsy: AT+CSCA? -- the SIM's number, none if the SIM has none (not the scripted one)
                {
                p->iServiceCenterAddress.Copy( iAt->Smsc() );
                if ( !iAt->Smsc().Length() )
                    p->iParameterIndicator &= ~KServiceCentreAddress;
                }
#endif
            p->iMobileScTON = RMobilePhone::EInternationalNumber;
            p->iMobileScNPI = RMobilePhone::EIsdnNumberPlan;
            p->iMobileDeTON = RMobilePhone::EUnknownNumber;
            p->iMobileDeNPI = RMobilePhone::EUnknownNumberingPlan;
            p->iAlphaTagPresent = ETrue;
            p->iAlphaTagData.Copy( _L("Phorepoc SMSC") );
            TRAPD( err, list->AppendL( p ) );
            if ( err != KErrNone )
                delete p;
            }
        CMmDataPackage pkg;
        pkg.PackData( list );                                  // UnPackData( &sets ) takes the pointer itself
        Complete( EMobileSmsMessagingGetSmspListPhase1, &pkg );   // CTSY moves the sets into its own list (and deletes them)
        list->ResetAndDestroy();
        delete list;
        RDebug::Print( _L("[fakemodem] SIM SMS parameters: service centre %S"), &KFmSmsc );
        }
    void DoSmsDeliver()
        {
        if ( iSms.iSmsMsg.Length() == 0 )
            return;
        TBool ind = EFalse;
        TSmsMsg* sms = &iSms;
        CMmDataPackage pkg;
        pkg.PackData( &ind, &sms );
        Complete( EMobileSmsMessagingReceiveMessage, &pkg );
        RDebug::Printf( "[fakemodem] SMS delivered (%d byte TPDU)", iSms.iSmsMsg.Length() );
        }
    // ---- official warnings (cell broadcast). The server drops a page that nobody waits for, and whoever reads them asks again after each: a message
    // of several pages is handed on one page at a time
    void ListenAlerts()
        {
#ifdef PHE_LTSY
        if ( iAt )
            {
            iAt->ListenAlerts();
            return;
            }
#endif
        PostComplete( EMobileBroadcastMessagingReceiveMessage, KErrNone );
        }
    void AlertPage( const TDesC8& aPage )
        {
        if ( iAlertCount == KAlertPages )               // (the network sends it again)
            return;
        iAlertPages[( iAlertFirst + iAlertCount ) % KAlertPages].Copy( aPage.Left( RMobileBroadcastMessaging::KBroadcastPageSize ) );
        if ( iAlertCount++ == 0 )
            Post( EFmAlertPage, 1 );
        }
    void DoAlertPage()
        {
        if ( !iAlertCount )
            return;
        TGsmCbsMsg msg;
        msg.iCbsMsg.Copy( iAlertPages[iAlertFirst] );
        iAlertFirst = ( iAlertFirst + 1 ) % KAlertPages;
        if ( --iAlertCount )
            Post( EFmAlertPage, 3 );
        CMmDataPackage pkg;
        pkg.PackData( &msg );
        Complete( EMmTsyGsmBroadcastNotifyMessageReceived, &pkg );
        }
    // the simulated network's warning: pages of 41 characters (16 bit), the whole message twice
    void SimAlert( const TDesC& aText )
        {
        TLex lex( aText );
        TInt id = 0;
        if ( lex.Val( id ) != KErrNone )
            return;
        lex.SkipSpace();
        const TPtrC text( lex.Remainder() );
        const TInt KOnPage = 41;
        const TInt pages = Max( 1, ( text.Length() + KOnPage - 1 ) / KOnPage );
        const TInt serial = 0x4000 | ( ++iAlertSerial & 0x3FF ) << 4;
        for ( TInt n = 0; n < 2 * pages; n++ )
            {
            const TInt p = n % pages;
            TBuf8<RMobileBroadcastMessaging::KBroadcastPageSize> page;
            page.Append( (TUint8)( serial >> 8 ) );
            page.Append( (TUint8)serial );
            page.Append( (TUint8)( id >> 8 ) );
            page.Append( (TUint8)id );
            page.Append( 0x48 );
            page.Append( (TUint8)( ( p + 1 ) << 4 | pages ) );
            for ( TInt i = p * KOnPage; i < ( p + 1 ) * KOnPage; i++ )
                {
                const TInt c = i < text.Length() ? text[i] : '\r';
                page.Append( (TUint8)( c >> 8 ) );
                page.Append( (TUint8)c );
                }
            AlertPage( page );
            }
        RDebug::Printf( "[fakemodem] warning on channel %d: %d pages, sent twice", id, pages );
        }
    // external stimuli: P&S keys (defined by phetelprobe; absent = nothing to do)
    void PollStimuli()
        {
        // The phone power (P&S KUidPhonePwr, set to ESAPhoneOn by SysAp once the start-up reached its Normal RF-on state): a modem that
        // comes out of "flight mode" registers again and reports its network. CTelephony answers every request with KErrAccessDenied
        // until the key is on, and a client that asked earlier (QtMobility's QSystemNetworkInfo, Orbit's home screen title) has only
        // a pending change notification: this is what completes it with the name.
        TInt pwr = 0;
        if ( RProperty::Get( TUid::Uid( 0x101f75b6 ), 0x100052C5, pwr ) == KErrNone )
            {
            if ( pwr == 1 && iPhonePwr != 1 && iBooted )
                {
                RDebug::Printf( "[fakemodem] phone power on: RF up, searching, then registering again" );
                Post( EFmReg, 2, 1 );       // searching ...
                Post( EFmReg, 25 );         // ... registered 2.5 s later, the network announced after it
                }
            iPhonePwr = pwr;
            }
        TBuf<32> num;
        if ( RProperty::Get( KFmPropCat, KFmPropRing, num ) == KErrNone )
            {
            if ( num.Length() > 0 && !iRingSeen && iBooted && Simulated() )
                {
                iRingSeen = ETrue;
                if ( num == _L( "end" ) )
                    SimOtherSideEnds();
                else
                    SimRing( num );
                }
            else if ( num.Length() == 0 )
                iRingSeen = EFalse;
            }
        TBuf<140> txt;
        if ( RProperty::Get( KFmPropCat, KFmPropSms, txt ) == KErrNone )
            {
            if ( txt.Length() > 0 && !iSmsSeen && iBooted )
                {
                iSmsSeen = ETrue;
                BuildDeliverFromText( txt );
                DoSmsDeliver();
                }
            else if ( txt.Length() == 0 )
                iSmsSeen = EFalse;
            }
        if ( RProperty::Get( KFmPropCat, KFmPropAlert, txt ) == KErrNone )
            {
            if ( txt.Length() > 0 && !iAlertSeen && iBooted )
                {
                iAlertSeen = ETrue;
                SimAlert( txt );
                }
            else if ( txt.Length() == 0 )
                iAlertSeen = EFalse;
            }
        // the scripted network is a WCDMA one: said once, as a real modem does when it registers
#ifdef PHE_LTSY
        const TBool scripted = !iAt;
#else
        const TBool scripted = ETrue;
#endif
        if ( scripted && iBooted && PheRadioAccess() == KPheAccessUnknown )
            {
            PheDefineRadioAccess();
            RProperty::Set( TUid::Uid( KPheRadioAccessCategory ), KPheRadioAccessKey, 2 );
            }
        if ( RProperty::Get( KFmPropCat, KFmPropAct, num ) == KErrNone && num.Length() > 0 )
            {
            TInt act = KPheAccessUnknown;
            if ( TLex( num ).Val( act ) == KErrNone && act != PheRadioAccess() )
                {
                PheDefineRadioAccess();
                const TInt r = RProperty::Set( TUid::Uid( KPheRadioAccessCategory ), KPheRadioAccessKey, act );
                RDebug::Printf( "[fakemodem] radio access technology %d: %d", act, r );
                }
            }
        }
    void DoTick()
        {
        if ( !Mgr() )
            return;
#ifdef PHE_LTSY
        if ( !iTickSeen )
            {
            iTickSeen = ETrue;
            RDebug::Printf( "[pheltsy] first tick with the message manager attached (AT engine %s)", iAt ? "present" : "absent" );
            }
        if ( iAt )
            iAt->Tick();
#endif
        if ( ++iPoll >= 10 )
            {
            iPoll = 0;
            PollStimuli();
            }
        for ( TInt i = 0; i < KQueue; i++ )
            {
            if ( iQueue[i].iEvent == EFmNone )
                continue;
            if ( --iQueue[i].iTicks > 0 )
                continue;
            TFmEvent ev = iQueue[i].iEvent;
            TInt arg = iQueue[i].iArg;
            TInt arg2 = iQueue[i].iArg2;
            iQueue[i].iEvent = EFmNone;
            switch ( ev )
                {
                case EFmBoot: DoBoot(); break;
                case EFmReg: DoReg( arg ); break;
                case EFmNetwork: DoNetwork(); break;
                case EFmIdent: DoIdent( arg, arg2 ); break;
                case EFmOperatorName: DoOperatorName(); break;
                case EFmProviderName: DoProviderName(); break;
                case EFmDial: DoDial( arg ); break;
                case EFmNumberCheck: DoNumberCheck( arg ); break;
                case EFmUssd: DoUssd(); break;
                case EFmUssdNetworkEnded: DoUssdNetworkEnded(); break;
                case EFmUssdReleased: UssdReleased(); break;
                case EFmDialProgress: DoDialProgress( arg, arg2 ); break;
                case EFmHangUp: DoHangUp( arg, arg2 ); break;
                case EFmAnswer: DoAnswer( arg ); break;
                case EFmCallRequest: DoCallRequest(); break;
                case EFmHoldWait: if ( iHoldWait && arg == iHoldTurn ) HoldWaitOver(); break;
                case EFmTones: DoTones( arg ); break;
                case EFmSmsSent: DoSmsSent(); break;
                case EFmSmsDeliver: DoSmsDeliver(); break;
                case EFmAlertPage: DoAlertPage(); break;
                case EFmSmspList: DoSmspList( arg2 ); break;
                case EFmIccType: DoIccType(); break;
                case EFmPbInit: DoPbInit( arg, arg2 ); break;
                case EFmPbCache: DoPbCache( arg, arg2 ); break;
                case EFmPbInfo: DoPbInfo( arg ); break;
                case EFmActivePin: DoActivePin(); break;
                case EFmServices: DoServices( arg ); break;
                case EFmLockInfo: LockAnswer( EMobilePhoneGetLockInfo, arg, KErrNone, arg2 ); break;
                case EFmLockSet: LockAnswer( EMobilePhoneSetLockSetting, arg, KErrNone ); break;
                case EFmLockWait: if ( --iLockWaits == 0 && iLock ) iLock->WaitOver(); break;
                case EFmNets: DoNets(); break;
                case EFmNetSelect: NetSelected( arg ); break;
                case EFmNetChoice: DoNetChoice( arg ); break;
                case EFmNetMode: AnswerNetMode(); break;
                case EFmIdentity: DoIdentity( arg ); break;
#ifdef PHE_LTSY
                case EFmSim: DoSim(); break;
                case EFmNitz: DoNitz(); break;
#endif
                case EFmComplete: Complete( arg, arg2 ); break;
                default: break;
                }
            }
        }

    CMmMessageRouter* iRouter;
    TFmQueued iQueue[KQueue];
    TPheCalls iCalls;
    TPheCallsSim iSimCalls;                             // the simulated modem's
    TServerCall iServer[TPheCalls::KMax + 1];           // by the number of the call
    TInt iCallIpc, iCallIpcId;                          // the open request about calls (hold, swap, conference), 0 = none
    TInt iCallIpcBefore, iCallIpcLists;
    TBool iCallSent;                                    // the modem has taken its command
    TBool iHoldWait;                                    // the server was told "held", the modem's command comes with the answer
    TInt iHoldTurn;
    TInt iSimCause;                                     // why the simulated call ends
    TBuf<KTones> iTones;                                // keys to send, from iTonesAt on
    TInt iTonesAt;
    TInt iTonesTurn;                                    // counts the strings: what belongs to an older one is dropped
    TInt iUssdIpc;                                      // which of the two send requests is open
    TBool iUssdAsked;                                   // the network's next text answers this phone
    TBuf8<TPheUssd::KSeptets> iSimUssd;                 // the code the simulated network got
    RMmCustomAPI::TMobileTelNumber iCheckNumber;        // the last number asked about
    TInt16 iMsgRef;
    TBool iBooted;
    TInt iPhonePwr;
    TInt iNetReports;
    TBool iRingSeen;
    TBool iSmsSeen;
    TInt iPoll;
    TBuf8<RMobileSmsMessaging::KGsmTpduSize> iSmsSubmit;
    RMobilePhone::TMobileAddress iSmsCentre;
    TSmsMsg iSms;
    };

// ======== MEMBER FUNCTIONS ========

CMmMockMessHandler::CMmMockMessHandler()
    {
    }

void CMmMockMessHandler::ConstructL( CMmMessageRouter* aMessageRouter )
    {
    iMessageRouter = aMessageRouter;

    if ( !iTimer )
        {
        // Phorepoc T1: the "timer" is the fake modem (a CPeriodic)
        CFakeModem* modem = CFakeModem::NewL( aMessageRouter );
        iTimer = modem;
        modem->BootSoon();
 OstTraceDef0(OST_TRACE_CATEGORY_DEBUG, TRACE_INTERNALS, CMMMOCKMESSHANDLER_CONSTRUCTL_1, "TSY: CMmMockMessHandler::ConstructL: timer created" );
        }
    }

CMmMockMessHandler* CMmMockMessHandler::NewL(
    CMmMessageRouter* aMessageRouter )
    {
    CMmMockMessHandler* self = new( ELeave ) CMmMockMessHandler();
    CleanupStack::PushL( self );
    self->ConstructL( aMessageRouter );
    CleanupStack::Pop();
    return self;
    }

CMmMockMessHandler::~CMmMockMessHandler()
    {
    delete iTimer;
    iTimer = NULL;
    }

// ---------------------------------------------------------------------------
// CMmMockMessHandler::ExtFuncL
// Handles stub requests
// (other items were commented in a header)
// ---------------------------------------------------------------------------
//
TInt CMmMockMessHandler::ExtFuncL(
    TInt aIpc,
    const CMmDataPackage* aDataPackage)
    {
OstTraceDef1(OST_TRACE_CATEGORY_DEBUG, TRACE_INTERNALS, CMMMOCKMESSHANDLER_EXTFUNCL_1, "TSY: CMmMockMessHandler::ExtFuncL. IPC: %d", aIpc );
    RDebug::Printf( "[fakemodem] request ipc %d", aIpc );

    // callback indicators
    TInt ret( KErrNotSupported );
    TBool complete( EFalse );
    CFakeModem* modem = static_cast<CFakeModem*>( iTimer );
    // the phone's own lock code never goes to a modem
    if ( modem && aDataPackage && ( aIpc == EMobilePhoneVerifySecurityCode || aIpc == EMobilePhoneChangeSecurityCode ) )
        {
        RMobilePhone::TMobilePhoneSecurityCode* type = NULL;
        TAny* codes = NULL;
        aDataPackage->UnPackData( &type, &codes );
        if ( type && codes && *type == RMobilePhone::ESecurityCodePhonePassword )
            {
            if ( aIpc == EMobilePhoneVerifySecurityCode )
                return modem->VerifyLock( static_cast<RMobilePhone::TCodeAndUnblockCode*>( codes )->iCode );
            const RMobilePhone::TMobilePhonePasswordChangeV1* c = static_cast<RMobilePhone::TMobilePhonePasswordChangeV1*>( codes );
            return modem->ChangeLock( c->iOldPassword, c->iNewPassword );
            }
        }
#ifdef PHE_LTSY
    if ( aIpc == EMobilePhoneGetSecurityCodeInfo && modem && modem->iAt && aDataPackage )
        {
        RMobilePhone::TMobilePhoneSecurityCode code;
        aDataPackage->UnPackData( code );
        return modem->AskTries( code );
        }
    // pheltsy: the PIN / PUK the S60 query collected goes to the SIM as AT+CPIN; answered from PheCodeResult
    if ( aIpc == EMobilePhoneVerifySecurityCode && modem && modem->iAt && aDataPackage )
        {
        RMobilePhone::TMobilePhoneSecurityCode* type = NULL;
        RMobilePhone::TCodeAndUnblockCode* codes = NULL;
        aDataPackage->UnPackData( &type, &codes );
        if ( type && codes && ( *type == RMobilePhone::ESecurityCodePin1 || *type == RMobilePhone::ESecurityCodePuk1 ) )
            {
            const TBool puk = *type == RMobilePhone::ESecurityCodePuk1;
            // ETel: for a PUK, iCode = the new PIN and iUnblockCode = the PUK
            return modem->iAt->EnterCode( codes->iCode, puk ? TPtrC( codes->iUnblockCode ) : TPtrC() );
            }
        return KErrNotSupported;
        }
    // pheltsy does not send these to the modem yet. The simulated modem below answers them with success; said about a real one
    // that would be untrue (a call "on hold" the other side still hears, a PIN that is still the old one)
    if ( modem && modem->iAt )
        {
        switch ( aIpc )
            {
            case EMobilePhoneGetWaitingStatusPhase1:
            case EMobilePhoneSetCallWaitingStatus:
            case EMobilePhoneGetCallForwardingStatusPhase1:
            case EMobilePhoneSetCallForwardingStatus:
            case EMobilePhoneGetBarringStatusPhase1:
            case EMobilePhoneSetCallBarringStatus:
            case EMobilePhoneSetSSPassword:
            case EMobilePhoneChangeSecurityCode:
            case EMobilePhoneGetIdentityServiceStatus:
            case ECustomSetSystemNetworkModeIPC:
                return modem->AskNetwork( aIpc, aDataPackage );
            case ECustomGetCurrentSystemNetworkModesIPC:
                // always answered: Settings takes whatever its variable holds when this fails
                if ( modem->AskNetwork( aIpc, aDataPackage ) != KErrNone )
                    modem->Post( EFmNetMode, 1 );
                return KErrNone;
            case EMobilePhoneSendNetworkServiceRequest:
                RDebug::Printf( "[pheltsy] request %d is not possible with this modem driver yet", aIpc );
                return KErrNotSupported;
            default:
                break;
            }
        }
#endif

    // datapackage for complete
    CMmDataPackage data;
    CMmDataPackage* package;
    package = NULL;
    TBuf8<KTmpPckgSize> temp;
    TUint8 routingActivated = 0x0;
    TInt mode( 0 );

    switch ( aIpc )
        {
        // return KErrNone without complete: NOTIFICATIONS only (they complete when something happens -- with no modem, never)
        // and their cancels
        case EMobileUssdMessagingSendMessage:
        case EMobileUssdMessagingSendMessageNoFdnCheck:
            ret = modem ? modem->SendUssd( aIpc, aDataPackage ) : KErrNotSupported;
            break;
        case EMobileUssdMessagingSendRelease:
            ret = modem ? modem->EndUssd() : KErrNotSupported;
            break;

        case EMobileBroadcastMessagingReceiveMessage:   // the pages themselves: EMmTsyGsmBroadcastNotifyMessageReceived
            if ( modem )
                modem->ListenAlerts();
            ret = KErrNone;
            break;

        case EMobileConferenceCallNotifyConferenceEvent:
        case EMobileConferenceCallNotifyCapsChangeCancel:
        case EMobileConferenceCallNotifyConferenceStatusChangeCancel:
        case EMobileConferenceCallNotifyConferenceEventCancel:
        case EMobileConferenceCallNotifyCapsChange:
        case EMmTsyONStoreNotifyStoreEventIPC:
        case EPacketNotifyDynamicCapsChange:
        case EPacketNotifyContextAdded:
        case EPacketNotifyStatusChange:
            ret = KErrNone;
            break;

        // Phorepoc hardening (2026-10-12): ONE-SHOT requests the mock used to accept and never
        // complete (its "return KErrNone without complete" group) -- every caller waited forever (the phonebook / SIM store,
        // call settings, SMS store). A phone with no modem and no SIM answers them at once: not supported. CTSY completes the
        // client with the error returned from ExtFuncL, so no data package is needed.
        case EMobilePhoneGetWaitingStatusPhase1:
        case EMobilePhoneGetALSLine:
        case EMobilePhoneGetCallForwardingStatusPhase1:
        case EMobilePhoneGetBarringStatusPhase1:
        case EMmTsyPhoneBookStoreWriteIPC:
        // (deleting used to be answered with success although the entry stayed on the card)
        case EMmTsyPhoneBookStoreDeleteIPC:
        case EMmTsyPhoneBookStoreDeleteAllIPC:
        case EMmTsyONStoreDeleteIPC:
        case EMmTsyONStoreReadIPC:
        case EMobilePhoneStoreGetInfo:
        case EMobileSmsMessagingAckSmsStored:
        case EMobileSmsMessagingNackSmsStored:
        case EMobilePhoneStoreDelete:
        case EMobilePhoneStoreDeleteAll:
        case EMobilePhoneStoreRead:
        case EMobilePhoneStoreWrite:
        case EMobileSmsMessagingGetMessageStoreInfo:
        case EMobilePhoneStoreReadAllPhase1:
        case EPacketContextAddPacketFilter:
            ret = KErrNotSupported;
            break;

        // the call life timer update (CTSY sends it while a call runs and at hang-up; fire-and-forget): KErrNotSupported
        // here made the Phone UI show "Not allowed" after End call (boot 883)
        case EMmTsyUpdateLifeTimeIPC:
            ret = KErrNone;
            break;

        // return KErrNone and complete
        case EMobilePhoneSetALSLine:
        case EMmTsyBootNotifySimStatusReadyIPC:
        case EMobilePhoneSetCallWaitingStatus:
        case EMobilePhoneSetCallForwardingStatus:
        case EMobilePhoneSetCallBarringStatus:
        case EMobilePhoneSendNetworkServiceRequest:
        case EMobilePhoneChangeSecurityCode:
        case EMobilePhoneAbortSecurityCode:
        case EMobilePhoneSetSSPassword:
        case EMobilePhoneSelectNetworkCancel:
        case EMobilePhoneGetDetectedNetworksCancel:
        case EMobileCallSetDynamicHscsdParams:
        case EMobileConferenceCallNotifyConferenceStatusChange:
        case EMmTsyONStoreWriteIPC:
        case EMmTsyONStoreStoreAllIPC:
        case EMmTsyONStoreDeleteAllIPC:
        case EMobileSmsMessagingStoreSmspList:
        case EMobileBroadcastMessagingReceiveMessageCancel:
        case EMobileSmsMessagingSetMoSmsBearer:
        case ECustomTerminateCallIPC:
        case ECustomNetWakeupIPC:
        case ECustomSetAlsBlockedIPC:
        case ECustomClearCallBlackListIPC:
        case ECustomResetNetServerIPC:
        case ECustomSimLockActivateIPC:
        case ECustomSimLockDeActivateIPC:
        case ECustomDeleteSimCbTopicIPC:
        case ECustomCheckSecurityCodeCancelIPC:
        case EPacketSetAttachMode:
        case EPacketSetDefaultContextParams:
            complete = ETrue;
            ret = KErrNone;
            break;

        // ---- Phorepoc T1: calls. The request is accepted here (KErrNone, no completion) and the fake modem answers
        // through its event queue: call info + Dialling + Connecting + Connected, then the Dial completion.
        case EEtelCallDial:
        case EMobileCallDialNoFdnCheck:
        case EMobileCallDialISV:
            {
            const CCallDataPackage* call = static_cast<const CCallDataPackage*>( aDataPackage );
            TInt callId( -1 );
            RMobilePhone::TMobileService callMode( RMobilePhone::EVoiceService );
            call->GetCallIdAndMode( callId, callMode );
            RMobileCall::TMobileCallInfoV1* info = NULL;
            TAny* params = NULL;
            // packed: ( call params, mobile call info ); the info's dialled party carries the number
            aDataPackage->UnPackData( &params, &info );
            if ( info )
                ret = modem->StartDial( info->iDialledParty.iTelNumber, EFalse, OwnNumber( static_cast<const TDesC8*>( params ) ) );
            else
                ret = modem->StartDial( _L("0") );
            }
            break;
        // an emergency call carries only its number; CTSY completes it from the call's status
        case EMobileCallDialEmergencyCall:
            {
            RMobileENStore::TEmergencyNumber* number = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &number );
            // none = the number that is valid in every GSM network (3GPP TS 22.101)
            ret = modem->StartDial( number && number->Length() ? TPtrC( *number ) : TPtrC( _L( "112" ) ), ETrue );
            }
            break;
        case ECustomGetCurrentSystemNetworkModesIPC:
            modem->Post( EFmNetMode, 1 );
            ret = KErrNone;
            break;
        case ECustomSetSystemNetworkModeIPC:
            {
            RMmCustomAPI::TNetworkModeCaps* caps = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &caps );
            ret = KErrArgument;
            if ( caps )
                {
                modem->iNetModeCaps = *caps;
                modem->PostComplete( aIpc, KErrNone );
                ret = KErrNone;
                }
            }
            break;
        case ECustomDisablePhoneLockIPC:
            {
            RMobilePhone::TMobilePassword* code = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &code );
            ret = code ? modem->DisableLock( *code ) : KErrArgument;
            }
            break;
        case ECustomCheckSecurityCodeIPC:
            {
            // the phone's own code can be compared; what the SIM card would say to its codes is not known here
            TUint8* which = NULL;
            RMobilePhone::TMobilePassword* code = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &which, &code );
            ret = which && code && *which == KSecCodeSecurity ? modem->VerifyLock( *code, ECustomCheckSecurityCodeIPC ) : KErrNotSupported;
            }
            break;
        case EMobilePhoneSetLockSetting:
            {
            TLockAndSetting* what = NULL;                   // (CMmPhoneGsmWcdmaExt::SetLockSettingL packs the two, and the code the user typed)
            RMobilePhone::TMobilePassword* code = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &what, &code );
            ret = what && what->iLock && what->iSetting ? modem->SetLock( *what->iLock, *what->iSetting, code ? TPtrC( *code ) : TPtrC() ) : KErrArgument;
            }
            break;
        case EMobilePhoneGetDetectedNetworksV2Phase1:
            ret = modem->FindNetworks();
            break;
        case EMobilePhoneSelectNetwork:
            {
            TBool* manual = NULL;
            RMobilePhone::TMobilePhoneNetworkManualSelection* net = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &manual, &net );
            ret = manual && ( net || !*manual ) ? modem->SelectNetwork( aIpc, *manual, net ? TPtrC( net->iCountry ) : TPtrC(), net ? TPtrC( net->iNetwork ) : TPtrC() ) :
                KErrArgument;
            }
            break;
        case EMobilePhoneSetNetworkSelectionSetting:       // ("the user chooses" needs a network: that is the request above)
            {
            RMobilePhone::TMobilePhoneNetworkSelectionV1* s = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &s );
            ret = s && s->iMethod == RMobilePhone::ENetworkSelectionAutomatic ? modem->SelectNetwork( aIpc, EFalse, KNullDesC, KNullDesC ) : KErrNotSupported;
            }
            break;
        case ECustomCheckEmergencyNumberIPC:
            {
            RMmCustomAPI::TEmerNumberCheckMode* mode = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &mode );
            ret = KErrArgument;
            if ( mode )
                {
                modem->PostNumberCheck( mode->iNumber );
                ret = KErrNone;
                }
            }
            break;
        case EEtelCallHangUp:
            modem->StartHangUp( aDataPackage );
            ret = KErrNone;
            break;
        case EEtelCallAnswer:
        case EMobileCallAnswerISV:
            modem->StartAnswer( aDataPackage );
            ret = KErrNone;
            break;
        case EMobileCallSwap:
        case EMobileCallHold:
        case EMobileCallResume:
        case EMobileCallGoOneToOne:
        case EMobileConferenceCallAddCall:
        case EMobileConferenceCallCreateConference:
        case EMobileConferenceCallSwap:
        case EMobileConferenceCallHangUp:
            ret = modem->StartCallRequest( aIpc, aDataPackage );
            break;
        case EMobileCallTransfer:
            ret = KErrNotSupported;
            break;
        case EMobilePhoneStartDTMFTone:
            ret = modem->StartTone( aDataPackage );
            break;
        case EMobilePhoneStopDTMFTone:                      // the tone has its own length; a completion would end an open string of keys
            ret = KErrNone;
            break;
        case EMobilePhoneSendDTMFTones:
            ret = modem->StartTones( aDataPackage );
            break;
        case EMobilePhoneContinueDTMFStringSending:
            ret = modem->ContinueTones();
            break;
        case EMobilePhoneSendDTMFTonesCancel:
            modem->CancelTones();
            ret = KErrNone;
            break;

        // ---- T1: SMS. SendMessage is packed as a TSendSmsDataAndAttributes; the fake modem completes it and loops
        // the message back as an incoming one.
        case EMobileSmsMessagingSendMessage:
        case EMobileSmsMessagingSendMessageNoFdnCheck:
            {
            TSendSmsDataAndAttributes* send = NULL;
            aDataPackage->UnPackData( &send );
            modem->SmsSubmitted( send ? send->iMsgData : NULL, send ? send->iAttributes : NULL );
            ret = KErrNone;
            }
            break;
        case EMobileSmsMessagingResumeSmsReception:
            complete = ETrue;
            ret = KErrNone;
            break;
        case EMmTsySimRefreshRegisterIPC:
            // registered for SIM refresh: without it a phonebook Read distrusts its cache and re-caches (and fails)
            complete = ETrue;
            ret = KErrNone;
            break;
        case EMmTsyPhoneBookStoreInitIPC:
            modem->PostPb( EFmPbInit, aDataPackage );
            ret = KErrNone;
            break;
        case EMmTsyPhoneBookStoreCacheIPC:
            modem->PostPb( EFmPbCache, aDataPackage );
            ret = KErrNone;
            break;
        case EMmTsyPhoneBookStoreGetInfoIPC:
            modem->PostPb( EFmPbInfo, aDataPackage );
            ret = KErrNone;
            break;
        case EMobilePhoneGetServiceTable:
            {
            RMobilePhone::TMobilePhoneServiceTable* table = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &table );
            modem->Post( EFmServices, 1, table ? *table : RMobilePhone::ESIMServiceTable );
            ret = KErrNone;
            break;
            }
        case EMmTsySimGetICCType:
            modem->Post( EFmIccType, 1 );
            ret = KErrNone;
            break;
        case EMmTsySecurityGetSimActivePinStateIPC:
            modem->Post( EFmActivePin, 1 );
            ret = KErrNone;
            break;
        case EMobileSmsMessagingGetSmspListPhase1:
            modem->Post( EFmSmspList, 1 );                   // answered from the queue (CTSY records the request handle after ExtFuncL)
            ret = KErrNone;
            break;

        // return KErrNotSupported and complete
        case EMobilePhoneGetIdentityServiceStatus:          // (the simulated network: numbers are shown, a call can hide its own)
            {
            RMobilePhone::TMobilePhoneIdService* service = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &service );
            modem->Post( EFmIdentity, 1, service ? *service : RMobilePhone::EIdServiceUnspecified );    // (CTSY keeps the request only after ExtFuncL)
            ret = KErrNone;
            }
            break;
        case ECustomStartSimCbTopicBrowsingIPC:
            ret = KErrNotSupported;
            complete = ETrue;
            break;

        // return KErrNotSupported
        case EMobilePhoneGetPhoneStoreInfo:
        case EMobilePhoneGetCipheringIndicatorStatus:
        case EMobilePhoneVerifySecurityCode:
        case EMobileCallActivateCCBS:
        case EMobilePhoneAcceptCCBSRecall:
        case EMobilePhoneClearBlacklist:
        case EMobileCallDeflect:
        case EMobileConferenceCallCreateConferenceCancel:
        case EMobileConferenceCallAddCallCancel:
        case EMobileConferenceCallSwapCancel:
        case EMobileConferenceCallHangUpCancel:
        case EMobileConferenceCallGetCaps:
        case EMobileConferenceCallEnumerateCalls:
        case EMmTsyENStoreReadAllPhase1IPC:
        case EMmTsyENStoreReadIPC:
        case EMmTsyENStoreGetInfoIPC:
        case EMmTsyONStoreGetInfoIPC:
        case EMmTsySmsSendSatMessage:
        case ECustomCheckAlsPpSupportIPC:
        case ECustomGetCipheringInfoIPC:
        case ECustomGetAlsBlockedIPC:
        case ECustomCheckTwoDigitDialSupportIPC:
        case ECustomReadSimFileIPC:
        case ECustomGetLifeTimeIPC:
        case ECustomSendAPDUReqIPC:
        case ECustomIsBlockedIPC:
        case EPacketAttach:
        case EPacketDetach:
        case EPacketGetNtwkRegStatus:
        case EPacketSetPrefBearer:
        case EPacketRejectActivationRequest:
        case EPacketContextGetDataVolumeTransferred:
        case EPacketContextInitialiseContext:
        case EPacketContextDelete:
        case EPacketContextSetConfig:
        case EPacketContextActivate:
        case EPacketContextDeactivate:
        case EPacketContextModifyActiveContext:
        case EPacketQoSSetProfileParams:
            ret = KErrNotSupported;
            break;

        // ---- T1: network, identity (answered by the fake modem a few ticks later)
        case EMobilePhoneGetNetworkRegistrationStatus:
            modem->PostReg();
            ret = KErrNone;
            break;
        case ECustomGetOperatorNameIPC:
            modem->PostOperatorName();
            ret = KErrNone;
            break;
        case ECustomGetNetworkProviderNameIPC:
            modem->PostProviderName();
            ret = KErrNone;
            break;

        // return KErrNotReady
        case EMobileConferenceCallGetMobileCallInfo:
            ret = KErrNotReady;
            break;

        // return KErrNotFound
        case EMmTsyPhoneBookStoreReadIPC:
            ret = KErrNotFound;
            break;


        case EPacketInitProxiesIPC:
            GetHomeNetworkInfo();
            ret = KErrNone;
            break;
        case EPacketGetAttachMode:
            complete  = ETrue;
            mode = 1;          // 1 = When needed
            data.PackData( &mode );
            package = &data;
            ret = KErrNone;
            break;
        case EMobilePhoneGetLockInfo:
            // always answered: SSM's DeviceSecurityCheck (UI SWP list) waits for it at the start
            {
            RMobilePhone::TMobilePhoneLock* lock = NULL;
            if ( aDataPackage )
                aDataPackage->UnPackData( &lock );
            ret = modem->LockInfo( lock ? *lock : RMobilePhone::ELockPhoneDevice );
            }
            break;
        case EMobilePhoneGetPhoneId:
            modem->PostIdent( EFalse );
            ret = KErrNone;
            break;
        case EMobilePhoneGetSubscriberId:
            modem->PostIdent( ETrue );
            ret = KErrNone;
            break;
        case EMobilePhoneGetHomeNetwork:
            complete = ETrue;
            data.PackData( &iMyNetworkInfo );
            package = &data;
            ret = KErrNone;
            break;
        case EMmTsyPhoneGetPin1DisableSupportedIPC:
            complete = ETrue;
            data.PackData ( &complete ); //Needed value for packet is ETrue
            package = &data;
            ret = KErrNone;
            break;
        case EMmTsyActivateSmsRouting:
            routingActivated = 0x1;    //routing activated
            data.PackData( &routingActivated );
            package = &data;
            ret = KErrNone;
            complete = ETrue;
            break;

        default:
            ret = KErrNotSupported;
            break;
        }

    if( complete )
        {
        if( NULL != package )
            {
            iMessageRouter->MessageManager()->Complete( aIpc, package, ret );
            }
         else
             {
             // CTSY records a request's handle only after ExtFuncL returns: an immediate Complete() finds nobody waiting and
             // the request hangs for good (the SMS stack's SetMoSmsBearer did). Answer on the fake modem's next tick.
             modem->PostComplete( aIpc, ret );
             }

        return KErrNone;
        }

    return ret;
    }

// ---------------------------------------------------------------------------
// CMmMockMessHandler::GetHomeNetwork
// Creates and sends default values of Home network
// (other items were commented in a header)
// ---------------------------------------------------------------------------
//
void CMmMockMessHandler::GetHomeNetwork()
    {
OstTraceDef0(OST_TRACE_CATEGORY_DEBUG, TRACE_INTERNALS, CMMMOCKMESSHANDLER_GETHOMENETWORK_1, "TSY: CMmMockMessHandler::GetHomeNetwork.");

    iMyNetworkInfo.iMode = RMobilePhone::ENetworkModeWcdma,
    iMyNetworkInfo.iStatus = RMobilePhone::ENetworkStatusCurrent,
    iMyNetworkInfo.iBandInfo = RMobilePhone::EBandUnknown;
    iMyNetworkInfo.iCountryCode = KFmMcc;
    _LIT(KCdmaSID, "");
    iMyNetworkInfo.iCdmaSID = KCdmaSID;
    _LIT(KAnalogSID, "");
    iMyNetworkInfo.iAnalogSID = KAnalogSID;
    iMyNetworkInfo.iNetworkId = KFmMnc;
    iMyNetworkInfo.iDisplayTag = KFmOperatorLong;
    iMyNetworkInfo.iShortName = KFmOperatorShort;
    iMyNetworkInfo.iLongName = KFmOperatorLong;
    }

// ---------------------------------------------------------------------------
// CMmMockMessHandler::GetHomeNetworkInfo
// Requests for GetHomeNetwork
// (other items were commented in a header)
// ---------------------------------------------------------------------------
//
void CMmMockMessHandler::GetHomeNetworkInfo()
    {
OstTraceDef0(OST_TRACE_CATEGORY_DEBUG, TRACE_INTERNALS, CMMMOCKMESSHANDLER_GETHOMENETWORKINFO_1, "TSY: CMmMockMessHandler::GetHomeNetworkInfo.");
    // GetHomeNetwork() fills iMyNetworkInfo; the answer goes back to CTSY (it stores it in its extension)
    GetHomeNetwork();
    TRAP_IGNORE( ExtFuncL( EMobilePhoneGetHomeNetwork, NULL ); );
    }

// ---------------------------------------------------------------------------
// CMmMockMessHandler::TimerCallback
// Unused since T1: the timer is the fake modem's ticker.
// ---------------------------------------------------------------------------
//
TInt CMmMockMessHandler::TimerCallback( TAny* /*aThis*/ )
    {
    return EFalse;
    }

//  End of File
