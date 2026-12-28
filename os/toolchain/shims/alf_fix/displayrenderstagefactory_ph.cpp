// Corrected copy of plugins/openwfcrs/src/displayrenderstagefactory.cpp. This file is the source: changes are made here. The stage gets the window
// server's redraw, and a line "PH: alf:" says that the factory is there.
// Copyright (c) 2008-2009 Nokia Corporation and/or its subsidiary(-ies).
// All rights reserved.
// This component and the accompanying materials are made available
// under the terms of the Eclipse Public License v2.0, available at
// https://www.eclipse.org/legal/epl-2.0/ (relicensed from v1.0 under
// section 7 of the Eclipse Public License v1.0).
// This Source Code may also be made available under the following Secondary
// Licenses when the conditions for such availability set forth in the Eclipse
// Public License, v. 2.0 are satisfied: GNU General Public License, version 2
// or later.
//
// Initial Contributors:
// Nokia Corporation - initial contribution.
//
// Contributors:
// The Phorepoc Authors
//
// Description:
//

#include <e32debug.h>
#include "displayrenderstagefactory.h"
#include "displayrenderstage.h"
#include "panic.h"

_LIT(KDisplayRenderStageName, "compositor");

void PhSetScreenRedraw(MWsScreenRedraw* aRedraw);		// displayrenderstage_ph.cpp

CDisplayRenderStageFactory* CDisplayRenderStageFactory::CreateL()
	{
	return new(ELeave) CDisplayRenderStageFactory;
	}
	
void CDisplayRenderStageFactory::ConstructL(MWsGraphicDrawerEnvironment& aEnv, const TDesC8& /*aData*/)
	{
	BaseConstructL(aEnv);
	RDebug::Printf("PH: alf: alfopenwfrs factory ConstructL (compositor)");
	}
	
CDisplayRenderStageFactory::CDisplayRenderStageFactory()
	{
	}
	
CDisplayRenderStageFactory::~CDisplayRenderStageFactory()
	{
	}

TAny* CDisplayRenderStageFactory::ResolveObjectInterface(TUint aTypeId)
	{
	switch (aTypeId)
		{
	case KMWsRenderStageFactory:
		return static_cast<MWsRenderStageFactory*>(this);
		}

	return NULL;
	}

CWsRenderStage* CDisplayRenderStageFactory::CreateFinalRenderStageL(MWsScreen* aScreen, MWsScreenRedraw* aScreenRedraw, TInt aScreenNumber)
	{
	CDisplayRenderStage* stage = CDisplayRenderStage::NewL(&Env(), aScreen, aScreenNumber);
	PhSetScreenRedraw(aScreenRedraw);
	return stage;
	}
	
CWsRenderStage* CDisplayRenderStageFactory::CreateRenderStageL(MWsScreen* /*aScreen*/, MWsScreenRedraw* /*aScreenRedraw*/, CWsRenderStage* /*aNextStage*/)
	{
	//if we arrive here there has been a configuration error. this render stage must be the final render stage
	Panic(EPluginPanicDisplayRenderStageMustBeFinal);
	User::Leave(EPluginPanicDisplayRenderStageMustBeFinal);//to keep LeaveScan happy 
	return NULL;
	}

const TDesC& CDisplayRenderStageFactory::PluginName() const
	{
	return KDisplayRenderStageName;
	}

