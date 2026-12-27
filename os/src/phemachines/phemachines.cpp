// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// phemachines.cpp -- OURS: the virtual machines of this device: a list with their state; start, console, switch off, memory and
// processors, delete. A machine is a folder \Machines\<name> on E: or C: with a machine.cfg (os/src/phevmm, the monitor program that
// runs it; phevmstate.h). Its console is a tab of the Terminal. A machine goes on when this program is closed.
#include <e32debug.h>
#include <eikstart.h>
#include <aknapp.h>
#include <akndoc.h>
#include <aknappui.h>
#include <aknlists.h>
#include <aknquerydialog.h>
#include <aknnotewrappers.h>
#include <avkon.hrh>
#include <coecntrl.h>
#include <eikenv.h>
#include <eiklbx.h>
#include <eikmenup.h>
#include <apgtask.h>
#include <apgcli.h>
#include <apacmdln.h>
#include <f32file.h>
#include <aknsutils.h>
#include <aknsconstants.h>
#include <aknsdrawutils.h>
#include <aknsbasicbackgroundcontrolcontext.h>
#include <phemachines.rsg>
#include "phemachines.hrh"
#include "../phevmm/phevmstate.h"

const TUid KUidPheMachines = { 0xE7017210 };
const TUid KUidPheTerm = { 0xE7015900 };			// the Terminal; "tty<n>" as its document or as a message shows that tab
const TInt KTick = 1000000, KQuickTick = 250000;	// while the list is in view; while a machine starts

struct TMachine
	{
	TBuf<KPheVmNameMax> iName;
	TText iDrive;
	TInt iMem, iCpus;
	TInt iState;									// as phevmstate.h has it, with the terminal
	};

class CMachineList : public CCoeControl
	{
public:
	void ConstructL(const TRect& aRect, MEikListBoxObserver* aObserver)
		{
		CreateWindowL();
		iBg = CAknsBasicBackgroundControlContext::NewL(KAknsIIDQsnBgAreaMain, aRect, EFalse);
		iItems = new (ELeave) CDesCArrayFlat(8);
		iList = new (ELeave) CAknDoubleStyleListBox;
		iList->SetContainerWindowL(*this);
		iList->ConstructL(this, EAknListBoxSelectionList);
		iList->CreateScrollBarFrameL(ETrue);
		iList->ScrollBarFrame()->SetScrollBarVisibilityL(CEikScrollBarFrame::EOff, CEikScrollBarFrame::EAuto);
		iList->Model()->SetItemTextArray(iItems);
		iList->Model()->SetOwnershipType(ELbmDoesNotOwnItemArray);
		HBufC* empty = iEikonEnv->AllocReadResourceLC(R_PHEMACHINES_EMPTY);
		iList->View()->SetListEmptyTextL(*empty);
		CleanupStack::PopAndDestroy(empty);
		iList->SetListBoxObserver(aObserver);
		SetRect(aRect);
		ActivateL();
		}
	~CMachineList() { delete iList; delete iItems; delete iBg; }
	TInt Current() const { return iItems->Count() ? iList->CurrentItemIndex() : -1; }
	void SetL(const RArray<TMachine>& aAll, TBool aSameMachines)
		{
		iItems->Reset();
		for (TInt i = 0; i < aAll.Count(); ++i)
			{
			const TMachine& m = aAll[i];
			TBuf<160> t, second;
			HBufC* f = iEikonEnv->AllocReadResourceLC(R_PHEMACHINES_LINE);
			HBufC* s = iEikonEnv->AllocReadResourceLC((m.iState & 0xFF) == EPheVmNone ? R_PHEMACHINES_OFF : (m.iState & 0xFF) == EPheVmStarting
				? R_PHEMACHINES_STARTING : (m.iState & 0xFF) == EPheVmStopping ? R_PHEMACHINES_STOPPING : R_PHEMACHINES_RUNNING);
			TPtrC state(*s);
			second.Format(*f, &state, m.iMem, m.iCpus);
			CleanupStack::PopAndDestroy(2, f);
			t.Append('\t');
			t.Append(m.iName);
			t.Append('\t');
			t.Append(second);
			iItems->AppendL(t);
			}
		if (aSameMachines) { iList->DrawDeferred(); return; }
		iList->HandleItemAdditionL();
		if (iItems->Count() && iList->CurrentItemIndex() < 0) iList->SetCurrentItemIndex(0);
		iList->DrawDeferred();
		}
	TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType) { return iList->OfferKeyEventL(aKey, aType); }
	TInt CountComponentControls() const { return iList ? 1 : 0; }
	CCoeControl* ComponentControl(TInt) const { return iList; }
	void FocusChanged(TDrawNow aNow) { if (iList) iList->SetFocus(IsFocused(), aNow); }
	void SizeChanged()
		{
		if (iBg) iBg->SetRect(Rect());
		if (iList) iList->SetRect(Rect());
		}
	void Draw(const TRect& aRect) const
		{
		CWindowGc& gc = SystemGc();
		if (!AknsDrawUtils::Background(AknsUtils::SkinInstance(), iBg, this, gc, aRect)) gc.Clear(aRect);
		}
private:
	TTypeUid::Ptr MopSupplyObject(TTypeUid aId)
		{
		if (aId.iUid == MAknsControlContext::ETypeId && iBg) return MAknsControlContext::SupplyMopObject(aId, iBg);
		return CCoeControl::MopSupplyObject(aId);
		}
	CAknDoubleStyleListBox* iList;
	CDesCArrayFlat* iItems;
	CAknsBasicBackgroundControlContext* iBg;
	};

class CPheMachinesAppUi : public CAknAppUi, public MEikListBoxObserver
	{
public:
	void ConstructL()
		{
		BaseConstructL(EAknEnableSkin);
		iView = new (ELeave) CMachineList;
		iView->SetMopParent(this);
		iView->ConstructL(ClientRect(), this);
		AddToStackL(iView);
		ScanL();
		iTimer = CPeriodic::NewL(CActive::EPriorityStandard);
		iFront = ETrue;
		Tick(KTick);
		}
	~CPheMachinesAppUi()
		{
		delete iTimer;
		if (iView) RemoveFromStack(iView);
		delete iView;
		iAll.Close();
		iStart.Close();
		}
	void HandleListBoxEventL(CEikListBox*, TListBoxEvent aEvent)
		{
		if (aEvent == EEventEnterKeyPressed || aEvent == EEventItemDoubleClicked || aEvent == EEventItemSingleClicked) HandleCommandL(EPheVmOpen);
		}
	void HandleForegroundEventL(TBool aFront)
		{
		CAknAppUi::HandleForegroundEventL(aFront);
		iFront = aFront;
		if (!iTimer) return;
		if (aFront) { ScanL(); Tick(KTick); }
		else if (!iWaiting.Length()) iTimer->Cancel();		// (nothing runs here while nobody looks)
		}
	void HandleResourceChangeL(TInt aType)
		{
		CAknAppUi::HandleResourceChangeL(aType);
		if (iView) { iView->HandleResourceChange(aType); if (aType == KEikDynamicLayoutVariantSwitch) iView->SetRect(ClientRect()); }
		}
	void DynInitMenuPaneL(TInt aResource, CEikMenuPane* aPane)
		{
		if (aResource != R_PHEMACHINES_MENU) return;
		const TInt i = iView->Current();
		const TBool any = i >= 0 && i < iAll.Count();
		const TInt state = any ? iAll[i].iState & 0xFF : 0;
		aPane->SetItemDimmed(EPheVmStart, !any || state != EPheVmNone);
		aPane->SetItemDimmed(EPheVmConsoleTab, !any || state == EPheVmNone);
		aPane->SetItemDimmed(EPheVmOff, !any || state != EPheVmRunning);
		aPane->SetItemDimmed(EPheVmEnd, !any || state == EPheVmNone);
		aPane->SetItemDimmed(EPheVmMemory, !any || state != EPheVmNone);
		aPane->SetItemDimmed(EPheVmProcessors, !any || state != EPheVmNone);
		aPane->SetItemDimmed(EPheVmDelete, !any || state != EPheVmNone);
		}
	void HandleCommandL(TInt aCommand)
		{
		if (aCommand == EAknSoftkeyExit || aCommand == EEikCmdExit) { Exit(); return; }
		const TInt i = iView->Current();
		if (i < 0 || i >= iAll.Count()) return;
		const TMachine m = iAll[i];
		switch (aCommand)
			{
			case EPheVmOpen: if (m.iState & 0xFF) ConsoleL(m); else StartL(m); break;
			case EPheVmStart: StartL(m); break;
			case EPheVmConsoleTab: ConsoleL(m); break;
			case EPheVmOff: CommandL(m, EPheVmPower); break;
			case EPheVmEnd: if (AskL(R_PHEMACHINES_ASK_END, m)) CommandL(m, EPheVmCut); break;
			case EPheVmMemory: NumberL(m, _L8("mem"), m.iMem, R_PHEMACHINES_MEMORY); break;
			case EPheVmProcessors: NumberL(m, _L8("cpus"), m.iCpus, R_PHEMACHINES_PROCESSORS); break;
			case EPheVmDelete: if (AskL(R_PHEMACHINES_ASK_DELETE, m)) DeleteL(m); break;
			default: break;
			}
		}
private:
	void Tick(TInt aEvery) { iTimer->Cancel(); iTimer->Start(aEvery, aEvery, TCallBack(&Tock, this)); }
	static TInt Tock(TAny* aThis) { TRAPD(r, static_cast<CPheMachinesAppUi*>(aThis)->TockL()); (void)r; return 1; }
	void TockL()
		{
		StatesL(EFalse);
		if (!iWaiting.Length()) return;
		TInt state = 0;
		for (TInt i = 0; i < iAll.Count(); ++i) if (iAll[i].iName == iWaiting) state = iAll[i].iState;
		if (state >> 8) { iWaiting.Zero(); Quiet(); TerminalL(state >> 8); return; }
		if (iStart.Handle() && iStart.ExitType() != EExitPending)
			{
			const TInt why = iStart.ExitReason();
			iWaiting.Zero();
			Quiet();
			iStart.Close();
			NoteL(R_PHEMACHINES_FAILED, why);
			}
		}
	void Quiet() { if (iFront) Tick(KTick); else iTimer->Cancel(); }

	// ---- the machines

	void Folder(const TMachine& aM, TDes& aTo) { aTo.Format(KPheVmFolder, (TInt)aM.iDrive); aTo.Append(aM.iName); aTo.Append('\\'); }
	HBufC8* SettingsLC(TText aDrive, const TDesC& aName, TInt& aError)
		{
		TFileName n;
		n.Format(KPheVmConfig, (TInt)aDrive, &aName);
		RFile f;
		aError = f.Open(iCoeEnv->FsSession(), n, EFileRead | EFileShareReadersOnly);
		HBufC8* b = NULL;
		if (aError == KErrNone)
			{
			CleanupClosePushL(f);
			TInt size = 0;
			User::LeaveIfError(f.Size(size));
			b = HBufC8::NewL(Min(size, 0x4000));
			TPtr8 p(b->Des());
			aError = f.Read(p);
			CleanupStack::PopAndDestroy(&f);
			}
		CleanupStack::PushL(b);
		return b;
		}
	// the line "<key>=..." of the settings: where it is, and the number in it
	static TBool Line(const TDesC8& aAll, const TDesC8& aKey, TInt& aAt, TInt& aLength, TInt& aNumber)
		{
		for (aAt = 0; aAt < aAll.Length(); aAt += aLength + 1)
			{
			const TPtrC8 rest(aAll.Mid(aAt));
			const TInt nl = rest.Locate('\n');
			aLength = nl < 0 ? rest.Length() : nl;
			if (aLength <= aKey.Length() || rest.Left(aKey.Length()).CompareF(aKey) != 0 || rest[aKey.Length()] != '=') continue;
			TLex8 lex(rest.Mid(aKey.Length() + 1, aLength - aKey.Length() - 1));
			lex.Val(aNumber);
			return ETrue;
			}
		return EFalse;
		}
	void ScanL()
		{
		RArray<TMachine> found;
		CleanupClosePushL(found);
		const TText drives[] = { 'E', 'C' };
		for (TInt d = 0; d < 2; ++d)
			{
			TFileName path;
			path.Format(KPheVmFolder, (TInt)drives[d]);
			CDir* dir = NULL;
			if (iCoeEnv->FsSession().GetDir(path, KEntryAttDir | KEntryAttMatchExclusive, ESortByName, dir) != KErrNone) continue;
			CleanupStack::PushL(dir);
			for (TInt i = 0; i < dir->Count(); ++i)
				{
				const TPtrC name((*dir)[i].iName);
				TBool twice = name.Length() > KPheVmNameMax;
				for (TInt k = 0; k < found.Count(); ++k) if (!twice && found[k].iName.CompareF(name) == 0) twice = ETrue;
				if (twice) continue;
				TInt r, at, length;
				HBufC8* s = SettingsLC(drives[d], name, r);
				if (r == KErrNone)
					{
					TMachine m;
					m.iName = name; m.iDrive = drives[d]; m.iMem = 128; m.iCpus = 1; m.iState = 0;		// (the monitor's defaults)
					Line(*s, _L8("mem"), at, length, m.iMem);
					Line(*s, _L8("cpus"), at, length, m.iCpus);
					found.AppendL(m);
					}
				CleanupStack::PopAndDestroy(s);
				}
			CleanupStack::PopAndDestroy(dir);
			}
		iAll.Reset();
		for (TInt i = 0; i < found.Count(); ++i) iAll.AppendL(found[i]);
		CleanupStack::PopAndDestroy(&found);
		StatesL(ETrue);
		}
	void StatesL(TBool aAll)
		{
		TBool changed = aAll;
		TFixedArray<TInt, 16> now;
		const TInt n = Min(iAll.Count(), 16);
		for (TInt i = 0; i < n; ++i) now[i] = 0;
		TFindProcess f(KPheVmPattern);
		TBuf<KPheVmNameMax> name, plain;
		TUint id;
		TInt state;
		while (PheVmNext(f, name, id, state) == KErrNone)
			for (TInt i = 0; i < n; ++i)
				{
				plain = iAll[i].iName;
				PheVmPlainName(plain);
				if (plain.CompareF(name) == 0) now[i] = state;
				}
		for (TInt i = 0; i < n; ++i)
			if (iAll[i].iState != now[i]) { iAll[i].iState = now[i]; changed = ETrue; }
		if (changed) iView->SetL(iAll, !aAll);
		}

	// ---- what the menu does

	void StartL(const TMachine& aM)
		{
		TBuf<80> args;
		args.Format(_L("\"%S\" --console=window"), &aM.iName);
		iStart.Close();
		const TInt r = iStart.Create(KPheVmExe, args);
		if (r != KErrNone) { NoteL(R_PHEMACHINES_FAILED, r); return; }
		iStart.Resume();
		iWaiting = aM.iName;
		Tick(KQuickTick);
		}
	void ConsoleL(const TMachine& aM)
		{
		if (aM.iState >> 8) { TerminalL(aM.iState >> 8); return; }
		CommandL(aM, EPheVmConsole);
		iStart.Close();
		iWaiting = aM.iName;
		Tick(KQuickTick);
		}
	void TerminalL(TInt aTty)
		{
		TBuf<8> tab;
		tab.Format(_L("tty%d"), aTty);
		TApaTaskList tasks(iEikonEnv->WsSession());
		TApaTask t = tasks.FindApp(KUidPheTerm);
		if (t.Exists())
			{
			TBuf8<8> tab8;
			tab8.Copy(tab);
			t.SendMessage(KUidPheTerm, tab8);
			t.BringToForeground();
			return;
			}
		RApaLsSession ls;
		User::LeaveIfError(ls.Connect());
		CleanupClosePushL(ls);
		TApaAppInfo info;
		User::LeaveIfError(ls.GetAppInfo(info, KUidPheTerm));
		CApaCommandLine* cmd = CApaCommandLine::NewLC();
		cmd->SetExecutableNameL(info.iFullName);
		cmd->SetDocumentNameL(tab);
		cmd->SetCommandL(EApaCommandRun);
		User::LeaveIfError(ls.StartApp(*cmd));
		CleanupStack::PopAndDestroy(2, &ls);
		}
	void CommandL(const TMachine& aM, TInt aCommand)
		{
		const TInt r = PheVmCommand(aM.iName, aCommand);
		if (r != KErrNone) NoteL(R_PHEMACHINES_ERROR, r);
		}
	void NumberL(const TMachine& aM, const TDesC8& aKey, TInt aNow, TInt aDialog)
		{
		TInt value = aNow;
		CAknNumberQueryDialog* d = CAknNumberQueryDialog::NewL(value);
		if (!d->ExecuteLD(aDialog) || value == aNow) return;
		TInt r, at = 0, length = 0, old;
		HBufC8* s = SettingsLC(aM.iDrive, aM.iName, r);
		if (r == KErrNone)
			{
			TBuf8<32> line(aKey);
			line.AppendFormat(_L8("=%d"), value);
			HBufC8* b = HBufC8::NewLC(s->Length() + line.Length() + 2);
			TPtr8 p(b->Des());
			if (Line(*s, aKey, at, length, old))
				{
				if (length && (*s)[at + length - 1] == '\r') --length;
				p.Append(s->Left(at));
				p.Append(line);
				p.Append(s->Mid(at + length));
				}
			else
				{
				p.Append(*s);
				if (p.Length() && p[p.Length() - 1] != '\n') p.Append('\n');
				p.Append(line);
				p.Append('\n');
				}
			TFileName n;
			n.Format(KPheVmConfig, (TInt)aM.iDrive, &aM.iName);
			RFile f;
			r = f.Replace(iCoeEnv->FsSession(), n, EFileWrite);
			if (r == KErrNone) r = f.Write(p);
			if (r == KErrNone) r = f.Flush();
			f.Close();
			CleanupStack::PopAndDestroy(b);
			}
		CleanupStack::PopAndDestroy(s);
		if (r != KErrNone) NoteL(R_PHEMACHINES_ERROR, r);
		ScanL();
		}
	void DeleteL(const TMachine& aM)
		{
		TFileName n;
		Folder(aM, n);
		CFileMan* fm = CFileMan::NewL(iCoeEnv->FsSession());
		const TInt r = fm->RmDir(n);
		delete fm;
		if (r != KErrNone) NoteL(R_PHEMACHINES_ERROR, r);
		ScanL();
		}
	TBool AskL(TInt aText, const TMachine& aM)
		{
		HBufC* f = iEikonEnv->AllocReadResourceLC(aText);
		HBufC* t = HBufC::NewLC(f->Length() + aM.iName.Length());
		t->Des().Format(*f, &aM.iName);
		CAknQueryDialog* d = CAknQueryDialog::NewL();
		const TBool yes = d->ExecuteLD(R_PHEMACHINES_ASK, *t);
		CleanupStack::PopAndDestroy(2, f);
		return yes;
		}
	void NoteL(TInt aText, TInt aError)
		{
		HBufC* f = iEikonEnv->AllocReadResourceLC(aText);
		HBufC* t = HBufC::NewLC(f->Length() + 12);
		t->Des().Format(*f, aError);
		CAknErrorNote* note = new (ELeave) CAknErrorNote;
		note->ExecuteLD(*t);
		CleanupStack::PopAndDestroy(2, f);
		}
private:
	CMachineList* iView;
	RArray<TMachine> iAll;
	CPeriodic* iTimer;
	TBool iFront;
	RProcess iStart;								// the machine that starts; iWaiting: its console is wanted
	TBuf<KPheVmNameMax> iWaiting;
	};

class CPheMachinesDocument : public CAknDocument
	{
public:
	CPheMachinesDocument(CEikApplication& aApp) : CAknDocument(aApp) {}
	CEikAppUi* CreateAppUiL() { return new (ELeave) CPheMachinesAppUi; }
	};

class CPheMachinesApplication : public CAknApplication
	{
public:
	TUid AppDllUid() const { return KUidPheMachines; }
	CApaDocument* CreateDocumentL() { return new (ELeave) CPheMachinesDocument(*this); }
	};

LOCAL_C CApaApplication* NewApplication() { return new CPheMachinesApplication; }
GLDEF_C TInt E32Main() { return EikStart::RunApplication(NewApplication); }
