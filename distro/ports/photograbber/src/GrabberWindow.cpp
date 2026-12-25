/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of PhotoGrabber.
 */


#include "GrabberWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>
#include <ScrollView.h>
#include <StatusBar.h>
#include <StringForSize.h>
#include <StringFormat.h>
#include <StringView.h>
#include <VolumeRoster.h>

#include <AccentButton.h>
#include <ChromeView.h>
#include <R5Icons.h>
#include <R5Storage.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <string.h>

#include <algorithm>

#include "CameraWorker.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "GrabberWindow"


using namespace BAppearanceKit;


enum {
	kMsgChooseSource = 'gwcs',
		// "path": string
	kMsgPictures = 'gwpi',
	kMsgMore = 'gwmo',
	kMsgSelectNew = 'gwsn',
	kMsgSelectNone = 'gwse',
	kMsgReadAgain = 'gwra',
	kMsgCopy = 'gwco',
		// or stop
	kMsgDelete = 'gwde'
};

static const char* const kCopiedFile = "PhotoGrabber copied photos";
static const off_t kLargestCopiedFile = 16 * 1024 * 1024;


static BString
plural(const char* text, int64 number)
{
	BString result;
	BStringFormat(text).Format(result, number);
	return result;
}


GrabberWindow::GrabberWindow()
	:
	BWindow(BRect(0, 0, 10, 10), "PhotoGrabber", B_TITLED_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_QUIT_ON_WINDOW_CLOSE),
	fRoster(BMessenger(this)),
	fWorker(NULL),
	fWorkerThread(-1),
	fWorkerNumber(0),
	fListing(false),
	fRemovable(false),
	fWork(0),
	fWorkHasFilm(false),
	fWorkCount(0),
	fWorkDone(0),
	fWorkFailed(0),
	fWorkStatus(B_OK)
{
	_LoadCopied();
	_BuildToolBar();
	fGrid = new PhotoGrid;
	BScrollView* const scroll = new BScrollView("scroll", fGrid, 0, false,
		true, B_NO_BORDER);

	fStatus = new BStringView("status", "");
	fStatus->SetTruncation(B_TRUNCATE_END);
	fStatus->SetExplicitMinSize(BSize(px(120), B_SIZE_UNSET));
	fStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fProgress = new BStatusBar("progress");
	fProgress->SetBarHeight(px(8));
	fProgress->SetExplicitSize(BSize(px(140), B_SIZE_UNSET));
	fDeleteButton = new BButton("delete", B_TRANSLATE("Delete from camera"),
		new BMessage(kMsgDelete));
	fCopyButton = new BAccentButton("copy", B_TRANSLATE("Copy"),
		new BMessage(kMsgCopy));
	BChromeView* const bottom = new BChromeView("bottom", B_HORIZONTAL,
		px(10), B_CHROME_EDGE_TOP);
	bottom->GroupLayout()->SetInsets(px(14), px(9), px(14), px(9));
	BLayoutBuilder::Group<>(bottom->GroupLayout())
		.Add(fStatus, 1)
		.Add(fProgress, 0)
		.Add(fDeleteButton, 0)
		.Add(fCopyButton, 0);
	fProgress->Hide();

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fToolBar)
		.Add(scroll, 1)
		.Add(bottom);

	AddShortcut('R', B_COMMAND_KEY, new BMessage(kMsgReadAgain));
	ResizeTo(px(720), px(520));
	CenterOnScreen();
	fGrid->MakeFocus(true);

	_FindCards();
	_UpdateSourceMenu();
	_UpdateBottom();
	fVolumes.StartWatching(BMessenger(this));
	fRoster.Start();
}


GrabberWindow::~GrabberWindow()
{
	fRoster.Stop();
	_EndWorker(true);
}


void
GrabberWindow::_BuildToolBar()
{
	fToolBar = new BChromeView("toolbar", B_HORIZONTAL, px(4),
		B_CHROME_EDGE_BOTTOM);
	fToolBar->GroupLayout()->SetInsets(px(8), px(5), px(8), px(5));
	fSourceField = new BMenuField("source", NULL, new BPopUpMenu("source"));
	fPicturesButton = new BToolButton("pictures", B_TRANSLATE("Pictures"),
		new BMessage(kMsgPictures));
	fPicturesButton->SetToolTip(B_TRANSLATE("Open the folder with your "
		"pictures"));
	fMoreButton = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	fMoreButton->SetToolTip(B_TRANSLATE("More"));
	BLayoutBuilder::Group<>(fToolBar->GroupLayout())
		.Add(fSourceField)
		.AddGlue()
		.Add(fPicturesButton)
		.Add(fMoreButton);
	_UpdateIcons();
}


// The symbol has the color of the text beside it.
void
GrabberWindow::_UpdateIcons()
{
	BBitmap* const picture = r5_glyph_bitmap(R5_GLYPH_IMAGE, px(16),
		ui_color(B_PANEL_TEXT_COLOR));
	fPicturesButton->SetIcon(picture);
	delete picture;
}


void
GrabberWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		set_window_glass(this, true);
		set_chrome_glass(fToolBar, true);
		Unlock();
	}
}


bool
GrabberWindow::QuitRequested()
{
	if (fWork != kMsgCopyPhotos)
		return true;
	BAlert* const alert = new BAlert("PhotoGrabber",
		B_TRANSLATE("Not everything is copied yet. What is copied stays in "
			"Pictures."),
		B_TRANSLATE("Stop copying"), B_TRANSLATE("Go on"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(1, B_ESCAPE);
	return alert->Go() == 0;
}


void
GrabberWindow::DispatchMessage(BMessage* message, BHandler* handler)
{
	BWindow::DispatchMessage(message, handler);
	if (message->what == B_COLORS_UPDATED && handler == this)
		_UpdateIcons();
}


void
GrabberWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgCameraAdded:
		{
			CameraSource source;
			source.isCard = false;
			source.path = message->GetString("path", "");
			source.name = message->GetString("name", "");
			_AddSource(source);
			break;
		}
		case kMsgCameraRemoved:
			_RemoveSource(message->GetString("path", ""));
			break;
		case B_NODE_MONITOR:
			_FindCards();
			break;
		case kMsgChooseSource:
		{
			const BString path(message->GetString("path", ""));
			for (size_t i = 0; i < fSources.size(); i++) {
				if (fSources[i].path == path && path != fOpenPath) {
					_OpenSource((int32)i);
					break;
				}
			}
			break;
		}
		case kMsgReadAgain:
		{
			if (fWork != 0)
				break;
			// The first card that is found here is opened by _FindCards().
			const BString before(fOpenPath);
			_FindCards();
			for (size_t i = 0; i < fSources.size(); i++) {
				if (fSources[i].path == before) {
					_OpenSource((int32)i);
					break;
				}
			}
			break;
		}

		case kMsgPhotosFound:
		{
			std::vector<Photo>* photos;
			if (message->FindPointer("photos", (void**)&photos) != B_OK)
				break;
			if (_IsFromWorker(*message)) {
				fGrid->AddPhotos(*photos, fCopied);
				_UpdateBottom();
			}
			delete photos;
			break;
		}
		case kMsgThumbnail:
		{
			BBitmap* bitmap;
			if (message->FindPointer("bitmap", (void**)&bitmap) != B_OK)
				break;
			if (_IsFromWorker(*message))
				fGrid->SetThumbnail(message->GetInt32("index", -1), bitmap);
			else
				delete bitmap;
			break;
		}
		case kMsgListed:
			if (_IsFromWorker(*message))
				_Listed(*message);
			break;
		case kMsgPhotoCopied:
		case kMsgPhotoDeleted:
			if (_IsFromWorker(*message))
				_PhotoDone(*message, message->what == kMsgPhotoCopied);
			break;
		case kMsgWorkDone:
			if (_IsFromWorker(*message))
				_WorkDone();
			break;

		case kMsgSelectionChanged:
			if (fWork == 0 && !fGrid->Selected().empty())
				fResult = "";
			_UpdateBottom();
			break;
		case kMsgCopy:
			if (fWork == 0) {
				_Start(kMsgCopyPhotos);
			} else if (fWorker != NULL) {
				fWorker->StopWork();
				fCopyButton->SetEnabled(false);
			}
			break;
		case kMsgDelete:
			_Delete();
			break;
		case B_SELECT_ALL:
			fGrid->SelectAll();
			break;
		case kMsgSelectNew:
			fGrid->SelectNew();
			break;
		case kMsgSelectNone:
			fGrid->SelectNone();
			break;
		case kMsgPictures:
			_ShowPictures();
			break;
		case kMsgMore:
			_ShowMenu();
			break;
		case kMsgAbout:
			be_app->PostMessage(kMsgAbout);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


// #pragma mark - cameras and cards


void
GrabberWindow::_AddSource(const CameraSource& source)
{
	for (const CameraSource& known : fSources) {
		if (known.path == source.path)
			return;
	}
	fSources.push_back(source);
	if (fWorker == NULL)
		_OpenSource((int32)fSources.size() - 1);
	else
		_UpdateSourceMenu();
}


void
GrabberWindow::_RemoveSource(const char* path)
{
	fSources.erase(std::remove_if(fSources.begin(), fSources.end(),
		[path](const CameraSource& source) {
			return source.path == path;
		}), fSources.end());
	if (fOpenPath == path) {
		_EndWorker(false);
		fGrid->Clear();
		if (!fSources.empty()) {
			_OpenSource(0);
			return;
		}
	}
	_UpdateSourceMenu();
	_UpdateBottom();
}


void
GrabberWindow::_FindCards()
{
	const std::vector<CameraSource> cards = find_cards();
	const std::vector<CameraSource> known(fSources);
	for (const CameraSource& source : known) {
		if (source.isCard && std::none_of(cards.begin(), cards.end(),
				[&source](const CameraSource& card) {
					return card.path == source.path;
				})) {
			_RemoveSource(source.path);
		}
	}
	for (const CameraSource& card : cards)
		_AddSource(card);
}


void
GrabberWindow::_UpdateSourceMenu()
{
	BMenu* const menu = fSourceField->Menu();
	menu->RemoveItems(0, menu->CountItems(), true);
	for (const CameraSource& source : fSources) {
		BMessage* const choose = new BMessage(kMsgChooseSource);
		choose->AddString("path", source.path);
		BMenuItem* const item = new BMenuItem(source.name, choose);
		item->SetMarked(source.path == fOpenPath);
		item->SetTarget(this);
		menu->AddItem(item);
	}
	if (fSources.empty()) {
		BMenuItem* const none = new BMenuItem(B_TRANSLATE("No memory card"),
			NULL);
		none->SetMarked(true);
		menu->AddItem(none);
	}
	fSourceField->SetEnabled(!fSources.empty() && fWork == 0);
}


void
GrabberWindow::_OpenSource(int32 index)
{
	const CameraSource source = fSources[index];
	_EndWorker(false);
	fGrid->Clear();
	fResult = "";
	fOpenPath = source.path;
	fListing = true;
	fWorker = new CameraWorker(++fWorkerNumber, source, BMessenger(this),
		PhotoGrid::ThumbnailSize());
	fWorkerThread = fWorker->Run();
	_UpdateSourceMenu();
	_UpdateBottom();
}


/*!	A camera that is gone answers with an error at once. When the program ends
	it waits, so that no photo is left half copied.
*/
void
GrabberWindow::_EndWorker(bool wait)
{
	if (fWorker != NULL) {
		fWorker->GiveUp();
		fWorker->PostMessage(B_QUIT_REQUESTED);
		fWorker = NULL;
		status_t result;
		if (wait)
			wait_for_thread(fWorkerThread, &result);
	}
	fOpenPath = "";
	fListing = false;
	fRemovable = false;
	fWork = 0;
}


bool
GrabberWindow::_IsFromWorker(const BMessage& message) const
{
	return fWorker != NULL && message.GetInt32("worker", 0) == fWorkerNumber;
}


void
GrabberWindow::_Listed(const BMessage& message)
{
	fListing = false;
	fRemovable = message.GetBool("removable", false);
	const status_t status = message.GetInt32("status", B_OK);
	if (status == B_NOT_ALLOWED) {
		fGrid->SetEmptyText(B_TRANSLATE("This camera cannot be read"),
			B_TRANSLATE("The system does not let programs use it. A memory "
				"card in a card reader does work."));
	} else if (status != B_OK) {
		fGrid->SetEmptyText(B_TRANSLATE("The camera does not answer"),
			B_TRANSLATE("Turn it off and on, or unlock the phone. Then "
				"choose \"Read again\"."));
	} else {
		const bool usb = fOpenPath.StartsWith("/dev/");
		fGrid->SetEmptyText(B_TRANSLATE("No photos"), usb
			? B_TRANSLATE("A phone has to be unlocked, and has to allow it.")
			: "");
	}
	_UpdateBottom();
}


// #pragma mark - copying and deleting


void
GrabberWindow::_Start(uint32 what)
{
	const std::vector<int32> selected = fGrid->Selected();
	if (fWorker == NULL || fWork != 0 || selected.empty())
		return;
	BMessage work(what);
	for (const int32 index : selected)
		work.AddInt32("index", index);
	fWork = what;
	fWorkHasFilm = fGrid->HasFilm(selected);
	fWorkCount = (int32)selected.size();
	fWorkDone = 0;
	fWorkFailed = 0;
	fWorkStatus = B_OK;
	fResult = "";
	fProgress->Reset();
	fProgress->SetMaxValue(fWorkCount);
	fWorker->PostMessage(&work);
	_UpdateSourceMenu();
	_UpdateBottom();
}


void
GrabberWindow::_Delete()
{
	const std::vector<int32> selected = fGrid->Selected();
	if (selected.empty() || fWork != 0)
		return;
	const int64 missing = std::count_if(selected.begin(), selected.end(),
		[this](int32 index) { return !fGrid->IsCopied(index); });
	BString text(plural(fGrid->HasFilm(selected)
		? B_TRANSLATE("{0, plural,"
			"one{Delete this item from the camera?}"
			"other{Delete these # items from the camera?}}")
		: B_TRANSLATE("{0, plural,"
			"one{Delete this photo from the camera?}"
			"other{Delete these # photos from the camera?}}"),
		(int64)selected.size()));
	text << " " << B_TRANSLATE("This cannot be undone.");
	if (missing > 0) {
		text << "\n\n" << plural(B_TRANSLATE("{0, plural,"
			"one{1 of them is not copied yet.}"
			"other{# of them are not copied yet.}}"), missing);
	}
	BAlert* const alert = new BAlert("PhotoGrabber", text,
		B_TRANSLATE("Cancel"), B_TRANSLATE("Delete"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	alert->SetDefaultButton(alert->ButtonAt(0));
	if (alert->Go() == 1)
		_Start(kMsgDeletePhotos);
}


void
GrabberWindow::_PhotoDone(const BMessage& message, bool copied)
{
	const int32 index = message.GetInt32("index", -1);
	const status_t status = message.GetInt32("status", B_ERROR);
	fWorkDone++;
	fProgress->SetTo(fWorkDone);
	if (status != B_OK) {
		fWorkFailed++;
		if (fWorkStatus == B_OK)
			fWorkStatus = status;
	} else if (copied) {
		_AddCopied(index);
		fGrid->SetCopied(index);
	} else {
		fGrid->RemovePhoto(index);
	}
	_UpdateBottom();
}


void
GrabberWindow::_WorkDone()
{
	const int32 good = fWorkDone - fWorkFailed;
	if (fWork == kMsgCopyPhotos) {
		fResult = plural(fWorkHasFilm
			? B_TRANSLATE("{0, plural,"
				"one{1 item is in Pictures}other{# items are in Pictures}}")
			: B_TRANSLATE("{0, plural,"
				"one{1 photo is in Pictures}other{# photos are in Pictures}}"),
			good);
	} else {
		fResult = plural(fWorkHasFilm
			? B_TRANSLATE("{0, plural,"
				"one{1 item deleted}other{# items deleted}}")
			: B_TRANSLATE("{0, plural,"
				"one{1 photo deleted}other{# photos deleted}}"), good);
	}
	const int32 failed = fWorkFailed;
	fWork = 0;
	fCopyButton->SetEnabled(true);
	_UpdateSourceMenu();
	_UpdateBottom();
	if (failed == 0)
		return;
	BString text(plural(fWorkHasFilm
		? B_TRANSLATE("{0, plural,"
			"one{1 item did not work. It is still on the camera.}"
			"other{# items did not work. They are still on the camera.}}")
		: B_TRANSLATE("{0, plural,"
			"one{1 photo did not work. It is still on the camera.}"
			"other{# photos did not work. They are still on the camera.}}"),
		failed));
	text << "\n\n" << strerror(fWorkStatus);
	BAlert* const alert = new BAlert("PhotoGrabber", text, B_TRANSLATE("OK"),
		NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


static void
set_shown(BView* view, bool shown)
{
	if (view->IsHidden(view) == shown) {
		if (shown)
			view->Show();
		else
			view->Hide();
	}
}


void
GrabberWindow::_UpdateBottom()
{
	const std::vector<int32> selected = fGrid->Selected();
	uint64 size = 0;
	for (const int32 index : selected) {
		const uint64 one = fGrid->PhotoAt(index)->size;
		size += one == kUnknownSize ? 0 : one;
	}
	BString status;
	if (fWork != 0) {
		status = fWork == kMsgCopyPhotos ? B_TRANSLATE("Copying %1 of %2")
			: B_TRANSLATE("Deleting %1 of %2");
		BString number;
		number << std::min(fWorkDone + 1, fWorkCount);
		status.ReplaceFirst("%1", number);
		number = "";
		number << fWorkCount;
		status.ReplaceFirst("%2", number);
	} else if (!fResult.IsEmpty()) {
		status = fResult;
	} else if (!selected.empty()) {
		char text[64];
		status = plural(B_TRANSLATE("{0, plural,"
			"one{1 selected}other{# selected}}"), (int64)selected.size());
		status << ", " << string_for_size((double)size, text, sizeof(text));
	} else if (fListing) {
		status = B_TRANSLATE("Looking for photos" B_UTF8_ELLIPSIS);
	} else if (fGrid->CountPhotos() > 0) {
		status = plural(fGrid->HasFilm()
			? B_TRANSLATE("{0, plural,one{1 item}other{# items}}")
			: B_TRANSLATE("{0, plural,one{1 photo}other{# photos}}"),
			fGrid->CountPhotos());
	}
	fStatus->SetText(status);

	if (fListing) {
		fGrid->SetEmptyText(B_TRANSLATE("Looking for photos"
			B_UTF8_ELLIPSIS), "");
	} else if (fWorker == NULL) {
		fGrid->SetEmptyText(B_TRANSLATE("Insert a memory card"),
			B_TRANSLATE("Or connect another disk with photos in a folder "
				"DCIM."));
	}

	const bool copying = fWork == kMsgCopyPhotos;
	set_shown(fProgress, fWork != 0);
	set_shown(fDeleteButton, fWork == 0 && fRemovable);
	fDeleteButton->SetEnabled(!selected.empty());
	fCopyButton->SetLabel(copying ? BString(B_TRANSLATE("Stop"))
		: selected.empty() ? BString(B_TRANSLATE("Copy"))
		: plural(fGrid->HasFilm(selected)
			? B_TRANSLATE("{0, plural,one{Copy 1 item}other{Copy # items}}")
			: B_TRANSLATE("{0, plural,"
				"one{Copy 1 photo}other{Copy # photos}}"),
			(int64)selected.size()));
	if (fWork == 0)
		fCopyButton->SetEnabled(!selected.empty());
	else if (!copying)
		fCopyButton->SetEnabled(false);
}


// #pragma mark - what was copied before


static status_t
copied_path(BPath* path)
{
	const status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, path,
		true);
	return status == B_OK ? path->Append(kCopiedFile) : status;
}


void
GrabberWindow::_LoadCopied()
{
	BPath path;
	if (copied_path(&path) != B_OK)
		return;
	BFile file(path.Path(), B_READ_ONLY);
	off_t size;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK
		|| size > kLargestCopiedFile) {
		return;
	}
	std::string text((size_t)size, '\0');
	const ssize_t read = file.Read(&text[0], text.size());
	text.resize(read > 0 ? (size_t)read : 0);
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find('\n', start);
		if (end == std::string::npos)
			end = text.size();
		if (end > start)
			fCopied.insert(text.substr(start, end - start));
		start = end + 1;
	}
}


void
GrabberWindow::_AddCopied(int32 index)
{
	const Photo* const photo = fGrid->PhotoAt(index);
	if (photo == NULL)
		return;
	const std::string key = copied_key(*photo);
	if (!fCopied.insert(key).second)
		return;
	BPath path;
	if (copied_path(&path) != B_OK)
		return;
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_OPEN_AT_END);
	const std::string line = key + "\n";
	// Without this line the photo is only offered again.
	file.Write(line.data(), line.size());
}


// #pragma mark - the rest


void
GrabberWindow::_ShowPictures()
{
	BPath path;
	entry_ref folder;
	if (r5_find_user_folder(R5_USER_PICTURES_FOLDER, &path, true) == B_OK
		&& get_ref_for_path(path.Path(), &folder) == B_OK) {
		be_roster->Launch(&folder);
	}
}


void
GrabberWindow::_ShowMenu()
{
	const bool photos = fGrid->CountPhotos() > 0 && fWork == 0;
	BPopUpMenu* const menu = new BPopUpMenu("more", false, false);
	menu->SetAsyncAutoDestruct(true);
	BMenuItem* item = new BMenuItem(B_TRANSLATE("Select what is new"),
		new BMessage(kMsgSelectNew));
	item->SetEnabled(photos);
	menu->AddItem(item);
	item = new BMenuItem(B_TRANSLATE("Select all"),
		new BMessage(B_SELECT_ALL), 'A');
	item->SetEnabled(photos);
	menu->AddItem(item);
	item = new BMenuItem(B_TRANSLATE("Select nothing"),
		new BMessage(kMsgSelectNone));
	item->SetEnabled(photos);
	menu->AddItem(item);
	menu->AddSeparatorItem();
	item = new BMenuItem(B_TRANSLATE("Read again"),
		new BMessage(kMsgReadAgain), 'R');
	item->SetEnabled(fWork == 0);
	menu->AddItem(item);
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(
		B_TRANSLATE("About PhotoGrabber" B_UTF8_ELLIPSIS),
		new BMessage(kMsgAbout)));
	menu->SetTargetForItems(this);
	menu->Go(fMoreButton->ConvertToScreen(
		fMoreButton->Bounds().LeftBottom()), true, true, true);
}
