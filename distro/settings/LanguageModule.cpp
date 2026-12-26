/*
 * Copyright 2005-2010, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2009-2010, Adrien Destugues <pulkomandy@gmail.com>.
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Language and region page (issue #5655, docs/design/
 * mockup-language-region.html): the Locale preferences as a Settings page.
 * It reads and writes through the Locale Kit, as Haiku's Locale preflet does
 * (src/preferences/locale): BLocaleRoster for the state and
 * MutableLocaleRoster for SetPreferredLanguages(),
 * SetDefaultFormattingConventions() and SetFilesystemTranslationPreferred().
 * It writes no settings file of its own.
 *
 * Adapted from Haiku's Locale preflet: the language names with the glyph
 * fallback (LocaleWindow.cpp), the 12/24 hour and month-name calls and the
 * examples (FormatSettingsView.cpp), the restart of Deskbar and Tracker and
 * its question (LocalePreflet.cpp, LocaleWindow.cpp).
 */


#include "SettingsFont.h"
#include "SettingsModule.h"

#include <Alert.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <Collator.h>
#include <DateFormat.h>
#include <Font.h>
#include <FormattingConventions.h>
#include <GroupView.h>
#include <Invoker.h>
#include <Language.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <Locale.h>
#include <LocaleRoster.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <MutableLocaleRoster.h>
#include <NumberFormat.h>
#include <ObjectList.h>
#include <OS.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <OverlayScrollView.h>
// SPDX-SnippetEnd
#include <PopUpMenu.h>
#include <RadioButton.h>
#include <Roster.h>
#include <ScrollView.h>
#include <SeparatorItem.h>
#include <String.h>
#include <StringList.h>
#include <StringView.h>
#include <TimeFormat.h>
#include <Window.h>

#include <math.h>
#include <string.h>
#include <time.h>


using BPrivate::MutableLocaleRoster;


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Language and region"


static const uint32 kMsgDisplayLanguage = 'lgDs';
static const uint32 kMsgAddFallback = 'lgAd';
static const uint32 kMsgAddFallbackChosen = 'lgAc';
static const uint32 kMsgRemoveFallback = 'lgRm';
static const uint32 kMsgMoveUp = 'lgUp';
static const uint32 kMsgMoveDown = 'lgDn';
static const uint32 kMsgFallbackSelected = 'lgSl';
static const uint32 kMsgTranslateNames = 'lgTn';
static const uint32 kMsgMonthNames = 'lgMn';
static const uint32 kMsgRegion = 'lgRg';
static const uint32 kMsgClock = 'lgCk';
static const uint32 kMsgRestartAnswer = 'lgRs';

// The languages offered are those R5 ships a translation of the desktop for:
// the languages of the welcome screen (its catalog signature, as
// GetWelcomeLanguages() in firstbootprompt's LanguageKeymap.cpp), and
// English, which every program has built in.
static const char* kCatalogSignature = "x-vnd.Haiku-FirstBootPrompt";
static const char* kDefaultLanguage = "en";
static const char* kDefaultConventions = "en_US";
static const char* kTrackerSignature = "application/x-vnd.Be-TRAK";
static const char* kDeskbarSignature = "application/x-vnd.Be-TSKB";


// #pragma mark - State


struct LocaleState {
	BStringList				languages;
		// the display language first, then the fallbacks in order
	BFormattingConventions	conventions;
	bool					translateNames;

	LocaleState()
		:
		translateNames(true)
	{
	}

	bool operator==(const LocaleState& other) const
	{
		if (languages.CountStrings() != other.languages.CountStrings())
			return false;
		for (int32 i = 0; i < languages.CountStrings(); i++) {
			if (languages.StringAt(i) != other.languages.StringAt(i))
				return false;
		}
		return conventions == other.conventions
			&& translateNames == other.translateNames;
	}

	bool operator!=(const LocaleState& other) const
	{
		return !(*this == other);
	}
};


static LocaleState
read_state()
{
	LocaleState state;
	BMessage preferred;
	BLocaleRoster::Default()->GetPreferredLanguages(&preferred);
	const char* code;
	for (int32 i = 0; preferred.FindString("language", i, &code) == B_OK;
			i++) {
		if (code[0] != '\0' && !state.languages.HasString(code))
			state.languages.Add(code);
	}
	if (state.languages.IsEmpty())
		state.languages.Add(kDefaultLanguage);

	BLocale::Default()->GetFormattingConventions(&state.conventions);
	state.translateNames
		= BLocaleRoster::Default()->IsFilesystemTranslationPreferred();
	return state;
}


static LocaleState
factory_state()
{
	// Haiku's defaults (LocaleRosterData::_SetDefaultsLocked and the Locale
	// preflet's Defaults): English, the region of English (United States),
	// that region's own clock, month names from the region, names translated.
	LocaleState state;
	state.languages.Add(kDefaultLanguage);
	state.conventions = BFormattingConventions(kDefaultConventions);
	state.translateNames = true;
	return state;
}


static status_t
write_state(const LocaleState& state, const LocaleState& current)
{
	MutableLocaleRoster* roster = MutableLocaleRoster::Default();
	status_t result = B_OK;

	bool sameLanguages
		= state.languages.CountStrings() == current.languages.CountStrings();
	for (int32 i = 0; sameLanguages && i < state.languages.CountStrings();
			i++) {
		sameLanguages = state.languages.StringAt(i)
			== current.languages.StringAt(i);
	}
	if (!sameLanguages) {
		BMessage preferred;
		for (int32 i = 0; i < state.languages.CountStrings(); i++)
			preferred.AddString("language", state.languages.StringAt(i));
		status_t status = roster->SetPreferredLanguages(&preferred);
		if (status != B_OK)
			result = status;
	}

	if (state.conventions != current.conventions) {
		status_t status
			= roster->SetDefaultFormattingConventions(state.conventions);
		if (status != B_OK && result == B_OK)
			result = status;
	}

	if (state.translateNames != current.translateNames) {
		status_t status
			= roster->SetFilesystemTranslationPreferred(state.translateNames);
		if (status != B_OK && result == B_OK)
			result = status;
	}

	return result;
}


// The name of a language in that language when the font has its letters,
// else in the display language (LocaleWindow's fallback).
static BString
language_name(const char* code)
{
	BLanguage language(code);
	BString name;
	if (language.GetNativeName(name) != B_OK || name.IsEmpty())
		language.GetName(name);
	int32 length = name.CountChars();
	if (length > 0) {
		bool* hasGlyphs = new bool[length];
		be_plain_font->GetHasGlyphs(name.String(), length, hasGlyphs);
		for (int32 i = 0; i < length; i++) {
			if (!hasGlyphs[i]) {
				language.GetName(name);
				break;
			}
		}
		delete[] hasGlyphs;
	}
	if (name.IsEmpty())
		name = code;
	return name;
}


struct LanguageChoice {
	BString		code;
	BString		name;
};


static int
compare_choices(const LanguageChoice* a, const LanguageChoice* b)
{
	static BCollator collator;
	return collator.Compare(a->name.String(), b->name.String());
}


// The languages R5 has a translation for, and any language already chosen,
// sorted by name.
static void
offered_languages(const LocaleState& state,
	BObjectList<LanguageChoice, true>& list)
{
	BStringList codes;
	codes.Add(kDefaultLanguage);

	BMessage catalogs;
	BLocaleRoster::Default()->GetAvailableCatalogs(&catalogs,
		kCatalogSignature);
	const char* code;
	for (int32 i = 0; catalogs.FindString("language", i, &code) == B_OK; i++) {
		if (!codes.HasString(code))
			codes.Add(code);
	}
	for (int32 i = 0; i < state.languages.CountStrings(); i++) {
		if (!codes.HasString(state.languages.StringAt(i)))
			codes.Add(state.languages.StringAt(i));
	}

	for (int32 i = 0; i < codes.CountStrings(); i++) {
		LanguageChoice* choice = new LanguageChoice;
		choice->code = codes.StringAt(i);
		choice->name = language_name(choice->code.String());
		list.AddItem(choice);
	}
	list.SortItems(compare_choices);
}


// Restarts the running Deskbar and Tracker (LocalePreflet::_RestartApp), on
// a thread of its own so the Settings window does not wait for them.
static void
restart_app(const char* signature)
{
	app_info info;
	if (be_roster->GetAppInfo(signature, &info) != B_OK)
		return;

	BMessenger application(signature);
	if (application.SendMessage(B_QUIT_REQUESTED) != B_OK)
		return;

	status_t exitValue;
	wait_for_thread(info.thread, &exitValue);
	be_roster->Launch(signature);
}


static status_t
restart_desktop_thread(void*)
{
	restart_app(kTrackerSignature);
	restart_app(kDeskbarSignature);
	return B_OK;
}


// #pragma mark - View


class LanguageModule;


class FallbackItem : public BStringItem {
public:
	FallbackItem(const char* code)
		:
		BStringItem(language_name(code).String()),
		fCode(code)
	{
	}

	const char* Code() const { return fCode.String(); }

private:
	BString		fCode;
};


class LanguageView : public BGroupView {
public:
								LanguageView(LanguageModule* module);
	virtual						~LanguageView();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				ApplyState(const LocaleState& state);
			void				AskRestart();

private:
			void				_BuildRegionMenu();
			void				_UpdateRegionLabel(
									const BFormattingConventions& conventions);
			void				_UpdateButtons();
			void				_UpdateExamples();
			void				_ChangeLanguages(const BStringList& languages);
			LocaleState			_State() const;

			LanguageModule*		fModule;
			BPopUpMenu*			fDisplayMenu;
			BMenuField*			fDisplayField;
			BListView*			fFallbackList;
			BButton*			fAddButton;
			BButton*			fRemoveButton;
			BButton*			fUpButton;
			BButton*			fDownButton;
			BCheckBox*			fTranslateNames;
			BCheckBox*			fMonthNames;
			BPopUpMenu*			fRegionMenu;
			BMenuField*			fRegionField;
			BRadioButton*		f12Hour;
			BRadioButton*		f24Hour;
			BStringView*		fDateExample;
			BStringView*		fTimeExample;
			BStringView*		fNumberExample;
			BStringView*		fCurrencyExample;
			bool				fUpdating;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class LanguageModule : public SettingsModule,
	public SettingsRemadePage {
public:
								LanguageModule();

	virtual	const char*			Identifier() const { return "language"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("Language and region"); }
	virtual	const char*			Category() const { return "personalization"; }
	virtual	const char*			Description() const;
	virtual	const char*			Keywords() const;
	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame);
	virtual	status_t			LoadSettings(SettingsContext* context);
	virtual	status_t			SaveSettings(SettingsContext* context);
	virtual	status_t			RevertSettings(SettingsContext* context);
	virtual	bool				IsModified() const;
	virtual	bool				CanApplyDefaults() const;
	virtual	status_t			ApplyDefaults(SettingsContext* context);

			const LocaleState&	Current() const { return fCurrent; }
			void				Change(const LocaleState& state);
			void				ClearView(LanguageView* view);

private:
			status_t			_Apply(const LocaleState& state);

			LanguageView*		fView;
			SettingsContext*	fContext;
			LocaleState			fOriginal;
			LocaleState			fCurrent;
			LocaleState			fCommitted;
};
// SPDX-SnippetEnd


LanguageView::LanguageView(LanguageModule* module)
	:
	BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fUpdating(false)
{
	float u = be_plain_font->Size() / 12.0f;

	// Language box
	fDisplayMenu = new BPopUpMenu("display language");
	fDisplayField = new BMenuField("display language",
		B_TRANSLATE("Display language:"), fDisplayMenu);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BStringView* fallbackLabel = new BStringView("fallback label",
		B_TRANSLATE("If an app isn't translated, use:"));
// SPDX-SnippetEnd

	fFallbackList = new BListView("fallback languages");
	fFallbackList->SetSelectionMessage(new BMessage(kMsgFallbackSelected));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BScrollView* fallbackScroll
		= new BAppearanceKit::BOverlayScrollView("fallback scroll",
			fFallbackList);
// SPDX-SnippetEnd
	fallbackScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(u * 110)));
	fallbackScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		roundf(u * 110)));

	fAddButton = new BButton("add language", B_TRANSLATE("Add language…"),
		new BMessage(kMsgAddFallback));
	fRemoveButton = new BButton("remove language", B_TRANSLATE("Remove"),
		new BMessage(kMsgRemoveFallback));
	fUpButton = new BButton("move up", B_TRANSLATE("Move up"),
		new BMessage(kMsgMoveUp));
	fDownButton = new BButton("move down", B_TRANSLATE("Move down"),
		new BMessage(kMsgMoveDown));

	fTranslateNames = new BCheckBox("translate names",
		B_TRANSLATE("Translate application and folder names"),
		new BMessage(kMsgTranslateNames));
	fMonthNames = new BCheckBox("month names",
		B_TRANSLATE("Use month and day names from the display language"),
		new BMessage(kMsgMonthNames));

	BBox* languageBox = new BBox("language box");
	languageBox->SetLabel(r5_settings_box_title(B_TRANSLATE("Language")));
	BGroupView* languageInner = new BGroupView(B_VERTICAL,
		B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(languageInner)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL, 0)
			.Add(fDisplayField)
			.AddGlue()
			.End()
		.AddStrut(B_USE_SMALL_SPACING)
		.Add(fallbackLabel)
		.Add(fallbackScroll)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.Add(fAddButton)
			.Add(fRemoveButton)
			.Add(fUpButton)
			.Add(fDownButton)
			.AddGlue()
			.End()
		.AddStrut(B_USE_SMALL_SPACING)
		.Add(fTranslateNames)
		.Add(fMonthNames)
		.AddGlue();
	languageBox->AddChild(languageInner);

	// Region box
	fRegionMenu = new BPopUpMenu("region");
	fRegionMenu->SetLabelFromMarked(false);
	fRegionMenu->SetRadioMode(false);
	fRegionField = new BMenuField("region", B_TRANSLATE("Formats like:"),
		fRegionMenu);
	_BuildRegionMenu();

	BStringView* clockLabel = new BStringView("clock label",
		B_TRANSLATE("Clock:"));
	f12Hour = new BRadioButton("12 hour", B_TRANSLATE("12 hour"),
		new BMessage(kMsgClock));
	f24Hour = new BRadioButton("24 hour", B_TRANSLATE("24 hour"),
		new BMessage(kMsgClock));

	fDateExample = new BStringView("date example", "");
	fTimeExample = new BStringView("time example", "");
	fNumberExample = new BStringView("number example", "");
	fCurrencyExample = new BStringView("currency example", "");
	BStringView* examples[] = { fDateExample, fTimeExample, fNumberExample,
		fCurrencyExample };
	for (size_t i = 0; i < sizeof(examples) / sizeof(examples[0]); i++) {
		examples[i]->SetTruncation(B_TRUNCATE_END);
		examples[i]->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
		examples[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
			B_SIZE_UNSET));
	}

	BBox* regionBox = new BBox("region box");
	regionBox->SetLabel(r5_settings_box_title(B_TRANSLATE("Region")));
	BGroupView* regionInner = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(regionInner)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL, 0)
			.Add(fRegionField)
			.AddGlue()
			.End()
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.Add(clockLabel)
			.Add(f12Hour)
			.Add(f24Hour)
			.AddGlue()
			.End()
		.AddStrut(B_USE_DEFAULT_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(new BStringView("date label", B_TRANSLATE("Date")), 0, 0)
			.Add(fDateExample, 1, 0)
			.Add(new BStringView("time label", B_TRANSLATE("Time")), 0, 1)
			.Add(fTimeExample, 1, 1)
			.Add(new BStringView("number label", B_TRANSLATE("Number")), 0, 2)
			.Add(fNumberExample, 1, 2)
			.Add(new BStringView("currency label", B_TRANSLATE("Currency")),
				0, 3)
			.Add(fCurrencyExample, 1, 3)
			.SetColumnWeight(1, 1.0f)
			.End()
		.AddGlue();
	regionBox->AddChild(regionInner);

	BLayoutBuilder::Group<>(this)
		.Add(languageBox, 1)
		.Add(regionBox, 1);

	if (fModule != NULL)
		ApplyState(fModule->Current());
}


LanguageView::~LanguageView()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The list does not delete its items: take them all out without a
	// selection message, then delete them.
	BList items;
	for (int32 i = 0; i < fFallbackList->CountItems(); i++)
		items.AddItem(fFallbackList->ItemAt(i));
	fFallbackList->MakeEmpty();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete static_cast<BListItem*>(items.ItemAt(i));
// SPDX-SnippetEnd
	if (fModule != NULL)
		fModule->ClearView(this);
}


void
LanguageView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fDisplayMenu->SetTargetForItems(this);
	fFallbackList->SetTarget(this);
	fAddButton->SetTarget(this);
	fRemoveButton->SetTarget(this);
	fUpButton->SetTarget(this);
	fDownButton->SetTarget(this);
	fTranslateNames->SetTarget(this);
	fMonthNames->SetTarget(this);
	f12Hour->SetTarget(this);
	f24Hour->SetTarget(this);
	for (int32 i = 0; i < fRegionMenu->CountItems(); i++) {
		BMenuItem* item = fRegionMenu->ItemAt(i);
		if (item->Submenu() != NULL)
			item->Submenu()->SetTargetForItems(this);
		else
			item->SetTarget(this);
	}
	_UpdateExamples();
}


void
LanguageView::_BuildRegionMenu()
{
	// One submenu per language, its regions inside (owner, 17 Dec 2026), the
	// way the Locale preflet groups the formatting conventions.
	BMessage available;
	if (BLocaleRoster::Default()->GetAvailableLanguages(&available) != B_OK)
		return;

	struct RegionChoice {
		BString		id;
		BString		name;
		BString		language;
		bool		countrySpecific;
	};
	BObjectList<RegionChoice, true> regions;
	const char* id;
	for (int32 i = 0; available.FindString("language", i, &id) == B_OK; i++) {
		BFormattingConventions conventions(id);
		RegionChoice* choice = new RegionChoice;
		choice->id = id;
		conventions.GetName(choice->name);
		if (choice->name.IsEmpty())
			choice->name = id;
		choice->language = conventions.LanguageCode();
		choice->countrySpecific = conventions.AreCountrySpecific();
		regions.AddItem(choice);
	}

	struct Group {
		BString		language;
		BString		name;
		BString		genericId;
		BObjectList<RegionChoice, false> members;
	};
	BObjectList<Group, true> groups;
	for (int32 i = 0; i < regions.CountItems(); i++) {
		RegionChoice* choice = regions.ItemAt(i);
		Group* group = NULL;
		for (int32 j = 0; j < groups.CountItems(); j++) {
			if (groups.ItemAt(j)->language == choice->language) {
				group = groups.ItemAt(j);
				break;
			}
		}
		if (group == NULL) {
			group = new Group;
			group->language = choice->language;
			BLanguage language(choice->language.String());
			language.GetName(group->name);
			if (group->name.IsEmpty())
				group->name = choice->language;
			groups.AddItem(group);
		}
		if (!choice->countrySpecific)
			group->genericId = choice->id;
		group->members.AddItem(choice);
	}

	static BCollator collator;
	groups.SortItems([](const Group* a, const Group* b) {
		return collator.Compare(a->name.String(), b->name.String());
	});

	for (int32 i = 0; i < groups.CountItems(); i++) {
		Group* group = groups.ItemAt(i);
		group->members.SortItems(
			[](const RegionChoice* a, const RegionChoice* b) {
				return collator.Compare(a->name.String(), b->name.String());
			});

		if (group->members.CountItems() == 1) {
			RegionChoice* only = group->members.ItemAt(0);
			BMessage* message = new BMessage(kMsgRegion);
			message->AddString("id", only->id);
			fRegionMenu->AddItem(new BMenuItem(only->name.String(), message));
			continue;
		}

		BMenu* submenu = new BMenu(group->name.String());
		for (int32 j = 0; j < group->members.CountItems(); j++) {
			RegionChoice* choice = group->members.ItemAt(j);
			BMessage* message = new BMessage(kMsgRegion);
			message->AddString("id", choice->id);
			BMenuItem* item = new BMenuItem(choice->name.String(), message);
			if (choice->id == group->genericId)
				submenu->AddItem(item, 0);
			else
				submenu->AddItem(item);
		}
		if (group->genericId.Length() > 0 && submenu->CountItems() > 1)
			submenu->AddItem(new BSeparatorItem(), 1);
		fRegionMenu->AddItem(submenu);
	}
}


void
LanguageView::_UpdateRegionLabel(const BFormattingConventions& conventions)
{
	BString name;
	conventions.GetName(name);
	if (name.IsEmpty())
		name = conventions.ID();
	BMenuItem* superitem = fRegionMenu->Superitem();
	if (superitem != NULL)
		superitem->SetLabel(name.String());

	for (int32 i = 0; i < fRegionMenu->CountItems(); i++) {
		BMenuItem* item = fRegionMenu->ItemAt(i);
		BMenu* submenu = item->Submenu();
		if (submenu == NULL) {
			const char* id = item->Message() != NULL
				? item->Message()->GetString("id", "") : "";
			item->SetMarked(strcmp(id, conventions.ID()) == 0);
			continue;
		}
		bool inside = false;
		for (int32 j = 0; j < submenu->CountItems(); j++) {
			BMenuItem* child = submenu->ItemAt(j);
			const char* id = child->Message() != NULL
				? child->Message()->GetString("id", "") : "";
			bool marked = strcmp(id, conventions.ID()) == 0;
			child->SetMarked(marked);
			inside = inside || marked;
		}
		item->SetMarked(inside);
	}
}


void
LanguageView::ApplyState(const LocaleState& state)
{
	fUpdating = true;

	// Display language menu
	while (BMenuItem* item = fDisplayMenu->RemoveItem((int32)0))
		delete item;
	BObjectList<LanguageChoice, true> choices;
	offered_languages(state, choices);
	const BString display = state.languages.StringAt(0);
	for (int32 i = 0; i < choices.CountItems(); i++) {
		LanguageChoice* choice = choices.ItemAt(i);
		BMessage* message = new BMessage(kMsgDisplayLanguage);
		message->AddString("code", choice->code);
		BMenuItem* item = new BMenuItem(choice->name.String(), message);
		fDisplayMenu->AddItem(item);
		if (choice->code == display)
			item->SetMarked(true);
	}
	if (Window() != NULL)
		fDisplayMenu->SetTargetForItems(this);

	// Fallback list
	int32 selected = fFallbackList->CurrentSelection();
	BString selectedCode;
	if (selected >= 0) {
		selectedCode = static_cast<FallbackItem*>(
			fFallbackList->ItemAt(selected))->Code();
	}
	while (BListItem* item = fFallbackList->RemoveItem((int32)0))
		delete item;
	for (int32 i = 1; i < state.languages.CountStrings(); i++) {
		FallbackItem* item
			= new FallbackItem(state.languages.StringAt(i).String());
		fFallbackList->AddItem(item);
		if (selectedCode == item->Code())
			fFallbackList->Select(fFallbackList->CountItems() - 1);
	}

	fTranslateNames->SetValue(state.translateNames
		? B_CONTROL_ON : B_CONTROL_OFF);
	fMonthNames->SetValue(state.conventions.UseStringsFromPreferredLanguage()
		? B_CONTROL_ON : B_CONTROL_OFF);

	_UpdateRegionLabel(state.conventions);
	if (state.conventions.Use24HourClock())
		f24Hour->SetValue(B_CONTROL_ON);
	else
		f12Hour->SetValue(B_CONTROL_ON);

	fUpdating = false;
	_UpdateButtons();
	_UpdateExamples();
}


void
LanguageView::_UpdateButtons()
{
	int32 selected = fFallbackList->CurrentSelection();
	int32 count = fFallbackList->CountItems();
	fRemoveButton->SetEnabled(selected >= 0);
	fUpButton->SetEnabled(selected > 0);
	fDownButton->SetEnabled(selected >= 0 && selected < count - 1);

	BObjectList<LanguageChoice, true> choices;
	offered_languages(fModule != NULL ? fModule->Current() : LocaleState(),
		choices);
	bool canAdd = false;
	if (fModule != NULL) {
		for (int32 i = 0; i < choices.CountItems(); i++) {
			if (!fModule->Current().languages.HasString(
					choices.ItemAt(i)->code)) {
				canAdd = true;
				break;
			}
		}
	}
	fAddButton->SetEnabled(canAdd);
}


void
LanguageView::_UpdateExamples()
{
	// Made again each time, so they take the conventions just set
	// (FormatSettingsView::_UpdateExamples).
	time_t now = time(NULL);
	BDateFormat dateFormat;
	BTimeFormat timeFormat;
	BNumberFormat numberFormat;
	BString separator(" · ");
	BString first;
	BString second;

	if (dateFormat.Format(first, now, B_SHORT_DATE_FORMAT) == B_OK
		&& dateFormat.Format(second, now, B_FULL_DATE_FORMAT) == B_OK) {
		fDateExample->SetText((first << separator << second).String());
	} else
		fDateExample->SetText("-");

	if (timeFormat.Format(first, now, B_SHORT_TIME_FORMAT) == B_OK
		&& timeFormat.Format(second, now, B_MEDIUM_TIME_FORMAT) == B_OK) {
		fTimeExample->SetText((first << separator << second).String());
	} else
		fTimeExample->SetText("-");

	if (numberFormat.Format(first, 1234567.89) == B_OK
		&& numberFormat.Format(second, -1234.5) == B_OK) {
		fNumberExample->SetText((first << separator << second).String());
	} else
		fNumberExample->SetText("-");

	// Currency has no setting of its own: it follows the region.
	if (numberFormat.FormatMonetary(first, 1234.56) == B_OK)
		fCurrencyExample->SetText(first.String());
	else
		fCurrencyExample->SetText("-");
}


LocaleState
LanguageView::_State() const
{
	return fModule != NULL ? fModule->Current() : read_state();
}


void
LanguageView::_ChangeLanguages(const BStringList& languages)
{
	if (fModule == NULL)
		return;
	LocaleState state = fModule->Current();
	state.languages = languages;
	fModule->Change(state);
}


void
LanguageView::AskRestart()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BAlert* alert = new BAlert(B_TRANSLATE("Language and region"),
		B_TRANSLATE("Restart Deskbar and Tracker to use this change?"),
		B_TRANSLATE("Later"), B_TRANSLATE("Restart"), NULL,
		B_WIDTH_FROM_WIDEST, B_IDEA_ALERT);
// SPDX-SnippetEnd
	alert->SetShortcut(0, B_ESCAPE);
	alert->Go(new BInvoker(new BMessage(kMsgRestartAnswer), this));
}


void
LanguageView::MessageReceived(BMessage* message)
{
	if (fUpdating && message->what != kMsgRestartAnswer) {
		BGroupView::MessageReceived(message);
		return;
	}

	switch (message->what) {
		case kMsgDisplayLanguage:
		{
			const char* code;
			if (message->FindString("code", &code) != B_OK)
				break;
			LocaleState state = _State();
			BStringList languages;
			languages.Add(code);
			for (int32 i = 0; i < state.languages.CountStrings(); i++) {
				if (state.languages.StringAt(i) != code)
					languages.Add(state.languages.StringAt(i));
			}
			_ChangeLanguages(languages);
			break;
		}

		case kMsgAddFallback:
		{
			LocaleState state = _State();
			BObjectList<LanguageChoice, true> choices;
			offered_languages(state, choices);
			BPopUpMenu* menu = new BPopUpMenu("add language", false, false);
			for (int32 i = 0; i < choices.CountItems(); i++) {
				LanguageChoice* choice = choices.ItemAt(i);
				if (state.languages.HasString(choice->code))
					continue;
				BMessage* chosen = new BMessage(kMsgAddFallbackChosen);
				chosen->AddString("code", choice->code);
				BMenuItem* item = new BMenuItem(choice->name.String(), chosen);
				item->SetTarget(this);
				menu->AddItem(item);
			}
			if (menu->CountItems() == 0) {
				delete menu;
				break;
			}
			menu->SetAsyncAutoDestruct(true);
			BRect frame = fAddButton->Bounds();
			BPoint where = fAddButton->ConvertToScreen(frame.LeftBottom());
			menu->Go(where, true, true,
				fAddButton->ConvertToScreen(frame), true);
			break;
		}

		case kMsgAddFallbackChosen:
		{
			const char* code;
			if (message->FindString("code", &code) != B_OK)
				break;
			LocaleState state = _State();
			if (state.languages.HasString(code))
				break;
			BStringList languages = state.languages;
			languages.Add(code);
			_ChangeLanguages(languages);
			fFallbackList->Select(fFallbackList->CountItems() - 1);
			_UpdateButtons();
			break;
		}

		case kMsgRemoveFallback:
		{
			int32 selected = fFallbackList->CurrentSelection();
			if (selected < 0)
				break;
			BStringList languages = _State().languages;
			languages.Remove(selected + 1);
			fFallbackList->DeselectAll();
			_ChangeLanguages(languages);
			int32 count = fFallbackList->CountItems();
			if (count > 0)
				fFallbackList->Select(selected < count ? selected : count - 1);
			_UpdateButtons();
			break;
		}

		case kMsgMoveUp:
		case kMsgMoveDown:
		{
			int32 selected = fFallbackList->CurrentSelection();
			int32 target = message->what == kMsgMoveUp
				? selected - 1 : selected + 1;
			if (selected < 0 || target < 0
				|| target >= fFallbackList->CountItems()) {
				break;
			}
			BStringList languages = _State().languages;
			BString moved = languages.StringAt(selected + 1);
			languages.Remove(selected + 1);
			languages.Add(moved, target + 1);
			fFallbackList->DeselectAll();
			_ChangeLanguages(languages);
			fFallbackList->Select(target);
			fFallbackList->ScrollToSelection();
			_UpdateButtons();
			break;
		}

		case kMsgFallbackSelected:
			_UpdateButtons();
			break;

		case kMsgTranslateNames:
		{
			if (fModule == NULL)
				break;
			LocaleState state = fModule->Current();
			state.translateNames = fTranslateNames->Value() == B_CONTROL_ON;
			fModule->Change(state);
			// Asked when it is turned on and when it is turned off (owner,
			// 17 Dec 2026): both take effect only after the restart.
			AskRestart();
			break;
		}

		case kMsgMonthNames:
		{
			if (fModule == NULL)
				break;
			LocaleState state = fModule->Current();
			state.conventions.SetUseStringsFromPreferredLanguage(
				fMonthNames->Value() == B_CONTROL_ON);
			fModule->Change(state);
			break;
		}

		case kMsgRegion:
		{
			const char* id;
			if (fModule == NULL || message->FindString("id", &id) != B_OK)
				break;
			LocaleState state = fModule->Current();
			// A new region brings its own clock; the month-name choice of the
			// Language box stays.
			bool monthNames
				= state.conventions.UseStringsFromPreferredLanguage();
			state.conventions = BFormattingConventions(id);
			state.conventions.SetUseStringsFromPreferredLanguage(monthNames);
			fModule->Change(state);
			break;
		}

		case kMsgClock:
		{
			if (fModule == NULL)
				break;
			LocaleState state = fModule->Current();
			state.conventions.SetExplicitUse24HourClock(
				f24Hour->Value() == B_CONTROL_ON);
			fModule->Change(state);
			break;
		}

		case kMsgRestartAnswer:
		{
			int32 which;
			if (message->FindInt32("which", &which) == B_OK && which == 1) {
				thread_id thread = spawn_thread(restart_desktop_thread,
					"restart Deskbar and Tracker", B_NORMAL_PRIORITY, NULL);
				if (thread >= 0)
					resume_thread(thread);
			}
			break;
		}

		case B_LOCALE_CHANGED:
			_UpdateExamples();
			break;

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - Module


LanguageModule::LanguageModule()
	:
	fView(NULL),
	fContext(NULL)
{
}


const char*
LanguageModule::Description() const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return B_TRANSLATE_COMMENT(
		"Language, region and formats",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
// SPDX-SnippetEnd
}


const char*
LanguageModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"language locale region country translation date time clock 24 hour "
		"number currency format",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
LanguageModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	if (fCurrent.languages.IsEmpty()) {
		fCurrent = read_state();
		fOriginal = fCurrent;
		fCommitted = fCurrent;
	}
	fView = new LanguageView(this);
	return fView;
}


void
LanguageModule::ClearView(LanguageView* view)
{
	if (fView == view)
		fView = NULL;
}


void
LanguageModule::Change(const LocaleState& state)
{
	fCurrent = state;
	if (fView != NULL)
		fView->ApplyState(fCurrent);
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
	else
		_Apply(fCurrent);
}


status_t
LanguageModule::_Apply(const LocaleState& state)
{
	status_t status = write_state(state, fCommitted);
	// Read back what the Locale Kit now holds, so the page shows it.
	fCommitted = read_state();
	if (status == B_OK)
		fCurrent = fCommitted;
	if (fView != NULL) {
		fView->ApplyState(fCurrent);
	}
	return status;
}


status_t
LanguageModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	fCurrent = read_state();
	fOriginal = fCurrent;
	fCommitted = fCurrent;
	if (fView != NULL)
		fView->ApplyState(fCurrent);
	return B_OK;
}


status_t
LanguageModule::SaveSettings(SettingsContext* context)
{
	if (context != NULL)
		fContext = context;
	return _Apply(fCurrent);
}


status_t
LanguageModule::RevertSettings(SettingsContext* context)
{
	if (context != NULL)
		fContext = context;
	// Haiku's Locale preflet put the check box back but not the setting;
	// this applies the name translation from when the page was opened too.
	bool namesChanged = fCommitted.translateNames != fOriginal.translateNames;
	fCurrent = fOriginal;
	status_t status = _Apply(fCurrent);
	if (namesChanged && fView != NULL)
		fView->AskRestart();
	return status;
}


bool
LanguageModule::IsModified() const
{
	return fCurrent != fOriginal;
}


bool
LanguageModule::CanApplyDefaults() const
{
	return fCurrent != factory_state();
}


status_t
LanguageModule::ApplyDefaults(SettingsContext* context)
{
	if (context != NULL)
		fContext = context;
	LocaleState defaults = factory_state();
	bool namesChanged = fCommitted.translateNames != defaults.translateNames;
	fCurrent = defaults;
	status_t status = _Apply(fCurrent);
	if (namesChanged && fView != NULL)
		fView->AskRestart();
	return status;
}


extern "C" {


_EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


_EXPORT SettingsModule*
instantiate_settings_module()
{
	return new LanguageModule();
}


}
