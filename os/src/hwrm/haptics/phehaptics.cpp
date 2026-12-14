// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// phehaptics.cpp -- OURS: the HWRM haptics stack's two board plug-ins, which the 2010 release does not have (Nokia's were
// Immersion's VibeTonz packetizer + adaptation; the release's only adaptation, tsrc/hapticstestplugins, is SFL v1.0):
//   * a packetizer (CHWRMHapticsPacketizer, hwrmhapticspacketizer.h): encodes the client's requests and decodes the replies.
//     It runs in every haptics client (a 32-bit app too: the SoP64 bin32 set has this DLL) and in the haptics server.
//   * an adaptation (CHWRMHapticsPluginService, hwrmhapticspluginservice.h): answers each request in the haptics server
//     and drives the board's vibra motor through the power HAL (phhal.h EPhHalPowerVibra), as src/hwrm/VibraPlugin.cpp.
// Both ends are ours, so the packet format between them is ours too (below). The platform's CenRep 0x200184B9 (the
// release's hwrmhaptics/data/200184B9.txt) names the implementations per logical actuator: packetizer 0x20021207 and
// adaptation 0x2001CB6E for Any + Device -- this DLL implements those uids, so the configuration stays the platform's. The motor is on/off only: an effect with a magnitude runs the motor for
// its duration (an IVT effect = one short pulse); queries answer with this device's fixed capabilities.
//
// Request:  [u8 op][i32 args...][payload bytes]        (op = TOp)
// Reply:    [u8 op][i32 status][i32 n]{[i32 len][bytes]}*n   inside CHWRMHapticsRespData (the plug-in manager's frame)
// Each reply item is written by the haptics server into the client's IPC argument 1 + i (an i32 = a TPckg<TInt>).

#include <e32base.h>
#include <e32svr.h>
#include <u32std.h>
#include <s32mem.h>
#include <badesca.h>
#include <ecom/implementationproxy.h>
#include <ecom/ecom.h>
#include <hwrmhaptics.h>
#include <hwrmhapticspacketizer.h>
#include <hwrmhapticspluginservice.h>
#include <hwrmhapticsrespdata.h>
#include <hwrmhapticseffectdatagetter.h>
#include "../../phorepoc/inc/phhal.h"

namespace {

enum TOp
    {
    EOpOpen = 1, EOpClose, EOpPlayMagSweep, EOpPlayPeriodic, EOpModifyMagSweep, EOpModifyPeriodic, EOpPause, EOpResume,
    EOpStop, EOpStopAll, EOpPlayIvt, EOpCreateStream, EOpDestroyStream, EOpStreamSample, EOpGetEffectState,
    EOpSetPropBool, EOpSetPropInt, EOpSetPropString, EOpSetLicense, EOpGetPropBool, EOpGetPropInt, EOpGetPropString,
    EOpGetCapInt, EOpGetCapString
    };

const TInt KInfinite = KMaxTInt;            // InfiniteRepeat / InfiniteDuration
const TInt KDeviceHandle = 1;
const TInt KIvtPulseMs = 40;                // an IVT (timeline) effect: one short pulse (the motor has no waveform control)
const TInt KMaxEffectMs = 30000;
_LIT8(KDeviceName, "Phorepoc vibra");

void PutInt(TDes8& aBuf, TInt aValue) { aBuf.Append(TPckgC<TInt>(aValue)); }

TInt Begin(RBuf8& aBuffer, TOp aOp, TInt aExtra = 0)
    {
    aBuffer.Close();
    const TInt r = aBuffer.Create(1 + 8 * sizeof(TInt) + aExtra);
    if (r == KErrNone)
        aBuffer.Append(TUint8(aOp));
    return r;
    }

TInt GetInt(const TDesC8& aData, TInt aIndex)	// the aIndex'th i32 after the op byte
    {
    const TInt pos = 1 + aIndex * sizeof(TInt);
    if (aData.Length() < pos + (TInt)sizeof(TInt))
        return 0;
    TInt v;
    Mem::Copy(&v, aData.Ptr() + pos, sizeof(TInt));
    return v;
    }

TInt Encode4(RBuf8& aBuffer, TOp aOp, TInt a0, TInt a1 = 0, TInt a2 = 0, TInt a3 = 0, const TDesC8& aPayload = KNullDesC8)
    {
    const TInt r = Begin(aBuffer, aOp, aPayload.Length());
    if (r != KErrNone)
        return r;
    PutInt(aBuffer, a0); PutInt(aBuffer, a1); PutInt(aBuffer, a2); PutInt(aBuffer, a3);
    aBuffer.Append(aPayload);
    return KErrNone;
    }

}

// ---------------------------------------------------------------------------------------------------------------------
// the packetizer

class CPheHapticsPacketizer : public CHWRMHapticsPacketizer
    {
public:
    static CPheHapticsPacketizer* NewL() { return new (ELeave) CPheHapticsPacketizer; }	// (no construction parameters)
    TInt EncOpenDeviceReq(THWRMLogicalActuators aActuator, RBuf8& aB) { return Encode4(aB, EOpOpen, aActuator); }
    TInt EncCloseDeviceReq(TInt aH, RBuf8& aB) { return Encode4(aB, EOpClose, aH); }
    TInt EncPlayMagSweepEffectReq(TInt aH, CHWRMHaptics::THWRMHapticsMagSweepEffect aE, RBuf8& aB)
        { return Encode4(aB, EOpPlayMagSweep, aH, 0, aE.iDuration, aE.iMagnitude); }
    TInt EncPlayPeriodicEffectReq(TInt aH, CHWRMHaptics::THWRMHapticsPeriodicEffect aE, RBuf8& aB)
        { return Encode4(aB, EOpPlayPeriodic, aH, 0, aE.iDuration, aE.iMagnitude); }
    TInt EncModifyPlayingMagSweepEffectReq(TInt aH, TInt aEh, CHWRMHaptics::THWRMHapticsMagSweepEffect aE, RBuf8& aB)
        { return Encode4(aB, EOpModifyMagSweep, aH, aEh, aE.iDuration, aE.iMagnitude); }
    TInt EncModifyPlayingPeriodicEffectReq(TInt aH, TInt aEh, CHWRMHaptics::THWRMHapticsPeriodicEffect aE, RBuf8& aB)
        { return Encode4(aB, EOpModifyPeriodic, aH, aEh, aE.iDuration, aE.iMagnitude); }
    TInt EncPausePlayingEffectReq(TInt aH, TInt aEh, RBuf8& aB) { return Encode4(aB, EOpPause, aH, aEh); }
    TInt EncResumePausedEffectReq(TInt aH, TInt aEh, RBuf8& aB) { return Encode4(aB, EOpResume, aH, aEh); }
    TInt EncStopPlayingEffectReq(TInt aH, TInt aEh, RBuf8& aB) { return Encode4(aB, EOpStop, aH, aEh); }
    TInt EncStopAllPlayingEffectsReq(TInt aH, RBuf8& aB) { return Encode4(aB, EOpStopAll, aH); }
    TInt EncPlayEffectIncludeEffectDataReq(TInt aH, const TDesC8&, TInt aIndex, RBuf8& aB)
        { return Encode4(aB, EOpPlayIvt, aH, aIndex, 1); }
    TInt EncPlayEffectRepeatIncludeEffectDataReq(TInt aH, const TDesC8&, TInt aIndex, TUint8 aRepeat, RBuf8& aB)
        { return Encode4(aB, EOpPlayIvt, aH, aIndex, aRepeat + 1); }
    TInt EncPlayEffectRepeatNoDataReq(TInt aH, TInt aIndex, TUint8 aRepeat, RBuf8& aB)
        { return Encode4(aB, EOpPlayIvt, aH, aIndex, aRepeat + 1); }
    TInt EncPlayEffectNoDataReq(TInt aH, TInt aIndex, RBuf8& aB) { return Encode4(aB, EOpPlayIvt, aH, aIndex, 1); }
    TInt EncCreateStreamingEffectReq(TInt aH, RBuf8& aB) { return Encode4(aB, EOpCreateStream, aH); }
    TInt EncDestroyStreamingEffectReq(TInt aH, TInt aEh, RBuf8& aB) { return Encode4(aB, EOpDestroyStream, aH, aEh); }
    TInt EncPlayStreamingSampleReq(TInt aH, const TDesC8&, TInt aEh, RBuf8& aB)
        { return Encode4(aB, EOpStreamSample, aH, aEh); }
    TInt EncPlayStreamingSampleWithOffsetReq(TInt aH, const TDesC8&, TInt aOffset, TInt aEh, RBuf8& aB)
        { return Encode4(aB, EOpStreamSample, aH, aEh, aOffset); }
    TInt EncGetEffectStateReq(TInt aH, TInt aEh, RBuf8& aB) { return Encode4(aB, EOpGetEffectState, aH, aEh); }
    TInt EncSetDevicePropertyBoolReq(TInt aH, TBool aV, TInt aType, RBuf8& aB)
        { return Encode4(aB, EOpSetPropBool, aH, aType, aV); }
    TInt EncSetDevicePropertyIntReq(TInt aH, TInt aV, TInt aType, RBuf8& aB)
        { return Encode4(aB, EOpSetPropInt, aH, aType, aV); }
    TInt EncSetDevicePropertyStringReq(TInt aH, const TDesC8& aV, TInt aType, RBuf8& aB)
        { return Encode4(aB, EOpSetPropString, aH, aType, 0, 0, aV); }
    TInt EncSetPlatformLicenseKeyReq(TInt aH, RBuf8& aB) { return Encode4(aB, EOpSetLicense, aH); }
    TInt EncGetDevicePropertyBoolReq(TInt aH, TInt aType, RBuf8& aB) { return Encode4(aB, EOpGetPropBool, aH, aType); }
    TInt EncGetDevicePropertyIntReq(TInt aH, TInt aType, RBuf8& aB) { return Encode4(aB, EOpGetPropInt, aH, aType); }
    TInt EncGetDevicePropertyStringReq(TInt aH, TInt aType, RBuf8& aB) { return Encode4(aB, EOpGetPropString, aH, aType); }
    TInt EncGetDeviceCapabilityIntReq(TInt aH, TInt aType, RBuf8& aB) { return Encode4(aB, EOpGetCapInt, aH, aType); }
    TInt EncGetDeviceCapabilityStringReq(TInt aH, TInt aType, RBuf8& aB) { return Encode4(aB, EOpGetCapString, aH, aType); }

    CDesC8ArraySeg* DecodeMessageL(const TDesC8& aData, TInt& aStatus)
        {
        CDesC8ArraySeg* items = new (ELeave) CDesC8ArraySeg(2);
        CleanupStack::PushL(items);
        aStatus = KErrCorrupt;
        if (aData.Length() >= 1 + 2 * (TInt)sizeof(TInt))
            {
            aStatus = GetInt(aData, 0);
            const TInt n = GetInt(aData, 1);
            TInt pos = 1 + 2 * sizeof(TInt);
            for (TInt i = 0; i < n && pos + (TInt)sizeof(TInt) <= aData.Length(); ++i)
                {
                TInt len;
                Mem::Copy(&len, aData.Ptr() + pos, sizeof(TInt));
                pos += sizeof(TInt);
                if (len < 0 || pos + len > aData.Length())
                    {
                    aStatus = KErrCorrupt;
                    break;
                    }
                items->AppendL(aData.Mid(pos, len));
                pos += len;
                }
            if (aData[0] == EOpOpen && aStatus == KErrNone && items->MdcaCount() > 0
                && items->MdcaPoint(0).Length() == sizeof(TInt))
                Mem::Copy(&iDeviceHandle, items->MdcaPoint(0).Ptr(), sizeof(TInt));
            }
        CleanupStack::Pop(items);
        return items;
        }
    TInt DeviceHandle() { return iDeviceHandle; }
    TInt InfiniteRepeat() { return KInfinite; }
    TInt InfiniteDuration() { return KInfinite; }
    TInt MaxEffectNameLength() { return 32; }
    TInt MaxDeviceNameLength() { return 32; }
    TInt MaxCapabilityStringLength() { return 32; }
    TInt MaxPropertyStringLength() { return 32; }
    TInt MaxStreamingSampleSize() { return 255; }
    TInt DefaultDevicePriority() { return 0; }
private:
    TInt iDeviceHandle;
    };

// ---------------------------------------------------------------------------------------------------------------------
// the adaptation

class CPheHapticsAdaptation : public CHWRMHapticsPluginService
    {
    struct TReply { TInt iCommandId; TUint8 iTransId; HBufC8* iData; };
public:
    static CPheHapticsAdaptation* NewL(TAny* aCallback)
        {
        CPheHapticsAdaptation* self = new (ELeave) CPheHapticsAdaptation;
        CleanupStack::PushL(self);
        self->iResponseCallback = static_cast<MHWRMHapticsPluginCallback*>(aCallback);
        self->iSend = new (ELeave) CAsyncCallBack(TCallBack(SendReplies, self), CActive::EPriorityStandard);
        self->iOff = CPeriodic::NewL(CActive::EPriorityStandard);
        CleanupStack::Pop(self);
        return self;
        }
    ~CPheHapticsAdaptation()
        {
        Motor(EFalse);
        delete iOff;
        delete iSend;
        for (TInt i = 0; i < iReplies.Count(); ++i)
            delete iReplies[i].iData;
        iReplies.Close();
        }

    void ProcessCommandL(TInt aCommandId, TUint8 aTransId, TDesC8& aData)
        {
        // the reply goes out from the scheduler, never from inside this call: the plug-in manager files the transaction
        // only after ProcessCommandL returns, so a reply made here would find none (KErrBadHandle)
        TBuf8<64> items;
        TInt n = 0;
        TInt status = KErrNone;
        const TInt op = aData.Length() ? aData[0] : 0;
        const TInt dur = GetInt(aData, 2), mag = GetInt(aData, 3);
        switch (op)
            {
        case EOpOpen:
            n = Item(items, KDeviceHandle);
            break;
        case EOpPlayMagSweep:
        case EOpPlayPeriodic:
            Run(mag > 0 ? dur : 0);
            n = Item(items, ++iLastEffect);
            break;
        case EOpModifyMagSweep:
        case EOpModifyPeriodic:
            Run(mag > 0 ? dur : 0);
            break;
        case EOpPlayIvt:
            Run(KIvtPulseMs);
            n = Item(items, ++iLastEffect);
            break;
        case EOpCreateStream:
            n = Item(items, ++iLastEffect);
            break;
        case EOpStreamSample:
            Run(KIvtPulseMs);
            break;
        case EOpPause:
        case EOpStop:
        case EOpStopAll:
        case EOpDestroyStream:
        case EOpClose:
            Run(0);
            break;
        case EOpGetEffectState:
            n = Item(items, iOff->IsActive() || iOnForever ? CHWRMHaptics::EHWRMHapticsEffectPlaying
                                                          : CHWRMHaptics::EHWRMHapticsEffectNotPlaying);
            break;
        case EOpGetPropBool:
        case EOpGetPropInt:
            n = Item(items, 0);
            break;
        case EOpGetPropString:
            n = Item(items, KNullDesC8);
            break;
        case EOpGetCapInt:
            n = Item(items, Capability(GetInt(aData, 1)));
            break;
        case EOpGetCapString:
            n = Item(items, GetInt(aData, 1) == CHWRMHaptics::EHWRMHapticsDeviceName ? KDeviceName() : KNullDesC8());
            break;
        case EOpResume:
        case EOpSetPropBool:
        case EOpSetPropInt:
        case EOpSetPropString:
        case EOpSetLicense:
            break;
        default:
            status = KErrNotSupported;
            break;
            }
        TBuf8<96> payload;
        payload.Append(TUint8(op));
        PutInt(payload, status);
        PutInt(payload, n);
        payload.Append(items);
        CHWRMHapticsRespData* resp = CHWRMHapticsRespData::NewLC(KErrNone, payload);
        CBufFlat* buf = CBufFlat::NewL(128);
        CleanupStack::PushL(buf);
        RBufWriteStream w(*buf);
        CleanupClosePushL(w);
        w << *resp;
        w.CommitL();
        CleanupStack::PopAndDestroy(&w);
        TReply r = { aCommandId, aTransId, buf->Ptr(0).AllocL() };
        CleanupStack::PopAndDestroy(buf);
        CleanupStack::PopAndDestroy(resp);
        CleanupStack::PushL(r.iData);
        iReplies.AppendL(r);
        CleanupStack::Pop(r.iData);
        iSend->CallBack();
        }

    void CancelCommandL(TUint8 aTransId, TInt)
        {
        for (TInt i = iReplies.Count() - 1; i >= 0; --i)
            if (iReplies[i].iTransId == aTransId)
                {
                delete iReplies[i].iData;
                iReplies.Remove(i);
                }
        }

private:
    static void Motor(TBool aOn) { UserSvr::HalFunction(EHalGroupPower, EPhHalPowerVibra, (TAny*)(TInt)aOn, 0); }

    // the motor on for aMs (0 = off now, KInfinite = until a stop)
    void Run(TInt aMs)
        {
        iOff->Cancel();
        iOnForever = EFalse;
        if (aMs <= 0)
            {
            Motor(EFalse);
            return;
            }
        Motor(ETrue);
        if (aMs == KInfinite)
            iOnForever = ETrue;
        else
            {
            const TInt us = Min(aMs, KMaxEffectMs) * 1000;
            iOff->Start(us, us, TCallBack(MotorOff, this));
            }
        }
    static TInt MotorOff(TAny* aSelf)
        {
        CPheHapticsAdaptation* self = static_cast<CPheHapticsAdaptation*>(aSelf);
        self->iOff->Cancel();
        Motor(EFalse);
        return KErrNone;
        }

    static TInt Capability(TInt aType)
        {
        switch (aType)
            {
        case CHWRMHaptics::EHWRMHapticsDeviceCategory: return CHWRMHaptics::EHWRMHapticsEmbedded;
        case CHWRMHaptics::EHWRMHapticsNumActuators: return 1;
        case CHWRMHaptics::EHWRMHapticsActuatorType: return CHWRMHaptics::EHWRMHapticsTypeERM;
        case CHWRMHaptics::EHWRMHapticsNumEffectSlots: return 1;
        case CHWRMHaptics::EHWRMHapticsSupportedStyles:
            return CHWRMHaptics::EHWRMHapticsSupportSmooth | CHWRMHaptics::EHWRMHapticsSupportStrong
                | CHWRMHaptics::EHWRMHapticsSupportSharp;
        case CHWRMHaptics::EHWRMHapticsMinPeriod: return 10;
        case CHWRMHaptics::EHWRMHapticsMaxPeriod: return 1000;
        case CHWRMHaptics::EHWRMHapticsMaxEffectDuration: return KMaxEffectMs;
        case CHWRMHaptics::EHWRMHapticsSupportedEffects:
            return CHWRMHaptics::EHWRMHapticsSupportPeriodic | CHWRMHaptics::EHWRMHapticsSupportMagSweep
                | CHWRMHaptics::EHWRMHapticsSupportTimeline;
        case CHWRMHaptics::EHWRMHapticsMaxEnvelopeTime: return 1000;
        default: return 0;
            }
        }

    static TInt Item(TDes8& aItems, TInt aValue) { return Item(aItems, TPckgC<TInt>(aValue)); }
    static TInt Item(TDes8& aItems, const TDesC8& aBytes)
        {
        PutInt(aItems, aBytes.Length());
        aItems.Append(aBytes);
        return 1;
        }

    static TInt SendReplies(TAny* aSelf)
        {
        CPheHapticsAdaptation* self = static_cast<CPheHapticsAdaptation*>(aSelf);
        while (self->iReplies.Count())
            {
            TReply r = self->iReplies[0];
            self->iReplies.Remove(0);
            TRAP_IGNORE(self->iResponseCallback->ProcessResponseL(r.iCommandId, r.iTransId, *r.iData));
            delete r.iData;
            }
        return KErrNone;
        }

    CAsyncCallBack* iSend;
    CPeriodic* iOff;
    RArray<TReply> iReplies;
    TInt iLastEffect;
    TBool iOnForever;
    };

// The effect data getter (interface 0x20021202): the client's CHWRMHaptics construction leaves -5 without exactly one.
// It reads effect definitions out of IVT data (Immersion's file format); the motor plays no IVT effects, so it knows
// no effects: every query answers KErrNotSupported, the count is 0.
class CPheHapticsEffectData : public CHWRMHapticsEffectDataGetter
    {
public:
    static CPheHapticsEffectData* NewL() { return new (ELeave) CPheHapticsEffectData; }
    TInt GetEffectCount(const TDesC8&, TInt& aCount) { aCount = 0; return KErrNone; }
    TInt GetEffectName(const TDesC8&, TInt, TDes8&) { return KErrNotSupported; }
    TInt GetEffectIndexFromName(const TDesC8&, const TDesC8&, TInt&) { return KErrNotSupported; }
    TInt GetEffectType(const TDesC8&, TInt, TInt&) { return KErrNotSupported; }
    TInt GetMagSweepEffectDefinition(const TDesC8&, TInt, CHWRMHaptics::THWRMHapticsMagSweepEffect&) { return KErrNotSupported; }
    TInt GetPeriodicEffectDefinition(const TDesC8&, TInt, CHWRMHaptics::THWRMHapticsPeriodicEffect&) { return KErrNotSupported; }
    TInt GetEffectDuration(const TDesC8&, TInt, TInt&) { return KErrNotSupported; }
    };

const TImplementationProxy KProxy[] =
    {
    IMPLEMENTATION_PROXY_ENTRY(0x20021207, CPheHapticsPacketizer::NewL),
    IMPLEMENTATION_PROXY_ENTRY(0x2001CB6E, CPheHapticsAdaptation::NewL),
    IMPLEMENTATION_PROXY_ENTRY(0xE7016D44, CPheHapticsEffectData::NewL)
    };

EXPORT_C const TImplementationProxy* ImplementationGroupProxy(TInt& aCount)
    {
    aCount = sizeof(KProxy) / sizeof(KProxy[0]);
    return KProxy;
    }
