// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheledplugin.h -- the Notification light Control Panel page
#ifndef PHELEDPLUGIN_H
#define PHELEDPLUGIN_H

#include <ConeResLoader.h>
#include <gsplugininterface.h>
#include <gsfwviewuids.h>
#include <gsbaseview.h>
#include <gsbasecontainer.h>
#include <badesca.h>

class CRepository;
class CGSListBoxItemTextArray;
class CPheLedPluginContainer;

const TUid KPheLedPluginUid = { 0xE7015851 };       // the ECOM implementation and the view

class CPheLedPlugin : public CGSBaseView
    {
    public:
        static CPheLedPlugin* NewL( TAny* aInitParams );
        ~CPheLedPlugin();

    public: // CAknView / MEikMenuObserver
        TUid Id() const;
        void HandleCommandL( TInt aCommand );

    public: // CGSPluginInterface
        void GetCaptionL( TDes& aCaption ) const;
        TInt PluginProviderCategory() const;
        TBool Visible() const;

    public:
        /** The number of an item's value in its list of texts (r_pheled_switch, r_pheled_colours). */
        TInt Value( TInt aItem ) const;

    private: // CGSBaseView
        void NewContainerL();
        void HandleListBoxSelectionL();

    private:
        CPheLedPlugin();
        void ConstructL();
        CPheLedPluginContainer* Container();

    private:
        CRepository* iRepository;
        RConeResourceLoader iResourceLoader;
    };

class CPheLedPluginContainer : public CGSBaseContainer
    {
    public:
        CPheLedPluginContainer( CPheLedPlugin& aView );
        ~CPheLedPluginContainer();
        void ConstructL( const TRect& aRect );
        /** Every value from the repository into the list. */
        void UpdateListBoxL();
        TInt CurrentItem() const;

    protected: // CGSBaseContainer
        void ConstructListBoxL( TInt aResLbxId );

    private:
        CPheLedPlugin& iView;
        CGSListBoxItemTextArray* iItems;
        CDesCArrayFlat* iSwitchTexts;
        CDesCArrayFlat* iColourTexts;
    };

#endif
