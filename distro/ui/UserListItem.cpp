/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


#include "UserListItem.h"

#include "CardDrawing.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <R5Icons.h>
#include <String.h>
#include <View.h>

#include <math.h>
#include <new>

#include "R5UI.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5ui: User card"


// The caller passes the role in English ("Administrator", "Standard",
// "No password"), so it
// can be compared; it is translated only where it is drawn.
static const char*
shown_role(const BString& role)
{
	if (role.ICompare("Administrator") == 0)
		return B_TRANSLATE("Administrator");
	if (role.ICompare("Standard") == 0)
		return B_TRANSLATE("Standard");
	if (role.ICompare("No password") == 0)
		return B_TRANSLATE("No password");
	return role.String();
}


namespace BAppearanceKit {


static float
unit(const BFont* font)
{
	float size = font != NULL ? font->Size() : be_plain_font->Size();
	// One mockup pixel. The mockup is drawn for a 12 point system font.
	return size / 12.0f;
}


struct BUserListItem::Data {
	BString		login;
	BString		displayName;
	BString		role;
	BBitmap*	avatar;
	BBitmap*	picture;
	BBitmap*	round;
	float		roundScale;
	bool		signedIn;

	Data()
		:
		avatar(NULL),
		picture(NULL),
		round(NULL),
		roundScale(1),
		signedIn(false)
	{
	}

	~Data()
	{
		delete avatar;
		delete picture;
		delete round;
	}

	//! The photo cut for \a circle, cut again only when its size or the scale of the
	//! desktop changes.
	const BBitmap* Round(BRect circle)
	{
		if (picture == NULL)
			return NULL;
		if (round == NULL || roundScale != r5_sharp_scale()
			|| round->Bounds().IntegerWidth() != circle.IntegerWidth()) {
			delete round;
			roundScale = r5_sharp_scale();
			round = r5_account_picture_round(picture,
				circle.IntegerWidth() + 1);
		}
		return round;
	}
};


static const char* kUserListItemClassName = "BAppearanceKit::BUserListItem";


BUserListItem::BUserListItem(const char* login, const char* displayName,
	const char* role, const BBitmap* avatar)
	:
	BListItem(),
	fData(NULL)
{
	_Init();
	if (fData == NULL)
		return;

	fData->login = login != NULL ? login : "";
	fData->displayName = displayName != NULL
		? displayName : fData->login.String();
	fData->role = role != NULL ? role : "";

	fData->avatar = r5_bitmap_copy(avatar);
}


BUserListItem::BUserListItem(BMessage* archive)
	:
	BListItem(archive),
	fData(NULL)
{
	_Init();
	if (fData == NULL || archive == NULL)
		return;

	const char* text = NULL;
	if (archive->FindString("r5:login", &text) == B_OK)
		fData->login = text;
	if (archive->FindString("r5:displayName", &text) == B_OK)
		fData->displayName = text;
	if (archive->FindString("r5:role", &text) == B_OK)
		fData->role = text;
	archive->FindBool("r5:signedIn", &fData->signedIn);

	BMessage avatarMessage;
	if (archive->FindMessage("r5:avatar", &avatarMessage) == B_OK) {
		fData->avatar = dynamic_cast<BBitmap*>(
			BBitmap::Instantiate(&avatarMessage));
	}
}


BUserListItem::~BUserListItem()
{
	delete fData;
}


BArchivable*
BUserListItem::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, kUserListItemClassName))
		return NULL;
	return new(std::nothrow) BUserListItem(archive);
}


status_t
BUserListItem::Archive(BMessage* archive, bool deep) const
{
	status_t status = BListItem::Archive(archive, deep);
	if (status != B_OK || fData == NULL)
		return status;

	if (archive->ReplaceString("class", kUserListItemClassName) != B_OK)
		status = archive->AddString("class", kUserListItemClassName);
	if (status == B_OK)
		status = archive->AddString("r5:login", fData->login);
	if (status == B_OK)
		status = archive->AddString("r5:displayName", fData->displayName);
	if (status == B_OK)
		status = archive->AddString("r5:role", fData->role);
	if (status == B_OK)
		status = archive->AddBool("r5:signedIn", fData->signedIn);
	if (status == B_OK && fData->avatar != NULL) {
		BMessage avatarMessage;
		if (fData->avatar->Archive(&avatarMessage) == B_OK)
			status = archive->AddMessage("r5:avatar", &avatarMessage);
	}

	return status;
}


const char*
BUserListItem::Login() const
{
	return fData != NULL ? fData->login.String() : "";
}


const char*
BUserListItem::DisplayName() const
{
	return fData != NULL ? fData->displayName.String() : "";
}


const char*
BUserListItem::Role() const
{
	return fData != NULL ? fData->role.String() : "";
}


const BBitmap*
BUserListItem::Avatar() const
{
	return fData != NULL ? fData->avatar : NULL;
}


void
BUserListItem::SetDisplayName(const char* displayName)
{
	if (fData == NULL)
		return;
	fData->displayName = displayName != NULL ? displayName : "";
}


void
BUserListItem::SetRole(const char* role)
{
	if (fData == NULL)
		return;
	fData->role = role != NULL ? role : "";
}


void
BUserListItem::SetAvatar(const BBitmap* avatar)
{
	if (fData == NULL)
		return;
	delete fData->avatar;
	fData->avatar = r5_bitmap_copy(avatar);
}


bool
BUserListItem::IsSignedIn() const
{
	return fData != NULL && fData->signedIn;
}


void
BUserListItem::SetPicture(const BBitmap* picture)
{
	if (fData == NULL)
		return;
	delete fData->picture;
	delete fData->round;
	fData->round = NULL;
	fData->picture = picture != NULL && picture->IsValid()
		? new(std::nothrow) BBitmap(picture) : NULL;
}


void
BUserListItem::SetSignedIn(bool signedIn)
{
	if (fData == NULL)
		return;
	fData->signedIn = signedIn;
}


void
BUserListItem::DrawItem(BView* owner, BRect itemRect, bool complete)
{
	(void)complete;
	if (owner == NULL || fData == NULL)
		return;

	BFont savedFont;
	owner->GetFont(&savedFont);
	float u = unit(&savedFont);

	rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color textColor = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	rgb_color background = owner->LowColor();

	if (IsSelected()) {
		background = mix_color(document, accent, 28);
		owner->SetHighColor(background);
		owner->FillRect(itemRect);

		BRect bar = itemRect;
		bar.right = bar.left + 3.0f * u;
		owner->SetHighColor(accent);
		owner->FillRect(bar);
	} else {
		owner->SetHighColor(background);
		owner->FillRect(itemRect);
	}

	owner->SetHighColor(mix_color(background, panel, 80));
	owner->StrokeLine(BPoint(itemRect.left, itemRect.bottom),
		BPoint(itemRect.right, itemRect.bottom));

	float avatarSize = floorf(32.0f * u);
	float padding = 12.0f * u;
	float avatarTop = itemRect.top + (itemRect.Height() - avatarSize) / 2.0f;
	BRect avatarRect(itemRect.left + padding, avatarTop,
		itemRect.left + padding + avatarSize, avatarTop + avatarSize);

	r5_account_picture_draw(owner, avatarRect, fData->Round(avatarRect),
		fData->avatar, fData->role.ICompare("Administrator") == 0);

	float textLeft = avatarRect.right + 10.0f * u;
	float rightLimit = itemRect.right - padding;
	if (fData->signedIn) {
		BFont statusFont(be_plain_font);
		statusFont.SetSize(10.5f * u);
		font_height statusHeight;
		statusFont.GetHeight(&statusHeight);
		BString signedInText(B_TRANSLATE("Signed in"));
		float dotRadius = 3.0f * u;
		float textWidth = statusFont.StringWidth(signedInText.String());
		float statusWidth = dotRadius * 2.0f + 4.0f * u + textWidth;
		float statusLeft = rightLimit - statusWidth;
		if (statusLeft > textLeft + 40.0f * u) {
			float statusY = itemRect.top
				+ (itemRect.Height() - statusHeight.ascent
					- statusHeight.descent) / 2.0f + statusHeight.ascent;
			float dotCenterY = statusY - (statusHeight.ascent * 0.35f);
			rgb_color green = ui_color(B_SUCCESS_COLOR);
			r5ui_fill_ellipse(owner, BPoint(statusLeft + dotRadius,
				dotCenterY), dotRadius, dotRadius, green);
			owner->SetFont(&statusFont);
			owner->DrawString(signedInText.String(),
				BPoint(statusLeft + dotRadius * 2.0f + 4.0f * u, statusY));
			rightLimit = statusLeft - 8.0f * u;
		}
	}

	float maxWidth = rightLimit - textLeft;
	if (maxWidth > 4.0f) {
		BFont boldFont(be_bold_font);
		boldFont.SetSize(12.5f * u);
		owner->SetFont(&boldFont);
		owner->SetHighColor(textColor);

		BString name(fData->displayName);
		boldFont.TruncateString(&name, B_TRUNCATE_END, maxWidth);

		font_height nameHeight;
		boldFont.GetHeight(&nameHeight);

		BFont plainFont(be_plain_font);
		plainFont.SetSize(11.0f * u);
		font_height subHeight;
		plainFont.GetHeight(&subHeight);

		float gap = 2.0f * u;
		float blockHeight = nameHeight.ascent + nameHeight.descent
			+ gap + subHeight.ascent + subHeight.descent;
		float nameY = itemRect.top + (itemRect.Height() - blockHeight) / 2.0f
			+ nameHeight.ascent;
		owner->DrawString(name.String(), BPoint(textLeft, nameY));

		// "@login - " in gray, then the role: bold and blue for an
		// administrator, gray for anyone else.
		bool admin = fData->role.ICompare("Administrator") == 0;
		float roleY = nameY + nameHeight.descent + gap + subHeight.ascent;
		rgb_color gray = mix_color(textColor, document, 120);

		BString login;
		login.SetToFormat("@%s · ", fData->login.String());
		plainFont.TruncateString(&login, B_TRUNCATE_END, maxWidth);
		owner->SetFont(&plainFont);
		owner->SetHighColor(gray);
		owner->DrawString(login.String(), BPoint(textLeft, roleY));

		float roleLeft = textLeft + plainFont.StringWidth(login.String());
		BFont roleFont(admin ? be_bold_font : be_plain_font);
		roleFont.SetSize(plainFont.Size());
		BString role(shown_role(fData->role));
		roleFont.TruncateString(&role, B_TRUNCATE_END,
			rightLimit - roleLeft);
		owner->SetFont(&roleFont);
		owner->SetHighColor(admin ? accent : gray);
		owner->DrawString(role.String(), BPoint(roleLeft, roleY));
	}

	owner->SetFont(&savedFont);
}


void
BUserListItem::Update(BView* owner, const BFont* font)
{
	BListItem::Update(owner, font);
	SetHeight(floorf(46.0f * unit(font)));
}


void
BUserListItem::_Init()
{
	fData = new(std::nothrow) Data;
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
}


void
BUserListItem::_ReservedUserListItem1()
{
}


void
BUserListItem::_ReservedUserListItem2()
{
}


void
BUserListItem::_ReservedUserListItem3()
{
}


void
BUserListItem::_ReservedUserListItem4()
{
}


}	// namespace BAppearanceKit
