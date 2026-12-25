/*
* Copyright (c) 2008 Nokia Corporation and/or its subsidiary(-ies).
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of the License "Eclipse Public License v1.0"
* which accompanies this distribution, and is available
* at the URL "http://www.eclipse.org/legal/epl-v10.html".
*
* Initial Contributors:
* Nokia Corporation - initial contribution.
*
* Contributors:
*
* Description:    Standard proxy of the ECOM plugin*
*/




#include <ecom/implementationproxy.h>
#include <vcxmyvideosuids.h>
#include "vcxmyvideoscollectionplugin.h"

#if (!defined IMPLEMENTATION_PROXY_ENTRY)
typedef TAny* TProxyNewLPtr;
#define IMPLEMENTATION_PROXY_ENTRY(aUid,aFuncPtr) {{aUid},(TProxyNewLPtr)(aFuncPtr)}
#endif

// Phorepoc: Videos lists what the media harvester found, but does not start it. In the original product the harvester was part of the start-up
// list (never published); here it starts with the first application that needs it. Not waited for: the list is updated as films are found.
_LIT( KHarvesterServerName, "HarvesterServer" );
_LIT( KHarvesterServerExe, "harvesterserver.exe" );

static CMPXCollectionPlugin* NewWithHarvesterL( TAny* aInitParams )
    {
    TFindServer find( KHarvesterServerName );
    TFullName name;
    RProcess harvester;
    if ( find.Next( name ) != KErrNone && harvester.Create( KHarvesterServerExe, KNullDesC ) == KErrNone )
        {
        harvester.Resume();
        harvester.Close();
        }
    return CVcxMyVideosCollectionPlugin::NewL( aInitParams );
    }

// ----------------------------------------------------------------------------
// The list of implementations
// ----------------------------------------------------------------------------
//
const TImplementationProxy ImplementationTable[] =
    { IMPLEMENTATION_PROXY_ENTRY(KVcxUidMyVideosMpxCollection, NewWithHarvesterL) };

// ----------------------------------------------------------------------------
// The proxy of implementations
// ----------------------------------------------------------------------------
//
EXPORT_C const TImplementationProxy* ImplementationGroupProxy(TInt& aTableCount)
    {
    aTableCount=sizeof(ImplementationTable) / sizeof(TImplementationProxy);
    return ImplementationTable;
    }
