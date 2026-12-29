/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Archives page (docs/design/TRACKER-2027.md, 3a; owner's choices 13 and
 * 14): one row per format the Archive Kit's add-ons know, as Haiku's
 * DataTranslations lists the translators. What the add-on can do (Unpack,
 * Pack), "Open as folder", and the compression level, Fast, Normal or
 * Maximum ("Solid" too for a format that knows it). The kit keeps the
 * choices in ~/config/settings/r5/archives, so Tracker and every other
 * program read the same value. A change is applied at once; not locked.
 */


#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <Box.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <SpaceLayoutItem.h>
#include <String.h>
#include <StringView.h>

#include <R5Archive.h>
#include <SegmentedControl.h>

#include <string.h>
#include <strings.h>

#include <algorithm>
#include <vector>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Archives"


using namespace BArchiveKit;


static const uint32 kMsgFolder = 'arFo';
static const uint32 kMsgLevel = 'arLv';
static const uint32 kMsgSolid = 'arSo';


struct FormatChoice {
	bool			asFolder;
	archive_level	level;
	bool			solid;
};


static bool
same_choice(const FormatChoice& a, const FormatChoice& b)
{
	return a.asFolder == b.asFolder && a.level == b.level
		&& a.solid == b.solid;
}


// What "settings" (as the kit stores it) means for one format.
static FormatChoice
choice_in(const BMessage& settings, const archive_format_info& info)
{
	BMessage format;
	settings.FindMessage(info.name, &format);
	FormatChoice choice;
	choice.asFolder = format.GetBool("open as folder", info.open_as_folder);
	int32 level = format.GetInt32("level", B_ARCHIVE_LEVEL_NORMAL);
	if (level < B_ARCHIVE_LEVEL_FAST || level > B_ARCHIVE_LEVEL_MAXIMUM)
		level = B_ARCHIVE_LEVEL_NORMAL;
	choice.level = (archive_level)level;
	choice.solid = format.GetBool("solid", false);
	return choice;
}


static void
set_choice(BMessage& settings, const archive_format_info& info,
	const FormatChoice& choice)
{
	BMessage format;
	settings.FindMessage(info.name, &format);
	format.RemoveName("open as folder");
	format.RemoveName("level");
	format.RemoveName("solid");
	if ((info.abilities & B_ARCHIVE_CAN_READ) != 0)
		format.AddBool("open as folder", choice.asFolder);
	if ((info.options & B_ARCHIVE_OPTION_LEVEL) != 0)
		format.AddInt32("level", choice.level);
	if ((info.options & B_ARCHIVE_OPTION_SOLID) != 0)
		format.AddBool("solid", choice.solid);
	settings.RemoveName(info.name);
	settings.AddMessage(info.name, &format);
}


static bool
always_solid(const archive_format_info& info)
{
	return (info.options & B_ARCHIVE_OPTION_ALWAYS_SOLID) != 0;
}


static bool
label_before(const archive_format_info& a, const archive_format_info& b)
{
	return strcasecmp(a.label, b.label) < 0;
}


class ArchivesModule;


struct FormatRow {
	archive_format_info	info;
	BCheckBox*			folder;
	BAppearanceKit::BSegmentedControl* level;
	BCheckBox*			solid;
};


class ArchivesView : public BGroupView {
public:
								ArchivesView(ArchivesModule* module);
	virtual						~ArchivesView();
	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				ShowChoices(const BMessage& settings);

private:
			void				_Edited(int32 index);

			ArchivesModule*		fModule;
			std::vector<FormatRow> fRows;
			bool				fUpdating;
};


class ArchivesModule : public SettingsModule,
	public SettingsRemadePage {
public:
								ArchivesModule();

	virtual	const char*			Identifier() const { return "archives"; }
	virtual	const char*			Name() const { return B_TRANSLATE("Archives"); }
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

			const BMessage&		Current() const { return fCurrent; }
			void				ClearView(ArchivesView* view);
			void				UserEdited(const archive_format_info& info,
									const FormatChoice& choice);

private:
			bool				_Same(const BMessage& a,
									const BMessage& b) const;
			void				_Push();

			ArchivesView*		fView;
			SettingsContext*	fContext;
			BMessage			fCurrent;
			BMessage			fOpened;
			std::vector<archive_format_info> fFormats;
};


ArchivesView::ArchivesView(ArchivesModule* module)
	:
	BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING),
	fModule(module),
	fUpdating(false)
{
	BArchiveRoster* roster = BArchiveRoster::Default();
	int32 count = roster != NULL ? roster->CountFormats() : 0;

	BBox* box = new BBox("formats");
	BStringView* title = new BStringView("title", B_TRANSLATE("Formats"));
	title->SetFont(r5_settings_bold_font());
	box->SetLabel(title);

	BGridView* gridView = new BGridView(B_USE_DEFAULT_SPACING,
		B_USE_SMALL_SPACING);
	BGridLayout* grid = gridView->GridLayout();
	grid->SetInsets(B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING,
		B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING);
	const char* headings[] = {
		B_TRANSLATE("Format"),
		B_TRANSLATE("Unpack"),
		B_TRANSLATE("Pack"),
		B_TRANSLATE("Open as folder"),
		B_TRANSLATE("Compression")
	};
	for (int32 column = 0; column < 5; column++) {
		BStringView* heading = new BStringView(NULL, headings[column]);
		heading->SetFont(r5_settings_bold_font());
		grid->AddView(heading, column, 0);
	}

	// The formats in alphabetical order of their names (owner, 7 Dec 2026),
	// whatever order the add-ons are found in.
	std::vector<archive_format_info> formats;
	for (int32 i = 0; i < count; i++) {
		archive_format_info info;
		if (roster->GetFormatInfo(i, &info) == B_OK)
			formats.push_back(info);
	}
	std::sort(formats.begin(), formats.end(), label_before);

	for (size_t i = 0; i < formats.size(); i++) {
		FormatRow row;
		memset(&row, 0, sizeof(row));
		row.info = formats[i];
		int32 line = (int32)fRows.size() + 1;
		int32 index = (int32)fRows.size();
		bool reads = (row.info.abilities & B_ARCHIVE_CAN_READ) != 0;
		bool writes = (row.info.abilities & B_ARCHIVE_CAN_WRITE) != 0;

		grid->AddView(new BStringView(NULL, row.info.label), 0, line);
		grid->AddView(new BStringView(NULL,
			reads ? B_TRANSLATE("Yes") : B_TRANSLATE("No")), 1, line);
		grid->AddView(new BStringView(NULL,
			writes ? B_TRANSLATE("Yes") : B_TRANSLATE("No")), 2, line);

		BMessage* folderMessage = new BMessage(kMsgFolder);
		folderMessage->AddInt32("index", index);
		row.folder = new BCheckBox(NULL, "", folderMessage);
		row.folder->SetEnabled(reads);
		grid->AddView(row.folder, 3, line);

		BGroupView* compression = new BGroupView(B_HORIZONTAL,
			B_USE_SMALL_SPACING);
		if (writes && (row.info.options & B_ARCHIVE_OPTION_LEVEL) != 0) {
			// Three choices seen together: the Appearance Kit's segmented
			// control, as Mode on the Theme page.
			BMessage* message = new BMessage(kMsgLevel);
			message->AddInt32("index", index);
			row.level = new BAppearanceKit::BSegmentedControl("level",
				message);
			row.level->AddSegment(B_TRANSLATE("Fast"));
			row.level->AddSegment(B_TRANSLATE("Normal"));
			row.level->AddSegment(B_TRANSLATE("Maximum"));
			compression->AddChild(row.level);
		}
		if (writes && (row.info.options
				& (B_ARCHIVE_OPTION_SOLID | B_ARCHIVE_OPTION_ALWAYS_SOLID)) != 0) {
			BMessage* message = new BMessage(kMsgSolid);
			message->AddInt32("index", index);
			row.solid = new BCheckBox(NULL, B_TRANSLATE("Solid"), message);
			// A format that is always solid (7z through libarchive): on and
			// gray, so it shows what the archive will be (owner, 7 Dec 2026).
			if (always_solid(row.info)) {
				row.solid->SetValue(B_CONTROL_ON);
				row.solid->SetEnabled(false);
			}
			compression->AddChild(row.solid);
		}
		if (row.level == NULL && row.solid == NULL)
			compression->AddChild(new BStringView(NULL, "–"));
		compression->GroupLayout()->AddItem(
			BSpaceLayoutItem::CreateGlue());
		grid->AddView(compression, 4, line);

		fRows.push_back(row);
	}

	box->AddChild(gridView);

	BLayoutBuilder::Group<>(this)
		.Add(box)
		.AddGlue();

	if (fModule != NULL)
		ShowChoices(fModule->Current());
}


ArchivesView::~ArchivesView()
{
	if (fModule != NULL)
		fModule->ClearView(this);
}


void
ArchivesView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	for (size_t i = 0; i < fRows.size(); i++) {
		fRows[i].folder->SetTarget(this);
		if (fRows[i].level != NULL)
			fRows[i].level->SetTarget(this);
		if (fRows[i].solid != NULL)
			fRows[i].solid->SetTarget(this);
	}
}


void
ArchivesView::ShowChoices(const BMessage& settings)
{
	fUpdating = true;
	for (size_t i = 0; i < fRows.size(); i++) {
		FormatRow& row = fRows[i];
		FormatChoice choice = choice_in(settings, row.info);
		row.folder->SetValue(choice.asFolder
			&& (row.info.abilities & B_ARCHIVE_CAN_READ) != 0
			? B_CONTROL_ON : B_CONTROL_OFF);
		if (row.level != NULL)
			row.level->SetValue(choice.level);
		if (row.solid != NULL) {
			row.solid->SetValue(choice.solid || always_solid(row.info)
				? B_CONTROL_ON : B_CONTROL_OFF);
		}
	}
	fUpdating = false;
}


void
ArchivesView::_Edited(int32 index)
{
	if (fUpdating || fModule == NULL || index < 0
		|| index >= (int32)fRows.size())
		return;
	FormatRow& row = fRows[index];
	FormatChoice choice = choice_in(fModule->Current(), row.info);
	choice.asFolder = row.folder->Value() == B_CONTROL_ON;
	if (row.level != NULL)
		choice.level = (archive_level)row.level->Value();
	if (row.solid != NULL)
		choice.solid = row.solid->Value() == B_CONTROL_ON;
	fModule->UserEdited(row.info, choice);
}


void
ArchivesView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRefreshPage:
			if (fModule != NULL)
				ShowChoices(fModule->Current());
			break;
		case kMsgFolder:
		case kMsgLevel:
		case kMsgSolid:
			_Edited(message->GetInt32("index", -1));
			break;
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


ArchivesModule::ArchivesModule()
	:
	fView(NULL),
	fContext(NULL)
{
	BArchiveRoster* roster = BArchiveRoster::Default();
	int32 count = roster != NULL ? roster->CountFormats() : 0;
	for (int32 i = 0; i < count; i++) {
		archive_format_info info;
		if (roster->GetFormatInfo(i, &info) == B_OK)
			fFormats.push_back(info);
	}
}


const char*
ArchivesModule::Description() const
{
	return B_TRANSLATE_COMMENT("Zip and other archive formats",
		"Fixed text (owner, 19 Dec 2026): translate the meaning, keep it short");
}


const char*
ArchivesModule::Keywords() const
{
	return B_TRANSLATE_COMMENT("archive zip tar gz bz2 xz zst 7z rar cab "
		"compress unpack extract pack",
		"Search words, separated by spaces. Keep the English words and add "
		"words in your language.");
}


BView*
ArchivesModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	fView = new ArchivesView(this);
	return fView;
}


void
ArchivesModule::ClearView(ArchivesView* view)
{
	if (fView == view)
		fView = NULL;
}


void
ArchivesModule::_Push()
{
	if (fView != NULL)
		fView->ShowChoices(fCurrent);
}


bool
ArchivesModule::_Same(const BMessage& a, const BMessage& b) const
{
	for (size_t i = 0; i < fFormats.size(); i++) {
		if (!same_choice(choice_in(a, fFormats[i]), choice_in(b, fFormats[i])))
			return false;
	}
	return true;
}


void
ArchivesModule::UserEdited(const archive_format_info& info,
	const FormatChoice& choice)
{
	set_choice(fCurrent, info, choice);
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


status_t
ArchivesModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	BArchiveRoster* roster = BArchiveRoster::Default();
	if (roster != NULL)
		roster->GetSettings(&fCurrent);
	fOpened = fCurrent;
	_Push();
	return B_OK;
}


status_t
ArchivesModule::SaveSettings(SettingsContext* context)
{
	fContext = context;
	BArchiveRoster* roster = BArchiveRoster::Default();
	if (roster == NULL)
		return B_NO_INIT;
	return roster->SetSettings(fCurrent);
}


status_t
ArchivesModule::RevertSettings(SettingsContext* context)
{
	fCurrent = fOpened;
	_Push();
	return SaveSettings(context);
}


bool
ArchivesModule::IsModified() const
{
	return !_Same(fCurrent, fOpened);
}


bool
ArchivesModule::CanApplyDefaults() const
{
	BMessage factory;
	return !_Same(fCurrent, factory);
}


status_t
ArchivesModule::ApplyDefaults(SettingsContext* context)
{
	// The factory choice of every format: "Open as folder" on, Normal,
	// not solid (7z is always solid).
	fCurrent.MakeEmpty();
	_Push();
	return SaveSettings(context);
}


// The add-on settings_archives (distro/settings/ModuleAPI.md): every
// Settings page is an add-on of its own.
extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new ArchivesModule();
}
