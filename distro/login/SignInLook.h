/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Shared by the Sign in window and the lock screen, so both follow
 * docs/design/login-mockup/sign-in.html the same way.
 */
#ifndef SIGN_IN_LOOK_H
#define SIGN_IN_LOOK_H


#include <Bitmap.h>
#include <Font.h>
#include <R5IconView.h>
#include <R5Icons.h>
#include <R5Pebble.h>
#include <R5UI.h>
#include <StringView.h>
#include <View.h>

#include <math.h>
#include <new>


static const char* const kRoleAdministrator = "Administrator";
static const char* const kRoleStandard = "Standard";


// One pixel of the mockup. The mockup is drawn for the 12 point system
// font; a larger system font scales the whole window.
static inline float
px(float value)
{
	return value * be_plain_font->Size() / 12.0f;
}


// A whole number of pixels for a square that should be `value` mockup
// pixels on a side. Layout sizes are one less than the pixel count.
static inline float
px_side(float value)
{
	return floorf(px(value) + 0.5f);
}


static inline BFont
font_px(const BFont* base, float size)
{
	BFont font(base);
	font.SetSize(floorf(px(size) * 2 + 0.5f) / 2);
	return font;
}


static inline BStringView*
make_label(const char* name, const char* text, const BFont& font,
	color_which background)
{
	BStringView* view = new BStringView(name, text);
	view->SetFont(&font);
	view->SetViewUIColor(background);
	view->SetLowUIColor(background);
	return view;
}


// The People icon, as in the mockup. The person file icon if People is
// not installed.
static inline BBitmap*
person_icon(float side)
{
	BBitmap* icon = r5_mime_icon_bitmap("application/x-vnd.Be-PEPL", side);
	if (icon == NULL)
		icon = r5_mime_icon_bitmap("application/x-person", side);
	return icon;
}


// The pebble of the header card, made for the scale the desktop has now.
static inline void
renew_logo(BView* view)
{
	BAppearanceKit::BIconView* logo
		= dynamic_cast<BAppearanceKit::BIconView*>(view);
	if (logo == NULL)
		return;
	BBitmap* pebble = r5_pebble_bitmap(px_side(44));
	logo->SetIcon(pebble);
	delete pebble;
}


// The round account picture beside a name.
class AvatarView : public BView {
public:
	AvatarView(const BBitmap** icon, float side)
		:
		BView("avatar", B_WILL_DRAW),
		fIcon(icon),
		fPicture(NULL),
		fRound(NULL),
		fRoundScale(1),
		fHighlighted(true)
	{
		SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
		BSize size(side - 1, side - 1);
		SetExplicitMinSize(size);
		SetExplicitMaxSize(size);
	}

	~AvatarView()
	{
		delete fPicture;
		delete fRound;
	}

	void SetHighlighted(bool highlighted)
	{
		fHighlighted = highlighted;
		Invalidate();
	}

	// The account's own photo (r5_account_picture(login, 0)), drawn round
	// in place of the icon; NULL shows the icon. Keeps its own copy.
	void SetPicture(const BBitmap* picture)
	{
		delete fPicture;
		delete fRound;
		fRound = NULL;
		fPicture = r5_bitmap_copy(picture);
		Invalidate();
	}

	virtual void Draw(BRect updateRect)
	{
		(void)updateRect;
		BRect bounds = Bounds();
		// cut once for the size it is shown at and the scale of the desktop
		if (fPicture != NULL && (fRound == NULL
				|| fRoundScale != r5_sharp_scale()
				|| fRound->Bounds().IntegerWidth() != bounds.IntegerWidth())) {
			delete fRound;
			fRoundScale = r5_sharp_scale();
			fRound = r5_account_picture_round(fPicture,
				bounds.IntegerWidth() + 1);
		}
		r5_account_picture_draw(this, bounds, fRound,
			fIcon != NULL ? *fIcon : NULL, fHighlighted);
	}

private:
	const BBitmap**	fIcon;
	BBitmap*		fPicture;
	BBitmap*		fRound;
	float			fRoundScale;
	bool			fHighlighted;
};


#endif	// SIGN_IN_LOOK_H
