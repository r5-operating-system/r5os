/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * thumbnailer: makes thumbnails for Tracker (docs/design/TRACKER-2027.md,
 * section 4). Tracker sends the paths of files without a thumbnail; this
 * helper turns each into a bitmap with the Translation Kit, adds the format
 * label of a document or the film edge and length of a video, and stores it
 * with r5_file_set_thumbnail(). On a disk with attributes Tracker's node
 * monitor sees the new attribute; for the cache this helper tells Tracker.
 *
 * A file that crashes a translator crashes only this helper. The path being
 * worked on is kept in ~/config/cache/thumbnails/current; after a crash the
 * next start puts it in "failed" and never tries that version of it again.
 * The helper quits after a minute without work; Tracker starts it again.
 */


#include <Application.h>
#include <Bitmap.h>
#include <BitmapStream.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Font.h>
#include <MediaFile.h>
#include <MediaTrack.h>
#include <Messenger.h>
#include <MessageRunner.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <String.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <View.h>

#include <R5Icons.h>

#include <fs_attr.h>

#include <algorithm>
#include <deque>
#include <math.h>
#include <set>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


static const char* kSignature = "application/x-vnd.R5-Thumbnailer";
static const char* kTrackerSignature = "application/x-vnd.Be-TRAK";

// The request from Tracker: one or more "path" strings.
static const uint32 kMakeThumbnails = 'R5th';
// Tracker's own kUpdateThumbnail (Commands.h), with a "noderef".
static const uint32 kUpdateThumbnail = 'TUTb';
static const uint32 kWorkOne = 'R5tw';
static const uint32 kIdleCheck = 'R5ti';

static const bigtime_t kIdleQuit = 60000000LL;
// A file larger than this is not decoded (a disk image named .jpg, say).
static const off_t kMaxFileSize = 512LL * 1024 * 1024;
static const float kWorkSide = 256.0f;


struct document_label {
	const char*	type;
	const char*	text;
	rgb_color	color;
};

// The colours of the document icons (docs/ICONS.md, "Document icons").
static const document_label kDocumentLabels[] = {
	{ "application/pdf", "PDF", { 0xD6, 0x3A, 0x2F, 255 } },
	{ "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
		"DOCX", { 0x2B, 0x6C, 0xD6, 255 } },
	{ "application/vnd.oasis.opendocument.text", "ODT",
		{ 0x1F, 0x9D, 0x55, 255 } },
	{ "text/rtf", "RTF", { 0x7C, 0x5C, 0xC4, 255 } },
	{ "application/rtf", "RTF", { 0x7C, 0x5C, 0xC4, 255 } },
	{ NULL, NULL, { 0, 0, 0, 0 } }
};


// True when the file carries a thumbnail made after its last change, by
// Haiku's rule (r5_file_thumbnail_bitmap()). Reads one small attribute and
// decodes no picture. False on a disk without attributes, whose thumbnails
// are in the cache folder.
static bool
has_current_thumbnail_time(const char* path)
{
	BNode node(path);
	struct stat st;
	int64 created = 0;
	return node.InitCheck() == B_OK && node.GetStat(&st) == B_OK
		&& node.ReadAttr("Media:Thumbnail:CreationTime", B_TIME_TYPE, 0,
			&created, sizeof(created)) == sizeof(created)
		&& created > st.st_mtime;
}


static BString
file_key(const char* path)
{
	struct stat st;
	BString key(path);
	if (stat(path, &st) == 0) {
		key << "\n" << (int64)st.st_size << "\n"
			<< (int64)st.st_mtim.tv_sec;
	}
	return key;
}


static status_t
state_file(const char* name, BPath& path)
{
	status_t status = find_directory(B_USER_CACHE_DIRECTORY, &path, true);
	if (status != B_OK)
		return status;
	path.Append("thumbnails");
	create_directory(path.Path(), 0700);
	return path.Append(name);
}


static BString
format_length(bigtime_t length)
{
	int64 seconds = length / 1000000;
	BString text;
	if (seconds >= 3600) {
		text.SetToFormat("%" B_PRId64 ":%02" B_PRId64 ":%02" B_PRId64,
			seconds / 3600, (seconds / 60) % 60, seconds % 60);
	} else {
		text.SetToFormat("%" B_PRId64 ":%02" B_PRId64, seconds / 60,
			seconds % 60);
	}
	return text;
}


// The picture scaled into at most kWorkSide, as B_RGBA32, with room to draw
// on it. A view is attached so the label or film edge can be drawn.
static BBitmap*
working_copy(BBitmap* source)
{
	BRect bounds = source->Bounds();
	float longer = std::max(bounds.Width(), bounds.Height()) + 1;
	float scale = longer > kWorkSide ? kWorkSide / longer : 1.0f;
	BRect target(0, 0, floorf((bounds.Width() + 1) * scale) - 1,
		floorf((bounds.Height() + 1) * scale) - 1);

	BBitmap* copy = new(std::nothrow) BBitmap(target, B_RGBA32, true);
	if (copy == NULL || copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	BView* view = new BView(target, "draw", B_FOLLOW_NONE, B_WILL_DRAW);
	copy->AddChild(view);
	if (copy->Lock()) {
		view->SetHighColor(B_TRANSPARENT_COLOR);
		view->FillRect(target);
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		view->DrawBitmap(source, bounds, target, B_FILTER_BITMAP_BILINEAR);
		view->Sync();
		copy->Unlock();
	}
	return copy;
}


// A document thumbnail keeps the coloured format label of its icon, at the
// lower left of the page (docs/ICONS.md, "Document icons").
static void
draw_document_label(BBitmap* bitmap, const document_label& label)
{
	BView* view = bitmap->ChildAt(0);
	if (view == NULL || !bitmap->Lock())
		return;

	BRect bounds = bitmap->Bounds();
	BFont font(be_bold_font);
	font.SetSize(std::max(9.0f, roundf(bounds.Height() / 9)));
	font_height height;
	font.GetHeight(&height);
	float textWidth = font.StringWidth(label.text);
	float padding = roundf(font.Size() / 3);
	BRect tag(0, 0, textWidth + 2 * padding,
		ceilf(height.ascent + height.descent) + padding);
	tag.OffsetTo(bounds.left, bounds.bottom - tag.Height()
		- roundf(bounds.Height() / 12));

	view->SetDrawingMode(B_OP_COPY);
	view->SetHighColor(label.color);
	view->FillRect(tag);
	view->SetFont(&font);
	view->SetHighColor(255, 255, 255);
	view->SetDrawingMode(B_OP_OVER);
	view->DrawString(label.text, BPoint(tag.left + padding,
		tag.top + padding / 2 + ceilf(height.ascent)));
	view->Sync();
	bitmap->Unlock();
}


// A video frame gets a film edge at the left and its length at the lower
// right ("2:14").
static void
draw_video_marks(BBitmap* bitmap, bigtime_t length)
{
	BView* view = bitmap->ChildAt(0);
	if (view == NULL || !bitmap->Lock())
		return;

	BRect bounds = bitmap->Bounds();
	float edge = std::max(6.0f, roundf(bounds.Width() / 14));
	view->SetDrawingMode(B_OP_COPY);
	view->SetHighColor(20, 20, 20);
	view->FillRect(BRect(bounds.left, bounds.top, bounds.left + edge - 1,
		bounds.bottom));
	view->SetHighColor(235, 235, 235);
	float hole = roundf(edge / 2);
	for (float y = bounds.top + hole / 2; y + hole < bounds.bottom;
			y += hole * 2) {
		view->FillRect(BRect(bounds.left + hole / 2, y,
			bounds.left + hole / 2 + hole - 1, y + hole - 1));
	}

	if (length > 0) {
		BString text = format_length(length);
		BFont font(be_bold_font);
		font.SetSize(std::max(9.0f, roundf(bounds.Height() / 8)));
		font_height height;
		font.GetHeight(&height);
		float padding = roundf(font.Size() / 3);
		BRect box(0, 0, font.StringWidth(text.String()) + 2 * padding,
			ceilf(height.ascent + height.descent) + padding);
		box.OffsetTo(bounds.right - box.Width() - padding,
			bounds.bottom - box.Height() - padding);
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
		view->SetHighColor(0, 0, 0, 170);
		view->FillRect(box);
		view->SetDrawingMode(B_OP_OVER);
		view->SetFont(&font);
		view->SetHighColor(255, 255, 255);
		view->DrawString(text.String(), BPoint(box.left + padding,
			box.top + padding / 2 + ceilf(height.ascent)));
	}
	view->Sync();
	bitmap->Unlock();
}


static bigtime_t
video_length(const char* path)
{
	entry_ref ref;
	if (get_ref_for_path(path, &ref) != B_OK)
		return 0;
	BMediaFile file(&ref);
	if (file.InitCheck() != B_OK)
		return 0;
	bigtime_t length = 0;
	for (int32 i = 0; i < file.CountTracks(); i++) {
		BMediaTrack* track = file.TrackAt(i);
		if (track == NULL)
			continue;
		length = std::max(length, track->Duration());
		file.ReleaseTrack(track);
	}
	return length;
}


class ThumbnailerApp : public BApplication {
public:
								ThumbnailerApp();
	virtual						~ThumbnailerApp();

	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_LoadFailed();
			void				_RecordFailed(const BString& key);
			void				_MarkCurrent(const char* path);
			void				_Add(const char* path);
			void				_WorkOne();
			status_t			_Make(const char* path);

			std::deque<BString>	fQueue;
			std::set<BString>	fQueued;
			std::set<BString>	fFailed;
			BMessageRunner*		fIdleRunner;
			bigtime_t			fLastWork;
};


ThumbnailerApp::ThumbnailerApp()
	:
	BApplication(kSignature),
	fIdleRunner(NULL),
	fLastWork(system_time())
{
}


ThumbnailerApp::~ThumbnailerApp()
{
	delete fIdleRunner;
}


void
ThumbnailerApp::ReadyToRun()
{
	_LoadFailed();
	BMessage idle(kIdleCheck);
	fIdleRunner = new BMessageRunner(be_app_messenger, &idle, 10000000LL);
}


void
ThumbnailerApp::_LoadFailed()
{
	BPath path;
	if (state_file("failed", path) == B_OK) {
		FILE* file = fopen(path.Path(), "r");
		if (file != NULL) {
			// one key per record: path, size and time, ended by "\n\n"
			BString record;
			char line[B_PATH_NAME_LENGTH + 64];
			while (fgets(line, sizeof(line), file) != NULL) {
				if (strcmp(line, "\n") == 0) {
					record.RemoveLast("\n");
					if (!record.IsEmpty())
						fFailed.insert(record);
					record = "";
				} else
					record << line;
			}
			fclose(file);
		}
	}

	// A file was being worked on when the helper went away: a crash.
	BPath current;
	if (state_file("current", current) != B_OK)
		return;
	BFile file(current.Path(), B_READ_ONLY);
	off_t size;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size <= 0
		|| size > 4096) {
		return;
	}
	BString key;
	char* buffer = key.LockBuffer(size);
	ssize_t bytes = file.Read(buffer, size);
	key.UnlockBuffer(bytes > 0 ? bytes : 0);
	unlink(current.Path());
	if (key.IsEmpty())
		return;

	_RecordFailed(key);
}


// A file that gave no thumbnail is not tried again until it changes: the
// key holds its size and modification time. Kept in the "failed" file, so a
// later start of the helper skips it too.
void
ThumbnailerApp::_RecordFailed(const BString& key)
{
	if (key.IsEmpty() || !fFailed.insert(key).second)
		return;
	BPath path;
	if (state_file("failed", path) == B_OK) {
		FILE* out = fopen(path.Path(), "a");
		if (out != NULL) {
			fprintf(out, "%s\n\n", key.String());
			fclose(out);
		}
	}
}


void
ThumbnailerApp::_MarkCurrent(const char* path)
{
	BPath current;
	if (state_file("current", current) != B_OK)
		return;
	if (path == NULL) {
		unlink(current.Path());
		return;
	}
	BString key = file_key(path);
	BFile file(current.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	// No Sync(): the mark is for a crash of this helper, and the kernel
	// keeps the written file then. An fsync for every thumbnail made a
	// folder of photos wait on the disk.
	if (file.InitCheck() == B_OK)
		file.Write(key.String(), key.Length());
}


void
ThumbnailerApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMakeThumbnails:
		{
			bool wasEmpty = fQueue.empty();
			const char* path;
			for (int32 i = 0; message->FindString("path", i, &path) == B_OK;
					i++) {
				_Add(path);
			}
			if (wasEmpty && !fQueue.empty())
				PostMessage(kWorkOne);
			break;
		}

		case kWorkOne:
			_WorkOne();
			if (!fQueue.empty())
				PostMessage(kWorkOne);
			break;

		case kIdleCheck:
			if (fQueue.empty() && system_time() - fLastWork > kIdleQuit)
				PostMessage(B_QUIT_REQUESTED);
			break;

		default:
			BApplication::MessageReceived(message);
			break;
	}
}


void
ThumbnailerApp::_Add(const char* path)
{
	if (path == NULL || path[0] == '\0')
		return;
	BString key(path);
	if (fQueued.find(key) != fQueued.end())
		return;
	if (fFailed.find(file_key(path)) != fFailed.end())
		return;
	fQueued.insert(key);
	fQueue.push_back(key);
}


void
ThumbnailerApp::_WorkOne()
{
	if (fQueue.empty())
		return;
	BString path = fQueue.front();
	fQueue.pop_front();
	fQueued.erase(path);
	fLastWork = system_time();

	// Tracker asks only for a file whose thumbnail it could not show, so
	// most files have none: one attribute read says so, without decoding a
	// picture. Only when that attribute says there is a current one (an
	// earlier request made it, or it draws as nothing) is it decoded, and a
	// picture with nothing visible is made again.
	if (has_current_thumbnail_time(path.String())) {
		BBitmap* stored = r5_file_thumbnail_bitmap(path.String(), 16);
		if (stored != NULL) {
			delete stored;
			return;
		}
	}

	_MarkCurrent(path.String());
	status_t status = _Make(path.String());
	_MarkCurrent(NULL);
	if (status != B_OK) {
		// Not again for this version of the file, or Tracker's request
		// every two minutes would decode it every time. Out of memory may
		// pass, so that is tried again.
		if (status != B_NO_MEMORY)
			_RecordFailed(file_key(path.String()));
		return;
	}

	// Tracker's node monitor sees a new attribute. A thumbnail in the cache
	// changes nothing on the file, so tell Tracker.
	BNode node(path.String());
	attr_info info;
	if (node.InitCheck() == B_OK
		&& node.GetAttrInfo("Media:Thumbnail", &info) == B_OK) {
		return;
	}
	node_ref ref;
	if (node.GetNodeRef(&ref) != B_OK)
		return;
	BMessage update(kUpdateThumbnail);
	update.AddNodeRef("noderef", &ref);
	BMessenger(kTrackerSignature).SendMessage(&update);
}


status_t
ThumbnailerApp::_Make(const char* path)
{
	BFile file(path, B_READ_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	off_t size;
	if (file.GetSize(&size) != B_OK || size <= 0 || size > kMaxFileSize)
		return B_NOT_SUPPORTED;

	char type[B_MIME_TYPE_LENGTH] = "";
	BNodeInfo(&file).GetType(type);

	// A translator that draws its picture at any size (a PDF page) draws
	// it no larger than the working copy.
	BMessage extension;
	extension.AddInt32(R5_TRANSLATOR_EXT_MAX_SIDE, (int32)kWorkSide);
	BBitmapStream stream;
	status = BTranslatorRoster::Default()->Translate(&file, NULL, &extension,
		&stream, B_TRANSLATOR_BITMAP, 0, type[0] != '\0' ? type : NULL);
	if (status != B_OK)
		return status;
	BBitmap* image = NULL;
	status = stream.DetachBitmap(&image);
	if (status != B_OK || image == NULL)
		return status != B_OK ? status : B_ERROR;

	BBitmap* picture = working_copy(image);
	if (picture == NULL) {
		delete image;
		return B_NO_MEMORY;
	}

	BString mime(type);
	if (mime.IStartsWith("video/"))
		draw_video_marks(picture, video_length(path));
	for (int32 i = 0; kDocumentLabels[i].type != NULL; i++) {
		if (mime.ICompare(kDocumentLabels[i].type) == 0) {
			draw_document_label(picture, kDocumentLabels[i]);
			break;
		}
	}

	// The size of the picture itself, as Haiku's Tracker writes it for
	// images, before the thumbnail and its time. Ignored on a disk without
	// attributes.
	if (mime.IStartsWith("image/")) {
		BNode node(path);
		int32 width = image->Bounds().IntegerWidth() + 1;
		int32 height = image->Bounds().IntegerHeight() + 1;
		node.WriteAttr("Media:Width", B_INT32_TYPE, 0, &width, sizeof(width));
		node.WriteAttr("Media:Height", B_INT32_TYPE, 0, &height,
			sizeof(height));
	}

	// a picture that draws as nothing would hide the file's icon
	if (r5_bitmap_has_visible_pixel(picture))
		status = r5_file_set_thumbnail(path, picture);
	else
		status = B_BAD_DATA;

	delete picture;
	delete image;
	return status;
}


int
main()
{
	ThumbnailerApp app;
	app.Run();
	return 0;
}
