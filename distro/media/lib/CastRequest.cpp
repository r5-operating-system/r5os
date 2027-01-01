/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window "Play on" (docs/design/CHROMECAST.md).
 */


#include <CastKit.h>

#include <AccentButton.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <Entry.h>
#include <GroupView.h>
#include <Invoker.h>
#include <LayoutBuilder.h>
#include <Message.h>
#include <Node.h>
#include <NodeInfo.h>
#include <R5Icons.h>
#include <ScrollView.h>
#include <StringView.h>
#include <SummaryListView.h>
#include <TextView.h>
#include <Window.h>
#include <WindowEffects.h>

#include <math.h>
#include <string.h>

#include <new>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5media: Play on"


using namespace BCastKit;
using BAppearanceKit::BAccentButton;
using BAppearanceKit::BSummaryListItem;
using BAppearanceKit::BSummaryListView;


static const uint32 kMsgPlay = 'cwPl';
static const uint32 kMsgSelected = 'cwSe';
static const uint32 kMsgFound = 'cwFo';


// Where Go(BMessage*) waits for the answer.
struct SyncAnswer {
	sem_id		done;
	BMessage	message;
};


/*!	A row: this computer, or a device. */
class DeviceRow : public BSummaryListItem {
public:
	DeviceRow()
		:
		BSummaryListItem(B_TRANSLATE("This computer"))
	{
	}

	DeviceRow(const BCastDevice& device)
		:
		BSummaryListItem(device.Name()),
		fDevice(device)
	{
	}

	bool IsComputer() const
	{
		return fDevice.InitCheck() != B_OK;
	}

	const BCastDevice& Device() const
	{
		return fDevice;
	}

	void SetDevice(const BCastDevice& device)
	{
		fDevice = device;
		SetTitle(device.Name());
	}

private:
			BCastDevice			fDevice;
};


class PlayOnWindow : public BWindow {
public:
								PlayOnWindow(const entry_ref& ref,
									const char* currentDevice, BRect parent,
									BInvoker* invoker, SyncAnswer* sync);
	virtual						~PlayOnWindow();

	virtual	void				MessageReceived(BMessage* message);

private:
	static	status_t			_Search(void* window);
			void				_Found(const BMessage& message);
			void				_Describe(DeviceRow* row);
			void				_ShowRow(DeviceRow* row);
			void				_SetIcons();
			void				_Select(DeviceRow* row);
			void				_Update();
			void				_Answer();

			BString				fCurrent;
			BString				fType;
			BInvoker*			fInvoker;
			SyncAnswer*			fSync;
			BMessage			fAnswer;
			BSummaryListView*	fList;
			BCardLayout*		fCards;
			BAccentButton*		fPlay;
			bool				fChosen;
			const DeviceRow*	fSuggested;
};


/*!	A label that lets the glass of the window through, as in the Wi-Fi window
	(WiFiConnectWindow.cpp).
*/
static void
set_glass(BView* view)
{
	view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	view->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	view->SetDrawingMode(B_OP_COPY);
	BAppearanceKit::set_view_glass(view, true);
}


PlayOnWindow::PlayOnWindow(const entry_ref& ref, const char* currentDevice,
	BRect parent, BInvoker* invoker, SyncAnswer* sync)
	:
	BWindow(BRect(0, 0, 379, 283), B_TRANSLATE("Play on"), B_TITLED_WINDOW,
		B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE
			| B_ASYNCHRONOUS_CONTROLS),
	fCurrent(currentDevice),
	fInvoker(invoker),
	fSync(sync),
	fChosen(false),
	fSuggested(NULL)
{
	fAnswer.AddInt32("status", B_CANCELED);
	BAppearanceKit::set_window_glass(this, true);
	if (r5_cast_get_type(ref, &fType) != B_OK) {
		BNode node(&ref);
		char type[B_MIME_TYPE_LENGTH];
		if (BNodeInfo(&node).GetType(type) == B_OK)
			fType = type;
	}

	const float unit = be_plain_font->Size() / 12;
	const char* text = B_TRANSLATE("Choose where to play this film.");
	if (fType.StartsWith("audio/"))
		text = B_TRANSLATE("Choose where to play this song.");
	else if (fType.StartsWith("image/"))
		text = B_TRANSLATE("Choose where to show this picture.");
	BStringView* question = new BStringView("question", text);

	fList = new BSummaryListView("devices");
	fList->SetRowLayout(BAppearanceKit::B_SUMMARY_ONE_LINE);
	fList->SetSelectionMessage(new BMessage(kMsgSelected));
	fList->SetInvocationMessage(new BMessage(kMsgPlay));
	BScrollView* scroller = new BScrollView("devices scroller", fList, 0, false,
		true);

	BStringView* none = new BStringView("none",
		B_TRANSLATE("No devices found"));
	none->SetFont(be_bold_font);
	none->SetAlignment(B_ALIGN_CENTER);
	none->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BTextView* help = new BTextView("help");
	help->SetText(B_TRANSLATE("Turn on the TV, and connect it to the same "
		"network as this computer."));
	help->MakeEditable(false);
	help->MakeSelectable(false);
	help->SetAlignment(B_ALIGN_CENTER);
	help->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	const rgb_color panelText = ui_color(B_PANEL_TEXT_COLOR);
	help->SetFontAndColor(be_plain_font, B_FONT_ALL, &panelText);
	const float lines = 3 * ceilf(be_plain_font->Size() * 1.5f);
	help->SetExplicitMinSize(BSize(100, lines));
	help->SetExplicitMaxSize(BSize(300 * unit, lines));

	BGroupView* empty = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BLayoutBuilder::Group<>(empty)
		.AddGlue()
		.Add(none)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(help, 10)
			.AddGlue()
		.End()
		.AddGlue();

	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(scroller);
	fCards->AddView(empty);
	fCards->SetVisibleItem((int32)0);
	cards->SetExplicitMinSize(BSize(350 * unit, 190 * unit));

	BStringView* searching = new BStringView("searching",
		B_TRANSLATE("Searching" B_UTF8_ELLIPSIS));
	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	fPlay = new BAccentButton("play", B_TRANSLATE("Play"),
		new BMessage(kMsgPlay));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_SMALL_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(question)
		.Add(cards)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.Add(searching)
			.AddGlue()
			.Add(cancel)
			.Add(fPlay)
		.End();
	set_glass(question);
	set_glass(searching);
	set_glass(empty);
	set_glass(none);
	set_glass(help);

	SetDefaultButton(fPlay);
	DeviceRow* computer = new DeviceRow;
	_ShowRow(computer);
	if (fCurrent.IsEmpty())
		_Select(computer);
	_Update();
	fList->MakeFocus(true);

	if (parent.IsValid())
		CenterIn(parent);
	else
		CenterOnScreen();

	// The thread knows the window by its messenger only, so it may outlive it.
	BMessenger* target = new BMessenger(this);
	const thread_id thread = spawn_thread(&_Search, "search devices",
		B_LOW_PRIORITY, target);
	if (thread < 0 || resume_thread(thread) != B_OK) {
		if (thread >= 0)
			kill_thread(thread);
		delete target;
	}
}


PlayOnWindow::~PlayOnWindow()
{
	while (BListItem* item = fList->RemoveItem((int32)0))
		delete item;

	if (fSync != NULL) {
		fSync->message = fAnswer;
		release_sem(fSync->done);
	}
	if (fInvoker != NULL) {
		BMessage message;
		if (fInvoker->Message() != NULL)
			message = *fInvoker->Message();
		message.Append(fAnswer);
		fInvoker->Invoke(&message);
		delete fInvoker;
	}
}


void
PlayOnWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFound:
			_Found(*message);
			break;
		case kMsgSelected:
			// This comes for _Select() too.
			if (fList->ItemAt(fList->CurrentSelection()) != fSuggested)
				fChosen = true;
			_Update();
			break;
		case kMsgPlay:
			_Answer();
			break;
		case B_COLORS_UPDATED:
			BWindow::MessageReceived(message);
			_SetIcons();
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


/*static*/ status_t
PlayOnWindow::_Search(void* _target)
{
	BMessenger* target = (BMessenger*)_target;
	BCastRoster roster;
	bool first = true;
	while (target->IsValid()) {
		// The first answers come soon; a slow device gets more time after that.
		roster.Update(first ? 800000 : 2000000);
		first = false;
		BMessage found(kMsgFound);
		for (int32 i = 0; i < roster.CountDevices(); i++) {
			BMessage device;
			if (roster.DeviceAt(i)->Archive(&device) == B_OK)
				found.AddMessage("device", &device);
		}
		target->SendMessage(&found);
		snooze(1000000);
	}
	delete target;
	return B_OK;
}


void
PlayOnWindow::_Found(const BMessage& message)
{
	BMessage archive;
	for (int32 i = 0; message.FindMessage("device", i, &archive) == B_OK;
			i++, archive.MakeEmpty()) {
		const BCastDevice device(archive);
		if (device.InitCheck() != B_OK)
			continue;
		DeviceRow* row = NULL;
		for (int32 j = 0; j < fList->CountItems() && row == NULL; j++) {
			DeviceRow* item = (DeviceRow*)fList->ItemAt(j);
			if (strcmp(item->Device().ID(), device.ID()) == 0)
				row = item;
		}
		if (row != NULL) {
			row->SetDevice(device);
			_Describe(row);
			_SetIcons();
			fList->Invalidate();
			continue;
		}
		row = new DeviceRow(device);
		_ShowRow(row);
		// The one that plays now, else the first one with a picture.
		if (!fChosen && row->IsEnabled()) {
			const DeviceRow* selected
				= (DeviceRow*)fList->ItemAt(fList->CurrentSelection());
			if (fCurrent == device.ID() || (fCurrent.IsEmpty()
					&& (selected == NULL || selected->IsComputer()))) {
				_Select(row);
			}
		}
	}
	// This computer alone is nothing to choose.
	fCards->SetVisibleItem(fList->CountItems() > 1 || !fCurrent.IsEmpty()
		? (int32)0 : (int32)1);
	_Update();
}


//! The second line of the row of a device, and whether it can be chosen.
void
PlayOnWindow::_Describe(DeviceRow* row)
{
	if (row->IsComputer())
		return;
	const bool display = row->Device().HasDisplay();
	row->SetDetail(display ? row->Device().Model()
		: B_TRANSLATE("Sound only"));
	row->SetEnabled(display || fType.StartsWith("audio/"));
}


/*!	Adds the row, after the rows that are there. The roster is sorted, and what
	comes later goes under it, so no row moves under the mouse.
*/
void
PlayOnWindow::_ShowRow(DeviceRow* row)
{
	_Describe(row);
	fList->AddItem(row);
	_SetIcons();
}


void
PlayOnWindow::_SetIcons()
{
	const rgb_color color = ui_color(B_LIST_ITEM_TEXT_COLOR);
	const float side = fList->IconSize();
	for (int32 i = 0; i < fList->CountItems(); i++) {
		DeviceRow* row = (DeviceRow*)fList->ItemAt(i);
		r5_glyph glyph = R5_GLYPH_COMPUTER;
		if (!row->IsComputer()) {
			glyph = row->Device().HasDisplay() ? R5_GLYPH_TV
				: R5_GLYPH_SPEAKER;
		}
		BBitmap* icon = r5_glyph_bitmap(glyph, side, color);
		row->SetIcon(icon);
		row->SetIconDimmed(!row->IsEnabled());
		delete icon;
	}
}


void
PlayOnWindow::_Select(DeviceRow* row)
{
	fSuggested = row;
	fList->Select(fList->IndexOf(row));
}


void
PlayOnWindow::_Update()
{
	const DeviceRow* row
		= (DeviceRow*)fList->ItemAt(fList->CurrentSelection());
	fPlay->SetEnabled(fCards->VisibleIndex() == 0 && row != NULL
		&& row->IsEnabled());
}


void
PlayOnWindow::_Answer()
{
	const DeviceRow* row
		= (DeviceRow*)fList->ItemAt(fList->CurrentSelection());
	if (!fPlay->IsEnabled() || row == NULL)
		return;
	fAnswer.MakeEmpty();
	fAnswer.AddInt32("status", B_OK);
	if (!row->IsComputer()) {
		BMessage device;
		row->Device().Archive(&device);
		fAnswer.AddMessage("device", &device);
	}
	PostMessage(B_QUIT_REQUESTED);
}


// #pragma mark - BCastRequest


BCastRequest::BCastRequest(const entry_ref& ref, const char* currentDevice)
	:
	fRef(ref),
	fCurrent(currentDevice),
	fThread(-1),
	_reserved()
{
}


BCastRequest::~BCastRequest()
{
	Cancel();
	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
	}
}


status_t
BCastRequest::InitCheck() const
{
	// A kind that no TV plays is no reason to refuse: BCastPlayer::Load() says
	// it, with the name of the TV that was chosen.
	return BEntry(&fRef, true).Exists() ? B_OK : B_ENTRY_NOT_FOUND;
}


status_t
BCastRequest::Go(BMessage* answer)
{
	status_t status = InitCheck();
	if (status == B_OK && fWindow.IsValid())
		status = B_BUSY;
	if (status != B_OK)
		return status;

	SyncAnswer sync;
	sync.done = create_sem(0, "play on");
	if (sync.done < 0)
		return sync.done;
	PlayOnWindow* window = new(std::nothrow) PlayOnWindow(fRef,
		fCurrent.String(), fParent, NULL, &sync);
	if (window == NULL) {
		delete_sem(sync.done);
		return B_NO_MEMORY;
	}
	fWindow = BMessenger(window);
	const thread_id thread = window->Run();
	window->Show();
	while (acquire_sem(sync.done) == B_INTERRUPTED)
		;
	status_t result;
	wait_for_thread(thread, &result);
	delete_sem(sync.done);
	if (answer != NULL)
		*answer = sync.message;
	return sync.message.GetInt32("status", B_ERROR);
}


status_t
BCastRequest::Go(BInvoker* invoker)
{
	// The request takes the invoker in every case, like BAlert::Go().
	status_t status = InitCheck();
	if (status == B_OK && fWindow.IsValid()) {
		// Locked first: the window may close itself at any moment.
		if (fWindow.LockTargetWithTimeout(500000) == B_OK) {
			BLooper* looper = NULL;
			fWindow.Target(&looper);
			BWindow* window = dynamic_cast<BWindow*>(looper);
			if (window != NULL)
				window->Activate();
			if (looper != NULL)
				looper->Unlock();
		}
		status = B_BUSY;
	}
	if (status != B_OK) {
		delete invoker;
		return status;
	}
	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
		fThread = -1;
	}
	PlayOnWindow* window = new(std::nothrow) PlayOnWindow(fRef,
		fCurrent.String(), fParent, invoker, NULL);
	if (window == NULL) {
		delete invoker;
		return B_NO_MEMORY;
	}
	fWindow = BMessenger(window);
	fThread = window->Run();
	window->Show();
	return B_OK;
}


void
BCastRequest::SetParent(BWindow* parent)
{
	fParent = parent != NULL ? parent->Frame() : BRect();
}


void
BCastRequest::Cancel()
{
	fWindow.SendMessage(B_QUIT_REQUESTED);
}
