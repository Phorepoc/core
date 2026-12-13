// Copyright (c) 2009-2010 Nokia Corporation and/or its subsidiary(-ies).
//
// Permission is hereby granted, free of charge, to any person obtaining a
// copy of this software and/or associated documentation files (the
// "Materials"), to deal in the Materials without restriction, including
// without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Materials, and to
// permit persons to whom the Materials are furnished to do so, subject to
// the following conditions:
//
// The above copyright notice and this permission notice shall be included
// in all copies or substantial portions of the Materials.
//
// THE MATERIALS ARE PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
// EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
// MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
// IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
// CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
// TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
// MATERIALS OR THE USE OR OTHER DEALINGS IN THE MATERIALS.
//
// Description:
// Display Channel adaptation for owfscreen
//
// OURS (2026-10-09): a copy of oss.FCL.sf.os.graphics/graphicscomposition/openwfcompositionengine/adaptation/src/
// Platform/Graphics/symbian/owfnotifications.cpp with ONE change: a source update (a SurfaceUpdateSession submit)
// WAKES the composer thread. The 2010 code only counted it (sourceUpdateCount) and the composer thread noticed at
// its next AUTO_COMPOSE_DELAY (15 ms) poll -- a compose cycle was 15 ms of waiting + the compose, 34 frames/s on
// the device whatever the GPU did. emitter/components.py "libwfc" drops the 2010 file and compiles this one.
//
#include "WF/wfc.h"
#include "wfcstructs.h"
#include "wfcdevice.h"

#include "wfcdevice.h"
#include "wfcelement.h"
#include "wfccontext.h"
#include "wfcimageprovider.h"

#include "owfarray.h"
#include "owfmemory.h"
#include "owfmutex.h"
#include "owfscreen.h"
#include "owftypes.h"
#include "owfobject.h"

#include "owfdebug.h"

#include "owfnotifications.h"
#include <graphics/symbianstream.h>
#include <e32debug.h>
#include <e32atomics.h>
#include <hal.h>
// PH: tracing for the DSA hang hunt: temporary, rate-limited, "PH:" lines go to PhoneLab
static TInt PhCbCount;
static TInt PhUpdCount;
static TUint32 PhUpdT0, PhUpdSum, PhUpdMax;
static TInt PhUpdN;
// FastCounter ticks per microsecond on THIS board (the print assumed a 24 MHz counter: on the x86 counter, around 2.4 GHz, it showed 100 times the real latency)
static TUint32 PhTicksPerUs()
	{
	TInt f = 0;
	HAL::Get(HAL::EFastCounterFrequency, f);
	return f >= 1000000 ? TUint32(f / 1000000) : 1;
	}
#define PH_EARLY(counter) (++(counter) <= 60 || (counter) % 200 == 0)

// OURS: wake the composer thread (WFC_Context_ComposerThread, wfccontext.c) out of its AUTO_COMPOSE_DELAY wait so
// that WFC_Context_AutoComposer composes this update NOW. The id is none of the WFC_MESSAGE_* values: the thread's
// switch has no case for it and does nothing but return from the wait.
// At most ONE wake is ever queued (2026-12-11): the queue (owfmessagequeue.cpp) holds 16 messages and Send BLOCKS when
// it is full. A wake per content update from several streams (3 EGL window surfaces at ~74 swaps/s) outran the composer
// (one message per loop): the queue filled and the surface update server thread blocked in Send for good -- every
// SubmitUpdate client, and with them the screen, froze. The composer clears the flag (owfSymWakeTaken) before it
// composes, so an update arriving during the composition queues the next wake.
static const OWFuint KOwfSymWakeComposer = 0x5A57;
// EKA2's atomics (e32atomics.h, exported by euser on every architecture), not GCC's __sync builtins: on 32-bit ARM those
// are library calls the image has no provider for -- the link stub panicked the surface update server EUSRNIMP
static volatile TUint32 owfSymWakePending = 0;
extern "C" void owfSymWakeTaken(void)
{
    __e32_atomic_store_ord32(&owfSymWakePending, 0);
}
static void owfSymWakeComposer(WFC_CONTEXT* context)
{
    TUint32 idle = 0;
    if (context && context->activationState == WFC_CONTEXT_STATE_ACTIVE &&
        __e32_atomic_cas_ord32(&owfSymWakePending, &idle, 1))
    {
        OWF_Message_Send(&context->composerQueue, KOwfSymWakeComposer, NULL);
    }
}

#include "owfdisplaycontext.h"

#ifdef __cplusplus
extern "C" {
#endif

static void
owfSymContextSourceStreamUpdated(SymbianStreamType stream,
                                 OWFint event,
                                 void* data,
                                 void* param);

static void
owfSymDeviceSetUpdateFlags(WFC_CONTEXT* context, OWFNativeStreamType stream, WFCint updateFlags);

static WFCint
owfSymDeviceProcessAllCallBacks(WFC_CONTEXT* context, WFCint events);

static void
owfSymDeviceSetVisibilityState(WFC_CONTEXT* context, OWFNativeStreamType stream, WFCint visibility);

static OWFint owfGetScreenNumber(WFC_CONTEXT* context)
{
    OWF_ASSERT(context);
    return context->type == WFC_CONTEXT_TYPE_ON_SCREEN ? context->screenNumber : -context->handle;
}

static void
owfSymContextSourceStreamUpdated(SymbianStreamType stream,
                                 OWFint event,
                                 void* data,
                                 void* param)
{
    OWF_ASSERT(data);

    (void) stream; /* suppress compiler warning */
 
    switch (event)
    {
    case ESOWF_ObserverReturnDefaultEvent:
        if (param)
        {
            SYMOWF_DEFAULT_EVENT_PARAM* parameter = (SYMOWF_DEFAULT_EVENT_PARAM*) param;
            if ((parameter->length) == sizeof(SYMOWF_DEFAULT_EVENT_PARAM))
            {
                parameter->event = ESOWF_EventUpdated;
            }
        }
        return;
        
    case ESOWF_EventUpdated:
        {
            WFC_CONTEXT*            context = NULL;
            context = CONTEXT(data);
            OWF_ASSERT(context);
            OWF_ASSERT(context->device);
            
            OWFDisplayContext *pDispCtx = _OWF_DISPLAYCONTEXT(context->displayContext);
            
            if (param)
                {
                SYMOWF_CONTENT_UPDATED_PARAM* parameter = (SYMOWF_CONTENT_UPDATED_PARAM*) param;
                OWFNativeStreamType owfStream = (OWFNativeStreamType) stream;
                
                if ((parameter->length) == sizeof(SYMOWF_CONTENT_UPDATED_PARAM))
                    {
                        switch (parameter->id)
                            {
                            case SYM_CONTENT_UPDATE_BEGIN:
                                {
                                    OWF_Mutex_Lock(&context->updateFlagMutex);
                                    NFPRINT(("+++ BEGIN CONTENT UPDATE"));
                                    
                                    parameter->immediateAvailable = 0;
                                    parameter->immediateVisibility = SYM_CONTENT_VISIBLE_NOT_SET;
                                    if (PH_EARLY(PhUpdCount))
                                        RDebug::Printf("PH: wfc content update BEGIN stream=%08x composing=%d prevCommit=%d", (TUint)owfStream, (TInt)pDispCtx->iCompositionOngoing, (TInt)pDispCtx->iPreviousCommit);
                                    // OURS (2026-11-22, Big Roll freeze): also complete "available" at once while the context is
                                    // PASSIVE. ALF's COpenWfcWrapper pauses composition (WFC_MESSAGE_DEACTIVATE) inside a wserv
                                    // render-stage Begin..End and only resumes it at End -> Compose; End waits for the ALF
                                    // frame callback, so a DSA Request handled in between (CScreen::ClearDsaSurface ->
                                    // CScreenDeviceHelper::Update, a synchronous NotifyWhenAvailable wait in the Wserv thread)
                                    // waited for a composition only Wserv itself could restart: Wserv + the app hung for good.
                                    // A passive context reads no buffers, so the buffer IS available; the update flags below
                                    // still make the resumed composition show the content.
                                    if (context->device &&
                                        (context->activationState == WFC_CONTEXT_STATE_PASSIVE ||
                                         (pDispCtx->iCompositionOngoing &&
                                          pDispCtx->iPreviousCommit == SYM_CONTENT_PREVIOUS_COMMIT_FALSE)))
                                    {
                                        TInt i = 0;
                                        parameter->immediateAvailable = 1;
                                        parameter->serialNumber = pDispCtx->iSerialNumber;
                                        for (i = 0; i < context->device->providers.length; i++)
                                        {
                                            WFC_IMAGE_PROVIDER* provider;
    
                                            provider = IMAGE_PROVIDER(OWF_Array_GetItemAt(&context->device->providers, i));
                                            
                                            if (provider->type == WFC_IMAGE_SOURCE && 
                                                provider->streamHandle == owfStream && 
                                                context == provider->owner)
                                            {
                                                parameter->immediateVisibility = provider->contentVisible;
                                                break;
                                            }
                                        }
                                    }
                                    //the mutex is acquired!
                                }
                                return;
                                
                            case SYM_CONTENT_UPDATE_END:
                                { static TInt PhUi = 0; if ((parameter->par & 0xff00) != 0x100 && PhUi < 400) { ++PhUi; RDebug::Printf("PH: wfc UI-class update END stream=%08x flags=%x #%d", (TUint)owfStream, (TUint)parameter->par, PhUi); } }
                                if (PH_EARLY(PhUpdCount))
                                    RDebug::Printf("PH: wfc content update END stream=%08x flags=%x n=%d", (TUint)owfStream, (TUint)parameter->par, PhUpdCount);
                                PhUpdT0 = User::FastCounter();
                                ++context->sourceUpdateCount;
                                pDispCtx->iEventServerUpdate |= parameter->par;
                                owfSymDeviceSetUpdateFlags(context, owfStream, parameter->par);
                                OWF_Mutex_Unlock(&context->updateFlagMutex);
                                NFPRINT(("+++ END CONTENT UPDATE"));
                                owfSymWakeComposer(context);
                                break;

                            case SYM_CONTENT_UPDATE:
                                if (PH_EARLY(PhUpdCount))
                                    RDebug::Printf("PH: wfc content update stream=%08x flags=%x n=%d", (TUint)owfStream, (TUint)parameter->par, PhUpdCount);
                                NFPRINT(("+++ CONTENT UPDATE"));
                                OWF_Mutex_Lock(&context->updateFlagMutex);
                                ++context->sourceUpdateCount;
                                pDispCtx->iEventServerUpdate |= parameter->par;
                                owfSymDeviceSetUpdateFlags(context, owfStream, parameter->par);
                                OWF_Mutex_Unlock(&context->updateFlagMutex);
                                owfSymWakeComposer(context);
                                break;
                            default:
                                break;
                            }
                    }
                else
                    {
                    NFPRINT(("+++ WFC_Context_SourceStreamUpdated parameter length error(%d)",
                            parameter->length));
                    
                    }
                }
            else
                {
                // Old, legacy, behaviour, not sure if really needed
                NFPRINT(("+++ LEGACY CONTENT UPDATE"));
                OWF_Mutex_Lock(&context->updateFlagMutex);
                ++context->sourceUpdateCount;
                OWF_Mutex_Unlock(&context->updateFlagMutex);
                owfSymWakeComposer(context);   // OURS: the composer's idle poll backs off now (wfccontext.c)
                }
        }
        return;
    default:
        return;
    }
}

static void
owfSymDeviceSetUpdateFlags(WFC_CONTEXT* context, OWFNativeStreamType stream, WFCint updateFlags)
{
    WFC_DEVICE* device = NULL;
    WFCint      i;
    
    OWF_ASSERT(context && (context->device));

    device = context->device;
    
    for (i = 0; i < device->providers.length; i++)
    {
        WFC_IMAGE_PROVIDER* provider = IMAGE_PROVIDER(OWF_Array_GetItemAt(&device->providers, i));
    
        if (provider->type == WFC_IMAGE_SOURCE && provider->streamHandle == stream && context == provider->owner)
        {
            NFPRINT(("+++ owfSymDeviceSetUpdateFlags set context updated stream(0x%x) provider(0x%x) flags(0x%x)", stream, provider, updateFlags));
            provider->contentUpdated |= updateFlags;
        }
    }
}

static void
owfSymDeviceSetVisibilityState(WFC_CONTEXT* context, OWFNativeStreamType stream, WFCint visibility)
{
    WFC_DEVICE* device = NULL;
    WFCint      i;
    
    OWF_ASSERT(context && (context->device));

    device = context->device;
    
    for (i = 0; i < device->providers.length; i++)
    {
        WFC_IMAGE_PROVIDER* provider = IMAGE_PROVIDER(OWF_Array_GetItemAt(&device->providers, i));
        
        if (provider->type == WFC_IMAGE_SOURCE && provider->streamHandle == stream && context == provider->owner)
        {
            provider->contentVisible = visibility;
        }
    }
}

static WFCint
owfSymDeviceProcessAllCallBacks(WFC_CONTEXT* context, WFCint events)
{
    WFC_DEVICE* device = NULL;
    WFCint      i;
    WFCint newMask = 0;
    NFPRINT(("+++ START owfSymDeviceProcessAllCallBacks events=0x%x", events));
    
    if (!context || !(context->device))
    {
        return newMask;
    }
    device = context->device;
    
    OWFDisplayContext *pDispCtx = _OWF_DISPLAYCONTEXT(context->displayContext);

    TBool phLog = EFalse;
    for (i = 0; i < device->providers.length; i++)
    {
        WFC_IMAGE_PROVIDER* p = IMAGE_PROVIDER(OWF_Array_GetItemAt(&device->providers, i));
        if (p->type == WFC_IMAGE_SOURCE && (p->contentUpdated & events))
            phLog = ETrue;
    }
    if (phLog && PH_EARLY(PhCbCount))
        RDebug::Printf("PH: wfc callbacks n=%d events=%x providers=%d", PhCbCount, (TUint)events, (TInt)device->providers.length);
    for (i = 0; i < device->providers.length; i++)
    {
        WFC_IMAGE_PROVIDER* source = IMAGE_PROVIDER(OWF_Array_GetItemAt(&device->providers, i));
        
        if (phLog && PhCbCount <= 60 && source->type == WFC_IMAGE_SOURCE && (source->contentUpdated & events))
            RDebug::Printf("PH: wfc provider stream=%08x visible=%d owner=%d updated=%x composed=%d", (TUint)source->streamHandle,
                (TInt)source->contentVisible, (TInt)(context == source->owner), (TUint)source->contentUpdated, (TInt)source->composed);
        if (source->contentVisible == SYM_CONTENT_VISIBLE_NOT_SET)
        {
            source->contentVisible = SYM_CONTENT_NOT_VISIBLE;
        }
        
        NFPRINT(("+++ owfSymDeviceProcessAllCallBacks provider=0x%x v=%d t=%d o=%d u=0x%x c=0x%x ", 
                 source, 
                 source->contentVisible == SYM_CONTENT_VISIBLE, 
                 source->type == WFC_IMAGE_SOURCE, 
                 context == source->owner,
                 source->contentUpdated,
                 source->composed));
        
        if (source->contentVisible == SYM_CONTENT_VISIBLE && 
            source->type == WFC_IMAGE_SOURCE && 
            context == source->owner && 
            source->contentUpdated & events &&
            source->composed)
        {
            NFPRINT(("+++ START owfSymDeviceProcessAllCallBacks process all notifications handle=0x%x", 
                    source->streamHandle));
            if (PhCbCount <= 60)
                RDebug::Printf("PH: wfc process-notifications stream=%08x", (TUint)source->streamHandle);
        
            SymbianStreamProcessNotifications((SymbianStreamType)source->streamHandle, 
                                              events & source->contentUpdated, 
                                              owfGetScreenNumber(context),
                                              pDispCtx->iSerialNumber,
                                              &newMask);

            source->visited |= events;
        
            source->contentUpdated &= ~events;
            source->contentUpdated |= newMask;
            source->composed = 0;
        }
    }
    
    for (i = 0; i < device->providers.length; i++)
    {
        WFC_IMAGE_PROVIDER* source = IMAGE_PROVIDER(OWF_Array_GetItemAt(&device->providers, i));
        
        if (!source->visited && 
            source->type == WFC_IMAGE_SOURCE && 
            context == source->owner && 
            (source->contentUpdated & events))
        {
            NFPRINT(("+++ START owfSymDeviceProcessAllCallBacks check visible handle=0x%x", 
                    source->streamHandle));
                if (PhCbCount <= 60)
                    RDebug::Printf("PH: wfc check-visible stream=%08x", (TUint)source->streamHandle);
                SymbianStreamCheckVisible((SymbianStreamType)source->streamHandle,
                                          events & source->contentUpdated,
                                          owfGetScreenNumber(context),
                                          pDispCtx->iSerialNumber);
                
                source->contentUpdated &= ~events;
            }
        source->visited = 0;
    }
    
    return newMask;
}


OWF_API_CALL OWFboolean
owfSymDeviceInitialise(WFC_IMAGE_PROVIDER* source)
{
    WFC_CONTEXT* context = NULL;
    WFC_DEVICE* device = NULL;
    WFCint i = 0;
    OWFNativeStreamType stream;
    
    if (!source || !(source->owner) || ! (((WFC_CONTEXT*)source->owner)->device))
    {
        return OWF_FALSE;
    }
   
    context = (WFC_CONTEXT*)source->owner;
    device = context->device;
    
    if (source->type == WFC_IMAGE_MASK)
    {
        return OWF_TRUE;
    }
    
    stream = source->streamHandle;
    
    source->contentVisible = SYM_CONTENT_VISIBLE_NOT_SET;
    source->visited = 0;
    source->composed = 0;
    
    // forward check to copy the visibility state
    for (i = 0; i < device->providers.length; i++)
    {
        WFC_IMAGE_PROVIDER* provider = IMAGE_PROVIDER(OWF_Array_GetItemAt(&device->providers, i));
        
        if (provider->type == WFC_IMAGE_SOURCE && provider->streamHandle == stream && context == provider->owner)
        {
            source->contentVisible = provider->contentVisible;
            break;
        }
    }
    
    SymbianStreamAddExtendedObserver((SymbianStreamType)source->streamHandle, 
                                  owfSymContextSourceStreamUpdated, 
                                  context, 
                                  owfGetScreenNumber(context),
                                  ESOWF_EventUpdated);
    return OWF_TRUE;

}

OWF_API_CALL void
owfSymDeviceDestroy(WFC_DEVICE* device, WFC_IMAGE_PROVIDER* source, WFCint position)
{
    WFCint i = 0;
    OWFboolean foundAnotherSource = OWF_FALSE;

    OWF_ASSERT(device);
    OWF_ASSERT(source);

    if (source->type == WFC_IMAGE_SOURCE)
    {
        OWFNativeStreamType  stream = source->streamHandle;
        WFC_CONTEXT* context = (WFC_CONTEXT*)source->owner;
        OWF_ASSERT(context);
        for (i = 0; i < device->providers.length; i++)
        {
            if (i != position)
            {
                WFC_IMAGE_PROVIDER* newObject = (WFC_IMAGE_PROVIDER*)(OWF_Array_GetItemAt(&device->providers, i));
                if ((stream == newObject->streamHandle) && 
                    (context == newObject->owner) && 
                    (newObject->type == WFC_IMAGE_SOURCE))
                {
                    foundAnotherSource = OWF_TRUE;
                    break;
                }
            }
        }
        
        if (!foundAnotherSource)
        {
        WFCint screenNumber = owfGetScreenNumber(context);
        SymbianStreamRemoveObserver((SymbianStreamType)stream,
                                            context,
                                            ESOWF_EventUpdated);
        }
    }
}

OWF_API_CALL OWFboolean
owfSymElementNotifications(WFC_CONTEXT* context, WFC_ELEMENT* element)
{
    WFC_IMAGE_PROVIDER* source = NULL;
    OWFNativeStreamType stream = OWF_INVALID_HANDLE;
    
    OWF_ASSERT(context && element && (context->device) && (element->source));
    
    source = IMAGE_PROVIDER(element->source);
    
    if (source->type != WFC_IMAGE_SOURCE)
    {
        return OWF_TRUE;
    }
    
    OWF_Mutex_Lock(&context->updateFlagMutex);
    source->composed = source->contentUpdated | ESOWF_EventComposed;
    NFPRINT(("+++ END owfSymElementNotifications composed s=0x%x u=0x%x", source, source->composed));
    
    if (source->contentVisible != SYM_CONTENT_VISIBLE_NOT_SET)
    {
        OWF_Mutex_Unlock(&context->updateFlagMutex);
        return OWF_TRUE;
    }
    
    stream = source->streamHandle;
    
    if (!element->skipCompose)
        {
        owfSymDeviceSetVisibilityState(context, stream, SYM_CONTENT_VISIBLE);
        }
    
    OWF_Mutex_Unlock(&context->updateFlagMutex);
    
    return OWF_TRUE;
}

OWF_API_CALL void
owfSymDeviceResetVisibilityState(WFC_CONTEXT* context)
{
    WFC_DEVICE* device = NULL;
    WFCint      i;
    
    OWF_ASSERT(context && (context->device));

    device = context->device;
    
    OWFDisplayContext *pDispCtx = _OWF_DISPLAYCONTEXT(context->displayContext);
    
    OWF_Mutex_Lock(&context->updateFlagMutex);
    pDispCtx->iPreviousCommit = SYM_CONTENT_PREVIOUS_COMMIT_TRUE;
    context->sourceUpdateCount++;
    for (i = 0; i < device->providers.length; i++)
    {
        WFC_IMAGE_PROVIDER* provider = IMAGE_PROVIDER(OWF_Array_GetItemAt(&device->providers, i));
        
        if (context == provider->owner)
        {
            provider->contentVisible = SYM_CONTENT_VISIBLE_NOT_SET;
        }
    }
    OWF_Mutex_Unlock(&context->updateFlagMutex);
}

OWF_API_CALL WFCint
owfSymProcessAllNotifications(WFC_CONTEXT* context)
{
    WFCint newContextUpdateEvents = 0;
    
    if (!context )
    {
        NFPRINT(("+++ END owfSymProcessAllNotifications (context = 0)"));
        return 0;
    }
    
    OWFDisplayContext *pDispCtx = _OWF_DISPLAYCONTEXT(context->displayContext);
    
    NFPRINT(("+++ START owfSymProcessAllNotifications events=0x%x", pDispCtx->iEventServerUpdate));
    if (PhUpdT0)
    {
        // r34: update-end to compose-complete latency (FastCounter ticks), every 60 updates
        const TUint32 d = User::FastCounter() - PhUpdT0;
        PhUpdT0 = 0;
        PhUpdSum += d;
        if (d > PhUpdMax) PhUpdMax = d;
        if (++PhUpdN == 60)
        {
            RDebug::Printf("PH: wfc update->composed avg %u us max %u us (60 updates)", PhUpdSum / 60 / PhTicksPerUs(), PhUpdMax / PhTicksPerUs());
            PhUpdN = 0; PhUpdSum = 0; PhUpdMax = 0;
        }
    }
    OWF_Mutex_Lock(&context->updateFlagMutex);
    pDispCtx->iCompositionOngoing = WFC_FALSE;
    
    if (pDispCtx->iEventServerUpdate || pDispCtx->iPreviousCommit == SYM_CONTENT_PREVIOUS_COMMIT_TRUE)
    {
        newContextUpdateEvents |= owfSymDeviceProcessAllCallBacks(context, pDispCtx->iEventServerUpdate);
    
        pDispCtx->iEventServerUpdate = newContextUpdateEvents;
        
        if (newContextUpdateEvents)
        {
            context->sourceUpdateCount++;
        }
    }
    
    pDispCtx->iPreviousCommit = SYM_CONTENT_PREVIOUS_COMMIT_FALSE;
    OWF_Mutex_Unlock(&context->updateFlagMutex);
    
    NFPRINT(("+++ END owfSymProcessAllNotifications newEvents=0x%x", newContextUpdateEvents));
    return newContextUpdateEvents;
}

#ifdef __cplusplus
}
#endif

