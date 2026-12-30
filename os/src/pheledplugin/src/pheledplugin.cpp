// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheledplugin.cpp -- the Notification light Control Panel page: the switch of the status LED and a colour for each event
#include <coeaui.h>
#include <bautils.h>
#include <aknViewAppUi.h>
#include <aknradiobuttonsettingpage.h>
#include <aknsettingpage.h>
#include <centralrepository.h>
#include <data_caging_paths.hrh>
#include <e32svr.h>
#include <ecom/implementationproxy.h>
#include <gsprivatepluginproviderids.h>
#include <gscommon.hrh>
#include <StringLoader.h>
#include <u32hal.h>
#include <pheledpluginrsc.rsg>

#include "../../phorepoc/inc/phhal.h"
#include "../../pheled/pheled.h"
#include "pheledplugin.hrh"
#include "pheledplugin.h"

_LIT( KResourceFile, "z:pheledpluginrsc.rsc" );

const TUint32 KColours[] = { 0, KPheLedRed, KPheLedYellow, KPheLedGreen, KPheLedBlue, KPheLedViolet, KPheLedWhite };
const TInt KColourCount = sizeof( KColours ) / sizeof( KColours[0] );

CPheLedPlugin* CPheLedPlugin::NewL( TAny* /*aInitParams*/ )
    {
    CPheLedPlugin* self = new( ELeave ) CPheLedPlugin();
    CleanupStack::PushL( self );
    self->ConstructL();
    CleanupStack::Pop( self );
    return self;
    }

CPheLedPlugin::CPheLedPlugin()
    : iResourceLoader( *iCoeEnv )
    {
    }

void CPheLedPlugin::ConstructL()
    {
    iRepository = CRepository::NewL( KPheLedRepository );
    TParse parse;
    parse.Set( KResourceFile, &KDC_RESOURCE_FILES_DIR, NULL );
    TFileName fileName( parse.FullName() );
    BaflUtils::NearestLanguageFile( iCoeEnv->FsSession(), fileName );
    iResourceLoader.OpenL( fileName );
    BaseConstructL( R_PHELED_VIEW );
    }

CPheLedPlugin::~CPheLedPlugin()
    {
    iResourceLoader.Close();
    delete iRepository;
    }

TUid CPheLedPlugin::Id() const
    {
    return KPheLedPluginUid;
    }

// a device without a status LED does not list the page
TBool CPheLedPlugin::Visible() const
    {
    return UserSvr::HalFunction( EHalGroupPower, EPhHalPowerLed, (TAny*) 0, (TAny*)(TUintPtr) KPhLedQuery ) > 0;
    }

void CPheLedPlugin::HandleCommandL( TInt aCommand )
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

void CPheLedPlugin::GetCaptionL( TDes& aCaption ) const
    {
    HBufC* caption = StringLoader::LoadL( R_PHELED_VIEW_CAPTION );
    aCaption.Copy( caption->Left( aCaption.MaxLength() ) );
    delete caption;
    }

TInt CPheLedPlugin::PluginProviderCategory() const
    {
    return KGSPluginProviderInternal;
    }

TInt CPheLedPlugin::Value( TInt aItem ) const
    {
    TPheLedSettings defaults;
    PheLedDefaults( defaults );
    TInt value = 0;
    if ( aItem == EPheLedSwitchItem )
        {
        return iRepository->Get( KPheLedKeyOn, value ) != KErrNone ? TInt( defaults.iOn ) : TInt( value != 0 );
        }
    const TInt event = aItem - 1;
    if ( iRepository->Get( KPheLedKeyColour + event, value ) != KErrNone )
        {
        value = defaults.iColour[event];
        }
    for ( TInt i = 0; i < KColourCount; ++i )
        {
        if ( KColours[i] == (TUint32) value )
            {
            return i;
            }
        }
    return KColourCount - 1;        // a colour another program has set
    }

CPheLedPluginContainer* CPheLedPlugin::Container()
    {
    return static_cast<CPheLedPluginContainer*>( iContainer );
    }

void CPheLedPlugin::NewContainerL()
    {
    iContainer = new( ELeave ) CPheLedPluginContainer( *this );
    }

// The switch changes at once, an event opens its list of colours; OK writes the repository, which the service watches
void CPheLedPlugin::HandleListBoxSelectionL()
    {
    const TInt item = Container()->CurrentItem();
    if ( item < 0 || item >= EPheLedItems )
        {
        return;
        }
    TInt current = Value( item );
    if ( item == EPheLedSwitchItem )
        {
        User::LeaveIfError( iRepository->Set( KPheLedKeyOn, TInt( !current ) ) );
        Container()->UpdateListBoxL();
        return;
        }
    CDesCArrayFlat* titles = iCoeEnv->ReadDesC16ArrayResourceL( R_PHELED_TITLES );
    CleanupStack::PushL( titles );
    CDesCArrayFlat* colours = iCoeEnv->ReadDesC16ArrayResourceL( R_PHELED_COLOURS );
    CleanupStack::PushL( colours );
    CAknRadioButtonSettingPage* page = new( ELeave ) CAknRadioButtonSettingPage( R_PHELED_SETTING_PAGE, current, colours );
    CleanupStack::PushL( page );
    page->SetSettingTextL( titles->MdcaPoint( item ) );
    CleanupStack::Pop( page );
    if ( page->ExecuteLD( CAknSettingPage::EUpdateWhenChanged ) )
        {
        User::LeaveIfError( iRepository->Set( KPheLedKeyColour + item - 1, (TInt) KColours[current] ) );
        Container()->UpdateListBoxL();
        }
    CleanupStack::PopAndDestroy( 2, titles );
    }

const TImplementationProxy KImplementations[] =
    {
    IMPLEMENTATION_PROXY_ENTRY( 0xE7015851, CPheLedPlugin::NewL )
    };

EXPORT_C const TImplementationProxy* ImplementationGroupProxy( TInt& aTableCount )
    {
    aTableCount = sizeof( KImplementations ) / sizeof( TImplementationProxy );
    return KImplementations;
    }
