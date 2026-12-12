/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PasswordControl.h"

#include "CardDrawing.h"
#include "FieldFrame.h"

#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <R5Icons.h>
#include <R5Security.h>
#include <String.h>
#include <TextView.h>
#include <Window.h>

#include <ctype.h>
#include <math.h>
#include <string.h>
#include <new>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5ui: Password control"


namespace BAppearanceKit {


static float
unit()
{
	// One mockup pixel. The mockup is drawn for a 12 point system font.
	return be_plain_font->Size() / 12.0f;
}


// The field text is one step larger than body text, as in the mockup
// (14 on 12).
static BFont
field_font()
{
	BFont font(be_plain_font);
	font.SetSize(floorf(be_plain_font->Size() * 14.0f / 12.0f + 0.5f));
	return font;
}


// The edge of the blue focus ring around the field.
static float
ring_width()
{
	return floorf(2.0f * unit() + 0.5f);
}


// Inner text view to handle Enter and navigation
class PasswordTextView : public BTextView {
public:
	PasswordTextView(BRect frame, const char* name, BPasswordControl* parent)
		:
		BTextView(frame, name, frame.OffsetToCopy(B_ORIGIN),
			B_FOLLOW_NONE, B_WILL_DRAW | B_NAVIGABLE),
		fParent(parent)
	{
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		SetLowUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		rgb_color tc = ui_color(B_DOCUMENT_TEXT_COLOR);
		BFont font = field_font();
		SetFontAndColor(&font, B_FONT_ALL, &tc);
		SetWordWrap(false);
		HideTyping(true);
		MakeResizable(true);
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (numBytes == 1 && bytes[0] == B_ENTER) {
			if (fParent != NULL) {
				BMessage* msg = fParent->Message();
				if (msg != NULL)
					fParent->Invoke();
				else if (Window() != NULL && Window()->DefaultButton() != NULL)
					Window()->DefaultButton()->Invoke();
			}
			return;
		}
		if (numBytes == 1 && bytes[0] == B_TAB) {
			// Tab moves to the next field, as in BTextControl; a password
			// never holds a tab (QEMU, 24 Nov 2026).
			BView::KeyDown(bytes, numBytes);
			return;
		}
		BTextView::KeyDown(bytes, numBytes);
	}

	virtual void Draw(BRect updateRect)
	{
		BTextView::Draw(updateRect);
		if (TextLength() > 0 || fParent == NULL)
			return;
		const char* placeholder = fParent->Placeholder();
		if (placeholder == NULL || placeholder[0] == '\0')
			return;

		BFont font = field_font();
		font_height height;
		font.GetHeight(&height);
		BRect text = TextRect();
		PushState();
		SetFont(&font);
		SetDrawingMode(B_OP_OVER);
		SetHighColor(mix_color(ui_color(B_DOCUMENT_TEXT_COLOR),
			ui_color(B_DOCUMENT_BACKGROUND_COLOR), 120));
		DrawString(placeholder, BPoint(text.left + 1,
			text.top + height.ascent));
		PopState();
	}

	virtual void InsertText(const char* text, int32 length, int32 offset,
		const text_run_array* runs)
	{
		BTextView::InsertText(text, length, offset, runs);
		Invalidate();
		_Modified();
	}

	virtual void DeleteText(int32 fromOffset, int32 toOffset)
	{
		BTextView::DeleteText(fromOffset, toOffset);
		Invalidate();
		_Modified();
	}

	virtual void MakeFocus(bool focus = true)
	{
		BTextView::MakeFocus(focus);
		if (fParent != NULL)
			fParent->Invalidate();
	}

private:
	void _Modified()
	{
		if (fParent == NULL || fParent->Window() == NULL)
			return;
		BMessage* message = fParent->ModificationMessage();
		if (message != NULL)
			fParent->Invoke(message);
	}

	BPasswordControl* fParent;
};


struct BPasswordControl::Data {
	PasswordTextView*	textView;
	bool				revealed;
	bool				invalid;
	BString				placeholder;
	BMessage*			modification;
	bool				showsReveal;

	Data()
		:
		textView(NULL),
		revealed(false),
		invalid(false),
		modification(NULL),
		showsReveal(true)
	{
	}

	~Data()
	{
		delete modification;
	}
};


static const char* kPasswordControlClassName = "BAppearanceKit::BPasswordControl";


BPasswordControl::BPasswordControl(const char* name, const char* label,
	const char* text, BMessage* message)
	:
	BControl(name, label, message, B_WILL_DRAW | B_FRAME_EVENTS
		| B_SUPPORTS_LAYOUT | B_FULL_UPDATE_ON_RESIZE
		| B_TRANSPARENT_BACKGROUND),
	fData(new(std::nothrow) Data)
{
	SetViewColor(B_TRANSPARENT_COLOR);

	BRect dummy(0, 0, 100, 20);
	fData->textView = new PasswordTextView(dummy, "password_tv", this);
	if (text != NULL)
		fData->textView->SetText(text);
	AddChild(fData->textView);
}


BPasswordControl::BPasswordControl(BMessage* archive)
	:
	BControl(archive),
	fData(new(std::nothrow) Data)
{
	SetViewColor(B_TRANSPARENT_COLOR);

	BRect dummy(0, 0, 100, 20);
	fData->textView = new PasswordTextView(dummy, "password_tv", this);
	AddChild(fData->textView);

	if (fData == NULL || fData->textView == NULL)
		return;

	// The password is never taken from an archive.
	if (archive != NULL)
		archive->FindBool("r5:revealed", &fData->revealed);
	if (archive != NULL) {
		const char* placeholder = NULL;
		if (archive->FindString("r5:placeholder", &placeholder) == B_OK)
			fData->placeholder = placeholder;
	}
	fData->textView->HideTyping(!fData->revealed);
}


BPasswordControl::~BPasswordControl()
{
	delete fData;
}


BArchivable*
BPasswordControl::Instantiate(BMessage* archive)
{
	if (validate_instantiation(archive, kPasswordControlClassName))
		return new(std::nothrow) BPasswordControl(archive);
	return NULL;
}


status_t
BPasswordControl::Archive(BMessage* archive, bool deep) const
{
	// deep would archive the text view, and that view stores its text.
	(void)deep;
	status_t status = BControl::Archive(archive, false);
	if (status != B_OK || fData == NULL)
		return status;

	if (archive->ReplaceString("class", kPasswordControlClassName) != B_OK)
		status = archive->AddString("class", kPasswordControlClassName);
	if (status == B_OK)
		status = archive->AddBool("r5:revealed", fData->revealed);
	if (status == B_OK && fData->placeholder.Length() > 0)
		status = archive->AddString("r5:placeholder", fData->placeholder);

	return status;
}


const char*
BPasswordControl::Text() const
{
	return (fData != NULL && fData->textView != NULL) ?
		fData->textView->Text() : "";
}


void
BPasswordControl::SetText(const char* text)
{
	if (fData != NULL && fData->textView != NULL) {
		fData->textView->SetText(text);
		fData->textView->SelectAll();
	}
}


BTextView*
BPasswordControl::TextView() const
{
	return fData != NULL ? fData->textView : NULL;
}


bool
BPasswordControl::IsPasswordRevealed() const
{
	return fData != NULL && fData->revealed;
}


void
BPasswordControl::SetPasswordRevealed(bool revealed)
{
	if (fData == NULL || fData->revealed == revealed)
		return;

	fData->revealed = revealed;
	if (fData->textView != NULL) {
		// HideTyping(true) deletes the text, and HideTyping(false) does not
		// redraw it, so the text is put back after the switch. The copy is
		// a BSecureBuffer, wiped when it goes (issue #5043); the text view
		// wipes its own buffer once it has hidden typing (libbe).
		BTextView* view = fData->textView;
		int32 length = view->TextLength();
		BSecurityKit::BSecureBuffer text;
		if (text.SetTo(view->Text(), (size_t)length + 1) != B_OK) {
			fData->revealed = !revealed;
			return;
		}
		int32 start;
		int32 end;
		view->GetSelection(&start, &end);
		view->HideTyping(!revealed);
		view->SetText(reinterpret_cast<const char*>(text.Data()), length);
		view->Select(start, end);
	}

	Invalidate(_EyeButtonRect());
}


void
BPasswordControl::SetPlaceholder(const char* text)
{
	if (fData == NULL)
		return;
	fData->placeholder = text;
	if (fData->textView != NULL)
		fData->textView->Invalidate();
}


const char*
BPasswordControl::Placeholder() const
{
	return fData != NULL ? fData->placeholder.String() : NULL;
}


void
BPasswordControl::SetInvalid(bool invalid)
{
	if (fData == NULL || fData->invalid == invalid)
		return;
	fData->invalid = invalid;
	Invalidate();
}


bool
BPasswordControl::IsInvalid() const
{
	return fData != NULL && fData->invalid;
}


void
BPasswordControl::SetModificationMessage(BMessage* message)
{
	if (fData == NULL) {
		delete message;
		return;
	}
	delete fData->modification;
	fData->modification = message;
}


BMessage*
BPasswordControl::ModificationMessage() const
{
	return fData != NULL ? fData->modification : NULL;
}


void
BPasswordControl::SetShowsRevealButton(bool shows)
{
	if (fData == NULL || fData->showsReveal == shows)
		return;
	fData->showsReveal = shows;
	if (!shows)
		SetPasswordRevealed(false);
	_LayoutChildren();
	Invalidate();
}


bool
BPasswordControl::ShowsRevealButton() const
{
	return fData == NULL || fData->showsReveal;
}


/*!	Where the rect the control look draws the frame in sits inside the
	bounds: the same as BTextField::GetFrameInsets(), because both fields
	draw their frame with draw_field_frame(). Added 12 Dec 2026 (#5321).
*/
void
BPasswordControl::GetFrameInsets(float* _left, float* _top, float* _right,
	float* _bottom) const
{
	float inset = field_frame_inset();
	if (_left != NULL)
		*_left = inset;
	if (_top != NULL)
		*_top = inset;
	if (_right != NULL)
		*_right = inset;
	if (_bottom != NULL)
		*_bottom = inset;
}


void
BPasswordControl::AttachedToWindow()
{
	BControl::AttachedToWindow();
	_LayoutChildren();
}


void
BPasswordControl::FrameResized(float newWidth, float newHeight)
{
	(void)newWidth;
	(void)newHeight;
	BControl::FrameResized(newWidth, newHeight);
	_LayoutChildren();
}


void
BPasswordControl::WindowActivated(bool active)
{
	BControl::WindowActivated(active);
	Invalidate();
}


void
BPasswordControl::MakeFocus(bool focus)
{
	if (fData != NULL && fData->textView != NULL)
		fData->textView->MakeFocus(focus);
	else
		BControl::MakeFocus(focus);
}


void
BPasswordControl::SetEnabled(bool enabled)
{
	BControl::SetEnabled(enabled);
	if (fData != NULL && fData->textView != NULL)
		fData->textView->MakeEditable(enabled);
	Invalidate();
}


BRect
BPasswordControl::_EyeButtonRect() const
{
	BRect bounds = Bounds();
	if (bounds.Width() <= 0 || bounds.Height() <= 0
		|| (fData != NULL && !fData->showsReveal)) {
		return BRect();
	}
	float u = unit();
	float btnSize = floorf(26.0f * u);
	float pad = ring_width() + 6.0f * u;

	return BRect(bounds.right - btnSize - pad,
		bounds.top + (bounds.Height() - btnSize) / 2.0f,
		bounds.right - pad,
		bounds.top + (bounds.Height() - btnSize) / 2.0f + btnSize);
}


void
BPasswordControl::_LayoutChildren()
{
	if (fData == NULL || fData->textView == NULL)
		return;

	BRect bounds = Bounds();
	if (bounds.Width() <= 0 || bounds.Height() <= 0)
		return;
	float u = unit();
	BRect eye = _EyeButtonRect();

	// Inset text view so text doesn't overlap the eye icon
	float leftPad = ring_width() + 10.0f * u;
	float rightPad = eye.IsValid() ? (bounds.right - eye.left) + 4.0f * u
		: leftPad;

	font_height fh;
	BFont font = field_font();
	font.GetHeight(&fh);
	float textHeight = fh.ascent + fh.descent + fh.leading;

	float topPad = (bounds.Height() - textHeight) / 2.0f;
	BRect textRect(leftPad, topPad, bounds.Width() - rightPad, topPad + textHeight);

	fData->textView->MoveTo(textRect.LeftTop());
	fData->textView->ResizeTo(textRect.Width(), textRect.Height());

	BRect textBounds(0, 0, textRect.Width(), textRect.Height());
	fData->textView->SetTextRect(textBounds);
}


void
BPasswordControl::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	if (bounds.Width() <= 0 || bounds.Height() <= 0)
		return;
	bool hasFocus = fData != NULL && fData->textView != NULL
		&& fData->textView->IsFocus() && Window() != NULL
		&& Window()->IsActive();
	bool invalid = fData != NULL && fData->invalid;
	uint32 flags = 0;
	if (!IsEnabled())
		flags |= BControlLook::B_DISABLED;
	if (hasFocus)
		flags |= BControlLook::B_FOCUSED;
	if (invalid)
		flags |= BControlLook::B_INVALID;
	draw_field_frame(this, bounds, flags);

	_DrawEyeButton();
}


void
BPasswordControl::_DrawEyeButton()
{
	BRect eye = _EyeButtonRect();
	if (!eye.IsValid())
		return;

	// The open eye means "show the password", as in the mockup. Once
	// the password is shown, the crossed-out eye hides it again.
	float side = floorf(18.0f * unit());
	BRect glyph(0, 0, side, side);
	glyph.OffsetTo(floorf(eye.left + (eye.Width() - side) / 2),
		floorf(eye.top + (eye.Height() - side) / 2));
	bool revealed = fData != NULL && fData->revealed;
	rgb_color color = mix_color(ui_color(B_DOCUMENT_TEXT_COLOR),
		ui_color(B_DOCUMENT_BACKGROUND_COLOR), 120);
	r5_glyph_draw(this, revealed ? R5_GLYPH_EYE_OFF : R5_GLYPH_EYE, glyph,
		color);
}


void
BPasswordControl::MouseDown(BPoint where)
{
	if (_EyeButtonRect().Contains(where)) {
		SetPasswordRevealed(!IsPasswordRevealed());
		return;
	}

	if (fData != NULL && fData->textView != NULL)
		fData->textView->MakeFocus(true);

	BControl::MouseDown(where);
}


void
BPasswordControl::MessageReceived(BMessage* message)
{
	BControl::MessageReceived(message);
}


void
BPasswordControl::GetPreferredSize(float* width, float* height)
{
	float u = unit();
	if (width != NULL)
		*width = 240.0f * u;
	if (height != NULL)
		*height = floorf(38.0f * u) + 2 * ring_width() - 1;
}


// The explicit sizes win, as in every Haiku view (BLayoutUtils::
// ComposeSize()), so a form can give the field the height of a compact
// BTextField beside it (installer review, 7 Dec 2026).
BSize
BPasswordControl::MinSize()
{
	float u = unit();
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(140.0f * u, floorf(38.0f * u) + 2 * ring_width() - 1));
}


BSize
BPasswordControl::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, MinSize().height));
}


BSize
BPasswordControl::PreferredSize()
{
	float w, h;
	GetPreferredSize(&w, &h);
	BSize size = BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(w, h));
	// Never taller than an explicit maximum.
	if (size.height > MaxSize().height)
		size.height = MaxSize().height;
	return size;
}


void
BPasswordControl::_ReservedPasswordControl1()
{
}


void
BPasswordControl::_ReservedPasswordControl2()
{
}


void
BPasswordControl::_ReservedPasswordControl3()
{
}


void
BPasswordControl::_ReservedPasswordControl4()
{
}


//	#pragma mark - BPasswordStrengthBar


BPasswordStrengthBar::BPasswordStrengthBar(const char* name)
	:
	BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fStrength(0)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	float height = floorf(4 * unit() + 0.5f);
	SetExplicitMinSize(BSize(floorf(80 * unit()), height));
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, height));
}


BPasswordStrengthBar::~BPasswordStrengthBar()
{
}


void
BPasswordStrengthBar::SetStrength(int32 strength)
{
	if (strength < 0)
		strength = 0;
	if (strength > 4)
		strength = 4;
	if (strength == fStrength)
		return;
	fStrength = strength;
	Invalidate();
}


int32
BPasswordStrengthBar::Strength() const
{
	return fStrength;
}


/* static */ int32
BPasswordStrengthBar::StrengthOf(const char* password)
{
	if (password == NULL || password[0] == '\0')
		return 0;
	int32 length = strlen(password);
	bool lower = false;
	bool upper = false;
	bool digit = false;
	bool other = false;
	for (const char* c = password; *c != '\0'; c++) {
		unsigned char ch = (unsigned char)*c;
		if (islower(ch))
			lower = true;
		else if (isupper(ch))
			upper = true;
		else if (isdigit(ch))
			digit = true;
		else
			other = true;
	}
	int32 kinds = (lower ? 1 : 0) + (upper ? 1 : 0) + (digit ? 1 : 0)
		+ (other ? 1 : 0);
	if (length < 8)
		return 1;
	int32 strength = 2;
	if (length >= 12 || kinds >= 3)
		strength = 3;
	if (length >= 16 && kinds >= 2)
		strength = 4;
	return strength;
}


/* static */ const char*
BPasswordStrengthBar::HintFor(int32 strength)
{
	switch (strength) {
		case 1:
			return B_TRANSLATE("Weak. Use at least 8 characters.");
		case 2:
			return B_TRANSLATE("Fair. Add another word or a number.");
		case 3:
			return B_TRANSLATE("Good. A longer phrase is stronger.");
		case 4:
			return B_TRANSLATE("Strong.");
		default:
			return B_TRANSLATE(
				"A phrase of a few words is easy to remember.");
	}
}


void
BPasswordStrengthBar::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	float gap = floorf(4 * unit() + 0.5f);
	float width = (bounds.Width() + 1 - 3 * gap) / 4;
	// The unlit parts take the view's own background (panel in a window,
	// the document color on Sign in). On a transparent view (the
	// installer's glass panel) that is the first parent with a colour of
	// its own: B_TRANSPARENT_COLOR itself is a dark gray and made the unlit
	// parts dark (lead's QEMU test, 8 Dec 2026).
	rgb_color background = ViewColor();
	for (BView* parent = Parent(); background == B_TRANSPARENT_COLOR
			&& parent != NULL; parent = parent->Parent()) {
		background = parent->ViewColor();
	}
	if (background == B_TRANSPARENT_COLOR)
		background = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color off = mix_color(background, ui_color(B_PANEL_TEXT_COLOR), 40);
	rgb_color on;
	if (fStrength <= 1)
		on = ui_color(B_FAILURE_COLOR);
	else if (fStrength == 2) {
		on = mix_color(ui_color(B_FAILURE_COLOR), ui_color(B_SUCCESS_COLOR),
			128);
	} else
		on = ui_color(B_SUCCESS_COLOR);
	for (int32 i = 0; i < 4; i++) {
		BRect part(bounds.left + i * (width + gap), bounds.top,
			bounds.left + i * (width + gap) + width - 1, bounds.bottom);
		r5ui_fill_round_rect(this, part, bounds.Height() / 2,
			i < fStrength ? on : off);
	}
}


void
BPasswordStrengthBar::_ReservedPasswordStrengthBar1()
{
}


void
BPasswordStrengthBar::_ReservedPasswordStrengthBar2()
{
}


} // namespace BAppearanceKit
