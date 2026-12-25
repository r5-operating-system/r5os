/*
 * SPDX-FileCopyrightText: 2017 Haiku Inc.
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Repositories tab of the Software update page (#5702, owner 19 Dec
 * 2026): where R5 gets its software. The first row is the R5 update channel
 * of the update service (libr5update); turning it off asks first and then
 * switches the channel file off, as the page's Test channel box does. The
 * other rows are the Package Kit repositories of the computer, as in Haiku's
 * Repositories program (src/preferences/repositories, Brian Hill): its list
 * file (RepositoriesSettings, R5's copy writes it through Login), its row,
 * its Add window and its task looper are built unchanged; the list code of
 * its RepositoriesView (_InitList, _AddRepo, _FindSiblings, _SaveList,
 * _UpdateFromRepoConfig, the task replies and the manual add) is copied
 * here, because that view has the program's own buttons and layout.
 *
 * Every write goes through the administrator's Yes: the Package Kit sends a
 * repository file to Login when the caller is not uid 0
 * (ActivateRepositoryConfigJob, RemoveRepositoryJob in distro/rest), a
 * remembered file is written back with r5_admin_write_machine_file(), and
 * the channel with r5_update_set_channel().
 *
 * Turning a repository off keeps its file in memory, so turning it on again,
 * Revert and Defaults need no network. Defaults takes the image's own files
 * from /boot/system/non-packaged/data/r5/package-repositories
 * (distro/image/r5_late_image).
 */


// Haiku's Repositories headers first: constants.h sets its own translation
// context.
#include "AddRepoWindow.h"
#include "RepoRow.h"
#include "TaskLooper.h"
#include "constants.h"

#include "RepositoriesTab.h"

#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <AdminLock.h>
#include <Alert.h>
#include <Button.h>
#include <Catalog.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <ControlLook.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Invoker.h>
#include <LayoutBuilder.h>
#include <OverlayScrollView.h>
#include <Path.h>
#include <R5Admin.h>
#include <R5Update.h>
#include <StringView.h>
#include <Url.h>
#include <Window.h>
#include <package/Context.h>
#include <package/DropRepositoryRequest.h>
#include <package/PackageRoster.h>
#include <package/RefreshRepositoryRequest.h>
#include <package/RepositoryConfig.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Software update"


static const uint32 kMsgRepoToggle = 'srTg';
static const uint32 kMsgRepoAdd = 'srAd';
static const uint32 kMsgRepoRemove = 'srRm';
static const uint32 kMsgRepoRemoveAnswer = 'srRa';
static const uint32 kMsgRepoR5OffAnswer = 'srR5';
static const uint32 kMsgRepoRefresh = 'srRf';
static const uint32 kMsgRepoRefreshDone = 'srRd';
static const uint32 kMsgRepoSelection = 'srSl';
static const uint32 kMsgRepoInvoked = 'srIv';

// RepoRow has fields 0 to 2 (kEnabledColumn, kNameColumn, kUrlColumn); the
// tab adds the box and the status.
static const int32 kCheckField = 3;
static const int32 kStatusField = 4;

static const off_t kMaxConfigSize = 56 * 1024;
	// Login's limit for one file (AccountAdmin.cpp)
static const char* kConfigFolder = "package-repositories";
static const char* kDefaultsFolder = "r5/package-repositories";


static float
px(float pixels)
{
	return roundf(pixels * (be_plain_font->Size() > 9.0f
		? be_plain_font->Size() : 9.0f) / 12.0f);
}


static status_t
config_folder(BPath& path)
{
	status_t status = find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(kConfigFolder);
	return status;
}


static status_t
read_small_file(const BEntry& entry, BString& data)
{
	BFile file(&entry, B_READ_ONLY);
	status_t status = file.InitCheck();
	off_t size = 0;
	if (status == B_OK)
		status = file.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size < 0 || size > kMaxConfigSize)
		return B_BAD_VALUE;
	char* buffer = data.LockBuffer((int32)size + 1);
	if (buffer == NULL)
		return B_NO_MEMORY;
	ssize_t read = file.Read(buffer, (size_t)size);
	data.UnlockBuffer(read >= 0 ? (int32)read : 0);
	return read == size ? B_OK : B_IO_ERROR;
}


/*!	The repository files in "folder": "name" (the file's name, which is the
	repository's name), "url" and "data" for each.
*/
static void
read_config_folder(const BPath& folder, BMessage& configs, BStringList* names,
	BStringList* urls)
{
	BDirectory directory(folder.Path());
	BEntry entry;
	while (directory.GetNextEntry(&entry, true) == B_OK) {
		if (!entry.IsFile())
			continue;
		BString data;
		if (read_small_file(entry, data) != B_OK)
			continue;
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) != B_OK)
			continue;
		BPackageKit::BRepositoryConfig config(entry);
		configs.AddString("name", name);
		// The files differ in size, so not the default "fixed size" field: it
		// refuses the second file.
		configs.AddData("data", B_RAW_TYPE, data.String(), data.Length(),
			false);
		configs.AddString("url",
			config.InitCheck() == B_OK ? config.BaseURL() : BString());
		if (names != NULL && urls != NULL && config.InitCheck() == B_OK) {
			names->Add(config.Name());
			urls->Add(config.BaseURL());
		}
	}
}


static bool
find_config(const BMessage& configs, const char* name, const void** data,
	ssize_t* size)
{
	const char* found;
	for (int32 i = 0; configs.FindString("name", i, &found) == B_OK; i++) {
		if (strcmp(found, name) == 0) {
			return configs.FindData("data", B_RAW_TYPE, i, data, size)
				== B_OK;
		}
	}
	return false;
}


/*!	The rows a state shows: the remembered list, and the repositories that
	are on but not in it (a computer whose list file was never written).
*/
static void
effective_list(const RepositoryState& state, BStringList& names,
	BStringList& urls)
{
	names = state.names;
	urls = state.urls;
	const char* url;
	for (int32 i = 0; state.configs.FindString("url", i, &url) == B_OK; i++) {
		if (url[0] == '\0' || urls.HasString(url))
			continue;
		names.Add(state.configs.GetString("name", i, ""));
		urls.Add(url);
	}
}


//	#pragma mark - the box column


class RepoCheckField : public BField {
public:
								RepoCheckField()
									:
									fOn(false),
									fActive(false)
								{
								}

			bool				fOn;
			bool				fActive;
};


class RepoCheckColumn : public BColumn {
public:
								RepoCheckColumn(float width,
									BHandler* target)
									:
									BColumn(width, width, width,
										B_ALIGN_CENTER),
									fTarget(target)
								{
									SetWantsEvents(true);
								}

	virtual	void				DrawField(BField* field, BRect rect,
									BView* parent)
								{
									RepoCheckField* check
										= dynamic_cast<RepoCheckField*>(field);
									if (check == NULL)
										return;
									font_height height;
									parent->GetFontHeight(&height);
									float side = floorf(height.ascent
										+ height.descent);
									if (side > rect.Height() - 2)
										side = rect.Height() - 2;
									BRect box(0, 0, side, side);
									box.OffsetTo(
										floorf(rect.left + (rect.Width()
											- side) / 2),
										floorf(rect.top + (rect.Height()
											- side) / 2));
									uint32 flags = 0;
									if (check->fOn)
										flags |= BControlLook::B_ACTIVATED;
									if (!check->fActive)
										flags |= BControlLook::B_DISABLED;
									rgb_color base = ui_color(
										B_CONTROL_BACKGROUND_COLOR);
									parent->PushState();
									be_control_look->DrawCheckBox(parent, box,
										rect, base, flags);
									parent->PopState();
								}

	virtual	void				MouseDown(BColumnListView* parent, BRow* row,
									BField* field, BRect fieldRect,
									BPoint point, uint32 buttons)
								{
									(void)parent;
									(void)field;
									(void)fieldRect;
									(void)point;
									if ((buttons & B_PRIMARY_MOUSE_BUTTON)
										== 0) {
										return;
									}
									BMessage toggle(kMsgRepoToggle);
									toggle.AddPointer("row", row);
									BMessenger(fTarget).SendMessage(&toggle);
								}

	virtual	bool				AcceptsField(const BField* field) const
								{
									return dynamic_cast<const RepoCheckField*>(
										field) != NULL;
								}

private:
			BHandler*			fTarget;
				// the tab, which owns the list and so this column
};


class RepoListView : public BColumnListView {
public:
								RepoListView()
									:
									BColumnListView("repositories",
										B_NAVIGABLE, B_FANCY_BORDER, true)
								{
								}

	virtual	void				KeyDown(const char* bytes, int32 numBytes)
								{
									if (numBytes > 0 && bytes[0] == B_SPACE) {
										BMessage toggle(kMsgRepoToggle);
										toggle.AddPointer("row",
											CurrentSelection());
										Messenger().SendMessage(&toggle);
										return;
									}
									if (numBytes > 0 && bytes[0] == B_DELETE) {
										Messenger().SendMessage(
											kMsgRepoRemove);
										return;
									}
									BColumnListView::KeyDown(bytes, numBytes);
								}
};


//	#pragma mark - the refresh thread


struct RefreshData {
	BMessenger	target;
	BStringList	names;
};


static status_t
refresh_thread(void* cookie)
{
	RefreshData* data = static_cast<RefreshData*>(cookie);
	for (int32 i = 0; i < data->names.CountStrings(); i++) {
		const BString& name = data->names.StringAt(i);
		BPackageKit::BPackageRoster roster;
		BPackageKit::BRepositoryConfig config;
		status_t status = roster.GetRepositoryConfig(name, &config);
		if (status == B_OK) {
			DecisionProvider decisionProvider;
			JobStateListener listener;
			BPackageKit::BContext context(decisionProvider, listener);
			BPackageKit::BRefreshRepositoryRequest request(context, config);
			status = request.Process();
		}
		BMessage done(kMsgRepoRefreshDone);
		done.AddString("name", name);
		done.AddBool("ok", status == B_OK);
		data->target.SendMessage(&done);
	}
	delete data;
	return B_OK;
}


//	#pragma mark - RepositoryState


RepositoryState::RepositoryState()
	:
	channelKnown(false),
	channelOn(false)
{
}


//	#pragma mark - RepositoriesTab


RepositoriesTab::RepositoriesTab(SettingsContext* context, BHandler* page)
	:
	BGroupView("repositories tab", B_VERTICAL, px(8)),
	fContext(context),
	fPage(page),
	fTaskLooper(NULL),
	fAddWindow(NULL),
	fR5Row(NULL),
	fChannelKnown(false),
	fPendingRemove(NULL),
	fModified(false),
	fDefaultsDiffer(false),
	fHaveOpened(false),
	fHaveDefaults(false)
{
	fList = new RepoListView();
	fList->SetSelectionMode(B_SINGLE_SELECTION_LIST);
	fList->SetSortingEnabled(false);
	fList->SetSelectionMessage(new BMessage(kMsgRepoSelection));
	fList->SetInvocationMessage(new BMessage(kMsgRepoInvoked));
	fList->SetExplicitMinSize(BSize(B_SIZE_UNSET, px(90)));

	float boxWidth = px(30);
	fList->AddColumn(new RepoCheckColumn(boxWidth, this),
		kCheckField);
	fList->AddColumn(new BStringColumn(B_TRANSLATE("Name"), px(190), px(80),
		px(600), B_TRUNCATE_END), kNameColumn);
	fList->AddColumn(new BStringColumn(B_TRANSLATE("Address"), px(300),
		px(100), px(2000), B_TRUNCATE_MIDDLE), kUrlColumn);
	fList->AddColumn(new BStringColumn(B_TRANSLATE("Status"), px(110),
		px(60), px(300), B_TRUNCATE_END), kStatusField);

	fAdd = new BButton("add", B_TRANSLATE("Add…"), new BMessage(kMsgRepoAdd));
	fRemove = new BButton("remove", B_TRANSLATE("Remove"),
		new BMessage(kMsgRepoRemove));
	fRefresh = new BButton("refresh", B_TRANSLATE("Refresh"),
		new BMessage(kMsgRepoRefresh));

	BLayoutBuilder::Group<>(this)
		.Add(new BStringView("repositories text",
			B_TRANSLATE("Where R5 gets its software and updates. Turn a "
				"repository off to stop using it.")))
		.Add(new BAppearanceKit::BOverlayScrollView("repositories scroll",
			fList, 0, false, true, B_NO_BORDER), 1.0f)
		.AddGroup(B_HORIZONTAL, px(8))
			.Add(fAdd)
			.Add(fRemove)
			.AddGlue()
			.Add(fRefresh)
		.End();

	_ReadState(fOpened);
	fHaveOpened = true;

	BPath defaults;
	if (find_directory(B_SYSTEM_NONPACKAGED_DATA_DIRECTORY, &defaults) == B_OK
		&& defaults.Append(kDefaultsFolder) == B_OK) {
		read_config_folder(defaults, fDefaults.configs, &fDefaults.names,
			&fDefaults.urls);
		fHaveDefaults = !fDefaults.configs.IsEmpty();
		const char* name;
		for (int32 i = 0;
				fDefaults.configs.FindString("name", i, &name) == B_OK; i++) {
			const void* data;
			ssize_t size;
			if (fDefaults.configs.FindData("data", B_RAW_TYPE, i, &data,
					&size) == B_OK) {
				_Remember(name, fDefaults.configs.GetString("url", i, ""),
					data, size);
			}
		}
	}
	fDefaults.channelOn = true;

	const char* name;
	for (int32 i = 0; fOpened.configs.FindString("name", i, &name) == B_OK;
			i++) {
		const void* data;
		ssize_t size;
		if (fOpened.configs.FindData("data", B_RAW_TYPE, i, &data, &size)
				== B_OK) {
			_Remember(name, fOpened.configs.GetString("url", i, ""), data,
				size);
		}
	}

	_InitList();
}


RepositoriesTab::~RepositoriesTab()
{
	if (fTaskLooper != NULL) {
		fTaskLooper->Lock();
		fTaskLooper->Quit();
	}
	if (fAddWindow != NULL && fAddWindow->Lock())
		fAddWindow->Quit();
}


void
RepositoriesTab::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fList->SetTarget(this);
	fAdd->SetTarget(this);
	fRemove->SetTarget(this);
	fRefresh->SetTarget(this);
	if (fTaskLooper == NULL)
		fTaskLooper = new TaskLooper(BMessenger(this));
	_Changed();
}


void
RepositoriesTab::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRepoToggle:
		{
			RepoRow* row = NULL;
			if (message->FindPointer("row", (void**)&row) == B_OK
				&& _IsRow(row)) {
				fList->DeselectAll();
				fList->AddToSelection(row);
				_Toggle(row);
			}
			break;
		}

		case kMsgRepoInvoked:
		{
			// Haiku's Repositories turns the row on or off as well.
			RepoRow* row = _SelectedRow();
			if (row != NULL)
				_Toggle(row);
			break;
		}

		case kMsgRepoSelection:
			UpdateControls();
			break;

		case kMsgRepoAdd:
			if (fAddWindow != NULL) {
				fAddWindow->Activate();
				break;
			}
			if (fContext == NULL || !fContext->AdminChangeAllowed())
				break;
			fAddWindow = new AddRepoWindow(Window()->Frame(), BMessenger(this));
			break;

		case ADD_REPO_URL:
		{
			BString url;
			if (message->FindString(key_url, &url) == B_OK)
				_AddManualRepository(url);
			break;
		}

		case ADD_WINDOW_CLOSED:
			fAddWindow = NULL;
			break;

		case kMsgRepoRemove:
		{
			RepoRow* row = _SelectedRow();
			if (row != NULL && fRemove->IsEnabled())
				_Remove(row);
			break;
		}

		case kMsgRepoRemoveAnswer:
		{
			RepoRow* row = NULL;
			if (message->GetInt32("which", 1) != 0
				|| message->FindPointer("row", (void**)&row) != B_OK
				|| !_IsRow(row) || row == fR5Row
				|| fContext == NULL || !fContext->AdminChangeAllowed()) {
				break;
			}
			if (row->IsEnabled()) {
				// Off first, through the Package Kit; the row goes when the
				// task is done.
				fPendingRemove = row;
				_TurnOff(row);
			} else {
				fList->RemoveRow(row);
				delete row;
				_SaveList();
				_FindSiblings();
				_Changed();
			}
			break;
		}

		case kMsgRepoR5OffAnswer:
			if (message->GetInt32("which", 0) == 1
				&& fContext != NULL && fContext->AdminChangeAllowed()) {
				_Report(r5_update_set_channel(false));
				BMessenger(fPage).SendMessage(kMsgRepositoriesChannelChanged);
			}
			break;

		case kMsgRepoRefresh:
			_Refresh();
			break;

		case kMsgRepoRefreshDone:
		{
			const char* name = message->GetString("name", NULL);
			if (name == NULL)
				break;
			fRefreshPending.Remove(name);
			fRefreshResult.RemoveName(name);
			fRefreshResult.AddBool(name, message->GetBool("ok", false));
			for (int32 i = 0; i < fList->CountRows(); i++) {
				RepoRow* row = dynamic_cast<RepoRow*>(fList->RowAt(i));
				if (row != NULL && row != fR5Row
					&& strcmp(row->Name(), name) == 0) {
					_UpdateRow(row);
				}
			}
			UpdateControls();
			break;
		}

		// The replies of Haiku's TaskLooper, as RepositoriesView handles
		// them.
		case TASK_STARTED:
		{
			RepoRow* row;
			if (message->FindPointer(key_rowptr, (void**)&row) == B_OK
				&& _IsRow(row)) {
				row->SetTaskState(STATE_IN_QUEUE_RUNNING);
				_UpdateRow(row);
			}
			break;
		}

		case TASK_COMPLETED_WITH_ERRORS:
		{
			BString details;
			if (message->FindString(key_details, &details) == B_OK) {
				BAlert* alert = new BAlert("error", details.String(),
					kOKLabel.String(), NULL, NULL, B_WIDTH_AS_USUAL,
					B_STOP_ALERT);
				alert->Go(NULL);
			}
			_TaskCompleted(message, true);
			break;
		}

		case TASK_COMPLETED:
			_TaskCompleted(message, false);
			break;

		case TASK_CANCELED:
			_TaskCompleted(message, true);
			break;

		case kMsgRefreshPage:
			UpdateControls();
			break;

		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
RepositoriesTab::SetChannelStatus(const BMessage* status)
{
	bool wasOn = fChannelKnown && fChannel.GetBool("on", false);
	BString oldUrl = fChannel.GetString("url", "");
	bool oldTest = fChannel.GetBool("test", false);

	fChannel.MakeEmpty();
	const char* file = status != NULL
		? status->GetString("channel file", "none") : "none";
	bool on = strcmp(file, "on") == 0;
	bool off = strcmp(file, "off") == 0;
	fChannelKnown = status != NULL;
	if (on || off) {
		bool test = on ? status->GetBool("test", false)
			: status->GetBool("off test", false);
		const char* url = on ? status->GetString("channel", "")
			: status->GetString("off channel", "");
		fChannel.AddBool("on", on);
		fChannel.AddBool("test", test);
		fChannel.AddString("url", url);
		fChannel.AddString("state",
			status->GetString("state", R5_UPDATE_STATE_OFF));
		fChannel.AddInt64("last check", status->GetInt64("last check", 0));
	}
	if (!fOpened.channelKnown && fChannelKnown && (on || off)) {
		fOpened.channelKnown = true;
		fOpened.channelOn = on;
	}

	bool present = on || off;
	BString url = fChannel.GetString("url", "");
	if (fR5Row != NULL && (!present || url != oldUrl
			|| fChannel.GetBool("test", false) != oldTest)) {
		bool selected = fList->CurrentSelection() == fR5Row;
		fList->RemoveRow(fR5Row);
		delete fR5Row;
		fR5Row = NULL;
		if (present)
			_UpdateR5Row();
		if (selected && fR5Row != NULL)
			fList->AddToSelection(fR5Row);
	} else if (present)
		_UpdateR5Row();

	if (wasOn != (fChannelKnown && on))
		_Changed();
	else
		UpdateControls();
}


void
RepositoriesTab::_UpdateR5Row()
{
	if (fR5Row == NULL) {
		BString name(B_TRANSLATE("R5 Operating System"));
		if (fChannel.GetBool("test", false))
			name << " " << B_TRANSLATE("(test channel)");
		fR5Row = new RepoRow(name.String(),
			fChannel.GetString("url", ""), fChannel.GetBool("on", false));
		fR5Row->SetField(new RepoCheckField(), kCheckField);
		fR5Row->SetField(new BStringField(""), kStatusField);
		fList->AddRow(fR5Row, (int32)0);
	}
	fR5Row->SetEnabled(fChannel.GetBool("on", false));
	_UpdateRow(fR5Row);
}


void
RepositoriesTab::UpdateControls()
{
	bool admin = fContext != NULL && fContext->AdminChangeAllowed();
	RepoRow* row = _SelectedRow();
	bool rowBusy = row != NULL && row->TaskState() != STATE_NOT_IN_QUEUE;
	r5_admin_enable_locked(fAdd, true, admin);
	// The R5 row can only be turned off (owner, 19 Dec 2026).
	r5_admin_enable_locked(fRemove, row != NULL && row != fR5Row && !rowBusy,
		admin);
	r5_admin_enable_locked(fRefresh, fRefreshPending.IsEmpty(), admin);
	for (int32 i = 0; i < fList->CountRows(); i++) {
		RepoRow* each = dynamic_cast<RepoRow*>(fList->RowAt(i));
		if (each != NULL)
			_UpdateRow(each);
	}
}


void
RepositoriesTab::_UpdateRow(RepoRow* row)
{
	bool admin = fContext != NULL && fContext->AdminChangeAllowed();
	bool busy = row->TaskState() != STATE_NOT_IN_QUEUE;
	BString status;
	bool on = row->IsEnabled();
	if (row == fR5Row) {
		const char* state = fChannel.GetString("state", R5_UPDATE_STATE_OFF);
		if (!on)
			status = B_TRANSLATE("Off");
		else if (strcmp(state, R5_UPDATE_STATE_CHECKING) == 0
			|| strcmp(state, R5_UPDATE_STATE_DOWNLOADING) == 0
			|| strcmp(state, R5_UPDATE_STATE_INSTALLING) == 0
			|| strcmp(state, R5_UPDATE_STATE_RESTARTING) == 0) {
			status = B_TRANSLATE("Working…");
		} else if (strcmp(state, R5_UPDATE_STATE_FAILED) == 0)
			status = B_TRANSLATE("Not reachable");
		else if (strcmp(state, R5_UPDATE_STATE_IDLE) == 0
			&& fChannel.GetInt64("last check", 0) > 0) {
			status = B_TRANSLATE("Up to date");
		} else
			status = B_TRANSLATE("On");
	} else if (busy || fRefreshPending.HasString(row->Name()))
		status = B_TRANSLATE("Working…");
	else if (!on)
		status = B_TRANSLATE("Off");
	else if (fRefreshResult.HasBool(row->Name())) {
		status = fRefreshResult.GetBool(row->Name(), false)
			? B_TRANSLATE("Up to date") : B_TRANSLATE("Not reachable");
	} else
		status = B_TRANSLATE("On");

	RepoCheckField* check
		= dynamic_cast<RepoCheckField*>(row->GetField(kCheckField));
	if (check != NULL) {
		check->fOn = on;
		check->fActive = admin && !busy;
	}
	BStringField* text
		= dynamic_cast<BStringField*>(row->GetField(kStatusField));
	if (text != NULL)
		text->SetString(status.String());
	if (fList->IndexOf(row) >= 0)
		fList->UpdateRow(row);
}


//	#pragma mark - the list, as Haiku's RepositoriesView


void
RepositoriesTab::_InitList()
{
	// Rows are what the task looper works on; never while it works.
	if (_Busy())
		return;
	fList->Clear();
	fR5Row = NULL;
	fPendingRemove = NULL;
	if (fChannelKnown && fChannel.HasBool("on"))
		_UpdateR5Row();

	int32 count;
	BStringList names, urls;
	if (fSettings.GetRepositories(count, names, urls) == B_OK) {
		for (int32 i = 0; i < count; i++)
			_AddRepo(names.StringAt(i), urls.StringAt(i), false);
	}

	BStringList repositoryNames;
	BPackageKit::BPackageRoster roster;
	if (roster.GetRepositoryNames(repositoryNames) == B_OK) {
		for (int32 i = 0; i < repositoryNames.CountStrings(); i++) {
			const BString& name = repositoryNames.StringAt(i);
			BPackageKit::BRepositoryConfig config;
			if (roster.GetRepositoryConfig(name, &config) == B_OK)
				_AddRepo(name, config.BaseURL(), true);
		}
	}
	_FindSiblings();
	UpdateControls();
}


RepoRow*
RepositoriesTab::_AddRepo(const BString& name, const BString& url,
	bool enabled)
{
	BUrl repoUrl(url, true);
	if (!repoUrl.IsValid())
		return NULL;
	for (int32 i = 0; i < fList->CountRows(); i++) {
		RepoRow* row = dynamic_cast<RepoRow*>(fList->RowAt(i));
		if (row == NULL || row == fR5Row)
			continue;
		// Two named objects: with a temporary, "==" compares the addresses of
		// the two strings (operator const char*()).
		BUrl rowUrl(row->Url(), true);
		if (repoUrl == rowUrl) {
			if (name != row->Name())
				row->SetName(name.String());
			row->SetEnabled(enabled);
			_UpdateRow(row);
			return row;
		}
	}
	RepoRow* row = new RepoRow(name.String(), url.String(), enabled);
	row->SetField(new RepoCheckField(), kCheckField);
	row->SetField(new BStringField(""), kStatusField);
	fList->AddRow(row);
	_UpdateRow(row);
	return row;
}


void
RepositoriesTab::_SaveList()
{
	if (fContext == NULL || !fContext->AdminChangeAllowed())
		return;
	BStringList names, urls;
	for (int32 i = 0; i < fList->CountRows(); i++) {
		RepoRow* row = dynamic_cast<RepoRow*>(fList->RowAt(i));
		if (row == NULL || row == fR5Row)
			continue;
		names.Add(row->Name());
		urls.Add(row->Url());
	}
	fSettings.SetRepositories(names, urls);
}


void
RepositoriesTab::_FindSiblings()
{
	BStringList found, withSiblings;
	for (int32 i = 0; i < fList->CountRows(); i++) {
		RepoRow* row = dynamic_cast<RepoRow*>(fList->RowAt(i));
		if (row == NULL || row == fR5Row
			|| kNewRepoDefaultName.Compare(row->Name()) == 0) {
			continue;
		}
		if (!found.HasString(row->Name()))
			found.Add(row->Name());
		else if (!withSiblings.HasString(row->Name()))
			withSiblings.Add(row->Name());
	}
	for (int32 i = 0; i < fList->CountRows(); i++) {
		RepoRow* row = dynamic_cast<RepoRow*>(fList->RowAt(i));
		if (row != NULL && row != fR5Row)
			row->SetHasSiblings(withSiblings.HasString(row->Name()));
	}
}


void
RepositoriesTab::_UpdateFromRepoConfig(RepoRow* row)
{
	BPackageKit::BPackageRoster roster;
	BPackageKit::BRepositoryConfig config;
	status_t status = roster.GetRepositoryConfig(row->Name(), &config);
	row->SetEnabled(status == B_OK && config.BaseURL() == row->Url());
	if (row->IsEnabled()) {
		BString data;
		if (read_small_file(config.Entry(), data) == B_OK)
			_Remember(row->Name(), row->Url(), data.String(), data.Length());
	}
	_UpdateRow(row);
}


RepoRow*
RepositoriesTab::_SelectedRow() const
{
	return dynamic_cast<RepoRow*>(fList->CurrentSelection());
}


bool
RepositoriesTab::_IsRow(RepoRow* row) const
{
	return row != NULL && fList->IndexOf(row) >= 0;
}


bool
RepositoriesTab::_Busy() const
{
	for (int32 i = 0; i < fList->CountRows(); i++) {
		RepoRow* row = dynamic_cast<RepoRow*>(fList->RowAt(i));
		if (row != NULL && row->TaskState() != STATE_NOT_IN_QUEUE)
			return true;
	}
	return false;
}


//	#pragma mark - actions


void
RepositoriesTab::_Toggle(RepoRow* row)
{
	if (fContext == NULL || row->TaskState() != STATE_NOT_IN_QUEUE)
		return;
	if (!fContext->AdminChangeAllowed()) {
		r5_admin_press_locked(this);
		return;
	}
	if (row == fR5Row) {
		if (row->IsEnabled()) {
			BAlert* alert = new BAlert(B_TRANSLATE("Turn off R5 updates"),
				B_TRANSLATE("R5 then gets no updates. You can turn it on "
					"again here."),
				B_TRANSLATE("Cancel"), B_TRANSLATE("Turn off"), NULL,
				B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			alert->Go(new BInvoker(new BMessage(kMsgRepoR5OffAnswer), this));
		} else {
			_Report(r5_update_set_channel(true));
			BMessenger(fPage).SendMessage(kMsgRepositoriesChannelChanged);
		}
		return;
	}
	if (row->IsEnabled())
		_TurnOff(row);
	else
		_TurnOn(row);
}


void
RepositoriesTab::_TurnOn(RepoRow* row)
{
	// Haiku: one address per repository name.
	if (kNewRepoDefaultName.Compare(row->Name()) != 0) {
		for (int32 i = 0; i < fList->CountRows(); i++) {
			RepoRow* other = dynamic_cast<RepoRow*>(fList->RowAt(i));
			if (other == NULL || other == row || other == fR5Row
				|| !other->IsEnabled()
				|| strcmp(other->Name(), row->Name()) != 0) {
				continue;
			}
			BAlert* alert = new BAlert("duplicate",
				B_TRANSLATE("Only one address for each repository can be "
					"on. Turn the other one off first."),
				kOKLabel.String(), NULL, NULL, B_WIDTH_AS_USUAL,
				B_STOP_ALERT);
			alert->Go(NULL);
			return;
		}
	}

	// A file this page has seen goes back as it was, without the network.
	BString name;
	const void* data;
	ssize_t size;
	if (_Remembered(row->Url(), &name, &data, &size)) {
		BString target(kConfigFolder);
		target << "/" << name;
		BString error;
		status_t status = r5_admin_write_machine_file(target.String(), data,
			(size_t)size, error);
		if (status == B_OK) {
			if (name != row->Name())
				row->SetName(name.String());
			_UpdateFromRepoConfig(row);
			_SaveList();
			_FindSiblings();
			_Changed();
		} else
			_Report(status);
		return;
	}

	// A new address: Haiku's task looper adds it, which reads the
	// repository's information from the address.
	row->SetTaskState(STATE_IN_QUEUE_WAITING);
	BMessage task(DO_TASK);
	task.AddPointer(key_rowptr, row);
	fTaskLooper->PostMessage(&task);
	_UpdateRow(row);
	UpdateControls();
}


void
RepositoriesTab::_TurnOff(RepoRow* row)
{
	// Keep the file, for turning it on again, Revert and Defaults.
	BPackageKit::BPackageRoster roster;
	BPackageKit::BRepositoryConfig config;
	if (roster.GetRepositoryConfig(row->Name(), &config) == B_OK) {
		BString data;
		if (read_small_file(config.Entry(), data) == B_OK)
			_Remember(row->Name(), row->Url(), data.String(), data.Length());
	}
	row->SetTaskState(STATE_IN_QUEUE_WAITING);
	BMessage task(DO_TASK);
	task.AddPointer(key_rowptr, row);
	fTaskLooper->PostMessage(&task);
	_UpdateRow(row);
	UpdateControls();
}


void
RepositoriesTab::_Remove(RepoRow* row)
{
	if (row == fR5Row || fContext == NULL || !fContext->AdminChangeAllowed())
		return;
	BString text(B_TRANSLATE("Remove this repository?"));
	text << "\n\n" << row->Name() << " (" << row->Url() << ")";
	BAlert* alert = new BAlert(B_TRANSLATE("Remove"), text.String(),
		kRemoveLabel.String(), kCancelLabel.String(), NULL, B_WIDTH_AS_USUAL,
		B_WARNING_ALERT);
	alert->SetShortcut(1, B_ESCAPE);
	BMessage* answer = new BMessage(kMsgRepoRemoveAnswer);
	answer->AddPointer("row", row);
	alert->Go(new BInvoker(answer, this));
}


void
RepositoriesTab::_AddManualRepository(const BString& url)
{
	if (fContext == NULL || !fContext->AdminChangeAllowed())
		return;
	BUrl newUrl(url, true);
	if (!newUrl.IsValid())
		return;
	for (int32 i = 0; i < fList->CountRows(); i++) {
		RepoRow* row = dynamic_cast<RepoRow*>(fList->RowAt(i));
		if (row == NULL)
			continue;
		BUrl rowUrl(row->Url(), true);
		if (newUrl == rowUrl) {
			BAlert* alert = new BAlert("duplicate",
				B_TRANSLATE("This repository address is already in the "
					"list."),
				kOKLabel.String());
			alert->Go(NULL);
			return;
		}
	}
	RepoRow* row = _AddRepo(kNewRepoDefaultName, url, false);
	if (row == NULL)
		return;
	_FindSiblings();
	fList->DeselectAll();
	fList->AddToSelection(row);
	_SaveList();
	_TurnOn(row);
	_Changed();
}


void
RepositoriesTab::_Refresh()
{
	if (fContext == NULL || !fContext->AdminChangeAllowed()
		|| !fRefreshPending.IsEmpty()) {
		return;
	}
	if (fR5Row != NULL && fR5Row->IsEnabled()) {
		r5_update_check_now();
		BMessenger(fPage).SendMessage(kMsgRepositoriesChannelChanged);
	}

	RefreshData* data = new RefreshData;
	data->target = BMessenger(this);
	for (int32 i = 0; i < fList->CountRows(); i++) {
		RepoRow* row = dynamic_cast<RepoRow*>(fList->RowAt(i));
		if (row != NULL && row != fR5Row && row->IsEnabled()
			&& row->TaskState() == STATE_NOT_IN_QUEUE) {
			data->names.Add(row->Name());
		}
	}
	if (data->names.IsEmpty()) {
		delete data;
		UpdateControls();
		return;
	}
	thread_id thread = spawn_thread(refresh_thread, "refresh repositories",
		B_LOW_PRIORITY, data);
	if (thread < 0) {
		delete data;
		return;
	}
	fRefreshPending = data->names;
	fRefreshResult.MakeEmpty();
		// the thread owns "data" from here on
	resume_thread(thread);
	UpdateControls();
}


void
RepositoriesTab::_TaskCompleted(BMessage* message, bool withErrors)
{
	RepoRow* row;
	if (message->FindPointer(key_rowptr, (void**)&row) != B_OK
		|| !_IsRow(row)) {
		return;
	}
	row->SetTaskState(STATE_NOT_IN_QUEUE);
	BString name;
	if (message->FindString(key_name, &name) == B_OK
		&& kNewRepoDefaultName.Compare(row->Name()) == 0 && !name.IsEmpty()) {
		row->SetName(name.String());
	}
	_UpdateFromRepoConfig(row);
	if (withErrors || row->HasSiblings()) {
		// As Haiku: unsure what changed, so every row is read again.
		for (int32 i = 0; i < fList->CountRows(); i++) {
			RepoRow* other = dynamic_cast<RepoRow*>(fList->RowAt(i));
			if (other != NULL && other != fR5Row && other != row
				&& other->TaskState() == STATE_NOT_IN_QUEUE) {
				_UpdateFromRepoConfig(other);
			}
		}
	}
	if (row == fPendingRemove) {
		fPendingRemove = NULL;
		if (!row->IsEnabled()) {
			fList->RemoveRow(row);
			delete row;
		}
	}
	_SaveList();
	_FindSiblings();
	_Changed();
}


void
RepositoriesTab::_Report(status_t status)
{
	if (status == B_OK)
		return;
	BString text;
	if (status == B_NOT_ALLOWED || status == B_PERMISSION_DENIED)
		text = B_TRANSLATE("Only an administrator can do that.");
	else if (status == B_NAME_NOT_FOUND)
		text = B_TRANSLATE("The update service is not running.");
	else {
		text.SetToFormat(B_TRANSLATE("That did not work: %s"),
			strerror(status));
	}
	BAlert* alert = new BAlert(B_TRANSLATE("Repositories"), text.String(),
		kOKLabel.String(), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
	alert->Go(NULL);
}


//	#pragma mark - remembered files


void
RepositoriesTab::_Remember(const BString& name, const BString& url,
	const void* data, ssize_t size)
{
	if (url.IsEmpty() || data == NULL || size <= 0)
		return;
	const char* found;
	for (int32 i = 0; fKnown.FindString("url", i, &found) == B_OK; i++) {
		if (url == found) {
			fKnown.ReplaceString("name", i, name);
			fKnown.ReplaceData("data", B_RAW_TYPE, i, data, size);
			return;
		}
	}
	fKnown.AddString("url", url);
	fKnown.AddString("name", name);
	fKnown.AddData("data", B_RAW_TYPE, data, size, false);
}


bool
RepositoriesTab::_Remembered(const BString& url, BString* name,
	const void** data, ssize_t* size) const
{
	const char* found;
	for (int32 i = 0; fKnown.FindString("url", i, &found) == B_OK; i++) {
		if (url == found) {
			*name = fKnown.GetString("name", i, "");
			return !name->IsEmpty() && fKnown.FindData("data", B_RAW_TYPE, i,
				data, size) == B_OK;
		}
	}
	return false;
}


//	#pragma mark - Revert and Defaults


status_t
RepositoriesTab::_ReadState(RepositoryState& state) const
{
	state.names.MakeEmpty();
	state.urls.MakeEmpty();
	state.configs.MakeEmpty();
	int32 count;
	RepositoriesSettings settings;
	settings.GetRepositories(count, state.names, state.urls);
	BPath folder;
	status_t status = config_folder(folder);
	if (status == B_OK)
		read_config_folder(folder, state.configs, NULL, NULL);
	state.channelKnown = fChannelKnown && fChannel.HasBool("on");
	state.channelOn = fChannel.GetBool("on", false);
	return status;
}


bool
RepositoriesTab::_Same(const RepositoryState& a, const RepositoryState& b)
	const
{
	BStringList namesA, urlsA, namesB, urlsB;
	effective_list(a, namesA, urlsA);
	effective_list(b, namesB, urlsB);
	if (urlsA.CountStrings() != urlsB.CountStrings())
		return false;
	for (int32 i = 0; i < urlsA.CountStrings(); i++) {
		if (!urlsB.HasString(urlsA.StringAt(i)))
			return false;
	}

	int32 countA = 0, countB = 0;
	type_code type;
	a.configs.GetInfo("name", &type, &countA);
	b.configs.GetInfo("name", &type, &countB);
	if (countA != countB)
		return false;
	const char* name;
	for (int32 i = 0; a.configs.FindString("name", i, &name) == B_OK; i++) {
		const void* dataA;
		const void* dataB;
		ssize_t sizeA, sizeB;
		if (a.configs.FindData("data", B_RAW_TYPE, i, &dataA, &sizeA) != B_OK
			|| !find_config(b.configs, name, &dataB, &sizeB)
			|| sizeA != sizeB || memcmp(dataA, dataB, sizeA) != 0) {
			return false;
		}
	}

	if (a.channelKnown && b.channelKnown && a.channelOn != b.channelOn)
		return false;
	return true;
}


status_t
RepositoriesTab::_Apply(const RepositoryState& target)
{
	if (fContext == NULL || !fContext->AdminChangeAllowed())
		return B_NOT_ALLOWED;
	if (_Busy() || !fRefreshPending.IsEmpty())
		return B_BUSY;

	RepositoryState current;
	_ReadState(current);
	status_t result = B_OK;

	// Off: the repositories the target does not have, through the Package
	// Kit as Haiku's task looper does.
	const char* name;
	for (int32 i = 0; current.configs.FindString("name", i, &name) == B_OK;
			i++) {
		const void* data;
		ssize_t size;
		if (find_config(target.configs, name, &data, &size))
			continue;
		const void* oldData;
		ssize_t oldSize;
		if (current.configs.FindData("data", B_RAW_TYPE, i, &oldData,
				&oldSize) == B_OK) {
			_Remember(name, current.configs.GetString("url", i, ""), oldData,
				oldSize);
		}
		DecisionProvider decisionProvider;
		JobStateListener listener;
		BPackageKit::BContext context(decisionProvider, listener);
		BPackageKit::DropRepositoryRequest request(context, BString(name));
		status_t status = request.Process();
		if (status != B_OK && result == B_OK)
			result = status;
	}

	// On: the target's files, as they were.
	for (int32 i = 0; target.configs.FindString("name", i, &name) == B_OK;
			i++) {
		const void* data;
		ssize_t size;
		if (target.configs.FindData("data", B_RAW_TYPE, i, &data, &size)
				!= B_OK) {
			continue;
		}
		const void* currentData;
		ssize_t currentSize;
		if (find_config(current.configs, name, &currentData, &currentSize)
			&& currentSize == size && memcmp(currentData, data, size) == 0) {
			continue;
		}
		BString file(kConfigFolder);
		file << "/" << name;
		BString error;
		status_t status = r5_admin_write_machine_file(file.String(), data,
			(size_t)size, error);
		if (status != B_OK && result == B_OK)
			result = status;
	}

	// The remembered list.
	BStringList names, urls;
	effective_list(target, names, urls);
	fSettings.SetRepositories(names, urls);

	// The R5 channel.
	if (target.channelKnown && fChannel.HasBool("on")
		&& fChannel.GetBool("on", false) != target.channelOn) {
		status_t status = r5_update_set_channel(target.channelOn);
		if (status != B_OK && result == B_OK)
			result = status;
		BMessenger(fPage).SendMessage(kMsgRepositoriesChannelChanged);
	}

	fRefreshResult.MakeEmpty();
	_InitList();
	_Changed();
	return result;
}


status_t
RepositoriesTab::Revert()
{
	return _Apply(fOpened);
}


status_t
RepositoriesTab::ApplyDefaults()
{
	if (!fHaveDefaults)
		return B_ENTRY_NOT_FOUND;
	RepositoryState defaults = fDefaults;
	defaults.channelKnown = fChannel.HasBool("on");
	return _Apply(defaults);
}


bool
RepositoriesTab::IsModified() const
{
	return fModified;
}


bool
RepositoriesTab::CanApplyDefaults() const
{
	return fHaveDefaults && fDefaultsDiffer;
}


bool
RepositoriesTab::IsBusy() const
{
	return _Busy() || !fRefreshPending.IsEmpty();
}


void
RepositoriesTab::SaveOpened(BMessage* state) const
{
	state->AddStrings("names", fOpened.names);
	state->AddStrings("urls", fOpened.urls);
	state->AddMessage("configs", &fOpened.configs);
	state->AddBool("channel known", fOpened.channelKnown);
	state->AddBool("channel on", fOpened.channelOn);
	state->AddMessage("known", &fKnown);
}


void
RepositoriesTab::RestoreOpened(const BMessage& state)
{
	RepositoryState opened;
	BMessage known;
	if (state.FindMessage("configs", &opened.configs) != B_OK
		|| state.FindMessage("known", &known) != B_OK) {
		return;
	}
	state.FindStrings("names", &opened.names);
	state.FindStrings("urls", &opened.urls);
	opened.channelKnown = state.GetBool("channel known", false);
	opened.channelOn = state.GetBool("channel on", false);
	fOpened = opened;
	fKnown = known;
	_Changed();
}


void
RepositoriesTab::_Changed()
{
	RepositoryState current;
	_ReadState(current);
	fModified = fHaveOpened && !_Same(current, fOpened);
	RepositoryState defaults = fDefaults;
	defaults.channelKnown = fChannel.HasBool("on");
	fDefaultsDiffer = fHaveDefaults && !_Same(current, defaults);
	UpdateControls();
	if (fContext != NULL)
		fContext->NotifyChanged("softwareupdate");
}


/*static*/ bool
RepositoriesTab::MatchesSearch(const char* text, const char* pageWords)
{
	if (text == NULL || text[0] == '\0')
		return false;
	BString words(B_TRANSLATE_COMMENT(
		"repositories repository package sources software sources pkgman",
		"Search words of the Repositories tab, separated by spaces. Keep the "
		"English words and add words in your language."));
	words << " repositories repository pkgman";
	if (words.IFindFirst(text) < 0)
		return false;
	return pageWords == NULL || BString(pageWords).IFindFirst(text) < 0;
}
