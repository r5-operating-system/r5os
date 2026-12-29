/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 * Tracker page (owner, 13 Dec 2026, #4984). Holds what Tracker's own
 * preferences window holds, plus "Show file name extensions". Messages the
 * running Tracker (kTrackerSettingsMessage in TrackerDefaults.h); Tracker
 * tells its windows and writes its own settings file. Disk mount and
 * Network shares are Tracker's own panels from libtracker, which talk to
 * the mount server.
 */



#include <ColorPicker.h>
#include <R5UI.h>
#include <SegmentedControl.h>

#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <Box.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <CardLayout.h>
#include <ControlLook.h>
#include <GroupView.h>
#include <LayoutItem.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <Message.h>
#include <Messenger.h>
#include <PopUpMenu.h>
#include <RadioButton.h>
#include <SpaceLayoutItem.h>
#include <String.h>
#include <StringList.h>
#include <StringView.h>
#include <Window.h>

#include <string.h>
#include <syslog.h>

// Tracker's defaults and message codes, and its two mount server panels
// (src/kits/tracker, in libtracker)
#include "NetworkSharesSettings.h"
#include "SettingsViews.h"
#include "TrackerDefaults.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Tracker"


static const char* kModuleId = "tracker";
static const char* kTrackerSignature = "application/x-vnd.Be-TRAK";

static const uint32 kMsgChanged = 'r5tC';
static const uint32 kMsgColorChanged = 'r5tK';
static const uint32 kMsgPickColor = 'r5tP';
static const uint32 kMsgRefresh = 'r5tR';
static const uint32 kMsgTab = 'r5tT';
static const uint32 kMsgMountChanged = 'r5tM';


using BAppearanceKit::BColorPicker;
using BAppearanceKit::BSegmentedControl;


// The values of Tracker's settings file this page shows, by their names
// there (TrackerSettings.cpp). The order is the index into
// TrackerChoices::values.
enum {
	kShowDisksIcon = 0,
	kMountVolumesOntoDesktop,
	kMountSharedVolumesOntoDesktop,
	kShowFullPathInTitleBar,
	kSingleWindowBrowse,
	kShowNavigator,
	kTransparentSelection,
	kSortFolderNamesFirst,
	kHideDotFiles,
	kTypeAheadFiltering,
	kGenerateImageThumbnails,
	kShowFolderSizes,
	kAlignToGrid,
	kAutoArrange,
	kShowFileExtensions,
	kShowVolumeSpaceBar,
	kBoolCount
};


static const char* kBoolNames[kBoolCount] = {
	"ShowDisksIcon",
	"MountVolumesOntoDesktop",
	"MountSharedVolumesOntoDesktop",
	"ShowFullPathInTitleBar",
	"SingleWindowBrowse",
	"ShowNavigator",
	"TransparentSelection",
	"SortFolderNamesFirst",
	"HideDotFiles",
	"TypeAheadFiltering",
	"GenerateImageThumbnails",
	"ShowFolderSizes",
	"AlignToGrid",
	"AutoArrange",
	"ShowFileExtensions",
	"ShowVolumeSpaceBar"
};


static const bool kBoolDefaults[kBoolCount] = {
	kDefaultShowDisksIcon,
	kDefaultMountVolumesOntoDesktop,
	kDefaultMountSharedVolumesOntoDesktop,
	kDefaultShowFullPathInTitleBar,
	kDefaultSingleWindowBrowse,
	kDefaultShowNavigator,
	kDefaultTransparentSelection,
	kDefaultSortFolderNamesFirst,
	kDefaultHideDotFiles,
	kDefaultTypeAheadFiltering,
	kDefaultGenerateImageThumbnails,
	kDefaultShowFolderSizes,
	kDefaultAlignToGrid,
	kDefaultAutoArrange,
	kDefaultShowFileExtensions,
	kDefaultShowVolumeSpaceBar
};


enum {
	kUsedSpaceColor = 0,
	kFreeSpaceColor,
	kWarningSpaceColor,
	kColorCount
};


static const char* kColorNames[kColorCount] = {
	"UsedSpaceColor",
	"FreeSpaceColor",
	"WarningSpaceColor"
};


// The tabs, and the names "--tab" takes (Tracker's menus open the page on
// Disk mount and Network shares this way).
enum {
	kTabWindows = 0,
	kTabDesktop,
	kTabVolumeIcons,
	kTabDiskMount,
	kTabNetworkShares
};


static const char* kTabNames[] = {
	"windows",
	"desktop",
	"volume-icons",
	"disk-mount",
	"network-shares"
};


struct TrackerChoices {
	bool		values[kBoolCount];
	int32		rowHeight;
		// kListRowsCompact to kListRowsSpacious, the index of the segment
	rgb_color	colors[kColorCount];
};


static bool
same_color(rgb_color a, rgb_color b)
{
	return a.red == b.red && a.green == b.green && a.blue == b.blue;
}


static bool
choices_equal(const TrackerChoices& a, const TrackerChoices& b)
{
	for (int32 i = 0; i < kBoolCount; i++) {
		if (a.values[i] != b.values[i])
			return false;
	}
	for (int32 i = 0; i < kColorCount; i++) {
		if (!same_color(a.colors[i], b.colors[i]))
			return false;
	}
	return a.rowHeight == b.rowHeight;
}


static TrackerChoices
default_choices()
{
	TrackerChoices choices;
	for (int32 i = 0; i < kBoolCount; i++)
		choices.values[i] = kBoolDefaults[i];
	choices.rowHeight = kDefaultListRowHeight;
	choices.colors[kUsedSpaceColor] = kDefaultUsedSpaceColor;
	choices.colors[kFreeSpaceColor] = kDefaultFreeSpaceColor;
	choices.colors[kWarningSpaceColor] = kDefaultWarningSpaceColor;
	return choices;
}


// Asks the running Tracker. Without an answer the choices stay as they are.
static status_t
ask_tracker(TrackerChoices& choices)
{
	BMessenger tracker(kTrackerSignature);
	if (!tracker.IsValid())
		return B_NAME_NOT_FOUND;

	BMessage query(kTrackerSettingsMessage);
	BMessage answer;
	status_t status = tracker.SendMessage(&query, &answer, 1000000, 1000000);
	if (status != B_OK)
		return status;
	if (answer.what != B_REPLY)
		return B_BAD_REPLY;

	for (int32 i = 0; i < kBoolCount; i++)
		choices.values[i] = answer.GetBool(kBoolNames[i], choices.values[i]);
	for (int32 i = 0; i < kColorCount; i++) {
		choices.colors[i] = answer.GetColor(kColorNames[i],
			choices.colors[i]);
	}
	choices.rowHeight = answer.GetInt32("ListRowHeight", choices.rowHeight);
	return B_OK;
}


class TrackerModule;


// Tracker's disk mount panel tells its window, not its parent, that it
// changed something (kSettingsContentsModified, SettingsViews.h). This
// filter on the Settings window hands that to the page, so Revert follows.
class MountChangedFilter : public BMessageFilter {
public:
	MountChangedFilter(BHandler* page)
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE,
			kSettingsContentsModified),
		fPage(page)
	{
	}

	virtual filter_result Filter(BMessage* message, BHandler** target)
	{
		(void)message;
		(void)target;
		BMessenger(fPage).SendMessage(kMsgMountChanged);
		return B_SKIP_MESSAGE;
	}

private:
	BHandler* fPage;
};


class TrackerView : public BGroupView {
public:
								TrackerView(TrackerModule* module);
	virtual						~TrackerView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				ApplyState(const TrackerChoices& choices);
			void				RevertMountPanel();
			bool				MountPanelModified() const;

private:
			BView*				_WindowsTab();
			BView*				_DesktopTab();
			BView*				_VolumeIconsTab();
			BCheckBox*			_CheckBox(int32 index, const char* label);
			TrackerChoices		_Read() const;
			void				_SyncEnabled();
			void				_ShowColor();
			void				_SelectTab(const char* name);
			void				_ShowTab(int32 index);

			TrackerModule*		fModule;
			BSegmentedControl*	fTabs;
			BCardLayout*		fCards;
			BCheckBox*			fBoxes[kBoolCount];
			BSegmentedControl*	fRowHeight;
			BRadioButton*		fShowDisksIcon;
			BRadioButton*		fShowVolumes;
			BMenuField*			fColorField;
			BColorPicker*		fColorControl;
			int32				fColorIndex;
			BPrivate::AutomountSettingsPanel* fMountPanel;
			MountChangedFilter*	fMountFilter;
			TrackerChoices		fShown;
			bool				fUpdating;
			bool				fRefreshQueued;
};


class TrackerModule : public SettingsModule,
	public SettingsRemadePage {
public:
								TrackerModule();
	virtual						~TrackerModule();

	virtual	const char*			Identifier() const { return kModuleId; }
	virtual	const char*			Name() const
		{ return B_TRANSLATE("Tracker"); }
	virtual	const char*			Category() const
									{ return "personalization"; }
	virtual	const char*			Description() const
		{ return B_TRANSLATE("Files, folders and file name extensions"); }
	virtual	const char*			Keywords() const
		{ return B_TRANSLATE_COMMENT("tracker files folders extensions "
			"file name extension hidden dotfiles thumbnails navigator "
			"row height compact spacious "
			"disks volumes mount network shares grid",
			"Search words, separated by spaces. Keep the English words and "
			"add words in your language."); }

	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame);
	virtual	status_t			LoadSettings(SettingsContext* context);
	virtual	status_t			SaveSettings(SettingsContext* context);
	virtual	status_t			RevertSettings(SettingsContext* context);
	virtual	bool				IsModified() const;
	virtual	bool				CanApplyDefaults() const;
	virtual	status_t			ApplyDefaults(SettingsContext* context);

			const TrackerChoices& Current() const { return fCurrent; }
			void				UserEdited(const TrackerChoices& choices);
			void				MountEdited();
			void				TrackerChanged(const TrackerChoices& choices);
			void				ClearView(TrackerView* view);

private:
			status_t			_Apply(const TrackerChoices& target);
			void				_Push();

			TrackerView*		fView;
			SettingsContext*	fContext;
			TrackerChoices		fCurrent;
			TrackerChoices		fOriginal;
			TrackerChoices		fCommitted;
};


//	#pragma mark - TrackerView


TrackerView::TrackerView(TrackerModule* module)
	:
	// the name lets a test script reach the page with hey
	BGroupView("tracker page", B_VERTICAL, 0),
	fModule(module),
	fTabs(NULL),
	fCards(NULL),
	fRowHeight(NULL),
	fShowDisksIcon(NULL),
	fShowVolumes(NULL),
	fColorField(NULL),
	fColorControl(NULL),
	fColorIndex(kUsedSpaceColor),
	fMountPanel(NULL),
	fMountFilter(NULL),
	fShown(default_choices()),
	fUpdating(false),
	fRefreshQueued(false)
{
	for (int32 i = 0; i < kBoolCount; i++)
		fBoxes[i] = NULL;

	// The tabs are a segmented control over a card layout, as the side panel
	// of Writan (owner, 13 Dec 2026): the same control as Mode on the Theme
	// page, and nothing opaque over the glass.
	fTabs = new BSegmentedControl("tabs", new BMessage(kMsgTab));
	fTabs->SetFont(r5_settings_plain_font());
	fTabs->SetChosenFont(r5_settings_bold_font());
	fTabs->AddSegment(B_TRANSLATE("Windows"));
	fTabs->AddSegment(B_TRANSLATE("Desktop"));
	fTabs->AddSegment(B_TRANSLATE("Volume icons"));
	fTabs->AddSegment(B_TRANSLATE("Disk mount"));
	fTabs->AddSegment(B_TRANSLATE("Network shares"));
	fTabs->SetEqualWidths(true);
	fTabs->SetValue(kTabWindows);

	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	cards->SetViewColor(B_TRANSPARENT_COLOR);
	fCards->AddView(_WindowsTab());
	fCards->AddView(_DesktopTab());
	fCards->AddView(_VolumeIconsTab());

	// Tracker's own panels; they ask the mount server themselves
	fMountPanel = new BPrivate::AutomountSettingsPanel();
	fMountPanel->RecordRevertSettings();
	fCards->AddView(fMountPanel);
	fCards->AddView(new BPrivate::NetworkSharesSettingsView());
	fCards->SetVisibleItem(kTabWindows);

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fTabs)
			.AddGlue()
			.End()
		.Add(cards);

	if (fModule != NULL)
		ApplyState(fModule->Current());
}


TrackerView::~TrackerView()
{
	if (fModule != NULL)
		fModule->ClearView(this);
}


BCheckBox*
TrackerView::_CheckBox(int32 index, const char* label)
{
	BMessage* message = new BMessage(kMsgChanged);
	fBoxes[index] = new BCheckBox(kBoolNames[index], label, message);
	return fBoxes[index];
}


BView*
TrackerView::_WindowsTab()
{
	// the new switch first; checked shows Document.docx, unchecked shows
	// Document (#4984)
	BBox* files = new BBox("files");
	files->SetLabel(r5_settings_box_title(B_TRANSLATE("Files")));
	fRowHeight = new BSegmentedControl("ListRowHeight",
		new BMessage(kMsgChanged));
	fRowHeight->SetFont(r5_settings_plain_font());
	fRowHeight->AddSegment(B_TRANSLATE_COMMENT("Compact",
		"The height of the rows in a list of files"));
	fRowHeight->AddSegment(B_TRANSLATE_COMMENT("Normal",
		"The height of the rows in a list of files"));
	fRowHeight->AddSegment(B_TRANSLATE_COMMENT("Spacious",
		"The height of the rows in a list of files"));
	BGroupView* filesInner = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(filesInner)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(_CheckBox(kShowFileExtensions,
			B_TRANSLATE("Show file name extensions")))
		.Add(_CheckBox(kHideDotFiles, B_TRANSLATE("Hide dotfiles")))
		.Add(_CheckBox(kSortFolderNamesFirst,
			B_TRANSLATE("List folders first")))
		.Add(_CheckBox(kGenerateImageThumbnails,
			B_TRANSLATE("Show thumbnails")))
		.Add(_CheckBox(kShowFolderSizes, B_TRANSLATE("Show folder sizes")))
		.AddStrut(B_USE_HALF_ITEM_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(new BStringView("row height label",
				B_TRANSLATE("Row height:")))
			.Add(fRowHeight)
			.AddGlue()
			.End()
		.AddGlue();
	files->AddChild(filesInner);

	const float indent = be_control_look->DefaultItemSpacing() * 2;

	BBox* windows = new BBox("windows");
	windows->SetLabel(r5_settings_box_title(B_TRANSLATE("Windows")));
	BGroupView* windowsInner = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(windowsInner)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(_CheckBox(kShowFullPathInTitleBar,
			B_TRANSLATE("Show folder location in title tab")))
		.Add(_CheckBox(kSingleWindowBrowse,
			B_TRANSLATE("Single window navigation")))
		.AddGroup(B_HORIZONTAL, 0)
			.Add(BSpaceLayoutItem::CreateHorizontalStrut(indent))
			.Add(_CheckBox(kShowNavigator, B_TRANSLATE("Show navigator")))
			.AddGlue()
			.End()
		// Tracker stores the opposite, "TransparentSelection"
		.Add(_CheckBox(kTransparentSelection,
			B_TRANSLATE("Outline selection rectangle only")))
		.Add(_CheckBox(kTypeAheadFiltering,
			B_TRANSLATE("Enable type-ahead filtering")))
		.Add(_CheckBox(kAlignToGrid, B_TRANSLATE("Align icons to grid")))
		.Add(_CheckBox(kAutoArrange,
			B_TRANSLATE("Arrange icons automatically")))
		.AddGlue();
	windows->AddChild(windowsInner);

	BGroupView* tab = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(files)
		.Add(windows);
	return tab;
}


BView*
TrackerView::_DesktopTab()
{
	// one of the two, as in Tracker's own window
	fShowDisksIcon = new BRadioButton("ShowDisksIcon",
		B_TRANSLATE("Show Disks icon"), new BMessage(kMsgChanged));
	fShowVolumes = new BRadioButton("MountVolumesOntoDesktop",
		B_TRANSLATE("Show volumes on Desktop"), new BMessage(kMsgChanged));

	const float indent = be_control_look->DefaultItemSpacing() * 2;

	BBox* box = new BBox("desktop");
	box->SetLabel(r5_settings_box_title(B_TRANSLATE("Desktop")));
	BGroupView* inner = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(inner)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fShowDisksIcon)
		.Add(fShowVolumes)
		.AddGroup(B_HORIZONTAL, 0)
			.Add(BSpaceLayoutItem::CreateHorizontalStrut(indent))
			.Add(_CheckBox(kMountSharedVolumesOntoDesktop,
				B_TRANSLATE("Show shared volumes on Desktop")))
			.AddGlue()
			.End()
		.AddGlue();
	box->AddChild(inner);

	BGroupView* tab = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(tab)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.AddGroup(B_HORIZONTAL, 0)
			.Add(box)
			.AddGlue()
			.End()
		.AddGlue();
	return tab;
}


BView*
TrackerView::_VolumeIconsTab()
{
	// Tracker's own layout: the menu on the box picks which colour the
	// colour control sets
	BPopUpMenu* menu = new BPopUpMenu(B_EMPTY_STRING);
	const char* labels[kColorCount] = {
		B_TRANSLATE("Used space color"),
		B_TRANSLATE("Free space color"),
		B_TRANSLATE("Warning space color")
	};
	for (int32 i = 0; i < kColorCount; i++) {
		BMessage* message = new BMessage(kMsgPickColor);
		message->AddInt32("index", i);
		BMenuItem* item = new BMenuItem(labels[i], message);
		item->SetMarked(i == kUsedSpaceColor);
		menu->AddItem(item);
	}
	fColorField = new BMenuField("color", NULL, menu);

	// a colour of one's own: libr5ui's picker, as on the Wallpaper page
	fColorControl = new BColorPicker("color", new BMessage(kMsgColorChanged));

	BBox* box = new BBox("colors");
	box->SetLabel(fColorField);
	box->AddChild(BLayoutBuilder::Group<>(B_HORIZONTAL)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(fColorControl)
		.AddGlue()
		.View());

	BGroupView* tab = new BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(tab)
		.SetInsets(B_USE_DEFAULT_SPACING)
		.Add(_CheckBox(kShowVolumeSpaceBar,
			B_TRANSLATE("Show space bars on volumes")))
		.Add(box)
		.AddGlue();
	return tab;
}


void
TrackerView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	for (int32 i = 0; i < kBoolCount; i++) {
		if (fBoxes[i] != NULL)
			fBoxes[i]->SetTarget(this);
	}
	fRowHeight->SetTarget(this);
	fShowDisksIcon->SetTarget(this);
	fShowVolumes->SetTarget(this);
	fColorControl->SetTarget(this);
	fTabs->SetTarget(this);
	fColorField->Menu()->SetTargetForItems(this);

	// a change made in Tracker (a menu, its own window) shows here too
	StartWatchingAll(BMessenger(kTrackerSignature));
	if (Window() != NULL && fMountFilter == NULL) {
		fMountFilter = new MountChangedFilter(this);
		Window()->AddCommonFilter(fMountFilter);
	}
	_SyncEnabled();
}


void
TrackerView::DetachedFromWindow()
{
	StopWatchingAll(BMessenger(kTrackerSignature));
	if (fMountFilter != NULL) {
		if (Window() != NULL)
			Window()->RemoveCommonFilter(fMountFilter);
		delete fMountFilter;
		fMountFilter = NULL;
	}
	BGroupView::DetachedFromWindow();
}


TrackerChoices
TrackerView::_Read() const
{
	TrackerChoices choices = fShown;
	for (int32 i = 0; i < kBoolCount; i++) {
		if (fBoxes[i] != NULL)
			choices.values[i] = fBoxes[i]->Value() == B_CONTROL_ON;
	}
	// the check box shows the opposite of what Tracker stores
	choices.values[kTransparentSelection]
		= fBoxes[kTransparentSelection]->Value() != B_CONTROL_ON;
	choices.values[kShowDisksIcon] = fShowDisksIcon->Value() == B_CONTROL_ON;
	choices.values[kMountVolumesOntoDesktop]
		= fShowVolumes->Value() == B_CONTROL_ON;
	if (!choices.values[kSingleWindowBrowse])
		choices.values[kShowNavigator] = false;
	choices.rowHeight = fRowHeight->Value();
	return choices;
}


void
TrackerView::ApplyState(const TrackerChoices& choices)
{
	fUpdating = true;
	fShown = choices;
	for (int32 i = 0; i < kBoolCount; i++) {
		if (fBoxes[i] != NULL) {
			fBoxes[i]->SetValue(choices.values[i]
				? B_CONTROL_ON : B_CONTROL_OFF);
		}
	}
	fBoxes[kTransparentSelection]->SetValue(
		choices.values[kTransparentSelection] ? B_CONTROL_OFF : B_CONTROL_ON);
	if (choices.values[kShowDisksIcon]
		&& !choices.values[kMountVolumesOntoDesktop])
		fShowDisksIcon->SetValue(B_CONTROL_ON);
	else
		fShowVolumes->SetValue(B_CONTROL_ON);
	fRowHeight->SetValue(choices.rowHeight);
	_ShowColor();
	_SyncEnabled();
	fUpdating = false;
}


void
TrackerView::_ShowColor()
{
	fColorControl->SetValue(fShown.colors[fColorIndex]);
}


void
TrackerView::_SyncEnabled()
{
	fBoxes[kShowNavigator]->SetEnabled(
		fBoxes[kSingleWindowBrowse]->Value() == B_CONTROL_ON);
	fBoxes[kMountSharedVolumesOntoDesktop]->SetEnabled(
		fShowVolumes->Value() == B_CONTROL_ON);
}


void
TrackerView::_SelectTab(const char* name)
{
	for (int32 i = 0; i < (int32)B_COUNT_OF(kTabNames); i++) {
		if (strcmp(kTabNames[i], name) == 0) {
			fTabs->SetValue(i);
			_ShowTab(i);
			return;
		}
	}
}


void
TrackerView::_ShowTab(int32 index)
{
	if (index < 0 || index >= fCards->CountItems())
		return;
	fCards->SetVisibleItem(index);
	// A view is not laid out while it is hidden, and a card shown at the
	// frame it already had is not laid out again (the same cause as the
	// empty tabs of BTabView): lay the shown card out again.
	BLayoutItem* item = fCards->ItemAt(index);
	if (item != NULL && item->View() != NULL)
		item->View()->InvalidateLayout(true);
}


bool
TrackerView::MountPanelModified() const
{
	return fMountPanel != NULL && fMountPanel->IsRevertable();
}


void
TrackerView::RevertMountPanel()
{
	if (fMountPanel != NULL && fMountPanel->IsRevertable())
		fMountPanel->Revert();
}


void
TrackerView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgChanged:
		{
			if (fUpdating || fModule == NULL)
				break;
			_SyncEnabled();
			TrackerChoices choices = _Read();
			fShown = choices;
			fModule->UserEdited(choices);
			break;
		}

		case kMsgTab:
			_ShowTab(fTabs->Value());
			break;

		case kMsgMountChanged:
			if (fModule != NULL)
				fModule->MountEdited();
			break;

		case kMsgPickColor:
			fColorIndex = message->GetInt32("index", kUsedSpaceColor);
			if (fColorIndex < 0 || fColorIndex >= kColorCount)
				fColorIndex = kUsedSpaceColor;
			_ShowColor();
			break;

		case kMsgColorChanged:
		{
			if (fUpdating || fModule == NULL)
				break;
			TrackerChoices choices = _Read();
			choices.colors[fColorIndex] = fColorControl->ValueAsColor();
			fShown = choices;
			fModule->UserEdited(choices);
			break;
		}

		case B_OBSERVER_NOTICE_CHANGE:
			// Tracker said something changed: ask once for all values,
			// after the notices that came with it
			if (!fRefreshQueued) {
				fRefreshQueued = true;
				BMessenger(this).SendMessage(kMsgRefresh);
			}
			break;

		case kMsgRefresh:
		{
			fRefreshQueued = false;
			TrackerChoices choices = fShown;
			if (ask_tracker(choices) == B_OK && fModule != NULL
				&& !choices_equal(choices, fShown)) {
				fModule->TrackerChanged(choices);
			}
			break;
		}

		case kMsgPageArguments:
		{
			// "--tab <name>", from Tracker's menus
			BStringList arguments;
			message->FindStrings("args", &arguments);
			for (int32 i = 0; i + 1 < arguments.CountStrings(); i++) {
				if (arguments.StringAt(i) == "--tab")
					_SelectTab(arguments.StringAt(i + 1).String());
			}
			break;
		}

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


//	#pragma mark - TrackerModule


TrackerModule::TrackerModule()
	:
	fView(NULL),
	fContext(NULL),
	fCurrent(default_choices()),
	fOriginal(default_choices()),
	fCommitted(default_choices())
{
}


TrackerModule::~TrackerModule()
{
}


BView*
TrackerModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	fView = new TrackerView(this);
	return fView;
}


void
TrackerModule::ClearView(TrackerView* view)
{
	if (fView == view)
		fView = NULL;
}


void
TrackerModule::_Push()
{
	if (fView != NULL)
		fView->ApplyState(fCurrent);
}


status_t
TrackerModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	TrackerChoices choices = default_choices();
	status_t status = ask_tracker(choices);
	if (status != B_OK)
		syslog(LOG_ERR, "settings tracker: Tracker: %s", strerror(status));
	fCurrent = choices;
	fOriginal = choices;
	fCommitted = choices;
	_Push();
	return B_OK;
}


void
TrackerModule::UserEdited(const TrackerChoices& choices)
{
	fCurrent = choices;
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


void
TrackerModule::MountEdited()
{
	// the mount server already has it; Revert and the window follow
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


void
TrackerModule::TrackerChanged(const TrackerChoices& choices)
{
	// Tracker already has these values; only the page follows. What the
	// page was opened with stays, for Revert.
	fCurrent = choices;
	fCommitted = choices;
	_Push();
}


status_t
TrackerModule::_Apply(const TrackerChoices& target)
{
	// only what differs from what Tracker has
	BMessage message(kTrackerSettingsMessage);
	for (int32 i = 0; i < kBoolCount; i++) {
		if (target.values[i] != fCommitted.values[i])
			message.AddBool(kBoolNames[i], target.values[i]);
	}
	for (int32 i = 0; i < kColorCount; i++) {
		if (!same_color(target.colors[i], fCommitted.colors[i]))
			message.AddColor(kColorNames[i], target.colors[i]);
	}
	if (target.rowHeight != fCommitted.rowHeight)
		message.AddInt32("ListRowHeight", target.rowHeight);
	if (message.IsEmpty())
		return B_OK;

	BMessenger tracker(kTrackerSignature);
	if (!tracker.IsValid())
		return B_NAME_NOT_FOUND;
	// a Tracker that does not take messages does not hold up this window
	status_t status = tracker.SendMessage(&message, (BHandler*)NULL,
		1000000);
	if (status == B_OK)
		fCommitted = target;
	return status;
}


status_t
TrackerModule::SaveSettings(SettingsContext* context)
{
	if (context != NULL)
		fContext = context;
	status_t status = _Apply(fCurrent);
	if (status != B_OK)
		syslog(LOG_ERR, "settings tracker: %s", strerror(status));
	return status;
}


status_t
TrackerModule::RevertSettings(SettingsContext* context)
{
	if (context != NULL)
		fContext = context;
	status_t status = _Apply(fOriginal);
	if (status == B_OK)
		fCurrent = fOriginal;
	if (fView != NULL)
		fView->RevertMountPanel();
	_Push();
	return status;
}


bool
TrackerModule::IsModified() const
{
	// Disk mount counts too; Network shares cannot be reverted
	return !choices_equal(fCurrent, fOriginal)
		|| (fView != NULL && fView->MountPanelModified());
}


bool
TrackerModule::CanApplyDefaults() const
{
	return !choices_equal(fCurrent, default_choices());
}


status_t
TrackerModule::ApplyDefaults(SettingsContext* context)
{
	// Tracker's own Defaults: the disk mount and the shares are left alone
	if (context != NULL)
		fContext = context;
	TrackerChoices defaults = default_choices();
	status_t status = _Apply(defaults);
	if (status == B_OK)
		fCurrent = defaults;
	_Push();
	return status;
}


//	#pragma mark - add-on


// The add-on settings_tracker (distro/settings/ModuleAPI.md): every
// Settings page is an add-on of its own.
extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new TrackerModule();
}
