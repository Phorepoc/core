// Copyright The Phorepoc Authors
// SPDX-License-Identifier: EPL-2.0

// gsphstartup.cpp -- OURS: Control Panel entry "Start-up screen" (next to Display): the start-up animation with the system's word, with a word of
// the user's, or that word standing still. The settings are those of src/phebootanim (central repository 0xE7015840); they count from the next
// start on. A UI shell from a package may bring an animation of its own, which is shown while that shell is in use.
// A dialog-type item: the Control Panel calls HandleSelection.
#include <e32std.h>
#include <e32debug.h>
#include <implementationproxy.h>
#include <centralrepository.h>
#include <gsplugininterface.h>
#include <gsfwviewuids.h>
#include <gsprivatepluginproviderids.h>
#include <aknlists.h>
#include <aknpopup.h>
#include <aknquerydialog.h>
#include <avkon.rsg>
#include <badesca.h>

const TUid KPheGsStartupPluginUid = { TInt(0xE7015A08) };
const TInt KPheGsStartupImplUid = 0xE7015A09;
const TUid KBootAnimRepo = { TInt(0xE7015840) };
const TUint32 KKeyAnimated = 1, KKeyWord = 2;
const TInt KLongestWord = 16;											// what fits beside the drops on a phone held upright

_LIT(KTitle, "Start-up screen");

typedef TBuf<32> TWord;													// as in src/phebootanim

static void Read(TBool& aAnimated, TWord& aWord)
	{
	TInt animated = 1;
	aWord.Zero();
	CRepository* repo = NULL;
	TRAPD(r, repo = CRepository::NewL(KBootAnimRepo));
	if (r == KErrNone)
		{
		repo->Get(KKeyAnimated, animated);
		if (repo->Get(KKeyWord, aWord) != KErrNone)
			aWord.Zero();
		delete repo;
		}
	aAnimated = animated != 0;
	}

static void StoreL(TBool aAnimated, const TDesC& aWord)
	{
	CRepository* repo = CRepository::NewLC(KBootAnimRepo);
	User::LeaveIfError(repo->Set(KKeyAnimated, aAnimated ? 1 : 0));
	User::LeaveIfError(repo->Set(KKeyWord, aWord));
	CleanupStack::PopAndDestroy(repo);
	}

static TInt PickL(const TDesC& aTitle, CDesCArray* aItems, TInt aCurrent)
	{
	CleanupStack::PushL(aItems);
	CAknSinglePopupMenuStyleListBox* list = new (ELeave) CAknSinglePopupMenuStyleListBox;
	CleanupStack::PushL(list);
	CAknPopupList* popup = CAknPopupList::NewL(list, R_AVKON_SOFTKEYS_OK_CANCEL, AknPopupLayouts::EMenuWindow);
	CleanupStack::PushL(popup);
	list->ConstructL(popup, CEikListBox::ELeftDownInViewRect);
	list->CreateScrollBarFrameL(ETrue);
	list->ScrollBarFrame()->SetScrollBarVisibilityL(CEikScrollBarFrame::EOff, CEikScrollBarFrame::EAuto);
	list->Model()->SetItemTextArray(aItems);
	list->Model()->SetOwnershipType(ELbmOwnsItemArray);
	CleanupStack::Pop(aItems);
	popup->SetTitleL(aTitle);
	list->SetCurrentItemIndex(aCurrent);
	CleanupStack::Pop(popup);
	TInt pick = KErrCancel;
	if (popup->ExecuteLD())
		pick = list->CurrentItemIndex();
	CleanupStack::PopAndDestroy(list);
	return pick;
	}

static void ChooseL()
	{
	enum { EStandard, EOwnWord, EStill };
	TBool animated; TWord word;
	Read(animated, word);
	CDesCArrayFlat* items = new (ELeave) CDesCArrayFlat(3);
	CleanupStack::PushL(items);
	items->AppendL(_L("Standard animation"));
	items->AppendL(_L("Animation with own word"));
	items->AppendL(_L("No animation"));
	CleanupStack::Pop(items);
	const TInt pick = PickL(KTitle, items, !animated ? EStill : word.Length() ? EOwnWord : EStandard);
	if (pick == EStandard)
		StoreL(ETrue, KNullDesC);
	else if (pick == EStill)
		StoreL(EFalse, word);
	else if (pick == EOwnWord)
		{
		CAknTextQueryDialog* query = CAknTextQueryDialog::NewL(word);
		CleanupStack::PushL(query);
		query->SetPromptL(_L("Word at the start:"));
		query->SetMaxLength(KLongestWord);
		query->SetPredictiveTextInputPermitted(EFalse);
		CleanupStack::Pop(query);
		if (query->ExecuteLD(R_AVKON_DIALOG_QUERY_VALUE_TEXT))
			{
			word.TrimAll();
			StoreL(ETrue, word);
			}
		}
	}

class CPheGsStartup : public CGSPluginInterface
	{
public:
	static CPheGsStartup* NewL(TAny*)
		{
		CPheGsStartup* self = new (ELeave) CPheGsStartup;
		CleanupStack::PushL(self);
		self->BaseConstructL();
		CleanupStack::Pop(self);
		return self;
		}
	TUid Id() const { return KPheGsStartupPluginUid; }
	void GetCaptionL(TDes& aCaption) const { aCaption.Copy(KTitle); }
	TInt PluginProviderCategory() const { return KGSPluginProviderInternal; }
	TGSListboxItemTypes ItemType() { return EGSItemTypeSettingDialog; }
	void GetValue(const TGSPluginValueKeys aKey, TDes& aValue)
		{
		if (aKey != EGSPluginKeySettingsItemValueString)
			{
			CGSPluginInterface::GetValue(aKey, aValue);
			return;
			}
		TBool animated; TWord word;
		Read(animated, word);
		if (!animated)
			aValue.Copy(_L("No animation"));
		else if (word.Length())
			aValue.Copy(word.Left(aValue.MaxLength()));
		else
			aValue.Copy(_L("Standard animation"));
		}
	CGulIcon* CreateIconL(const TUid aIconType) { return CGSPluginInterface::CreateIconL(aIconType); }
	void HandleSelection(const TGSSelectionTypes)
		{
		TRAPD(err, ChooseL());
		RDebug::Printf("PH: [gsphstartup] selection: %d", err);
		}
private:
	void DoActivateL(const TVwsViewId&, TUid, const TDesC8&) {}
	void DoDeactivate() {}
	};

const TImplementationProxy KPheGsStartupImplementationTable[] =
	{
	IMPLEMENTATION_PROXY_ENTRY(KPheGsStartupImplUid, CPheGsStartup::NewL)
	};

EXPORT_C const TImplementationProxy* ImplementationGroupProxy(TInt& aTableCount)
	{
	aTableCount = sizeof(KPheGsStartupImplementationTable) / sizeof(TImplementationProxy);
	return KPheGsStartupImplementationTable;
	}
