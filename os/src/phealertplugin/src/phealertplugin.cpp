// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// phealertplugin.cpp -- the Emergency alerts Control Panel page: which official warnings of the network
// are shown (src/phealert). National alerts and earthquakes have no switch
#include <coeaui.h>
#include <aknmessagequerydialog.h>
#include <bautils.h>
#include <aknViewAppUi.h>
#include <centralrepository.h>
#include <data_caging_paths.hrh>
#include <ecom/implementationproxy.h>
#include <gsprivatepluginproviderids.h>
#include <gscommon.hrh>
#include <StringLoader.h>
#include <phealertpluginrsc.rsg>

#include "../../phealert/alertlog.h"
#include "phealertplugin.hrh"
#include "phealertplugin.h"

_LIT( KResourceFile, "z:phealertpluginrsc.rsc" );

const TUid KRepository = { 0xE70157BD };        // of the service: key = TCbChannel::TKind, 0 = not shown
const TInt KKeys[] = { TCbChannel::EExtreme, TCbChannel::ESevere, TCbChannel::EMissingChild, TCbChannel::EPublicSafety, TCbChannel::ETest };

CPhAlertPlugin* CPhAlertPlugin::NewL( TAny* /*aInitParams*/ )
    {
    CPhAlertPlugin* self = new( ELeave ) CPhAlertPlugin();
    CleanupStack::PushL( self );
    self->ConstructL();
    CleanupStack::Pop( self );
    return self;
    }

CPhAlertPlugin::CPhAlertPlugin()
    : iResourceLoader( *iCoeEnv )
    {
    }

void CPhAlertPlugin::ConstructL()
    {
    iRepository = CRepository::NewL( KRepository );
    TParse parse;
    parse.Set( KResourceFile, &KDC_RESOURCE_FILES_DIR, NULL );
    TFileName fileName( parse.FullName() );
    BaflUtils::NearestLanguageFile( iCoeEnv->FsSession(), fileName );
    iResourceLoader.OpenL( fileName );
    BaseConstructL( R_PHEALERT_VIEW );
    }

CPhAlertPlugin::~CPhAlertPlugin()
    {
    iResourceLoader.Close();
    delete iRepository;
    }

TUid CPhAlertPlugin::Id() const
    {
    return KPhAlertPluginUid;
    }

// the service ends where the modem does not hand on warnings: no page then
TBool CPhAlertPlugin::Visible() const
    {
    TFindProcess find( _L( "phealert.exe*" ) );
    TFullName name;
    return find.Next( name ) == KErrNone;
    }

void CPhAlertPlugin::HandleCommandL( TInt aCommand )
    {
    switch ( aCommand )
        {
        case EGSCmdAppChange:
        case EAknSoftkeyChange:
            HandleListBoxSelectionL();
            break;
        case EAknSoftkeyBack:
            iAppUi->ActivateLocalViewL( KGSGenPluginUid );
            break;
        default:
            iAppUi->HandleCommandL( aCommand );
            break;
        }
    }

void CPhAlertPlugin::GetCaptionL( TDes& aCaption ) const
    {
    HBufC* caption = StringLoader::LoadL( R_PHEALERT_VIEW_CAPTION );
    aCaption.Copy( caption->Left( aCaption.MaxLength() ) );
    delete caption;
    }

TInt CPhAlertPlugin::PluginProviderCategory() const
    {
    return KGSPluginProviderInternal;
    }

TInt CPhAlertPlugin::Value( TInt aItem ) const
    {
    if ( aItem == EPhAlertLogItem )
        {
        return TAlertLog::Count( *iRepository );
        }
    TInt value = 0;
    if ( iRepository->Get( KKeys[aItem], value ) != KErrNone )
        {
        value = KKeys[aItem] != TCbChannel::ETest;
        }
    return value != 0;
    }

CPhAlertPluginContainer* CPhAlertPlugin::Container()
    {
    return static_cast<CPhAlertPluginContainer*>( iContainer );
    }

void CPhAlertPlugin::NewContainerL()
    {
    iContainer = new( ELeave ) CPhAlertPluginContainer( *this );
    }

// the switch changes at once; the service reads it with the next warning
void CPhAlertPlugin::HandleListBoxSelectionL()
    {
    const TInt item = Container()->CurrentItem();
    if ( item < 0 || item >= EPhAlertItems )
        {
        return;
        }
    if ( item == EPhAlertLogItem )
        {
        ShowLogL();
        return;
        }
    User::LeaveIfError( iRepository->Set( KKeys[item], TInt( !Value( item ) ) ) );
    Container()->UpdateListBoxL();
    }

void CPhAlertPlugin::ShowLogL()
    {
    if ( !TAlertLog::Count( *iRepository ) )
        {
        return;
        }
    HBufC* text = TAlertLog::TextL( *iRepository );
    CleanupStack::PushL( text );
    CAknMessageQueryDialog* dialog = CAknMessageQueryDialog::NewL( *text );
    dialog->ExecuteLD( R_PHEALERT_LOG );
    CleanupStack::PopAndDestroy( text );
    Container()->UpdateListBoxL();        // one may have come meanwhile
    }

const TImplementationProxy KImplementations[] =
    {
    IMPLEMENTATION_PROXY_ENTRY( 0xE70157BF, CPhAlertPlugin::NewL )
    };

EXPORT_C const TImplementationProxy* ImplementationGroupProxy( TInt& aTableCount )
    {
    aTableCount = sizeof( KImplementations ) / sizeof( TImplementationProxy );
    return KImplementations;
    }
