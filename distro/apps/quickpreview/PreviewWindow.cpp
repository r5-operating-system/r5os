/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Quick Preview (docs/design/TRACKER-2027.md, section 1): one window that
 * shows a file large. Pictures (and a video's frame) come from the
 * Translation Kit, text and documents as styled text from the translators,
 * anything else as its icon with its details.
 */


#include "PreviewWindow.h"

#include <AccentButton.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <ControlLook.h>
#include <AppFileInfo.h>
#include <Catalog.h>
#include <DateTimeFormat.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <LocaleRoster.h>
#include <MediaFile.h>
#include <MediaTrack.h>
#include <MessageFilter.h>
#include <MimeType.h>
#include <NodeInfo.h>
#include <Path.h>
#include <R5Icons.h>
#include <Roster.h>
#include <ScrollView.h>
#include <StringFormat.h>
#include <TextView.h>
#include <TranslationUtils.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <WindowEffects.h>
#include <document/DocumentDefs.h>

#include <StringForSize.h>

#include <Autolock.h>
#include <DataIO.h>
#include <Locker.h>

#include <algorithm>
#include <new>
#include <set>
#include <string.h>
#include <strings.h>
#include <syslog.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PreviewWindow"


static const uint32 kMsgPrevious = 'qpPv';
static const uint32 kMsgNext = 'qpNx';
static const uint32 kMsgOpen = 'qpOp';
static const char* kTrackerSignature = "application/x-vnd.Be-TRAK";
static const uint32 kMsgLoaded = 'qpLd';

// A plain text file larger than this shows its first part only.
static const off_t kMaxPlainText = 4 * 1024 * 1024;

static const char* kSettingsName = "QuickPreview settings";

enum preview_kind {
	kPicture = 1,
	kText,
	kFolder,
	kOther
};


struct load_job {
	entry_ref	ref;
	int32		generation;
	float		iconSide;
	BMessenger	target;
};


// The load threads that still run: the program waits for them before it
// ends, so no decoder runs while the kits are torn down (#4935, Q2).
static BLocker sLoadLock("quick preview loads");
static std::set<thread_id> sLoadThreads;


static BString
join_details(const BString& a, const BString& b)
{
	if (a.IsEmpty())
		return b;
	if (b.IsEmpty())
		return a;
	return BString(a) << " · " << b;
}


static BString
length_string(bigtime_t length)
{
	int64 seconds = (length + 500000) / 1000000;
	BString text;
	if (seconds >= 3600) {
		text.SetToFormat("%" B_PRId64 ":%02d:%02d", seconds / 3600,
			(int)(seconds / 60 % 60), (int)(seconds % 60));
	} else
		text.SetToFormat("%d:%02d", (int)(seconds / 60), (int)(seconds % 60));
	return text;
}


static BString
plural(const char* pattern, int64 count)
{
	BString text;
	BStringFormat format(pattern);
	if (format.InitCheck() != B_OK || format.Format(text, count) != B_OK)
		text << count;
	return text;
}


// #pragma mark - PreviewView


// The area that shows a picture in a light frame, or an icon with the file's
// name. Around the picture it is chrome: glass with the GPU, the theme panel
// without (docs/design/TRACKER-2027.md); the picture itself is opaque.
class PreviewView : public BView {
public:
	PreviewView()
		:
		BView("preview", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
		fBitmap(NULL),
		fIsIcon(false)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		BAppearanceKit::set_view_glass(this, true);
	}

	virtual ~PreviewView()
	{
		delete fBitmap;
	}

	// Takes the bitmap.
	void SetBitmap(BBitmap* bitmap, bool isIcon, const char* name)
	{
		delete fBitmap;
		fBitmap = bitmap;
		fIsIcon = isIcon;
		fName = name;
		Invalidate();
	}

	virtual void Draw(BRect)
	{
		BRect bounds = Bounds();
		if (fBitmap == NULL)
			return;

		BRect source = fBitmap->Bounds();
		float width = source.Width() + 1;
		float height = source.Height() + 1;

		// over glass: what is drawn keeps its alpha (docs/LIBR5.md)
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

		if (fIsIcon) {
			font_height fontHeight;
			BFont font(be_bold_font);
			font.GetHeight(&fontHeight);
			float line = ceilf(fontHeight.ascent + fontHeight.descent);
			float top = floorf((bounds.Height() - height - line * 2) / 2);
			BPoint where(floorf((bounds.Width() - width) / 2), top);
			DrawBitmap(fBitmap, where);

			SetFont(&font);
			SetHighUIColor(B_PANEL_TEXT_COLOR);
			BString name(fName);
			font.TruncateString(&name, B_TRUNCATE_MIDDLE, bounds.Width() - 16);
			DrawString(name.String(), BPoint(
				floorf((bounds.Width() - font.StringWidth(name)) / 2),
				where.y + height + line + fontHeight.ascent));
			return;
		}

		// Fit the whole picture, never larger than it is, in a light frame
		// that follows the picture.
		float inset = be_control_look->DefaultItemSpacing();
		float border = ceilf(inset * 0.75f);
		BRect room = bounds.InsetByCopy(inset, inset);
		// a window made very small: no room for the picture (#4935, Q6)
		if (room.Width() < 1 || room.Height() < 1)
			return;
		float scale = std::min(1.0f, std::min((room.Width() + 1) / width,
			(room.Height() + 1) / height));
		float drawWidth = floorf(width * scale);
		float drawHeight = floorf(height * scale);
		BRect target(0, 0, drawWidth - 1, drawHeight - 1);
		target.OffsetTo(floorf(room.left + (room.Width() + 1 - drawWidth) / 2),
			floorf(room.top + (room.Height() + 1 - drawHeight) / 2));

		rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
		SetHighColor(tint_color(panel, B_DARKEN_1_TINT));
		FillRect(target.InsetByCopy(-border, -border));
		SetHighColor(tint_color(panel, B_DARKEN_2_TINT));
		StrokeRect(target.InsetByCopy(-border, -border));

		// the picture over the opaque frame: its own alpha blends with the
		// frame and does not cut through it (#4935, Q4)
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(fBitmap, source, target, B_FILTER_BITMAP_BILINEAR);
	}

private:
	BBitmap*	fBitmap;
	bool		fIsIcon;
	BString		fName;
};


// #pragma mark - PreviewBar


// The bar at the bottom: ‹ ›, the place in the folder and the details, and
// Open with. It draws its own text with B_OP_ALPHA, so it looks the same on
// the panel colour as on glass (docs/LIBR5.md, "Window effects").
class PreviewBar : public BView {
public:
	PreviewBar(BButton* previous, BButton* next, BButton* open)
		:
		BView("bar", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
		fNext(next),
		fOpen(open)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		// the same room on every side of the buttons, also under and to
		// the right of Open with (owner, 6 Dec 2026)
		BLayoutBuilder::Group<>(this, B_HORIZONTAL, B_USE_SMALL_SPACING)
			.SetInsets(B_USE_SMALL_SPACING)
			.Add(previous)
			.Add(next)
			.AddGlue()
			.Add(open);
	}

	void SetText(const BString& place, const BString& details)
	{
		fPlace = place;
		fDetails = details;
		Invalidate();
	}

	virtual void AttachedToWindow()
	{
		BView::AttachedToWindow();
		// chrome: glass with the GPU, the theme panel without
		BAppearanceKit::set_view_glass(this, true);
	}

	virtual void Draw(BRect)
	{
		float spacing = be_control_look->DefaultItemSpacing();
		float left = fNext->Frame().right + spacing;
		float right = fOpen->Frame().left - spacing;
		if (right <= left)
			return;

		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

		BFont bold(be_bold_font);
		BFont plain(be_plain_font);
		font_height fontHeight;
		plain.GetHeight(&fontHeight);
		BRect frame = fNext->Frame();
		float baseline = floorf(frame.top + (frame.Height() + 1
			+ fontHeight.ascent - fontHeight.descent) / 2);

		rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
		BString place(fPlace);
		bold.TruncateString(&place, B_TRUNCATE_END, right - left);
		SetFont(&bold);
		SetHighColor(text);
		DrawString(place.String(), BPoint(left, baseline));
		left += bold.StringWidth(place);

		BString details(fDetails);
		if (!place.IsEmpty() && !details.IsEmpty())
			details.Prepend(" · ");
		plain.TruncateString(&details, B_TRUNCATE_END, right - left);
		SetFont(&plain);
		SetHighColor(mix_color(text, ui_color(B_PANEL_BACKGROUND_COLOR), 96));
		DrawString(details.String(), BPoint(left, baseline));
	}

private:
	BButton*	fNext;
	BButton*	fOpen;
	BString		fPlace;
	BString		fDetails;
};


// #pragma mark - keys


// Space and Esc close, the arrows step, Enter opens: whichever view has the
// focus. Other keys (Page Up, Page Down, the arrows up and down) reach the
// text as usual.
static filter_result
key_filter(BMessage* message, BHandler** target, BMessageFilter* filter)
{
	const char* bytes;
	if (message->FindString("bytes", &bytes) != B_OK)
		return B_DISPATCH_MESSAGE;
	if ((message->GetInt32("modifiers", 0) & (B_SHIFT_KEY | B_COMMAND_KEY
			| B_CONTROL_KEY | B_OPTION_KEY)) != 0) {
		return B_DISPATCH_MESSAGE;
	}

	BLooper* looper = filter->Looper();
	switch (bytes[0]) {
		case B_SPACE:
		case B_ESCAPE:
			looper->PostMessage(B_QUIT_REQUESTED);
			return B_SKIP_MESSAGE;
		case B_LEFT_ARROW:
			looper->PostMessage(kMsgPrevious);
			return B_SKIP_MESSAGE;
		case B_RIGHT_ARROW:
			looper->PostMessage(kMsgNext);
			return B_SKIP_MESSAGE;
		case B_ENTER:
			looper->PostMessage(kMsgOpen);
			return B_SKIP_MESSAGE;
	}
	return B_DISPATCH_MESSAGE;
}


// #pragma mark - PreviewWindow


PreviewWindow::PreviewWindow(BRect frame)
	:
	BWindow(frame, B_TRANSLATE_SYSTEM_NAME("Quick Preview"), B_TITLED_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS),
	fIndex(0),
	fCount(0),
	fFolderSize(-1),
	fGeneration(0),
	fLoading(false),
	fLoadPending(false),
	fClosing(false),
	fLoadThread(-1),
	fHasApp(false),
	fChooseApp(false)
{
	// The chrome is glass with the GPU and the theme panel without
	// (docs/design/TRACKER-2027.md); the bar and the frame around the
	// picture are glass too.
	BAppearanceKit::set_window_glass(this, true);

	fPicture = new PreviewView();

	fText = new BTextView("text");
	fText->MakeEditable(false);
	fText->SetStylable(true);
	fText->SetWordWrap(true);
	float inset = be_control_look->DefaultItemSpacing();
	fText->SetInsets(inset * 2, inset, inset * 2, inset);
	BScrollView* textScroll = new BScrollView("text scroll", fText, 0, false,
		true, B_NO_BORDER);

	BView* content = new BView("content", 0);
	fCards = new BCardLayout();
	content->SetLayout(fCards);
	fCards->AddView(fPicture);
	fCards->AddView(textScroll);

	fOpen = new BAppearanceKit::BAccentButton("open", B_TRANSLATE("Open"),
		new BMessage(kMsgOpen));

	fPrevious = new BButton("previous", "", new BMessage(kMsgPrevious));
	fNext = new BButton("next", "", new BMessage(kMsgNext));
	// ordinary buttons with a chevron, square, as tall as Open with on the
	// same row, so the three line up
	float height = std::max(fOpen->PreferredSize().Height(),
		BButton("probe", "Open", NULL).PreferredSize().Height());
	r5_button_set_glyph(fPrevious, R5_GLYPH_BACK);
	r5_button_set_glyph(fNext, R5_GLYPH_FORWARD);
	fPrevious->SetExplicitSize(BSize(height, height));
	fNext->SetExplicitSize(BSize(height, height));
	fPrevious->SetToolTip(B_TRANSLATE("Previous file"));
	fNext->SetToolTip(B_TRANSLATE("Next file"));

	fBar = new PreviewBar(fPrevious, fNext, fOpen);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.SetInsets(B_USE_SMALL_SPACING)
		.Add(content, 1.0f)
		.Add(fBar);

	AddCommonFilter(new BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE,
		B_KEY_DOWN, key_filter));
}


PreviewWindow::~PreviewWindow()
{
}


void
PreviewWindow::SetFiles(const BMessage* message)
{
	std::vector<entry_ref> files;
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
		files.push_back(ref);
	if (files.empty())
		return;

	fFiles = files;
	fTracker = BMessenger();
	fIndex = 0;
	fCount = (int32)fFiles.size();

	// One file from a Tracker window: step through that window.
	BMessenger tracker;
	int32 index;
	int32 count;
	if (fFiles.size() == 1
		&& message->FindMessenger("TrackerViewToken", &tracker) == B_OK
		&& tracker.IsValid()
		&& message->FindInt32(kPreviewIndexField, &index) == B_OK
		&& message->FindInt32(kPreviewCountField, &count) == B_OK
		&& index >= 0 && index < count) {
		fTracker = tracker;
		fIndex = index;
		fCount = count;
	}

	fFolderSizeRef = fFiles[0];
	fFolderSize = message->GetInt64(kPreviewFolderSizeField, -1);

	_Load(fFiles[0]);
	Activate();
}


void
PreviewWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPrevious:
			_Step(-1);
			break;
		case kMsgNext:
			_Step(1);
			break;
		case kMsgOpen:
			_Open();
			break;
		case kMsgLoaded:
			_Loaded(message);
			break;
		case B_REFS_RECEIVED:
			// closing: the files that were already on their way open a
			// new window (#4935, Q5)
			if (fClosing)
				be_app->PostMessage(message);
			else
				SetFiles(message);
			break;
		case kMsgPreviewWindowQuit:
			// after the files above: the application quits if no window
			// took them
			be_app->PostMessage(kMsgPreviewWindowGone);
			Quit();
			break;
		case B_COLORS_UPDATED:
			// the chevrons take the text colour of the new colours
			r5_button_set_glyph(fPrevious, R5_GLYPH_BACK);
			r5_button_set_glyph(fNext, R5_GLYPH_FORWARD);
			BWindow::MessageReceived(message);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


bool
PreviewWindow::QuitRequested()
{
	// closing already: only the application's own quit goes on now
	if (fClosing)
		return find_thread(NULL) == be_app->Thread();

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK
		&& path.Append(kSettingsName) == B_OK) {
		BMessage settings;
		settings.AddRect("frame", Frame());
		BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
		if (file.InitCheck() == B_OK)
			settings.Flatten(&file);
	}

	// The application itself is quitting: it asks from its own thread.
	if (find_thread(NULL) == be_app->Thread())
		return true;

	// The application stops sending files here when it gets this and
	// answers with kMsgPreviewWindowQuit; the files it sent before come
	// by first, and go back to it (#4935, Q5). Nothing here waits for the
	// application, so the window never holds its lock while the
	// application asks it to quit (#4938, N3). The application quits when
	// no newer window was opened meanwhile.
	fClosing = true;
	Hide();
	BMessage closed(kMsgPreviewWindowClosed);
	closed.AddMessenger("window", BMessenger(this));
	if (be_app->PostMessage(&closed) != B_OK)
		return true;
	return false;
}


/*static*/ void
PreviewWindow::WaitForLoads()
{
	while (true) {
		thread_id thread;
		{
			BAutolock locker(sLoadLock);
			if (sLoadThreads.empty())
				return;
			thread = *sLoadThreads.begin();
		}
		status_t result;
		if (wait_for_thread(thread, &result) != B_OK) {
			// gone already
			BAutolock locker(sLoadLock);
			sLoadThreads.erase(thread);
		}
	}
}


/*static*/ BRect
PreviewWindow::SavedFrame(BRect fallback)
{
	BPath path;
	BMessage settings;
	BRect frame;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK
		&& path.Append(kSettingsName) == B_OK) {
		BFile file(path.Path(), B_READ_ONLY);
		if (file.InitCheck() == B_OK && settings.Unflatten(&file) == B_OK
			&& settings.FindRect("frame", &frame) == B_OK
			&& frame.IsValid()) {
			return frame;
		}
	}
	return fallback;
}


void
PreviewWindow::_Load(const entry_ref& ref)
{
	fCurrent = ref;
	fGeneration++;
	SetTitle(ref.name);

	BEntry entry(&ref, true);
	entry_ref file(ref);
	bool folder = entry.IsDirectory();
	fHasApp = !folder && be_roster->FindApp(&file, &fApp) == B_OK;
	if (fHasApp) {
		// A file without a type of its own gets Tracker, which cannot open
		// it: Open with then lets the person choose an application.
		BFile appFile(&fApp, B_READ_ONLY);
		BAppFileInfo appInfo(&appFile);
		char signature[B_MIME_TYPE_LENGTH];
		if (appInfo.GetSignature(signature) == B_OK
			&& strcasecmp(signature, kTrackerSignature) == 0) {
			fHasApp = false;
		}
	}
	fChooseApp = !folder && !fHasApp;
	BString label(B_TRANSLATE("Open"));
	if (fChooseApp)
		label = B_TRANSLATE("Open with" B_UTF8_ELLIPSIS);
	if (fHasApp) {
		BString name;
		if (BLocaleRoster::Default()->GetLocalizedFileName(name, fApp) != B_OK
			|| name.IsEmpty()) {
			name = fApp.name;
		}
		label = B_TRANSLATE("Open with %app%");
		label.ReplaceFirst("%app%", name);
	}
	fOpen->SetLabel(label.String());
	fDetails = "";
	_Update();

	// One load at a time: holding an arrow key would otherwise decode
	// every picture on the way at once. The last file asked for is loaded
	// when the running load is done.
	// A load thread that ended without reporting (its message could not
	// be sent) does not hold up the next file (#4938, N1).
	thread_info info;
	if (fLoading && get_thread_info(fLoadThread, &info) != B_OK)
		fLoading = false;
	if (fLoading)
		fLoadPending = true;
	else
		_StartLoad();
}


void
PreviewWindow::_StartLoad()
{
	load_job* job = new(std::nothrow) load_job;
	if (job == NULL)
		return;
	job->ref = fCurrent;
	job->generation = fGeneration;
	job->iconSide = roundf(be_plain_font->Size() / 12.0f * 128.0f);
	job->target = BMessenger(this);
	BAutolock locker(sLoadLock);
	thread_id thread = spawn_thread(_LoadThread, "load preview",
		B_NORMAL_PRIORITY, job);
	if (thread < 0) {
		delete job;
		return;
	}
	sLoadThreads.insert(thread);
	if (resume_thread(thread) != B_OK) {
		sLoadThreads.erase(thread);
		kill_thread(thread);
		delete job;
		return;
	}
	fLoadThread = thread;
	fLoading = true;
}


/*static*/ status_t
PreviewWindow::_LoadThread(void* data)
{
	load_job* job = (load_job*)data;
	BMessage result(kMsgLoaded);
	result.AddInt32("generation", job->generation);

	BEntry entry(&job->ref, true);
	BPath path;
	entry.GetPath(&path);
	struct stat st;
	if (entry.GetStat(&st) != B_OK)
		memset(&st, 0, sizeof(st));
	result.AddInt64("modified", st.st_mtime);

	int32 kind = kOther;
	if (S_ISDIR(st.st_mode)) {
		kind = kFolder;
		BDirectory folder(&entry);
		result.AddInt32("items", folder.CountEntries());
	} else {
		result.AddInt64("size", st.st_size);

		BFile file(&entry, B_READ_ONLY);
		char type[B_MIME_TYPE_LENGTH] = "";
		BNodeInfo(&file).GetType(type);
		BMimeType mime(type);
		BMimeType superType;
		mime.GetSupertype(&superType);
		const char* super = superType.Type() != NULL ? superType.Type() : "";

		BTranslatorRoster* roster = BTranslatorRoster::Default();
		translator_info info;
		if (file.InitCheck() == B_OK && roster != NULL
			&& roster->Identify(&file, NULL, &info, 0, NULL,
				B_TRANSLATOR_BITMAP) == B_OK) {
			file.Seek(0, SEEK_SET);
			BBitmap* bitmap = BTranslationUtils::GetBitmap(&file, roster);
			if (bitmap != NULL) {
				kind = kPicture;
				result.AddPointer("bitmap", bitmap);
				result.AddInt32("width", bitmap->Bounds().IntegerWidth() + 1);
				result.AddInt32("height",
					bitmap->Bounds().IntegerHeight() + 1);
			}
		}

		if (kind == kOther && file.InitCheck() == B_OK) {
			file.Seek(0, SEEK_SET);
			if (strcmp(super, "text") == 0
				|| (roster != NULL && roster->Identify(&file, NULL, &info, 0,
					NULL, B_STYLED_TEXT_FORMAT) == B_OK)) {
				kind = kText;
			}
		}

		// The text is read and translated here, not in the window, so a
		// large file or a slow disk does not hold up the window
		// (#4935, Q3).
		if (kind == kText) {
			bool plainType = strncmp(type, "text/", 5) == 0;
			bool done = false;
			file.Seek(0, SEEK_SET);
			if (!plainType || st.st_size <= kMaxPlainText) {
				BMallocIO styled;
				if (roster != NULL && roster->Translate(&file, NULL, NULL,
						&styled, B_STYLED_TEXT_FORMAT) == B_OK
					&& styled.BufferLength() > 0) {
					result.AddData("styled", B_RAW_TYPE, styled.Buffer(),
						styled.BufferLength(), false);
					done = true;
				}
			}
			if (done && plainType && st.st_size > 0
				&& st.st_size <= kMaxPlainText) {
				// the plain bytes too, for a styled text that comes out
				// empty
				char* buffer = new(std::nothrow) char[st.st_size];
				ssize_t bytes = buffer != NULL
					? file.ReadAt(0, buffer, st.st_size) : B_NO_MEMORY;
				if (bytes > 0)
					result.AddData("plain", B_RAW_TYPE, buffer, bytes, false);
				delete[] buffer;
			}
			if (!done && plainType && st.st_size == 0) {
				// an empty text file is shown as an empty text (#4938, N2)
				result.AddBool("empty", true);
				done = true;
			}
			if (!done && plainType && st.st_size > 0) {
				// a very large plain text, or one no translator took: its
				// first part as plain bytes
				size_t length = (size_t)std::min(st.st_size, kMaxPlainText);
				char* buffer = new(std::nothrow) char[length];
				ssize_t bytes = buffer != NULL
					? file.ReadAt(0, buffer, length) : B_NO_MEMORY;
				if (bytes > 0) {
					result.AddData("plain", B_RAW_TYPE, buffer, bytes, false);
					done = true;
				}
				delete[] buffer;
			}
			if (!done)
				kind = kOther;
		}

		if (strcmp(super, "video") == 0
			|| strcmp(super, "audio") == 0) {
			entry_ref target;
			entry.GetRef(&target);
			BMediaFile media(&target);
			bigtime_t length = 0;
			if (media.InitCheck() == B_OK) {
				for (int32 i = 0; i < media.CountTracks(); i++) {
					BMediaTrack* track = media.TrackAt(i);
					if (track == NULL)
						continue;
					length = std::max(length, track->Duration());
					media.ReleaseTrack(track);
				}
			}
			if (length > 0)
				result.AddInt64("length", length);
		}

		int32 value;
		if (file.ReadAttr(R5_DOCUMENT_ATTR_PAGES, B_INT32_TYPE, 0, &value,
				sizeof(value)) == sizeof(value) && value > 0) {
			result.AddInt32("pages", value);
		}
		if (file.ReadAttr(R5_DOCUMENT_ATTR_WORDS, B_INT32_TYPE, 0, &value,
				sizeof(value)) == sizeof(value) && value > 0) {
			result.AddInt32("words", value);
		}

		char description[B_MIME_TYPE_LENGTH];
		if (mime.GetShortDescription(description) == B_OK)
			result.AddString("description", description);
		result.AddString("type", type);
	}

	if (kind == kFolder || kind == kOther) {
		BBitmap* icon = r5_file_icon_bitmap(path.Path(), job->iconSide);
		if (icon != NULL)
			result.AddPointer("bitmap", icon);
	}
	result.AddInt32("kind", kind);

	if (job->target.SendMessage(&result) != B_OK) {
		BBitmap* bitmap;
		if (result.FindPointer("bitmap", (void**)&bitmap) == B_OK)
			delete bitmap;
		// The window is gone, or the result did not fit (no memory): a
		// short answer, so a window that is still there stops waiting and
		// shows the file's icon (#4938, N1).
		BMessage failed(kMsgLoaded);
		failed.AddInt32("generation", job->generation);
		failed.AddInt32("kind", kOther);
		job->target.SendMessage(&failed);
	}
	delete job;

	BAutolock locker(sLoadLock);
	sLoadThreads.erase(find_thread(NULL));
	return B_OK;
}


void
PreviewWindow::_Loaded(BMessage* message)
{
	BBitmap* bitmap = NULL;
	message->FindPointer("bitmap", (void**)&bitmap);
	fLoading = false;
	if (fLoadPending) {
		fLoadPending = false;
		_StartLoad();
	}
	if (message->GetInt32("generation", -1) != fGeneration) {
		// the person has stepped on since
		delete bitmap;
		return;
	}

	int32 kind = message->GetInt32("kind", kOther);
	BString details;

	if (kind == kText) {
		// read and translated by the load thread; here only from memory
		fText->SetText("");
		status_t status = B_ERROR;
		const void* data;
		ssize_t bytes;
		if (message->FindData("styled", B_RAW_TYPE, &data, &bytes) == B_OK
			&& bytes > 0) {
			BMemoryIO styled(data, bytes);
			status = BTranslationUtils::GetStyledText(&styled, fText);
			if (status == B_OK && fText->TextLength() == 0
				&& message->HasData("plain", B_RAW_TYPE)) {
				syslog(LOG_WARNING, "quick preview: the styled text of %s "
					"came out empty, showing its plain text", fCurrent.name);
				status = B_ERROR;
			} else if (status != B_OK) {
				syslog(LOG_WARNING, "quick preview: styled text of %s: %s",
					fCurrent.name, strerror(status));
			}
		}
		if (status != B_OK
			&& message->FindData("plain", B_RAW_TYPE, &data, &bytes) == B_OK
			&& bytes > 0) {
			fText->SetText((const char*)data, bytes);
			status = B_OK;
		}
		if (status != B_OK && message->GetBool("empty", false))
			status = B_OK;

		if (status == B_OK) {
			fText->ScrollToOffset(0);
			fCards->SetVisibleItem(1);
		} else {
			kind = kOther;
			BBitmap* icon = r5_file_icon_bitmap(BPath(&fCurrent).Path(),
				roundf(be_plain_font->Size() / 12.0f * 128.0f));
			delete bitmap;
			bitmap = icon;
		}
	}

	if ((kind == kOther || kind == kFolder) && bitmap == NULL) {
		// the load thread could not send its result (#4938, N1)
		bitmap = r5_file_icon_bitmap(BPath(&fCurrent).Path(),
			roundf(be_plain_font->Size() / 12.0f * 128.0f));
	}
	if (kind != kText) {
		fPicture->SetBitmap(bitmap, kind != kPicture, fCurrent.name);
		fCards->SetVisibleItem((int32)0);
	}

	if (kind == kPicture) {
		details << message->GetInt32("width", 0) << " × "
			<< message->GetInt32("height", 0);
	}
	int64 length;
	if (message->FindInt64("length", &length) == B_OK)
		details = join_details(details, length_string(length));
	int32 pages;
	if (message->FindInt32("pages", &pages) == B_OK) {
		details = join_details(details, plural(
			B_TRANSLATE("{0, plural, one{# page} other{# pages}}"), pages));
	}
	int32 words;
	if (message->FindInt32("words", &words) == B_OK) {
		details = join_details(details, plural(
			B_TRANSLATE("{0, plural, one{# word} other{# words}}"), words));
	}
	if (kind == kOther)
		details = join_details(details, message->GetString("description", ""));

	char size[128];
	if (kind == kFolder) {
		details = join_details(details, plural(
			B_TRANSLATE("{0, plural, one{# item} other{# items}}"),
			message->GetInt32("items", 0)));
		if (fFolderSize >= 0 && fCurrent == fFolderSizeRef) {
			details = join_details(details, string_for_size(
				(double)fFolderSize, size, sizeof(size)));
		}
	} else {
		details = join_details(details, string_for_size(
			(double)message->GetInt64("size", 0), size, sizeof(size)));
	}

	BString date;
	if (BDateTimeFormat().Format(date, (time_t)message->GetInt64("modified", 0),
			B_MEDIUM_DATE_FORMAT, B_SHORT_TIME_FORMAT) == B_OK) {
		details = join_details(details, date);
	}

	fDetails = details;
	_Update();
}


void
PreviewWindow::_Step(int32 delta)
{
	int32 index = fIndex + delta;
	if (fTracker.IsValid()) {
		// Tracker knows the window as it is now, with files added or gone
		entry_ref ref;
		if (!_NextInTracker(fCurrent, delta > 0, &ref, &index))
			return;
		fIndex = index;
		fCount = std::max(fCount, index + 1);
		_SelectInTracker(ref);
		_Load(ref);
		return;
	}

	if (index < 0 || index >= fCount)
		return;
	fIndex = index;
	_Load(fFiles[index]);
}


// Tracker's own scripting, as ShowImage steps through a Tracker window
// (src/apps/showimage/ImageFileNavigator.cpp, TrackerNavigator).
bool
PreviewWindow::_NextInTracker(const entry_ref& from, bool next,
	entry_ref* _ref, int32* _index)
{
	BMessage request(B_GET_PROPERTY);
	BMessage specifier(next ? 'snxt' : 'sprv');
	specifier.AddString("property", "Entry");
	specifier.AddRef("data", &from);
	request.AddSpecifier(&specifier);

	BMessage reply;
	if (fTracker.SendMessage(&request, &reply, 2000000, 2000000) != B_OK)
		return false;
	if (reply.FindRef("result", _ref) != B_OK)
		return false;
	reply.FindInt32("index", _index);
	return true;
}


void
PreviewWindow::_SelectInTracker(const entry_ref& ref)
{
	BMessage request(B_SET_PROPERTY);
	request.AddSpecifier("Selection");
	request.AddRef("data", &ref);
	fTracker.SendMessage(&request);
}


void
PreviewWindow::_Open()
{
	// as Tracker's Open: the file's preferred application, or Tracker for
	// a folder; an application that already runs gets the file. A file
	// without an application gets Tracker's Open with window.
	if (fChooseApp) {
		BMessage refs(B_REFS_RECEIVED);
		refs.AddRef("refs", &fCurrent);
		refs.AddInt32("launchUsingSelector", 0);
		if (BMessenger(kTrackerSignature).SendMessage(&refs) == B_OK)
			PostMessage(B_QUIT_REQUESTED);
		return;
	}
	status_t status = be_roster->Launch(&fCurrent);
	if (status == B_OK || status == B_ALREADY_RUNNING)
		PostMessage(B_QUIT_REQUESTED);
}


void
PreviewWindow::_Update()
{
	BString place;
	if (fCount > 1) {
		place = B_TRANSLATE("%index% of %count%");
		BString number;
		number << fIndex + 1;
		place.ReplaceFirst("%index%", number);
		number.SetTo("");
		number << fCount;
		place.ReplaceFirst("%count%", number);
	}
	fBar->SetText(place, fDetails);
	fPrevious->SetEnabled(fIndex > 0);
	fNext->SetEnabled(fIndex + 1 < fCount);
}
