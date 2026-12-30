// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheledplugincontainer.cpp -- the list of the Notification light page
#include <aknlists.h>
#include <eikclb.h>
#include <gslistbox.h>
#include <pheledpluginrsc.rsg>

#include "pheledplugin.hrh"
#include "pheledplugin.h"

CPheLedPluginContainer::CPheLedPluginContainer( CPheLedPlugin& aView )
    : iView( aView )
    {
    }

CPheLedPluginContainer::~CPheLedPluginContainer()
    {
    delete iSwitchTexts;
    delete iColourTexts;
    delete iItems;
    }

void CPheLedPluginContainer::ConstructL( const TRect& aRect )
    {
    iListBox = new( ELeave ) CAknSettingStyleListBox;
    BaseConstructL( aRect, R_PHELED_VIEW_TITLE, R_PHELED_LBX );
    }

void CPheLedPluginContainer::ConstructListBoxL( TInt aResLbxId )
    {
    iListBox->ConstructL( this, EAknListBoxSelectionList );
    iItems = CGSListBoxItemTextArray::NewL( aResLbxId, *iListBox, *iCoeEnv );
    iListBox->Model()->SetItemTextArray( iItems );
    iListBox->Model()->SetOwnershipType( ELbmDoesNotOwnItemArray );
    iSwitchTexts = iCoeEnv->ReadDesC16ArrayResourceL( R_PHELED_SWITCH );
    iColourTexts = iCoeEnv->ReadDesC16ArrayResourceL( R_PHELED_COLOURS );
    UpdateListBoxL();
    }

void CPheLedPluginContainer::UpdateListBoxL()
    {
    for ( TInt item = 0; item < EPheLedItems; ++item )
        {
        CDesCArrayFlat* texts = item == EPheLedSwitchItem ? iSwitchTexts : iColourTexts;
        iItems->SetDynamicTextL( item, texts->MdcaPoint( iView.Value( item ) ) );
        iItems->SetItemVisibilityL( item, CGSListBoxItemTextArray::EVisible );
        }
    iListBox->HandleItemAdditionL();
    }

TInt CPheLedPluginContainer::CurrentItem() const
    {
    return iItems->CurrentFeature();
    }
