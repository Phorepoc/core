// Copyright The Phorepoc Authors
// SPDX-License-Identifier: BSD-2-Clause

// phecomp.cpp -- OURS: Phorepoc's window compositor as a render stage of the NGA window server
// (docs: core os/src/phecomp/README.md). v0. Default (no PHECOMPTILE in wsini): a PASS-THROUGH stage that sits first in the
// render-stage chain (wsini "RENDERSTAGES phecomp flickerbuffer display") and only watches:
//   - the window tree (MWsWindowTreeObserver): window groups and their top-level windows as they are created, placed,
//     restacked, shown and released;
//   - the draw brackets (MWsDrawAnnotationObserver): which window (and so which window group) every redraw belongs to.
// Everything else goes to the next stage unchanged, so the screen is what the standard chain makes of it. The log is
// bounded: one line per window-group event, the per-group redraw counts once a second while something draws.
// The window server finds the observers by asking the FIRST stage of the chain (CScreen: ObjectInterface<...>), which is
// why this stage must be first.
#include <e32base.h>
#include <e32debug.h>
#include <hal.h>
#include <ecom/implementationproxy.h>
#include <graphics/wsplugin.h>
#include <graphics/wsrenderstage.h>
#include <graphics/wsrenderstagefactory.h>
#include <graphics/wsgraphicdrawerinterface.h>
#include <graphics/wsgraphicscontext.h>
#include <graphics/wsdrawablesourceprovider.h>
#include <graphics/wsscreendevice.h>
#include <w32std.h>
#include <graphics/sgimage.h>
#include <graphics/sgimagecollection.h>
#include <graphics/surface.h>
#include <graphics/wsscene.h>
#include <graphics/wscursor.h>
#include <graphics/wselement.h>
#include <graphics/directgdidriver.h>
#include <graphics/directgdiimagetarget.h>
#include "directgdigcwrapper.h"		// the 2010 std plug-in's MWsGraphicsContext over a DirectGDI context
#include "../../toolchain/shims/phtextcursor.h"	// the text cursor in two tones, shared with the other stages

namespace {

// one off-screen target: an RSgImage (ARGB, premultiplied), a DirectGDI target on it, the std plug-in's GC wrapper
NONSHARABLE_CLASS(CPheTarget) : public CBase
	{
public:
	static CPheTarget* NewL(const TSize& aSize, TInt aScreen, TBool aSurface = EFalse)
		{
		CPheTarget* self = new(ELeave) CPheTarget;
		CleanupStack::PushL(self);
		self->ConstructL(aSize, aScreen, aSurface);
		CleanupStack::Pop(self);
		return self;
		}
	~CPheTarget()
		{
		delete iGc;
		iTarget.Close();
		iImage.Close();
		iCollection.Close();
		}
	// scene mode: the surface under the image, and the scene element showing it
	TBool HasSurface() const { return iHasSurface; }
	const TSurfaceId& SurfaceId() const { return iCollection.SurfaceId(); }
	MWsElement* iElement;
	MWsGraphicsContext* Gc() const { return iGc; }
	TSize Size() const { return iSize; }
	const TSgDrawableId& Id() const { return iImage.Id(); }
private:
	void ConstructL(const TSize& aSize, TInt aScreen, TBool aSurface)
		{
		CDirectGdiDriver* driver = CDirectGdiDriver::Static();
		if (!driver)
			User::Leave(KErrNotReady);
		iSize = aSize;
		TSgImageInfo info;
		info.iSizeInPixels = aSize;
		info.iPixelFormat = EUidPixelFormatARGB_8888_PRE;
		info.iUsage = ESgUsageDirectGdiTarget | ESgUsageWindowGcSource;
		info.iCpuAccess = ESgCpuAccessNone;
		info.iScreenId = aScreen;
		if (aSurface)
			{
			// one image in a collection: the collection is a surface, so the scene can compose it as an element
			info.iUsage |= ESgUsageCompositionSource;
			User::LeaveIfError(iCollection.Create(info, 1));
			User::LeaveIfError(iCollection.OpenImage(0, iImage));
			iHasSurface = ETrue;
			}
		else
			User::LeaveIfError(iImage.Create(info, NULL, 0));
		iTarget = RDirectGdiImageTarget(*driver);
		User::LeaveIfError(iTarget.Create(iImage));
		iGc = CDirectGdiGcWrapper::NewL();
		User::LeaveIfError(iGc->DirectGdiGc().Activate(iTarget));
		}
private:
	RSgImageCollection iCollection;
	TBool iHasSurface;
	RSgImage iImage;
	RDirectGdiImageTarget iTarget;
	CDirectGdiGcWrapper* iGc;
	TSize iSize;
	};

const TInt KMaxSurfaceWindows = 16;	// windows with a surface behind them (a film, a game), all groups together
const TInt KMaxGroups = 128;	// a booted S60 UI already holds ~30 groups: the 33rd (an app opened later, e.g. the browser) went untracked and never showed
const TInt KMaxTiles = 2;

// Compose mode (wsini PHECOMPTILE <uid> <uid>): every window group draws into its own off-screen target (the redraw
// brackets route the window server's drawing there; CHANGETRACKING makes it draw every window whole, covered or not), and
// End() composes the targets back to front. The groups named in PHECOMPTILE are the tiles: when two of them run, they are
// drawn side by side, scaled; otherwise every group is drawn where the window server put it.
class TGcProxy : public MWsGraphicsContext
	{
public:
	MWsGraphicsContext* iTarget;
	TInt iOriginLog;				// diagnostics (PHECOMPFRAMELOG): the next SetOrigin calls are logged
	const TRegion* iShape;			// the shape of the window being drawn (screen coordinates), NULL if it has none
	inline MWsGraphicsContext* T() const { return iTarget; }
	// a shaped window draws only inside its shape. With change tracking the server draws each window whole, not clipped
	// by its own shape, so a shaped window would paint its whole rectangle into the group's target (the Notes editor's
	// line window over the lined page)
	void SetClippingRegion(const TRegion& aRegion)
		{
		if (!iShape)
			{
			T()->SetClippingRegion(aRegion);
			return;
			}
		RRegion r;
		r.Copy(aRegion);
		r.Intersect(*iShape);
		T()->SetClippingRegion(r);
		r.Close();
		}
	void ResetClippingRegion()
		{
		if (iShape)
			T()->SetClippingRegion(*iShape);
		else
			T()->ResetClippingRegion();
		}
	TAny* ResolveObjectInterface(TUint aTypeId)
		{
		if (aTypeId == MWsGraphicsContext::EWsObjectInterfaceId)
			return static_cast<MWsGraphicsContext*>(this);
		return iTarget->ResolveObjectInterface(aTypeId);
		}
#include "phecompfwd.inc"
	};

// what the stage knows of one window group
// a top-level window of a group
struct TTop
	{
	const MWsWindowTreeNode* iNode;
	TRect iRect;					// where it was last
	TBool iShown;					// whether it is visible (activated and not hidden)
	TBool iActive;					// activated
	TBool iHidden;					// made invisible (RWindowBase::SetVisible(EFalse))
	TBool iAlpha;					// draws with an alpha channel over what is behind it (RWindowBase::SetTransparencyAlphaChannel): it covers nothing
	};

struct TGroup
	{
	const MWsWindowTreeNode* iNode;
	TInt iId;						// the window group identifier (RWindowGroup::Identifier)
	TBuf8<40> iName;				// the start of its name (the app's caption follows the UID)
	TInt iRedraws;					// window redraw brackets since the last summary
	TRect iBounds;					// the union of its top-level windows' extents
	TUint32 iUid;					// the app UID from the name ("<nn>.<uid hex>.<caption>"), 0 if none
	CPheTarget* iTarget;			// compose mode: its off-screen target (made at its first redraw)
	TAny* iSource;					// ... as a drawable source of the next stage
	TTop* iTop;						// its top-level windows: iTops of iTopRoom entries (the dialler has 17, an array of 16 lost its main one)
	TInt iTopRoom;
	TBool iCovered;					// behind a group that covers the screen (not shown, no target)
	TBool iDropped;					// its target was freed while it was covered: repaint when it shows
	TInt iTops;
	// R2 (W3): where the window server places this group on the screen: its screen device's size (the app screen mode), the
	// integer scale it is shown at and the origin of the scaled screen. Scale 1 at the origin = shown as it is.
	TSize iAppSize;
	TInt iScale;
	TPoint iOrigin;
	inline TBool Scaled() const { return iScale > 1 || iOrigin != TPoint(0, 0); }
	inline TRect Placed(const TRect& aRect) const
		{
		return Scaled() ? TRect(iOrigin.iX + aRect.iTl.iX * iScale, iOrigin.iY + aRect.iTl.iY * iScale,
								iOrigin.iX + aRect.iBr.iX * iScale, iOrigin.iY + aRect.iBr.iY * iScale) : aRect;
		}
	// whether the windows it shows now leave nothing of aScreen open. (Not iBounds: a program that hid its pages and shows
	// only a note over another program's window does not cover that one.)
	TBool Covers(const TRect& aScreen) const
		{
		RRegionBuf<16> open(aScreen);
		for (TInt t = 0; t < iTops && !open.IsEmpty(); ++t)
			if (iTop[t].iShown)
				open.SubRect(iTop[t].iRect);
		const TBool covers = !open.CheckError() && open.IsEmpty();
		open.Close();
		return covers;
		}
	TBool AddTop(const MWsWindowTreeNode& aNode, const TRect& aRect)
		{
		if (iTops == iTopRoom)
			{
			TTop* more = (TTop*)User::ReAlloc(iTop, (iTopRoom + 16) * sizeof(TTop));
			if (!more)
				return EFalse;
			iTop = more;
			iTopRoom += 16;
			}
		TTop& t = iTop[iTops++];
		t.iNode = &aNode;
		t.iRect = aRect;
		t.iShown = t.iActive = t.iHidden = t.iAlpha = EFalse;
		return ETrue;
		}
	};

// asked by the window server's pointer pre-processing (core wserv_board pointer_nga.cpp): may move or drop a pointer event
class MPhePointerFilter
	{
public:
	enum { ETypeId = 0xE7017C02 };
	virtual TBool FilterPointer(TRawEvent& aEvent) = 0;	// EFalse = drop it
	};

// R2 (W3): the window server tells the stage where it places a window group (core wserv_board scrdev_nga.cpp)
class MPheGroupPlacement
	{
public:
	enum { ETypeId = 0xE7017C03 };
	virtual void GroupPlacement(TInt aGroupId, const TSize& aAppSize, TInt aScale, const TPoint& aOrigin) = 0;
	};

NONSHARABLE_CLASS(CPheCompStage) : public CWsRenderStage, public MWsWindowTreeObserver, public MWsDrawAnnotationObserver,
	public MPhePointerFilter, public MPheGroupPlacement
	{
public:
	// MPheGroupPlacement
	void GroupPlacement(TInt aGroupId, const TSize& aAppSize, TInt aScale, const TPoint& aOrigin);
	static CPheCompStage* NewL(CWsRenderStage* aNext, MWsIniFile* aIni, MWsScreenRedraw* aRedraw);
	// MPhePointerFilter
	TBool FilterPointer(TRawEvent& aEvent);
	TBool MapScaled(TRawEvent& aEvent);
	// R2d: the window server's text cursor (MWsTextCursor). The display stage draws it into the UI buffer, where the next composition
	// overdraws it; here it is drawn into the cursor window's group target, so it stays until the window is redrawn (flash off)
	void DrawCursor(const MWsTextCursor::TTextCursorInfo& aInfo);
	class TCursor : public MWsTextCursor
		{
	public:
		CPheCompStage* iOwner;
		void DrawTextCursor(const TTextCursorInfo& aInfo) { iOwner->DrawCursor(aInfo); }
		TAny* ResolveObjectInterface(TUint) { return NULL; }
		} iCursor;
	TInt iPressGroup;
	~CPheCompStage();
	// CWsRenderStage
	void Begin(const TRegion* aRegion);
	void End(TRequestStatus* aFinished);
	TAny* ResolveObjectInterface(TUint aTypeId);
	// MWsWindowTreeObserver
	void NodeCreated(const MWsWindowTreeNode& aNode, const MWsWindowTreeNode* aParent);
	void NodeReleased(const MWsWindowTreeNode& aNode);
	void NodeActivated(const MWsWindowTreeNode& aNode);
	void NodeExtentChanged(const MWsWindowTreeNode& aNode, const TRect& aRect);
	void SiblingOrderChanged(const MWsWindowTreeNode& aNode, TInt aNewPos);
	void FlagChanged(const MWsWindowTreeNode& aNode, TFlags aFlag, TBool aNewValue);
	void AttributeChanged(const MWsWindowTreeNode&, TAttributes) {}
	void FadeCountChanged(const MWsWindowTreeNode&, TInt) {}
	void TransparentRegionChanged(const MWsWindowTreeNode&, const TRegion&, const TRegion*) {}
	void ElementAdded(const MWsWindowTreeNode& aNode, const MWsElement& aElement);
	void MovedToWindowGroup(const MWsWindowTreeNode&, const MWsWindowTreeNode&) {}
	void WindowGroupChained(const MWsWindowTreeNode& aParent, const MWsWindowTreeNode& aChild);
	void WindowGroupChainBrokenAfter(const MWsWindowTreeNode&) {}
	void FadeAllChildren(const MWsWindowTreeNode&, TBool) {}
	// MWsDrawAnnotationObserver
	void WindowRedrawStart(const MWsWindowTreeNode& aNode, const TRegion& aRegion);
	void WindowRedrawEnd(const MWsWindowTreeNode& aNode);
	void WindowAnimRedrawStart(const MWsWindowTreeNode& aNode, const TRegion& aRegion);
	void WindowAnimRedrawEnd(const MWsWindowTreeNode& aNode);
	void SpriteRedrawStart(const MWsWindowTreeNode&, const TRegion&) {}
	void SpriteRedrawEnd(const MWsWindowTreeNode&) {}
	void SpriteFlash(const MWsWindowTreeNode&, TBool) {}
	void SegmentRedrawStart(const TRegion&) {}
	void SegmentRedrawEnd() {}
private:
	CPheCompStage() {}
	void ConstructComposeL(MWsIniFile* aIni);
	TGroup* Group(const MWsWindowTreeNode* aNode);
	void AddDirty(const TGroup* aGroup, const TRegion& aRegion);
	TUint32 iFullTick;	// when a whole frame was last forced (a layout change, a new or newly shown group): whole frames go on for 500 ms
	static const MWsWindowTreeNode* GroupOf(const MWsWindowTreeNode& aNode);
	void Summary();
	TInt MakeTarget(CPheTarget*& aTarget, TAny*& aSource, TBool aSurface = EFalse);
	void SceneElements(TBool aShow, const TRect& aScreen);
	void DropTarget(CPheTarget*& aTarget, TAny*& aSource);
	TInt TileOf(const TGroup& aGroup) const;
	void Compose(TRequestStatus* aFinished);
	void SetUid(TGroup& aGroup);
	TRect TileRect(TInt aTile, const TSize& aScreen) const;
	void TopGone(TGroup& aGroup, const TRect& aRect, const MWsWindowTreeNode* aExcept);
	void UpdateTarget(TGroup& aGroup);
	void Repaint(TGroup& aGroup);
	void Prune(const TSize& aSize);
	void RequestFocus(const MWsWindowTreeNode* aGroupNode);
	static TInt FocusThread(TAny* aSelf);
	TGroup* GroupOfTop(const MWsWindowTreeNode& aNode, TInt& aTop);
	void OpenSurfaces(const TGroup& aGroup, const TRegion& aShown);
private:
	// pointer + focus (tiling)
	MWsScreenRedraw* iRedraw;
	TBool iTiling;
	const MWsWindowTreeNode* iTileNode[KMaxTiles];
	const MWsWindowTreeNode* iFocusNode;
	TPoint iTileOffset[KMaxTiles];
	TInt iDragTile;
	TPoint iDragLast;
	TInt iPressTile;
	RSemaphore iFocusSem;
	RThread iFocusThread;
	TBool iFocusThreadUp;
	volatile TInt iFocusRequest;
	// compose mode
	TBool iCompose;
	TGcProxy iProxy;
	RRegion iDirty;					// compose: what the window server drew since the last frame (screen coordinates)
	TBool iFull;					// compose: the whole screen next frame (order, visibility, extent, tiles changed)
	TSize iLastSize;
	MWsGraphicsContext* iNextGc;
	MWsDrawableSourceProvider* iSources;
	MWsScene* iScene;						// wsini PHECOMPSCENE: the groups are scene elements (no per-frame copy)
	MWsElement* iSceneTop;					// the topmost element that is not ours (the window server's UI element)
	TBool iSceneShown;						// our elements are in the scene
	TSize iSize;							// the targets: square, the screen's longer side (either orientation fits)
	MWsScreenDevice* iDevice;
	TInt iScreenNumber;
	CPheTarget* iSink;						// drawing of covered groups (1x1, never shown)
	CPheTarget* iRest;					// drawing outside any window group bracket (root window, sprites)
	TAny* iRestSource;
	TUint32 iTileUid[KMaxTiles];
	TInt iTileUids;
	const MWsWindowTreeNode* iOrder[KMaxGroups];	// the window groups front to back (SiblingOrderChanged)
	TInt iOrderCount;
	TUint32 iComposed;
	TInt iTargets;
private:
	TGroup iGroups[KMaxGroups];
	const MWsWindowTreeNode* iSurfaceNode[KMaxSurfaceWindows];	// the windows that got a surface (ElementAdded)
	TInt iSurfaceNodes;
	TInt iCount;
	const MWsWindowTreeNode* iDrawing;		// the window inside a redraw bracket (NULL outside)
	TUint32 iFrames, iFramesLogged;
	TInt iCursorLog;
	TInt iDbg;								// wsini PHECOMPDBG <n> (diagnostics): 1 = do not draw the rest, 2 = clear red
	TBool iFrameLog;						// wsini PHECOMPFRAMELOG: one log line per composed frame (the key-to-frame latency measurement)
	TUint32 iComposeTicks, iComposeMax, iComposes;	// FastCounter time spent in Compose() since the last summary
	TUint32 iLastSummary;					// User::NTickCount of the last summary
	};

CPheCompStage* CPheCompStage::NewL(CWsRenderStage* aNext, MWsIniFile* aIni, MWsScreenRedraw* aRedraw)
	{
	CPheCompStage* self = new(ELeave) CPheCompStage;
	CleanupStack::PushL(self);
	self->BaseConstructL();
	self->iRedraw = aRedraw;
	self->iDragTile = self->iPressTile = self->iPressGroup = KErrNotFound;
	self->SetNext(aNext);
	self->ConstructComposeL(aIni);
	CleanupStack::Pop(self);
	RDebug::Printf("PH: [phecomp] stage up (%s)", self->iCompose ? "compose" : "trace, pass-through");
	return self;
	}

// PHECOMPTILE <uid hex> [<uid hex>]: compose mode, these apps are the tiles
void CPheCompStage::ConstructComposeL(MWsIniFile* aIni)
	{
	_LIT(KTile, "PHECOMPTILE");
	_LIT(KCompose, "PHECOMPCOMPOSE");
	TPtrC tiles;
	// compose mode is asked for by PHECOMPCOMPOSE (every group in its own target) or by PHECOMPTILE (which also names the two tiled apps); with neither the stage only traces
	const TBool haveTiles = aIni && aIni->FindVar(KTile, tiles);
	if (!aIni || (!haveTiles && !aIni->FindVar(KCompose)))
		return;
	TLex lex(haveTiles ? tiles : TPtrC());
	while (iTileUids < KMaxTiles && !lex.Eos())
		{
		lex.SkipSpace();
		TUint32 uid;
		if (lex.Val(uid, EHex) != KErrNone)
			break;
		iTileUid[iTileUids++] = uid;
		}
	iNextGc = Next()->ObjectInterface<MWsGraphicsContext>();
	iSources = iNextGc ? iNextGc->ObjectInterface<MWsDrawableSourceProvider>() : NULL;
	MWsScreenDevice* dev = Next()->ObjectInterface<MWsScreenDevice>();
	if (!iSources || !dev)
		{
		RDebug::Printf("PH: [phecomp] next stage has no GC / drawable sources / screen device: trace only");
		return;
		}
	iDevice = dev;
	_LIT(KFrameLog, "PHECOMPFRAMELOG");
	iFrameLog = aIni->FindVar(KFrameLog);
	_LIT(KDbgKey, "PHECOMPDBG");
	iDbg = 0;
	aIni->FindVar(KDbgKey, iDbg);
	_LIT(KScene, "PHECOMPSCENE");
	if (aIni->FindVar(KScene))
		{
		iScene = Next()->ObjectInterface<MWsScene>();
		RDebug::Printf("PH: [phecomp] scene elements %s", iScene ? "on" : "asked for, but the next stage has no MWsScene");
		}
	const TSize s = dev->SizeInPixels();
	iSize = TSize(Max(s.iWidth, s.iHeight), Max(s.iWidth, s.iHeight));
	iScreenNumber = dev->ScreenNumber();
	User::LeaveIfError(MakeTarget(iRest, iRestSource));
	iSink = CPheTarget::NewL(TSize(1, 1), iScreenNumber);
	iProxy.iTarget = iRest->Gc();
	iProxy.iShape = NULL;
	iCompose = ETrue;
	RDebug::Printf("PH: [phecomp] compose %dx%d, tiles %08x %08x", iSize.iWidth, iSize.iHeight, iTileUid[0], iTileUid[1]);
	}

// an off-screen target the size of the screen, with alpha (a group that draws only part of the screen leaves the rest
// transparent), cleared, and known to the next stage as a drawable source
TInt CPheCompStage::MakeTarget(CPheTarget*& aTarget, TAny*& aSource, TBool aSurface)
	{
	aTarget = NULL;
	aSource = NULL;
	TRAPD(err, aTarget = CPheTarget::NewL(iDevice->SizeInPixels(), iScreenNumber, aSurface && iScene));
	if (err == KErrNone && aTarget->HasSurface())
		{
		err = iScene->RegisterSurface(aTarget->SurfaceId());
		if (err == KErrNone)
			{
			TRAP(err, aTarget->iElement = iScene->CreateSceneElementL());
			if (err == KErrNone)
				{
				const TRect r(aTarget->Size());
				aTarget->iElement->ConnectSurface(aTarget->SurfaceId());
				aTarget->iElement->SetSourceRectangle(r);
				aTarget->iElement->SetDestinationRectangle(r);
				TUint32 flags = 0;
				aTarget->iElement->GetTargetRendererFlags(flags);
				aTarget->iElement->SetTargetRendererFlags(flags | MWsElement::EElementTransparencySource);
				}
			else
				iScene->UnregisterSurface(aTarget->SurfaceId());
			}
		if (err != KErrNone)
			RDebug::Printf("PH: [phecomp] scene element: %d", err);
		iFull = ETrue;
		}
	if (err == KErrNone)
		err = iSources->CreateDrawableSource(aTarget->Id(), aSource);
	if (err != KErrNone)
		{
		RDebug::Printf("PH: [phecomp] off-screen target: %d", err);
		DropTarget(aTarget, aSource);
		return err;
		}
	MWsGraphicsContext* gc = aTarget->Gc();
	gc->SetDrawMode(MWsGraphicsContext::EDrawModeWriteAlpha);
	gc->SetBrushColor(TRgb(0, 0, 0, 0));
	gc->Clear();
	gc->SetDrawMode(MWsGraphicsContext::EDrawModePEN);
	return KErrNone;
	}

void CPheCompStage::DropTarget(CPheTarget*& aTarget, TAny*& aSource)
	{
	if (aSource && iSources)
		iSources->CloseDrawableSource(aSource);
	aSource = NULL;
	if (aTarget && aTarget->iElement && iScene)
		{
		iScene->RemoveSceneElement(aTarget->iElement);	// (not inserted: KErrArgument, harmless)
		iScene->DestroySceneElement(aTarget->iElement);
		iScene->UnregisterSurface(aTarget->SurfaceId());
		aTarget->iElement = NULL;
		iFull = ETrue;
		}
	delete aTarget;
	aTarget = NULL;
	}

CPheCompStage::~CPheCompStage()
	{
	iDirty.Close();
	for (TInt i = 0; i < iCount; ++i)
		{
		DropTarget(iGroups[i].iTarget, iGroups[i].iSource);
		User::Free(iGroups[i].iTop);
		}
	DropTarget(iRest, iRestSource);
	delete iSink;
	if (iFocusThreadUp)
		{
		iFocusThread.Kill(KErrNone);
		iFocusThread.Close();
		iFocusSem.Close();
		}
	}

TAny* CPheCompStage::ResolveObjectInterface(TUint aTypeId)
	{
	switch (aTypeId)
		{
	case MWsWindowTreeObserver::EWsObjectInterfaceId:
		return static_cast<MWsWindowTreeObserver*>(this);
	case MWsDrawAnnotationObserver::EWsObjectInterfaceId:
		return static_cast<MWsDrawAnnotationObserver*>(this);
	case MWsGraphicsContext::EWsObjectInterfaceId:
		if (iCompose)
			return static_cast<MWsGraphicsContext*>(&iProxy);
		break;
	case MPhePointerFilter::ETypeId:
		if (iCompose)
			return static_cast<MPhePointerFilter*>(this);
		break;
	case MWsTextCursor::EWsObjectInterfaceId:
		if (iCompose)
			{
			iCursor.iOwner = this;
			return static_cast<MWsTextCursor*>(&iCursor);
			}
		break;
	case MPheGroupPlacement::ETypeId:
		if (iCompose)
			return static_cast<MPheGroupPlacement*>(this);
		break;
	case MWsDrawableSourceProvider::EWsObjectInterfaceId:
	case MWsFader::EWsObjectInterfaceId:
		if (iCompose)
			return iProxy.ResolveObjectInterface(aTypeId);	// the target being drawn now
		break;
		}
	return CWsRenderStage::ResolveObjectInterface(aTypeId);	// the next stage (the GC, the scene, the display ...)
	}

void CPheCompStage::Begin(const TRegion* aRegion)
	{
	if (!iCompose)
		Next()->Begin(aRegion);
	else if (aRegion)
		iDirty.Union(*aRegion);		// sprites and the like (CHANGETRACKING: the windows report their own regions below)
	// compose mode: the window server draws into the targets now; End() composes the whole screen
	}

TInt CPheCompStage::TileOf(const TGroup& aGroup) const
	{
	for (TInt i = 0; i < iTileUids; ++i)
		if (aGroup.iUid && aGroup.iUid == iTileUid[i])
			return i;
	return KErrNotFound;
	}

TGroup* CPheCompStage::GroupOfTop(const MWsWindowTreeNode& aNode, TInt& aTop)
	{
	if (aNode.NodeType() != MWsWindowTreeNode::EWinTreeNodeClient)
		return NULL;
	for (TInt i = 0; i < iCount; ++i)
		for (TInt t = 0; t < iGroups[i].iTops; ++t)
			if (iGroups[i].iTop[t].iNode == &aNode)
				{
				aTop = t;
				return &iGroups[i];
				}
	return NULL;
	}

// a top-level window left aRect: clear it in the group's target, let the group's other visible windows repaint it
void CPheCompStage::TopGone(TGroup& aGroup, const TRect& aRect, const MWsWindowTreeNode* aExcept)
	{
	if (!iCompose || !aGroup.iTarget || aRect.IsEmpty())
		return;
	MWsGraphicsContext* gc = aGroup.iTarget->Gc();
	gc->ResetClippingRegion();
	gc->SetOrigin(TPoint(0, 0));
	gc->SetDrawMode(MWsGraphicsContext::EDrawModeWriteAlpha);
	gc->SetBrushColor(TRgb(0, 0, 0, 0));
	gc->Clear(aRect);
	gc->SetDrawMode(MWsGraphicsContext::EDrawModePEN);
	for (TInt t = 0; t < aGroup.iTops; ++t)
		if (aGroup.iTop[t].iShown && aGroup.iTop[t].iNode != aExcept && aGroup.iTop[t].iNode->Window())
			{
			TRect r(aRect);
			r.Intersection(aGroup.iTop[t].iRect);
			if (r.IsEmpty())
				continue;
			r.Move(-aGroup.iTop[t].iRect.iTl);
			const_cast<MWsWindow*>(aGroup.iTop[t].iNode->Window())->Invalidate(&r);
			}
	if (iRedraw)
		iRedraw->ScheduleRender(0);
	}

// a group whose target was freed (or is the wrong size): all its shown top-level windows repaint
void CPheCompStage::Repaint(TGroup& aGroup)
	{
	for (TInt t = 0; t < aGroup.iTops; ++t)
		if (aGroup.iTop[t].iShown && aGroup.iTop[t].iNode->Window())
			const_cast<MWsWindow*>(aGroup.iTop[t].iNode->Window())->Invalidate(NULL);
	}

// memory: front to back, the groups down to (and with) the first one that covers the screen keep their targets; the ones
// behind it free theirs (tiles never) and repaint once they are in front again. A target of the wrong size (the UI
// turned) is freed too.
void CPheCompStage::Prune(const TSize& aSize)
	{
	TBool covered = EFalse;
	if (iRest->Size() != aSize)
		{
		CPheTarget* old = iRest;
		TAny* oldSource = iRestSource;
		if (MakeTarget(iRest, iRestSource) == KErrNone)
			DropTarget(old, oldSource);
		else
			{
			iRest = old;
			iRestSource = oldSource;
			}
		iProxy.iTarget = iRest->Gc();
		}
	for (TInt o = 0; o < iOrderCount; ++o)
		{
		TGroup* g = Group(iOrder[o]);
		if (!g)
			continue;
		const TBool tile = TileOf(*g) >= 0;
		if (g->iTarget && g->iTarget->Size() != aSize)
			{
			DropTarget(g->iTarget, g->iSource);
			--iTargets;
			g->iDropped = ETrue;
			}
		g->iCovered = covered && !tile;
		if (covered && !tile)
			{
			if (g->iTarget)
				{
				DropTarget(g->iTarget, g->iSource);
				RDebug::Printf("PH: [phecomp] group %d covered, target freed (%d targets)", g->iId, --iTargets);
				g->iDropped = ETrue;
				}
			continue;
			}
		if (g->iDropped)
			{
			g->iDropped = EFalse;
			Repaint(*g);
			}
		// a window that draws with an alpha channel (the task switcher's) lets what is behind it show: the groups behind stay
		TBool alphaFull = EFalse;
		for (TInt t = 0; t < g->iTops; ++t)
			if (g->iTop[t].iShown && g->iTop[t].iAlpha && g->iTop[t].iRect.Width() >= aSize.iWidth / 2 && g->iTop[t].iRect.Height() >= aSize.iHeight / 2)
				alphaFull = ETrue;
		if (!tile && g->iTarget && g->iUid && !alphaFull && g->Covers(TRect(aSize)))
			covered = ETrue;
		}
	}

// scene mode: the groups' targets are elements above the window server's UI element (which now carries only the "rest":
// the root window and sprites), back to front in the group order. Re-stacked after a structural change; while tiling (the
// tiles are scaled copies) they are taken out of the scene.
void CPheCompStage::SceneElements(TBool aShow, const TRect& aScreen)
	{
	if (!aShow)
		{
		if (iSceneShown)
			for (TInt i = 0; i < iCount; ++i)
				if (iGroups[i].iTarget && iGroups[i].iTarget->iElement)
					iScene->RemoveSceneElement(iGroups[i].iTarget->iElement);
		iSceneShown = EFalse;
		return;
		}
	if (iSceneShown && !iFull)
		return;
	for (TInt i = 0; i < iCount; ++i)
		if (iGroups[i].iTarget && iGroups[i].iTarget->iElement)
			iScene->RemoveSceneElement(iGroups[i].iTarget->iElement);
	MWsElement* below = iSceneTop;
	for (TInt o = iOrderCount - 1; o >= 0; --o)
		{
		TGroup* g = Group(iOrder[o]);
		if (!g || !g->iTarget || !g->iTarget->iElement || g->iCovered)
			continue;
		MWsElement* e = g->iTarget->iElement;
		// R4: a group the window server places (R2: its app screen scaled and centred) is scaled by the compositor itself: the element's
		// source is the group's app screen in its target, its destination the placed rectangle (OpenWF-C, on the GPU where there is one)
		const TBool placed = g->Scaled() && g->iAppSize.iWidth;
		const TRect src = placed ? TRect(g->iAppSize) : aScreen;
		const TRect dest = placed ? g->Placed(src) : aScreen;
		e->SetSourceRectangle(src);
		e->SetDestinationRectangle(dest);
		// only the group's own windows: clip the element to their extent (the UI element shows the rest)
		TRect clip(placed ? g->Placed(g->iBounds) : g->iBounds);
		clip.Intersection(dest);
		e->SetDestinationClippingRect(clip.IsEmpty() ? dest : clip);
		if (!below)
			{
			// the first time: put ours at the bottom, walk up to the top of the others, and put it back above that
			iScene->InsertSceneElement(e, NULL);
			MWsElement* top = NULL;
			for (MWsElement* x = e->ElementAbove(); x; x = x->ElementAbove())
				top = x;
			iScene->RemoveSceneElement(e);
			iSceneTop = top;
			below = top;
			}
		const TInt err = iScene->InsertSceneElement(e, below);
		if (err != KErrNone)
			RDebug::Printf("PH: [phecomp] scene insert: %d", err);
		below = e;
		}
	iSceneShown = ETrue;
	}

// memory: a group keeps its target only while it shows a window (tiles keep theirs); it gets a new one at its next
// redraw, and showing a window makes the window server redraw it (CHANGETRACKING)
void CPheCompStage::UpdateTarget(TGroup& aGroup)
	{
	if (!iCompose || !aGroup.iTarget || TileOf(aGroup) >= 0)
		return;
	for (TInt t = 0; t < aGroup.iTops; ++t)
		if (aGroup.iTop[t].iShown)
			return;
	DropTarget(aGroup.iTarget, aGroup.iSource);
	RDebug::Printf("PH: [phecomp] group %d: nothing shown, target freed (%d targets)", aGroup.iId, --iTargets);
	if (iRedraw)
		iRedraw->ScheduleRender(0);		// what it covered may have to repaint, and nothing else asks for a frame
	}

// a tile: half the width less a margin, the screen's aspect, moved by dragging
TRect CPheCompStage::TileRect(TInt aTile, const TSize& aScreen) const
	{
	const TInt w = aScreen.iWidth / 2 - 24;
	const TInt h = w * aScreen.iHeight / aScreen.iWidth;
	const TPoint tl(12 + aTile * (aScreen.iWidth / 2), (aScreen.iHeight - h) / 2);
	return TRect(tl + iTileOffset[aTile], TSize(w, h));
	}

// tiling: a press in the focused tile goes to its app, mapped to the app's own (full-screen) coordinates; a press in the
// other tile only focuses it (click-to-focus); a press on a tile's frame band drags the tile; anything else is dropped.
// Not tiling: every event passes unchanged.

void CPheCompStage::DrawCursor(const MWsTextCursor::TTextCursorInfo& aInfo)
	{
	if (!aInfo.iWindow || aInfo.iRegion.CheckError() || aInfo.iRegion.IsEmpty())
		return;
	const TRect abs = aInfo.iWindow->AbsRect();
	TGroup* target = NULL;
	for (TInt o = 0; o < iOrderCount && !target; ++o)
		if (TGroup* g = Group(iOrder[o]))
			if (g->iTarget && !g->iCovered)
				for (TInt t = 0; t < g->iTops; ++t)
					if (g->iTop[t].iShown && g->iTop[t].iRect.Contains(abs.iTl))
						{
						target = g;
						break;
						}
	if (!target)
		{
		if (iFrameLog && iCursorLog < 40)
			{
			++iCursorLog;
			RDebug::Printf("PH: [phecomp] cursor NOT drawn: no group target holds window %d,%d", abs.iTl.iX, abs.iTl.iY);
			}
		return;
		}
	if (iFrameLog && iCursorLog < 40)
		{
		++iCursorLog;
		RDebug::Printf("PH: [phecomp] cursor drawn: group %d, window %d,%d, cursor %d,%d %dx%d type %d", target->iId, abs.iTl.iX, abs.iTl.iY,
					   aInfo.iCursorRect.iTl.iX, aInfo.iCursorRect.iTl.iY, aInfo.iCursorRect.Width(), aInfo.iCursorRect.Height(), aInfo.iTextCursorType);
		}
	MWsGraphicsContext* gc = target->iTarget->Gc();
	gc->SetDrawMode(MWsGraphicsContext::EDrawModePEN);
	if (aInfo.iTextCursorType == TTextCursor::ETypeRectangle)
		{
		gc->SetBrushStyle(MWsGraphicsContext::ESolidBrush);
		gc->SetPenStyle(MWsGraphicsContext::ENullPen);
		gc->SetBrushColor(PH_TEXT_CURSOR_COLOR);
		}
	else
		{
		gc->SetBrushStyle(MWsGraphicsContext::ENullBrush);
		gc->SetPenStyle(MWsGraphicsContext::ESolidPen);
		gc->SetPenColor(PH_TEXT_CURSOR_COLOR);
		}
	gc->SetClippingRegion(aInfo.iRegion);
	gc->SetOrigin(aInfo.iWindow->Origin());
	gc->DrawRect(aInfo.iCursorRect);
	PhDrawTextCursorEdge(*gc, aInfo.iTextCursorType, aInfo.iCursorRect);
	gc->SetOrigin(TPoint(0, 0));
	gc->ResetClippingRegion();
	TRect r(aInfo.iCursorRect);
	r.Move(aInfo.iWindow->Origin());
	TBool placed = EFalse;		// a cursor in a placed group: its window coordinates are the app's -- the whole frame, as before
	for (TInt i = 0; i < iCount && !placed; ++i)
		placed = iGroups[i].Scaled() && iGroups[i].iTarget;
	if (placed)
		iFull = ETrue;
	else
		iDirty.AddRect(r);
	if (iRedraw)
		iRedraw->ScheduleRender(0);
	}

void CPheCompStage::GroupPlacement(TInt aGroupId, const TSize& aAppSize, TInt aScale, const TPoint& aOrigin)
	{
	for (TInt i = 0; i < iCount; ++i)
		if (iGroups[i].iId == aGroupId)
			{
			TGroup& g = iGroups[i];
			if (g.iAppSize == aAppSize && g.iScale == aScale && g.iOrigin == aOrigin)
				return;
			g.iAppSize = aAppSize;
			g.iScale = aScale;
			g.iOrigin = aOrigin;
			RDebug::Printf("PH: [phecomp] group %d placed: app screen %dx%d at x%d, origin %d,%d", aGroupId, aAppSize.iWidth,
						   aAppSize.iHeight, aScale, aOrigin.iX, aOrigin.iY);
			iFull = ETrue;
			if (iRedraw)
				iRedraw->ScheduleRender(0);
			return;
			}
	}

// W5: a press on a scaled group goes to the window server in that group's own coordinates (the front group whose window is
// under the point decides)
TBool CPheCompStage::MapScaled(TRawEvent& aEvent)
	{
	TBool any = EFalse;
	for (TInt i = 0; i < iCount && !any; ++i)
		any = iGroups[i].Scaled();
	if (!any)
		return ETrue;
	const TRawEvent::TType type = aEvent.Type();
	if (type != TRawEvent::EButton1Down && type != TRawEvent::EButton1Up && type != TRawEvent::EPointerMove)
		return ETrue;
	const TSize size = iDevice->SizeInPixels();
	if (size.iWidth > size.iHeight)
		return ETrue;						// a turned mode: the digitiser's coordinates differ (not placed here)
	const TPoint p = aEvent.Pos();
	if (type == TRawEvent::EButton1Down)
		{
		iPressGroup = KErrNotFound;
		for (TInt o = 0; o < iOrderCount && iPressGroup == KErrNotFound; ++o)
			{
			TGroup* g = Group(iOrder[o]);
			if (!g || !g->iSource || g->iCovered)
				continue;
			for (TInt t = 0; t < g->iTops; ++t)
				if (g->iTop[t].iShown && g->Placed(g->iTop[t].iRect).Contains(p))
					{
					iPressGroup = g->iId;
					break;
					}
			}
		}
	if (iPressGroup == KErrNotFound)
		{
		// a move without a press: the front group's mapping
		for (TInt o = 0; o < iOrderCount && iPressGroup == KErrNotFound; ++o)
			if (TGroup* g = Group(iOrder[o]))
				if (g->iSource && !g->iCovered && g->iTops && g->Placed(g->iBounds).Contains(p))
					iPressGroup = g->iId;
		if (iPressGroup == KErrNotFound)
			return ETrue;
		}
	TInt scale = 1;
	TPoint origin(0, 0);
	for (TInt i = 0; i < iCount; ++i)
		if (iGroups[i].iId == iPressGroup)
			{
			scale = iGroups[i].iScale;
			origin = iGroups[i].iOrigin;
			}
	if (type == TRawEvent::EButton1Up)
		iPressGroup = KErrNotFound;
	if (scale == 1 && origin == TPoint(0, 0))
		return ETrue;
	aEvent.Set(type, (p.iX - origin.iX) / scale, (p.iY - origin.iY) / scale);
	return ETrue;
	}

TBool CPheCompStage::FilterPointer(TRawEvent& aEvent)
	{
	if (!iCompose)
		return ETrue;
	if (!iTiling)
		return MapScaled(aEvent);
	const TRawEvent::TType type = aEvent.Type();
	if (type != TRawEvent::EButton1Down && type != TRawEvent::EButton1Up && type != TRawEvent::EPointerMove)
		return ETrue;
	const TSize size = iDevice->SizeInPixels();
	// the event is still in the digitiser's (portrait) coordinates; a landscape mode is the portrait one turned
	const TBool turned = size.iWidth > size.iHeight;
	const TPoint raw = aEvent.Pos();
	const TPoint p = turned ? TPoint(raw.iY, size.iHeight - 1 - raw.iX) : raw;
	TInt tile = KErrNotFound;
	if (type == TRawEvent::EButton1Down)
		{
		// the focused tile first (it is drawn above the other one where they overlap)
		for (TInt pass = 0; pass < 2 && tile < 0; ++pass)
			for (TInt t = 0; t < KMaxTiles; ++t)
				{
				if (!iTileNode[t] || ((iTileNode[t] == iFocusNode) != (pass == 0)))
					continue;
				const TRect r = TileRect(t, size);
				TRect band(r);
				band.Grow(12, 12);
				if (r.Contains(p))
					{
					if (iTileNode[t] != iFocusNode)
						{
						RequestFocus(iTileNode[t]);
						return EFalse;
						}
					tile = iPressTile = t;
					break;
					}
				if (band.Contains(p))
					{
					iDragTile = t;
					iDragLast = p;
					return EFalse;
					}
				}
		if (tile < 0)
			return EFalse;
		}
	else if (iDragTile >= 0)
		{
		iTileOffset[iDragTile] += p - iDragLast;
		iDragLast = p;
		if (type == TRawEvent::EButton1Up)
			{
			RDebug::Printf("PH: [phecomp] tile %d dragged to offset (%d,%d)", iDragTile, iTileOffset[iDragTile].iX,
						   iTileOffset[iDragTile].iY);
			iDragTile = KErrNotFound;
			}
		if (iRedraw)
			iRedraw->ScheduleRender(0);
		return EFalse;
		}
	else if (iPressTile >= 0)
		{
		tile = iPressTile;
		if (type == TRawEvent::EButton1Up)
			iPressTile = KErrNotFound;
		}
	else
		{
		// a move without a press: to the focused tile's app if it is over it
		for (TInt t = 0; t < KMaxTiles; ++t)
			if (iTileNode[t] && iTileNode[t] == iFocusNode && TileRect(t, size).Contains(p))
				tile = t;
		if (tile < 0)
			return EFalse;
		}
	const TRect r = TileRect(tile, size);
	const TPoint q((p.iX - r.iTl.iX) * size.iWidth / r.Width(), (p.iY - r.iTl.iY) * size.iHeight / r.Height());
	if (turned)
		aEvent.Set(type, size.iHeight - 1 - q.iY, q.iX);
	else
		aEvent.Set(type, q.iX, q.iY);
	return ETrue;
	}

// focus: a window group comes to the front through a window server client of our own (a thread in this process: the
// stage itself must not wait on the server it runs in)
void CPheCompStage::RequestFocus(const MWsWindowTreeNode* aGroupNode)
	{
	if (!aGroupNode || !aGroupNode->WindowGroup())
		return;
	if (!iFocusThreadUp)
		{
		if (iFocusSem.CreateLocal(0) != KErrNone)
			return;
		_LIT(KFocus, "phecompfocus");
		if (iFocusThread.Create(KFocus, FocusThread, 0x2000, 0x1000, 0x40000, this) != KErrNone)
			{
			iFocusSem.Close();
			return;
			}
		iFocusThread.Resume();
		iFocusThreadUp = ETrue;
		}
	iFocusRequest = aGroupNode->WindowGroup()->Identifier();
	RDebug::Printf("PH: [phecomp] click-to-focus: group %d", iFocusRequest);
	iFocusSem.Signal();
	}

TInt CPheCompStage::FocusThread(TAny* aSelf)
	{
	CPheCompStage* self = static_cast<CPheCompStage*>(aSelf);
	CTrapCleanup* cleanup = CTrapCleanup::New();
	RWsSession ws;
	const TInt err = ws.Connect();
	RDebug::Printf("PH: [phecomp] focus client: %d", err);
	for (;;)
		{
		self->iFocusSem.Wait();
		if (err == KErrNone)
			{
			const TInt r = ws.SetWindowGroupOrdinalPosition(self->iFocusRequest, 0);
			RDebug::Printf("PH: [phecomp] group %d to the front: %d", self->iFocusRequest, r);
			}
		}
	delete cleanup;	// (never reached)
	return KErrNone;
	}

// back to front: the rest (root window, sprites), then every group with a target where the window server put it --
// except the tiles, when both run: side by side, scaled, aspect kept
void CPheCompStage::Compose(TRequestStatus* aFinished)
	{
	TGroup* tile[KMaxTiles] = {NULL, NULL};
	TInt tiles = 0;
	for (TInt i = 0; i < iCount; ++i)
		{
		const TInt t = TileOf(iGroups[i]);
		if (t >= 0 && iGroups[i].iTarget && !tile[t])
			{
			tile[t] = &iGroups[i];
			++tiles;
			}
		}
	const TBool tiling = (tiles == KMaxTiles);
	const MWsWindowTreeNode* focus = NULL;		// the front tile has the focus
	for (TInt o = 0; o < iOrderCount && !focus; ++o)
		if (TGroup* g = Group(iOrder[o]))
			if (TileOf(*g) >= 0 && g->iSource)
				focus = g->iNode;
	iTiling = tiling;
	Prune(iDevice->SizeInPixels());
	for (TInt t = 0; t < KMaxTiles; ++t)
		iTileNode[t] = tile[t] ? tile[t]->iNode : NULL;
	iFocusNode = focus;
	const TSize size = iDevice->SizeInPixels();		// the current screen mode's (the UI turns; the targets do not)
	const TRect screen(size);
	if (iScene)
		SceneElements(!tiling, screen);		// before iFull is consumed below
	TRegionFix<1> all(screen);
	// only what changed, unless the layout changed (tiles are scaled: always whole)
	RRegion dirty;
	// a placed (scaled) group's redraws reach iDirty already placed (AddDirty): only what changed is composed, not the whole
	// screen for every change (PHECOMPDBG 32: the old whole-screen frames, for comparison)
	if (iFull || tiling || iDirty.CheckError() || size != iLastSize || (iDbg & 32) || TInt(User::NTickCount() - iFullTick) < 500)
		dirty.Copy(all);
	else
		{
		dirty.Copy(iDirty);
		dirty.ClipRect(screen);
		dirty.Tidy();
		}
	iDirty.Clear();
	if (iFull)
		iFullTick = User::NTickCount();
	iFull = EFalse;
	iLastSize = size;
	if (dirty.IsEmpty() || dirty.CheckError())
		{
		const TBool err = dirty.CheckError();
		dirty.Close();
		if (!err)
			{
			// nothing to show: the frame is done
			TRegionFix<1> none;
			Next()->Begin(&none);
			Next()->End(aFinished);
			return;
			}
		dirty.Copy(all);
		}
	Next()->Begin(&dirty);
	// the next stage's context is shared: the window server's text cursor (MWsTextCursor, resolved from the next stage) draws in window
	// coordinates and leaves the window's origin set -- a group composed with that origin lands that far down (the editors' 42 px)
	iNextGc->SetOrigin(TPoint(0, 0));
	iNextGc->SetBrushOrigin(TPoint(0, 0));
	iNextGc->SetClippingRegion(dirty);
	iNextGc->SetDrawMode(MWsGraphicsContext::EDrawModeWriteAlpha);
	iNextGc->SetBrushStyle(MWsGraphicsContext::ESolidBrush);
	iNextGc->SetBrushColor((iDbg & 2) ? TRgb(255, 0, 0, 255) : TRgb(0, 0, 0, 255));
	iNextGc->Clear();
	iNextGc->SetDrawMode(MWsGraphicsContext::EDrawModePEN);
	if (!(iDbg & 1))
		iSources->DrawResource(iRestSource, screen, screen);
	// a group placed smaller than the screen (R2): the rest of the screen is black, not the root window's white
	if (!tiling)
		for (TInt o = 0; o < iOrderCount; ++o)
			if (TGroup* g = Group(iOrder[o]))
				if (g->Scaled() && g->iSource && g->iAppSize.iWidth && !g->iCovered)
					{
					RRegion band;
					band.Copy(dirty);
					band.SubRect(g->Placed(TRect(g->iAppSize)));
					if (!band.IsEmpty() && !band.CheckError())
						{
						iNextGc->SetClippingRegion(band);
						iNextGc->SetDrawMode(MWsGraphicsContext::EDrawModeWriteAlpha);
						iNextGc->SetBrushStyle(MWsGraphicsContext::ESolidBrush);
						iNextGc->SetBrushColor(TRgb(0, 0, 0, 255));
						iNextGc->Clear();
						iNextGc->SetDrawMode(MWsGraphicsContext::EDrawModePEN);
						iNextGc->SetClippingRegion(dirty);
						}
					band.Close();
					break;						// the front placed group decides
					}
	// tiling: three passes, back to front -- the groups behind the front tile where the window server put them, the tiles,
	// then the groups in front of the front tile (overlays: the task switcher, notes, menus) above the tiles
	TInt frontTile = iOrderCount;
	for (TInt o = 0; o < iOrderCount && frontTile == iOrderCount; ++o)
		if (TGroup* g = Group(iOrder[o]))
			if (TileOf(*g) >= 0 && g->iSource)
				frontTile = o;
	const TBool scene = iScene && !tiling;
	for (TInt pass = 0; pass < (tiling ? 3 : 1) && !scene; ++pass)
	for (TInt o = iOrderCount - 1; o >= 0; --o)
		{
		TGroup* g = Group(iOrder[o]);
		if (!g || !g->iSource)
			continue;
		const TInt t = TileOf(*g);
		if (tiling && (pass == 1 ? t < 0 : (t >= 0 || (pass == 0) != (o > frontTile))))
			continue;
		if (tiling && t >= 0)
			{
			const TRect r = TileRect(t, size);
			iNextGc->SetDrawMode(MWsGraphicsContext::EDrawModeWriteAlpha);
			iNextGc->SetBrushStyle(MWsGraphicsContext::ENullBrush);
			iNextGc->SetPenStyle(MWsGraphicsContext::ESolidPen);
			iNextGc->SetPenSize(TSize(2, 2));
			iNextGc->SetPenColor(g->iNode == focus ? TRgb(0x40, 0xc0, 0xff) : TRgb(0x60, 0x60, 0x60));	// the front one has the focus
			TRect frame(r);
			frame.Grow(4, 4);
			iNextGc->DrawRect(frame);
			frame.Grow(4, 4);					// the outer band is the drag handle
			iNextGc->SetPenColor(TRgb(0x30, 0x30, 0x30));
			iNextGc->DrawRect(frame);
			iSources->DrawResource(g->iSource, r, screen);
			iNextGc->SetDrawMode(MWsGraphicsContext::EDrawModePEN);
			}
		else
			{
			// what an app group in front shows hides this group there, as the window server's visible regions do (its
			// target keeps old pixels where its windows are hidden: a stale title showed through the home screen's)
			RRegion shown;
			shown.Copy(dirty);
			if (!tiling)
				for (TInt f = 0; f < o; ++f)
					if (TGroup* fg = Group(iOrder[f]))
						if (fg->iUid && fg->iSource && !fg->iCovered)
							for (TInt t2 = 0; t2 < fg->iTops; ++t2)
								if (fg->iTop[t2].iShown && !fg->iTop[t2].iAlpha)
									shown.SubRect(fg->Placed(fg->iTop[t2].iRect));
			if (!shown.IsEmpty() && !shown.CheckError())
				{
				if (iSurfaceNodes && !tiling)
					OpenSurfaces(*g, shown);
				iNextGc->SetClippingRegion(shown);
				if (g->Scaled() && g->iAppSize.iWidth)
					iSources->DrawResource(g->iSource, g->Placed(TRect(g->iAppSize)), TRect(g->iAppSize));
				else
					iSources->DrawResource(g->iSource, screen, screen);
				iNextGc->SetClippingRegion(dirty);
				}
			shown.Close();
			}
		}
	iNextGc->ResetClippingRegion();
	dirty.Close();
	if (!(iComposed++ & 0x3f))
		RDebug::Printf("PH: [phecomp] composed #%u: %d groups, tiling %d", iComposed, iOrderCount, tiling);
	Next()->End(aFinished);
	}

void CPheCompStage::End(TRequestStatus* aFinished)
	{
	if (iCompose)
		{
		iProxy.iTarget = iRest->Gc();
		const TUint32 t0 = User::FastCounter();
		Compose(aFinished);
		const TUint32 d = User::FastCounter() - t0;
		if (iFrameLog)
			{
			TInt freq = 0;
			HAL::Get(HAL::EFastCounterFrequency, freq);
			RDebug::Printf("PH: [phecomp] frame %u composed in %u us", iFrames, d / (freq >= 1000000 ? TUint32(freq / 1000000) : 1));
			}
		iComposeTicks += d;
		if (d > iComposeMax)
			iComposeMax = d;
		++iComposes;
		}
	else
		Next()->End(aFinished);
	++iFrames;
	const TUint32 now = User::NTickCount();
	if (now - iLastSummary >= 1000)
		Summary();
	}

// once a second while something draws: frames and the redraws of each group since the last one
void CPheCompStage::Summary()
	{
	iLastSummary = User::NTickCount();
	TInt total = 0;
	for (TInt i = 0; i < iCount; ++i)
		total += iGroups[i].iRedraws;
	if (!total && iFrames == iFramesLogged)
		return;
	TBuf8<200> line;
	for (TInt i = 0; i < iCount && line.Length() < 150; ++i)
		if (iGroups[i].iRedraws)
			{
			line.AppendFormat(_L8(" %d:%d"), iGroups[i].iId, iGroups[i].iRedraws);
			iGroups[i].iRedraws = 0;
			}
	TInt freq = 0;
	HAL::Get(HAL::EFastCounterFrequency, freq);
	const TUint32 perUs = freq >= 1000000 ? TUint32(freq / 1000000) : 1;
	RDebug::Printf("PH: [phecomp] %u frames, compose avg %u us max %u us, redraws per group (id:n)%S", iFrames - iFramesLogged,
				   iComposes ? iComposeTicks / iComposes / perUs : 0, iComposeMax / perUs, &line);
	iComposeTicks = iComposeMax = iComposes = 0;
	iFramesLogged = iFrames;
	}

const MWsWindowTreeNode* CPheCompStage::GroupOf(const MWsWindowTreeNode& aNode)
	{
	const MWsWindowTreeNode* n = &aNode;
	while (n && n->NodeType() != MWsWindowTreeNode::EWinTreeNodeGroup)
		n = n->ParentNode();
	return n;
	}

TGroup* CPheCompStage::Group(const MWsWindowTreeNode* aNode)
	{
	if (!aNode)
		return NULL;
	for (TInt i = 0; i < iCount; ++i)
		if (iGroups[i].iNode == aNode)
			return &iGroups[i];
	return NULL;
	}

static void NameOf(const MWsWindowTreeNode& aNode, TDes8& aName)
	{
	aName.Zero();
	const MWsWindowGroup* g = aNode.WindowGroup();
	if (!g)
		return;
	const TPtrC n = g->Name();
	for (TInt i = 0; i < n.Length() && aName.Length() < aName.MaxLength(); ++i)
		aName.Append(n[i] >= 32 && n[i] < 127 ? (TUint8)n[i] : '.');
	}

void CPheCompStage::NodeCreated(const MWsWindowTreeNode& aNode, const MWsWindowTreeNode* aParent)
	{
	if (aNode.NodeType() == MWsWindowTreeNode::EWinTreeNodeGroup)
		{
		if (iCount == KMaxGroups)
			{
			RDebug::Printf("PH: [phecomp] more than %d window groups: not tracked", KMaxGroups);
			return;
			}
		TGroup& g = iGroups[iCount++];
		g.iNode = &aNode;
		g.iId = aNode.WindowGroup() ? aNode.WindowGroup()->Identifier() : 0;
		NameOf(aNode, g.iName);
		g.iRedraws = 0;
		g.iBounds = TRect();
		g.iTarget = NULL;
		g.iSource = NULL;
		g.iTop = NULL;
		g.iTops = g.iTopRoom = 0;
		g.iAppSize = TSize(0, 0);
		g.iScale = 1;
		g.iOrigin = TPoint(0, 0);
		g.iDropped = EFalse;
		g.iCovered = EFalse;
		SetUid(g);
		if (iOrderCount < KMaxGroups)
			iOrder[iOrderCount++] = &aNode;
		RDebug::Printf("PH: [phecomp] group +%d '%S' (%d groups)", g.iId, &g.iName, iCount);
		}
	else if (aNode.NodeType() == MWsWindowTreeNode::EWinTreeNodeClient && aParent
			 && aParent->NodeType() == MWsWindowTreeNode::EWinTreeNodeGroup)
		{
		TGroup* g = Group(aParent);
		const MWsWindow* w = aNode.Window();
		if (g && w && !g->AddTop(aNode, w->AbsRect()))
			RDebug::Printf("PH: [phecomp] group %d: no memory for top window %d, not tracked", g->iId, g->iTops + 1);
#ifdef PH_DRAW_TRACE
		if (g && w)
			{
			const TRect r = w->AbsRect();
			RDebug::Printf("PH: [phecomp] group %d: top window %08x (%d,%d %dx%d)", g->iId, w->Handle(), r.iTl.iX, r.iTl.iY,
						   r.Width(), r.Height());
			}
#endif
		}
	}

void CPheCompStage::NodeReleased(const MWsWindowTreeNode& aNode)
	{
	iFull = ETrue;
	for (TInt s = iSurfaceNodes - 1; s >= 0; --s)
		if (iSurfaceNode[s] == &aNode)
			iSurfaceNode[s] = iSurfaceNode[--iSurfaceNodes];
	if (iDrawing == &aNode)
		iDrawing = NULL;
	TInt top;
	if (TGroup* g = GroupOfTop(aNode, top))
		{
		const TRect gone = g->iTop[top].iShown ? g->iTop[top].iRect : TRect();
		g->iTop[top] = g->iTop[--g->iTops];
		TopGone(*g, gone, NULL);
		UpdateTarget(*g);
		return;
		}
	if (aNode.NodeType() != MWsWindowTreeNode::EWinTreeNodeGroup)
		return;
	for (TInt i = 0; i < iCount; ++i)
		if (iGroups[i].iNode == &aNode)
			{
			RDebug::Printf("PH: [phecomp] group -%d '%S'", iGroups[i].iId, &iGroups[i].iName);
			if (iGroups[i].iTarget)
				--iTargets;
			DropTarget(iGroups[i].iTarget, iGroups[i].iSource);
			User::Free(iGroups[i].iTop);
			for (TInt o = 0; o < iOrderCount; ++o)
				if (iOrder[o] == &aNode)
					{
					Mem::Move(&iOrder[o], &iOrder[o + 1], (iOrderCount - o - 1) * sizeof(iOrder[0]));
					--iOrderCount;
					break;
					}
			iGroups[i] = iGroups[--iCount];
			return;
			}
	}

void CPheCompStage::NodeActivated(const MWsWindowTreeNode& aNode)
	{
	if (aNode.NodeType() != MWsWindowTreeNode::EWinTreeNodeClient)
		return;
	TInt top;
	if (TGroup* g = GroupOfTop(aNode, top))
		{
		g->iTop[top].iActive = ETrue;
		if (!g->iTop[top].iHidden && !g->iTop[top].iShown)
			{
			g->iTop[top].iShown = ETrue;
			iFull = ETrue;
			UpdateTarget(*g);
			}
		}
	const MWsWindowTreeNode* p = aNode.ParentNode();
	if (p && p->NodeType() == MWsWindowTreeNode::EWinTreeNodeGroup)
		if (TGroup* g = Group(p))
			{
			// the group's name is often set after it was created (CEikonEnv: the app's UID + caption)
			// log on a name change only: every top-level window of an app (CBA, status pane, dialogs) activates
			TBuf8<40> name;
			NameOf(*p, name);
			if (name != g->iName)
				{
				g->iName = name;
				SetUid(*g);
				RDebug::Printf("PH: [phecomp] group %d named '%S'", g->iId, &g->iName);
				}
			}
	}

void CPheCompStage::NodeExtentChanged(const MWsWindowTreeNode& aNode, const TRect& aRect)
	{
	iFull = ETrue;
	TInt top;
	if (TGroup* g = GroupOfTop(aNode, top))
		{
		const TRect old = g->iTop[top].iRect;
		g->iTop[top].iRect = aRect;
		if (g->iTop[top].iShown && old != aRect)
			TopGone(*g, old, NULL);		// the old place: cleared, the others repaint it; the window draws its new one
		}
	const MWsWindowTreeNode* p = aNode.ParentNode();
	if (aNode.NodeType() != MWsWindowTreeNode::EWinTreeNodeClient || !p || p->NodeType() != MWsWindowTreeNode::EWinTreeNodeGroup)
		return;
	if (TGroup* g = Group(p))
		{
		if (g->iBounds.IsEmpty())
			g->iBounds = aRect;
		else
			g->iBounds.BoundingRect(aRect);
#ifdef PH_DRAW_TRACE
		RDebug::Printf("PH: [phecomp] group %d: top window at (%d,%d %dx%d)", g->iId, aRect.iTl.iX, aRect.iTl.iY, aRect.Width(),
					   aRect.Height());
#endif
		}
	}

void CPheCompStage::SiblingOrderChanged(const MWsWindowTreeNode& aNode, TInt aNewPos)
	{
	iFull = ETrue;
	if (aNode.NodeType() != MWsWindowTreeNode::EWinTreeNodeGroup)
		return;
	TGroup* g = Group(&aNode);
	if (!g)
		return;
	RDebug::Printf("PH: [phecomp] group %d '%S' -> position %d", g->iId, &g->iName, aNewPos);
	// keep iOrder front to back: take the group out, put it back at its new position
	TInt o = 0;
	while (o < iOrderCount && iOrder[o] != &aNode)
		++o;
	if (o == iOrderCount)
		return;
	Mem::Move(&iOrder[o], &iOrder[o + 1], (iOrderCount - o - 1) * sizeof(iOrder[0]));
	const TInt n = Min(Max(aNewPos, 0), iOrderCount - 1);
	Mem::Move(&iOrder[n + 1], &iOrder[n], (iOrderCount - 1 - n) * sizeof(iOrder[0]));
	iOrder[n] = &aNode;
	}

void CPheCompStage::FlagChanged(const MWsWindowTreeNode& aNode, TFlags aFlag, TBool aNewValue)
	{
	iFull = ETrue;
	if (aFlag == EAlphaChannelTransparencyEnabled && aNode.NodeType() == MWsWindowTreeNode::EWinTreeNodeClient)
		{
		TInt at;
		if (TGroup* ag = GroupOfTop(aNode, at))
			{
			ag->iTop[at].iAlpha = aNewValue;
#ifdef PH_DRAW_TRACE
			RDebug::Printf("PH: [phecomp] group %d: top window alpha %d", ag->iId, aNewValue);
#endif
			}
		return;
		}
	if (aFlag != EVisible || aNode.NodeType() != MWsWindowTreeNode::EWinTreeNodeClient)
		return;
	TInt top;
	if (TGroup* g = GroupOfTop(aNode, top))
		{
		// a window is visible by default: the server reports EVisible only when SetVisible changes it, so a top-level
		// window shows once it is activated, unless made invisible
		g->iTop[top].iHidden = !aNewValue;
		g->iTop[top].iShown = g->iTop[top].iActive && aNewValue;
		if (!aNewValue)
			TopGone(*g, g->iTop[top].iRect, &aNode);
		UpdateTarget(*g);
		}
	else if (!aNewValue && iCompose && aNode.ParentNode() && aNode.ParentNode()->Window() && aNode.Window())
		{
		// a nested window hides: its parent repaints the place
		const MWsWindow* parent = aNode.ParentNode()->Window();
		TRect r = aNode.Window()->AbsRect();
		r.Move(-parent->AbsRect().iTl);
		const_cast<MWsWindow*>(parent)->Invalidate(&r);
		}
#ifdef PH_DRAW_TRACE
	const MWsWindowTreeNode* p = aNode.ParentNode();
	if (p && p->NodeType() == MWsWindowTreeNode::EWinTreeNodeGroup)
		if (TGroup* g = Group(p))
			RDebug::Printf("PH: [phecomp] group %d: top window %s", g->iId, aNewValue ? "shown" : "hidden");
#endif
	}

void CPheCompStage::ElementAdded(const MWsWindowTreeNode& aNode, const MWsElement&)
	{
	if (TGroup* g = Group(GroupOf(aNode)))
		RDebug::Printf("PH: [phecomp] group %d: a surface element (background surface)", g->iId);
	iFull = ETrue;
	for (TInt s = 0; s < iSurfaceNodes; ++s)
		if (iSurfaceNode[s] == &aNode)
			return;
	if (iSurfaceNodes < KMaxSurfaceWindows)
		iSurfaceNode[iSurfaceNodes++] = &aNode;
	else
		RDebug::Printf("PH: [phecomp] more than %d windows with a surface: this one is not shown", KMaxSurfaceWindows);
	}

// A surface lies below the picture this stage makes and shows where that picture is transparent. The window server leaves a hole in
// the group's image there, but the image is drawn over an opaque black base and the groups behind: before a group is drawn the
// place of its surface windows is made transparent. (A window whose surface was taken away again paints itself, which fills it.)
void CPheCompStage::OpenSurfaces(const TGroup& aGroup, const TRegion& aShown)
	{
	for (TInt s = 0; s < iSurfaceNodes; ++s)
		{
		const MWsWindowTreeNode* top = iSurfaceNode[s];
		if (GroupOf(*top) != aGroup.iNode || !top->Window())
			continue;
		const TRect rect = top->Window()->AbsRect();
		while (top->ParentNode() && top->ParentNode() != aGroup.iNode)
			top = top->ParentNode();
		TBool visible = EFalse;
		for (TInt t = 0; t < aGroup.iTops && !visible; ++t)
			visible = aGroup.iTop[t].iNode == top && aGroup.iTop[t].iShown;
		if (!visible)
			continue;
		RRegion hole;
		hole.Copy(aShown);
		hole.ClipRect(aGroup.Placed(rect));
		if (!hole.IsEmpty() && !hole.CheckError())
			{
			iNextGc->SetClippingRegion(hole);
			iNextGc->SetDrawMode(MWsGraphicsContext::EDrawModeWriteAlpha);
			iNextGc->SetBrushStyle(MWsGraphicsContext::ESolidBrush);
			iNextGc->SetBrushColor(TRgb(0, 0, 0, 0));
			iNextGc->Clear();
			iNextGc->SetDrawMode(MWsGraphicsContext::EDrawModePEN);
			}
		hole.Close();
		}
	}

void CPheCompStage::WindowGroupChained(const MWsWindowTreeNode& aParent, const MWsWindowTreeNode& aChild)
	{
	TGroup* p = Group(&aParent);
	TGroup* c = Group(&aChild);
	if (p && c)
		RDebug::Printf("PH: [phecomp] group %d chained under %d", c->iId, p->iId);
	}

void CPheCompStage::WindowRedrawStart(const MWsWindowTreeNode& aNode, const TRegion& aRegion)
	{
	iDrawing = &aNode;
	if (iCompose)
		AddDirty(Group(GroupOf(aNode)), aRegion);
	if (iFrameLog)
		iProxy.iOriginLog = (Group(GroupOf(aNode)) && (Group(GroupOf(aNode))->iName.Find(_L8("otepad")) >= 0 || Group(GroupOf(aNode))->iName.Find(_L8("alc")) >= 0)) ? 40 : 0;
	if (iFrameLog && iProxy.iOriginLog > 0 && aNode.Window())
		{
		const TRect r = aNode.Window()->AbsRect();
		const TRect rb = aRegion.BoundingRect();
		RDebug::Printf("PH: [phecomp] redraw start: group %d node %d window %d,%d %dx%d region %d rects bounds %d,%d %dx%d", GroupOf(aNode) ? Group(GroupOf(aNode)) ? Group(GroupOf(aNode))->iId : -1 : -1,
					   (TInt)aNode.NodeType(), r.iTl.iX, r.iTl.iY, r.Width(), r.Height(), aRegion.Count(), rb.iTl.iX, rb.iTl.iY, rb.Width(), rb.Height());
		}
	TGroup* g = Group(GroupOf(aNode));
	if (g)
		++g->iRedraws;
	if (!iCompose)
		return;
	// the root window's drawing (its colour, white by default) is not shown: what no group draws is black, as the screen is cleared
	if (aNode.NodeType() == MWsWindowTreeNode::EWinTreeNodeRoot)
		{
		iProxy.iTarget = iSink->Gc();
		return;
		}
	// the window server's drawing of this window goes to its group's target (made at the first redraw)
	if (g && g->iCovered)
		{
		// covered: its drawing is not shown -- a 1x1 sink; it repaints when it is in front again
		g->iDropped = ETrue;
		iProxy.iTarget = iSink->Gc();
		return;
		}
	if (g && !g->iTarget && MakeTarget(g->iTarget, g->iSource, ETrue) == KErrNone && (iFull = ETrue) != EFalse)
		RDebug::Printf("PH: [phecomp] group %d '%S': own target (%d targets)", g->iId, &g->iName, ++iTargets);
	iProxy.iTarget = (g && g->iTarget) ? g->iTarget->Gc() : iRest->Gc();
	// a shaped window (RWindowBase::SetShape: its window area is not its rectangle) draws only inside the shape
	const MWsWindow* w = aNode.Window();
	iProxy.iShape = NULL;
	if (w)
		{
		const TRegion& area = w->WindowArea();
		if (area.Count() != 1 || area.BoundingRect() != w->AbsRect())
			iProxy.iShape = &area;
		}
	}

// R4f: a window's animations (the bitmap animation of a note, anim DLLs) are drawn by the window server AFTER the window's redraw bracket;
// they belong to the window's group: into its target, as the window itself (not into the rest target, which is composed below every group)
void CPheCompStage::WindowAnimRedrawStart(const MWsWindowTreeNode& aNode, const TRegion& aRegion)
	{
	if (!iCompose)
		return;
	TGroup* g = Group(GroupOf(aNode));
	AddDirty(g, aRegion);
	if (iFrameLog && g && (g->iName.Find(_L8("alc")) >= 0 || g->iName.Find(_L8("otepad")) >= 0))
		{
		const TRect rb = aRegion.BoundingRect();
		RDebug::Printf("PH: [phecomp] anim redraw start: group %d bounds %d,%d %dx%d", g->iId, rb.iTl.iX, rb.iTl.iY, rb.Width(), rb.Height());
		}
	if (g && g->iTarget && !g->iCovered && !(iDbg & 16))		// (PHECOMPDBG 16: the old behaviour, for comparison)
		iProxy.iTarget = g->iTarget->Gc();
	}

// what the window server drew, in screen coordinates: a placed group (R2: an S60 app drawn doubled at an origin) draws in its
// app's coordinates, so its rectangles are placed first
void CPheCompStage::AddDirty(const TGroup* aGroup, const TRegion& aRegion)
	{
	if (!aGroup || !aGroup->Scaled())
		{
		iDirty.Union(aRegion);
		return;
		}
	for (TInt i = 0; i < aRegion.Count(); ++i)
		iDirty.AddRect(aGroup->Placed(aRegion[i]));
	}

void CPheCompStage::WindowAnimRedrawEnd(const MWsWindowTreeNode&)
	{
	if (iCompose)
		iProxy.iTarget = iRest->Gc();
	}

void CPheCompStage::WindowRedrawEnd(const MWsWindowTreeNode&)
	{
	iDrawing = NULL;
	iProxy.iShape = NULL;
	if (iCompose)
		iProxy.iTarget = iRest->Gc();
	}

// "<nn>.<uid hex>.<caption>" (CEikonEnv's window group name) -> the uid
void CPheCompStage::SetUid(TGroup& aGroup)
	{
	aGroup.iUid = 0;
	const TInt dot = aGroup.iName.Locate('.');
	if (dot < 0)
		return;
	TLex8 lex(aGroup.iName.Mid(dot + 1));
	TUint32 uid;
	if (lex.Val(uid, EHex) == KErrNone && lex.Peek() == '.')
		aGroup.iUid = uid;
	}

// ---- the plug-in: the factory the window server finds by the wsini name "phecomp" ----

_LIT(KPheCompName, "phecomp");

NONSHARABLE_CLASS(CPheCompFactory) : public CWsPlugin, public MWsRenderStageFactory
	{
public:
	enum { EImplUid = 0xE7017C01 };
	static CPheCompFactory* CreateL() { return new(ELeave) CPheCompFactory; }
	void ConstructL(MWsGraphicDrawerEnvironment& aEnv, const TDesC8&) { BaseConstructL(aEnv); }
	const TDesC& PluginName() const { return KPheCompName; }
	TAny* ResolveObjectInterface(TUint aTypeId)
		{ return aTypeId == KMWsRenderStageFactory ? static_cast<MWsRenderStageFactory*>(this) : NULL; }
	CWsRenderStage* CreateFinalRenderStageL(MWsScreen*, MWsScreenRedraw*, TInt)
		{
		RDebug::Printf("PH: [phecomp] cannot be the last render stage (it passes everything on)");
		User::Leave(KErrNotSupported);
		return NULL;
		}
	CWsRenderStage* CreateRenderStageL(MWsScreen*, MWsScreenRedraw* aRedraw, CWsRenderStage* aNext)
		{ return CPheCompStage::NewL(aNext, Env().ObjectInterface<MWsIniFile>(), aRedraw); }
	};

} // namespace

const TImplementationProxy KImplementationTable[] =
	{
	IMPLEMENTATION_PROXY_ENTRY(CPheCompFactory::EImplUid, CPheCompFactory::CreateL),
	};

EXPORT_C const TImplementationProxy* ImplementationGroupProxy(TInt& aTableCount)
	{
	aTableCount = sizeof(KImplementationTable) / sizeof(TImplementationProxy);
	return KImplementationTable;
	}
