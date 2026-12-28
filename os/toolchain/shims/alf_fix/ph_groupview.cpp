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
#include <fbs.h>
#include <VG/openvg.h>
#include <uiacceltk/HuiEnv.h>
#include <uiacceltk/HuiStatic.h>
#include <uiacceltk/HuiDisplay.h>
#include <uiacceltk/HuiRoster.h>
#include <uiacceltk/HuiControlGroup.h>
#include <uiacceltk/HuiControl.h>
#include <uiacceltk/HuiVisual.h>
#include <uiacceltk/HuiCanvasVisual.h>
#include <uiacceltk/HuiGc.h>
#include "HuiFxEngine.h"
#include "HuiFxEffect.h"
#include "HuiFxRenderbuffer.h"
#include "alfbridge.h"
#include <phorepoc/phegroupview.h>
#include "../../../src/phegroupview/phegroupviewsrv.h"
#include "ph_groupview.h"
#include "ph_frame.h"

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

class CPhGroupServer : public CPolicyServer
	{
public:
	static CPhGroupServer* NewL(CAlfBridge& aBridge);
	~CPhGroupServer();
	void Work();
	void Posted(CHuiVisual& aWindow);
	void Dispatched(TBool aDrawing);
	void Refresh();
	CSession2* NewSessionL(const TVersion& aVersion, const RMessage2& aMessage) const;

	CPhGroupDrawer* iDrawer;
	RPointerArray<CPhGroupSession> iSessions;
	TInt iWaiting;			// waiting NextPicture requests
	TInt iScreenWaiting;	// waiting NotifyOnScreen requests
private:
	CPhGroupServer(CAlfBridge& aBridge);
	CHuiControlGroup* Group(TInt aId) const;
	TBool OnScreen(TInt aId) const;
	TBool WorkOne(CPhGroupSession& aSession, CPhGroup& aGroup);
	void DrawL(CPhGroup& aGroup, CHuiVisual& aRoot, const TSize& aSize);

	CAlfBridge& iBridge;
	RArray<TInt> iFlags;	// the covered flags of the windows while they are drawn
	TBool iMoved;			// a window's place or state may have changed
	TUint iPictures, iSame, iMs;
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
	s->StartL(KPheGroupViewServer);
	CleanupStack::Pop(s);
	return s;
	}

CPhGroupServer::~CPhGroupServer()
	{
	delete iDrawer;
	iSessions.Close();
	iFlags.Close();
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
	}

// ---- one picture

TUint Mix(TUint aSum, TUint aValue)
	{
	return (aSum ^ aValue) * 16777619u;
	}

// the places and states of a tree of windows as one number
// (positions inside the group: moving the whole group changes nothing in its picture)
TUint Layout(const CHuiVisual& aVisual, TUint aSum, const TPoint& aOrigin)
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
		aRoot.Draw(gc);
		gc.PopClip();
		gc.Pop(EHuiGcMatrixModel);
		bmp->BeginDataAccess();
		vgReadPixels(bmp->DataAddress(), bmp->DataStride(), VG_sARGB_8888_PRE, 0, 0, aSize.iWidth, aSize.iHeight);
		bmp->EndDataAccess();
		if (vgGetError() != VG_NO_ERROR)
			err = KErrGeneral;
		buffer->UnbindAsRenderTarget();
		}
	TInt next = 0;
	Cover(aRoot, iFlags, next);
	if (at != TPoint())
		{
		aRoot.SetPos(at);
		if (!changed)
			aRoot.ClearChanged();
		}
	engine->ReleaseRenderbuffer(buffer);
	User::LeaveIfError(err);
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
	aGroup.iSeen = 1;
	if (look)
		{
		const TUint layout = Mix(Layout(root, 2166136261u, area.iTl), (TUint)(size.iWidth << 16 | size.iHeight));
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
		RDebug::Printf("PH: alf: groupview: %u pictures, %u without a change, %u ms in all", iPictures, iSame, iMs);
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
