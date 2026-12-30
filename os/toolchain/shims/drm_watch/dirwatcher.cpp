/*
* Copyright (c) 2005 Nokia Corporation and/or its subsidiary(-ies).
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of "Eclipse Public License v1.0"
* which accompanies this distribution, and is available
* at the URL "http://www.eclipse.org/legal/epl-v10.html".
*
* Initial Contributors:
* Nokia Corporation - initial contribution.
*
* Contributors:
*
* Description:  Implementation of the RDB watcher
*
*/


#include <e32def.h>
#include <e32base.h>
#include <f32file.h>
#include <sysutil.h>
#include <e32debug.h>
#include "dirwatcher.h"
#include "dbwatcher.h"
#include "drmlog.h"

static const TNotifyType KWatchTrigger = ENotifyEntry;

// Phorepoc: a new name for the volume completes every ENotifyEntry request on that drive, whatever its path (the file server
// does this by design: the event has no path). The rights server took it for tampering with its folders, deleted all rights and
// restarted the system. This object waits for events of the volume. The file server completes the requests of a drive in the
// order in which they were made; this one is made before those of the folders, also after an event (higher priority), so
// that a folder's RunL() knows whether the volume was the cause. It has its own session: CDirWatcher cancels every request of the
// session it shares.
NONSHARABLE_CLASS( CVolumeWatcher ): public CActive
    {
public:
    static void OpenL( const TAny* aFolder, const TDesC& aDir );
    static void Close( const TAny* aFolder );
    static TBool WasTheCause( const TAny* aFolder );
private:
    CVolumeWatcher(): CActive( EPriorityHigh ) { CActiveScheduler::Add( this ); }
    ~CVolumeWatcher() { Cancel(); iFs.Close(); iFolders.Close(); }
    static TInt Find( const TAny* aFolder );
    void Watch();
    void RunL();
    void DoCancel() { iFs.NotifyChangeCancel(); }
private:
    RFs iFs;
    TFileName iPath;
    TInt iEvents;                           // events of the volume so far
    struct TFolder { const TAny* iWho; TInt iSeen; };
    RArray<TFolder> iFolders;               // and how many of them each folder has answered
    static CVolumeWatcher* iSelf;
    };

CVolumeWatcher* CVolumeWatcher::iSelf = NULL;
_LIT( KNoSuchName, "\\phvolume" );          // no file: only events without a path complete the request

TInt CVolumeWatcher::Find( const TAny* aFolder )
    {
    TInt i = iSelf ? iSelf->iFolders.Count() : 0;
    while ( --i >= 0 && iSelf->iFolders[i].iWho != aFolder )
        {
        }
    return i;
    }

void CVolumeWatcher::OpenL( const TAny* aFolder, const TDesC& aDir )
    {
    if ( !iSelf )
        {
        CVolumeWatcher* self = new( ELeave ) CVolumeWatcher;
        CleanupStack::PushL( self );
        User::LeaveIfError( self->iFs.Connect() );
        self->iPath.Copy( aDir.Left( 2 ) );
        self->iPath.Append( KNoSuchName );
        self->Watch();
        CleanupStack::Pop( self );
        iSelf = self;
        }
    TFolder folder;
    folder.iWho = aFolder;
    folder.iSeen = iSelf->iEvents;
    TInt err = iSelf->iFolders.Append( folder );
    if ( err != KErrNone && iSelf->iFolders.Count() == 0 )
        {
        delete iSelf;
        iSelf = NULL;
        }
    User::LeaveIfError( err );
    }

void CVolumeWatcher::Close( const TAny* aFolder )
    {
    const TInt i = Find( aFolder );
    if ( i < 0 )
        {
        return;
        }
    iSelf->iFolders.Remove( i );
    if ( iSelf->iFolders.Count() == 0 )
        {
        delete iSelf;
        iSelf = NULL;
        }
    }

void CVolumeWatcher::Watch()
    {
    iFs.NotifyChange( ENotifyDisk, iStatus, iPath );
    SetActive();
    }

void CVolumeWatcher::RunL()
    {
    if ( iStatus == KErrNone )
        {
        iEvents++;
        }
    Watch();
    }

// Asked once for each completed request of a folder: has the volume had an event which this folder has not answered yet?
TBool CVolumeWatcher::WasTheCause( const TAny* aFolder )
    {
    const TInt i = Find( aFolder );
    if ( i < 0 || iSelf->iFolders[i].iSeen == iSelf->iEvents )
        {
        return EFalse;
        }
    iSelf->iFolders[i].iSeen = iSelf->iEvents;
    return ETrue;
    }

// ======== MEMBER FUNCTIONS ========

void CDirWatcher::ConstructL( const TDesC& aDir )
    {
    DRMLOG( _L( "CDirWatcher::ConstructL <-" ) );

    CActiveScheduler::Add( this );
    CVolumeWatcher::OpenL( this, aDir );
    iDir.Copy( aDir );

    DRMLOG( _L( "CDirWatcher::ConstructL ->" ) );
    }

CDirWatcher* CDirWatcher::NewL( MWatcherObserver& aObserver, RFs& aFs, const TDesC& aDir )
    {
    CDirWatcher* self = new( ELeave ) CDirWatcher( aObserver, aFs );
    self->ConstructL( aDir );
    return self;
    }

CDirWatcher::CDirWatcher( MWatcherObserver& aObserver, RFs& aFs ):
    CActive( EPriorityStandard ),
    iFs( aFs ),
    iObserver( aObserver )
    {
    DRMLOG( _L( "CDirWatcher::CDirWatcher ->" ) );
    DRMLOG( _L( "CDirWatcher::CDirWatcher <-" ) );
    }

CDirWatcher::~CDirWatcher()
    {
    DRMLOG( _L( "CDirWatcher::~CDirWatcher ->" ) );

    Cancel();
    CVolumeWatcher::Close( this );

    DRMLOG( _L( "CDirWatcher::~CDirWatcher <-" ) );
    }

void CDirWatcher::StartWatching()
    {
    DRMLOG( _L( "CDirWatcher::StartWatching ->" ) );

    DRMLOG( iDir );
    Cancel();
    iFs.NotifyChangeCancel();
    iFs.NotifyChange( KWatchTrigger, iStatus, iDir );
    SetActive();

    DRMLOG( _L( "CDirWatcher::StartWatching <-" ) );
    }

void CDirWatcher::DoCancel()
    {
    DRMLOG( _L( "CDirWatcher::DoCancel ->" ) );

    iFs.NotifyChangeCancel();

    DRMLOG( _L( "CDirWatcher::DoCancel <-" ) );
    }

void CDirWatcher::RunL()
    {
    TBuf<256> logBuffer;
    TFileName object;

    DRMLOG( _L( "CDirWatcher::RunL ->" ) );

    DRMLOG( iDir );
    logBuffer.AppendNum( iStatus.Int() );
    DRMLOG( logBuffer );
    if ( iStatus == KErrNone && !CVolumeWatcher::WasTheCause( this ) )
        {
        RDebug::Print( _L( "drm: %S changed by another program (if the rights server is not writing itself)" ), &iDir );
        object.Copy( KDirIdentifier );
        object.Append( iDir );
        iObserver.WatchedObjectChangedL( object );
        }
    iFs.NotifyChange( KWatchTrigger, iStatus, iDir );
    SetActive();

    DRMLOG( _L( "CDirWatcher::RunL <-" ) );
    }
