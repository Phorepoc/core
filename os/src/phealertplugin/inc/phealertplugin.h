// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// phealertplugin.h -- the Emergency alerts Control Panel page
#ifndef PHEALERTPLUGIN_H
#define PHEALERTPLUGIN_H

#include <ConeResLoader.h>
#include <gsplugininterface.h>
#include <gsfwviewuids.h>
#include <gsbaseview.h>
#include <gsbasecontainer.h>
#include <badesca.h>

class CRepository;
class CGSListBoxItemTextArray;
class CPhAlertPluginContainer;

const TUid KPhAlertPluginUid = { 0xE70157BF };       // the ECOM implementation and the view

class CPhAlertPlugin : public CGSBaseView
    {
    public:
        static CPhAlertPlugin* NewL( TAny* aInitParams );
        ~CPhAlertPlugin();

    public: // CAknView / MEikMenuObserver
        TUid Id() const;
        void HandleCommandL( TInt aCommand );

    public: // CGSPluginInterface
        void GetCaptionL( TDes& aCaption ) const;
        TInt PluginProviderCategory() const;
        TBool Visible() const;

    public:
        /** 1 = these alerts are shown; EPhAlertLogItem: how many warnings can be read again. */
        TInt Value( TInt aItem ) const;

    private: // CGSBaseView
        void NewContainerL();
        void HandleListBoxSelectionL();
        void ShowLogL();

    private:
        CPhAlertPlugin();
        void ConstructL();
        CPhAlertPluginContainer* Container();

    private:
        CRepository* iRepository;
        RConeResourceLoader iResourceLoader;
    };

class CPhAlertPluginContainer : public CGSBaseContainer
    {
    public:
        CPhAlertPluginContainer( CPhAlertPlugin& aView );
        ~CPhAlertPluginContainer();
        void ConstructL( const TRect& aRect );
        /** Every value from the repository into the list. */
        void UpdateListBoxL();
        TInt CurrentItem() const;

    protected: // CGSBaseContainer
        void ConstructListBoxL( TInt aResLbxId );

    private:
        CPhAlertPlugin& iView;
        CGSListBoxItemTextArray* iItems;
        CDesCArrayFlat* iSwitchTexts;
    };

#endif
