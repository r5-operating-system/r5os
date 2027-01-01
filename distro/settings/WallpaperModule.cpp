/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Wallpaper page. Same Desktop attribute as Backgrounds, written here.
 * The Backgrounds program stays on the disk.
 *
 * Since 1 Dec 2026 (issue #4747) every screen of the extended desktop shows
 * a wallpaper, as on Windows 11: one picture on every screen by default, a
 * picture per screen (remembered by monitor key), and Span, one picture
 * across all screens. The fits and the record fields are shared with
 * Tracker in <R5Wallpaper.h>. Layout: docs/SETTINGS.md, "Wallpaper".
 */


#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <Alert.h>
#include <Bitmap.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ColorPreview.h>
#include <Control.h>
#include <Cursor.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Screen.h>
#include <String.h>
#include <StringView.h>
#include <TranslationUtils.h>
#include <Window.h>

#include <be_apps/Tracker/Background.h>

#include <CardStrip.h>
#include <ChoiceCard.h>
#include <ColorDots.h>
#include <ColorPicker.h>
#include <R5Wallpaper.h>
#include <ScreenArrangement.h>

#include <OS.h>

#include <fs_attr.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>

#include <algorithm>
#include <map>
#include <vector>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Wallpaper"


using BAppearanceKit::BCardStrip;
using BAppearanceKit::BChoiceCard;
using BAppearanceKit::BColorDots;
using BAppearanceKit::BColorPicker;
using BAppearanceKit::BScreenArrangement;
using BAppearanceKit::screen_tile;
using BPrivate::r5_wallpaper_screen;
using namespace BPrivate;
	// the fits of <R5Wallpaper.h>


static const uint32 kMsgScope = 'r5ws';
static const uint32 kMsgOtherFolder = 'r5wf';
static const uint32 kMsgCard = 'r5wc';
static const uint32 kMsgBrowse = 'r5wo';
static const uint32 kMsgFit = 'r5wp';
static const uint32 kMsgPreview = 'r5pv';
static const uint32 kMsgPreviewDone = 'r5pd';
static const uint32 kMsgOutline = 'r5ol';
static const uint32 kMsgDots = 'r5cl';
static const uint32 kMsgCustom = 'r5cu';
static const uint32 kMsgCustomColor = 'r5cc';
static const uint32 kMsgSwatch = 'r5sw';
static const uint32 kMsgRefresh = 'r5rf';
static const uint32 kMsgScreen = 'r5sc';
static const uint32 kMsgSame = 'r5sa';
static const uint32 kMsgSetFor = 'r5sf';
static const uint32 kMsgThumbnail = 'r5th';
static const uint32 kMsgWindowClosed = 'r5wx';
static const uint32 kMsgDesktopColor = 'udsc';

static const int32 kScopeCurrent = 0;
static const int32 kScopeAll = 1;
static const int32 kScopeDefault = 2;
static const int32 kScopeFolder = 3;

static const char* kBgInfo = "be:bgndimginfo";
static const char* kBgOutline = "be:bgndimginfoerasetext";
static const char* kBgPath = "be:bgndimginfopath";
static const char* kBgWorkspaces = "be:bgndimginfoworkspaces";
static const char* kBgOffset = "be:bgndimginfooffset";
static const char* kBgMode = "be:bgndimginfomode";
static const char* kBgSet = "be:bgndimginfoset";
static const char* kRecentFile = "Backgrounds_settings";

static const int32 kRecentLimit = 10;
static const int32 kMaxScreens = 8;

// The colours of Solid color: a row of dots as Windows offers tiles; the
// last is Haiku's own desktop blue.
// Twenty, so the row and "Custom color…" fit the page at 1030 wide.
static const rgb_color kSolidColors[] = {
	{ 27, 27, 27, 255 }, { 76, 76, 76, 255 }, { 122, 122, 122, 255 },
	{ 179, 179, 179, 255 }, { 255, 255, 255, 255 }, { 92, 45, 145, 255 },
	{ 142, 68, 173, 255 }, { 192, 57, 43, 255 }, { 231, 76, 60, 255 },
	{ 230, 126, 34, 255 }, { 241, 196, 15, 255 }, { 22, 160, 133, 255 },
	{ 39, 174, 96, 255 }, { 14, 102, 85, 255 }, { 31, 97, 141, 255 },
	{ 46, 134, 193, 255 }, { 93, 173, 226, 255 }, { 57, 73, 171, 255 },
	{ 109, 76, 65, 255 }, { 51, 102, 152, 255 }
};


class WallpaperModule;
class WallpaperView;


class ImageFilter : public BRefFilter {
public:
	virtual	bool				Filter(const entry_ref* ref, BNode* node,
									struct stat_beos* stat,
									const char* mimeType);
};


struct BgRecord {
	int32						workspace;
	BString						path;
	int32						fit;
	int32						x;
	int32						y;
	bool						outline;
	int32						imageSet;
	BString						screen;		// "" is every screen
};


// The screen picture. A click chooses a screen (BScreenArrangement); with
// Manual a drag on a screen moves the picture (the page had X and Y fields
// for that; owner, 1 Dec 2026: drag only).
class ScreenPicture : public BScreenArrangement {
public:
								ScreenPicture(WallpaperView* owner);

	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);

			void				SetManual(bool manual, int32 x, int32 y)
									{ fManual = manual; fX = x; fY = y; }
			void				SetRealSize(int32 id, float width);

private:
			WallpaperView*		fOwner;
			bool				fManual;
			bool				fDragging;
			int32				fX;
			int32				fY;
			BPoint				fStart;
			float				fScale;
			int32				fStartX;
			int32				fStartY;
			std::map<int32, float>	fRealWidths;
};


// The picture cards; a right click opens "Set for all screens" and "Set
// for screen N" (Windows 11).
class PictureStrip : public BCardStrip {
public:
								PictureStrip(WallpaperView* owner);

	virtual	void				MouseDown(BPoint where);

private:
			WallpaperView*		fOwner;
};


// The colour next to Fit (Fit and Center): Haiku's colour preview, which
// also takes a dropped colour; a click opens the dots.
class ColorSwatch : public BPrivate::BColorPreview {
public:
								ColorSwatch(BMessage* message);

	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseUp(BPoint where);

private:
			bigtime_t			fDown;
};


// The small windows of the page (the dots under the colour box, Custom
// color): each tells the page when it closes, so the page never keeps a
// pointer to a window that is gone.
class PageWindow : public BWindow {
public:
								PageWindow(BRect frame, const char* title,
									window_look look, uint32 flags,
									BMessenger page, bool closeOnLeave)
									:
									BWindow(frame, title, look,
										B_FLOATING_APP_WINDOW_FEEL, flags),
									fPage(page),
									fCloseOnLeave(closeOnLeave)
								{
								}

	virtual	bool				QuitRequested()
								{
									BMessage closed(kMsgWindowClosed);
									closed.AddPointer("window", this);
									fPage.SendMessage(&closed);
									return true;
								}

	virtual	void				WindowActivated(bool active)
								{
									if (!active && fCloseOnLeave)
										PostMessage(B_QUIT_REQUESTED);
								}

private:
			BMessenger			fPage;
			bool				fCloseOnLeave;
};


class WallpaperView : public BGroupView {
public:
								WallpaperView(WallpaperModule* module);
	virtual						~WallpaperView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);
			void				Apply();
			void				ShowCardMenu(int32 index, BPoint where);
			void				ShowDotsMenu(BPoint where);

private:
			void				_BuildCards();
			void				_LoadThumbnails();
			void				_MarkScope();
			void				_MarkFit();
			void				_UpdateScreens();
			void				_Refresh(status_t error = B_OK);
			void				_LoadRecent();
			void				_SaveRecent();
			void				_AddRecent(const char* path);
			void				_Targets();
			void				_OpenCustom();
			BBitmap*			_SolidCard(rgb_color color) const;
			BChoiceCard*		_PictureCard(const char* title,
									const char* subtitle,
									const BBitmap* picture) const;

			WallpaperModule*	fModule;
			ScreenPicture*		fScreens;
			BStringView*		fHint;
			BPopUpMenu*			fWorkspaceMenu;
			PictureStrip*		fCards;
			BPopUpMenu*			fFitMenu;
			BMenuField*			fFitField;
			ColorSwatch*		fSwatch;
			BStringView*		fManualHint;
			BButton*			fBrowse;
			BGroupView*			fPictureRow;
			BGroupView*			fColorRow;
			BColorDots*			fDots;
			BButton*			fCustom;
			BCheckBox*			fSame;
			BCheckBox*			fOutline;
			BFilePanel*			fImagePanel;
			BFilePanel*			fFolderPanel;
			BWindow*			fCustomWindow;
			BWindow*			fDotsWindow;
			BColorPicker*		fPicker;
			ImageFilter			fImageFilter;
			std::vector<BString>	fRecent;
			std::vector<BString>	fCardPaths;
			bool				fAdjusting;
};


class WallpaperModule : public SettingsModule,
	public SettingsRemadePage {
public:
								WallpaperModule();
	virtual						~WallpaperModule();

	virtual	const char*			Identifier() const { return "wallpaper"; }
	virtual	const char*			Name() const { return B_TRANSLATE("Wallpaper"); }
	virtual	const char*			Category() const
									{ return "personalization"; }
	virtual	const char*			Description() const
		{ return B_TRANSLATE_COMMENT("Desktop background",
			"Fixed text (AGENTS.md): translate the meaning, keep it short"); }
	virtual	const char*			Keywords() const
		{ return B_TRANSLATE_COMMENT("background wallpaper image color "
			"workspace folder screen monitor span solid",
			"Search words, separated by spaces. Keep the English words and "
			"add words in your language."); }

	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame);
	virtual	status_t			LoadSettings(SettingsContext* context);
	virtual	status_t			SaveSettings(SettingsContext* context);
	virtual	status_t			RevertSettings(SettingsContext* context);
	virtual	bool				IsModified() const;
	virtual	bool				CanApplyDefaults() const { return fDesktop; }
	virtual	status_t			ApplyDefaults(SettingsContext* context);

			const char*			Path() const { return fPath.String(); }
			int32				Fit() const { return fFit; }
			int32				OffsetX() const { return fOffsetX; }
			int32				OffsetY() const { return fOffsetY; }
			bool				Outline() const { return fOutline; }
			rgb_color			Color() const { return fColor; }
			bool				IsDesktop() const { return fDesktop; }
			int32				Scope() const { return fScope; }
			const char*			NodePath() const { return fNodePath.String(); }
			int32				PictureCount() const
									{ return (int32)fPictures.size(); }
			const char*			PictureAt(int32 index) const;

			// The screens, the main screen first (app_server's order).
			int32				CountScreens() const
									{ return (int32)fScreens.size(); }
			const r5_wallpaper_screen& ScreenAt(int32 index) const
									{ return fScreens[index]; }
			void				ReloadScreens();
			// -1: every screen (the check box), else a screen index.
			int32				Target() const { return fTarget; }
			void				SetTarget(int32 target);
			// What a screen shows on the current workspace.
			bool				ScreenShows(int32 index, BString& path,
									int32& fit, BPoint& offset) const;
			bool				ScreenWillShow(int32 index, BString& path,
									int32& fit, BPoint& offset) const;
			bool				HasScreenPictures() const;

			BBitmap*			Picture(const char* path);
			BBitmap*			Thumbnail(const char* path) const;
			void				SetThumbnail(const char* path,
									BBitmap* bitmap);

			void				SetPicture(const char* path);
			void				SetFit(int32 fit);
			void				SetOffset(int32 x, int32 y);
			void				SetOutline(bool outline);
			void				SetColor(rgb_color color);
			void				AdoptDesktopColor(rgb_color color);
			status_t			SelectScope(int32 scope, const char* folder);
			void				AddPicture(const char* path);
			void				ClearView(WallpaperView* view);

private:
			status_t			_LoadDesktop();
			status_t			_LoadNode(const char* path, bool desktop);
			void				_AdoptRecord();
			void				_RememberPicture(const char* path);
			void				_ScanArtwork();
			void				_Changed();
			void				_RememberOpened();
			void				_RestoreOpened();
			bool				_OpenedDiffers() const;
			int32				_FindRecord(int32 mask, const BString& key)
									const;

			WallpaperView*		fView;
			SettingsContext*	fContext;
			std::vector<BgRecord>	fRecords;
			std::vector<BString>	fPictures;
			std::vector<r5_wallpaper_screen>	fScreens;
			std::map<BString, BBitmap*>	fPictureCache;
			std::map<BString, BBitmap*>	fThumbnails;
			BString				fNodePath;
			BString				fPath;
			int32				fScope;
			int32				fTarget;
			int32				fFit;
			int32				fOffsetX;
			int32				fOffsetY;
			bool				fOutline;
			int32				fImageSet;
			rgb_color			fColor;
			bool				fDesktop;
			bool				fModified;
			bool				fHaveOpened;
			std::vector<BgRecord>	fOpenedRecords;
			BString				fOpenedPath;
			BString				fOpenedNode;
			int32				fOpenedScope;
			int32				fOpenedTarget;
			int32				fOpenedFit;
			int32				fOpenedX;
			int32				fOpenedY;
			bool				fOpenedOutline;
			int32				fOpenedImageSet;
			rgb_color			fOpenedColor;
			bool				fOpenedDesktop;
};


// #pragma mark - helpers


static bool
same_color(rgb_color a, rgb_color b)
{
	return a.red == b.red && a.green == b.green && a.blue == b.blue
		&& a.alpha == b.alpha;
}


static int32
workspace_bit()
{
	uint32 mask = 1;
	int32 workspace = current_workspace();
	while (workspace > 0) {
		mask <<= 1;
		workspace--;
	}
	return (int32)mask;
}


/*!	The record a screen with \a key shows on the workspace \a mask: one for
	that screen before one for every screen, one for this workspace alone
	before one for more (Tracker's BackgroundImage::_R5InfoFor()). An empty
	\a key asks for the record for every screen.
*/
static int32
find_record(const std::vector<BgRecord>& records, int32 mask,
	const BString& key)
{
	int32 best = -1;
	int32 bestRank = 0;
	for (int32 i = 0; i < (int32)records.size(); i++) {
		uint32 workspace = (uint32)records[i].workspace;
		if ((workspace & (uint32)mask) == 0)
			continue;
		bool forScreen = records[i].screen.Length() > 0;
		if (forScreen && (key.Length() == 0 || records[i].screen != key))
			continue;
		int32 rank = (forScreen ? 2 : 0)
			+ (workspace == (uint32)mask ? 1 : 0) + 1;
		if (rank > bestRank) {
			best = i;
			bestRank = rank;
		}
	}
	return best;
}


static bool
image_file(const char* path, BNode& node)
{
	BNodeInfo info(&node);
	char type[B_MIME_TYPE_LENGTH];
	if (info.GetType(type) == B_OK && strncmp(type, "image/", 6) == 0)
		return true;

	const char* leaf = strrchr(path, '/');
	leaf = leaf != NULL ? leaf + 1 : path;
	const char* dot = strrchr(leaf, '.');
	if (dot == NULL)
		return false;
	BString extension(dot);
	return extension.ICompare(".png") == 0 || extension.ICompare(".jpg") == 0
		|| extension.ICompare(".jpeg") == 0 || extension.ICompare(".gif") == 0
		|| extension.ICompare(".bmp") == 0 || extension.ICompare(".tga") == 0
		|| extension.ICompare(".tif") == 0 || extension.ICompare(".tiff") == 0
		|| extension.ICompare(".webp") == 0;
}


static bool
leaf_less(const BString& left, const BString& right)
{
	BPath leftPath(left.String());
	BPath rightPath(right.String());
	BString leftLeaf(leftPath.InitCheck() == B_OK
		? leftPath.Leaf() : left.String());
	BString rightLeaf(rightPath.InitCheck() == B_OK
		? rightPath.Leaf() : right.String());
	int compare = leftLeaf.ICompare(rightLeaf);
	if (compare == 0)
		return left.ICompare(right) < 0;
	return compare < 0;
}


static bool
system_picture(const BString& path)
{
	BPath artwork;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &artwork) != B_OK)
		return false;
	artwork.Append("artwork");
	BString prefix(artwork.Path());
	prefix << "/";
	return path.StartsWith(prefix);
}


static status_t
ensure_directory(const char* path)
{
	status_t status = create_directory(path, 0755);
	if (status == B_FILE_EXISTS)
		return B_OK;
	return status;
}


static status_t
default_folder(BPath& path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	path.Append("Tracker");
	status = ensure_directory(path.Path());
	if (status != B_OK)
		return status;
	path.Append("DefaultFolderTemplate");
	return ensure_directory(path.Path());
}


static status_t
read_records(BNode& node, std::vector<BgRecord>& records)
{
	records.clear();
	attr_info info;
	if (node.GetAttrInfo(kBgInfo, &info) != B_OK || info.size <= 0)
		return B_OK;

	char* buffer = new(std::nothrow) char[info.size];
	if (buffer == NULL)
		return B_NO_MEMORY;
	ssize_t bytes = node.ReadAttr(kBgInfo, B_MESSAGE_TYPE, 0, buffer,
		info.size);
	BMessage stored;
	status_t status = bytes == info.size ? stored.Unflatten(buffer, bytes) : B_ERROR;
	delete[] buffer;
	if (status != B_OK)
		return status;

	for (int32 index = 0; ; index++) {
		const char* picture = NULL;
		if (stored.FindString(kBgPath, index, &picture) != B_OK)
			break;
		BgRecord record;
		record.path = picture != NULL ? picture : "";
		record.x = 0;
		record.y = 0;
		// Find*() sets the value to 0 before it looks: a file without a
		// field would put the picture on no workspace.
		record.workspace = stored.GetInt32(kBgWorkspaces, index,
			(int32)B_ALL_WORKSPACES);
		int32 mode = stored.GetInt32(kBgMode, index, R5_WALLPAPER_MANUAL);
		if (mode < R5_WALLPAPER_MANUAL || mode > R5_WALLPAPER_TILE)
			mode = R5_WALLPAPER_MANUAL;
		// A record from Haiku or Backgrounds has no R5 fields: every
		// screen, the fit of its mode.
		record.fit = stored.GetInt32(R5_BACKGROUND_FIT, index, mode);
		if (!BPrivate::r5_wallpaper_valid_fit(record.fit))
			record.fit = mode;
		record.outline = stored.GetBool(kBgOutline, index, true);
		record.imageSet = stored.GetInt32(kBgSet, index, 0);
		const char* screen = NULL;
		if (stored.FindString(R5_BACKGROUND_SCREEN, index, &screen) == B_OK
			&& screen != NULL)
			record.screen = screen;
		BPoint offset;
		if (stored.FindPoint(kBgOffset, index, &offset) == B_OK) {
			record.x = (int32)offset.x;
			record.y = (int32)offset.y;
		}
		records.push_back(record);
	}
	return B_OK;
}


static status_t
write_records(BNode& node, const std::vector<BgRecord>& records, bool desktop)
{
	BMessage stored;
	for (int32 i = 0; i < (int32)records.size(); i++) {
		const BgRecord& record = records[i];
		stored.AddBool(kBgOutline, record.outline);
		stored.AddString(kBgPath, record.path.String());
		stored.AddInt32(kBgWorkspaces, record.workspace);
		stored.AddPoint(kBgOffset, BPoint(record.x, record.y));
		stored.AddInt32(kBgMode,
			BPrivate::r5_wallpaper_haiku_mode(record.fit));
		if (desktop) {
			stored.AddInt32(kBgSet, record.imageSet);
			stored.AddInt32(R5_BACKGROUND_FIT, record.fit);
			stored.AddString(R5_BACKGROUND_SCREEN, record.screen.String());
		}
	}

	ssize_t flat = stored.FlattenedSize();
	if (flat < B_OK)
		return flat;
	char* buffer = new(std::nothrow) char[flat];
	if (buffer == NULL)
		return B_NO_MEMORY;
	status_t status = stored.Flatten(buffer, flat);
	if (status != B_OK) {
		delete[] buffer;
		return status;
	}
	ssize_t written = node.WriteAttr(kBgInfo, B_MESSAGE_TYPE, 0, buffer, flat);
	delete[] buffer;
	if (written < B_OK)
		return written;
	if (written != flat)
		return B_ERROR;
	return B_OK;
}


struct NotifyJob {
	bool						desktop;
	bool						custom;
	char						path[B_PATH_NAME_LENGTH];
};


static void
notify_tracker(const NotifyJob& job)
{
	BMessenger tracker("application/x-vnd.Be-TRAK");
	if (!tracker.IsValid()) {
		syslog(LOG_ERR, "settings wallpaper: Tracker is not running\n");
		return;
	}
	if (job.desktop) {
		tracker.SendMessage(B_RESTORE_BACKGROUND_IMAGE);
		BMessenger screen("application/x-vnd.Haiku-Screen");
		if (screen.IsValid())
			screen.SendMessage(kMsgDesktopColor);
		return;
	}

	for (int32 i = 0; ; i++) {
		BMessage message(B_GET_PROPERTY);
		message.AddSpecifier("Poses");
		message.AddSpecifier("Window", i);
		BMessage reply;
		tracker.SendMessage(&message, &reply);

		int32 error = B_OK;
		if (reply.what == B_MESSAGE_NOT_UNDERSTOOD
			&& reply.FindInt32("error", &error) == B_OK) {
			if (error == B_BAD_INDEX)
				break;
			if (error != B_BAD_SCRIPT_SYNTAX)
				continue;
		}

		BMessenger window;
		if (reply.FindMessenger("result", &window) != B_OK)
			continue;

		if (job.custom) {
			BMessage pathMessage(B_GET_PROPERTY);
			pathMessage.AddSpecifier("Path");
			pathMessage.AddSpecifier("Poses");
			pathMessage.AddSpecifier("Window", i);
			BMessage pathReply;
			tracker.SendMessage(&pathMessage, &pathReply);
			if (pathReply.what == B_MESSAGE_NOT_UNDERSTOOD)
				continue;
			entry_ref ref;
			if (pathReply.FindRef("result", &ref) == B_OK) {
				BPath path(&ref);
				if (path.InitCheck() != B_OK
					|| strcmp(path.Path(), job.path) != 0)
					continue;
			}
		}
		window.SendMessage(B_RESTORE_BACKGROUND_IMAGE);
	}
}


static int32
notify_thread(void* data)
{
	NotifyJob* job = static_cast<NotifyJob*>(data);
	if (job != NULL) {
		notify_tracker(*job);
		delete job;
	}
	return 0;
}


static void
start_notify(bool desktop, bool custom, const char* path)
{
	NotifyJob* job = new(std::nothrow) NotifyJob;
	if (job == NULL)
		return;
	job->desktop = desktop;
	job->custom = custom;
	job->path[0] = '\0';
	if (path != NULL)
		strlcpy(job->path, path, sizeof(job->path));
	thread_id thread = spawn_thread(notify_thread, "wallpaper notify",
		B_NORMAL_PRIORITY, job);
	if (thread < 0 || resume_thread(thread) != B_OK) {
		notify_thread(job);
	}
}


static BRect
page_screen_frame(BWindow* window)
{
	return window != NULL ? BScreen(window).Frame() : BScreen().Frame();
}


/*!	\a picture as B_RGB32 or B_RGBA32, so the pixels can be read the same
	way for every file type; NULL when it cannot be converted. \a copied
	says whether the caller owns a copy.
*/
static BBitmap*
readable_picture(BBitmap* picture, bool& copied)
{
	copied = false;
	if (picture == NULL)
		return NULL;
	color_space space = picture->ColorSpace();
	if (space == B_RGB32 || space == B_RGBA32)
		return picture;
	BBitmap* copy = new(std::nothrow) BBitmap(picture->Bounds(), B_RGBA32);
	if (copy == NULL || copy->InitCheck() != B_OK
		|| copy->ImportBits(picture) != B_OK) {
		delete copy;
		return NULL;
	}
	copied = true;
	return copy;
}


/*!	A picture of \a width by \a height pixels: \a source as it shows on a
	screen with the frame \a screen, with \a area the rectangle the fit is
	computed in (the screen, or for Span the rectangle around all screens;
	desktop coordinates), over \a color. The same math as Tracker
	(<R5Wallpaper.h>); the old preview stretched "Scale to fit" while the
	desktop cropped it. Computed on the pixels, four samples per pixel: an
	offscreen view lost the red channel of a scaled bitmap in QEMU
	(1 Dec 2026). NULL when there is no memory. The caller owns it.
*/
static BBitmap*
render_bitmap(float width, float height, BBitmap* source, BRect screen,
	BRect area, int32 fit, BPoint offset, rgb_color color)
{
	BRect bounds(0, 0, std::max(1.0f, floorf(width)) - 1,
		std::max(1.0f, floorf(height)) - 1);
	BBitmap* bitmap = new(std::nothrow) BBitmap(bounds, B_RGB32);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK) {
		delete bitmap;
		return NULL;
	}
	int32 outWidth = bounds.IntegerWidth() + 1;
	int32 outHeight = bounds.IntegerHeight() + 1;
	uint8* outBits = (uint8*)bitmap->Bits();
	int32 outRow = bitmap->BytesPerRow();

	bool copied = false;
	BBitmap* picture = readable_picture(source, copied);
	BRect destination;
	int32 inWidth = 0;
	int32 inHeight = 0;
	const uint8* inBits = NULL;
	int32 inRow = 0;
	bool alpha = false;
	if (picture != NULL && screen.Width() >= 1) {
		destination = BPrivate::r5_wallpaper_destination(picture->Bounds(),
			area, fit, offset);
		inWidth = picture->Bounds().IntegerWidth() + 1;
		inHeight = picture->Bounds().IntegerHeight() + 1;
		inBits = (const uint8*)picture->Bits();
		inRow = picture->BytesPerRow();
		alpha = picture->ColorSpace() == B_RGBA32;
	}
	float scale = (screen.Width() + 1) / (float)outWidth;
	float destWidth = destination.Width() + 1;
	float destHeight = destination.Height() + 1;

	for (int32 y = 0; y < outHeight; y++) {
		uint8* out = outBits + y * outRow;
		for (int32 x = 0; x < outWidth; x++) {
			float red = 0, green = 0, blue = 0;
			for (int32 sample = 0; sample < 4; sample++) {
				// The desktop point under this sample.
				float px = screen.left + (x + 0.25f + 0.5f * (sample & 1))
					* scale;
				float py = screen.top + (y + 0.25f + 0.5f * (sample >> 1))
					* scale;
				rgb_color pixel = color;
				if (inBits != NULL && destWidth >= 1 && destHeight >= 1) {
					float u = (px - destination.left) / destWidth;
					float v = (py - destination.top) / destHeight;
					if (fit == R5_WALLPAPER_TILE) {
						u -= floorf(u);
						v -= floorf(v);
					}
					if (u >= 0 && u < 1 && v >= 0 && v < 1) {
						int32 sx = std::min(inWidth - 1, (int32)(u * inWidth));
						int32 sy = std::min(inHeight - 1,
							(int32)(v * inHeight));
						const uint8* in = inBits + sy * inRow + sx * 4;
						// B_RGB32 and B_RGBA32 in memory: blue, green, red,
						// alpha.
						float a = alpha ? in[3] / 255.0f : 1.0f;
						pixel.blue = (uint8)(in[0] * a + color.blue * (1 - a));
						pixel.green = (uint8)(in[1] * a
							+ color.green * (1 - a));
						pixel.red = (uint8)(in[2] * a + color.red * (1 - a));
					}
				}
				red += pixel.red;
				green += pixel.green;
				blue += pixel.blue;
			}
			out[x * 4 + 0] = (uint8)(blue / 4);
			out[x * 4 + 1] = (uint8)(green / 4);
			out[x * 4 + 2] = (uint8)(red / 4);
			out[x * 4 + 3] = 255;
		}
	}
	if (copied)
		delete picture;
	return bitmap;
}


// #pragma mark - ImageFilter


bool
ImageFilter::Filter(const entry_ref* ref, BNode* node, struct stat_beos* stat,
	const char* mimeType)
{
	(void)stat;
	(void)mimeType;
	if (ref == NULL || node == NULL)
		return false;
	if (node->IsDirectory())
		return true;
	BPath path(ref);
	if (path.InitCheck() != B_OK)
		return false;
	return image_file(path.Path(), *node);
}


// #pragma mark - ScreenPicture


ScreenPicture::ScreenPicture(WallpaperView* owner)
	:
	BScreenArrangement("screens", new BMessage(kMsgScreen)),
	fOwner(owner),
	fManual(false),
	fDragging(false),
	fX(0),
	fY(0),
	fScale(1),
	fStartX(0),
	fStartY(0)
{
	SetDraggable(false);
}


void
ScreenPicture::SetRealSize(int32 id, float width)
{
	fRealWidths[id] = width;
}


void
ScreenPicture::MouseDown(BPoint where)
{
	if (fManual && IsEnabled()) {
		for (int32 i = 0; i < CountScreens(); i++) {
			screen_tile tile;
			if (!ScreenAt(i, &tile))
				continue;
			BRect content = ScreenContentFrame(tile.id);
			if (!content.IsValid() || !content.Contains(where))
				continue;
			float realWidth = fRealWidths.count(tile.id) > 0
				? fRealWidths[tile.id] : content.Width();
			fScale = realWidth / std::max(1.0f, content.Width());
			fStart = where;
			fStartX = fX;
			fStartY = fY;
			fDragging = true;
			SetMouseEventMask(B_POINTER_EVENTS,
				B_LOCK_WINDOW_FOCUS | B_NO_POINTER_HISTORY);
			BCursor cursor(B_CURSOR_ID_GRABBING);
			SetViewCursor(&cursor);
			// A drag moves the picture; it does not choose a screen.
			return;
		}
	}
	BScreenArrangement::MouseDown(where);
}


void
ScreenPicture::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	if (!fDragging) {
		BScreenArrangement::MouseMoved(where, transit, dragMessage);
		return;
	}
	BMessage update(kMsgPreview);
	update.AddInt32("x", fStartX + (int32)roundf((where.x - fStart.x) * fScale));
	update.AddInt32("y", fStartY + (int32)roundf((where.y - fStart.y) * fScale));
	BMessenger(fOwner).SendMessage(&update);
}


void
ScreenPicture::MouseUp(BPoint where)
{
	if (fDragging) {
		fDragging = false;
		BCursor cursor(B_CURSOR_ID_SYSTEM_DEFAULT);
		SetViewCursor(&cursor);
		BMessenger(fOwner).SendMessage(kMsgPreviewDone);
	}
	BScreenArrangement::MouseUp(where);
}


// #pragma mark - PictureStrip


PictureStrip::PictureStrip(WallpaperView* owner)
	:
	BCardStrip("pictures", new BMessage(kMsgCard)),
	fOwner(owner)
{
}


void
PictureStrip::MouseDown(BPoint where)
{
	uint32 buttons = 0;
	if (Window() != NULL && Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", (int32*)&buttons);
	if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
		int32 index = IndexAt(where);
		if (index >= 0 && fOwner != NULL)
			fOwner->ShowCardMenu(index, ConvertToScreen(where));
		return;
	}
	BCardStrip::MouseDown(where);
}


// #pragma mark - ColorSwatch


ColorSwatch::ColorSwatch(BMessage* message)
	:
	BPrivate::BColorPreview("swatch", NULL, message),
	fDown(0)
{
}


void
ColorSwatch::MouseDown(BPoint where)
{
	fDown = system_time();
	BPrivate::BColorPreview::MouseDown(where);
}


void
ColorSwatch::MouseUp(BPoint where)
{
	BPrivate::BColorPreview::MouseUp(where);
	// A short click opens the dots; a longer press drags the colour
	// (BColorPreview starts that after 0.3 s).
	if (fDown != 0 && system_time() - fDown < 300000
		&& Bounds().Contains(where) && IsEnabled()) {
		BMessage open(kMsgSwatch);
		open.AddPoint("where", ConvertToScreen(Bounds().LeftBottom()));
		Messenger().SendMessage(&open);
	}
	fDown = 0;
}


// #pragma mark - WallpaperView


WallpaperView::WallpaperView(WallpaperModule* module)
	:
	BGroupView("wallpaper", B_VERTICAL, B_USE_DEFAULT_SPACING),
		// the name lets a test script reach the page with hey
	fModule(module),
	fImagePanel(NULL),
	fFolderPanel(NULL),
	fCustomWindow(NULL),
	fDotsWindow(NULL),
	fPicker(NULL),
	fAdjusting(false)
{
	fScreens = new ScreenPicture(this);
	fScreens->SetExplicitMinSize(BSize(B_SIZE_UNSET, 150));
	fScreens->SetExplicitPreferredSize(BSize(B_SIZE_UNSET, 170));

	fHint = new BStringView("hint", "");
	fHint->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	fWorkspaceMenu = new BPopUpMenu("workspace");
	BMessage* current = new BMessage(kMsgScope);
	current->AddInt32("scope", kScopeCurrent);
	BMenuItem* currentItem = new BMenuItem(
		B_TRANSLATE("Current workspace"), current);
	fWorkspaceMenu->AddItem(currentItem);
	BMessage* all = new BMessage(kMsgScope);
	all->AddInt32("scope", kScopeAll);
	fWorkspaceMenu->AddItem(new BMenuItem(B_TRANSLATE("All workspaces"),
		all));
	currentItem->SetMarked(true);
	fWorkspaceMenu->AddSeparatorItem();
	BMessage* fallback = new BMessage(kMsgScope);
	fallback->AddInt32("scope", kScopeDefault);
	fWorkspaceMenu->AddItem(new BMenuItem(B_TRANSLATE("Default folder"),
		fallback));
	fWorkspaceMenu->AddItem(new BMenuItem(
		B_TRANSLATE("Other folder" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOtherFolder)));
	BMenuField* workspaceField = new BMenuField("workspace", NULL,
		fWorkspaceMenu);
	workspaceField->SetExplicitMaxSize(BSize(B_SIZE_UNSET, B_SIZE_UNSET));

	fCards = new PictureStrip(this);

	fFitMenu = new BPopUpMenu("fit");
	struct item { const char* label; int32 fit; };
	const item items[] = {
		{ B_TRANSLATE_MARK("Fill"), R5_WALLPAPER_FILL },
		{ B_TRANSLATE_MARK("Fit"), R5_WALLPAPER_FIT },
		{ B_TRANSLATE_MARK("Stretch"), R5_WALLPAPER_STRETCH },
		{ B_TRANSLATE_MARK("Tile"), R5_WALLPAPER_TILE },
		{ B_TRANSLATE_MARK("Center"), R5_WALLPAPER_CENTER },
		{ B_TRANSLATE_MARK("Span"), R5_WALLPAPER_SPAN },
		{ B_TRANSLATE_MARK("Manual"), R5_WALLPAPER_MANUAL }
	};
	for (uint32 i = 0; i < sizeof(items) / sizeof(items[0]); i++) {
		BMessage* message = new BMessage(kMsgFit);
		message->AddInt32("fit", items[i].fit);
		fFitMenu->AddItem(new BMenuItem(
			B_TRANSLATE_NOCOLLECT(items[i].label), message));
	}
	fFitField = new BMenuField("fit", B_TRANSLATE("Fit:"), fFitMenu);

	fSwatch = new ColorSwatch(new BMessage(kMsgDots));
	float swatch = roundf(be_plain_font->Size() * 1.6f);
	fSwatch->SetExplicitSize(BSize(swatch * 1.6f, swatch));

	fManualHint = new BStringView("manual hint",
		B_TRANSLATE("Drag the picture on a screen to place it."));

	fBrowse = new BButton("browse", B_TRANSLATE("Browse" B_UTF8_ELLIPSIS),
		new BMessage(kMsgBrowse));

	fDots = new BColorDots("dots", new BMessage(kMsgDots));
	fDots->SetColors(kSolidColors,
		(int32)(sizeof(kSolidColors) / sizeof(kSolidColors[0])));
	fCustom = new BButton("custom", B_TRANSLATE("Custom color" B_UTF8_ELLIPSIS),
		new BMessage(kMsgCustom));

	fSame = new BCheckBox(B_TRANSLATE("Same picture on every screen"),
		new BMessage(kMsgSame));
	fOutline = new BCheckBox(B_TRANSLATE("Icon label outline"),
		new BMessage(kMsgOutline));

	fPictureRow = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(fPictureRow)
		.Add(fFitField->CreateLabelLayoutItem())
		.Add(fFitField->CreateMenuBarLayoutItem())
		.Add(fSwatch)
		.Add(fManualHint)
		.AddGlue()
		.Add(fBrowse);

	fColorRow = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
	BLayoutBuilder::Group<>(fColorRow)
		.Add(fDots)
		.Add(fCustom)
		.AddGlue();

	BLayoutBuilder::Group<>(this)
		.SetInsets(0, 0, 0, 0)
		.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING)
			.Add(fScreens, 1)
			.AddGroup(B_HORIZONTAL)
				.Add(fHint)
				.AddGlue()
				.Add(workspaceField)
				.End()
			.End()
		.Add(fCards)
		.Add(fPictureRow)
		.Add(fColorRow)
		.AddGroup(B_HORIZONTAL, B_USE_BIG_SPACING)
			.Add(fSame)
			.Add(fOutline)
			.AddGlue()
			.End()
		.AddGlue(0);

	_LoadRecent();
	Apply();
}


WallpaperView::~WallpaperView()
{
	delete fFolderPanel;
	delete fImagePanel;
	if (fModule != NULL)
		fModule->ClearView(this);
}


void
WallpaperView::_Targets()
{
	fWorkspaceMenu->SetTargetForItems(this);
	fFitMenu->SetTargetForItems(this);
	fScreens->SetTarget(this);
	fCards->SetTarget(this);
	fSwatch->SetTarget(this);
	fBrowse->SetTarget(this);
	fDots->SetTarget(this);
	fCustom->SetTarget(this);
	fSame->SetTarget(this);
	fOutline->SetTarget(this);
}


void
WallpaperView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	if (fImagePanel == NULL) {
		BPath artwork;
		entry_ref ref;
		if (find_directory(B_SYSTEM_DATA_DIRECTORY, &artwork) == B_OK) {
			artwork.Append("artwork");
			get_ref_for_path(artwork.Path(), &ref);
		}
		fImagePanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this), &ref,
			B_FILE_NODE, false, NULL, &fImageFilter);
		fImagePanel->SetButtonLabel(B_DEFAULT_BUTTON, B_TRANSLATE("Select"));
		fFolderPanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this), NULL,
			B_DIRECTORY_NODE, false, NULL);
		fFolderPanel->SetButtonLabel(B_DEFAULT_BUTTON, B_TRANSLATE("Select"));
	}
	_Targets();
	// The quiet text colour of the page captions (the screen picture's).
	rgb_color quiet = mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_PANEL_TEXT_COLOR), 140);
	fHint->SetHighColor(quiet);
	fManualHint->SetHighColor(quiet);
	if (fModule != NULL)
		fModule->ReloadScreens();
	Apply();
	_LoadThumbnails();
}


void
WallpaperView::DetachedFromWindow()
{
	if (fCustomWindow != NULL && fCustomWindow->Lock())
		fCustomWindow->Quit();
	if (fDotsWindow != NULL && fDotsWindow->Lock())
		fDotsWindow->Quit();
	fCustomWindow = NULL;
	fDotsWindow = NULL;
	fPicker = NULL;
	BGroupView::DetachedFromWindow();
}


void
WallpaperView::_LoadRecent()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return;
	path.Append(kRecentFile);
	BFile file(path.Path(), B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return;
	BMessage settings;
	if (settings.Unflatten(&file) != B_OK)
		return;
	BString folder;
	for (int32 i = 0; settings.FindString("recentfolder", i, &folder) == B_OK;
		i++) {
		if ((int32)fRecent.size() >= kRecentLimit)
			break;
		_AddRecent(folder.String());
	}
}


void
WallpaperView::_SaveRecent()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return;
	path.Append(kRecentFile);
	BMessage settings;
	BFile file(path.Path(), B_READ_WRITE | B_CREATE_FILE);
	if (file.InitCheck() == B_OK)
		settings.Unflatten(&file);
	settings.RemoveName("recentfolder");
	for (int32 i = 0; i < (int32)fRecent.size(); i++)
		settings.AddString("recentfolder", fRecent[i].String());
	file.Seek(0, SEEK_SET);
	if (settings.Flatten(&file) == B_OK)
		file.SetSize(file.Position());
}


void
WallpaperView::_AddRecent(const char* path)
{
	if (path == NULL || path[0] == '\0')
		return;
	for (int32 i = 0; i < (int32)fRecent.size(); i++) {
		if (fRecent[i] == path)
			return;
	}
	if ((int32)fRecent.size() >= kRecentLimit) {
		fRecent.erase(fRecent.begin());
		if (fWorkspaceMenu->CountItems() > 6)
			delete fWorkspaceMenu->RemoveItem((int32)6);
	}
	if (fRecent.empty() && fWorkspaceMenu->CountItems() == 5)
		fWorkspaceMenu->AddSeparatorItem();
	BMessage* message = new BMessage(kMsgScope);
	message->AddInt32("scope", kScopeFolder);
	message->AddString("path", path);
	BPath folder(path);
	BString label(B_TRANSLATE("Folder: %folder%"));
	label.ReplaceFirst("%folder%",
		folder.InitCheck() == B_OK ? folder.Leaf() : path);
	fWorkspaceMenu->AddItem(new BMenuItem(label.String(), message));
	fRecent.push_back(path);
}


BBitmap*
WallpaperView::_SolidCard(rgb_color color) const
{
	BSize size = fCards->PictureSize();
	return render_bitmap(size.width, size.height, NULL, BRect(), BRect(), 0,
		B_ORIGIN, color);
}


/*!	One picture card: a BChoiceCard drawn as a card of the strip, the
	picture at the left and the title and the subtitle beside it (#4996).
*/
BChoiceCard*
WallpaperView::_PictureCard(const char* title, const char* subtitle,
	const BBitmap* picture) const
{
	BChoiceCard* card = new BChoiceCard(NULL, title, subtitle);
	card->SetPictureBeside(fCards->PictureSize());
	card->SetPicture(picture);
	return card;
}


/*!	The cards: Solid color first (Default for a folder), then the
	pictures, sorted by name. A picture's thumbnail comes from the module's
	cache or from the loader thread.
*/
void
WallpaperView::_BuildCards()
{
	std::vector<BString> pictures;
	if (fModule != NULL) {
		for (int32 i = 0; i < fModule->PictureCount(); i++)
			pictures.push_back(fModule->PictureAt(i));
	}
	std::sort(pictures.begin(), pictures.end(), leaf_less);

	bool rebuild = fCardPaths.size() != pictures.size() + 1;
	for (uint32 i = 0; !rebuild && i < pictures.size(); i++)
		rebuild = fCardPaths[i + 1] != pictures[i];

	bool desktop = fModule == NULL || fModule->IsDesktop();
	rgb_color color = fModule != NULL ? fModule->Color()
		: make_color(51, 102, 152);
	if (rebuild) {
		fCards->MakeEmpty();
		fCardPaths.clear();
		BBitmap* solid = _SolidCard(color);
		fCards->AddCard(_PictureCard(desktop
			? B_TRANSLATE("Solid color") : B_TRANSLATE("Default"), "", solid));
		delete solid;
		fCardPaths.push_back("");
		for (uint32 i = 0; i < pictures.size(); i++) {
			BPath path(pictures[i].String());
			const char* leaf = path.InitCheck() == B_OK
				? path.Leaf() : pictures[i].String();
			BBitmap* thumbnail = fModule != NULL
				? fModule->Thumbnail(pictures[i].String()) : NULL;
			fCards->AddCard(_PictureCard(leaf,
				system_picture(pictures[i])
					? B_TRANSLATE("System") : B_TRANSLATE("Yours"),
				thumbnail));
			fCardPaths.push_back(pictures[i]);
		}
	} else if (fCards->CardAt(0) != NULL) {
		BBitmap* solid = _SolidCard(color);
		fCards->CardAt(0)->SetPicture(solid);
		fCards->CardAt(0)->SetLabel(desktop
			? B_TRANSLATE("Solid color") : B_TRANSLATE("Default"));
		delete solid;
	}

	const char* selected = fModule != NULL ? fModule->Path() : "";
	int32 index = 0;
	for (uint32 i = 1; i < fCardPaths.size(); i++) {
		if (fCardPaths[i] == selected)
			index = (int32)i;
	}
	fCards->Select(index);
}


struct ThumbnailJob {
	BMessenger					target;
	std::vector<BString>		paths;
	float						width;
	float						height;
};


static int32
thumbnail_thread(void* data)
{
	ThumbnailJob* job = static_cast<ThumbnailJob*>(data);
	for (uint32 i = 0; i < job->paths.size() && job->target.IsValid(); i++) {
		BBitmap* picture = BTranslationUtils::GetBitmap(
			job->paths[i].String());
		if (picture == NULL)
			continue;
		BRect area(0, 0, job->width - 1, job->height - 1);
		BBitmap* thumbnail = render_bitmap(job->width, job->height, picture,
			area, area, R5_WALLPAPER_FILL, B_ORIGIN, make_color(0, 0, 0));
		delete picture;
		if (thumbnail == NULL)
			continue;
		BMessage message(kMsgThumbnail);
		BMessage archive;
		if (thumbnail->Archive(&archive) == B_OK) {
			message.AddString("path", job->paths[i]);
			message.AddMessage("bitmap", &archive);
			job->target.SendMessage(&message);
		}
		delete thumbnail;
	}
	delete job;
	return 0;
}


void
WallpaperView::_LoadThumbnails()
{
	if (fModule == NULL)
		return;
	ThumbnailJob* job = new(std::nothrow) ThumbnailJob;
	if (job == NULL)
		return;
	job->target = BMessenger(this);
	BSize size = fCards->PictureSize();
	job->width = std::max(8.0f, size.width);
	job->height = std::max(8.0f, size.height);
	for (int32 i = 0; i < fModule->PictureCount(); i++) {
		if (fModule->Thumbnail(fModule->PictureAt(i)) == NULL)
			job->paths.push_back(fModule->PictureAt(i));
	}
	if (job->paths.empty()) {
		delete job;
		return;
	}
	thread_id thread = spawn_thread(thumbnail_thread, "wallpaper thumbnails",
		B_LOW_PRIORITY, job);
	if (thread < 0 || resume_thread(thread) != B_OK)
		delete job;
}


void
WallpaperView::_MarkScope()
{
	if (fModule == NULL)
		return;
	int32 scope = fModule->Scope();
	const char* node = fModule->NodePath();
	for (int32 i = 0; i < fWorkspaceMenu->CountItems(); i++) {
		BMenuItem* item = fWorkspaceMenu->ItemAt(i);
		BMessage* message = item->Message();
		if (message == NULL)
			continue;
		int32 itemScope = -1;
		if (message->FindInt32("scope", &itemScope) != B_OK)
			continue;
		bool mark = itemScope == scope && scope != kScopeFolder;
		if (scope == kScopeFolder && itemScope == kScopeFolder) {
			const char* path = NULL;
			message->FindString("path", &path);
			mark = path != NULL && node != NULL && strcmp(path, node) == 0;
		}
		if (mark)
			item->SetMarked(true);
	}
}


void
WallpaperView::_MarkFit()
{
	int32 fit = fModule != NULL ? fModule->Fit() : R5_WALLPAPER_FILL;
	bool desktop = fModule != NULL && fModule->IsDesktop();
	bool several = fModule != NULL && fModule->CountScreens() > 1;
	for (int32 i = 0; i < fFitMenu->CountItems(); i++) {
		BMenuItem* item = fFitMenu->ItemAt(i);
		int32 itemFit = R5_WALLPAPER_MANUAL;
		if (item->Message() != NULL)
			item->Message()->FindInt32("fit", &itemFit);
		item->SetMarked(itemFit == fit);
		// A folder window has Haiku's Manual and Tile only; Span needs
		// more than one screen.
		bool enabled = desktop || itemFit == R5_WALLPAPER_MANUAL
			|| itemFit == R5_WALLPAPER_TILE;
		if (itemFit == R5_WALLPAPER_SPAN)
			enabled = desktop && several;
		item->SetEnabled(enabled);
	}
}


/*!	The screen picture: the screens on one line, in the order they stand
	on the desk (left to right), each at its own size, numbered as on the
	Display page; each shows its picture as it is on the screen.
*/
void
WallpaperView::_UpdateScreens()
{
	if (fModule == NULL)
		return;
	bool desktop = fModule->IsDesktop();
	int32 count = desktop ? fModule->CountScreens() : 1;
	if (count <= 0)
		count = 1;

	std::vector<int32> order;
	for (int32 i = 0; i < count; i++)
		order.push_back(i);
	if (desktop && fModule->CountScreens() > 0) {
		std::sort(order.begin(), order.end(), [this](int32 a, int32 b) {
			return fModule->ScreenAt(a).frame.left
				< fModule->ScreenAt(b).frame.left;
		});
	}

	BRect all;
	float tallest = 0;
	for (int32 i = 0; i < count; i++) {
		BRect frame = desktop && fModule->CountScreens() > 0
			? fModule->ScreenAt(i).frame : page_screen_frame(Window());
		tallest = std::max(tallest, frame.Height());
		all = i == 0 ? frame : (all | frame);
	}

	screen_tile tiles[kMaxScreens];
	float x = 0;
	float gap = 0;
	for (int32 n = 0; n < count && n < kMaxScreens; n++) {
		int32 i = order[n];
		BRect frame = desktop && fModule->CountScreens() > 0
			? fModule->ScreenAt(i).frame : page_screen_frame(Window());
		if (gap == 0)
			gap = std::max(1.0f, frame.Width() * 0.04f);
		screen_tile& tile = tiles[n];
		tile.id = desktop && fModule->CountScreens() > 0
			? fModule->ScreenAt(i).id : 0;
		float top = (tallest - frame.Height()) / 2;
		tile.frame.Set(x, top, x + frame.Width(), top + frame.Height());
		x += frame.Width() + gap;
		tile.name = "";
		tile.main = desktop ? (fModule->CountScreens() > 0
			? fModule->ScreenAt(i).main : true) : false;
		tile.enabled = true;
	}
	fScreens->SetScreens(tiles, std::min(count, kMaxScreens));

	int32 target = fModule->Target();
	if (desktop && target >= 0 && target < fModule->CountScreens())
		fScreens->SetSelected(fModule->ScreenAt(target).id);
	else
		fScreens->SetSelected(-1);

	rgb_color color = fModule->Color();
	for (int32 n = 0; n < count && n < kMaxScreens; n++) {
		int32 i = order[n];
		BString path;
		int32 fit = R5_WALLPAPER_FILL;
		BPoint offset;
		BRect frame;
		if (desktop && fModule->CountScreens() > 0) {
			fModule->ScreenWillShow(i, path, fit, offset);
			frame = fModule->ScreenAt(i).frame;
		} else {
			path = fModule->Path();
			fit = fModule->Fit();
			offset = BPoint(fModule->OffsetX(), fModule->OffsetY());
			frame = page_screen_frame(Window());
		}
		BRect area = fit == R5_WALLPAPER_SPAN ? all : frame;
		BBitmap* picture = path.Length() > 0
			? fModule->Picture(path.String()) : NULL;
		float width = 240;
		float height = width * (frame.Height() + 1) / (frame.Width() + 1);
		BBitmap* shown = render_bitmap(width, height, picture, frame, area,
			fit, offset, color);
		fScreens->SetScreenBitmap(tiles[n].id, shown);
		fScreens->SetRealSize(tiles[n].id, frame.Width() + 1);
		delete shown;
	}
	fScreens->SetManual(fModule->Fit() == R5_WALLPAPER_MANUAL
		&& fModule->Path()[0] != '\0', fModule->OffsetX(),
		fModule->OffsetY());
}


void
WallpaperView::_Refresh(status_t error)
{
	BMessage refresh(kMsgRefresh);
	if (error != B_OK)
		refresh.AddInt32("error", error);
	if (Window() != NULL)
		Window()->PostMessage(&refresh, this);
}


void
WallpaperView::Apply()
{
	if (fModule == NULL)
		return;
	fAdjusting = true;
	_MarkScope();
	_MarkFit();
	_BuildCards();
	_UpdateScreens();

	bool desktop = fModule->IsDesktop();
	bool several = desktop && fModule->CountScreens() > 1;
	bool solid = fModule->Path()[0] == '\0';
	int32 fit = fModule->Fit();
	bool span = fit == R5_WALLPAPER_SPAN;

	if (!several)
		fHint->SetText("");
	else if (span)
		fHint->SetText(B_TRANSLATE("One picture across all screens."));
	else if (fModule->Target() < 0)
		fHint->SetText(B_TRANSLATE("Select a screen to set its wallpaper."));
	else {
		BString text(B_TRANSLATE("Screen %number% has its own picture."));
		BString number;
		// The number the screen picture shows: its place in id order.
		int32 place = 1;
		int32 id = fModule->ScreenAt(fModule->Target()).id;
		for (int32 i = 0; i < fModule->CountScreens(); i++) {
			if (fModule->ScreenAt(i).id < id)
				place++;
		}
		number << place;
		text.ReplaceFirst("%number%", number);
		fHint->SetText(text);
	}

	// With a picture: Fit and Browse…; with Solid color: the dots.
	if (solid && desktop) {
		if (!fPictureRow->IsHidden(fPictureRow))
			fPictureRow->Hide();
		if (fColorRow->IsHidden(fColorRow))
			fColorRow->Show();
	} else {
		if (fPictureRow->IsHidden(fPictureRow))
			fPictureRow->Show();
		if (!fColorRow->IsHidden(fColorRow))
			fColorRow->Hide();
	}
	fFitField->SetEnabled(!solid);
	bool bars = desktop && (fit == R5_WALLPAPER_FIT
		|| fit == R5_WALLPAPER_CENTER);
	if (bars && fSwatch->IsHidden(fSwatch))
		fSwatch->Show();
	else if (!bars && !fSwatch->IsHidden(fSwatch))
		fSwatch->Hide();
	bool manual = !solid && fit == R5_WALLPAPER_MANUAL;
	if (manual && fManualHint->IsHidden(fManualHint))
		fManualHint->Show();
	else if (!manual && !fManualHint->IsHidden(fManualHint))
		fManualHint->Hide();

	rgb_color color = fModule->Color();
	fSwatch->SetColor(color);
	fDots->SelectColor(color);
	fDots->SetEnabled(desktop);
	fCustom->SetEnabled(desktop);

	fSame->SetValue(fModule->Target() < 0 ? B_CONTROL_ON : B_CONTROL_OFF);
	fSame->SetEnabled(several && !span);
	if (!several && !fSame->IsHidden(fSame))
		fSame->Hide();
	else if (several && fSame->IsHidden(fSame))
		fSame->Show();
	fOutline->SetValue(fModule->Outline() ? B_CONTROL_ON : B_CONTROL_OFF);

	if (fPicker != NULL && fCustomWindow != NULL && fCustomWindow->Lock()) {
		fPicker->SetValue(color);
		fCustomWindow->Unlock();
	}
	fAdjusting = false;
}


void
WallpaperView::ShowCardMenu(int32 index, BPoint where)
{
	if (fModule == NULL || !fModule->IsDesktop() || index < 0
		|| index >= (int32)fCardPaths.size())
		return;
	BPopUpMenu* menu = new BPopUpMenu("set for", false, false);
	BMessage* all = new BMessage(kMsgSetFor);
	all->AddInt32("card", index);
	all->AddInt32("target", -1);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Set for all screens"), all));
	if (fModule->CountScreens() > 1) {
		// In the numbers of the screen picture (id order).
		std::vector<int32> byId;
		for (int32 i = 0; i < fModule->CountScreens(); i++)
			byId.push_back(i);
		std::sort(byId.begin(), byId.end(), [this](int32 a, int32 b) {
			return fModule->ScreenAt(a).id < fModule->ScreenAt(b).id;
		});
		for (uint32 n = 0; n < byId.size(); n++) {
			BMessage* one = new BMessage(kMsgSetFor);
			one->AddInt32("card", index);
			one->AddInt32("target", byId[n]);
			BString label(B_TRANSLATE("Set for screen %number%"));
			BString number;
			number << (int32)(n + 1);
			label.ReplaceFirst("%number%", number);
			menu->AddItem(new BMenuItem(label.String(), one));
		}
	}
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(where, true, false, true);
}


void
WallpaperView::ShowDotsMenu(BPoint where)
{
	// The colour around the picture with Fit and Center: the same dots in a
	// small window under the colour box.
	if (fDotsWindow != NULL)
		return;
	BWindow* popup = new PageWindow(BRect(where.x, where.y + 4, where.x + 10,
			where.y + 14), "", B_BORDERED_WINDOW_LOOK, B_NOT_MOVABLE
			| B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE
			| B_ASYNCHRONOUS_CONTROLS, BMessenger(this), true);
	fDotsWindow = popup;
	BColorDots* dots = new BColorDots("dots", new BMessage(kMsgDots));
	dots->SetColors(kSolidColors,
		(int32)(sizeof(kSolidColors) / sizeof(kSolidColors[0])));
	if (fModule != NULL)
		dots->SelectColor(fModule->Color());
	dots->SetTarget(this);
	BButton* custom = new BButton("custom",
		B_TRANSLATE("Custom color" B_UTF8_ELLIPSIS), new BMessage(kMsgCustom));
	custom->SetTarget(this);
	BLayoutBuilder::Group<>(popup, B_HORIZONTAL)
		.SetInsets(B_USE_SMALL_SPACING)
		.Add(dots)
		.Add(custom);
	popup->ResizeToPreferred();
	popup->Show();
}


void
WallpaperView::_OpenCustom()
{
	if (fCustomWindow != NULL) {
		if (fCustomWindow->Lock()) {
			fCustomWindow->Activate();
			fCustomWindow->Unlock();
		}
		return;
	}
	BRect frame(Window() != NULL ? Window()->Frame() : BRect(100, 100, 200,
		200));
	fCustomWindow = new PageWindow(BRect(frame.left + 120, frame.top + 160,
			frame.left + 200, frame.top + 220),
		B_TRANSLATE("Custom color"), B_FLOATING_WINDOW_LOOK, B_NOT_RESIZABLE
			| B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_ASYNCHRONOUS_CONTROLS | B_CLOSE_ON_ESCAPE, BMessenger(this),
		false);
	fPicker = new BColorPicker("picker", new BMessage(kMsgCustomColor));
	if (fModule != NULL)
		fPicker->SetValue(fModule->Color());
	fPicker->SetTarget(this);
	BLayoutBuilder::Group<>(fCustomWindow, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fPicker);
	fCustomWindow->ResizeToPreferred();
	fCustomWindow->Show();
}


void
WallpaperView::MessageReceived(BMessage* message)
{
	if (fAdjusting) {
		BGroupView::MessageReceived(message);
		return;
	}
	if (message->what == kMsgDesktopColorChanged) {
		const void* data = NULL;
		ssize_t size = 0;
		if (fModule != NULL && message->FindData("RGBColor",
				B_RGB_COLOR_TYPE, &data, &size) == B_OK
			&& size >= (ssize_t)sizeof(rgb_color)) {
			fModule->AdoptDesktopColor(
				*static_cast<const rgb_color*>(data));
			Apply();
		}
		return;
	}
	if (message->WasDropped() && fModule != NULL && fModule->IsDesktop()) {
		const void* data = NULL;
		ssize_t size = 0;
		if (message->FindData("RGBColor", B_RGB_COLOR_TYPE, &data, &size)
			== B_OK && size >= (ssize_t)sizeof(rgb_color)) {
			fModule->SetColor(*static_cast<const rgb_color*>(data));
			Apply();
			return;
		}
	}

	switch (message->what) {
		case kMsgScope:
		{
			int32 scope = kScopeCurrent;
			if (message->FindInt32("scope", &scope) != B_OK || fModule == NULL)
				break;
			const char* path = NULL;
			message->FindString("path", &path);
			status_t status = fModule->SelectScope(scope, path);
			Apply();
			if (status != B_OK)
				_Refresh(status);
			break;
		}
		case kMsgOtherFolder:
			if (fFolderPanel != NULL)
				fFolderPanel->Show();
			break;
		case kMsgBrowse:
			if (fImagePanel != NULL)
				fImagePanel->Show();
			break;
		case B_REFS_RECEIVED:
		{
			entry_ref ref;
			if (message->FindRef("refs", &ref) != B_OK || fModule == NULL)
				break;
			BNode node(&ref);
			BPath path(&ref);
			if (node.InitCheck() != B_OK || path.InitCheck() != B_OK)
				break;
			if (node.IsDirectory()) {
				_AddRecent(path.Path());
				_SaveRecent();
				_Targets();
				status_t status = fModule->SelectScope(kScopeFolder,
					path.Path());
				Apply();
				if (status != B_OK)
					_Refresh(status);
			} else {
				fModule->AddPicture(path.Path());
				fModule->SetPicture(path.Path());
				Apply();
				_LoadThumbnails();
			}
			break;
		}
		case kMsgCard:
		{
			int32 index = -1;
			if (message->FindInt32("index", &index) != B_OK || fModule == NULL
				|| index < 0 || index >= (int32)fCardPaths.size())
				break;
			fModule->SetPicture(fCardPaths[index].String());
			Apply();
			break;
		}
		case kMsgSetFor:
		{
			int32 index = -1;
			int32 target = -1;
			if (message->FindInt32("card", &index) != B_OK
				|| message->FindInt32("target", &target) != B_OK
				|| fModule == NULL || index < 0
				|| index >= (int32)fCardPaths.size())
				break;
			if (fModule->Fit() == R5_WALLPAPER_SPAN && target >= 0)
				fModule->SetFit(R5_WALLPAPER_FILL);
			fModule->SetTarget(target);
			fModule->SetPicture(fCardPaths[index].String());
			Apply();
			break;
		}
		case kMsgScreen:
		{
			int32 id = -1;
			if (message->FindInt32("be:screen", &id) != B_OK || fModule == NULL
				|| !fModule->IsDesktop() || fModule->CountScreens() < 2
				|| fModule->Fit() == R5_WALLPAPER_SPAN)
				break;
			for (int32 i = 0; i < fModule->CountScreens(); i++) {
				if (fModule->ScreenAt(i).id == id)
					fModule->SetTarget(i);
			}
			Apply();
			break;
		}
		case kMsgSame:
			if (fModule == NULL)
				break;
			if (fSame->Value() == B_CONTROL_ON) {
				// The picture of the chosen screen goes on every screen.
				BString path(fModule->Path());
				fModule->SetTarget(-1);
				fModule->SetPicture(path.String());
			} else
				fModule->SetTarget(0);
			Apply();
			break;
		case kMsgFit:
		{
			int32 fit = R5_WALLPAPER_FILL;
			if (message->FindInt32("fit", &fit) == B_OK && fModule != NULL) {
				if (fit == R5_WALLPAPER_SPAN)
					fModule->SetTarget(-1);
				fModule->SetFit(fit);
			}
			Apply();
			break;
		}
		case kMsgRefresh:
		{
			status_t status = B_OK;
			if (message->FindInt32("error", &status) == B_OK
				&& status != B_OK) {
				BString text(B_TRANSLATE("Couldn't open that folder.\n"
					"%error%"));
				text.ReplaceFirst("%error%", strerror(status));
				BAlert* alert = new BAlert(B_TRANSLATE("Settings"),
					text.String(), B_TRANSLATE("OK"), NULL, NULL,
					B_WIDTH_AS_USUAL, B_WARNING_ALERT);
				alert->Go(NULL);
			}
			break;
		}
		case kMsgPreview:
		{
			int32 x = 0;
			int32 y = 0;
			if (message->FindInt32("x", &x) != B_OK
				|| message->FindInt32("y", &y) != B_OK || fModule == NULL)
				break;
			fModule->SetOffset(x, y);
			_UpdateScreens();
			break;
		}
		case kMsgPreviewDone:
			Apply();
			break;
		case kMsgOutline:
			if (fModule != NULL)
				fModule->SetOutline(fOutline->Value() == B_CONTROL_ON);
			break;
		case kMsgDots:
		{
			if (fModule == NULL)
				break;
			// From a row of dots (on the page or under the colour box):
			// the index in kSolidColors. From the colour box: a dropped
			// colour, which it already shows.
			void* source = NULL;
			message->FindPointer("source", &source);
			int32 index = -1;
			if (source != fSwatch && message->FindInt32("be:value", &index)
					== B_OK && index >= 0 && index < (int32)(sizeof(kSolidColors)
						/ sizeof(kSolidColors[0])))
				fModule->SetColor(kSolidColors[index]);
			else if (source == fSwatch)
				fModule->SetColor(fSwatch->Color());
			if (source != fDots && source != fSwatch && fDotsWindow != NULL)
				fDotsWindow->PostMessage(B_QUIT_REQUESTED);
			Apply();
			break;
		}
		case kMsgSwatch:
		{
			BPoint where;
			if (message->FindPoint("where", &where) == B_OK)
				ShowDotsMenu(where);
			break;
		}
		case kMsgCustom:
			if (fDotsWindow != NULL)
				fDotsWindow->PostMessage(B_QUIT_REQUESTED);
			_OpenCustom();
			break;
		case kMsgCustomColor:
		{
			int32 value = 0;
			if (fModule == NULL || message->FindInt32("be:value", &value)
					!= B_OK)
				break;
			rgb_color color = make_color((value >> 24) & 0xff,
				(value >> 16) & 0xff, (value >> 8) & 0xff);
			fModule->SetColor(color);
			fAdjusting = true;
			_BuildCards();
			_UpdateScreens();
			fSwatch->SetColor(color);
			fDots->SelectColor(color);
			fAdjusting = false;
			break;
		}
		case kMsgThumbnail:
		{
			const char* path = NULL;
			BMessage archive;
			if (fModule == NULL || message->FindString("path", &path) != B_OK
				|| message->FindMessage("bitmap", &archive) != B_OK)
				break;
			BBitmap* bitmap = new(std::nothrow) BBitmap(&archive);
			if (bitmap == NULL || bitmap->InitCheck() != B_OK) {
				delete bitmap;
				break;
			}
			fModule->SetThumbnail(path, bitmap);
			for (uint32 i = 1; i < fCardPaths.size(); i++) {
				if (fCardPaths[i] == path && fCards->CardAt(i) != NULL)
					fCards->CardAt(i)->SetPicture(bitmap);
			}
			break;
		}
		case kMsgWindowClosed:
		{
			void* window = NULL;
			message->FindPointer("window", &window);
			if (window == fCustomWindow) {
				fCustomWindow = NULL;
				fPicker = NULL;
			}
			if (window == fDotsWindow)
				fDotsWindow = NULL;
			break;
		}
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


// #pragma mark - WallpaperModule


WallpaperModule::WallpaperModule()
	:
	fView(NULL),
	fContext(NULL),
	fScope(kScopeCurrent),
	fTarget(-1),
	fFit(R5_WALLPAPER_FILL),
	fOffsetX(0),
	fOffsetY(0),
	fOutline(true),
	fImageSet(0),
	fColor({255, 255, 255, 255}),
	fDesktop(true),
	fModified(false),
	fHaveOpened(false),
	fOpenedScope(kScopeCurrent),
	fOpenedTarget(-1),
	fOpenedFit(R5_WALLPAPER_FILL),
	fOpenedX(0),
	fOpenedY(0),
	fOpenedOutline(true),
	fOpenedImageSet(0),
	fOpenedColor({255, 255, 255, 255}),
	fOpenedDesktop(true)
{
}


WallpaperModule::~WallpaperModule()
{
	std::map<BString, BBitmap*>::iterator it;
	for (it = fPictureCache.begin(); it != fPictureCache.end(); it++)
		delete it->second;
	for (it = fThumbnails.begin(); it != fThumbnails.end(); it++)
		delete it->second;
}


const char*
WallpaperModule::PictureAt(int32 index) const
{
	if (index < 0 || index >= (int32)fPictures.size())
		return "";
	return fPictures[index].String();
}


BView*
WallpaperModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	ReloadScreens();
	fView = new WallpaperView(this);
	return fView;
}


void
WallpaperModule::ClearView(WallpaperView* view)
{
	if (fView == view)
		fView = NULL;
}


void
WallpaperModule::ReloadScreens()
{
	r5_wallpaper_screen screens[kMaxScreens];
	int32 count = BPrivate::r5_wallpaper_screens(screens, kMaxScreens);
	fScreens.clear();
	for (int32 i = 0; i < count; i++)
		fScreens.push_back(screens[i]);
	if (fTarget >= (int32)fScreens.size())
		fTarget = -1;
}


void
WallpaperModule::SetTarget(int32 target)
{
	if (target >= (int32)fScreens.size())
		target = -1;
	if (fTarget == target)
		return;
	fTarget = target;
	_AdoptRecord();
}


bool
WallpaperModule::ScreenShows(int32 index, BString& path, int32& fit,
	BPoint& offset) const
{
	path = "";
	fit = fFit;
	offset = B_ORIGIN;
	if (index < 0 || index >= (int32)fScreens.size())
		return false;
	int32 mask = fScope == kScopeAll ? (int32)B_ALL_WORKSPACES
		: workspace_bit();
	int32 every = find_record(fRecords, mask, BString());
	bool span = every >= 0 && fRecords[every].fit == R5_WALLPAPER_SPAN;
	int32 record = span ? every : find_record(fRecords, mask,
		fScreens[index].key);
	if (record < 0)
		return false;
	path = fRecords[record].path;
	fit = fRecords[record].fit;
	offset = BPoint(fRecords[record].x, fRecords[record].y);
	return true;
}


/*!	What a screen shows once the page's values are written: the host saves
	after the page drew, so the stored records can be one change behind.
	The chosen screen, every screen (the check box, or Span) shows the
	page's values; the fit is one for all screens.
*/
bool
WallpaperModule::ScreenWillShow(int32 index, BString& path, int32& fit,
	BPoint& offset) const
{
	bool known = ScreenShows(index, path, fit, offset);
	if (!fDesktop || index < 0 || index >= (int32)fScreens.size())
		return known;
	fit = fFit;
	if (fFit == R5_WALLPAPER_SPAN || fTarget < 0 || fTarget == index) {
		path = fPath;
		offset = BPoint(fOffsetX, fOffsetY);
		return true;
	}
	if (fit == R5_WALLPAPER_SPAN)
		fit = R5_WALLPAPER_FILL;
	return known;
}


bool
WallpaperModule::HasScreenPictures() const
{
	int32 mask = fScope == kScopeAll ? (int32)B_ALL_WORKSPACES
		: workspace_bit();
	for (uint32 i = 0; i < fRecords.size(); i++) {
		if (fRecords[i].screen.Length() > 0
			&& ((uint32)fRecords[i].workspace & (uint32)mask) != 0)
			return true;
	}
	return false;
}


BBitmap*
WallpaperModule::Picture(const char* path)
{
	if (path == NULL || path[0] == '\0')
		return NULL;
	std::map<BString, BBitmap*>::iterator found = fPictureCache.find(path);
	if (found != fPictureCache.end())
		return found->second;
	BBitmap* bitmap = BTranslationUtils::GetBitmap(path);
	fPictureCache[path] = bitmap;
	return bitmap;
}


BBitmap*
WallpaperModule::Thumbnail(const char* path) const
{
	std::map<BString, BBitmap*>::const_iterator found = fThumbnails.find(path);
	return found != fThumbnails.end() ? found->second : NULL;
}


void
WallpaperModule::SetThumbnail(const char* path, BBitmap* bitmap)
{
	std::map<BString, BBitmap*>::iterator found = fThumbnails.find(path);
	if (found != fThumbnails.end())
		delete found->second;
	fThumbnails[path] = bitmap;
}


void
WallpaperModule::_RememberPicture(const char* path)
{
	if (path == NULL || path[0] == '\0')
		return;
	for (int32 i = 0; i < (int32)fPictures.size(); i++) {
		if (fPictures[i] == path)
			return;
	}
	fPictures.push_back(path);
}


void
WallpaperModule::_ScanArtwork()
{
	BPath path;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &path) != B_OK)
		return;
	path.Append("artwork");
	BDirectory directory(path.Path());
	if (directory.InitCheck() != B_OK)
		return;
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		if (!entry.IsFile())
			continue;
		BPath file;
		if (entry.GetPath(&file) != B_OK)
			continue;
		BNode node(&entry);
		if (node.InitCheck() != B_OK || !image_file(file.Path(), node))
			continue;
		_RememberPicture(file.Path());
	}
}


int32
WallpaperModule::_FindRecord(int32 mask, const BString& key) const
{
	return find_record(fRecords, mask, key);
}


/*!	The values the page shows: those of the record the chosen screen (or
	every screen) shows on this workspace. The fit is the one of the
	record for every screen, since the fit is the same on every screen.
*/
void
WallpaperModule::_AdoptRecord()
{
	fPath = "";
	fFit = fDesktop ? R5_WALLPAPER_FILL : R5_WALLPAPER_MANUAL;
	fOffsetX = 0;
	fOffsetY = 0;
	fOutline = true;
	fImageSet = 0;
	int32 index = -1;
	int32 every = -1;
	if (fDesktop) {
		int32 mask = fScope == kScopeAll ? (int32)B_ALL_WORKSPACES
			: workspace_bit();
		every = _FindRecord(mask, BString());
		BString key;
		if (fTarget >= 0 && fTarget < (int32)fScreens.size())
			key = fScreens[fTarget].key;
		index = _FindRecord(mask, key);
	} else if (!fRecords.empty())
		index = 0;
	for (uint32 i = 0; i < fRecords.size(); i++)
		_RememberPicture(fRecords[i].path.String());
	if (index < 0)
		return;
	const BgRecord& record = fRecords[index];
	fPath = record.path;
	fFit = every >= 0 ? fRecords[every].fit : record.fit;
	fOffsetX = record.x;
	fOffsetY = record.y;
	fOutline = record.outline;
	fImageSet = record.imageSet;
	if (!fDesktop && fFit != R5_WALLPAPER_TILE)
		fFit = R5_WALLPAPER_MANUAL;
}


status_t
WallpaperModule::_LoadNode(const char* path, bool desktop)
{
	if (path == NULL || path[0] == '\0')
		return B_BAD_VALUE;
	BNode node(path);
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	std::vector<BgRecord> records;
	status = read_records(node, records);
	if (status != B_OK)
		return status;
	fRecords.swap(records);
	fNodePath = path;
	fDesktop = desktop;
	if (desktop) {
		fColor = BScreen().DesktopColor();
		// Pictures for single screens on this workspace: the page opens
		// on the main screen, not on "every screen".
		fTarget = HasScreenPictures() && fScreens.size() > 1 ? 0 : -1;
	} else {
		fColor.red = 255;
		fColor.green = 255;
		fColor.blue = 255;
		fColor.alpha = 255;
		fTarget = -1;
	}
	_AdoptRecord();
	return B_OK;
}


status_t
WallpaperModule::_LoadDesktop()
{
	BPath path;
	status_t status = find_directory(B_DESKTOP_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	return _LoadNode(path.Path(), true);
}


status_t
WallpaperModule::LoadSettings(SettingsContext* context)
{
	(void)context;
	_ScanArtwork();
	ReloadScreens();
	fScope = kScopeCurrent;
	status_t status = _LoadDesktop();
	fModified = false;
	_RememberOpened();
	return status;
}


/*!	Every record that covers some of \a mask and some other workspace is
	cut in two, so the records for \a mask can change alone.
*/
static void
split_records(std::vector<BgRecord>& records, uint32 mask)
{
	uint32 count = records.size();
	for (uint32 i = 0; i < count; i++) {
		uint32 workspace = (uint32)records[i].workspace;
		if ((workspace & mask) == 0 || (workspace & ~mask) == 0)
			continue;
		BgRecord outside = records[i];
		outside.workspace = (int32)(workspace & ~mask);
		records[i].workspace = (int32)(workspace & mask);
		records.push_back(outside);
	}
}


status_t
WallpaperModule::SaveSettings(SettingsContext* context)
{
	(void)context;
	if (fNodePath.Length() == 0)
		return B_NO_INIT;

	std::vector<BgRecord> next = fRecords;
	BgRecord edited;
	edited.path = fPath;
	edited.fit = fFit;
	edited.x = fOffsetX;
	edited.y = fOffsetY;
	edited.outline = fOutline;
	edited.imageSet = fImageSet;
	edited.workspace = (int32)B_ALL_WORKSPACES;

	if (!fDesktop) {
		if (next.empty())
			next.push_back(edited);
		else {
			int32 workspace = next[0].workspace;
			int32 imageSet = next[0].imageSet;
			next[0] = edited;
			next[0].workspace = workspace;
			next[0].imageSet = imageSet;
		}
	} else {
		uint32 mask = fScope == kScopeAll ? B_ALL_WORKSPACES
			: (uint32)workspace_bit();
		// Span and "every screen" are one record; a screen of its own has
		// its key.
		BString key;
		if (fFit != R5_WALLPAPER_SPAN && fTarget >= 0
			&& fTarget < (int32)fScreens.size())
			key = fScreens[fTarget].key;
		edited.screen = key;
		edited.workspace = (int32)mask;

		split_records(next, mask);
		std::vector<BgRecord> kept;
		bool placed = false;
		for (uint32 i = 0; i < next.size(); i++) {
			BgRecord& record = next[i];
			bool inside = ((uint32)record.workspace & ~mask) == 0;
			if (inside && key.Length() == 0 && record.screen.Length() > 0)
				continue;
				// the same picture on every screen: those go
			if (inside && record.screen == key) {
				if (!placed) {
					edited.imageSet = record.imageSet;
					record = edited;
					placed = true;
				} else
					continue;
			}
			kept.push_back(record);
		}
		if (!placed)
			kept.push_back(edited);
		// One fit for every screen of these workspaces, and one outline.
		for (uint32 i = 0; i < kept.size(); i++) {
			if (((uint32)kept[i].workspace & ~mask) != 0)
				continue;
			kept[i].fit = fFit == R5_WALLPAPER_SPAN && kept[i].screen.Length() > 0
				? R5_WALLPAPER_FILL : fFit;
			kept[i].outline = fOutline;
		}
		next.swap(kept);

		if (fScope == kScopeAll) {
			int32 count = count_workspaces();
			for (int32 i = 0; i < count; i++)
				BScreen().SetDesktopColor(fColor, i, true);
		} else
			BScreen().SetDesktopColor(fColor, true);
	}

	BNode node(fNodePath.String());
	status_t status = node.InitCheck();
	if (status != B_OK)
		return status;
	status = write_records(node, next, fDesktop);
	if (status != B_OK) {
		syslog(LOG_ERR, "settings wallpaper: write failed: %s\n",
			strerror(status));
		return status;
	}
	fRecords.swap(next);
	fModified = false;

	bool custom = false;
	if (!fDesktop) {
		BPath fallback;
		if (default_folder(fallback) != B_OK
			|| strcmp(fallback.Path(), fNodePath.String()) != 0)
			custom = true;
	}
	start_notify(fDesktop, custom, fNodePath.String());
	return B_OK;
}


status_t
WallpaperModule::RevertSettings(SettingsContext* context)
{
	if (!fHaveOpened)
		return B_NO_INIT;
	_RestoreOpened();
	// The records as they were, written as they are (SaveSettings() would
	// write the shown values over them).
	BNode node(fNodePath.String());
	status_t status = node.InitCheck();
	if (status == B_OK)
		status = write_records(node, fRecords, fDesktop);
	if (status == B_OK && fDesktop) {
		if (fScope == kScopeAll) {
			int32 count = count_workspaces();
			for (int32 i = 0; i < count; i++)
				BScreen().SetDesktopColor(fColor, i, true);
		} else
			BScreen().SetDesktopColor(fColor, true);
	}
	if (status == B_OK)
		start_notify(fDesktop, !fDesktop, fNodePath.String());
	(void)context;
	fModified = false;
	if (fView != NULL)
		fView->Apply();
	return status;
}


/*!	The factory setup: the R5 picture with Fill, the same on every screen
	and every workspace, icon labels outlined (as the image sets it on a new
	Desktop). The desktop colour stays.
*/
status_t
WallpaperModule::ApplyDefaults(SettingsContext* context)
{
	if (!fDesktop)
		return B_OK;
	fScope = kScopeAll;
	fTarget = -1;
	fPath = access(R5_WALLPAPER_DEFAULT_PATH, R_OK) == 0
		? R5_WALLPAPER_DEFAULT_PATH : "";
	_RememberPicture(fPath.String());
	fFit = R5_WALLPAPER_FILL;
	fOffsetX = 0;
	fOffsetY = 0;
	fOutline = true;
	fImageSet = 0;
	(void)context;

	BgRecord record;
	record.workspace = (int32)B_ALL_WORKSPACES;
	record.path = fPath;
	record.fit = fFit;
	record.x = 0;
	record.y = 0;
	record.outline = true;
	record.imageSet = 0;
	std::vector<BgRecord> next;
	next.push_back(record);
	BNode node(fNodePath.String());
	status_t status = node.InitCheck();
	if (status == B_OK)
		status = write_records(node, next, true);
	if (status == B_OK) {
		fRecords.swap(next);
		start_notify(true, false, fNodePath.String());
	}
	if (fView != NULL)
		fView->Apply();
	return status;
}


bool
WallpaperModule::IsModified() const
{
	return _OpenedDiffers();
}


void
WallpaperModule::_RememberOpened()
{
	fOpenedRecords = fRecords;
	fOpenedPath = fPath;
	fOpenedNode = fNodePath;
	fOpenedScope = fScope;
	fOpenedTarget = fTarget;
	fOpenedFit = fFit;
	fOpenedX = fOffsetX;
	fOpenedY = fOffsetY;
	fOpenedOutline = fOutline;
	fOpenedImageSet = fImageSet;
	fOpenedColor = fColor;
	fOpenedDesktop = fDesktop;
	fHaveOpened = true;
}


void
WallpaperModule::_RestoreOpened()
{
	fRecords = fOpenedRecords;
	fPath = fOpenedPath;
	fNodePath = fOpenedNode;
	fScope = fOpenedScope;
	fTarget = fOpenedTarget;
	fFit = fOpenedFit;
	fOffsetX = fOpenedX;
	fOffsetY = fOpenedY;
	fOutline = fOpenedOutline;
	fImageSet = fOpenedImageSet;
	fColor = fOpenedColor;
	fDesktop = fOpenedDesktop;
}


bool
WallpaperModule::_OpenedDiffers() const
{
	if (!fHaveOpened)
		return fModified;
	if (fPath != fOpenedPath || fNodePath != fOpenedNode
		|| fScope != fOpenedScope || fFit != fOpenedFit
		|| fOffsetX != fOpenedX || fOffsetY != fOpenedY
		|| fOutline != fOpenedOutline || fImageSet != fOpenedImageSet
		|| fDesktop != fOpenedDesktop)
		return true;
	if (!same_color(fColor, fOpenedColor))
		return true;
	if (fRecords.size() != fOpenedRecords.size())
		return true;
	for (uint32 i = 0; i < fRecords.size(); i++) {
		const BgRecord& current = fRecords[i];
		const BgRecord& opened = fOpenedRecords[i];
		if (current.workspace != opened.workspace || current.path != opened.path
			|| current.fit != opened.fit || current.x != opened.x
			|| current.y != opened.y || current.outline != opened.outline
			|| current.imageSet != opened.imageSet
			|| current.screen != opened.screen)
			return true;
	}
	return false;
}


status_t
WallpaperModule::SelectScope(int32 scope, const char* folder)
{
	if ((scope == kScopeCurrent || scope == kScopeAll) && fDesktop
		&& (fScope == kScopeCurrent || fScope == kScopeAll)) {
		if (fScope != scope) {
			fScope = scope;
			_AdoptRecord();
		}
		return B_OK;
	}

	BPath path;
	status_t status = B_OK;
	bool desktop = true;
	if (scope == kScopeDefault) {
		status = default_folder(path);
		desktop = false;
	} else if (scope == kScopeFolder) {
		if (folder == NULL || folder[0] == '\0')
			return B_BAD_VALUE;
		status = path.SetTo(folder);
		desktop = false;
	} else {
		status = find_directory(B_DESKTOP_DIRECTORY, &path);
		desktop = true;
	}
	if (status != B_OK)
		return status;
	fScope = scope;
	status = _LoadNode(path.Path(), desktop);
	if (status != B_OK)
		return status;
	fModified = false;
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
	return B_OK;
}


void
WallpaperModule::SetPicture(const char* path)
{
	if (path == NULL)
		path = "";
	fPath = path;
	_Changed();
}


void
WallpaperModule::SetFit(int32 fit)
{
	if (fFit == fit)
		return;
	fFit = fit;
	if (fit == R5_WALLPAPER_SPAN)
		fTarget = -1;
	_Changed();
}


void
WallpaperModule::SetOffset(int32 x, int32 y)
{
	if (fOffsetX == x && fOffsetY == y)
		return;
	fOffsetX = x;
	fOffsetY = y;
	_Changed();
}


void
WallpaperModule::SetOutline(bool outline)
{
	if (fOutline == outline)
		return;
	fOutline = outline;
	_Changed();
}


void
WallpaperModule::SetColor(rgb_color color)
{
	if (same_color(fColor, color))
		return;
	fColor = color;
	_Changed();
}


/*!	The desktop colour was set outside this page (Tracker). Take it without
	writing it again, so a later change on this page keeps it.
*/
void
WallpaperModule::AdoptDesktopColor(rgb_color color)
{
	if (fDesktop)
		fColor = color;
}


void
WallpaperModule::AddPicture(const char* path)
{
	_RememberPicture(path);
}


void
WallpaperModule::_Changed()
{
	fModified = true;
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


// The add-on settings_wallpaper (distro/settings/ModuleAPI.md): every
// Settings page is an add-on of its own.
extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new WallpaperModule();
}
