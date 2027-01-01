// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
//
// ph_groupview.cpp -- OURS: ALFRED's server for live pictures of window groups (client: phorepoc/phegroupview.h).
//
// ALFRED keeps the drawing commands of every window, also of windows that others cover. To make a group's picture this file draws the group's tree
// of windows into an off-screen buffer of the effects engine, the same way a transition effect does, and copies the pixels into a bitmap that the
// client can open. Everything runs in ALFRED's own thread, between two frames.
//
// Work is done only while a client's request waits: when commands arrived for a subscribed group, or a window of it moved, the group is drawn and
// compared with its last picture; only a real difference completes the request.

#include <e32base.h>
#include <e32debug.h>
#include <e32atomics.h>
#include <fbs.h>
#include <VG/openvg.h>
#include <graphics/symbianstream.h>
#include <pixelformats.h>
#include <uiacceltk/HuiEnv.h>
#include <uiacceltk/HuiStatic.h>
#include <uiacceltk/HuiDisplay.h>
#include <uiacceltk/HuiRoster.h>
#include <uiacceltk/HuiControlGroup.h>
#include <uiacceltk/HuiControl.h>
#include <uiacceltk/HuiVisual.h>
#include <uiacceltk/HuiCanvasVisual.h>
#include <uiacceltk/HuiGc.h>
#include <uiacceltk/HuiTransformation.h>
#include "HuiFxEngine.h"
#include "HuiFxEffect.h"
#include "HuiFxRenderbuffer.h"
#include "alfbridge.h"
#include "alf/alfappui.h"
#include "alf/alfappsrvsessionbase.h"
#include <phorepoc/phegroupview.h>
#include "../../../src/phegroupview/phegroupviewsrv.h"
#include "ph_groupview.h"
#include "ph_frame.h"
#include "ph_place.h"

namespace
{
// a covered window carries one of these: it is not drawn on the display. For a picture it is
const TInt KCoveredFlags = EHuiVisualFlagInactive | EHuiVisualFlagUnderOpaqueHint;
// in the list of flags: the window has an effect (dimmed behind a pop-up, or a transition), which is off while the picture is drawn
const TInt KHadEffect = (TInt)0x80000000;

class CPhGroupServer;

/// One subscribed window group of one client
class CPhGroup : public CBase
	{
public:
	CPhGroup(TInt aId) : iId(aId), iFront(1), iDirty(ETrue) {}
	~CPhGroup() { delete iBitmap[0]; delete iBitmap[1]; }

	TInt iId;
	CFbsBitmap* iBitmap[2];
	TInt iFront;			// the bitmap the client knows; the other one is drawn next
	TInt iSerial;
	TBool iDirty;			// commands arrived since the last picture
	TInt iSeen;				// 0: the group has not been there yet, 1: it has, 3: it has and windows moved since
	TUint iLayout;			// signature of the windows' places and states in the last picture
	TBool iSurface;			// a surface was in the last picture: its new frames send no commands, so the clock looks
	};

class CPhGroupSession : public CSession2
	{
public:
	~CPhGroupSession();
	void ServiceL(const RMessage2& aMessage);
	CPhGroupServer& Srv() const { return *reinterpret_cast<CPhGroupServer*>(const_cast<CServer2*>(CSession2::Server())); }
	TInt Find(TInt aId) const;
	void Complete(const TPheGroupPicture& aPicture);

	RPointerArray<CPhGroup> iGroups;
	RMessagePtr2 iNext;		// the waiting NextPicture
	RMessagePtr2 iScreen;	// the waiting NotifyOnScreen: the group iScreenId, on or off
	TInt iScreenId;
	TBool iScreenOn;
	TInt iTurn;				// the group looked at first next time, so that a busy group does not starve the others
	};

/// Draws after ALFRED has taken in all waiting commands: its priority is below the bridge and the refresh loop
class CPhGroupDrawer : public CActive
	{
public:
	CPhGroupDrawer(CPhGroupServer& aServer) : CActive(CActive::EPriorityStandard - 1), iServer(aServer) { CActiveScheduler::Add(this); }
	~CPhGroupDrawer() { Cancel(); }
	void Wake()
		{
		if (!IsActive()) { TRequestStatus* s = &iStatus; iStatus = KRequestPending; SetActive(); User::RequestComplete(s, KErrNone); }
		}
private:
	void RunL();
	TInt RunError(TInt) { return KErrNone; }
	void DoCancel() {}
	CPhGroupServer& iServer;
	};

/// While a request waits and a group with a surface is subscribed: ten looks a second
class CPhGroupClock : public CTimer
	{
public:
	CPhGroupClock(CPhGroupServer& aServer) : CTimer(CActive::EPriorityStandard - 1), iServer(aServer) { CActiveScheduler::Add(this); }
	void ConstructL() { CTimer::ConstructL(); }
private:
	void RunL();
	CPhGroupServer& iServer;
	};

class CPhGroupServer : public CPolicyServer
	{
public:
	static CPhGroupServer* NewL(CAlfBridge& aBridge);
	~CPhGroupServer();
	void Work();
	void Tick();
	void Posted(CHuiVisual& aWindow);
	void Dispatched(TBool aDrawing);
	void Refresh();
	CSession2* NewSessionL(const TVersion& aVersion, const RMessage2& aMessage) const;

	CPhGroupDrawer* iDrawer;
	CPhGroupClock* iClock;
	RPointerArray<CPhGroupSession> iSessions;
	TInt iWaiting;			// waiting NextPicture requests
	TInt iScreenWaiting;	// waiting NotifyOnScreen requests
private:
	CPhGroupServer(CAlfBridge& aBridge);
	CHuiControlGroup* Group(TInt aId) const;
	void FindNative(TInt aId);
	TBool OnScreen(TInt aId) const;
	TBool WorkOne(CPhGroupSession& aSession, CPhGroup& aGroup);
	void DrawL(CPhGroup& aGroup, CHuiVisual& aRoot, const TSize& aSize);

	CAlfBridge& iBridge;
	RArray<TInt> iFlags;	// the covered flags of the windows while they are drawn
	RPointerArray<CHuiLayout> iNative;	// what the group's program draws through ALFRED itself, the lowest first (FindNative)
	TBool iMoved;			// a window's place or state may have changed
	TInt iDrawError;
	TUint iPictures, iSame, iMs, iOwn;	// (iOwn: pictures with something the program draws through ALFRED itself)
	};

CPhGroupServer* gServer = NULL;

const TUint KPolicyRanges = 1;
const TInt KRanges[KPolicyRanges] = { 0 };
const TUint8 KElements[KPolicyRanges] = { 0 };
const CPolicyServer::TPolicyElement KElement[] = { { _INIT_SECURITY_POLICY_C2(ECapabilityReadUserData, ECapabilitySwEvent), CPolicyServer::EFailClient } };
const CPolicyServer::TPolicy KPolicy = { 0 /* every connect: element 0 */, KPolicyRanges, KRanges, KElements, KElement };

// ---- the session

CPhGroupSession::~CPhGroupSession()
	{
	iGroups.ResetAndDestroy();
	if (!Server())
		return;
	CPhGroupServer& s = Srv();
	if (!iNext.IsNull())
		{
		iNext.Complete(KErrCancel);
		--s.iWaiting;
		}
	if (!iScreen.IsNull())
		{
		iScreen.Complete(KErrCancel);
		--s.iScreenWaiting;
		}
	const TInt i = s.iSessions.Find(this);
	if (i >= 0)
		s.iSessions.Remove(i);
	}

TInt CPhGroupSession::Find(TInt aId) const
	{
	for (TInt i = iGroups.Count() - 1; i >= 0; --i)
		if (iGroups[i]->iId == aId)
			return i;
	return KErrNotFound;
	}

void CPhGroupSession::Complete(const TPheGroupPicture& aPicture)
	{
	const TInt r = iNext.Write(0, TPckgC<TPheGroupPicture>(aPicture));
	iNext.Complete(r);
	--Srv().iWaiting;
	}

void CPhGroupSession::ServiceL(const RMessage2& aMessage)
	{
	switch (aMessage.Function())
		{
		case EPheGroupViewSubscribe:
			{
			if (Find(aMessage.Int0()) >= 0)
				User::Leave(KErrAlreadyExists);
			CPhGroup* g = new (ELeave) CPhGroup(aMessage.Int0());
			CleanupStack::PushL(g);
			iGroups.AppendL(g);
			CleanupStack::Pop(g);
			Srv().iDrawer->Wake();
			break;
			}
		case EPheGroupViewUnsubscribe:
			{
			const TInt i = Find(aMessage.Int0());
			User::LeaveIfError(i);
			delete iGroups[i];
			iGroups.Remove(i);
			break;
			}
		case EPheGroupViewNext:
			if (!iNext.IsNull())
				{
				aMessage.Panic(_L("PheGroupView"), KErrInUse);	// two requests at a time
				return;
				}
			iNext = aMessage;
			++Srv().iWaiting;
			Srv().iDrawer->Wake();
			return;
		case EPheGroupViewCancelNext:
			if (!iNext.IsNull())
				{
				iNext.Complete(KErrCancel);
				--Srv().iWaiting;
				}
			break;
		case EPheGroupViewNotifyOnScreen:
			if (!iScreen.IsNull())
				{
				aMessage.Panic(_L("PheGroupView"), KErrInUse);
				return;
				}
			iScreen = aMessage;
			iScreenId = aMessage.Int0();
			iScreenOn = aMessage.Int1() != 0;
			++Srv().iScreenWaiting;
			Srv().iDrawer->Wake();
			return;
		case EPheGroupViewCancelNotifyOnScreen:
			if (!iScreen.IsNull())
				{
				iScreen.Complete(KErrCancel);
				--Srv().iScreenWaiting;
				}
			break;
		default:
			User::Leave(KErrNotSupported);
		}
	aMessage.Complete(KErrNone);
	}

// ---- the server

CPhGroupServer::CPhGroupServer(CAlfBridge& aBridge) : CPolicyServer(CActive::EPriorityStandard, KPolicy), iBridge(aBridge)
	{
	}

CPhGroupServer* CPhGroupServer::NewL(CAlfBridge& aBridge)
	{
	CPhGroupServer* s = new (ELeave) CPhGroupServer(aBridge);
	CleanupStack::PushL(s);
	s->iDrawer = new (ELeave) CPhGroupDrawer(*s);
	s->iClock = new (ELeave) CPhGroupClock(*s);
	s->iClock->ConstructL();
	s->StartL(KPheGroupViewServer);
	CleanupStack::Pop(s);
	return s;
	}

CPhGroupServer::~CPhGroupServer()
	{
	delete iClock;
	delete iDrawer;
	iSessions.Close();
	iFlags.Close();
	iNative.Close();
	}

CSession2* CPhGroupServer::NewSessionL(const TVersion& aVersion, const RMessage2&) const
	{
	if (!User::QueryVersionSupported(TVersion(KPheGroupViewMajor, KPheGroupViewMinor, 0), aVersion))
		User::Leave(KErrNotSupported);
	CPhGroupSession* s = new (ELeave) CPhGroupSession;
	CleanupStack::PushL(s);
	const_cast<CPhGroupServer*>(this)->iSessions.AppendL(s);
	CleanupStack::Pop(s);
	return s;
	}

CHuiControlGroup* CPhGroupServer::Group(TInt aId) const
	{
	CHuiDisplay* d = iBridge.Display(0);
	if (!d)
		return NULL;
	CHuiRoster& roster = d->Roster();
	for (TInt i = roster.Count() - 1; i >= 0; --i)
		{
		CHuiControlGroup& g = roster.ControlGroup(i);
		if (iBridge.FindClientWindowGroupId(g) == aId && g.Count() > 0 && g.Control(0).VisualCount() > 0)
			return &g;
		}
	return NULL;
	}

// A program can also draw through ALFRED itself (CAlfEnv). Its visuals are in control groups of its session, which the display shows inside
// ALFRED's own window, under the program's window (CHuiRosterImpl::DrawNativeAppsContent). While another program is in front their container is
// inactive; one that the program itself has hidden carries the other flag and stays out
void CPhGroupServer::FindNative(TInt aId)
	{
	iNative.Reset();
	CHuiDisplay* const d = iBridge.Display(0);
	if (!d || !iBridge.iAppUi)
		return;
	CHuiRoster& roster = d->Roster();
	for (TInt i = 0; i < roster.Count(); ++i)
		{
		CHuiControlGroup& g = roster.ControlGroup(i);
		if (g.Count() == 0 || g.Control(0).Role() != EHuiSessionContainer)
			continue;
		CHuiLayout* const host = g.Control(0).ContainerLayout(NULL);
		if (!host || (host->Flags() & EHuiVisualFlagUnderOpaqueHint) || host->Count() == 0)
			continue;
		CAlfAppSrvSessionBase* const session = iBridge.iAppUi->SrvSessionForControlGroup(g);
		if (session && session->ClientWindowGroup() == aId && iNative.Append(host) != KErrNone)
			return;
		}
	}

void CPhGroupServer::Posted(CHuiVisual& aWindow)
	{
	if (iSessions.Count() == 0)
		return;
	CHuiControlGroup* cg = aWindow.Owner().ControlGroup();
	if (!cg)
		return;
	const TInt id = iBridge.FindClientWindowGroupId(*cg);
	for (TInt s = iSessions.Count() - 1; s >= 0; --s)
		{
		const TInt i = iSessions[s]->Find(id);
		if (i >= 0)
			iSessions[s]->iGroups[i]->iDirty = ETrue;
		}
	}

void CPhGroupServer::Dispatched(TBool aDrawing)
	{
	if (iSessions.Count() == 0)
		return;
	if (!aDrawing)
		iMoved = ETrue;
	if (iWaiting > 0)
		iDrawer->Wake();
	}

// the frame is drawn in the same call of ALFRED's refresh loop: when the drawer runs, it is on the display
void CPhGroupServer::Refresh()
	{
	if (iScreenWaiting > 0)
		iDrawer->Wake();
	}

// a group with a place of its own has a manual rectangle (alfbridge PhSetGroupArea); its clipping flag is not a sign: SetExternalContentL(NULL) clears it
TBool Placed(CHuiVisual& aRoot) { return (aRoot.Flags() & EHuiVisualFlagManualSize) != 0; }

// any window of the tree that has content and is neither covered nor hidden
TBool Visible(CHuiVisual& aVisual)
	{
	if (aVisual.iOpacity.Now() <= 0.0f)
		return EFalse;
	if (!(aVisual.Flags() & KCoveredFlags) && static_cast<CHuiCanvasVisual&>(aVisual).HasCommandBuffers(EFalse))
		return ETrue;
	for (TInt i = aVisual.Count() - 1; i >= 0; --i)
		if (Visible(aVisual.Visual(i)))
			return ETrue;
	return EFalse;
	}

TBool CPhGroupServer::OnScreen(TInt aId) const
	{
	CHuiControlGroup* const cg = Group(aId);
	return cg && Visible(cg->Control(0).Visual(0));
	}

void CPhGroupDrawer::RunL()
	{
	iServer.Work();
	}

void CPhGroupServer::Work()
	{
	for (TInt s = 0; s < iSessions.Count(); ++s)
		{
		CPhGroupSession& ses = *iSessions[s];
		if (!ses.iScreen.IsNull() && OnScreen(ses.iScreenId) == ses.iScreenOn)
			{
			ses.iScreen.Complete(KErrNone);
			--iScreenWaiting;
			}
		if (iMoved)			// kept in the groups: a session without a waiting request looks later
			for (TInt i = ses.iGroups.Count() - 1; i >= 0; --i)
				if (ses.iGroups[i]->iSeen)
					ses.iGroups[i]->iSeen = 3;
		const TInt n = ses.iGroups.Count();
		for (TInt k = 0; k < n && !ses.iNext.IsNull(); ++k)
			{
			const TInt i = (ses.iTurn + k) % n;
			if (WorkOne(ses, *ses.iGroups[i]))
				{
				ses.iTurn = i + 1;
				break;
				}
			}
		}
	iMoved = EFalse;
	if (iWaiting > 0 && !iClock->IsActive())
		for (TInt s = iSessions.Count() - 1; s >= 0; --s)
			for (TInt i = iSessions[s]->iGroups.Count() - 1; i >= 0; --i)
				if (iSessions[s]->iGroups[i]->iSurface && !iSessions[s]->iNext.IsNull())
					{
					iClock->After(100000);
					return;
					}
	}

void CPhGroupClock::RunL()
	{
	iServer.Tick();
	}

// a new frame of a surface comes without a command. The group is drawn again, and Difference finds out whether there was one
void CPhGroupServer::Tick()
	{
	for (TInt s = iSessions.Count() - 1; s >= 0; --s)
		for (TInt i = iSessions[s]->iGroups.Count() - 1; i >= 0; --i)
			if (iSessions[s]->iGroups[i]->iSurface)
				iSessions[s]->iGroups[i]->iDirty = ETrue;
	Work();
	}

// ---- the surfaces behind windows

/// A window with a surface. The thread that reads the window server's commands makes and deletes these; the lock keeps ALFRED's thread out meanwhile
struct TPhSurface
	{
	TPhSurface* iNext;
	TUint32 iNode;
	CHuiVisual* iWindow;	// only compared, never used: the visual may be gone
	TSurfaceId iId;
	};
TPhSurface* gSurfaces = NULL;
RMutex gSurfaceLock;

TBool SurfaceOf(const CHuiVisual& aWindow, TSurfaceId& aId)
	{
	if (!__e32_atomic_load_acq_ptr(&gSurfaces))
		return EFalse;
	gSurfaceLock.Wait();
	const TPhSurface* p = gSurfaces;
	while (p && p->iWindow != &aWindow)
		p = p->iNext;
	if (p)
		aId = p->iId;
	gSurfaceLock.Signal();
	return p != NULL;
	}

// puts one row of a surface under a row of the picture (both 32 bits a pixel; the picture and an alpha surface premultiplied)
void UnderRow(TUint32* aPicture, const TUint32* aSurface, TInt aPixels, TInt aFrom, TInt aStep, TUint32 aOpaque)
	{
	for (TInt x = 0; x < aPixels; ++x, aFrom += aStep)
		{
		const TUint32 p = aPicture[x];
		const TUint32 left = 255 - (p >> 24);
		if (!left)
			continue;
		const TUint32 s = aSurface[aFrom >> 16] | aOpaque;
		if (left == 255)
			{
			aPicture[x] = s;
			continue;
			}
		const TUint32 rb = (s & 0xff00ff) * left + 0x800080;
		const TUint32 ag = ((s >> 8) & 0xff00ff) * left + 0x800080;
		aPicture[x] = p + ((((rb + ((rb >> 8) & 0xff00ff)) >> 8) & 0xff00ff) | ((ag + ((ag >> 8) & 0xff00ff)) & 0xff00ff00));
		}
	}

// aRect: the window in the picture
void Under(CFbsBitmap& aPicture, const TRect& aRect, const TSurfaceId& aId)
	{
	SymbianStreamType stream = NULL;
	if (SymbianStreamAcquire(&aId, &stream) != KErrNone || !stream)
		return;
	khronos_int32_t w = 0, h = 0, stride = 0, pixel = 0;
	SymOwfPixelFormat format = 0;
	SymbianStreamGetHeader(stream, &w, &h, &stride, &format, &pixel);
	const TBool known = format == EUidPixelFormatARGB_8888_PRE || format == EUidPixelFormatXRGB_8888 || format == EUidPixelFormatARGB_8888;
	TRect r(aRect);
	r.Intersection(TRect(aPicture.SizeInPixels()));
	SymbianStreamBuffer buffer = SYMBIAN_INVALID_HANDLE;
	if (known && w > 0 && h > 0 && !r.IsEmpty() && SymbianStreamAcquireReadBuffer(stream, &buffer) == KErrNone)
		{
		void* pixels = NULL;
		if (SymbianStreamGetBufferPointer(stream, buffer, &pixels) == KErrNone && pixels)
			{
			// 16.16 steps through the surface, which has nearly always the window's size
			const TInt stepX = (w << 16) / aRect.Width();
			const TInt stepY = (h << 16) / aRect.Height();
			// alpha that is not premultiplied is not used by the programs here: such a surface counts as opaque
			const TUint32 opaque = format == EUidPixelFormatARGB_8888_PRE ? 0 : 0xff000000;
			const TInt pitch = aPicture.DataStride() / 4;
			aPicture.BeginDataAccess();
			TUint32* const out = aPicture.DataAddress();
			for (TInt y = r.iTl.iY; y < r.iBr.iY; ++y)
				UnderRow(out + y * pitch + r.iTl.iX, (const TUint32*)((const TUint8*)pixels + (((y - aRect.iTl.iY) * stepY) >> 16) * stride),
					r.Width(), (r.iTl.iX - aRect.iTl.iX) * stepX, stepX, opaque);
			aPicture.EndDataAccess();
			}
		SymbianStreamReleaseReadBuffer(stream, buffer);
		}
	SymbianStreamRemoveReference(stream);
	}

// the surfaces of a tree of windows, the topmost first: each fills only what is still open. ETrue: there is one, even if it has no frame yet
TBool SurfacesUnder(CHuiVisual& aVisual, CFbsBitmap& aPicture, const TPoint& aOrigin)
	{
	if (aVisual.iOpacity.Now() <= 0.0f)
		return EFalse;
	TBool any = EFalse;
	for (TInt i = aVisual.Count() - 1; i >= 0; --i)
		if (SurfacesUnder(aVisual.Visual(i), aPicture, aOrigin))
			any = ETrue;
	TSurfaceId id;
	if (!static_cast<CHuiCanvasVisual&>(aVisual).LayerExtent().IsEmpty() && SurfaceOf(aVisual, id))
		{
		TRect r(aVisual.DisplayRect());
		r.Move(-aOrigin);
		if (!r.IsEmpty())
			{
			Under(aPicture, r, id);
			any = ETrue;
			}
		}
	return any;
	}

// ---- one picture

TUint Mix(TUint aSum, TUint aValue)
	{
	return (aSum ^ aValue) * 16777619u;
	}

// the places and states of a tree of windows as one number
// (positions inside the group: moving the whole group changes nothing in its picture)
// A window's surface belongs to it: it can come long after the window was drawn and without a command (a program on the whole display draws past the
// window server, and gets its surface with the first frame that something covers)
TUint Layout(CHuiVisual& aVisual, TUint aSum, const TPoint& aOrigin)
	{
	TRect r(aVisual.DisplayRect());
	r.Move(-aOrigin);
	aSum = Mix(aSum, (TUint)(TUintPtr)&aVisual);
	aSum = Mix(aSum, (TUint)(aVisual.Flags() & ~KCoveredFlags));
	aSum = Mix(aSum, (TUint)(TInt)(aVisual.iOpacity.Now() * 255));
	aSum = Mix(aSum, (TUint)r.iTl.iX);
	aSum = Mix(aSum, (TUint)r.iTl.iY);
	aSum = Mix(aSum, (TUint)r.iBr.iX);
	aSum = Mix(aSum, (TUint)r.iBr.iY);
	TSurfaceId id;
	if (!static_cast<CHuiCanvasVisual&>(aVisual).LayerExtent().IsEmpty() && SurfaceOf(aVisual, id))
		for (TInt i = 0; i < 4; ++i)
			aSum = Mix(aSum, id.iInternal[i]);
	for (TInt i = aVisual.Count() - 1; i >= 0; --i)
		aSum = Layout(aVisual.Visual(i), aSum, aOrigin);
	return aSum;
	}

void UncoverL(CHuiVisual& aVisual, RArray<TInt>& aFlags)
	{
	const TInt covered = aVisual.Flags() & KCoveredFlags;
	CHuiFxEffect* const effect = aVisual.Effect();
	aFlags.AppendL(covered | (effect ? KHadEffect : 0));
	if (covered)
		aVisual.ClearFlags(covered);
	if (effect)
		effect->SetEffectFlags(effect->EffectFlags() | KPhEffectOff);
	for (TInt i = 0; i < aVisual.Count(); ++i)
		UncoverL(aVisual.Visual(i), aFlags);
	}

// aNext: the visual's index in aFlags; stops where UncoverL stopped
void Cover(CHuiVisual& aVisual, const RArray<TInt>& aFlags, TInt& aNext)
	{
	if (aNext >= aFlags.Count())
		return;
	const TInt covered = aFlags[aNext] & ~KHadEffect;
	const TBool effect = aFlags[aNext++] & KHadEffect;
	if (covered)
		aVisual.SetFlags(covered);
	if (effect && aVisual.Effect())
		aVisual.Effect()->SetEffectFlags(aVisual.Effect()->EffectFlags() & ~KPhEffectOff);
	for (TInt i = 0; i < aVisual.Count(); ++i)
		Cover(aVisual.Visual(i), aFlags, aNext);
	}

// the smallest rectangle that holds every difference between two bitmaps of one size; empty = they are equal
TRect Difference(const CFbsBitmap& aOld, const CFbsBitmap& aNew)
	{
	const TSize size = aNew.SizeInPixels();
	const TInt pitch = aNew.DataStride() / 4;
	aOld.BeginDataAccess();
	aNew.BeginDataAccess();
	const TUint32* const a = aOld.DataAddress();
	const TUint32* const b = aNew.DataAddress();
	TInt top = 0, bottom = size.iHeight, left = size.iWidth, right = 0;
	while (top < bottom && Mem::Compare((const TUint8*)(a + top * pitch), size.iWidth * 4, (const TUint8*)(b + top * pitch), size.iWidth * 4) == 0)
		++top;
	while (bottom > top && Mem::Compare((const TUint8*)(a + (bottom - 1) * pitch), size.iWidth * 4, (const TUint8*)(b + (bottom - 1) * pitch), size.iWidth * 4) == 0)
		--bottom;
	for (TInt y = top; y < bottom; ++y)
		{
		const TUint32* const p = a + y * pitch;
		const TUint32* const q = b + y * pitch;
		TInt x = 0;
		while (x < left && p[x] == q[x])
			++x;
		left = x;
		x = size.iWidth;
		while (x > right && p[x - 1] == q[x - 1])
			--x;
		right = x;
		}
	aNew.EndDataAccess(ETrue);
	aOld.EndDataAccess(ETrue);
	return top < bottom ? TRect(left, top, right, bottom) : TRect();
	}

// an enlarged group (alfbridge_ph.cpp PhZoomVisual) gets another scale; the answer is the one it had
TReal32 SetScale(CHuiVisual& aRoot, const TSize& aSize, TReal32 aScale)
	{
	CHuiTransformation& t = aRoot.Transformation();
	const TReal32 old = t.Step(1).iParams[EHuiTransformParamScaleX].Now();
	t.Step(0).iParams[EHuiTransformParamTranslateX].Set(aSize.iWidth * (aScale - 1) / 2);
	t.Step(0).iParams[EHuiTransformParamTranslateY].Set(aSize.iHeight * (aScale - 1) / 2);
	t.Step(1).iParams[EHuiTransformParamScaleX].Set(aScale);
	t.Step(1).iParams[EHuiTransformParamScaleY].Set(aScale);
	return old;
	}

// draws the group's windows into the bitmap the client does not know
void CPhGroupServer::DrawL(CPhGroup& aGroup, CHuiVisual& aRoot, const TSize& aSize)
	{
	CFbsBitmap*& bmp = aGroup.iBitmap[1 - aGroup.iFront];
	if (bmp && bmp->SizeInPixels() != aSize)
		{
		delete bmp;
		bmp = NULL;
		}
	if (!bmp)
		{
		CFbsBitmap* b = new (ELeave) CFbsBitmap;
		CleanupStack::PushL(b);
		User::LeaveIfError(b->Create(aSize, EColor16MAP));
		CleanupStack::Pop(b);
		bmp = b;
		}
	CHuiFxEngine* const engine = CHuiStatic::Env().EffectsEngine();
	if (!engine || engine->EngineType() != EHuiFxEngineVg10)
		User::Leave(KErrNotSupported);
	CHuiFxRenderbuffer* const buffer = engine->AcquireRenderbuffer(aSize);
	if (!buffer)
		User::Leave(KErrNoMemory);

	const TPoint at = Placed(aRoot) ? TRect(aRoot.DisplayRect()).iTl : TPoint();
	const TBool changed = aRoot.Changed();
	if (at != TPoint())
		aRoot.SetPos(TPoint());		// the picture starts at the group's corner
	const TBool zoom = (aRoot.Flags() & KPhVisualFlagZoom) != 0;		// (the picture has the program's own size)
	const TReal32 scale = zoom ? SetScale(aRoot, aSize, 1.f) : 1.f;
	iFlags.Reset();
	TRAPD(err, UncoverL(aRoot, iFlags));
	if (err == KErrNone)
		{
		buffer->PrepareForReuse(buffer->Size());
		CHuiGc& gc = buffer->BindAsRenderTarget();
		// the buffer's context starts without the display's turn-over: the picture's top row is OpenVG's lowest, the first one vgReadPixels gives
		gc.Push(EHuiGcMatrixModel);
		gc.SetBlendMode(CHuiGc::EBlendNormal);
		gc.PushClip();
		gc.SetClip(TRect(aSize));
		for (TInt i = 0; i < iNative.Count(); ++i)
			{
			const TInt inactive = iNative[i]->Flags() & EHuiVisualFlagInactive;
			iNative[i]->ClearFlags(inactive);
			iNative[i]->Draw(gc);
			iNative[i]->SetFlags(inactive);
			}
		aRoot.Draw(gc);
		gc.PopClip();
		gc.Pop(EHuiGcMatrixModel);
		// what a window's commands did wrong is on the display as well, and is no reason to have no picture. OpenVG keeps the first error until
		// somebody asks: ask here, so that the test below is about vgReadPixels alone
		const VGErrorCode drawn = vgGetError();
		if (drawn != VG_NO_ERROR && !iDrawError)
			RDebug::Printf("PH: alf: groupview: group %d: OpenVG error %x from its commands (the first one is told)", aGroup.iId, drawn);
		if (drawn != VG_NO_ERROR)
			iDrawError = drawn;
		bmp->BeginDataAccess();
		vgReadPixels(bmp->DataAddress(), bmp->DataStride(), VG_sARGB_8888_PRE, 0, 0, aSize.iWidth, aSize.iHeight);
		bmp->EndDataAccess();
		if (vgGetError() != VG_NO_ERROR)
			err = KErrGeneral;
		buffer->UnbindAsRenderTarget();
		}
	TInt next = 0;
	Cover(aRoot, iFlags, next);
	if (zoom)
		SetScale(aRoot, aSize, scale);
	if (at != TPoint())
		aRoot.SetPos(at);
	if ((zoom || at != TPoint()) && !changed)
		aRoot.ClearChanged();
	engine->ReleaseRenderbuffer(buffer);
	User::LeaveIfError(err);
	aGroup.iSurface = SurfacesUnder(aRoot, *bmp, at);
	if (iNative.Count())
		{
		++iOwn;
		aGroup.iSurface = ETrue;		// these visuals change without a command of the window server too
		}
	}

// ETrue: the session's request has been completed with this group
TBool CPhGroupServer::WorkOne(CPhGroupSession& aSession, CPhGroup& aGroup)
	{
	TPheGroupPicture pic;
	Mem::FillZ(&pic, sizeof(pic));
	pic.iWindowGroupId = aGroup.iId;
	CHuiControlGroup* const cg = Group(aGroup.iId);
	if (!cg)
		{
		if (!aGroup.iSeen)
			return EFalse;				// not there yet
		pic.iFlags = EPheGroupGone;
		const TInt i = aSession.iGroups.Find(&aGroup);
		aSession.iGroups.Remove(i);
		delete &aGroup;
		aSession.Complete(pic);
		return ETrue;
		}
	CHuiVisual& root = cg->Control(0).Visual(0);
	// a group with a place of its own (phorepoc/phewgplace.h) is cut at its rectangle
	const TRect area = Placed(root) ? TRect(root.DisplayRect()) : TRect(iBridge.Display(0)->VisibleArea().Size());
	const TSize size = area.Size();
	const TBool look = aGroup.iSeen != 1;	// new, or windows moved
	if (look || aGroup.iDirty)
		FindNative(aGroup.iId);
	aGroup.iSeen = 1;
	if (look)
		{
		TUint layout = Mix(Layout(root, 2166136261u, area.iTl), (TUint)(size.iWidth << 16 | size.iHeight));
		for (TInt i = 0; i < iNative.Count(); ++i)
			layout = Mix(layout, (TUint)(TUintPtr)iNative[i]);
		if (layout != aGroup.iLayout)
			{
			aGroup.iLayout = layout;
			aGroup.iDirty = ETrue;
			}
		}
	if (!aGroup.iDirty)
		return EFalse;
	aGroup.iDirty = EFalse;

	const TUint32 t0 = User::NTickCount();
	TRAPD(err, DrawL(aGroup, root, size));
	iMs += User::NTickCount() - t0;
	if (err)
		{
		RDebug::Printf("PH: alf: groupview: group %d not drawn: %d", aGroup.iId, err);
		return EFalse;
		}
	const CFbsBitmap* const old = aGroup.iBitmap[aGroup.iFront];
	const CFbsBitmap& now = *aGroup.iBitmap[1 - aGroup.iFront];
	pic.iChanged = old && old->SizeInPixels() == size ? Difference(*old, now) : TRect(size);
	const TBool changed = !pic.iChanged.IsEmpty();
	changed ? ++iPictures : ++iSame;
	if (((iPictures + iSame) & 63) == 1)
		RDebug::Printf("PH: alf: groupview: %u pictures (%u of programs that draw through ALFRED), %u without a change, %u ms in all", iPictures, iOwn, iSame, iMs);
	if (!changed)
		return EFalse;
	aGroup.iFront = 1 - aGroup.iFront;
	pic.iBitmap = now.Handle();
	pic.iSerial = ++aGroup.iSerial;
	pic.iSize = size;
	aSession.Complete(pic);
	return ETrue;
	}
}	// namespace

// ---- the calls of the bridge

void PhGroupViewStart(CAlfBridge& aBridge)
	{
	if (gServer)
		return;
	TRAPD(err, gServer = CPhGroupServer::NewL(aBridge));
	RDebug::Printf("PH: alf: groupview: server %d", err);
	}

void PhGroupViewStop()
	{
	delete gServer;
	gServer = NULL;
	}

void PhGroupViewSurface(TUint32 aWindowNode, const TSurfaceId& aSurface)
	{
	TPhSurface** at = &gSurfaces;
	while (*at && (*at)->iNode != aWindowNode)		// this thread alone changes the list
		at = &(*at)->iNext;
	TPhSurface* const old = *at;
	if (aSurface.IsNull())
		{
		if (!old)
			return;
		gSurfaceLock.Wait();
		*at = old->iNext;
		gSurfaceLock.Signal();
		delete old;
		return;
		}
	if (old)
		{
		gSurfaceLock.Wait();
		old->iId = aSurface;
		gSurfaceLock.Signal();
		return;
		}
	if (!gSurfaceLock.Handle() && gSurfaceLock.CreateLocal() != KErrNone)	// before the first entry: the other thread waits on it only when there is one
		return;
	TPhSurface* const p = new TPhSurface;
	if (!p)
		return;				// its window stays black in the pictures
	p->iNode = aWindowNode;
	p->iWindow = NULL;
	p->iId = aSurface;
	p->iNext = gSurfaces;
	gSurfaceLock.Wait();
	__e32_atomic_store_rel_ptr(&gSurfaces, p);
	gSurfaceLock.Signal();
	}

void PhGroupViewSurfaceWindow(TUint32 aWindowNode, CHuiVisual& aWindow)
	{
	if (!__e32_atomic_load_acq_ptr(&gSurfaces))
		return;
	gSurfaceLock.Wait();
	for (TPhSurface* p = gSurfaces; p; p = p->iNext)
		if (p->iNode == aWindowNode)
			p->iWindow = &aWindow;
		else if (p->iWindow == &aWindow)
			p->iWindow = NULL;		// the memory of a visual that is gone
	gSurfaceLock.Signal();
	}

void PhGroupViewPosted(CHuiVisual& aWindow)
	{
	if (gServer)
		gServer->Posted(aWindow);
	}

void PhGroupViewDispatched(TBool aDrawing)
	{
	if (gServer)
		gServer->Dispatched(aDrawing);
	}

void PhGroupViewRefresh()
	{
	if (gServer)
		gServer->Refresh();
	}
