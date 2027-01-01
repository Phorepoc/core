// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// phealertplugincontainer.cpp -- the list of the Emergency alerts page
#include <aknlists.h>
#include <eikclb.h>
#include <gslistbox.h>
#include <phealertpluginrsc.rsg>

#include "phealertplugin.hrh"
#include "phealertplugin.h"

CPhAlertPluginContainer::CPhAlertPluginContainer( CPhAlertPlugin& aView )
    : iView( aView )
    {
    }

CPhAlertPluginContainer::~CPhAlertPluginContainer()
    {
    delete iSwitchTexts;
    delete iItems;
    }

void CPhAlertPluginContainer::ConstructL( const TRect& aRect )
    {
    iListBox = new( ELeave ) CAknSettingStyleListBox;
    BaseConstructL( aRect, R_PHEALERT_VIEW_TITLE, R_PHEALERT_LBX );
    }

void CPhAlertPluginContainer::ConstructListBoxL( TInt aResLbxId )
    {
    iListBox->ConstructL( this, EAknListBoxSelectionList );
    iItems = CGSListBoxItemTextArray::NewL( aResLbxId, *iListBox, *iCoeEnv );
    iListBox->Model()->SetItemTextArray( iItems );
    iListBox->Model()->SetOwnershipType( ELbmDoesNotOwnItemArray );
    iSwitchTexts = iCoeEnv->ReadDesC16ArrayResourceL( R_PHEALERT_SWITCH );
    UpdateListBoxL();
    }

void CPhAlertPluginContainer::UpdateListBoxL()
    {
    for ( TInt item = 0; item < EPhAlertItems; ++item )
        {
        const TInt value = iView.Value( item );
        if ( item == EPhAlertLogItem )
            {
            TBuf<16> number;
            number.Num( value );
            iItems->SetDynamicTextL( item, value ? TPtrC( number ) : iSwitchTexts->MdcaPoint( EPhAlertNoneText ) );
            }
        else
            {
            iItems->SetDynamicTextL( item, iSwitchTexts->MdcaPoint( value ) );
            }
        iItems->SetItemVisibilityL( item, CGSListBoxItemTextArray::EVisible );
        }
    iListBox->HandleItemAdditionL();
    }

TInt CPhAlertPluginContainer::CurrentItem() const
    {
    return iItems->CurrentFeature();
    }
