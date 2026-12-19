/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The File types page (#5677, docs/design/mockup-file-types.html): the main
 * window of Haiku's FileTypes and its Application types window as a Settings
 * page under System, on two tabs (owner, 18 Dec 2026): "File types" and
 * "Apps" ("--tab types|apps").
 *
 * File types:
 * - Left: a search field over the list of types. The search matches the
 *   description, the type and the extensions (FileTypeListView, Haiku's
 *   MimeTypeListView with a filter). Groups have readable names; the type
 *   string of the chosen type is under the list.
 * - Right: the chosen type's icon (drop an icon on it to change it, Haiku's
 *   icon view, which says so in its tooltip), its name and description,
 *   its extensions with Add… and Remove, and "Open with" (the preferred
 *   application) with "Other app…".
 * - More, folded like on the Mouse page: the recognition rule, the columns
 *   Tracker shows, "New file type…" and "Delete file type".
 *
 * Apps (AppTypesView, Haiku's ApplicationTypesWindow): the apps, their name,
 * signature, folder, version and description, Edit… (FileTypes' Application
 * type window, opened by Settings), Open, Show in Tracker and "Remove missing
 * apps".
 *
 * Every change goes to the MIME database at once, with Haiku's code: the
 * page builds FileTypes' icon view, attribute list, preferred app menu and
 * the Extension, Attribute and New file type windows unchanged (the last
 * three take the page as their target, R5's second constructor). Types are
 * per person (the per-account MIME databases of 9 Dec 2026), so the page is
 * not locked.
 *
 * Revert: the page keeps how each type was the first time it was chosen,
 * and a type made with "New file type…"; Revert writes those back (a type
 * made on the page goes again). Defaults (owner, 18 Dec 2026) works on the
 * chosen type only: it removes the person's copy, so the type as R5 ships it
 * shows again. The person's copy is a whole copy of the shipped type (the
 * registrar copies the file on the first write to that type), so Defaults
 * compares the fields the page shows and is gray when they are the same,
 * when the person has no copy, and for a type R5 does not ship (that would
 * delete it).
 */


#include "AppTypesView.h"
#include "FileTypeListView.h"
#include "FileTypesViews.h"
#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <Alert.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Entry.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <Mime.h>
#include <Node.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <ScrollView.h>
#include <SegmentedControl.h>
#include <String.h>
#include <StringList.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextField.h>
#include <TextView.h>
#include <Window.h>

#include <stdio.h>
#include <fs_attr.h>
#include <algorithm>
#include <new>
#include <string.h>
#include <strings.h>

#include <map>
#include <set>

#include "AttributeListView.h"
#include "AttributeWindow.h"
#include "DialogPane.h"
#include "ExtensionWindow.h"
#include "FileTypes.h"
#include "FileTypesWindow.h"
#include "NewFileTypeWindow.h"
#include "PreferredAppMenu.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: File types"


static const uint32 kMsgTypeSearch = 'ftSe';
static const uint32 kMsgTypeSelected = 'ftTy';
static const uint32 kMsgNameEntered = 'ftNa';
static const uint32 kMsgDescriptionEntered = 'ftDe';
static const uint32 kMsgExtensionSelected = 'ftEs';
static const uint32 kMsgExtensionInvoked = 'ftEi';
static const uint32 kMsgAddExtension = 'ftEa';
static const uint32 kMsgRemoveExtension = 'ftEr';
static const uint32 kMsgPreferredAppChosen = 'ftPc';
static const uint32 kMsgChoosePreferredApp = 'ftPs';
static const uint32 kMsgPreferredAppOpened = 'ftPo';
static const uint32 kMsgMoreSwitch = 'ftMo';
// FileTypes' own code for the rule, which scripts send to the page view
// "filetypes" (scripts/haiku-fixes-input-guest.sh, #5377).
static const uint32 kMsgRuleEntered = 'rule';
static const uint32 kMsgAttributeSelected = 'ftAs';
static const uint32 kMsgAttributeInvoked = 'ftAi';
static const uint32 kMsgAddAttribute = 'ftAa';
static const uint32 kMsgRemoveAttribute = 'ftAr';
static const uint32 kMsgMoveUpAttribute = 'ftAu';
static const uint32 kMsgMoveDownAttribute = 'ftAd';
static const uint32 kMsgNewType = 'ftNt';
static const uint32 kMsgDeleteType = 'ftDt';
static const uint32 kMsgTab = 'ftTb';

enum {
	kTabTypes = 0,
	kTabApps
};

static const char* kTabNames[] = { "types", "apps" };

using BAppearanceKit::BSegmentedControl;



// #pragma mark - how a type is kept for Revert


/*!	The parts of a type the page changes, read with BMimeType's own calls.
	A part the type does not have is left out of the message.
*/
static void
snapshot_type(BMimeType& type, BMessage& snapshot)
{
	snapshot.MakeEmpty();
	bool installed = type.IsInstalled();
	snapshot.AddBool("installed", installed);
	if (!installed)
		return;

	char text[B_MIME_TYPE_LENGTH];
	if (type.GetShortDescription(text) == B_OK && text[0] != '\0')
		snapshot.AddString("short", text);
	if (type.GetLongDescription(text) == B_OK && text[0] != '\0')
		snapshot.AddString("long", text);
	if (type.GetPreferredApp(text) == B_OK && text[0] != '\0')
		snapshot.AddString("preferred", text);

	BString rule;
	if (type.GetSnifferRule(&rule) == B_OK && rule.Length() > 0)
		snapshot.AddString("rule", rule);

	BMessage extensions;
	const char* extension;
	if (type.GetFileExtensions(&extensions) == B_OK) {
		for (int32 i = 0;
				extensions.FindString("extensions", i, &extension) == B_OK;
				i++) {
			snapshot.AddString("extension", extension);
		}
	}

	BMessage attributes;
	if (type.GetAttrInfo(&attributes) == B_OK && !attributes.IsEmpty())
		snapshot.AddMessage("attributes", &attributes);

	uint8* data = NULL;
	size_t size = 0;
	if (type.GetIcon(&data, &size) == B_OK && data != NULL) {
		snapshot.AddData("vector", B_RAW_TYPE, data, size);
		delete[] data;
		return;
	}

	// No vector icon: the old bitmaps, if the type has them.
	BBitmap large(BRect(0, 0, 31, 31), B_CMAP8);
	if (type.GetIcon(&large, B_LARGE_ICON) == B_OK) {
		snapshot.AddData("large", B_RAW_TYPE, large.Bits(),
			large.BitsLength());
	}
	BBitmap mini(BRect(0, 0, 15, 15), B_CMAP8);
	if (type.GetIcon(&mini, B_MINI_ICON) == B_OK)
		snapshot.AddData("mini", B_RAW_TYPE, mini.Bits(), mini.BitsLength());
}


static bool
same_string(const BMessage& a, const BMessage& b, const char* name)
{
	const char* first = a.GetString(name, NULL);
	const char* second = b.GetString(name, NULL);
	if (first == NULL || second == NULL)
		return first == second;
	return strcmp(first, second) == 0;
}


static bool
same_data(const BMessage& a, const BMessage& b, const char* name)
{
	const void* first = NULL;
	const void* second = NULL;
	ssize_t firstSize = 0;
	ssize_t secondSize = 0;
	bool hasFirst = a.FindData(name, B_ANY_TYPE, &first, &firstSize) == B_OK;
	bool hasSecond = b.FindData(name, B_ANY_TYPE, &second, &secondSize)
		== B_OK;
	if (!hasFirst || !hasSecond)
		return hasFirst == hasSecond;
	return firstSize == secondSize && memcmp(first, second, firstSize) == 0;
}


static bool
same_extensions(const BMessage& a, const BMessage& b)
{
	BStringList first;
	BStringList second;
	a.FindStrings("extension", &first);
	b.FindStrings("extension", &second);
	return first == second;
}


static bool
same_attributes(const BMessage& a, const BMessage& b)
{
	BMessage first;
	BMessage second;
	bool hasFirst = a.FindMessage("attributes", &first) == B_OK;
	bool hasSecond = b.FindMessage("attributes", &second) == B_OK;
	if (!hasFirst || !hasSecond)
		return hasFirst == hasSecond;

	BString firstData;
	BString secondData;
	ssize_t firstSize = first.FlattenedSize();
	ssize_t secondSize = second.FlattenedSize();
	if (firstSize != secondSize)
		return false;
	char* firstBuffer = firstData.LockBuffer(firstSize);
	char* secondBuffer = secondData.LockBuffer(secondSize);
	bool same = firstBuffer != NULL && secondBuffer != NULL
		&& first.Flatten(firstBuffer, firstSize) == B_OK
		&& second.Flatten(secondBuffer, secondSize) == B_OK
		&& memcmp(firstBuffer, secondBuffer, firstSize) == 0;
	firstData.UnlockBuffer(0);
	secondData.UnlockBuffer(0);
	return same;
}


static bool
same_snapshot(const BMessage& a, const BMessage& b)
{
	return a.GetBool("installed", false) == b.GetBool("installed", false)
		&& same_string(a, b, "short") && same_string(a, b, "long")
		&& same_string(a, b, "preferred") && same_string(a, b, "rule")
		&& same_extensions(a, b) && same_attributes(a, b)
		&& same_data(a, b, "vector") && same_data(a, b, "large")
		&& same_data(a, b, "mini");
}


static void
set_bitmap_icon(BMimeType& type, const BMessage& want, const char* name,
	icon_size size)
{
	const void* bits = NULL;
	ssize_t length = 0;
	if (want.FindData(name, B_RAW_TYPE, &bits, &length) != B_OK) {
		type.SetIcon((const BBitmap*)NULL, size);
		return;
	}
	BBitmap bitmap(BRect(0, 0, size - 1, size - 1), B_CMAP8);
	if (bitmap.InitCheck() != B_OK || length != static_cast<ssize_t>(bitmap.BitsLength()))
		return;
	memcpy(bitmap.Bits(), bits, length);
	type.SetIcon(&bitmap, size);
}


/*!	Writes back the parts of \a want that differ from the type as it is now,
	so a type the page only looked at gets no copy of the person's.
*/
static status_t
restore_type(const char* name, const BMessage& want)
{
	BMimeType type(name);
	status_t status = type.InitCheck();
	if (status != B_OK)
		return status;

	if (!want.GetBool("installed", false)) {
		// made on the page: it goes again
		return type.IsInstalled() ? type.Delete() : B_OK;
	}
	if (!type.IsInstalled()) {
		status = type.Install();
		if (status != B_OK)
			return status;
	}

	BMessage now;
	snapshot_type(type, now);

	if (!same_string(now, want, "short"))
		type.SetShortDescription(want.GetString("short", NULL));
	if (!same_string(now, want, "long"))
		type.SetLongDescription(want.GetString("long", NULL));
	if (!same_string(now, want, "preferred"))
		type.SetPreferredApp(want.GetString("preferred", NULL));
	if (!same_string(now, want, "rule"))
		type.SetSnifferRule(want.GetString("rule", NULL));

	if (!same_extensions(now, want)) {
		BStringList list;
		want.FindStrings("extension", &list);
		BMessage extensions;
		for (int32 i = 0; i < list.CountStrings(); i++)
			extensions.AddString("extensions", list.StringAt(i));
		type.SetFileExtensions(list.IsEmpty() ? NULL : &extensions);
	}

	if (!same_attributes(now, want)) {
		BMessage attributes;
		if (want.FindMessage("attributes", &attributes) == B_OK)
			type.SetAttrInfo(&attributes);
		else
			type.SetAttrInfo(NULL);
	}

	if (!same_data(now, want, "vector") || !same_data(now, want, "large")
		|| !same_data(now, want, "mini")) {
		const void* data = NULL;
		ssize_t size = 0;
		if (want.FindData("vector", B_RAW_TYPE, &data, &size) == B_OK)
			type.SetIcon((const uint8*)data, size);
		else {
			type.SetIcon((const uint8*)NULL, 0);
			set_bitmap_icon(type, want, "large", B_LARGE_ICON);
			set_bitmap_icon(type, want, "mini", B_MINI_ICON);
		}
	}
	return B_OK;
}


/*!	Whether the type has a file in the MIME database in \a which: the
	person's own (B_USER_SETTINGS_DIRECTORY) or one that comes with R5 or a
	package (the data directories), as the MIME database looks them up.
*/
//! Opens the file of \a type in the mime_db folder of \a which.
static bool
open_type_node(directory_which which, const char* type, BNode& node)
{
	BPath path;
	if (type == NULL || find_directory(which, &path) != B_OK)
		return false;
	BString name(path.Path());
	name << "/mime_db/" << BString(type).ToLower();
	return node.SetTo(name.String()) == B_OK;
}


//! Whether both files hold the same \a attribute, or neither has it.
static bool
same_attribute(BNode& a, BNode& b, const char* attribute)
{
	attr_info infoA;
	attr_info infoB;
	bool hasA = a.GetAttrInfo(attribute, &infoA) == B_OK;
	bool hasB = b.GetAttrInfo(attribute, &infoB) == B_OK;
	if (hasA != hasB)
		return false;
	if (!hasA)
		return true;
	if (infoA.type != infoB.type || infoA.size != infoB.size)
		return false;
	if (infoA.size == 0)
		return true;
	if (infoA.size > 1024 * 1024)
		return false;

	char* dataA = new(std::nothrow) char[infoA.size];
	char* dataB = new(std::nothrow) char[infoB.size];
	bool same = dataA != NULL && dataB != NULL
		&& a.ReadAttr(attribute, infoA.type, 0, dataA, infoA.size)
			== (ssize_t)infoA.size
		&& b.ReadAttr(attribute, infoB.type, 0, dataB, infoB.size)
			== (ssize_t)infoB.size
		&& memcmp(dataA, dataB, infoA.size) == 0;
	delete[] dataA;
	delete[] dataB;
	return same;
}


/*!	Whether the person's copy of \a type differs from the type as R5 or a
	package ships it, in a field this page shows. The registrar copies the
	whole shipped file into the person's mime_db on the first write to a type
	(DatabaseLocation::OpenWritableType), whatever field that write was for,
	so a copy alone does not mean the person changed what the page shows.
	False when the person has no copy or nothing ships the type (Defaults
	would delete it then).
*/
static bool
type_differs_from_shipped(const char* type)
{
	static const directory_which kShipped[] = {
		B_USER_NONPACKAGED_DATA_DIRECTORY,
		B_USER_DATA_DIRECTORY,
		B_SYSTEM_NONPACKAGED_DATA_DIRECTORY,
		B_SYSTEM_DATA_DIRECTORY
	};
	static const char* kFields[] = {
		"META:S:DESC", "META:L:DESC", "META:PREF_APP", "META:EXTENS",
		"META:ATTR_INFO", "META:SNIFF_RULE", "META:ICON", "META:M:STD_ICON",
		"META:L:STD_ICON"
	};

	BNode person;
	if (!open_type_node(B_USER_SETTINGS_DIRECTORY, type, person))
		return false;

	BNode shipped;
	bool found = false;
	for (size_t i = 0; i < B_COUNT_OF(kShipped) && !found; i++)
		found = open_type_node(kShipped[i], type, shipped);
	if (!found)
		return false;

	for (size_t i = 0; i < B_COUNT_OF(kFields); i++) {
		if (!same_attribute(person, shipped, kFields[i]))
			return true;
	}
	return false;
}


// #pragma mark - FileTypesView


class FileTypesModule;


class FileTypesView : public BGroupView {
public:
								FileTypesView(FileTypesModule* module);
	virtual						~FileTypesView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				SelectType(const char* type);
			const char*			CurrentType() const
									{ return fCurrentType.Type(); }
			float				LabelWidth() const;
			void				SetLabelWidth(float width);

private:
			void				_SetType(BMimeType* type,
									int32 forceUpdate = 0);
			void				_UpdateExtensions(BMimeType* type);
			void				_UpdatePreferredApps(BMimeType* type);
			void				_AdoptPreferredApplication(BMessage* message);
			void				_DeleteType();

			FileTypesModule*	fModule;
			BMimeType			fCurrentType;

			BAppearanceKit::BTextField* fSearch;
			FileTypeListView*	fTypeList;
			BStringView*		fTypeString;

			TypeIconView*		fIconView;
			BTextControl*		fNameControl;
			BTextControl*		fDescriptionControl;
			BStringView*		fExtensionLabel;
			ExtensionListView*	fExtensionList;
			BButton*			fAddExtension;
			BButton*			fRemoveExtension;
			BStringView*		fPreferredLabel;
			BMenuField*			fPreferredField;
			BButton*			fChooseButton;

			PaneSwitch*			fMoreSwitch;
			BGroupView*			fMoreGroup;
			BGridLayout*		fMainGrid;
			BGridLayout*		fMoreGrid;
			BTextControl*		fRuleControl;
			BStringView*		fAttributeLabel;
			AttributeListView*	fAttributeList;
			BButton*			fAddAttribute;
			BButton*			fRemoveAttribute;
			BButton*			fMoveUpAttribute;
			BButton*			fMoveDownAttribute;
			BButton*			fNewTypeButton;
			BButton*			fDeleteTypeButton;

			BWindow*			fNewTypeWindow;
			BFilePanel*			fFilePanel;
};


// #pragma mark - FileTypesPage


/*!	The page: "File types" and "Apps" (owner, 18 Dec 2026) on a
	BSegmentedControl over a card layout, as on the Keyboard page.
	"--tab types|apps" picks one; "--type <type>" goes to File types.
*/
class FileTypesPage : public BGroupView {
public:
								FileTypesPage(FileTypesView* types);

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_ShowTab(int32 index);

			BSegmentedControl*	fTabs;
			BCardLayout*		fCards;
			FileTypesView*		fTypes;
};


// #pragma mark - FileTypesModule


class FileTypesModule : public SettingsModule {
public:
								FileTypesModule();
	virtual						~FileTypesModule();

	virtual	const char*			Identifier() const { return "filetypes"; }
	virtual	const char*			Name() const
									{ return B_TRANSLATE("File types"); }
	virtual	const char*			Category() const { return "system"; }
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

			void				ClearView(FileTypesView* view);

			// The page chose a type: keep it as it is now, for Revert.
			void				TypeChosen(const char* type);
			// A type the page made with New type… (Revert removes it).
			void				TypeCreated(const char* type);
			// The MIME database says a type changed.
			void				TypeChanged(const char* type);

private:
			void				_Compare(const BString& type);
			void				_UpdateDefaults();
			void				_Notify();

			FileTypesView*		fView;
			SettingsContext*	fContext;
			std::map<BString, BMessage> fOpened;
			std::set<BString>	fChanged;
			BString				fChosen;
			bool				fCanDefaults;
};


// #pragma mark - FileTypesView


FileTypesView::FileTypesView(FileTypesModule* module)
	:
	BGroupView("filetypes", B_HORIZONTAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fNewTypeWindow(NULL),
	fFilePanel(NULL)
{
	float u = be_plain_font->Size() / 12.0f;

	// Left: the search field over the list, the type string under it.
	fSearch = new BAppearanceKit::BTextField("search");
	fSearch->SetCompact(true);
	fSearch->SetPlaceholder(B_TRANSLATE("Search file types"));
	fSearch->SetModificationMessage(new BMessage(kMsgTypeSearch));

	fTypeList = new FileTypeListView("typeview", NULL, true, false);
	fTypeList->SetSelectionMessage(new BMessage(kMsgTypeSelected));
	BScrollView* typeScroll = new BScrollView("type scroll", fTypeList,
		B_FRAME_EVENTS | B_WILL_DRAW, false, true);
	typeScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		B_SIZE_UNLIMITED));

	fTypeString = new BStringView("type string", "");
	fTypeString->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fTypeString->SetHighUIColor(B_PANEL_TEXT_COLOR, B_DISABLED_LABEL_TINT);
	fTypeString->SetTruncation(B_TRUNCATE_MIDDLE);

	// Right: the icon at the label column, the name beside it up to the
	// right edge; how to change the icon is the icon's tooltip.
	fIconView = new TypeIconView("icon");
	fIconView->SetToolTip(B_TRANSLATE("Drop an icon here to change it"));
	fNameControl = new BTextControl("name", NULL, "",
		new BMessage(kMsgNameEntered));
	fNameControl->TextView()->SetFontAndColor(r5_settings_bold_font());

	fDescriptionControl = new BTextControl("description",
		B_TRANSLATE("Description:"), "",
		new BMessage(kMsgDescriptionEntered));

	fExtensionLabel = new BStringView("extensions label",
		B_TRANSLATE("Extensions:"));
	fExtensionList = new ExtensionListView("extensions");
	fExtensionList->SetSelectionMessage(new BMessage(kMsgExtensionSelected));
	fExtensionList->SetInvocationMessage(new BMessage(kMsgExtensionInvoked));
	BScrollView* extensionScroll = new BScrollView("extension scroll",
		fExtensionList, B_FRAME_EVENTS | B_WILL_DRAW, false, true);
	extensionScroll->SetExplicitMinSize(BSize(roundf(u * 80.0f),
		B_SIZE_UNSET));
	extensionScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		roundf(u * 50.0f)));
	fAddExtension = new BButton("add extension",
		B_TRANSLATE("Add" B_UTF8_ELLIPSIS), new BMessage(kMsgAddExtension));
	fRemoveExtension = new BButton("remove extension",
		B_TRANSLATE("Remove"), new BMessage(kMsgRemoveExtension));

	fPreferredLabel = new BStringView("open with label",
		B_TRANSLATE("Open with:"));
	BPopUpMenu* preferredMenu = new BPopUpMenu("preferred");
	BMenuItem* none = new BMenuItem(B_TRANSLATE("None"),
		new BMessage(kMsgPreferredAppChosen));
	none->SetMarked(true);
	preferredMenu->AddItem(none);
	fPreferredField = new BMenuField("preferred", NULL, preferredMenu);
	// Its own minimum is its widest item ("Not installed (<signature>)"),
	// which pushed the right column past the page (run 10); the chosen
	// app's name is cut off instead.
	fPreferredField->SetExplicitMinSize(BSize(roundf(u * 120.0f),
		B_SIZE_UNSET));
	fChooseButton = new BButton("choose",
		B_TRANSLATE("Other app" B_UTF8_ELLIPSIS),
		new BMessage(kMsgChoosePreferredApp));

	// More, folded with Haiku's disclosure triangle, as on the Mouse page.
	fMoreSwitch = new PaneSwitch("more switch");
	fMoreSwitch->SetLabels(B_TRANSLATE(
			"Recognition rule, Tracker columns, and adding or deleting "
			"file types"),
		B_TRANSLATE("More"));
	fMoreSwitch->SetMessage(new BMessage(kMsgMoreSwitch));
	fMoreSwitch->SetExplicitAlignment(
		BAlignment(B_ALIGN_LEFT, B_ALIGN_VERTICAL_CENTER));

	// The view keeps Haiku's name "rule" (scripts find it by that name).
	fRuleControl = new BTextControl("rule", B_TRANSLATE("Recognition rule:"),
		"", new BMessage(kMsgRuleEntered));

	fAttributeLabel = new BStringView("attributes label",
		B_TRANSLATE("Columns in Tracker:"));
	fAttributeList = new AttributeListView("attributes");
	fAttributeList->SetSelectionMessage(new BMessage(kMsgAttributeSelected));
	fAttributeList->SetInvocationMessage(new BMessage(kMsgAttributeInvoked));
	BScrollView* attributeScroll = new BScrollView("attribute scroll",
		fAttributeList, B_FRAME_EVENTS | B_WILL_DRAW, false, true);
	// A list's minimum is its widest row; the column must not depend on it.
	attributeScroll->SetExplicitMinSize(BSize(roundf(u * 80.0f),
		B_SIZE_UNSET));
	attributeScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		roundf(u * 56.0f)));
	fAddAttribute = new BButton("add attribute",
		B_TRANSLATE("Add" B_UTF8_ELLIPSIS), new BMessage(kMsgAddAttribute));
	fRemoveAttribute = new BButton("remove attribute", B_TRANSLATE("Remove"),
		new BMessage(kMsgRemoveAttribute));
	fMoveUpAttribute = new BButton("move up attribute",
		B_TRANSLATE("Move up"), new BMessage(kMsgMoveUpAttribute));
	fMoveDownAttribute = new BButton("move down attribute",
		B_TRANSLATE("Move down"), new BMessage(kMsgMoveDownAttribute));

	fNewTypeButton = new BButton("new type",
		B_TRANSLATE("New file type" B_UTF8_ELLIPSIS), new BMessage(kMsgNewType));
	fDeleteTypeButton = new BButton("delete type",
		B_TRANSLATE("Delete file type"), new BMessage(kMsgDeleteType));

	BButton* buttons[] = { fAddExtension, fRemoveExtension, fAddAttribute,
		fRemoveAttribute, fMoveUpAttribute, fMoveDownAttribute };
	for (size_t i = 0; i < B_COUNT_OF(buttons); i++)
		buttons[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fMoreGroup = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(fMoreGroup)
		.AddGrid(B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
			.GetLayout(&fMoreGrid)
			.Add(fRuleControl->CreateLabelLayoutItem(), 0, 0)
			.Add(fRuleControl->CreateTextViewLayoutItem(), 1, 0, 2)
			.Add(fAttributeLabel, 0, 1)
			.Add(attributeScroll, 1, 1)
			.AddGrid(B_USE_SMALL_SPACING, B_USE_SMALL_SPACING, 2, 1)
				.Add(fAddAttribute, 0, 0)
				.Add(fRemoveAttribute, 1, 0)
				.Add(fMoveUpAttribute, 0, 1)
				.Add(fMoveDownAttribute, 1, 1)
				.End()
			.SetColumnWeight(1, 1.0f)
			.End()
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.Add(fNewTypeButton)
			.Add(fDeleteTypeButton)
			.AddGlue()
			.End();
	fAttributeLabel->SetExplicitAlignment(
		BAlignment(B_ALIGN_LEFT, B_ALIGN_TOP));
	fMoreGroup->Hide();

	// The search, the list and the type string fill one column, so they
	// share one left edge and one width; file_types_add_columns() gives it
	// the same width as the list column on the Apps tab.
	BGroupView* leftColumn = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(leftColumn)
		.Add(fSearch)
		.Add(typeScroll, 1.0f)
		.Add(fTypeString);

	fExtensionLabel->SetExplicitAlignment(
		BAlignment(B_ALIGN_LEFT, B_ALIGN_TOP));

	// Small spacing between the rows, so the page fits its area with More
	// unfolded too (run 9 needed a page scrollbar).
	BGroupView* rightColumn = new BGroupView(B_VERTICAL,
		B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(rightColumn)
		.AddGroup(B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.Add(fIconView, 0.0f)
			.Add(fNameControl, 1.0f)
			.End()
		.AddGrid(B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
			.GetLayout(&fMainGrid)
			.Add(fDescriptionControl->CreateLabelLayoutItem(), 0, 0)
			.Add(fDescriptionControl->CreateTextViewLayoutItem(), 1, 0, 2)
			.Add(fExtensionLabel, 0, 1)
			.Add(extensionScroll, 1, 1)
			.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING, 2, 1)
				.Add(fAddExtension)
				.Add(fRemoveExtension)
				.End()
			.Add(fPreferredLabel, 0, 2)
			.Add(fPreferredField, 1, 2)
			.Add(fChooseButton, 2, 2)
			.SetColumnWeight(1, 1.0f)
			.End()
		.Add(fMoreSwitch)
		.Add(fMoreGroup)
		.AddGlue();

	file_types_add_columns(this, leftColumn, rightColumn);

	_SetType(NULL);
}


float
FileTypesView::LabelWidth() const
{
	const char* labels[] = { fDescriptionControl->Label(),
		fExtensionLabel->Text(), fPreferredLabel->Text(),
		fRuleControl->Label(), fAttributeLabel->Text() };
	float width = 0;
	for (size_t i = 0; i < B_COUNT_OF(labels); i++) {
		if (labels[i] != NULL)
			width = std::max(width, ceilf(be_plain_font->StringWidth(labels[i])));
	}
	return width;
}


void
FileTypesView::SetLabelWidth(float width)
{
	// The grid of the type and the grid under More share one label column,
	// so every field starts at one x; the icon starts at that column too.
	// The column is as wide as the widest label of both tabs and takes no
	// extra space.
	BGridLayout* grids[] = { fMainGrid, fMoreGrid };
	for (size_t i = 0; i < B_COUNT_OF(grids); i++) {
		grids[i]->SetColumnWeight(0, 0.0f);
		grids[i]->SetMinColumnWidth(0, width);
	}
}


FileTypesView::~FileTypesView()
{
	delete fFilePanel;
	// The extension list does not delete its items: take them all out
	// without a selection message, then delete them.
	BList items;
	for (int32 i = 0; i < fExtensionList->CountItems(); i++)
		items.AddItem(fExtensionList->ItemAt(i));
	fExtensionList->MakeEmpty();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete static_cast<BListItem*>(items.ItemAt(i));
	if (fModule != NULL)
		fModule->ClearView(this);
}


void
FileTypesView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();

	fSearch->SetTarget(this);
	fTypeList->SetTarget(this);
	fNameControl->SetTarget(this);
	fDescriptionControl->SetTarget(this);
	fExtensionList->SetTarget(this);
	fAddExtension->SetTarget(this);
	fRemoveExtension->SetTarget(this);
	fPreferredField->Menu()->SetTargetForItems(this);
	fChooseButton->SetTarget(this);
	fMoreSwitch->SetTarget(this);
	fRuleControl->SetTarget(this);
	fAttributeList->SetTarget(this);
	fAddAttribute->SetTarget(this);
	fRemoveAttribute->SetTarget(this);
	fMoveUpAttribute->SetTarget(this);
	fMoveDownAttribute->SetTarget(this);
	fNewTypeButton->SetTarget(this);
	fDeleteTypeButton->SetTarget(this);

	BMimeType::StartWatching(BMessenger(this));
}


void
FileTypesView::DetachedFromWindow()
{
	BMimeType::StopWatching(BMessenger(this));
	BGroupView::DetachedFromWindow();
}


void
FileTypesView::SelectType(const char* type)
{
	if (type == NULL || type[0] == '\0')
		return;
	// A type asked for by name is found also when the search hides it.
	if (fTypeList->Filter()[0] != '\0') {
		fSearch->SetText("");
		fTypeList->SetFilter("");
	}
	fTypeList->SelectType(type);
}


void
FileTypesView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTypeSearch:
			fTypeList->SetFilter(fSearch->Text());
			break;

		case kMsgTypeSelected:
		{
			FileTypeItem* item = dynamic_cast<FileTypeItem*>(
				fTypeList->ItemAt(fTypeList->CurrentSelection()));
			if (item != NULL) {
				BMimeType type(item->Type());
				_SetType(&type);
			} else
				_SetType(NULL);
			break;
		}

		case kMsgNameEntered:
			if (fCurrentType.Type() != NULL)
				fCurrentType.SetShortDescription(fNameControl->Text());
			break;

		case kMsgDescriptionEntered:
			if (fCurrentType.Type() != NULL)
				fCurrentType.SetLongDescription(fDescriptionControl->Text());
			break;

		// Extensions (FileTypesWindow's "File recognition")

		case kMsgExtensionSelected:
			fRemoveExtension->SetEnabled(fCurrentType.Type() != NULL
				&& fExtensionList->CurrentSelection() >= 0);
			break;

		case kMsgExtensionInvoked:
		{
			BStringItem* item = dynamic_cast<BStringItem*>(
				fExtensionList->ItemAt(fExtensionList->CurrentSelection()));
			if (item == NULL || fCurrentType.Type() == NULL)
				break;
			BWindow* window = new ExtensionWindow(this, Window(),
				fCurrentType, item->Text());
			window->Show();
			break;
		}

		case kMsgAddExtension:
		{
			if (fCurrentType.Type() == NULL)
				break;
			BWindow* window = new ExtensionWindow(this, Window(),
				fCurrentType, NULL);
			window->Show();
			break;
		}

		case kMsgRemoveExtension:
		{
			int32 index = fExtensionList->CurrentSelection();
			if (index < 0 || fCurrentType.Type() == NULL)
				break;
			BMessage extensions;
			if (fCurrentType.GetFileExtensions(&extensions) == B_OK) {
				extensions.RemoveData("extensions", index);
				fCurrentType.SetFileExtensions(&extensions);
			}
			break;
		}

		// Open with (FileTypesWindow's "Preferred application")

		case kMsgPreferredAppChosen:
		{
			if (fCurrentType.Type() == NULL)
				break;
			const char* signature;
			if (message->FindString("signature", &signature) != B_OK)
				signature = NULL;
			fCurrentType.SetPreferredApp(signature);
			break;
		}

		case kMsgChoosePreferredApp:
		{
			if (fCurrentType.Type() == NULL)
				break;
			if (fFilePanel == NULL) {
				BMessenger target(this);
				fFilePanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
					B_FILE_NODE, false, new BMessage(kMsgPreferredAppOpened));
			}
			BString title(B_TRANSLATE("Choose the app that opens %type%"));
			BString name(fNameControl->Text());
			if (name.Length() == 0)
				name = fCurrentType.Type();
			title.ReplaceFirst("%type%", name);
			fFilePanel->Window()->SetTitle(title.String());
			fFilePanel->Show();
			break;
		}

		case kMsgPreferredAppOpened:
			_AdoptPreferredApplication(message);
			break;

		// More

		case kMsgMoreSwitch:
			if (fMoreSwitch->Value() == B_CONTROL_ON) {
				if (fMoreGroup->IsHidden(fMoreGroup))
					fMoreGroup->Show();
			} else if (!fMoreGroup->IsHidden(fMoreGroup))
				fMoreGroup->Hide();
			break;

		case kMsgRuleEntered:
		{
			if (fCurrentType.Type() == NULL)
				break;
			// An empty rule removes the recognition rule of the type
			// (Haiku ticket 9539, R5 #939); it is not a rule to check.
			if (fRuleControl->Text()[0] == '\0') {
				fCurrentType.SetSnifferRule(NULL);
				break;
			}
			BString parseError;
			if (BMimeType::CheckSnifferRule(fRuleControl->Text(),
					&parseError) != B_OK) {
				parseError.Prepend(
					B_TRANSLATE("This recognition rule isn't valid:\n\n"));
				error_alert(parseError.String());
			} else
				fCurrentType.SetSnifferRule(fRuleControl->Text());
			break;
		}

		case kMsgAttributeSelected:
		{
			int32 index = fAttributeList->CurrentSelection();
			bool chosen = fCurrentType.Type() != NULL && index >= 0;
			fRemoveAttribute->SetEnabled(chosen);
			fMoveUpAttribute->SetEnabled(chosen && index > 0);
			fMoveDownAttribute->SetEnabled(chosen
				&& index < fAttributeList->CountItems() - 1);
			break;
		}

		case kMsgAttributeInvoked:
		{
			AttributeItem* item = dynamic_cast<AttributeItem*>(
				fAttributeList->ItemAt(fAttributeList->CurrentSelection()));
			if (item == NULL || fCurrentType.Type() == NULL)
				break;
			BWindow* window = new AttributeWindow(this, Window(),
				fCurrentType, item);
			window->Show();
			break;
		}

		case kMsgAddAttribute:
		{
			if (fCurrentType.Type() == NULL)
				break;
			BWindow* window = new AttributeWindow(this, Window(),
				fCurrentType, NULL);
			window->Show();
			break;
		}

		case kMsgRemoveAttribute:
		{
			int32 index = fAttributeList->CurrentSelection();
			if (index >= 0 && fCurrentType.Type() != NULL)
				remove_attribute(fCurrentType, index);
			break;
		}

		case kMsgMoveUpAttribute:
		{
			int32 index = fAttributeList->CurrentSelection();
			if (index >= 1 && fCurrentType.Type() != NULL)
				move_up_attribute(fCurrentType, index);
			break;
		}

		case kMsgMoveDownAttribute:
		{
			int32 index = fAttributeList->CurrentSelection();
			if (index >= 0 && index < fAttributeList->CountItems() - 1
				&& fCurrentType.Type() != NULL) {
				move_up_attribute(fCurrentType, index + 1);
			}
			break;
		}

		case kMsgNewType:
			if (fNewTypeWindow == NULL) {
				fNewTypeWindow = new NewFileTypeWindow(this, Window(),
					fCurrentType.Type());
				fNewTypeWindow->Show();
			} else
				fNewTypeWindow->Activate();
			break;

		case kMsgNewTypeWindowClosed:
			fNewTypeWindow = NULL;
			break;

		case kMsgSelectNewType:
		{
			// NewFileTypeWindow installed this type.
			const char* type;
			if (message->FindString("type", &type) == B_OK) {
				fModule->TypeCreated(type);
				if (fTypeList->Filter()[0] != '\0') {
					fSearch->SetText("");
					fTypeList->SetFilter("");
				}
				fTypeList->SelectNewType(type);
			}
			break;
		}

		case kMsgDeleteType:
			_DeleteType();
			break;

		case B_META_MIME_CHANGED:
		{
			const char* type;
			int32 which;
			if (message->FindString("be:type", &type) != B_OK
				|| message->FindInt32("be:which", &which) != B_OK)
				break;

			fModule->TypeChanged(type);

			if (fCurrentType.Type() == NULL)
				break;

			if (strcasecmp(fCurrentType.Type(), type) == 0) {
				if (which != B_MIME_TYPE_DELETED)
					_SetType(&fCurrentType, which);
				else if (fCurrentType.IsInstalled()) {
					// Defaults removed the person's copy: the type as R5
					// ships it shows again.
					_SetType(&fCurrentType, B_EVERYTHING_CHANGED);
				} else
					_SetType(NULL);
			} else if (which == B_MIME_TYPE_DELETED
				|| which == B_SUPPORTED_TYPES_CHANGED
				|| which == B_PREFERRED_APP_CHANGED) {
				// this change could still affect our current type
				_UpdatePreferredApps(&fCurrentType);
			}
			break;
		}

		default:
			BGroupView::MessageReceived(message);
	}
}


/*!	FileTypesWindow::_SetType(): fills the right side with \a type, or
	empties and grays it for NULL. \a forceUpdate names the parts that
	changed (B_META_MIME_CHANGED's "be:which").
*/
void
FileTypesView::_SetType(BMimeType* type, int32 forceUpdate)
{
	bool enabled = type != NULL;

	if (type != NULL) {
		if (fCurrentType == *type) {
			if (!forceUpdate)
				return;
		} else
			forceUpdate = B_EVERYTHING_CHANGED;

		if (&fCurrentType != type)
			fCurrentType.SetTo(type->Type());

		fTypeString->SetText(type->Type());

		char description[B_MIME_TYPE_LENGTH];
		if ((forceUpdate & B_SHORT_DESCRIPTION_CHANGED) != 0) {
			if (type->GetShortDescription(description) != B_OK)
				description[0] = '\0';
			fNameControl->SetText(description);
		}
		if ((forceUpdate & B_LONG_DESCRIPTION_CHANGED) != 0) {
			if (type->GetLongDescription(description) != B_OK)
				description[0] = '\0';
			fDescriptionControl->SetText(description);
		}
		if ((forceUpdate & B_SNIFFER_RULE_CHANGED) != 0) {
			BString rule;
			if (type->GetSnifferRule(&rule) != B_OK)
				rule = "";
			fRuleControl->SetText(rule.String());
		}

		fExtensionList->SetType(&fCurrentType);
	} else {
		fCurrentType.Unset();
		fTypeString->SetText(NULL);
		fNameControl->SetText(NULL);
		fDescriptionControl->SetText(NULL);
		fRuleControl->SetText(NULL);
		fPreferredField->Menu()->ItemAt(0)->SetMarked(true);
		fExtensionList->SetType(NULL);
		fAttributeList->SetTo(NULL);
		forceUpdate = B_EVERYTHING_CHANGED;
	}

	if ((forceUpdate & B_FILE_EXTENSIONS_CHANGED) != 0)
		_UpdateExtensions(type);
	if ((forceUpdate & B_PREFERRED_APP_CHANGED) != 0)
		_UpdatePreferredApps(type);
	if ((forceUpdate & (B_ICON_CHANGED | B_PREFERRED_APP_CHANGED)) != 0) {
		if (type != NULL)
			fIconView->SetTo(*type);
		else
			fIconView->Unset();
	}
	if ((forceUpdate & B_ATTR_INFO_CHANGED) != 0)
		fAttributeList->SetTo(type);

	fIconView->SetEnabled(enabled);
	fNameControl->SetEnabled(enabled);
	// Without a type the name is not shown (an empty name field at the top
	// looked like something to fill in).
	if (enabled && fNameControl->IsHidden(fNameControl))
		fNameControl->Show();
	else if (!enabled && !fNameControl->IsHidden(fNameControl))
		fNameControl->Hide();
	fDescriptionControl->SetEnabled(enabled);
	fPreferredField->SetEnabled(enabled);
	fChooseButton->SetEnabled(enabled);
	fExtensionLabel->SetHighUIColor(B_PANEL_TEXT_COLOR,
		enabled ? B_NO_TINT : B_DISABLED_LABEL_TINT);
	fAddExtension->SetEnabled(enabled);
	fRemoveExtension->SetEnabled(false);
	fRuleControl->SetEnabled(enabled);
	fAddAttribute->SetEnabled(enabled);
	fRemoveAttribute->SetEnabled(false);
	fMoveUpAttribute->SetEnabled(false);
	fMoveDownAttribute->SetEnabled(false);
	fDeleteTypeButton->SetEnabled(enabled);

	fModule->TypeChosen(fCurrentType.Type());
}


void
FileTypesView::_UpdateExtensions(BMimeType* type)
{
	for (int32 i = fExtensionList->CountItems(); i-- > 0;)
		delete fExtensionList->ItemAt(i);
	fExtensionList->MakeEmpty();

	if (type == NULL)
		return;

	BMessage extensions;
	if (type->GetFileExtensions(&extensions) != B_OK)
		return;

	const char* extension;
	for (int32 i = 0; extensions.FindString("extensions", i, &extension)
			== B_OK; i++) {
		BString dotExtension(".");
		dotExtension << extension;
		fExtensionList->AddItem(new BStringItem(dotExtension.String()));
	}
}


void
FileTypesView::_UpdatePreferredApps(BMimeType* type)
{
	update_preferred_app_menu(fPreferredField->Menu(), type,
		kMsgPreferredAppChosen);

	// Haiku's menu shows the bare signature when the app's type has no
	// name. Show the app's file name instead, and say so when no app has
	// that signature (a type can name an app that is not installed).
	BMenu* menu = fPreferredField->Menu();
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		const char* signature;
		if (item == NULL || item->Message() == NULL
			|| item->Message()->FindString("signature", &signature) != B_OK
			|| strcmp(item->Label(), signature) != 0) {
			continue;
		}
		entry_ref ref;
		BString label;
		if (be_roster->FindApp(signature, &ref) == B_OK)
			label = ref.name;
		else {
			label = B_TRANSLATE("Not installed (%signature%)");
			label.ReplaceFirst("%signature%", signature);
		}
		item->SetLabel(label.String());
	}
	// Marking again puts the new label into the menu field.
	BMenuItem* marked = menu->FindMarked();
	if (marked != NULL)
		marked->SetMarked(true);
	// The menu's items are new: they report to the page, not the window.
	fPreferredField->Menu()->SetTargetForItems(this);
}


void
FileTypesView::_AdoptPreferredApplication(BMessage* message)
{
	if (fCurrentType.Type() == NULL)
		return;

	BString preferred;
	if (retrieve_preferred_app(message, false, fCurrentType.Type(), preferred)
			!= B_OK) {
		return;
	}

	status_t status = fCurrentType.SetPreferredApp(preferred.String());
	if (status != B_OK) {
		error_alert(B_TRANSLATE("Couldn't change the app for this file type."),
			status);
	}
}


//! FileTypesWindow's "Remove", with its alerts.
void
FileTypesView::_DeleteType()
{
	if (fCurrentType.Type() == NULL)
		return;

	// The name the list shows: the readable group name, or the type's
	// description; the type string when there is none.
	BString name;
	FileTypeItem* item = dynamic_cast<FileTypeItem*>(
		fTypeList->ItemAt(fTypeList->CurrentSelection()));
	if (item != NULL)
		name = item->Description();
	if (name.Length() == 0)
		name = fCurrentType.Type();

	// One clear question, no Shift key (owner, 18 Dec 2026).
	BString text;
	alert_type type;
	if (fCurrentType.IsSupertypeOnly()) {
		text = B_TRANSLATE("Delete the group \"%name%\" and all its file "
			"types?\n\nThis can't be undone, not even with Revert.");
		type = B_STOP_ALERT;
	} else {
		text = B_TRANSLATE("Delete \"%name%\"?\n\nYou can undo this with "
			"Revert until you close Settings.");
		type = B_WARNING_ALERT;
	}
	text.ReplaceAll("%name%", name.String());
	BAlert* alert = new BAlert(B_TRANSLATE("File types"), text.String(),
		B_TRANSLATE("Delete"), B_TRANSLATE("Cancel"), NULL,
		B_WIDTH_AS_USUAL, type);
	alert->SetShortcut(1, B_ESCAPE);
	if (alert->Go() != 0)
		return;

	status_t status = fCurrentType.Delete();
	if (status != B_OK)
		error_alert(B_TRANSLATE("Couldn't delete this file type."), status);
}


// #pragma mark - FileTypesPage


FileTypesPage::FileTypesPage(FileTypesView* types)
	:
	BGroupView("filetypes page", B_VERTICAL, B_USE_DEFAULT_SPACING),
	fTypes(types)
{
	fTabs = new BSegmentedControl("tabs", new BMessage(kMsgTab));
	fTabs->SetFont(r5_settings_plain_font());
	fTabs->SetChosenFont(r5_settings_bold_font());
	fTabs->AddSegment(B_TRANSLATE("File types"));
	fTabs->AddSegment(B_TRANSLATE("Apps"));
	fTabs->SetEqualWidths(true);
	fTabs->SetValue(kTabTypes);

	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	cards->SetViewColor(B_TRANSPARENT_COLOR);
	fCards->AddView(fTypes);
	AppTypesView* apps = new AppTypesView();
	fCards->AddView(apps);
	// One label column on both tabs.
	float labelWidth = std::max(fTypes->LabelWidth(), apps->LabelWidth());
	fTypes->SetLabelWidth(labelWidth);
	apps->SetLabelWidth(labelWidth);
	fCards->SetVisibleItem(kTabTypes);

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_SMALL_SPACING)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fTabs)
			.AddGlue()
			.End()
		.Add(cards);
}


void
FileTypesPage::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fTabs->SetTarget(this);
}


void
FileTypesPage::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTab:
			_ShowTab(fTabs->Value());
			break;

		case kMsgPageArguments:
		{
			// "--tab types|apps"; "--type <type>" is for File types.
			BStringList arguments;
			message->FindStrings("args", &arguments);
			for (int32 i = 0; i + 1 < arguments.CountStrings(); i++) {
				if (arguments.StringAt(i) == "--tab") {
					for (int32 tab = 0; tab < (int32)B_COUNT_OF(kTabNames);
							tab++) {
						if (arguments.StringAt(i + 1) == kTabNames[tab])
							_ShowTab(tab);
					}
				} else if (arguments.StringAt(i) == "--type") {
					_ShowTab(kTabTypes);
					fTypes->SelectType(arguments.StringAt(i + 1).String());
				}
			}
			break;
		}

		default:
			BGroupView::MessageReceived(message);
	}
}


void
FileTypesPage::_ShowTab(int32 index)
{
	if (index < kTabTypes || index > kTabApps)
		return;
	fTabs->SetValue(index);
	fCards->SetVisibleItem(index);
}


// #pragma mark - FileTypesModule


FileTypesModule::FileTypesModule()
	:
	fView(NULL),
	fContext(NULL),
	fCanDefaults(false)
{
}


FileTypesModule::~FileTypesModule()
{
}


const char*
FileTypesModule::Description() const
{
	return B_TRANSLATE_COMMENT("Icons, extensions and apps for each file type",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
}


const char*
FileTypesModule::Keywords() const
{
	return B_TRANSLATE_COMMENT(
		"file types mime extension open with preferred application icon "
		"recognition rule attributes filetypes",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
FileTypesModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	fView = new FileTypesView(this);
	return new FileTypesPage(fView);
}


void
FileTypesModule::ClearView(FileTypesView* view)
{
	if (fView == view)
		fView = NULL;
}


status_t
FileTypesModule::LoadSettings(SettingsContext* context)
{
	// The MIME database is the setting; nothing to read here.
	fContext = context;
	return B_OK;
}


status_t
FileTypesModule::SaveSettings(SettingsContext* context)
{
	// Every change is in the MIME database already.
	fContext = context;
	return B_OK;
}


void
FileTypesModule::TypeChosen(const char* type)
{
	fChosen = type != NULL ? type : "";
	// MIME types are the same in any case; the keys are lower case.
	BString key(fChosen);
	key.ToLower();
	if (type != NULL && fOpened.find(key) == fOpened.end()) {
		BMimeType mime(type);
		BMessage snapshot;
		snapshot_type(mime, snapshot);
		fOpened[key] = snapshot;
	}
	_UpdateDefaults();
	_Notify();
}


void
FileTypesModule::TypeCreated(const char* type)
{
	BString name(type);
	name.ToLower();
	if (fOpened.find(name) == fOpened.end()) {
		BMessage snapshot;
		snapshot.AddBool("installed", false);
		fOpened[name] = snapshot;
	}
	_Compare(name);
	_Notify();
}


void
FileTypesModule::TypeChanged(const char* type)
{
	// The notices come after the change, also after Revert's own writes:
	// a type counts as changed while it differs from how it was opened.
	BString name(type);
	name.ToLower();
	_Compare(name);
	if (name.ICompare(fChosen) == 0)
		_UpdateDefaults();
	_Notify();
}


void
FileTypesModule::_Compare(const BString& type)
{
	std::map<BString, BMessage>::iterator found = fOpened.find(type);
	if (found == fOpened.end())
		return;
	BMimeType mime(type.String());
	BMessage now;
	snapshot_type(mime, now);
	if (same_snapshot(now, found->second))
		fChanged.erase(type);
	else
		fChanged.insert(type);
}


void
FileTypesModule::_UpdateDefaults()
{
	BMimeType type(fChosen.String());
	fCanDefaults = fChosen.Length() > 0 && !type.IsSupertypeOnly()
		&& type_differs_from_shipped(fChosen.String());
}


void
FileTypesModule::_Notify()
{
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


status_t
FileTypesModule::RevertSettings(SettingsContext* context)
{
	fContext = context;
	status_t result = B_OK;
	std::set<BString> changed = fChanged;
	std::set<BString>::iterator it;
	for (it = changed.begin(); it != changed.end(); ++it) {
		std::map<BString, BMessage>::iterator found = fOpened.find(*it);
		if (found == fOpened.end())
			continue;
		status_t status = restore_type(it->String(), found->second);
		if (status != B_OK)
			result = status;
		_Compare(*it);
	}
	_UpdateDefaults();
	_Notify();
	return result;
}


bool
FileTypesModule::IsModified() const
{
	return !fChanged.empty();
}


bool
FileTypesModule::CanApplyDefaults() const
{
	return fCanDefaults;
}


status_t
FileTypesModule::ApplyDefaults(SettingsContext* context)
{
	fContext = context;
	if (!fCanDefaults)
		return B_OK;
	// The person's copy of the chosen type goes; the MIME database then
	// finds the type as R5 (or a package) ships it.
	BMimeType type(fChosen.String());
	status_t status = type.Delete();
	_UpdateDefaults();
	_Notify();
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
	return new FileTypesModule();
}


}
