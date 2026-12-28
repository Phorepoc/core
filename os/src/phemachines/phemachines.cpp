// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// phemachines.cpp -- OURS: the virtual machines of this device: a list with their state; start, console, switch off, memory and
// processors, delete. A machine is a folder \Machines\<name> on E: or C: with a machine.cfg (os/src/phevmm, the monitor program that
// runs it; phevmstate.h). Its console is a tab of the Terminal. A machine goes on when this program is closed.
#include <e32debug.h>
#include <e32math.h>
#include <eikstart.h>
#include <aknapp.h>
#include <akndoc.h>
#include <aknappui.h>
#include <aknlists.h>
#include <aknquerydialog.h>
#include <aknlistquerydialog.h>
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
#include <utf.h>
#include <aknsutils.h>
#include <aknsconstants.h>
#include <aknsdrawutils.h>
#include <aknsbasicbackgroundcontrolcontext.h>
#include <phemachines.rsg>
#include "phemachines.hrh"
#include "../phevmm/phevmstate.h"
#include "seed.h"

const TUid KUidPheMachines = { 0xE7017210 };
const TUid KUidPheTerm = { 0xE7015900 };			// the Terminal; "tty<n>" as its document or as a message shows that tab
_LIT(KUserDisk, "user.img");					// the first user of a ready cloud image (seed.h)
const TInt KTick = 1000000, KQuickTick = 250000;	// while the list is in view; while a machine starts

struct TMachine
	{
	TBuf<KPheVmNameMax> iName, iTitle;				// its folder; what is shown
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
	void Select(TInt aIndex) { iList->SetCurrentItemIndexAndDraw(aIndex); }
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
			t.Append(m.iTitle);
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
		aPane->SetItemDimmed(EPheVmScreen, !any || state == EPheVmNone || !(iAll[i].iState & KPheVmScreen));
		aPane->SetItemDimmed(EPheVmOff, !any || state != EPheVmRunning);
		aPane->SetItemDimmed(EPheVmEnd, !any || state == EPheVmNone);
		aPane->SetItemDimmed(EPheVmMemory, !any || state != EPheVmNone);
		aPane->SetItemDimmed(EPheVmProcessors, !any || state != EPheVmNone);
		aPane->SetItemDimmed(EPheVmDelete, !any || state != EPheVmNone);
		}
	void HandleCommandL(TInt aCommand)
		{
		if (aCommand == EAknSoftkeyExit || aCommand == EEikCmdExit) { Exit(); return; }
		if (aCommand == EPheVmNew) { NewL(); return; }
		const TInt i = iView->Current();
		if (i < 0 || i >= iAll.Count()) return;
		const TMachine m = iAll[i];
		switch (aCommand)
			{
			case EPheVmOpen: if (!(m.iState & 0xFF)) StartL(m); else if (m.iState & KPheVmScreen) CommandL(m, EPheVmShow); else ConsoleL(m); break;
			case EPheVmScreen: CommandL(m, EPheVmShow); break;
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
		if (PheVmTty(state) && (state & 0xFF) >= EPheVmRunning) { iWaiting.Zero(); Quiet(); TerminalL(PheVmTty(state)); return; }
		if (!iConsole && (state & KPheVmScreen) && (state & 0xFF) >= EPheVmRunning) { iWaiting.Zero(); Quiet(); return; }		// (its window comes by itself)
		if (iStart.Handle() && iStart.ExitType() != EExitPending)
			{
			const TInt why = iStart.ExitReason();
			iWaiting.Zero();
			Quiet();
			iStart.Close();
			NoteL(Why(why), why);
			}
		}
	static TInt Why(TInt aError)					// the sentence for the error a machine ended with
		{
		switch (aError)
			{
			case KErrNoMemory: return R_PHEMACHINES_NOMEMORY;
			case KErrNotFound: case KErrPathNotFound: return R_PHEMACHINES_NOFILE;
			case KErrCorrupt: case KErrArgument: case KErrEof: return R_PHEMACHINES_BADFILE;
			case KErrInUse: case KErrLocked: return R_PHEMACHINES_INUSE;
			case KErrNotSupported: return R_PHEMACHINES_KIND;
			case KErrHardwareNotAvailable: return R_PHEMACHINES_NOHARDWARE;
			default: return R_PHEMACHINES_FAILED;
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
					TInt none;
					if (Line(*s, _L8("name"), at, length, none))
						{
						TPtrC8 title(s->Mid(at + 5, length - 5));
						while (title.Length() && title[title.Length() - 1] <= ' ') title.Set(title.Left(title.Length() - 1));
						CnvUtfConverter::ConvertToUnicodeFromUtf8(m.iTitle, title);
						}
					if (!m.iTitle.Length()) m.iTitle = m.iName;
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
		iConsole = EFalse;
		iWaiting = aM.iName;
		Tick(KQuickTick);
		}
	void ConsoleL(const TMachine& aM)
		{
		if (PheVmTty(aM.iState)) { TerminalL(PheVmTty(aM.iState)); return; }
		iConsole = ETrue;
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
	// a machine from a disk image, which becomes its disk, or from an installer, which starts beside a new empty disk
	void NewL()
		{
		RFs& fs = iCoeEnv->FsSession();
		CDesCArrayFlat* paths = new (ELeave) CDesCArrayFlat(8);
		CleanupStack::PushL(paths);
		CDesCArrayFlat* names = new (ELeave) CDesCArrayFlat(8);
		CleanupStack::PushL(names);
		static const TText* const KFolders[] = { _S("\\Machines\\"), _S("\\"), _S("\\Others\\"), _S("\\Data\\"), _S("\\Data\\Others\\"), _S("\\Data\\Download\\"), _S("\\Download\\") };
		static const TText* const KKinds[] = { _S(".iso"), _S(".qcow2"), _S(".img"), _S(".raw") };
		for (TInt d = 0; d < 2; ++d)
			for (TUint k = 0; k < sizeof(KFolders) / sizeof(KFolders[0]); ++k)
				{
				TFileName folder;
				folder.Append(d ? 'C' : 'E');
				folder.Append(':');
				folder.Append(TPtrC(KFolders[k]));
				CDir* dir = NULL;
				if (fs.GetDir(folder, KEntryAttNormal, ESortByName, dir) != KErrNone) continue;
				CleanupStack::PushL(dir);
				for (TInt i = 0; i < dir->Count(); ++i)
					{
					const TPtrC n((*dir)[i].iName);
					TBool image = EFalse;
					for (TUint t = 0; t < sizeof(KKinds) / sizeof(KKinds[0]); ++t)
						{
						const TPtrC end(KKinds[t]);
						if (n.Length() > end.Length() && n.Right(end.Length()).CompareF(end) == 0) image = ETrue;
						}
					if (!image || folder.Length() + n.Length() > folder.MaxLength()) continue;
					TFileName full(folder);
					full.Append(n);
					paths->AppendL(full);
					names->AppendL(n);
					}
				CleanupStack::PopAndDestroy(dir);
				}
		if (!names->Count())
			{
			HBufC* t = iEikonEnv->AllocReadResourceLC(R_PHEMACHINES_NOIMAGES);
			CAknInformationNote* note = new (ELeave) CAknInformationNote(ETrue);
			note->SetTimeout(CAknNoteDialog::ENoTimeout);
			note->ExecuteLD(*t);
			CleanupStack::PopAndDestroy(3, paths);
			return;
			}
		TInt at = 0;
		CAknListQueryDialog* q = new (ELeave) CAknListQueryDialog(&at);
		q->PrepareLC(R_PHEMACHINES_IMAGES);
		q->SetItemTextArray(names);
		q->SetOwnershipType(ELbmDoesNotOwnItemArray);
		if (q->RunLD() && at >= 0 && at < paths->Count()) FromImageL((*paths)[at], (*names)[at]);
		CleanupStack::PopAndDestroy(2, paths);
		}
	void FromImageL(const TDesC& aPath, const TDesC& aFile)
		{
		const TPtrC kind(aFile.Mid(aFile.LocateReverse('.')));
		const TBool installer = kind.CompareF(_L(".iso")) == 0, sized = installer || kind.CompareF(_L(".qcow2")) == 0;
		TBuf<KPheVmNameMax> title(aFile.Left(Min(aFile.Length() - kind.Length(), KPheVmNameMax)));
		CAknTextQueryDialog* q = CAknTextQueryDialog::NewL(title);
		if (!q->ExecuteLD(R_PHEMACHINES_NAME)) return;
		title.Trim();
		if (!title.Length()) return;
		TInt size = 8;
		if (sized)
			{
			CAknNumberQueryDialog* n = CAknNumberQueryDialog::NewL(size);
			if (!n->ExecuteLD(R_PHEMACHINES_SIZE)) return;
			}
		TMachine m;
		m.iDrive = aPath[0];
		m.iTitle = title;
		TBuf8<KSeedHash + 1> hash;						// of the password of the first user, if there is to be one
		TBuf8<33> user;
		if (!installer && AskL(R_PHEMACHINES_ASKUSER, m) && !UserL(user, hash)) return;
		// the folder: a plain form of the name that no machine has yet, on the drive the image is on
		RFs& fs = iCoeEnv->FsSession();
		TBuf<KPheVmNameMax> plain(title.Left(KPheVmNameMax - 3));
		PheVmPlainName(plain);
		TFileName folder;
		for (TInt i = 1; i < 100; ++i)
			{
			m.iName = plain;
			if (i > 1) m.iName.AppendFormat(_L("-%d"), i);
			TUint att;
			TBool taken = EFalse;
			for (TInt d = 0; d < 2; ++d)
				{
				TMachine other(m);
				other.iDrive = d ? 'C' : 'E';
				Folder(other, folder);
				if (fs.Att(folder.Left(folder.Length() - 1), att) == KErrNone) taken = ETrue;
				}
			if (!taken) break;
			}
		Folder(m, folder);
		HBufC8* b = HBufC8::NewLC(1200);
		TPtr8 p(b->Des());
		TBuf8<3 * KMaxFileName> utf;
		CnvUtfConverter::ConvertFromUnicodeToUtf8(utf, title);
		p.Format(_L8("name=%S\nmem=512\ncpus=2\nnet=yes\nscreen=yes\n"), &utf);
		TFileName disk;
		if (installer)
			{
			CnvUtfConverter::ConvertFromUnicodeToUtf8(utf, aPath);
			p.AppendFormat(_L8("newdisk=%d\ndisk=disk.qcow2\n# the installer: this line can go when the system is on the disk\ndisk=%S\n"), size, &utf);
			}
		else
			{
			disk = folder;
			disk.Append(_L("disk"));
			disk.Append(kind);
			disk.LowerCase();
			CnvUtfConverter::ConvertFromUnicodeToUtf8(utf, disk.Mid(folder.Length()));
			p.AppendFormat(_L8("disk=%S\n"), &utf);
			if (sized) p.AppendFormat(_L8("grow=%d\n"), size);
			if (user.Length()) p.Append(_L8("# the first user, read at the first start: this line can go afterwards\ndisk=user.img\n"));
			}
		TInt r = fs.MkDirAll(folder);
		if (r == KErrNone && user.Length()) r = WriteUser(folder, m.iName, user, hash);
		if (r == KErrNone && !installer) r = fs.Rename(aPath, disk);
		if (r == KErrNone)
			{
			TFileName n;
			n.Format(KPheVmConfig, (TInt)m.iDrive, &m.iName);
			RFile f;
			r = f.Replace(fs, n, EFileWrite);
			if (r == KErrNone) r = f.Write(p);
			if (r == KErrNone) r = f.Flush();
			f.Close();
			if (r != KErrNone && !installer) fs.Rename(disk, aPath);
			}
		if (r != KErrNone) { folder.Append(KUserDisk); fs.Delete(folder); folder.SetLength(folder.Length() - KUserDisk().Length()); fs.RmDir(folder); }
		CleanupStack::PopAndDestroy(b);
		if (r != KErrNone) NoteL(R_PHEMACHINES_ERROR, r);
		ScanL();
		for (TInt i = 0; i < iAll.Count(); ++i) if (r == KErrNone && iAll[i].iName == m.iName) iView->Select(i);
		}
	// asks for a name and a password; both end with a zero for seed.h
	TBool UserL(TDes8& aUser, TDes8& aHash)
		{
		TBuf<32> name(_L("user"));
		for (;;)
			{
			CAknTextQueryDialog* q = CAknTextQueryDialog::NewL(name);
			if (!q->ExecuteLD(R_PHEMACHINES_USER)) return EFalse;
			name.LowerCase();
			for (TInt i = 0; i < name.Length(); ++i) if (name[i] > 0x7E) name[i] = '?';
			aUser.Copy(name);
			if (SeedUserValid((const char*)aUser.PtrZ())) break;
			HBufC* t = iEikonEnv->AllocReadResourceLC(R_PHEMACHINES_BADUSER);
			CAknInformationNote* note = new (ELeave) CAknInformationNote(ETrue);
			note->ExecuteLD(*t);
			CleanupStack::PopAndDestroy(t);
			}
		TBuf<32> password;
		CAknTextQueryDialog* q = CAknTextQueryDialog::NewL(password);
		if (!q->ExecuteLD(R_PHEMACHINES_PASSWORD) || !password.Length()) return EFalse;
		TBuf8<3 * 32> utf;
		CnvUtfConverter::ConvertFromUnicodeToUtf8(utf, password);
		password.FillZ(password.MaxLength());
		if (utf.Length() > KSeedPassword) User::Leave(KErrOverflow);
		SeedHash(utf.Ptr(), utf.Length(), (const char*)Random16().PtrZ(), (char*)aHash.Ptr());
		aHash.SetLength(KSeedHash);
		utf.FillZ(utf.MaxLength());
		return ETrue;
		}
	static TBuf8<17> Random16()
		{
		TBuf8<17> b;
		while (b.Length() < 16) b.Append("0123456789abcdefghijklmnopqrstuv"[Math::Random() & 31]);
		return b;
		}
	TInt WriteUser(const TDesC& aFolder, const TDesC& aName, TDes8& aUser, TDes8& aHash)
		{
		HBufC8* b = HBufC8::New(KSeedSize);
		if (!b) return KErrNoMemory;
		TPtr8 p(b->Des());
		TBuf8<KPheVmNameMax + 1> host;
		host.Copy(aName);
		for (TInt i = 0; i < host.Length(); ++i) if (host[i] == '_') host[i] = '-';		// (no letter of a host name)
		MakeSeed((TUint8*)p.Ptr(), (const char*)aUser.PtrZ(), (const char*)aHash.PtrZ(), (const char*)Random16().PtrZ(), (const char*)host.PtrZ());
		p.SetLength(KSeedSize);
		TFileName n(aFolder);
		n.Append(KUserDisk);
		RFile f;
		TInt r = f.Replace(iCoeEnv->FsSession(), n, EFileWrite);
		if (r == KErrNone) r = f.Write(p);
		if (r == KErrNone) r = f.Flush();
		f.Close();
		delete b;
		return r;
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
		HBufC* t = HBufC::NewLC(f->Length() + aM.iTitle.Length());
		t->Des().Format(*f, &aM.iTitle);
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
	TBool iConsole;									// the terminal is wanted, also of a machine with a screen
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
