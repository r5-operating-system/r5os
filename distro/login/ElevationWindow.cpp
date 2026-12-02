/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The administrator prompt (2 Dec 2026). The wording follows the question
 * people know from other systems; the look is the Sign in window
 * (docs/design/login-mockup, SignInLook.h): a header card with the R5
 * pebble and the question, a card with the program, Yes and No.
 */


#include "ElevationWindow.h"

#include "LoginApp.h"
#include "SignInLook.h"
#include "r5_pebble.inc"

#include <AccentButton.h>
#include <Bitmap.h>
#include <Button.h>
#include <Card.h>
#include <Catalog.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MessageFilter.h>
#include <PasswordControl.h>
#include <R5Admin.h>
#include <R5IconView.h>
#include <Screen.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextView.h>
#include <UserCard.h>
#include <UserListItem.h>
#include <WindowEffects.h>

#include <new>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Login: Administrator prompt"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BCard;
using BAppearanceKit::BIconView;
using BAppearanceKit::BPasswordControl;
using BAppearanceKit::BUserCard;
using BAppearanceKit::BUserListItem;


static const uint32 kMsgYes = 'elys';
static const uint32 kMsgNo = 'elno';
static const uint32 kMsgDetails = 'eldt';
static const uint32 kMsgPickCard = 'elpk';
static const uint32 kMsgPickList = 'elpl';

// More administrators than this are a list, as on Sign in.
static const int32 kMaxAdminCards = 3;

// The band over a program from an unknown publisher. Only a warning uses a
// colour of its own (docs/ICONS.md); the system colours have no orange.
static const rgb_color kUnknownColor = { 232, 128, 24, 255 };

static const bigtime_t kFadeIn = 150000;
static const bigtime_t kFadeOut = 100000;


// #pragma mark - input from the real keyboard and mouse only


// Another program may write to this window's port, but it cannot press a
// real key or button. A click is taken only while the real button is down
// over the view; Enter and Space (which answer) only while that key is
// down. Scripting is never taken.
static filter_result
elevation_input_filter(BMessage* message, BHandler** target,
	BMessageFilter* filter)
{
	if (message->HasSpecifiers())
		return B_SKIP_MESSAGE;

	switch (message->what) {
		case B_MOUSE_DOWN:
		{
			BView* view = target != NULL ? dynamic_cast<BView*>(*target) : NULL;
			if (view == NULL || view->Window() == NULL)
				return B_SKIP_MESSAGE;
			BPoint where;
			uint32 buttons = 0;
			view->GetMouse(&where, &buttons, false);
			if (buttons == 0 || !view->Bounds().Contains(where))
				return B_SKIP_MESSAGE;
			// A real click goes to the deepest view under the pointer: the
			// target must be that view or hold it. A program can name any
			// view of the window as target while a real button is down.
			BWindow* window = view->Window();
			BView* hit = window->FindView(
				window->ConvertFromScreen(view->ConvertToScreen(where)));
			while (hit != NULL && hit != view)
				hit = hit->Parent();
			if (hit != view)
				return B_SKIP_MESSAGE;
			break;
		}
		case B_KEY_DOWN:
		case B_UNMAPPED_KEY_DOWN:
		{
			int32 rawChar = message->GetInt32("raw_char", 0);
			if (rawChar != B_ENTER && rawChar != B_SPACE)
				break;
			int32 key = message->GetInt32("key", -1);
			key_info info;
			if (key < 0 || key >= 128 || get_key_info(&info) != B_OK
				|| (info.key_states[key >> 3] & (1 << (7 - (key & 7)))) == 0) {
				return B_SKIP_MESSAGE;
			}
			// A real key goes to the focus view (or the window). A program
			// can see the key down and name the Yes button as target.
			BWindow* window = dynamic_cast<BWindow*>(filter->Looper());
			if (window == NULL || target == NULL
				|| (*target != window && *target != window->CurrentFocus())) {
				return B_SKIP_MESSAGE;
			}
			break;
		}
		default:
			break;
	}
	return B_DISPATCH_MESSAGE;
}


// #pragma mark - the dimmed desktop behind


class CoverView : public BView {
public:
	CoverView(BRect frame, BBitmap* screen)
		:
		BView(frame, "cover", B_FOLLOW_ALL, B_WILL_DRAW),
		fScreen(screen),
		fPicture(NULL)
	{
		SetViewColor(B_TRANSPARENT_COLOR);
		// The picture is made here, on the CPU: darker, and with the GPU
		// also soft (one eighth of the size, stretched back). Without the
		// GPU only darker, which costs little.
		// app_server puts the shown main screen at the picture's top left;
		// only the part this screen covers is used.
		if (fScreen != NULL) {
			fPicture = _Prepare(fScreen, frame.IntegerWidth() + 1,
				frame.IntegerHeight() + 1,
				BAppearanceKit::window_effects_active() ? 8 : 1);
		}
	}

	virtual ~CoverView()
	{
		delete fPicture;
		delete fScreen;
	}

	virtual void Draw(BRect updateRect)
	{
		(void)updateRect;
		BRect bounds = Bounds();
		if (fPicture != NULL) {
			DrawBitmap(fPicture, fPicture->Bounds(), bounds);
			return;
		}
		if (fScreen != NULL) {
			BRect part = fScreen->Bounds() & BRect(0, 0, bounds.Width(),
				bounds.Height());
			DrawBitmap(fScreen, part, bounds);
		}
		else {
			SetHighColor(0, 0, 0);
			FillRect(bounds);
		}
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
		SetHighColor(0, 0, 0, kDim);
		FillRect(bounds);
		SetDrawingMode(B_OP_COPY);
	}

private:
	static const uint8 kDim = 120;

	// Four bytes a pixel, the three colour bytes treated alike, so the
	// byte order does not matter. Another colour space: NULL, and Draw()
	// dims with the app_server instead.
	static BBitmap* _Prepare(const BBitmap* source, int32 maxWidth,
		int32 maxHeight, int32 factor)
	{
		color_space space = source->ColorSpace();
		if (space != B_RGB32 && space != B_RGBA32)
			return NULL;
		int32 width = min_c(source->Bounds().IntegerWidth() + 1, maxWidth);
		int32 height = min_c(source->Bounds().IntegerHeight() + 1,
			maxHeight);
		if (width < factor || height < factor)
			return NULL;
		BBitmap* result = new(std::nothrow) BBitmap(
			BRect(0, 0, width - 1, height - 1), 0, B_RGB32);
		if (result == NULL || result->InitCheck() != B_OK) {
			delete result;
			return NULL;
		}
		const uint8* from = (const uint8*)source->Bits();
		int32 fromRow = source->BytesPerRow();
		uint8* to = (uint8*)result->Bits();
		int32 toRow = result->BytesPerRow();
		const uint32 keep = 255 - kDim;

		if (factor <= 1) {
			for (int32 y = 0; y < height; y++) {
				const uint8* in = from + y * fromRow;
				uint8* out = to + y * toRow;
				for (int32 x = 0; x < width * 4; x += 4) {
					for (int32 c = 0; c < 3; c++)
						out[x + c] = (uint8)(in[x + c] * keep / 255);
					out[x + 3] = 255;
				}
			}
			return result;
		}

		// The average of every factor by factor block.
		int32 smallWidth = width / factor;
		int32 smallHeight = height / factor;
		uint8* small = new(std::nothrow) uint8[smallWidth * smallHeight * 3];
		if (small == NULL) {
			delete result;
			return NULL;
		}
		for (int32 sy = 0; sy < smallHeight; sy++) {
			for (int32 sx = 0; sx < smallWidth; sx++) {
				uint32 sum[3] = { 0, 0, 0 };
				for (int32 y = 0; y < factor; y++) {
					const uint8* in = from + (sy * factor + y) * fromRow
						+ sx * factor * 4;
					for (int32 x = 0; x < factor * 4; x += 4) {
						for (int32 c = 0; c < 3; c++)
							sum[c] += in[x + c];
					}
				}
				uint8* cell = small + (sy * smallWidth + sx) * 3;
				for (int32 c = 0; c < 3; c++)
					cell[c] = (uint8)(sum[c] / (factor * factor) * keep / 255);
			}
		}

		// Stretched back with bilinear filtering (16.16 fixed point).
		for (int32 y = 0; y < height; y++) {
			int32 fy = ((y * 2 + 1) * 65536 / factor - 65536) / 2;
			if (fy < 0)
				fy = 0;
			int32 y0 = fy >> 16;
			int32 y1 = y0 + 1 < smallHeight ? y0 + 1 : smallHeight - 1;
			uint32 wy = fy & 0xffff;
			if (y0 >= smallHeight) {
				y0 = y1 = smallHeight - 1;
				wy = 0;
			}
			uint8* out = to + y * toRow;
			for (int32 x = 0; x < width; x++) {
				int32 fx = ((x * 2 + 1) * 65536 / factor - 65536) / 2;
				if (fx < 0)
					fx = 0;
				int32 x0 = fx >> 16;
				int32 x1 = x0 + 1 < smallWidth ? x0 + 1 : smallWidth - 1;
				uint32 wx = fx & 0xffff;
				if (x0 >= smallWidth) {
					x0 = x1 = smallWidth - 1;
					wx = 0;
				}
				const uint8* p00 = small + (y0 * smallWidth + x0) * 3;
				const uint8* p01 = small + (y0 * smallWidth + x1) * 3;
				const uint8* p10 = small + (y1 * smallWidth + x0) * 3;
				const uint8* p11 = small + (y1 * smallWidth + x1) * 3;
				for (int32 c = 0; c < 3; c++) {
					uint32 top = p00[c] * (65536 - wx) + p01[c] * wx;
					uint32 bottom = p10[c] * (65536 - wx) + p11[c] * wx;
					uint64 value = (uint64)top * (65536 - wy)
						+ (uint64)bottom * wy;
					out[x * 4 + c] = (uint8)(value >> 32);
				}
				out[x * 4 + 3] = 255;
			}
		}
		delete[] small;
		return result;
	}

	BBitmap*	fScreen;
	BBitmap*	fPicture;
};


class ElevationCover : public BWindow {
public:
	ElevationCover(BRect frame, BBitmap* screen)
		:
		BWindow(frame, "Administrator cover", B_NO_BORDER_WINDOW_LOOK,
			B_FLOATING_ALL_WINDOW_FEEL,
			B_NOT_MOVABLE | B_NOT_CLOSABLE | B_NOT_ZOOMABLE
				| B_NOT_MINIMIZABLE | B_NOT_RESIZABLE
				| B_ASYNCHRONOUS_CONTROLS,
			B_ALL_WORKSPACES)
	{
		AddChild(new CoverView(Bounds(), screen));
		AddCommonFilter(new BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE,
			elevation_input_filter));
		BAppearanceKit::set_window_transition(this,
			BAppearanceKit::B_SLIDE_NONE, 0, kFadeIn, kFadeOut);
	}

	virtual bool QuitRequested()
	{
		return false;
	}

	virtual void ScreenChanged(BRect frame, color_space mode)
	{
		BWindow::ScreenChanged(frame, mode);
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
	}
};


// #pragma mark - helpers


// Text that wraps to the width of the card; not editable, so it reports
// its height for a width (BTextView::GetHeightForWidth()).
static BTextView*
make_wrapped(const char* name, const char* text, const BFont& font)
{
	BTextView* view = new BTextView(name);
	view->SetText(text);
	view->MakeEditable(false);
	view->MakeSelectable(false);
	view->SetWordWrap(true);
	view->SetStylable(false);
	view->SetInsets(0, 0, 0, 0);
	view->SetFontAndColor(&font);
	view->SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	view->SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	view->SetExplicitMinSize(BSize(px(200), B_SIZE_UNSET));
	return view;
}


class BandView : public BView {
public:
	BandView()
		:
		BView("unknown band", B_WILL_DRAW)
	{
		SetViewColor(kUnknownColor);
		SetExplicitMinSize(BSize(B_SIZE_UNSET, px_side(6) - 1));
		SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, px_side(6) - 1));
	}
};


// #pragma mark - ElevationWindow


ElevationWindow::ElevationWindow(const BMessage& info, BBitmap* screen)
	:
	BWindow(BRect(0, 0, 400, 240), B_TRANSLATE("Administrator"),
		B_TITLED_WINDOW_LOOK, B_MODAL_ALL_WINDOW_FEEL,
		B_NOT_CLOSABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE | B_NOT_MOVABLE
			| B_NOT_RESIZABLE
			| B_ASYNCHRONOUS_CONTROLS,
		B_ALL_WORKSPACES),
	fCover(NULL),
	fTicket(info.GetInt32("ticket", -1)),
	fNeedsPassword(!info.GetBool("administrator", false)),
	fVerified(info.GetBool("verified", false)),
	fMainLayout(NULL),
	fDetails(NULL),
	fDetailsShown(false),
	fDetailsButton(NULL),
	fCards(NULL),
	fList(NULL),
	fPassword(NULL),
	fFeedback(NULL),
	fFeedbackIsError(false),
	fYes(NULL),
	fNo(NULL),
	fCardAvatar(NULL),
	fListAvatar(NULL)
{
	BScreen screenInfo;
	fCover = new ElevationCover(screenInfo.Frame(), screen);

	const color_which document = B_DOCUMENT_BACKGROUND_COLOR;
	const char* path = info.GetString("path", "");
	const char* program = info.GetString("program", "");

	// Header card: the pebble and the question.
	BCard* header = new BCard("header", BAppearanceKit::B_CARD_DOCUMENT,
		B_HORIZONTAL);
	BBitmap* pebble = r5_vector_icon_bitmap(kR5Pebble, sizeof(kR5Pebble),
		px_side(44));
	BIconView* logo = new BIconView("logo", pebble);
	delete pebble;
	BTextView* question = make_wrapped("question", fVerified
		? B_TRANSLATE("Do you want to allow this app to make changes to "
			"your computer?")
		: B_TRANSLATE("Do you want to allow this app from an unknown "
			"publisher to make changes to your computer?"),
		font_px(be_bold_font, 15));
	BGroupLayout* headerLayout = (BGroupLayout*)header->GetLayout();
	headerLayout->SetSpacing(px(14));
	BLayoutBuilder::Group<>(headerLayout)
		.SetInsets(px(16), px(14), px(16), px(14))
		.Add(logo)
		.Add(question);

	// The program card: its icon, its name and who made it.
	BCard* programCard = new BCard("program", BAppearanceKit::B_CARD_DOCUMENT,
		B_VERTICAL);
	BBitmap* icon = path[0] != '\0'
		? r5_file_icon_bitmap(path, px_side(40)) : NULL;
	BIconView* iconView = new BIconView("icon", icon);
	delete icon;
	BStringView* name = make_label("name", program, font_px(be_bold_font, 13),
		document);
	BString publisher;
	if (fVerified) {
		publisher = B_TRANSLATE("Verified publisher: %publisher%");
		publisher.ReplaceFirst("%publisher%", info.GetString("publisher", ""));
	} else
		publisher = B_TRANSLATE("Publisher: Unknown");
	BStringView* publisherView = make_label("publisher", publisher.String(),
		font_px(be_plain_font, 12), document);
	BGroupView* programText = new BGroupView(B_VERTICAL, px(2));
	programText->SetViewUIColor(document);
	BLayoutBuilder::Group<>(programText)
		.Add(name)
		.Add(publisherView);
	if (!fVerified) {
		programText->GetLayout()->AddView(make_label("origin",
			B_TRANSLATE("File origin: Hard drive on this computer"),
			font_px(be_plain_font, 12), document));
	}

	fDetailsButton = new BButton("details", B_TRANSLATE("Show more details"),
		login_local_message(kMsgDetails));
	fDetailsButton->SetFlat(true);

	BGroupLayout* programLayout = (BGroupLayout*)programCard->GetLayout();
	programLayout->SetSpacing(px(8));
	BLayoutBuilder::Group<>(programLayout)
		.SetInsets(px(16), px(14), px(16), px(10))
		.AddGroup(B_HORIZONTAL, px(12))
			.Add(iconView)
			.Add(programText)
			.AddGlue()
		.End()
		.AddGroup(B_HORIZONTAL, 0)
			.Add(fDetailsButton)
			.AddGlue()
		.End();

	// The details, shown on request: where the program is, what it wants
	// to do in its own words, and its package.
	BCard* details = new BCard("details", BAppearanceKit::B_CARD_DOCUMENT,
		B_VERTICAL);
	BString detailText;
	detailText << B_TRANSLATE("Program location:") << "\n" << path;
	const char* reason = info.GetString("reason", "");
	if (reason[0] != '\0')
		detailText << "\n\n" << B_TRANSLATE("Wants to:") << "\n" << reason;
	const char* package = info.GetString("package", "");
	if (package[0] != '\0')
		detailText << "\n\n" << B_TRANSLATE("Package:") << "\n" << package;
	BLayoutBuilder::Group<>((BGroupLayout*)details->GetLayout())
		.SetInsets(px(16), px(12), px(16), px(12))
		.Add(make_wrapped("detailText", detailText.String(),
			font_px(be_plain_font, 12)));
	fDetails = details;

	// Yes and No. The safe answer is the main one for an unknown program.
	BMessage* yes = login_local_message(kMsgYes);
	BMessage* no = login_local_message(kMsgNo);
	if (fVerified) {
		fYes = new BAccentButton("yes", B_TRANSLATE("Yes"), yes);
		fNo = new BButton("no", B_TRANSLATE("No"), no);
	} else {
		fYes = new BButton("yes", B_TRANSLATE("Yes"), yes);
		fNo = new BAccentButton("no", B_TRANSLATE("No"), no);
	}
	BSize buttonSize(B_SIZE_UNLIMITED, px_side(32) - 1);
	fYes->SetExplicitMaxSize(buttonSize);
	fNo->SetExplicitMaxSize(buttonSize);

	BGroupView* content = new BGroupView(B_VERTICAL, px(14));
	content->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	float width = px_side(440) - 2;
	content->SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
	content->SetExplicitMaxSize(BSize(width, B_SIZE_UNSET));
	fMainLayout = content->GroupLayout();
	BLayoutBuilder::Group<>(fMainLayout)
		.SetInsets(px(16), px(16), px(16), px(16))
		.Add(header)
		.Add(programCard);

	// A standard account picks an administrator and types that password.
	if (fNeedsPassword) {
		BCard* form = new BCard("form", BAppearanceKit::B_CARD_DOCUMENT,
			B_VERTICAL);
		BGroupLayout* formLayout = (BGroupLayout*)form->GetLayout();
		formLayout->SetSpacing(px(10));
		formLayout->SetInsets(px(16), px(14), px(16), px(14));
		formLayout->AddView(make_wrapped("hint",
			B_TRANSLATE("To continue, enter an administrator password."),
			font_px(be_plain_font, 12.5f)));

		type_code type;
		int32 count = 0;
		info.GetInfo("admin login", &type, &count);
		if (count <= kMaxAdminCards) {
			fCardAvatar = person_icon(r5_avatar_icon_side(px_side(38)));
			BGridView* cards = new BGridView(px(8), px(8));
			cards->SetViewUIColor(document);
			BGridLayout* grid = cards->GridLayout();
			for (int32 i = 0; i < count; i++) {
				const char* login = info.GetString("admin login", i, "");
				BMessage* pick = login_local_message(kMsgPickCard);
				pick->AddString("login", login);
				BUserCard* card = new BUserCard(login, login,
					info.GetString("admin name", i, login),
					B_TRANSLATE("Administrator"), fCardAvatar, pick);
				grid->AddView(card, i % 2, i / 2);
			}
			fCards = cards;
			formLayout->AddView(cards);
		} else {
			fListAvatar = person_icon(r5_avatar_icon_side(px_side(32)));
			fList = new BListView("admins");
			for (int32 i = 0; i < count; i++) {
				const char* login = info.GetString("admin login", i, "");
				fList->AddItem(new BUserListItem(login,
					info.GetString("admin name", i, login),
					B_TRANSLATE("Administrator"), fListAvatar));
			}
			fList->SetSelectionMessage(login_local_message(kMsgPickList));
			BScrollView* scroll = new BScrollView("adminScroll", fList, 0,
				false, true);
			scroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, px(120)));
			scroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, px(148)));
			formLayout->AddView(scroll);
		}

		fPassword = new BPasswordControl("password", "", "",
			login_local_message(kMsgYes));
		fPassword->SetPlaceholder(B_TRANSLATE("Enter password"));
		formLayout->AddView(fPassword);
		fFeedback = make_label("feedback", "", font_px(be_plain_font, 12.5f),
			document);
		fFeedback->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		formLayout->AddView(fFeedback);
		fMainLayout->AddView(form);

		if (count > 0)
			fPicked = info.GetString("admin login", 0, "");
	}

	BLayoutBuilder::Group<>(fMainLayout)
		.AddGroup(B_HORIZONTAL, px(8))
			.Add(fYes)
			.Add(fNo)
		.End();

	BGroupLayout* windowLayout = new BGroupLayout(B_VERTICAL, 0);
	SetLayout(windowLayout);
	if (!fVerified)
		windowLayout->AddView(new BandView());
	windowLayout->AddView(content);

	AddCommonFilter(new BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE,
		elevation_input_filter));
	BAppearanceKit::set_window_transition(this, BAppearanceKit::B_SLIDE_NONE,
		0, kFadeIn, kFadeOut);

	SetDefaultButton(fVerified ? fYes : fNo);
	if (fPicked.Length() > 0)
		_Pick(fPicked.String());
	_FitToContent();
	CenterOnScreen();
}


ElevationWindow::~ElevationWindow()
{
	if (fCover != NULL && fCover->Lock())
		fCover->Quit();
	fCover = NULL;
	// Hidden details are not in the window.
	if (!fDetailsShown)
		delete fDetails;
	delete fCardAvatar;
	delete fListAvatar;
}


// The width is fixed; the wrapped question and the details can need more
// height than ResizeToPreferred() gives (BLayout::GetHeightForWidth()).
void
ElevationWindow::_FitToContent()
{
	// An earlier fit pinned the size; the details may have gone since.
	SetSizeLimits(0, 32768, 0, 32768);
	ResizeToPreferred();
	BLayout* layout = GetLayout();
	if (layout != NULL && layout->HasHeightForWidth()) {
		float minHeight;
		float maxHeight;
		float preferredHeight;
		layout->GetHeightForWidth(Bounds().Width(), &minHeight, &maxHeight,
			&preferredHeight);
		if (preferredHeight > Bounds().Height())
			ResizeTo(Bounds().Width(), preferredHeight);
	}

	// A wrapped question inside a card does not always report its height:
	// lay out, and grow until the buttons and the margin under them fit.
	Layout(true);
	float left, top, right, bottom;
	fMainLayout->GetInsets(&left, &top, &right, &bottom);
	BRect buttons = fYes->ConvertToScreen(fYes->Bounds());
	float needed = buttons.bottom - Frame().top + bottom;
	if (needed > Bounds().Height()) {
		float width = Bounds().Width();
		SetSizeLimits(width, width, needed, needed);
		ResizeTo(width, needed);
	}
}


void
ElevationWindow::Show()
{
	if (fCover != NULL && fCover->IsHidden())
		fCover->Show();
	BWindow::Show();
	if (!Lock())
		return;
	_ApplyColors();
	if (fPassword != NULL)
		fPassword->MakeFocus(true);
	else
		(fVerified ? fYes : fNo)->MakeFocus(true);
	Unlock();
}


bool
ElevationWindow::QuitRequested()
{
	// Only Login closes the question, when it has the answer.
	return false;
}


void
ElevationWindow::ScreenChanged(BRect frame, color_space mode)
{
	BWindow::ScreenChanged(frame, mode);
	CenterOnScreen();
}


void
ElevationWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgYes:
		case kMsgNo:
		case kMsgDetails:
		case kMsgPickCard:
		case kMsgPickList:
			// Made by this window's own controls only.
			if (!r5_admin_is_local(message))
				return;
			break;
		default:
			break;
	}

	switch (message->what) {
		case kMsgYes:
			_Answer(true);
			break;
		case kMsgNo:
			_Answer(false);
			break;
		case kMsgDetails:
			_ToggleDetails();
			break;
		case kMsgPickCard:
			_Pick(message->GetString("login", ""));
			break;
		case kMsgPickList:
		{
			BUserListItem* item = fList != NULL
				? dynamic_cast<BUserListItem*>(
					fList->ItemAt(fList->CurrentSelection()))
				: NULL;
			if (item != NULL)
				_Pick(item->Login());
			break;
		}
		case kLoginBad:
		{
			// From Login (the password was not right).
			if (!r5_admin_is_local(message))
				break;
			const char* text = message->GetString("text",
				B_TRANSLATE("That password is not right."));
			if (fPassword != NULL) {
				fPassword->SetText("");
				fPassword->SetEnabled(true);
				fPassword->MakeFocus(true);
			}
			fYes->SetEnabled(true);
			fNo->SetEnabled(true);
			_SetFeedback(text, true);
			break;
		}
		case B_COLORS_UPDATED:
			_ApplyColors();
			BWindow::MessageReceived(message);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
ElevationWindow::_Answer(bool allowed)
{
	BMessage* answer = login_local_message(kElevationAnswer);
	answer->AddInt32("ticket", fTicket);
	answer->AddBool("allowed", allowed);
	if (allowed && fNeedsPassword) {
		if (fPicked.Length() == 0 || fPassword == NULL) {
			delete answer;
			return;
		}
		answer->AddString("name", fPicked);
		answer->AddString("password", fPassword->Text());
		fPassword->SetText("");
		fPassword->SetEnabled(false);
		_SetFeedback(B_TRANSLATE("Checking\xe2\x80\xa6"), false);
	}
	fYes->SetEnabled(false);
	fNo->SetEnabled(false);
	be_app->PostMessage(answer);
	// The copy in the queue is Login's; wipe this one.
	answer->MakeEmpty();
	delete answer;
}


void
ElevationWindow::_ToggleDetails()
{
	fDetailsShown = !fDetailsShown;
	if (fDetailsShown) {
		// Under the program card.
		fMainLayout->AddView(2, fDetails);
		fDetailsButton->SetLabel(B_TRANSLATE("Hide details"));
	} else {
		fDetails->RemoveSelf();
		fDetailsButton->SetLabel(B_TRANSLATE("Show more details"));
	}
	_FitToContent();
	CenterOnScreen();
	_ApplyColors();
}


void
ElevationWindow::_Pick(const char* login)
{
	if (login == NULL || login[0] == '\0')
		return;
	fPicked = login;
	if (fCards != NULL) {
		for (int32 i = 0; i < fCards->CountChildren(); i++) {
			BUserCard* card = dynamic_cast<BUserCard*>(fCards->ChildAt(i));
			if (card != NULL)
				card->SetSelected(strcmp(card->Login(), login) == 0);
		}
	}
	if (fList != NULL && fList->CurrentSelection() < 0) {
		for (int32 i = 0; i < fList->CountItems(); i++) {
			BUserListItem* item = dynamic_cast<BUserListItem*>(
				fList->ItemAt(i));
			if (item != NULL && strcmp(item->Login(), login) == 0) {
				fList->Select(i);
				break;
			}
		}
	}
	if (fPassword != NULL)
		fPassword->MakeFocus(true);
}


void
ElevationWindow::_SetFeedback(const char* text, bool error)
{
	if (fFeedback == NULL)
		return;
	fFeedbackIsError = error;
	BFont font = font_px(error ? be_bold_font : be_plain_font, 12.5f);
	fFeedback->SetFont(&font);
	fFeedback->SetText(text);
	_ApplyColors();
}


void
ElevationWindow::_ApplyColors()
{
	rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color soft = mix_color(text, document, 125);
	if (fFeedback != NULL) {
		if (fFeedbackIsError)
			fFeedback->SetHighUIColor(B_FAILURE_COLOR);
		else
			fFeedback->SetHighColor(soft);
	}
	// BTextView keeps the colour of its text: set it again after a theme
	// change.
	const char* names[] = { "question", "detailText", "hint" };
	for (const char* viewName : names) {
		BTextView* view = dynamic_cast<BTextView*>(FindView(viewName));
		if (view == NULL)
			continue;
		BFont font;
		view->GetFontAndColor(0, &font);
		view->SetFontAndColor(&font, B_FONT_ALL, &text);
		view->SetViewColor(document);
		view->SetLowColor(document);
		view->Invalidate();
	}
	const char* labels[] = { "name", "publisher", "origin" };
	for (const char* viewName : labels) {
		BStringView* view = dynamic_cast<BStringView*>(FindView(viewName));
		if (view != NULL)
			view->SetHighColor(strcmp(viewName, "name") == 0 ? text : soft);
	}
}
