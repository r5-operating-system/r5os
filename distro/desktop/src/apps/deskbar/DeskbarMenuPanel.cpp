/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The Deskbar menu of the R5 styles (docs/design/DESKBAR-MENU.md, issue
	#5695). From top to bottom: the search field, one row of six pinned
	apps, Recent, the All apps button and the account card. Typing puts the
	results in place of the middle; All apps puts one A to Z list there.

	The pieces are the existing ones: the look of DeskbarStyle.cpp, the
	glass of BAppearanceKit, the session messages of BarApp (lock, switch,
	log out, shut down), the registrar's recent lists, the Deskbar menu
	folders and r5_settings_find_pages(). The pinned apps are a folder of
	links, ~/config/settings/deskbar/pinned, in the order of the int32
	attribute "R5:pin-order" (decision D1).
*/


#include "DeskbarMenuPanel.h"

#include <algorithm>
#include <new>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include <driver_settings.h>

#include <Autolock.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Collator.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Locale.h>
#include <LocaleRoster.h>
#include <Locker.h>
#include <MenuItem.h>
#include <Message.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <NodeMonitor.h>
#include <Messenger.h>
#include <Node.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Region.h>
#include <Roster.h>
#include <Screen.h>
#include <String.h>
#include <SymLink.h>
#include <TextField.h>
#include <TextView.h>
#include <ToolTip.h>
#include <ToolTipManager.h>
#include <View.h>
#include <Window.h>

#include <R5Admin.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <WindowEffects.h>

#include "BarApp.h"
#include "BarSettings.h"
#include "BarView.h"
#include "DeskbarMenu.h"
#include "DeskbarStyle.h"
#include "DeskbarUtils.h"
#include "SleepItems.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DeskbarMenu"


namespace R5Deskbar {


// #pragma mark - Who can switch


bool
CanSwitchUser()
{
	// Fast user switching: "Switch user…" only when more than one listed
	// account exists (matching count_listed_accounts(); never for the
	// guest). Moved here from TDeskbarMenu, which uses it too.
	if (r5_admin_is_system_guest(getuid()))
		return false;
	int32 accountCount = 0;
	setpwent();
	while (struct passwd* pw = getpwent()) {
		if (pw->pw_name == NULL || pw->pw_name[0] == '\0')
			continue;
		if (strcmp(pw->pw_name, "sshd") == 0
			|| strcmp(pw->pw_name, "nobody") == 0
			|| strcmp(pw->pw_name, "ftp") == 0
			|| strcmp(pw->pw_name, "root") == 0
			|| strcmp(pw->pw_name, "guest") == 0) {
			continue;
		}
		// Home layout (owner, 9 Dec 2026): a person lives in
		// /boot/home/users/<name>; /boot/home is the administrator of a
		// disk from before, until its first sign-in moves it. The same
		// rule as is_listed_account() in Login; the shared folder in
		// /boot/home/users is no one's home (10 Dec 2026).
		if (!r5_admin_is_account_home(pw->pw_dir))
			continue;
		if (pw->pw_shell != NULL
			&& (strcmp(pw->pw_shell, "false") == 0
				|| strcmp(pw->pw_shell, "/bin/false") == 0
				|| strcmp(pw->pw_shell, "/sbin/nologin") == 0)) {
			continue;
		}
		if (pw->pw_passwd != NULL && pw->pw_passwd[0] == '!')
			continue;
		accountCount++;
	}
	endpwent();
	struct stat guestSt;
	if (lstat("/boot/system/settings/r5-guest-enabled", &guestSt) == 0
		&& S_ISREG(guestSt.st_mode) && guestSt.st_uid == 0
		&& (guestSt.st_mode & (S_IWGRP | S_IWOTH)) == 0) {
		FILE* gf = fopen("/boot/system/settings/r5-guest-enabled", "r");
		if (gf != NULL) {
			char gbuf[8];
			if (fgets(gbuf, sizeof(gbuf), gf) != NULL && gbuf[0] == '1')
				accountCount++;
			fclose(gf);
		}
	}
	return accountCount > 1;
}


void
PrepareMenuPanel()
{
	// Asking for no page starts settings-index when the index is
	// missing, in another language or older than the add-ons, so the first
	// search already finds Settings pages (lead's QEMU run 4).
	BMessage pages;
	r5_settings_find_pages(NULL, &pages);
}


bool
UseMenuPanel()
{
	return Modern() && !InstallerMode();
}


}	// namespace R5Deskbar


using namespace R5Deskbar;


namespace {


const uint32 kMsgSearch = 'R5ms';
const uint32 kMsgPin = 'R5mp';
const uint32 kMsgUnpin = 'R5mu';
const uint32 kMsgCheckActive = 'R5mc';

const int32 kPinnedCount = 6;
const int32 kRecentCount = 5;
const char* kPinOrderAttribute = "R5:pin-order";

// The default pinned apps (owner, 18 Dec 2026): Settings, Tracker (Home),
// Aomi, Doubles, MediaPlayer, Writan. NULL is the Home folder.
const char* kDefaultPinned[] = {
	"application/x-vnd.R5OS-Settings",
	NULL,
	"application/x-vnd.R5-Aomi",
	"application/x-vnd.R5-Doubles",
	"application/x-vnd.Haiku-MediaPlayer",
	"application/x-vnd.R5-Writan"
};

// The folders of the Deskbar menu whose apps are listed. Their names on
// disk; LocalizedFolders.h has them for the catalog.
const char* kAppFolders[] = { "Applications", "Demos", "Games" };
const char* kAppletFolder = "Desktop applets";

// Settings is an item of its own at the top of the Deskbar menu, not a link
// in those folders, so search and All apps add it by its signature (#5709).
const char* kSettingsSignature = "application/x-vnd.R5OS-Settings";


enum {
	kKindApp = 0,
	kKindDocument,
	kKindFolder,
	kKindPage
};


struct PanelItem {
								PanelItem()
									:
									pinned(false),
									applet(false),
									kind(kKindApp),
									time(0),
									icon(NULL),
									bigIcon(NULL),
									iconTried(false),
									bigIconTried(false)
								{
								}
								~PanelItem()
								{
									delete icon;
									delete bigIcon;
								}

			entry_ref			ref;
				// what opens: the target of a link
			entry_ref			link;
				// the link in the pinned folder
			bool				pinned;
			bool				applet;
				// a desktop applet (All apps shows it only when asked)
			int32				kind;
			BString				name;
			BString				page;
				// a Settings page id
			BString				keywords;
				// another name search finds the item by
			bigtime_t			time;
			BBitmap*			icon;
			BBitmap*			bigIcon;
			bool				iconTried;
			bool				bigIconTried;
};


enum {
	kRowItem = 0,
	kRowHeader,
	kRowBack,
	kRowEmpty
};


struct PanelRow {
			int32				type;
			PanelItem*			item;
			BString				text;
			float				top;
			float				height;
};


enum {
	kModeHome = 0,
	kModeSearch,
	kModeAllApps
};


// What is under the mouse, or selected with the keyboard
enum {
	kTargetNone = 0,
	kTargetPinned,
	kTargetRecent,
	kTargetAllApps,
	kTargetRow,
	kTargetBack,
	kTargetLock,
	kTargetSwitch,
	kTargetLogout,
	kTargetPower,
	kTargetName
};


struct Target {
								Target(int32 what = kTargetNone,
										int32 index = -1)
									:
									what(what),
									index(index)
								{
								}
			bool				operator==(const Target& other) const
									{ return what == other.what
										&& index == other.index; }
			bool				operator!=(const Target& other) const
									{ return !(*this == other); }

			int32				what;
			int32				index;
};


BLocker sPanelLock("deskbar menu panel");
BMessenger sPanel;
bigtime_t sClosedAt = 0;


/*!	The folders the Deskbar menu shows, merged. menu_entries, which
	TBarWindow::MenusBeginning() gives the menu, is not a folder but
	Tracker's definition of a virtual folder: one "directory <path>" line per
	folder, the first the person's own (src/data/deskbar/menu_entries). As
	Tracker (VirtualDirectoryManager.cpp), /boot/home/config there means the
	config folder of whoever reads it. Folders that do not exist are left
	out.
*/
void
menu_roots(std::vector<BString>& roots)
{
	roots.clear();
	BPath path;
	BEntry entry;
	if (!(GetDeskbarSettingsDirectory(path) == B_OK
			&& path.Append(kDeskbarMenuEntriesFileName) == B_OK
			&& entry.SetTo(path.Path(), true) == B_OK && entry.Exists())
		&& !(GetDeskbarDataDirectory(path) == B_OK
			&& path.Append(kDeskbarMenuEntriesFileName) == B_OK
			&& entry.SetTo(path.Path(), true) == B_OK && entry.Exists())) {
		return;
	}
	if (entry.IsDirectory()) {
		roots.push_back(path.Path());
		return;
	}
	void* handle = load_driver_settings(path.Path());
	const driver_settings* settings = handle != NULL
		? get_driver_settings(handle) : NULL;
	BPath config;
	bool haveConfig = find_directory(B_USER_CONFIG_DIRECTORY, &config) == B_OK;
	static const char* const kOldConfig = "/boot/home/config";
	const int32 oldLength = (int32)strlen(kOldConfig);
	for (int32 i = 0; settings != NULL && i < settings->parameter_count;
			i++) {
		const driver_parameter& parameter = settings->parameters[i];
		if (strcmp(parameter.name, "directory") != 0
			|| parameter.value_count < 1) {
			continue;
		}
		BString folder(parameter.values[0]);
		if (haveConfig && folder.StartsWith(kOldConfig)
			&& (folder.Length() == oldLength || folder[oldLength] == '/')) {
			BString mapped(config.Path());
			mapped << (folder.String() + oldLength);
			folder = mapped;
		}
		BEntry check(folder.String(), true);
		if (check.IsDirectory()
			&& std::find(roots.begin(), roots.end(), folder) == roots.end()) {
			roots.push_back(folder);
		}
	}
	if (handle != NULL)
		unload_driver_settings(handle);
}


//!	The name an app or link shows: Haiku's localized name where it has one.
BString
display_name(const entry_ref& ref)
{
	BString name(ref.name);
	BString localized;
	if (BLocaleRoster::Default() != NULL
		&& BLocaleRoster::Default()->GetLocalizedFileName(localized, ref,
			true) == B_OK && localized.Length() > 0) {
		name = localized;
	}
	return name;
}


/*!	How well the search \a query fits \a item: 0 is one of its names, 1 the
	start of one, 2 a part of one, and 3 not at all. Its names are the one it
	shows, the one the file has, and the extra ones for the search. With another
	language than English the first two differ, and both have to be found (#6110).
*/
int32
search_rank(const PanelItem& item, const char* query)
{
	const char* names[] = { item.name.String(),
		item.kind == kKindApp ? item.link.name : NULL, item.keywords.String() };
	int32 rank = 3;
	for (size_t i = 0; i < B_COUNT_OF(names); i++) {
		BString name(names[i]);
		int32 at = name.IFindFirst(query);
		if (at < 0)
			continue;
		if (name.ICompare(query) == 0)
			return 0;
		rank = min_c(rank, at == 0 ? 1 : 2);
	}
	return rank;
}


status_t
pinned_directory(BPath& path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append("deskbar/pinned");
	return status;
}


void
write_pin_order(const entry_ref& link, int32 order)
{
	BNode node(&link);
	if (node.InitCheck() == B_OK) {
		node.WriteAttr(kPinOrderAttribute, B_INT32_TYPE, 0, &order,
			sizeof(order));
	}
}


//!	A link to \a target in the pinned folder, named \a name or the target's.
status_t
make_pin(BDirectory& directory, const char* targetPath, const char* name,
	int32 order)
{
	BString leaf(name);
	BString unique(leaf);
	for (int32 i = 2; directory.Contains(unique.String()) && i < 100; i++) {
		unique = leaf;
		unique << " " << i;
	}
	BSymLink link;
	status_t status = directory.CreateSymLink(unique.String(), targetPath,
		&link);
	if (status != B_OK)
		return status;
	BEntry entry(&directory, unique.String());
	entry_ref ref;
	if (entry.GetRef(&ref) == B_OK)
		write_pin_order(ref, order);
	return B_OK;
}


/*!	The first time Deskbar finds no pinned folder it makes the default set;
	an empty folder stays empty (the person unpinned everything).
*/
void
create_default_pins(const BPath& path)
{
	if (create_directory(path.Path(), 0755) != B_OK)
		return;
	BDirectory directory(path.Path());
	if (directory.InitCheck() != B_OK)
		return;
	int32 order = 0;
	for (uint32 i = 0; i < sizeof(kDefaultPinned) / sizeof(kDefaultPinned[0]);
			i++) {
		BPath target;
		BString name;
		if (kDefaultPinned[i] == NULL) {
			if (find_directory(B_USER_DIRECTORY, &target) != B_OK)
				continue;
			name = B_TRANSLATE("Home");
		} else {
			entry_ref ref;
			if (be_roster->FindApp(kDefaultPinned[i], &ref) != B_OK
				|| target.SetTo(&ref) != B_OK) {
				continue;
			}
			name = ref.name;
		}
		if (make_pin(directory, target.Path(), name.String(), order) == B_OK)
			order++;
	}
}


struct PinEntry {
			entry_ref			link;
			entry_ref			target;
			int32				order;
			BString				name;
};


bool
pin_before(const PinEntry& a, const PinEntry& b)
{
	if (a.order != b.order)
		return a.order < b.order;
	return a.name.ICompare(b.name) < 0;
}


std::vector<PinEntry>
read_pins()
{
	std::vector<PinEntry> pins;
	BPath path;
	if (pinned_directory(path) != B_OK)
		return pins;
	BEntry folder(path.Path());
	if (!folder.Exists())
		create_default_pins(path);
	BDirectory directory(path.Path());
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		PinEntry pin;
		if (entry.GetRef(&pin.link) != B_OK)
			continue;
		BEntry target(&pin.link, true);
		if (!target.Exists() || target.GetRef(&pin.target) != B_OK)
			continue;
		pin.order = INT32_MAX;
		BNode node(&pin.link);
		int32 order;
		if (node.InitCheck() == B_OK
			&& node.ReadAttr(kPinOrderAttribute, B_INT32_TYPE, 0, &order,
				sizeof(order)) == sizeof(order)) {
			pin.order = order;
		}
		pin.name = pin.link.name;
		pins.push_back(pin);
	}
	std::sort(pins.begin(), pins.end(), pin_before);
	return pins;
}


}	// namespace


// #pragma mark - TMenuPanelView


class TMenuPanelView : public BView {
public:
								TMenuPanelView(BRect frame, BRect barFrame,
									bool barLeft, bool barTop,
									bool barHorizontal);
	virtual						~TMenuPanelView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				GetToolTipAt(BPoint point, BToolTip** _tip);

			bool				HandleKey(const char* bytes);
			void				FocusSearch();
			void				Place();

private:
			float				_Pad() const { return Size(12); }
			float				_RowHeight() const { return Size(30); }
			float				_HeaderHeight() const { return Size(24); }
			float				_PinnedHeight() const { return Size(48); }
			float				_AllAppsHeight() const { return Size(34); }
			float				_CardHeight() const { return Size(56); }

			void				_LoadPinned();
			void				_LoadRecent();
			void				_LoadApps();
			bool				_IsHome(const PanelItem* item) const;
			void				_AddTopLinks(BDirectory& root);
			PanelItem*			_FindApp(const entry_ref& ref);
			void				_AddSettingsApp();
			void				_AddFolder(BDirectory& directory, int32 depth,
									bool applets);

			void				_SetMode(int32 mode);
			void				_BuildRows();
			float				_HomeBodyHeight() const;
			float				_WantedHeight() const;
			void				_Layout();

			BRect				_FieldFrame() const;
			BRect				_BodyFrame() const;
			BRect				_CardFrame() const;
			BRect				_PinnedFrame(int32 index) const;
			BRect				_RecentFrame(int32 index) const;
			BRect				_AllAppsFrame() const;
			BRect				_RowFrame(int32 index) const;
			BRect				_PictureFrame() const;
			BRect				_NameFrame() const;
			BRect				_AccountIconFrame(int32 slot) const;
			BRect				_PowerFrame() const;
			int32				_AccountSlots() const;
			int32				_AccountTarget(int32 slot) const;

			Target				_TargetAt(BPoint where) const;
			PanelItem*			_ItemFor(const Target& target) const;
			void				_Search();
			void				_Invoke(const Target& target);
			void				_Open(PanelItem* item);
			void				_PowerMenu(BPoint where);
			void				_PinMenu(PanelItem* item, BPoint where);
			void				_Pin(PanelItem* item);
			void				_Unpin(PanelItem* item);
			void				_Close();
			void				_Select(const Target& target);
			void				_MoveSelection(int32 delta);
			void				_ScrollToSelection();
			void				_ScrollBy(float delta);
			float				_ContentHeight() const;

			const BBitmap*		_Icon(PanelItem* item, bool big);
			void				_DrawItemRow(BRect frame, PanelItem* item,
									bool selected, const char* hint);
			void				_DrawHome();
			void				_DrawList();
			void				_DrawAccount();
			void				_DrawRound(BRect rect, float radius);
			bool				_Truncated(const char* text, float width,
									const BFont& font) const;

			BRect				fBarFrame;
			bool				fBarLeft;
			bool				fBarTop;
			bool				fBarHorizontal;
			BAppearanceKit::BTextField* fSearch;
			int32				fMode;
			int32				fModeBeforeSearch;
			BString				fSearched;
				// the text that the rows are for
			Target				fSelected;
			Target				fTipTarget;
			BToolTip*			fTip;
			bool				fClosing;
				// asked to quit: no tip any more
			float				fScroll;

			std::vector<PanelItem*> fPinned;
			std::vector<PanelItem*> fRecent;
			std::vector<PanelItem*> fApps;
			std::vector<PanelItem*> fPages;
			std::vector<PanelRow> fRows;
			bool				fAppsLoaded;
			bool				fShowRecent;
			bool				fAppletsInAllApps;

			BString				fAccountName;
			bool				fGuest;
			bool				fCanSwitch;
			BBitmap*			fPhoto;
			BBitmap*			fPicture;
};


class TMenuPanel : public BWindow {
public:
								TMenuPanel(TBarView* barView);
	virtual						~TMenuPanel();

	virtual	void				WindowActivated(bool active);
	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

			TMenuPanelView*		PanelView() const { return fView; }

private:
	static	filter_result		_KeyFilter(BMessage* message,
									BHandler** target, BMessageFilter* filter);

			TMenuPanelView*		fView;
			BMessageRunner*		fCheckRunner;
};


// #pragma mark - TMenuPanel


TMenuPanel::TMenuPanel(TBarView* barView)
	:
	BWindow(BRect(0, 0, R5Deskbar::Size(300) - 1, 100), "Deskbar menu",
		B_NO_BORDER_WINDOW_LOOK, B_FLOATING_ALL_WINDOW_FEEL,
		B_NOT_MOVABLE | B_NOT_CLOSABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
			| B_NOT_RESIZABLE | B_ASYNCHRONOUS_CONTROLS
			| B_WILL_ACCEPT_FIRST_CLICK | B_CLOSE_ON_ESCAPE,
		B_ALL_WORKSPACES),
	fView(NULL),
	fCheckRunner(NULL)
{
	BRect barFrame;
	bool left = false;
	bool top = true;
	if (barView != NULL && barView->Window() != NULL) {
		barFrame = barView->Window()->Frame();
		left = barView->Left();
		top = barView->Top();
	}
	bool horizontal = R5Deskbar::Layout() == kLayoutHorizontal;
	fView = new TMenuPanelView(Bounds(), barFrame, left, top, horizontal);
	AddChild(fView);
	AddCommonFilter(new BMessageFilter(B_KEY_DOWN, &_KeyFilter));
	StyleMenuWindow(this);
	fView->Place();
}


TMenuPanel::~TMenuPanel()
{
	delete fCheckRunner;
	BAutolock locker(sPanelLock);
	sPanel = BMessenger();
	sClosedAt = system_time();
}


bool
TMenuPanel::QuitRequested()
{
	BAutolock locker(sPanelLock);
	sClosedAt = system_time();
	return true;
}


void
TMenuPanel::WindowActivated(bool active)
{
	BWindow::WindowActivated(active);
	if (active) {
		fView->FocusSearch();
		return;
	}
	// A click outside closes the panel. A pop-up menu of the panel (pin,
	// power) takes the focus for a moment too: look again a little later.
	delete fCheckRunner;
	BMessage check(kMsgCheckActive);
	fCheckRunner = new BMessageRunner(BMessenger(this), &check, 150000, 1);
}


void
TMenuPanel::MessageReceived(BMessage* message)
{
	if (message->what == kMsgCheckActive) {
		if (!IsActive() && !IsHidden())
			PostMessage(B_QUIT_REQUESTED);
		return;
	}
	BWindow::MessageReceived(message);
}


/*static*/ filter_result
TMenuPanel::_KeyFilter(BMessage* message, BHandler** target,
	BMessageFilter* filter)
{
	(void)target;
	TMenuPanel* panel = dynamic_cast<TMenuPanel*>(filter->Looper());
	const char* bytes;
	if (panel == NULL || message->FindString("bytes", &bytes) != B_OK)
		return B_DISPATCH_MESSAGE;
	return panel->PanelView()->HandleKey(bytes)
		? B_SKIP_MESSAGE : B_DISPATCH_MESSAGE;
}


// #pragma mark - TMenuPanelView


TMenuPanelView::TMenuPanelView(BRect frame, BRect barFrame, bool barLeft,
	bool barTop, bool barHorizontal)
	:
	BView(frame, "deskbar menu panel", B_FOLLOW_ALL,
		B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fBarFrame(barFrame),
	fBarLeft(barLeft),
	fBarTop(barTop),
	fBarHorizontal(barHorizontal),
	fSearch(NULL),
	fMode(kModeHome),
	fModeBeforeSearch(kModeHome),
	fTip(NULL),
	fClosing(false),
	fScroll(0),
	fAppsLoaded(false),
	fShowRecent(false),
	fAppletsInAllApps(false),
	fGuest(r5_admin_is_system_guest(getuid())),
	fCanSwitch(false),
	fPhoto(NULL),
	fPicture(NULL)
{
	fSearch = new BAppearanceKit::BTextField("search",
		new BMessage(kMsgSearch));
	fSearch->SetPlaceholder(B_TRANSLATE("Search apps and settings"));
	fSearch->SetCompact(true);
	fSearch->SetModificationMessage(new BMessage(kMsgSearch));
	AddChild(fSearch);

	TBarApp* app = dynamic_cast<TBarApp*>(be_app);
	if (app != NULL)
		fAppletsInAllApps = app->Settings()->allAppsApplets;

	// the account: the full name when there is one
	char buffer[2048];
	struct passwd entry;
	struct passwd* user = NULL;
	if (getpwuid_r(getuid(), &entry, buffer, sizeof(buffer), &user) == 0
		&& user != NULL) {
		fAccountName = user->pw_gecos != NULL && user->pw_gecos[0] != '\0'
			? user->pw_gecos : user->pw_name;
	}
	fCanSwitch = CanSwitchUser();
	// the person's own photo, read each time the panel opens, so a new
	// picture shows the next time (libr5ui, as Settings > Accounts)
	fPhoto = r5_account_picture(NULL, Size(40));
	// without one, the person icon of Sign in and the lock screen
	// (SignInLook.h)
	float side = r5_avatar_icon_side(Size(40));
	fPicture = r5_mime_icon_bitmap("application/x-vnd.Be-PEPL", side);
	if (fPicture == NULL)
		fPicture = r5_mime_icon_bitmap("application/x-person", side);

	_LoadPinned();
	_LoadRecent();
	_BuildRows();
	_Layout();
}


TMenuPanelView::~TMenuPanelView()
{
	if (fTip != NULL)
		fTip->ReleaseReference();
	for (size_t i = 0; i < fPinned.size(); i++)
		delete fPinned[i];
	for (size_t i = 0; i < fRecent.size(); i++)
		delete fRecent[i];
	for (size_t i = 0; i < fApps.size(); i++)
		delete fApps[i];
	for (size_t i = 0; i < fPages.size(); i++)
		delete fPages[i];
	delete fPhoto;
	delete fPicture;
}


void
TMenuPanelView::AttachedToWindow()
{
	BView::AttachedToWindow();
	rgb_color surface = SurfaceColor();
	SetViewColor(surface);
	SetLowColor(surface);
	BAppearanceKit::set_view_glass(this, Glass());
	fSearch->SetTarget(this);
	FocusSearch();

	// Settings writes its page index in the background (Deskbar starts it,
	// PrepareMenuPanel()): when it lands while the panel is open, the
	// results are found again (lead's QEMU run 4).
	BPath folder;
	if (find_directory(B_USER_CACHE_DIRECTORY, &folder) == B_OK
		&& folder.Append("r5-settings") == B_OK) {
		create_directory(folder.Path(), 0700);
		BEntry entry(folder.Path());
		node_ref node;
		if (entry.GetNodeRef(&node) == B_OK)
			watch_node(&node, B_WATCH_DIRECTORY, this);
	}
}


void
TMenuPanelView::DetachedFromWindow()
{
	stop_watching(this);
	BView::DetachedFromWindow();
}


void
TMenuPanelView::FocusSearch()
{
	if (fSearch != NULL && fSearch->TextView() != NULL)
		fSearch->TextView()->MakeFocus(true);
}


// #pragma mark - the data


void
TMenuPanelView::_LoadPinned()
{
	for (size_t i = 0; i < fPinned.size(); i++)
		delete fPinned[i];
	fPinned.clear();
	std::vector<PinEntry> pins = read_pins();
	for (size_t i = 0; i < pins.size()
			&& (int32)fPinned.size() < kPinnedCount; i++) {
		PanelItem* item = new(std::nothrow) PanelItem;
		if (item == NULL)
			break;
		item->ref = pins[i].target;
		item->link = pins[i].link;
		item->pinned = true;
		BEntry target(&item->ref);
		if (target.IsDirectory()) {
			item->kind = kKindFolder;
			item->name = pins[i].link.name;
		} else {
			item->kind = kKindApp;
			item->name = display_name(pins[i].link);
		}
		fPinned.push_back(item);
	}
}


static bool
newer(const PanelItem* a, const PanelItem* b)
{
	return a->time > b->time;
}


/*!	The last documents and apps together, newest first, at most five. It
	follows the check boxes of Desktop and Deskbar; with both off the part
	is not shown (owner's choice 4).
*/
void
TMenuPanelView::_LoadRecent()
{
	for (size_t i = 0; i < fRecent.size(); i++)
		delete fRecent[i];
	fRecent.clear();
	TBarApp* app = dynamic_cast<TBarApp*>(be_app);
	if (app == NULL)
		return;
	desk_settings* settings = app->Settings();
	bool documents = settings->recentDocsEnabled
		&& settings->recentDocsCount > 0;
	bool apps = settings->recentAppsEnabled && settings->recentAppsCount > 0;
	fShowRecent = documents || apps;

	BRoster roster;
	for (int32 list = 0; list < 2; list++) {
		BMessage refs;
		if (list == 0 && documents) {
			roster.GetRecentDocuments(&refs,
				std::min(settings->recentDocsCount, kRecentCount));
		} else if (list == 1 && apps) {
			roster.GetRecentApps(&refs,
				std::min(settings->recentAppsCount, kRecentCount));
		} else
			continue;
		entry_ref ref;
		for (int32 i = 0; refs.FindRef("refs", i, &ref) == B_OK; i++) {
			BEntry entry(&ref);
			if (!entry.Exists())
				continue;
			PanelItem* item = new(std::nothrow) PanelItem;
			if (item == NULL)
				break;
			item->ref = ref;
			item->kind = list == 0 ? kKindDocument : kKindApp;
			item->name = list == 0 ? BString(ref.name) : display_name(ref);
			// the registrar's time of each entry (issue #5695); 0 when it
			// is not known
			item->time = refs.GetInt64("time", i, 0);
			fRecent.push_back(item);
		}
	}
	std::stable_sort(fRecent.begin(), fRecent.end(), newer);
	while ((int32)fRecent.size() > kRecentCount) {
		delete fRecent.back();
		fRecent.pop_back();
	}
	// no heading over an empty list: Recent is left out, as when both
	// recent lists are switched off
	if (fRecent.empty())
		fShowRecent = false;
}


PanelItem*
TMenuPanelView::_FindApp(const entry_ref& ref)
{
	for (size_t i = 0; i < fApps.size(); i++) {
		if (fApps[i]->ref == ref)
			return fApps[i];
	}
	return NULL;
}


void
TMenuPanelView::_AddFolder(BDirectory& directory, int32 depth, bool applets)
{
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		entry_ref link;
		if (entry.GetRef(&link) != B_OK)
			continue;
		BEntry target(&link, true);
		entry_ref ref;
		if (!target.Exists() || target.GetRef(&ref) != B_OK)
			continue;
		if (target.IsDirectory()) {
			// All apps has no folders: the apps of a folder join the list
			if (depth < 3) {
				BDirectory sub(&target);
				_AddFolder(sub, depth + 1, applets);
			}
			continue;
		}
		if (_FindApp(ref) != NULL)
			continue;
		PanelItem* item = new(std::nothrow) PanelItem;
		if (item == NULL)
			return;
		item->ref = ref;
		item->link = link;
		item->kind = kKindApp;
		item->name = display_name(link);
		// the desktop applets join All apps only when that is switched on;
		// search always finds them
		item->applet = applets;
		fApps.push_back(item);
	}
}


static BCollator&
collator()
{
	static BCollator sCollator;
	static bool sReady = false;
	if (!sReady) {
		BLocale::Default()->GetCollator(&sCollator);
		sReady = true;
	}
	return sCollator;
}


static bool
name_before(const PanelItem* a, const PanelItem* b)
{
	return collator().Compare(a->name.String(), b->name.String()) < 0;
}


/*!	Applications, Demos, Games and the Desktop applets in one list, plus
	the links the person put at the top of their own menu folder. Loaded
	the first time search or All apps needs it, in the panel's thread.
*/
void
TMenuPanelView::_LoadApps()
{
	if (fAppsLoaded)
		return;
	fAppsLoaded = true;
	std::vector<BString> roots;
	menu_roots(roots);
	for (size_t r = 0; r < roots.size(); r++) {
		BDirectory root(roots[r].String());
		for (uint32 i = 0; i < sizeof(kAppFolders) / sizeof(kAppFolders[0]);
				i++) {
			BEntry entry(&root, kAppFolders[i], true);
			BDirectory folder(&entry);
			if (folder.InitCheck() == B_OK)
				_AddFolder(folder, 0, false);
		}
		BEntry entry(&root, kAppletFolder, true);
		BDirectory folder(&entry);
		if (folder.InitCheck() == B_OK)
			_AddFolder(folder, 0, true);
	}
	// the links at the top of the menu folders, not the folders there
	for (size_t r = 0; r < roots.size(); r++) {
		BDirectory root(roots[r].String());
		_AddTopLinks(root);
	}
	_AddSettingsApp();
	std::sort(fApps.begin(), fApps.end(), name_before);
}


/*!	The Settings program, found by its signature: it is the Settings item
	of the Deskbar menu, not a link in the menu folders. Search also finds
	it as "Preferences", the name of Haiku's menu folder for the same pages.
*/
void
TMenuPanelView::_AddSettingsApp()
{
	entry_ref ref;
	if (be_roster->FindApp(kSettingsSignature, &ref) != B_OK)
		return;
	PanelItem* item = _FindApp(ref);
	if (item == NULL) {
		item = new(std::nothrow) PanelItem;
		if (item == NULL)
			return;
		item->ref = ref;
		item->link = ref;
		item->kind = kKindApp;
		item->name = display_name(ref);
		fApps.push_back(item);
	}
	item->keywords = B_TRANSLATE("Preferences");
}


void
TMenuPanelView::_AddTopLinks(BDirectory& root)
{
	BEntry entry;
	while (root.GetNextEntry(&entry) == B_OK) {
		entry_ref link;
		if (entry.GetRef(&link) != B_OK)
			continue;
		BEntry target(&link, true);
		entry_ref ref;
		if (!target.Exists() || target.IsDirectory()
			|| target.GetRef(&ref) != B_OK || _FindApp(ref) != NULL) {
			continue;
		}
		PanelItem* item = new(std::nothrow) PanelItem;
		if (item == NULL)
			break;
		item->ref = ref;
		item->link = link;
		item->kind = kKindApp;
		item->name = display_name(link);
		fApps.push_back(item);
	}
}


// #pragma mark - the rows


void
TMenuPanelView::_SetMode(int32 mode)
{
	if (mode == kModeSearch && fMode != kModeSearch)
		fModeBeforeSearch = fMode;
	fMode = mode;
	fScroll = 0;
	fSelected = Target();
	if (mode != kModeHome)
		_LoadApps();
	_BuildRows();
	_Layout();
	Invalidate();
}


/*!	Shows the rows for the text in the field. The field tells of a change
	with a message, and a key pressed right after the text is handled before
	that message: Enter then started what the older text had found. So a key
	that uses the rows calls this first.
*/
void
TMenuPanelView::_Search()
{
	if (fSearched == fSearch->Text())
		return;
	fSearched = fSearch->Text();
	const int32 mode = fSearched.IsEmpty() ? fModeBeforeSearch : kModeSearch;
	const int32 before = fMode;
	_SetMode(mode);
	if ((before == kModeHome) != (mode == kModeHome))
		Place();
}


static BString
first_letter(const BString& name)
{
	// the first character, in capitals where it has them; a digit or a
	// sign groups under "#"
	if (name.Length() == 0)
		return "#";
	const char* text = name.String();
	int32 length = 1;
	while (length < name.Length() && (text[length] & 0xc0) == 0x80)
		length++;
	BString letter(text, length);
	letter.ToUpper();
	char first = letter.ByteAt(0);
	if (length == 1 && !((first >= 'A' && first <= 'Z')))
		return "#";
	return letter;
}


void
TMenuPanelView::_BuildRows()
{
	fRows.clear();
	float y = 0;
	if (fMode == kModeAllApps) {
		PanelRow back = { kRowBack, NULL, "", y, _RowHeight() };
		fRows.push_back(back);
		y += back.height;
		BString letter;
		for (size_t i = 0; i < fApps.size(); i++) {
			if (fApps[i]->applet && !fAppletsInAllApps)
				continue;
			BString itemLetter = first_letter(fApps[i]->name);
			if (itemLetter != letter) {
				letter = itemLetter;
				PanelRow header = { kRowHeader, NULL, letter, y,
					_HeaderHeight() };
				fRows.push_back(header);
				y += header.height;
			}
			PanelRow row = { kRowItem, fApps[i], "", y, _RowHeight() };
			fRows.push_back(row);
			y += row.height;
		}
	} else if (fMode == kModeSearch) {
		const char* query = fSearch->Text();
		// apps: the exact name first, then a name that starts with the
		// query, then the others; another name of an item counts too
		std::vector<PanelItem*> exact;
		std::vector<PanelItem*> starts;
		std::vector<PanelItem*> contains;
		for (size_t i = 0; i < fApps.size(); i++) {
			switch (search_rank(*fApps[i], query)) {
				case 0:
					exact.push_back(fApps[i]);
					break;
				case 1:
					starts.push_back(fApps[i]);
					break;
				case 2:
					contains.push_back(fApps[i]);
					break;
			}
		}
		starts.insert(starts.begin(), exact.begin(), exact.end());
		starts.insert(starts.end(), contains.begin(), contains.end());
		if (!starts.empty()) {
			PanelRow header = { kRowHeader, NULL, B_TRANSLATE("Apps"), y,
				_HeaderHeight() };
			fRows.push_back(header);
			y += header.height;
			for (size_t i = 0; i < starts.size(); i++) {
				PanelRow row = { kRowItem, starts[i], "", y, _RowHeight() };
				fRows.push_back(row);
				y += row.height;
			}
		}
		// Settings pages, from the index Settings writes (decision D2)
		for (size_t i = 0; i < fPages.size(); i++)
			delete fPages[i];
		fPages.clear();
		BMessage pages;
		r5_settings_find_pages(query, &pages);
		const char* id;
		for (int32 i = 0; pages.FindString("id", i, &id) == B_OK; i++) {
			PanelItem* item = new(std::nothrow) PanelItem;
			if (item == NULL)
				break;
			item->kind = kKindPage;
			item->page = id;
			item->name = pages.GetString("name", i, id);
			// the page's own icon, from the index Settings writes; none
			// gives the Settings icon (_Icon())
			BMessage archive;
			if (pages.FindMessage("icon", i, &archive) == B_OK
				&& !archive.IsEmpty()) {
				BBitmap* icon = new(std::nothrow) BBitmap(&archive);
				if (icon != NULL && icon->IsValid()) {
					item->icon = icon;
					BMessage sharp;
					if (r5_sharp_scale() != 1.0f
						&& archive.FindMessage("sharp", &sharp) == B_OK) {
						r5_bitmap_set_sharp(icon,
							new(std::nothrow) BBitmap(&sharp));
					}
				} else
					delete icon;
			}
			fPages.push_back(item);
		}
		if (!fPages.empty()) {
			PanelRow header = { kRowHeader, NULL, B_TRANSLATE("Settings"), y,
				_HeaderHeight() };
			fRows.push_back(header);
			y += header.height;
			for (size_t i = 0; i < fPages.size(); i++) {
				PanelRow row = { kRowItem, fPages[i], "", y, _RowHeight() };
				fRows.push_back(row);
				y += row.height;
			}
		}
		if (fRows.empty()) {
			PanelRow empty = { kRowEmpty, NULL, B_TRANSLATE("No results"), y,
				_RowHeight() };
			fRows.push_back(empty);
		}
		// Enter opens the first result
		for (size_t i = 0; i < fRows.size(); i++) {
			if (fRows[i].type == kRowItem) {
				fSelected = Target(kTargetRow, i);
				break;
			}
		}
	}
}


// #pragma mark - the layout


float
TMenuPanelView::_HomeBodyHeight() const
{
	// One height, whatever is in it (the design's "one height" rule, lead's
	// QEMU run 2): Home with a full Recent list, the number of recent
	// documents and apps the settings ask for, at most five rows; also when
	// there is nothing recent or Recent is switched off. Home then has room
	// under the pins; search and All apps use all of it.
	int32 rows = kRecentCount;
	TBarApp* app = dynamic_cast<TBarApp*>(be_app);
	if (app != NULL) {
		desk_settings* settings = app->Settings();
		int32 wanted = std::max((int32)0, settings->recentDocsCount)
			+ std::max((int32)0, settings->recentAppsCount);
		if (wanted > 0)
			rows = std::min(wanted, kRecentCount);
	}
	return _PinnedHeight() + Size(8) + _HeaderHeight() + rows * _RowHeight()
		+ Size(8) + _AllAppsHeight();
}


float
TMenuPanelView::_WantedHeight() const
{
	// one height for Home, search and All apps, Home's: the card and the
	// power button stay where they are, and a longer list scrolls
	float body = _HomeBodyHeight();
	return _FieldFrame().bottom + 1 + Size(12) + body + Size(10)
		+ _CardHeight() + Size(10);
}


void
TMenuPanelView::_Layout()
{
	BRect field = _FieldFrame();
	fSearch->MoveTo(field.LeftTop());
	fSearch->ResizeTo(field.Width(), field.Height());
}


void
TMenuPanelView::Place()
{
	// beside the Deskbar with a small gap, top edges level, never over it
	// (owner's choice 10); below or above a bar across the screen
	BWindow* window = Window();
	if (window == NULL)
		return;
	float width = Size(300);
	float height = _WantedHeight();
	BRect screen = BScreen(window).Frame();
	height = std::min(height, screen.Height() - 2 * Size(8));
	float gap = Size(8);
	BPoint point;
	if (fBarHorizontal) {
		point.x = fBarLeft ? fBarFrame.left : fBarFrame.right - width;
		if (!fBarFrame.IsValid())
			point.x = screen.left;
		point.y = fBarTop ? fBarFrame.bottom + 1 + gap
			: fBarFrame.top - gap - height;
	} else {
		point.y = fBarTop ? fBarFrame.top : fBarFrame.bottom - height;
		point.x = fBarLeft ? fBarFrame.right + 1 + gap
			: fBarFrame.left - gap - width;
	}
	point.x = std::max(screen.left, std::min(point.x,
		screen.right - width));
	point.y = std::max(screen.top, std::min(point.y,
		screen.bottom - height));
	window->ResizeTo(width - 1, height - 1);
	window->MoveTo(point);
	_Layout();
}


BRect
TMenuPanelView::_FieldFrame() const
{
	float pad = _Pad();
	float height = fSearch != NULL ? fSearch->PreferredSize().height
		: Size(30);
	return BRect(pad, pad, Size(300) - 1 - pad, pad + height);
}


BRect
TMenuPanelView::_BodyFrame() const
{
	BRect field = _FieldFrame();
	BRect card = _CardFrame();
	return BRect(field.left, field.bottom + 1 + Size(12), field.right,
		card.top - Size(10) - 1);
}


BRect
TMenuPanelView::_CardFrame() const
{
	BRect bounds = Bounds();
	float pad = _Pad();
	return BRect(pad - Size(2), bounds.bottom - Size(10) - _CardHeight(),
		bounds.right - pad + Size(2), bounds.bottom - Size(10));
}


BRect
TMenuPanelView::_PinnedFrame(int32 index) const
{
	BRect body = _BodyFrame();
	float cell = floorf((body.Width() + 1) / kPinnedCount);
	float left = body.left + floorf((body.Width() + 1 - cell * kPinnedCount)
		/ 2) + index * cell;
	return BRect(left, body.top, left + cell - 1,
		body.top + _PinnedHeight() - 1);
}


BRect
TMenuPanelView::_RecentFrame(int32 index) const
{
	BRect body = _BodyFrame();
	float top = body.top + _PinnedHeight() + Size(8) + _HeaderHeight()
		+ index * _RowHeight();
	// the highlight reaches past the text, as in the mockup
	return BRect(body.left - Size(4), top, body.right + Size(4),
		top + _RowHeight() - 1);
}


BRect
TMenuPanelView::_AllAppsFrame() const
{
	BRect body = _BodyFrame();
	float top = body.top + _HomeBodyHeight() - _AllAppsHeight();
	return BRect(body.left - Size(2), top, body.right + Size(2),
		top + _AllAppsHeight() - 1);
}


BRect
TMenuPanelView::_RowFrame(int32 index) const
{
	BRect body = _BodyFrame();
	const PanelRow& row = fRows[index];
	float top = body.top + row.top - fScroll;
	return BRect(body.left - Size(4), top, body.right + Size(4),
		top + row.height - 1);
}


BRect
TMenuPanelView::_PictureFrame() const
{
	BRect card = _CardFrame();
	float side = Size(40);
	float top = card.top + floorf((card.Height() + 1 - side) / 2);
	return BRect(card.left + Size(8), top, card.left + Size(8) + side - 1,
		top + side - 1);
}


BRect
TMenuPanelView::_PowerFrame() const
{
	BRect card = _CardFrame();
	float side = Size(30);
	float top = card.top + floorf((card.Height() + 1 - side) / 2);
	return BRect(card.right - Size(8) - side + 1, top, card.right - Size(8),
		top + side - 1);
}


BRect
TMenuPanelView::_NameFrame() const
{
	BRect picture = _PictureFrame();
	BRect power = _PowerFrame();
	font_height height;
	be_bold_font->GetHeight(&height);
	float top = picture.top + Size(2);
	return BRect(picture.right + Size(12), top, power.left - Size(8),
		top + ceilf(height.ascent + height.descent));
}


int32
TMenuPanelView::_AccountSlots() const
{
	// Lock screen, Switch user… (when it is offered) and Log out; a guest
	// has only Log out (owner's choice 6)
	if (fGuest)
		return 1;
	return fCanSwitch ? 3 : 2;
}


int32
TMenuPanelView::_AccountTarget(int32 slot) const
{
	if (fGuest)
		return kTargetLogout;
	if (slot == 0)
		return kTargetLock;
	if (slot == 1 && fCanSwitch)
		return kTargetSwitch;
	return kTargetLogout;
}


BRect
TMenuPanelView::_AccountIconFrame(int32 slot) const
{
	// under the name, starting exactly under its first letter, close
	// together
	BRect name = _NameFrame();
	float side = Size(16);
	float step = side + Size(8);
	float left = name.left + slot * step;
	float top = name.bottom + Size(4);
	return BRect(left, top, left + side - 1, top + side - 1);
}


// #pragma mark - hit testing


Target
TMenuPanelView::_TargetAt(BPoint where) const
{
	for (int32 slot = 0; slot < _AccountSlots(); slot++) {
		if (_AccountIconFrame(slot).InsetByCopy(-Size(3), -Size(3))
				.Contains(where)) {
			return Target(_AccountTarget(slot));
		}
	}
	if (_PowerFrame().Contains(where))
		return Target(kTargetPower);
	if (_NameFrame().Contains(where))
		return Target(kTargetName);
	BRect body = _BodyFrame();
	if (!body.InsetByCopy(-Size(4), 0).Contains(where))
		return Target();
	if (fMode == kModeHome) {
		for (int32 i = 0; i < (int32)fPinned.size(); i++) {
			if (_PinnedFrame(i).Contains(where))
				return Target(kTargetPinned, i);
		}
		if (fShowRecent) {
			for (int32 i = 0; i < (int32)fRecent.size(); i++) {
				if (_RecentFrame(i).Contains(where))
					return Target(kTargetRecent, i);
			}
		}
		if (_AllAppsFrame().Contains(where))
			return Target(kTargetAllApps);
		return Target();
	}
	for (int32 i = 0; i < (int32)fRows.size(); i++) {
		if (!_RowFrame(i).Contains(where))
			continue;
		if (fRows[i].type == kRowItem)
			return Target(kTargetRow, i);
		if (fRows[i].type == kRowBack)
			return Target(kTargetBack);
		return Target();
	}
	return Target();
}


PanelItem*
TMenuPanelView::_ItemFor(const Target& target) const
{
	switch (target.what) {
		case kTargetPinned:
			if (target.index >= 0 && target.index < (int32)fPinned.size())
				return fPinned[target.index];
			break;
		case kTargetRecent:
			if (target.index >= 0 && target.index < (int32)fRecent.size())
				return fRecent[target.index];
			break;
		case kTargetRow:
			if (target.index >= 0 && target.index < (int32)fRows.size())
				return fRows[target.index].item;
			break;
	}
	return NULL;
}


// #pragma mark - actions


void
TMenuPanelView::_Close()
{
	fClosing = true;
	if (Window() != NULL)
		Window()->PostMessage(B_QUIT_REQUESTED);
}


void
TMenuPanelView::_Open(PanelItem* item)
{
	if (item == NULL)
		return;
	if (item->kind == kKindPage)
		r5_settings_open_page(item->page.String());
	else {
		// Tracker opens it, as from the Deskbar menu: it starts an app and
		// opens a document with its preferred app
		BMessage refs(B_REFS_RECEIVED);
		refs.AddRef("refs", &item->ref);
		TDeskbarMenu::DefaultTarget().SendMessage(&refs);
	}
	_Close();
}


void
TMenuPanelView::_Invoke(const Target& target)
{
	switch (target.what) {
		case kTargetPinned:
		case kTargetRecent:
		case kTargetRow:
			_Open(_ItemFor(target));
			break;
		case kTargetAllApps:
			_SetMode(kModeAllApps);
			Place();
			break;
		case kTargetBack:
			_SetMode(kModeHome);
			Place();
			break;
		// the session messages of the Deskbar menu, handled by BarApp
		case kTargetLock:
			be_app->PostMessage(kLockSession);
			_Close();
			break;
		case kTargetSwitch:
			be_app->PostMessage(kSwitchUserSession);
			_Close();
			break;
		case kTargetLogout:
			be_app->PostMessage(kLogoutSession);
			_Close();
			break;
		case kTargetPower:
			_PowerMenu(ConvertToScreen(_PowerFrame().LeftBottom()));
			break;
	}
}


void
TMenuPanelView::_PowerMenu(BPoint where)
{
	// The existing Shut down / Restart choice of the Deskbar menu
	BPopUpMenu* menu = new BPopUpMenu("power", false, false);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Shut down"),
		new BMessage(kShutdownSystem)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Restart"),
		new BMessage(kRebootSystem)));
	AddSleepItem(menu);
	BMenuItem* chosen = menu->Go(where, false, true);
	if (chosen != NULL && chosen->Message() != NULL) {
		be_app->PostMessage(chosen->Message());
		_Close();
	}
	delete menu;
}


void
TMenuPanelView::_PinMenu(PanelItem* item, BPoint where)
{
	if (item == NULL || item->kind == kKindPage
		|| item->kind == kKindDocument) {
		return;
	}
	BPopUpMenu* menu = new BPopUpMenu("pin", false, false);
	BMenuItem* menuItem;
	if (fMode == kModeHome && item->pinned) {
		menuItem = new BMenuItem(B_TRANSLATE("Unpin from menu"),
			new BMessage(kMsgUnpin));
	} else {
		// one row of six (owner's choice 3)
		bool already = false;
		for (size_t i = 0; i < fPinned.size(); i++) {
			if (fPinned[i]->ref == item->ref)
				already = true;
		}
		if (already) {
			menuItem = new BMenuItem(B_TRANSLATE("Unpin from menu"),
				new BMessage(kMsgUnpin));
		} else {
			menuItem = new BMenuItem(B_TRANSLATE("Pin to menu"),
				new BMessage(kMsgPin));
			menuItem->SetEnabled((int32)fPinned.size() < kPinnedCount);
		}
	}
	menu->AddItem(menuItem);
	// The Home pin also has the Deskbar menu's Mount menu (owner, 18 Dec
	// 2026); its items go to Tracker.
	if (_IsHome(item)) {
		BMenu* mount = NewMountMenu(B_TRANSLATE("Mount"));
		if (mount != NULL) {
			menu->AddSeparatorItem();
			menu->AddItem(mount);
		}
	}
	BMenuItem* chosen = menu->Go(where, false, true);
	bool close = false;
	if (chosen != NULL && chosen->Message() != NULL) {
		if (chosen->Message()->what == kMsgPin)
			_Pin(item);
		else if (chosen->Message()->what == kMsgUnpin)
			_Unpin(item);
		else {
			// a volume, Mount all or Settings… of the Mount menu: Go()
			// did not deliver it; BMenuItem::Invoke() is protected, so it
			// is called through the public BInvoker interface
			static_cast<BInvoker*>(chosen)->Invoke();
			close = true;
		}
	}
	delete menu;
	if (close)
		_Close();
	else
		FocusSearch();
}


//!	Whether \a item is the pin of the person's Home folder.
bool
TMenuPanelView::_IsHome(const PanelItem* item) const
{
	BPath home;
	BPath path(&item->ref);
	return item->kind == kKindFolder
		&& find_directory(B_USER_DIRECTORY, &home) == B_OK
		&& path.InitCheck() == B_OK && home == path;
}


void
TMenuPanelView::_Pin(PanelItem* item)
{
	BPath path;
	BPath target;
	if (pinned_directory(path) != B_OK || target.SetTo(&item->ref) != B_OK)
		return;
	create_directory(path.Path(), 0755);
	BDirectory directory(path.Path());
	if (directory.InitCheck() != B_OK)
		return;
	std::vector<PinEntry> pins = read_pins();
	int32 order = 0;
	for (size_t i = 0; i < pins.size(); i++) {
		if (pins[i].order != INT32_MAX)
			order = std::max(order, pins[i].order + 1);
	}
	make_pin(directory, target.Path(), item->ref.name, order);
	_LoadPinned();
	Invalidate();
}


void
TMenuPanelView::_Unpin(PanelItem* item)
{
	// pinning makes a link, unpinning removes it (decision D1)
	std::vector<PinEntry> pins = read_pins();
	for (size_t i = 0; i < pins.size(); i++) {
		if (pins[i].target == item->ref || pins[i].link == item->link) {
			BEntry link(&pins[i].link);
			link.Remove();
		}
	}
	_LoadPinned();
	Invalidate();
}


// #pragma mark - the keyboard


void
TMenuPanelView::_Select(const Target& target)
{
	if (target == fSelected)
		return;
	fSelected = target;
	_ScrollToSelection();
	Invalidate();
}


void
TMenuPanelView::_MoveSelection(int32 delta)
{
	if (fMode != kModeHome) {
		int32 count = fRows.size();
		int32 index = fSelected.what == kTargetRow ? fSelected.index
			: (delta > 0 ? -1 : count);
		for (index += delta; index >= 0 && index < count; index += delta) {
			if (fRows[index].type == kRowItem) {
				_Select(Target(kTargetRow, index));
				return;
			}
		}
		return;
	}
	// the home order: the pinned row, Recent, All apps
	std::vector<Target> order;
	if (!fPinned.empty())
		order.push_back(Target(kTargetPinned, 0));
	if (fShowRecent) {
		for (int32 i = 0; i < (int32)fRecent.size(); i++)
			order.push_back(Target(kTargetRecent, i));
	}
	order.push_back(Target(kTargetAllApps));
	Target current = fSelected;
	if (current.what == kTargetPinned)
		current.index = 0;
	int32 at = -1;
	for (int32 i = 0; i < (int32)order.size(); i++) {
		if (order[i] == current)
			at = i;
	}
	int32 next = at < 0 ? (delta > 0 ? 0 : (int32)order.size() - 1)
		: at + delta;
	if (next >= 0 && next < (int32)order.size())
		_Select(order[next]);
}


bool
TMenuPanelView::HandleKey(const char* bytes)
{
	switch (bytes[0]) {
		case B_ESCAPE:
			_Close();
			return true;
		case B_DOWN_ARROW:
			_Search();
			_MoveSelection(1);
			return true;
		case B_UP_ARROW:
			_Search();
			_MoveSelection(-1);
			return true;
		case B_LEFT_ARROW:
		case B_RIGHT_ARROW:
			// along the pinned row; elsewhere the caret moves
			if (fMode == kModeHome && fSelected.what == kTargetPinned) {
				int32 index = fSelected.index
					+ (bytes[0] == B_LEFT_ARROW ? -1 : 1);
				if (index >= 0 && index < (int32)fPinned.size())
					_Select(Target(kTargetPinned, index));
				return true;
			}
			return false;
		case B_ENTER:
			_Search();
			if (fSelected.what != kTargetNone) {
				_Invoke(fSelected);
				return true;
			}
			return false;
		case B_PAGE_DOWN:
		case B_PAGE_UP:
			if (fMode != kModeHome) {
				_ScrollBy((bytes[0] == B_PAGE_DOWN ? 1 : -1)
					* _BodyFrame().Height());
				return true;
			}
			return false;
	}
	return false;
}


// #pragma mark - scrolling


float
TMenuPanelView::_ContentHeight() const
{
	if (fRows.empty())
		return 0;
	return fRows.back().top + fRows.back().height;
}


void
TMenuPanelView::_ScrollBy(float delta)
{
	float maximum = std::max(0.0f, _ContentHeight() - _BodyFrame().Height());
	float scroll = std::max(0.0f, std::min(maximum, fScroll + delta));
	if (scroll == fScroll)
		return;
	fScroll = scroll;
	Invalidate();
}


void
TMenuPanelView::_ScrollToSelection()
{
	if (fMode == kModeHome || fSelected.what != kTargetRow)
		return;
	const PanelRow& row = fRows[fSelected.index];
	float visible = _BodyFrame().Height();
	if (row.top < fScroll)
		fScroll = row.top;
	else if (row.top + row.height > fScroll + visible)
		fScroll = row.top + row.height - visible;
	// a letter or group heading above the first row stays in view
	if (fSelected.index > 0 && fRows[fSelected.index - 1].type == kRowHeader
		&& fRows[fSelected.index - 1].top < fScroll
		&& row.top - fRows[fSelected.index - 1].top <= visible) {
		fScroll = fRows[fSelected.index - 1].top;
	}
}


// #pragma mark - the mouse


void
TMenuPanelView::MouseDown(BPoint where)
{
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	if (Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);
	Target target = _TargetAt(where);
	// A click ends the tip. HideToolTip() does nothing here: it only knows a
	// tip of SetToolTip().
	BToolTipManager::Manager()->HideTip();
	if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
		// right-click an app to pin or unpin it (owner's choice 3)
		_PinMenu(_ItemFor(target), ConvertToScreen(where));
		return;
	}
	if (target.what != kTargetNone && target.what != kTargetName)
		_Invoke(target);
}


void
TMenuPanelView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	if (transit == B_EXITED_VIEW || transit == B_OUTSIDE_VIEW) {
		BView::MouseMoved(where, transit, dragMessage);
		return;
	}
	Target target = _TargetAt(where);
	if (target.what == kTargetName)
		target = Target();
	// as in a menu, the row under the mouse is the selected one; leaving
	// the rows keeps the last one, so Enter still opens a result
	if (target.what != kTargetNone && target != fSelected) {
		fSelected = target;
		Invalidate();
	} else if (target.what == kTargetNone && fMode == kModeHome
		&& fSelected.what != kTargetNone) {
		fSelected = Target();
		Invalidate();
	}
	BView::MouseMoved(where, transit, dragMessage);
}


void
TMenuPanelView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSearch:
			_Search();
			break;
		case B_NODE_MONITOR:
			// a new page index: the current search again
			if (fMode == kModeSearch) {
				_BuildRows();
				_Layout();
				Invalidate();
			}
			break;
		case B_MOUSE_WHEEL_CHANGED:
		{
			float delta = 0;
			if (fMode == kModeHome)
				break;
			// a finger on a touch screen says how far it moved
			if (message->FindFloat("be:wheel_pixel_delta_y", &delta) == B_OK)
				_ScrollBy(delta);
			else if (message->FindFloat("be:wheel_delta_y", &delta) == B_OK)
				_ScrollBy(delta * _RowHeight() * 3);
			break;
		}
		default:
			BView::MessageReceived(message);
			break;
	}
}


bool
TMenuPanelView::_Truncated(const char* text, float width,
	const BFont& font) const
{
	return font.StringWidth(text) > width;
}


bool
TMenuPanelView::GetToolTipAt(BPoint point, BToolTip** _tip)
{
	// While a pop-up menu of the panel is open its window handles no messages.
	// The one that asks for the tip of the button, sent when the mouse rested
	// there, then comes after the choice: the panel is closing, or the mouse is
	// somewhere else.
	if (fClosing)
		return false;
	Target target = _TargetAt(point);
	BPoint now;
	uint32 buttons;
	GetMouse(&now, &buttons, false);
	if (target != _TargetAt(now))
		return false;
	BString text;
	switch (target.what) {
		case kTargetLock:
			text = B_TRANSLATE("Lock screen");
			break;
		case kTargetSwitch:
			text = B_TRANSLATE("Switch user" B_UTF8_ELLIPSIS);
			break;
		case kTargetLogout:
			text = fGuest
				? B_TRANSLATE("Log out Guest and delete files" B_UTF8_ELLIPSIS)
				: B_TRANSLATE("Log out");
			break;
		case kTargetPower:
			text = B_TRANSLATE("Power");
			break;
		case kTargetName:
		{
			// a long name is cut with "…" and shown whole here
			if (_Truncated(fAccountName.String(), _NameFrame().Width(),
					*be_bold_font)) {
				text = fAccountName;
			}
			break;
		}
		case kTargetPinned:
		{
			PanelItem* item = _ItemFor(target);
			if (item != NULL)
				text = item->name;
			break;
		}
		case kTargetRecent:
		case kTargetRow:
		{
			PanelItem* item = _ItemFor(target);
			BRect frame = target.what == kTargetRecent
				? _RecentFrame(target.index) : _RowFrame(target.index);
			float width = frame.Width() - Size(12) - Size(20) - Size(10)
				- Size(12);
			if (item != NULL && _Truncated(item->name.String(), width,
					*be_plain_font)) {
				text = item->name;
			}
			break;
		}
	}
	if (text.Length() == 0)
		return false;
	if (fTip == NULL || target != fTipTarget) {
		if (fTip != NULL)
			fTip->ReleaseReference();
		fTip = new(std::nothrow) BTextToolTip(text.String());
		fTipTarget = target;
	}
	if (fTip == NULL)
		return false;
	*_tip = fTip;
	return true;
}


// #pragma mark - drawing


const BBitmap*
TMenuPanelView::_Icon(PanelItem* item, bool big)
{
	// the apps' own icons, rendered at the size they are shown, the first
	// time they are drawn
	BBitmap*& icon = big ? item->bigIcon : item->icon;
	bool& tried = big ? item->bigIconTried : item->iconTried;
	if (icon != NULL || tried)
		return icon;
	tried = true;
	float side = Size(big ? 32 : 20);
	if (item->kind == kKindPage && item->page == "about") {
		// About R5 keeps the pebble; the Settings icon is the gear now
		// (owner, 19 Dec 2026)
		const BBitmap* pebble = Pebble(side);
		icon = r5_bitmap_copy(pebble);
	} else if (item->kind == kKindPage) {
		// a page of Settings without an icon in the index: the Settings
		// application's own icon
		icon = r5_mime_icon_bitmap("application/x-vnd.R5OS-Settings", side);
	} else {
		BPath path(&item->ref);
		if (path.InitCheck() == B_OK)
			icon = r5_file_icon_bitmap(path.Path(), side);
	}
	return icon;
}


void
TMenuPanelView::_DrawRound(BRect rect, float radius)
{
	r5_fill_round_rect(this, rect, radius, radius);
}


void
TMenuPanelView::_DrawItemRow(BRect frame, PanelItem* item, bool selected,
	const char* hint)
{
	float radius = Rounded() ? Size(6) : 0;
	if (selected) {
		SetHighColor(FrontColor());
		_DrawRound(frame, radius);
	}
	float iconSide = Size(20);
	BRect iconFrame(frame.left + Size(12), 0, frame.left + Size(12)
		+ iconSide - 1, 0);
	iconFrame.top = frame.top + floorf((frame.Height() + 1 - iconSide) / 2);
	iconFrame.bottom = iconFrame.top + iconSide - 1;
	DrawIcon(this, _Icon(item, false), iconFrame);

	font_height height;
	be_plain_font->GetHeight(&height);
	float baseline = frame.top + floorf((frame.Height() + 1
		+ height.ascent - height.descent) / 2);
	float hintWidth = 0;
	if (hint != NULL)
		hintWidth = be_plain_font->StringWidth(hint) + Size(12);
	float textLeft = iconFrame.right + 1 + Size(10);
	float width = frame.right - Size(12) - textLeft - hintWidth;
	BString name(item->name);
	be_plain_font->TruncateString(&name, B_TRUNCATE_END, width);
	PushState();
	SetTextMode(this);
	SetFont(be_plain_font);
	SetHighColor(selected ? make_color(255, 255, 255) : RowTextColor());
	DrawString(name.String(), BPoint(textLeft, baseline));
	if (hint != NULL) {
		SetHighColor(selected ? make_color(255, 255, 255, 220) : CountColor());
		DrawString(hint, BPoint(frame.right - Size(12)
			- be_plain_font->StringWidth(hint), baseline));
	}
	PopState();
}


void
TMenuPanelView::_DrawHome()
{
	BRect body = _BodyFrame();
	float radius = Rounded() ? Size(6) : 0;

	// one row of six pinned apps, icons only (the name is the tooltip)
	for (int32 i = 0; i < (int32)fPinned.size(); i++) {
		BRect cell = _PinnedFrame(i);
		BRect shade = cell.InsetByCopy(Size(3), 0);
		if (fSelected == Target(kTargetPinned, i))
			DrawHover(this, shade, radius);
		float side = Size(32);
		BRect icon(0, 0, side - 1, side - 1);
		icon.OffsetTo(cell.left + floorf((cell.Width() + 1 - side) / 2),
			cell.top + floorf((cell.Height() + 1 - side) / 2));
		DrawIcon(this, _Icon(fPinned[i], true), icon);
	}

	if (fShowRecent) {
		font_height height;
		BFont small(be_plain_font);
		small.SetSize(be_plain_font->Size() * 0.92f);
		small.GetHeight(&height);
		float top = body.top + _PinnedHeight() + Size(8);
		PushState();
		SetTextMode(this);
		SetFont(&small);
		SetHighColor(CountColor());
		DrawString(B_TRANSLATE("Recent"), BPoint(body.left + Size(2),
			top + _HeaderHeight() - Size(6) - ceilf(height.descent)));
		PopState();
		for (int32 i = 0; i < (int32)fRecent.size(); i++) {
			_DrawItemRow(_RecentFrame(i), fRecent[i],
				fSelected == Target(kTargetRecent, i), NULL);
		}
	}

	// All apps, in the accent colour
	BRect button = _AllAppsFrame();
	rgb_color accent = FrontColor();
	if (fSelected.what == kTargetAllApps)
		accent = mix_color(accent, make_color(0, 0, 0), 40);
	SetHighColor(accent);
	_DrawRound(button, Rounded() ? Size(7) : 0);
	rgb_color white = make_color(255, 255, 255);
	BString label(B_TRANSLATE("All apps"));
	float glyph = Size(14);
	float labelWidth = be_bold_font->StringWidth(label.String());
	float left = button.left + floorf((button.Width() + 1 - labelWidth
		- glyph - Size(8)) / 2);
	BRect grid(left, 0, left + glyph - 1, 0);
	grid.top = button.top + floorf((button.Height() + 1 - glyph) / 2);
	grid.bottom = grid.top + glyph - 1;
	r5_glyph_draw(this, R5_GLYPH_GRID, grid, white);
	BRect chevron(button.right - Size(12) - glyph + 1, grid.top,
		button.right - Size(12), grid.bottom);
	r5_glyph_draw(this, R5_GLYPH_FORWARD, chevron, white);
	font_height height;
	be_bold_font->GetHeight(&height);
	PushState();
	SetDrawingMode(B_OP_OVER);
	SetFont(be_bold_font);
	SetHighColor(white);
	DrawString(label.String(), BPoint(grid.right + 1 + Size(8),
		button.top + floorf((button.Height() + 1 + height.ascent
			- height.descent) / 2)));
	PopState();
}


void
TMenuPanelView::_DrawList()
{
	BRect body = _BodyFrame();
	BRect clip = body.InsetByCopy(-Size(4), 0);
	BRegion region(clip);
	ConstrainClippingRegion(&region);
	BFont small(be_plain_font);
	small.SetSize(be_plain_font->Size() * 0.92f);
	font_height smallHeight;
	small.GetHeight(&smallHeight);
	font_height plainHeight;
	be_plain_font->GetHeight(&plainHeight);

	for (int32 i = 0; i < (int32)fRows.size(); i++) {
		BRect frame = _RowFrame(i);
		if (frame.bottom < clip.top || frame.top > clip.bottom)
			continue;
		const PanelRow& row = fRows[i];
		switch (row.type) {
			case kRowItem:
			{
				bool selected = fSelected == Target(kTargetRow, i);
				// Enter opens the selected result (board B)
				const char* hint = fMode == kModeSearch && selected
					? B_TRANSLATE("Enter") : NULL;
				_DrawItemRow(frame, row.item, selected, hint);
				break;
			}
			case kRowHeader:
			{
				PushState();
				SetTextMode(this);
				SetFont(&small);
				SetHighColor(CountColor());
				DrawString(row.text.String(), BPoint(body.left + Size(2),
					frame.bottom - Size(5) - ceilf(smallHeight.descent)));
				PopState();
				break;
			}
			case kRowBack:
			{
				// "‹ Back" in the accent colour, the title in the middle
				float baseline = frame.top + floorf((frame.Height() + 1
					+ plainHeight.ascent - plainHeight.descent) / 2);
				float glyph = Size(12);
				BRect back(body.left, 0, body.left + glyph - 1, 0);
				back.top = frame.top + floorf((frame.Height() + 1 - glyph)
					/ 2);
				back.bottom = back.top + glyph - 1;
				r5_glyph_draw(this, R5_GLYPH_BACK, back, FrontColor());
				PushState();
				SetTextMode(this);
				SetFont(be_plain_font);
				SetHighColor(FrontColor());
				DrawString(B_TRANSLATE("Back"), BPoint(back.right + 1
					+ Size(4), baseline));
				SetFont(be_bold_font);
				SetHighColor(TextColor());
				const char* title = B_TRANSLATE("All apps");
				DrawString(title, BPoint(body.left + floorf((body.Width() + 1
					- be_bold_font->StringWidth(title)) / 2), baseline));
				PopState();
				break;
			}
			case kRowEmpty:
			{
				PushState();
				SetTextMode(this);
				SetFont(be_plain_font);
				SetHighColor(CountColor());
				float baseline = frame.top + floorf((frame.Height() + 1
					+ plainHeight.ascent - plainHeight.descent) / 2);
				DrawString(row.text.String(), BPoint(body.left + Size(2),
					baseline));
				PopState();
				break;
			}
		}
	}

	// a thin bar when the list is taller than the room
	float content = _ContentHeight();
	float visible = body.Height() + 1;
	if (content > visible) {
		float barHeight = std::max(Size(24), visible * visible / content);
		float top = body.top + (visible - barHeight) * fScroll
			/ (content - visible);
		BRect bar(body.right + Size(1), top, body.right + Size(3),
			top + barHeight - 1);
		FillShade(this, bar, Size(2), Dark() ? 60 : 50);
	}
	ConstrainClippingRegion(NULL);
}


void
TMenuPanelView::_DrawAccount()
{
	// on a card in a slightly darker gray (owner's choice 6)
	BRect card = _CardFrame();
	FillShade(this, card, Rounded() ? Size(7) : 0, Glass() ? 22 : 14);

	BRect picture = _PictureFrame();
	if (fPhoto != NULL) {
		// the photo fills the circle, with a thin ring, as in Accounts
		PushState();
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(fPhoto, picture.LeftTop());
		SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
		SetHighColor(ShadeColor(60));
		StrokeEllipse(picture);
		PopState();
	} else
		r5_avatar_draw(this, picture, fPicture, false);

	// the name in bold, cut with "…" when long (the tooltip has it whole)
	BRect name = _NameFrame();
	BString text(fAccountName);
	be_bold_font->TruncateString(&text, B_TRUNCATE_END, name.Width());
	font_height height;
	be_bold_font->GetHeight(&height);
	PushState();
	SetTextMode(this);
	SetFont(be_bold_font);
	SetHighColor(TextColor());
	DrawString(text.String(), BPoint(name.left, name.top
		+ ceilf(height.ascent)));
	PopState();

	// the three icons, lighter than the text and close together
	for (int32 slot = 0; slot < _AccountSlots(); slot++) {
		BRect frame = _AccountIconFrame(slot);
		int32 what = _AccountTarget(slot);
		if (fSelected.what == what)
			DrawHover(this, frame.InsetByCopy(-Size(3), -Size(3)), Size(4));
		r5_glyph which = what == kTargetLock ? R5_GLYPH_LOCK
			: what == kTargetSwitch ? R5_GLYPH_PEOPLE : R5_GLYPH_LOG_OUT;
		r5_glyph_draw(this, which, frame, CountColor());
	}

	// power stays dark, at the right
	BRect power = _PowerFrame();
	if (fSelected.what == kTargetPower)
		DrawHover(this, power, Rounded() ? Size(6) : 0);
	r5_glyph_draw(this, R5_GLYPH_POWER, power.InsetByCopy(Size(5), Size(5)),
		TextColor());
}


void
TMenuPanelView::Draw(BRect updateRect)
{
	// the edge of a square panel; a round one has the compositor's
	// (StyleMenuWindow())
	if (ButtonRadius() <= 0) {
		rgb_color color = Glass() || Dark() ? EdgeColor()
			: make_color(0x9f, 0xb0, 0xc8);
		DrawLine(this, Bounds().LeftTop(), Bounds().RightTop(), color);
		DrawLine(this, Bounds().RightTop(), Bounds().RightBottom(), color);
		DrawLine(this, Bounds().RightBottom(), Bounds().LeftBottom(), color);
		DrawLine(this, Bounds().LeftBottom(), Bounds().LeftTop(), color);
	}
	if (fMode == kModeHome)
		_DrawHome();
	else
		_DrawList();
	_DrawAccount();
}


// #pragma mark - the entry point


void
R5Deskbar::ToggleMenuPanel(TBarView* barView)
{
	BAutolock locker(sPanelLock);
	if (sPanel.IsValid()) {
		sPanel.SendMessage(B_QUIT_REQUESTED);
		return;
	}
	// the click on the pebble that took the focus from the panel closed it
	// a moment ago: it does not open it again
	if (system_time() - sClosedAt < 300000)
		return;
	TMenuPanel* panel = new(std::nothrow) TMenuPanel(barView);
	if (panel == NULL)
		return;
	sPanel = BMessenger(panel);
	panel->Show();
	panel->Activate();
}
