// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later

// pheklog.cpp -- keeps the last messages of the kernel and of programs (Kern::Printf, RDebug) with the time they came,
// for the shell's dmesg. Compiled into the kernel; the board calls PheKLogHook() early and PheKLogInstall() with its drivers.
//
// A message is written in one piece with this CPU's interrupts off: it reserves its room, copies, waits for the earlier
// writers and moves gDone. A reader takes only what lies below gDone and checks afterwards that nobody wrote over it.
// Messages also come from interrupts and from a crashed kernel, so there is no lock and the wait has an end.
#include <kernel/kern_priv.h>
#include "pheklog.h"

#if defined(__SYMBIAN_LP64__)
extern "C" TUint64 Lp64FreeRamInBytes();	// the memory model's; Kern::FreeRamInBytes ends at 2 GB
#endif

#ifndef PHE_KLOG_SIZE
#define PHE_KLOG_SIZE 0x20000		// a power of two
#endif
const TUint32 KSize = PHE_KLOG_SIZE;
const TInt KMaxText = 256;			// the longest text the kernel hands over
const TInt KStamp = 16;

static TUint8 gRing[KSize];
static volatile TUint32 gHead, gDone;
static TTraceHandler gNext;
static TBool gHooked;

// "[  123.456] "
static TInt Stamp(TUint8* aTo)
	{
	const TUint32 ms = NKern::TickCount() * (TUint32)(NKern::TickPeriod() / 1000);
	TUint32 s = ms / 1000, f = ms % 1000;
	TUint8 d[10];
	TInt n = 0;
	do { d[n++] = (TUint8)('0' + s % 10); s /= 10; } while (s);
	TInt o = 0;
	aTo[o++] = '[';
	for (TInt i = n; i < 5; ++i)
		aTo[o++] = ' ';
	while (n)
		aTo[o++] = d[--n];
	aTo[o++] = '.';
	aTo[o++] = (TUint8)('0' + f / 100);
	aTo[o++] = (TUint8)('0' + f / 10 % 10);
	aTo[o++] = (TUint8)('0' + f % 10);
	aTo[o++] = ']';
	aTo[o++] = ' ';
	return o;
	}

static TBool Handler(const TDesC8& aText, TTraceSource aSource)
	{
	TUint8 b[KStamp + 4 + KMaxText + 1];
	const TUint8* p = aText.Ptr();
	TInt len = Min(aText.Length(), KMaxText);
	while (len && (p[len - 1] == '\n' || p[len - 1] == '\r'))
		--len;
	if (len)
		{
		TInt n = Stamp(b);
		for (TInt i = 0; i < len; ++i)
			{
			// (a program's text must not steer the terminal of whoever reads it)
			const TUint8 c = p[i];
			if (c != '\r')
				b[n++] = c == '\n' || c == '\t' || (c >= ' ' && c != 0x7F) ? c : (TUint8)'.';
			}
		b[n++] = '\n';
		const TInt irq = NKern::DisableAllInterrupts();
		const TUint32 at = __e32_atomic_add_ord32(&gHead, (TUint32)n);
		for (TInt i = 0; i < n; ++i)
			gRing[(at + i) & (KSize - 1)] = b[i];
		for (TInt i = 0; i < 1000000 && __e32_atomic_load_acq32(&gDone) != at; ++i) {}
		__e32_atomic_store_rel32(&gDone, at + n);
		NKern::RestoreInterrupts(irq);
		}
	return gNext ? gNext(aText, aSource) : EFalse;
	}

static TUint32 Oldest()
	{
	const TUint32 head = __e32_atomic_load_acq32(&gHead);
	return head > KSize ? head - KSize : 0;
	}

class DPheKLogChannel : public DLogicalChannelBase
	{
public:
	TInt DoCreate(TInt, const TDesC8*, const TVersion& aVer)
		{
		return Kern::QueryVersionSupported(TVersion(1, 0, 0), aVer) ? KErrNone : KErrNotSupported;
		}
	TInt Request(TInt aReqNo, TAny* a1, TAny* a2);
	};

TInt DPheKLogChannel::Request(TInt aReqNo, TAny* a1, TAny* a2)
	{
	if (aReqNo == EPheKLogMemory)
		{
		TPheMemory m;
#if defined(__SYMBIAN_LP64__)
		m.iTotal = Kern::SuperPage().iTotalRamSize;
		m.iFree = Lp64FreeRamInBytes();
#else
		m.iTotal = (TUint32)Kern::SuperPage().iTotalRamSize;
		m.iFree = (TUint32)Kern::FreeRamInBytes();
#endif
		kumemput32(a1, &m, sizeof(m));
		return KErrNone;
		}
	// the messages of all programs (the channel itself opens for everybody)
	if (!Kern::CurrentThreadHasCapability(ECapabilityReadDeviceData, __PLATSEC_DIAGNOSTIC_STRING("Checked by PheKLog")))
		return KErrPermissionDenied;
	if (aReqNo == EPheKLogOldest)
		{
		const TUint32 pos = Oldest();
		kumemput32(a1, &pos, sizeof(pos));
		return KErrNone;
		}
	if (aReqNo != EPheKLogRead)
		return KErrNotSupported;
	TUint32 pos;
	kumemget32(&pos, a2, sizeof(pos));
	DThread& t = Kern::CurrentThread();
	const TInt max = Kern::ThreadGetDesMaxLength(&t, a1);
	if (max < 0)
		return max;
	TInt done = 0;
	TUint8 b[256];
	while (done < max)
		{
		if (__e32_atomic_load_acq32(&gHead) - pos > KSize)
			{
			if (done)
				break;			// (what was read so far belongs together)
			pos = Oldest();
			}
		const TInt ready = (TInt)(__e32_atomic_load_acq32(&gDone) - pos);
		const TInt n = Min(Min(ready, max - done), (TInt)sizeof(b));
		if (n <= 0)
			break;
		for (TInt i = 0; i < n; ++i)
			b[i] = gRing[(pos + i) & (KSize - 1)];
		__e32_memory_barrier();
		if (__e32_atomic_load_acq32(&gHead) - pos > KSize)
			continue;			// overwritten meanwhile
		const TInt r = Kern::ThreadDesWrite(&t, a1, TPtrC8(b, n), done, KTruncateToMaxLength, NULL);
		if (r != KErrNone)
			return r;
		done += n;
		pos += n;
		}
	if (!done)
		{
		const TInt r = Kern::ThreadDesWrite(&t, a1, KNullDesC8, 0, 0, NULL);
		if (r != KErrNone)
			return r;
		}
	kumemput32(a2, &pos, sizeof(pos));
	return KErrNone;
	}

class DPheKLogDevice : public DLogicalDevice
	{
public:
	DPheKLogDevice()							{ iVersion = TVersion(1, 0, 0); }
	TInt Install()								{ return SetName(&KPheKLogName); }
	void GetCaps(TDes8& aDes) const				{ TPckgBuf<TVersion> b(iVersion); Kern::InfoCopy(aDes, b); }
	TInt Create(DLogicalChannelBase*& aChannel)	{ aChannel = new DPheKLogChannel; return aChannel ? KErrNone : KErrNoMemory; }
	};

void PheKLogHook()
	{
	if (gHooked)
		return;
	gHooked = ETrue;
	gNext = Kern::SetTraceHandler(&Handler);
	}

TInt PheKLogInstall()
	{
	PheKLogHook();
	NKern::ThreadEnterCS();
	DLogicalDevice* d = new DPheKLogDevice;
	const TInt r = d ? Kern::InstallLogicalDevice(d) : KErrNoMemory;
	NKern::ThreadLeaveCS();
	if (r != KErrNone)
		Kern::Printf("[klog] no device: %d", r);
	return r;
	}
