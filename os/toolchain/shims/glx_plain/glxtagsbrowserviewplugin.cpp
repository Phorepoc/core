/*
* Copyright (c) 2008-2009 Nokia Corporation and/or its subsidiary(-ies). 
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
* Description:    Tag browser view plugin implementation 
 *
*/




// INCLUDE FILES

#include "glxtagsbrowserviewplugin_plain.h"  //class header

#include <glxtracer.h>        
#include <glxlog.h>                             // For Logs
#include <mpxcollectionutility.h>               // For MMPXCollectionUtility
#include <glxtagsbrowserview.rsg>               // For resources
#include <glxcloudview.h>                       // For CGlxSimpleListView
#include <glxlistview.h>
#include <glxuiutility.h>
#include <coemain.h>
#include <data_caging_path_literals.hrh>
#include <glxcommandhandlerback.h>              // For CGlxCommandHandlerBack
#include <glxcommandhandlershowviaupnp.h>	//Command Handlers stop showing
#include <glxcommandhandlersortorder.h>         // For CGlxCommandHandlerSortOrder
#include <glxcommandhandlerhelp.h>
#include <glxfilterfactory.h>			              // For TGlxFilterFactory
#include <glxsettingsmodel.h>			              // For Cenrep Keys
#include <glxcommandhandlerslideshow.h>         // for slide show command handler
#include <glxcommandhandlerdelete.h>
#include <glxcommandhandlerrename.h>
#include <glxcommandhandlerdetails.h>        //For tag manager launch
#include <glxmedialist.h>
#include <glxresourceutilities.h>                // for CGlxResourceUtilities
#include "glxtagsbrowserviewplugin.hrh"	// For Plugin Uids

// Resource File
_LIT(KResourceFile, "glxtagsbrowserview.rsc");


// ---------------------------------------------------------------------------
// C++ default constructor
// ---------------------------------------------------------------------------
//
CGlxTagsBrowserViewPlugin::CGlxTagsBrowserViewPlugin()
{
   TRACER("CGlxTagsBrowserViewPlugin::CGlxTagsBrowserViewPlugin");
}

// ---------------------------------------------------------------------------
// Symbian 2nd phase constructor can leave.
// ---------------------------------------------------------------------------
//
void CGlxTagsBrowserViewPlugin::ConstructL()
{
   TRACER("CGlxTagsBrowserViewPlugin::ConstructL");
}

// ---------------------------------------------------------------------------
// Two-phased constructor.
// ---------------------------------------------------------------------------
//
CGlxTagsBrowserViewPlugin *CGlxTagsBrowserViewPlugin::NewL()
{
   TRACER("CGlxTagsBrowserViewPlugin::NewL");

  CGlxTagsBrowserViewPlugin *self = new(ELeave)CGlxTagsBrowserViewPlugin();
  CleanupStack::PushL(self);
  self->ConstructL();
  CleanupStack::Pop(self);
  return self;
}

// ---------------------------------------------------------------------------
// Destructor
// ---------------------------------------------------------------------------
//
CGlxTagsBrowserViewPlugin::~CGlxTagsBrowserViewPlugin()
{
   TRACER("CGlxTagsBrowserViewPlugin::~CGlxTagsBrowserViewPlugin ");
 
	if (iResource)
		{
		CCoeEnv::Static()->DeleteResourceFile(iResource);
		}
}

// ---------------------------------------------------------------------------
// From CMPXAknViewPlugin
// Construct Avkon view.
// ---------------------------------------------------------------------------
//
CAknView *CGlxTagsBrowserViewPlugin::ConstructViewLC()
	{
	TRACER("CGlxTagsBrowserViewPlugin::ConstructViewLC");

	GLX_LOG_INFO("CGlxTagsBrowserViewPlugin::ConstructViewLC - Create the view");
	// Phorepoc: the cloud is made of ALFRED visuals; without an ALFRED server (Classic renderer) the tags are a list, as the albums are
	CGlxUiUtility* utility = CGlxUiUtility::UtilityL();
	const TBool alfred = utility->Env() != NULL;
	utility->Close();
	CGlxMediaListViewBase *view = NULL;
	if (alfred)
		{
		view = CGlxCloudView::NewLC(this, KResourceFile(),
		// Resource file name
				R_TAGSBROWSER_VIEW, // View resource
				R_TAGSBROWSER_EMPTY_TEXT, // Empty list text
				R_TAGSBROWSER_SOFTKEYS_OPTIONS_BACK_SELECT, //softket resource id
				R_TAGSBROWSER_SOFTKEYS_MSK_DISABLED //msk disabled resource id
				);
		}
	else
		{
		TFileName resource;
		resource.Append(KDC_APP_RESOURCE_DIR);
		resource.Append(KResourceFile);
		CGlxResourceUtilities::GetResourceFilenameL(resource);
		if (!iResource)
			{
			iResource = CCoeEnv::Static()->AddResourceFileL(resource);
			}
		TListViewResourceIds ids;
		ids.iViewId = R_TAGSBROWSER_VIEW;
		ids.iMenuId = R_TAGSBROWSER_MENU;
		ids.iCbaId = R_TAGSBROWSER_SOFTKEYS_OPTIONS_BACK_SELECT;
		ids.iEmptyTextId = R_TAGSBROWSER_EMPTY_TEXT;
		view = CGlxListView::NewLC(this, KGlxTagsBrowserPluginImplementationUid, ids);
		}
	TFileName uiutilitiesrscfile;
	uiutilitiesrscfile.Append(
			CGlxResourceUtilities::GetUiUtilitiesResourceFilenameL());

	// Add commnad handler
	view->AddCommandHandlerL(CGlxCommandHandlerSlideshow::NewL(view, EFalse,
			ETrue, uiutilitiesrscfile));
	view->AddCommandHandlerL(CGlxCommandHandlerBack::NewBackCommandHandlerL());
	view->AddCommandHandlerL(CGlxCommandHandlerShowViaUpnp::NewL(view, EFalse));
	view->AddCommandHandlerL(CGlxCommandHandlerSortOrder::NewL(view,
			KGlxSortOrderTagBrowser));
	view->AddCommandHandlerL(CGlxCommandHandlerDetails::NewL(view,
			uiutilitiesrscfile));

	GLX_LOG_INFO("Adding CGlxCommandHandlerDelete");
	view->AddCommandHandlerL(CGlxCommandHandlerDelete::NewL(view, ETrue, ETrue,
			uiutilitiesrscfile));

	TGlxHelpContext helpInfo;
	helpInfo.iBrowseContext = LGAL_HLP_TAGS_BROWSER;
	view->AddCommandHandlerL(CGlxCommandHandlerHelp::NewL(helpInfo));
	view->AddCommandHandlerL(CGlxCommandHandlerRename::NewL(view, ETrue,
			uiutilitiesrscfile));

	return view;
	}

// -----------------------------------------------------------------------------
// MediaListL
// -----------------------------------------------------------------------------
//	
MGlxMediaList& CGlxTagsBrowserViewPlugin::CreateMediaListL(MMPXCollectionUtility& aCollectionUtility) const
	{
	MGlxMediaList* mediaList = NULL;
	
    // Create media list
    CMPXCollectionPath* path = aCollectionUtility.Collection().PathL();
    CleanupStack::PushL(path);
    path->Back();

	// Create a filter
	GLX_LOG_INFO("CGlxTagsBrowserViewPlugin::MediaListL - Create a new filter");
    // Getting sort order from cenrep setting  
	TGlxFilterSortOrder sortOrder = static_cast<TGlxFilterSortOrder> ( CGlxSettingsModel::ValueL<TInt>( KGlxSortOrderTagBrowser ));
	
	// If sort order is alphbetical or no order is specified the create alphbetical filter
	CMPXFilter* filter = NULL;
    if( sortOrder == EGlxFilterSortOrderAlphabetical || sortOrder == EGlxFilterSortOrderNotUsed )
    	{
    	filter = TGlxFilterFactory::CreateAlphabeticSortFilterL();    	
    	}
	else
		{
		filter = TGlxFilterFactory::CreateItemCountSortFilterL();    	
		}
	CleanupStack::PushL(filter);

    mediaList = MGlxMediaList::InstanceL(*path, KGlxIdNone, filter);
    GLX_LOG_INFO1("CGlxTagsBrowserViewPlugin::MediaListL  - Path level = %d", path->Levels());
    
	CleanupStack::PopAndDestroy(filter);		// filter
    CleanupStack::PopAndDestroy(path); // path

	return *mediaList;
	}

//  End of File
