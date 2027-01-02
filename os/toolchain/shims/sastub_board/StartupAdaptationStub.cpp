/*
* Copyright (c) 2004-2008 Nokia Corporation and/or its subsidiary(-ies). 
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of the Eclipse Public License v2.0, available at
* https://www.eclipse.org/legal/epl-2.0/ (relicensed from v1.0 under
* section 7 of the Eclipse Public License v1.0).
* This Source Code may also be made available under the following Secondary
* Licenses when the conditions for such availability set forth in the Eclipse
* Public License, v. 2.0 are satisfied: GNU General Public License, version 2
* or later.
*
* Initial Contributors:
* Nokia Corporation - initial contribution.
*
* Contributors:
* The Phorepoc Authors
*
* Description:  Implementation of CStartupAdaptationStub class.
*
*/



// INCLUDE FILES
#include "StartupAdaptationStub.h"
#include "CommandProcessingEngine.h"
#include "StartupAdaptationStubModel.h"
#include "sastubeventlistener.h"
#include "StartupAdaptationStubDebug.h"
#include <startupadaptationobserver.h>
#include <e32power.h>
#include <e32debug.h>

using namespace StartupAdaptation;

// PHOREPOC board delta (X4.75): on a Nokia phone the startup adaptation's EExecuteShutdown / EExecuteReset is
// where the device really powers off or resets (the licensee adaptation asks the cellular side to cut power; the
// S60 lists end with SSM_POWER_OFF power_state = EPwStandby). The stub only answered. On the PC board the kernel
// does it: arm the target state and power down -- the board controller (ekern/xk_power.cpp) does ACPI S5 or the
// chipset reset and never returns. Runs in SysStateMgr (PowerMgmt). On failure, answer as the stub did.
static void BoardPowerDown( TPowerState aState )
    {
    RDEBUG_1( _L( "CStartupAdaptationStub: board power down to state %d." ), aState );
    if ( Power::EnableWakeupEvents( aState ) == KErrNone )
        {
        Power::PowerDown();
        }
    }

// PHOREPOC: between the stub and its observer. A SIM event waits until SSM's security check has set the SIM status for the first
// time; everything else goes straight through. A modem that is ready before that had its event delivered the moment SSM's SIM
// observer was loaded: the observer (in the utility server) asks SSM for the new status and waits, while SSM, in its next command,
// waits for the utility server to load the security observer. Neither came back, and the phone stayed in the state "security
// check". The status could not have changed anyway: its policy allows no step from "uninitialised" to "usable". A later event
// replaces one that still waits: only the newest state counts.
NONSHARABLE_CLASS( CSimEventHold ) : public CActive, public MStartupAdaptationObserver
    {
    public:
        static CSimEventHold* NewL( MStartupAdaptationObserver& aObserver )
            {
            CSimEventHold* self = new( ELeave ) CSimEventHold( aObserver );
            CleanupStack::PushL( self );
            User::LeaveIfError( self->iSimStatus.Attach( TUid::Uid( KStartupCategory ), KSimStatusKey ) );
            CleanupStack::Pop( self );
            return self;
            }
        ~CSimEventHold()
            {
            Cancel();
            iSimStatus.Close();
            }
        void ResponseL( const TCommand aCommandId, TDesC8& aData )
            {
            iObserver.ResponseL( aCommandId, aData );
            }
        void EventL( const TEvent aEventId, TDesC8& aData )
            {
            if ( aEventId != ESimEvent )
                {
                iObserver.EventL( aEventId, aData );
                return;
                }
            iEvent.Copy( aData );
            iWaiting = ETrue;
            if ( !IsActive() )
                LookL();
            }
    private:
        CSimEventHold( MStartupAdaptationObserver& aObserver )
          : CActive( EPriorityStandard ), iObserver( aObserver )
            {
            CActiveScheduler::Add( this );
            }
        void LookL()
            {
            iSimStatus.Subscribe( iStatus );        // first the subscription, then the look: no change is missed
            SetActive();
            TInt now = KSimStatusUninitialised;
            if ( iSimStatus.Get( now ) != KErrNone || now == KSimStatusUninitialised )
                {
                RDebug::Printf( "[sastub] SIM event waits for the security check" );
                return;
                }
            Cancel();
            iWaiting = EFalse;
            RDebug::Printf( "[sastub] SIM event delivered (SIM status %d)", now );
            iObserver.EventL( ESimEvent, iEvent );
            }
        void RunL()
            {
            if ( iWaiting )
                LookL();
            }
        TInt RunError( TInt aError )
            {
            RDebug::Printf( "[sastub] SIM event: the observer left with %d", aError );
            return KErrNone;
            }
        void DoCancel()
            {
            iSimStatus.Cancel();
            }
    private:
        enum { KStartupCategory = 0x101F8766, KSimStatusKey = 0x31, KSimStatusUninitialised = 100 };   // KPSUidStartup, KPSSimStatus
        MStartupAdaptationObserver& iObserver;
        RProperty iSimStatus;
        TBuf8<sizeof( TSimEventType )> iEvent;
        TBool iWaiting;
    };

// ============================ MEMBER FUNCTIONS ===============================

// -----------------------------------------------------------------------------
// CStartupAdaptationStub::NewL
// Two-phased constructor.
// -----------------------------------------------------------------------------
//
CStartupAdaptationStub* CStartupAdaptationStub::NewL( TAny* aConstructionParameters )
    {
    RDEBUG( _L( "CStartupAdaptationStub::NewL." ) );

    CSimEventHold* const hold = CSimEventHold::NewL( *static_cast<MStartupAdaptationObserver*>( aConstructionParameters ) );
    CStartupAdaptationStub* self = new CStartupAdaptationStub( hold );
    if ( !self )
        {
        delete hold;
        User::LeaveNoMemory();
        }

    CleanupStack::PushL( self );
    self->ConstructL();
    CleanupStack::Pop();

    RDEBUG( _L( "CStartupAdaptationStub::NewL finished." ) );

    return self;
    }


// Destructor
CStartupAdaptationStub::~CStartupAdaptationStub()
    {
    RDEBUG( _L( "CStartupAdaptationStub::~CStartupAdaptationStub." ) );

    delete iEventListener;
    delete iModel;
    delete iEngine;
    delete static_cast<CSimEventHold*>( iObserver );       // (made by NewL)

    RDEBUG( _L( "CStartupAdaptationStub::~CStartupAdaptationStub finished." ) );
    }


// -----------------------------------------------------------------------------
// CStartupAdaptationStub::CommandL
//
// -----------------------------------------------------------------------------
//
void CStartupAdaptationStub::CommandL(
    const TCommand aCommandId,
    TDesC8& aData )
    {
    RDEBUG_1( _L( "CStartupAdaptationStub::CommandL( %d )." ), aCommandId );

    // PHOREPOC (2026-12-17, OTA): a reset for a firmware update (fotaserver -> RStarterSession::Reset(EFirmwareUpdate))
    // runs the board's update agent first, as the licensee adaptation handed the phone to its update mode. The agent
    // writes the package into the inactive A/B slot and arms it; the reset below then boots it. A board without the
    // agent (no pheupdagent.exe) resets as before.
    if ( aCommandId == StartupAdaptation::EExecuteReset &&
         aData.Length() == sizeof( StartupAdaptation::TResetReason ) &&
         *reinterpret_cast<const StartupAdaptation::TResetReason*>( aData.Ptr() ) == StartupAdaptation::EFirmwareUpdate )
        {
        RProcess agent;
        if ( agent.Create( _L( "pheupdagent.exe" ), _L( "apply" ) ) == KErrNone )
            {
            TRequestStatus done;
            agent.Logon( done );
            agent.Resume();
            User::WaitForRequest( done );
            RDebug::Print( _L( "[sastub] firmware update: pheupdagent apply exit %d" ), done.Int() );
            agent.Close();
            }
        }

    TInt duration = iModel->GetDurationForNextCall( aCommandId );
    iEngine->ExecuteCommandL( aCommandId, duration );

    RDEBUG( _L( "CStartupAdaptationStub::CommandL finished." ) );
    }


// -----------------------------------------------------------------------------
// CStartupAdaptationStub::CommandL
//
// -----------------------------------------------------------------------------
//
void CStartupAdaptationStub::CancelCommandL(
    const TCommand /*aCommandId*/ )
    {
    RDEBUG( _L( "CStartupAdaptationStub::CancelCommandL." ) );

    iEngine->Cancel();

    RDEBUG( _L( "CStartupAdaptationStub::CancelCommandL finished." ) );
    }


// -----------------------------------------------------------------------------
// CStartupAdaptationStub::Version
//
// -----------------------------------------------------------------------------
//
TVersion CStartupAdaptationStub::Version() const
    {
    return TVersion( 0, 1, 0 );
    }


// -----------------------------------------------------------------------------
// CStartupAdaptationStub::CommandProcessedL
//
// -----------------------------------------------------------------------------
//
void CStartupAdaptationStub::CommandProcessedL(
    const TInt aCommandId )
    {
    RDEBUG_1( _L( "CStartupAdaptationStub::CommandProcessedL( %d )." ), aCommandId );

    switch ( aCommandId )
        {
        case EGlobalStateChange:
            {
            TResponsePckg responsePckg(
                iModel->GetGlobalStateChangeResponse() );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EExecuteSelftests:
            {
            TResponsePckg responsePckg( iModel->GetSelftestResponse() );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EValidateRTCTime:
            {
            TResponsePckg responsePckg(
                iModel->GetRTCTimeValidityResponse() );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case ESetWakeupAlarm:
            {
            TResponsePckg responsePckg( iModel->GetSetAlarmResponse() );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case ECancelWakeupAlarm:
            {
            TResponsePckg responsePckg( KErrNone );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EExecuteReset:
            {
            const TInt response = iModel->GetResetResponse();
            if ( response == KErrNone )
                {
                BoardPowerDown( EPwRestart );
                }
            TResponsePckg responsePckg( response );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EExecuteShutdown:
            {
            const TInt response = iModel->GetShutdownResponse();
            if ( response == KErrNone )
                {
                BoardPowerDown( EPwOff );
                }
            TResponsePckg responsePckg( response );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EExecuteDOSRfs:
            {
            TResponsePckg responsePckg( iModel->GetRFSResponse() );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EGetSimChanged:
            {
            TBooleanResponse response;
            iModel->GetSimChangedResponse( response );
            TBooleanResponsePckg responsePckg( response );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EGetSimOwned:
            {
            TBooleanResponse response;
            iModel->GetSimOwnedResponse( response );
            TBooleanResponsePckg responsePckg( response );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case ESecurityStateChange:
            {
            TSecurityStateResponse response;
            iModel->GetSecurityStateChangeResponse( response );
            TSecurityStateResponsePckg responsePckg( response );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EGetGlobalStartupMode:
            {
            TGlobalStartupModeResponse response;
            iModel->GetStartupModeResponse( response );
            TGlobalStartupModeResponsePckg responsePckg( response );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EGetSIMLanguages:
            {
            RLanguageListResponse response;
            CleanupClosePushL( response );
            iModel->GetLanguageListResponse( response );
            TLanguageListResponsePckg responsePckg( response );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            CleanupStack::PopAndDestroy();
            break;
            }
        case EActivateRfForEmergencyCall:
            {
            TResponsePckg responsePckg( iModel->GetActivateRfResponse() );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EDeactivateRfAfterEmergencyCall:
            {
            TResponsePckg responsePckg( iModel->GetDeactivateRfResponse() );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        case EGetHiddenReset:
            {
            TBooleanResponse response;
            iModel->GetHiddenResetResponse( response );
            TBooleanResponsePckg responsePckg( response );
            iObserver->ResponseL(
                static_cast<TCommand>( aCommandId ),
                responsePckg );
            break;
            }
        default:
            RDEBUG_1( _L( "CStartupAdaptationStub: Unexpected command: %d." ), aCommandId );
            User::Panic( _L( "Unexpected command" ), KErrNotSupported );
            break;
        };


    RDEBUG( _L( "CStartupAdaptationStub::CommandProcessedL finished." ) );
    }


// -----------------------------------------------------------------------------
// CStartupAdaptationStub::SendEvent
//
// -----------------------------------------------------------------------------
//
void CStartupAdaptationStub::SendEvent( const TInt aEvent, const TInt aArg )
    {
    RDEBUG_2( _L( "CStartupAdaptationStub: SendEvent 0x%08x, 0x%08x." ), aEvent, aArg );

    TInt errorCode = KErrNone;
    TEvent eventID = static_cast<TEvent>( aEvent );
    if ( eventID == EFatalError )
        {
        TFatalErrorTypePckg params( static_cast<TFatalErrorType>( aArg ) );
        TRAP( errorCode, iObserver->EventL( eventID, params ) );
        }
    else if ( eventID == ESimEvent )
        {
        TSimEventTypePckg params( static_cast<TSimEventType>( aArg ) );
        TRAP( errorCode, iObserver->EventL( eventID, params ) );
        }
    else
        {
        TBuf8<1> dummy;
        TRAP( errorCode, iObserver->EventL( eventID, dummy ) );
        }

    if ( errorCode != KErrNone )
        {
        RDEBUG_1( _L( "CStartupAdaptationStub: EventL leave code %d." ), errorCode );
        }
    }


// -----------------------------------------------------------------------------
// CStartupAdaptationStub::CStartupAdaptationStub
// C++ default constructor can NOT contain any code, that might leave.
// -----------------------------------------------------------------------------
//
CStartupAdaptationStub::CStartupAdaptationStub(
    MStartupAdaptationObserver* anObserver )
  : iObserver( anObserver ),
    iEventListener( NULL )
    {
    RDEBUG( _L( "CStartupAdaptationStub::CStartupAdaptationStub." ) );

    __ASSERT_ALWAYS( anObserver, User::Invariant() );

    RDEBUG( _L( "CStartupAdaptationStub::CStartupAdaptationStub finished." ) );
    }


// -----------------------------------------------------------------------------
// CStartupAdaptationStub::ConstructL
// Symbian 2nd phase constructor can leave.
// -----------------------------------------------------------------------------
//
void CStartupAdaptationStub::ConstructL()
    {
    RDEBUG( _L( "CStartupAdaptationStub::ConstructL." ) );

    iEngine = CCommandProcessingEngine::NewL( *this );
    iModel = CStartupAdaptationStubModel::NewL();

    // PHOREPOC board delta: the stub's event channel (P&S 0x0AA01499 key 1, value (event << 16) | arg) is the
    // board's way to raise startup adaptation events -- the licensee TSY (pheltsy) reports the SIM state through it
    // (ESimEvent -> CSsmSimStatusObserver -> KPSSimStatus). The 2010 stub only built it for the starter module
    // tests; without it the key is never defined and every Set returns KErrNotFound.
    TRAPD( listenErr, iEventListener = CSAStubEventListener::NewL( *this ) );
    RDebug::Printf( "[sastub] event listener on P&S 0x0AA01499/1: %d", listenErr );

    RDEBUG( _L( "CStartupAdaptationStub::ConstructL finished." ) );
    }


//  End of File
