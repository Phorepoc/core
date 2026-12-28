// Corrected copy of ServerCore/Src/alfscreen.cpp. This file is the source: changes are made here. "PH: alf:" lines trace CAlfScreen::ConstructL, CAlfScreen::CommonConstructL.
#include <e32debug.h>
/*
* Copyright (c) 2008 Nokia Corporation and/or its subsidiary(-ies). 
* All rights reserved.
* This component and the accompanying materials are made available
* under the terms of the Eclipse Public License v2.0, available at
* https://www.eclipse.org/legal/epl-2.0/ (relicensed from v1.0 under
* section 7 of the Eclipse Public License v1.0).
* This Source Code may also be made available under the following Secondary
* Licenses when the conditions for such availability set forth in the Eclipse
* Public License, v. 2.0 are satisfied: GNU General Public License, version 2
* or later.
*
* Initial Contributors:
* Nokia Corporation - initial contribution.
*
* Contributors:
* The Phorepoc Authors
*
* Description:   Screen class
*
*/



#include "alfscreen.h"

#include <aknenv.h>
#include <AknsConstants.h>
#include <s32mem.h>

#include <uiacceltk/HuiEnv.h>
#include <uiacceltk/HuiSkin.h>
#include <uiacceltk/HuiDisplay.h>
#include <uiacceltk/HuiControl.h>
#include <uiacceltk/HuiControlGroup.h>
#include <uiacceltk/HuiEvent.h>
#include <uiacceltk/HuiDeckLayout.h>
#include <uiacceltk/HuiImageVisual.h>
#include <uiacceltk/HuiTransformation.h>
#include <uiacceltk/HuiBorderBrush.h>
#include <uiacceltk/HuiUtil.h>
#include <uiacceltk/HuiTextVisual.h>
#include <uiacceltk/HuiGradientBrush.h>
#include <uiacceltk/HuiImageBrush.h>
#include <uiacceltk/HuiCanvasVisual.h>

#ifdef SYMBIAN_BUILD_GCE
#include <bautils.h>
#endif

//_LIT8(KAlfSessionContainerControlTag, "Session container");
_LIT8(KAlfWindowFloatingSpriteContainerControlTag, "FSPRITE");
_LIT8(KAlfFullScreenEffectContainerControlTag, "EFFECT");
//_LIT8(KAlfWindowGroupTemporaryRemoveControlTag, "WGTEMP");

const TInt KAlfNumberOfFixedControlGroups = 2;

// ======== MEMBER FUNCTIONS ========

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 
CAlfScreen::CAlfScreen() 
	{
	};
	

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 
void CAlfScreen::ConstructL(TInt aScreenNum, MHuiDisplayRefreshObserver& aObserver, CHuiEnv& aHuiEnv, CAlfSharedDisplayCoeControl* aSharedCoeControl)
	{
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L68 iScreenNum = aScreenNum;");
	iScreenNum = aScreenNum;
	
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L70 CAlfSharedDisplayCoeControl* coeControl = aShare");
	CAlfSharedDisplayCoeControl* coeControl = aSharedCoeControl;
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L71 if (!coeControl)");
	if (!coeControl)
		{
		// Create own coe control
		
		// \todo: This works only if the screen is created to screen 0. Do *not* work
		//        for external screens.
		iCoeControl = new (ELeave) CAlfSharedDisplayCoeControl();
		iCoeControl->ConstructL();
		iCoeControl->DrawableWindow()->EnableVisibilityChangeEvents();
		iCoeControl->DrawableWindow()->SetPosition(TPoint(0, 0)); 
		
		// This is not the main ALF native control, put it back
		iCoeControl->DrawableWindow()->SetOrdinalPosition(-2000);
		
		coeControl = iCoeControl;
		}
	
	// Resolve screen buffer uid
	// \todo currently only screen 0 and 1 are supported 
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L90 TUid screenBufferUid;");
	TUid screenBufferUid;
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L91 switch(iScreenNum)");
	switch(iScreenNum)
		{
		case 0: 
			screenBufferUid = KHuiUidBackBufferScreen0;	
			break;
		case 1: 
		default: 
			screenBufferUid = KHuiUidBackBufferScreen1;	
			break;		
		}
	
	// create display
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L103 iDisplay = &aHuiEnv.NewDisplayL(coeControl->Rect");
	iDisplay = &aHuiEnv.NewDisplayL(coeControl->Rect(), coeControl, 0, NULL,CHuiDisplay::EDisplayNormal, screenBufferUid);
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L104 CommonConstructL(aObserver, aHuiEnv);");
	CommonConstructL(aObserver, aHuiEnv);
RDebug::Printf("PH: alf: CAlfScreen::ConstructL done");
    }


// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 
void CAlfScreen::ConstructL(TInt aScreenNum, MHuiDisplayRefreshObserver& aObserver, CHuiEnv& aHuiEnv, RWindow* aWindow)
	{
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L113 iScreenNum = aScreenNum;");
	iScreenNum = aScreenNum;
		
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L115 TUid screenBufferUid;");
	TUid screenBufferUid;
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L116 switch(iScreenNum)");
	switch(iScreenNum)
		{
		case 0: 
			screenBufferUid = KHuiUidBackBufferScreen0;	
			break;
		case 1: 
		default: 
			screenBufferUid = KHuiUidBackBufferScreen1;	
			break;		
		}
	
	// create display
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L128 iDisplay = &aHuiEnv.NewDisplayL(aWindow, 0, NULL");
	iDisplay = &aHuiEnv.NewDisplayL(aWindow, 0, NULL,CHuiDisplay::EDisplayNormal, screenBufferUid);
RDebug::Printf("PH: alf: CAlfScreen::ConstructL L129 CommonConstructL(aObserver, aHuiEnv);");
	CommonConstructL(aObserver, aHuiEnv);
RDebug::Printf("PH: alf: CAlfScreen::ConstructL done");
    }

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 
void CAlfScreen::CommonConstructL( MHuiDisplayRefreshObserver& aObserver, CHuiEnv& aHuiEnv)
    {	
	
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L138 iDisplay->iRefreshObservers.AppendL(aObserver);");
	iDisplay->iRefreshObservers.AppendL(aObserver);	
	
	// Create special control group for floating sprites
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L141 iFloatingSpriteControlGroup = &aHuiEnv.NewContro");
	iFloatingSpriteControlGroup = &aHuiEnv.NewControlGroupL(0xDEADBEEF + iScreenNum); // TODO
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L142 CHuiControl* cntrl = new (ELeave) CHuiControl(aH");
	CHuiControl* cntrl = new (ELeave) CHuiControl(aHuiEnv);
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L143 CleanupStack::PushL(cntrl);");
	CleanupStack::PushL(cntrl); 
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L144 cntrl->ConstructL();");
	cntrl->ConstructL();
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L145 cntrl->SetRole(EHuiWindowFloatingSpriteContainer");
	cntrl->SetRole(EHuiWindowFloatingSpriteContainer);
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L146 iFloatingSpriteControlGroup->AppendL(cntrl);");
	iFloatingSpriteControlGroup->AppendL(cntrl);
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L147 CleanupStack::Pop(cntrl);");
	CleanupStack::Pop(cntrl);
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L148 CHuiCanvasVisual* layout = CHuiCanvasVisual::Add");
	CHuiCanvasVisual* layout = CHuiCanvasVisual::AddNewL(*cntrl);            
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L149 layout->SetTagL(KAlfWindowFloatingSpriteContaine");
	layout->SetTagL(KAlfWindowFloatingSpriteContainerControlTag);	

	// Create special control group for full screen effects
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L152 iFullscreenEffectControlGroup = &aHuiEnv.NewCont");
	iFullscreenEffectControlGroup = &aHuiEnv.NewControlGroupL(0xDEADBEEF + 10 + iScreenNum ); // TODO
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L153 CHuiControl* effectCntrl = new (ELeave) CHuiCont");
	CHuiControl* effectCntrl = new (ELeave) CHuiControl(aHuiEnv);		    
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L154 CleanupStack::PushL(effectCntrl);");
	CleanupStack::PushL(effectCntrl); 
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L155 effectCntrl->ConstructL();");
	effectCntrl->ConstructL();
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L156 effectCntrl->SetRole(EHuiFullScreenEffectContain");
	effectCntrl->SetRole(EHuiFullScreenEffectContainer);
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L157 iFullscreenEffectControlGroup->AppendL(effectCnt");
	iFullscreenEffectControlGroup->AppendL(effectCntrl);
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L158 CleanupStack::Pop(effectCntrl);");
	CleanupStack::Pop(effectCntrl);
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L159 CHuiCanvasVisual* effectLayout = CHuiCanvasVisua");
	CHuiCanvasVisual* effectLayout = CHuiCanvasVisual::AddNewL(*effectCntrl);            
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L160 effectLayout->SetTagL(KAlfFullScreenEffectContai");
	effectLayout->SetTagL(KAlfFullScreenEffectContainerControlTag);

#ifdef SYMBIAN_BUILD_GCE
#ifndef __WINSCW__
    _LIT(KRDSupport, "c:\\resource\\errrd" );
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL L165 if (CHuiStatic::FsSession().Handle() && BaflUtil");
    if (CHuiStatic::FsSession().Handle() && BaflUtils::FileExists( CHuiStatic::FsSession(), KRDSupport ))
        {
        iFpsControlGroup = &aHuiEnv.NewControlGroupL(0xDEADBEEF + 20 + iScreenNum); // TODO
    	
    	CHuiControl* fpsCntrl = new (ELeave) CHuiControl(aHuiEnv);	    
	    CleanupStack::PushL(fpsCntrl);
	    fpsCntrl->ConstructL();
	    fpsCntrl->SetRole(EHuiFpsIndicatorContainer);
	    iFpsControlGroup->AppendL(fpsCntrl);
	    CleanupStack::Pop(fpsCntrl);
        
        // FPS Counter with hitchcock drawing
        iFPSText = CHuiTextVisual::AddNewL(*fpsCntrl, NULL);
        iFPSText->SetColor(KRgbBlue);
        iFPSText->SetFlag(EHuiVisualFlagManualLayout);
        iFPSText->SetPos(THuiRealPoint(300,20)); // could be adjusted
        iFPSText->SetSize(THuiRealSize(50,50));
        }
#endif
#endif
RDebug::Printf("PH: alf: CAlfScreen::CommonConstructL done");
	}
	

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 
TSize CAlfScreen::Size() const
    {
    return iDisplay->VisibleArea().Size();    
    }

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 
CAlfScreen::~CAlfScreen() 
	{
	// this deletes also control and layout
	delete iFullscreenEffectControlGroup; 
	
	// this deletes also control and layout
	delete iFloatingSpriteControlGroup;
	
	delete iFpsControlGroup;
	
	delete iDisplay;
	iControlGroups.Close();
	
	delete iCoeControl;
	
	delete iSwRenderingTarget;
	};

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 
void CAlfScreen::SetVisualTreeVisibilityChanged(TBool aChanged)
    {
    if (aChanged && iDisplay)
        {
        iDisplay->Env().ContinueRefresh();   // OURS: was SetDirty(): one window event does not repaint the whole display; the bridge marks it dirty when the layout has changed
        }
    iVisualTreeVisibilityChanged = aChanged;    
    }

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 
TBool CAlfScreen::IsVisualTreeVisibilityChanged()
    {
    return iVisualTreeVisibilityChanged;    
    }
     
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 
TInt CAlfScreen::FixedControlGroupCount() const
    {
    return !iFpsControlGroup ? 
        KAlfNumberOfFixedControlGroups :
        KAlfNumberOfFixedControlGroups + 1;
    }

