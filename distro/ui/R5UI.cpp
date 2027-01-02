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


#include "R5UI.h"

#include "AdminLockProtocol.h"
#include "CardDrawing.h"
#include "Themes.h"

#include <Application.h>
#include <Bitmap.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LocaleRoster.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <Message.h>
#include <Messenger.h>
#include <MimeType.h>
#include <OS.h>
#include <Path.h>
#include <R5Admin.h>
#include <R5Icons.h>
#include <Roster.h>
#include <String.h>
#include <View.h>

#include <AppServerLink.h>
#include <BMCPrivate.h>
#include <MenuPrivate.h>
#include <R5ServerProtocol.h>

#include <algorithm>
#include <fcntl.h>
#include <pwd.h>
#include <math.h>
#include <new>
#include <pthread.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>


static const float kScreenRatio = 4.0f / 3.0f;


BRect
r5_screen_draw(BView* view, BRect bounds, rgb_color contentColor)
{
	if (view == NULL)
		return bounds;

	float width = bounds.Width();
	float height = bounds.Height();
	if (width < 2.0f || height < 2.0f)
		return bounds;

	if (width / kScreenRatio > height)
		width = height * kScreenRatio;
	else
		height = width / kScreenRatio;

	float left = bounds.left + (bounds.Width() - width) / 2.0f;
	float top = bounds.top + (bounds.Height() - height) / 2.0f;
	BRect outer(left, top, left + width, top + height);
	BRect inner = outer.InsetByCopy(5, 5);

	BAppearanceKit::r5ui_fill_round_rect(view, outer, 4,
		ui_color(B_CONTROL_BORDER_COLOR));
	BAppearanceKit::r5ui_fill_round_rect(view, inner, 2, contentColor);
	view->SetHighColor(ui_color(B_CONTROL_BORDER_COLOR));
	view->StrokeRoundRect(inner, 2, 2);
	return inner;
}


void
r5_screen_caption(BView* view, BRect content, const char* text,
	rgb_color textColor)
{
	if (view == NULL || text == NULL || text[0] == '\0')
		return;

	float textWidth = view->StringWidth(text);
	font_height fontHeight;
	view->GetFontHeight(&fontHeight);
	float height = fontHeight.ascent + fontHeight.descent;
	if (textWidth > content.Width() || height > content.Height())
		return;

	view->SetHighColor(textColor);
	view->DrawString(text, BPoint(
		content.left + (content.Width() - textWidth) / 2.0f,
		content.top + fontHeight.ascent
			+ (content.Height() - height) / 2.0f));
}


float
r5_avatar_icon_side(float circleSide)
{
	return floorf(circleSide * 0.78f + 0.5f);
}


static void
gray_pixel(uint8* pixel, void*)
{
	uint8 luma = (uint8)((pixel[2] * 30 + pixel[1] * 59 + pixel[0] * 11) / 100);
	pixel[0] = (uint8)((luma * 4 + pixel[0]) / 5);
	pixel[1] = (uint8)((luma * 4 + pixel[1]) / 5);
	pixel[2] = (uint8)((luma * 4 + pixel[2]) / 5);
}


void
r5_avatar_draw(BView* view, BRect circle, const BBitmap* icon,
	bool highlighted)
{
	if (view == NULL || !circle.IsValid())
		return;

	view->PushState();

	rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color accent = ui_color(B_STATUS_BAR_COLOR);
	rgb_color plate;
	rgb_color ring;
	if (highlighted) {
		plate = mix_color(document, accent, 40);
		ring = mix_color(document, accent, 100);
	} else {
		plate = mix_color(panel, document, 90);
		ring = mix_color(panel, document, 200);
	}

	view->SetDrawingMode(B_OP_OVER);
	view->SetHighColor(plate);
	view->FillEllipse(circle);
	view->SetHighColor(ring);
	view->StrokeEllipse(circle);

	float side = r5_avatar_icon_side(circle.Width() + 1);
	BRect target(0, 0, side - 1, side - 1);
	target.OffsetTo(
		floorf(circle.left + (circle.Width() + 1 - side) / 2 + 0.5f),
		floorf(circle.top + (circle.Height() + 1 - side) / 2 + 0.5f));

	if (icon != NULL && icon->IsValid()) {
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		BRect source = icon->Bounds();
		BBitmap* gray = NULL;
		if (!highlighted && icon->ColorSpace() == B_RGBA32) {
			// Anyone but an administrator gets a gray picture, as in the
			// mockup.
			gray = r5_bitmap_copy_changed(icon, gray_pixel, NULL);
			if (gray != NULL)
				icon = gray;
		}
		if (source.Width() == target.Width()
			&& source.Height() == target.Height()) {
			view->DrawBitmap(icon, target.LeftTop());
		} else {
			view->DrawBitmap(icon, source, target,
				B_FILTER_BITMAP_BILINEAR);
		}
		delete gray;
	} else {
		float s = target.Width();
		view->SetHighColor(tint_color(plate, B_DARKEN_2_TINT));
		view->FillEllipse(BRect(target.left + s * 0.32f,
			target.top + s * 0.12f, target.right - s * 0.32f,
			target.top + s * 0.48f));
		view->FillRoundRect(BRect(target.left + s * 0.18f,
			target.top + s * 0.56f, target.right - s * 0.18f,
			target.bottom), s * 0.12f, s * 0.12f);
	}

	view->PopState();
}


// #pragma mark - Deskbar styles


float
r5_floating_margin()
{
	// 14 px at 12 points (docs/design/DESKBAR-STYLES.md, Floating)
	float size = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	return floorf(14.0f * std::max(size, 12.0f) / 12.0f + 0.5f);
}


static enum r5_tray_style sTrayStyle = R5_TRAY_STYLE_CLASSIC;
static rgb_color sTrayColor = { 0x1d, 0x2a, 0x40, 255 };
// style and colour change together (external review, 23 Nov 2026)
static pthread_mutex_t sTrayLock = PTHREAD_MUTEX_INITIALIZER;


enum r5_tray_style
r5_deskbar_tray_style()
{
	return r5_deskbar_tray_look().style;
}


rgb_color
r5_deskbar_tray_color()
{
	return r5_deskbar_tray_look().color;
}


void
r5_set_deskbar_tray_style(enum r5_tray_style style, rgb_color color)
{
	color.alpha = 255;
	pthread_mutex_lock(&sTrayLock);
	sTrayStyle = style == R5_TRAY_STYLE_SYMBOLS ? style
		: R5_TRAY_STYLE_CLASSIC;
	sTrayColor = color;
	pthread_mutex_unlock(&sTrayLock);
}


struct r5_tray_look
r5_deskbar_tray_look()
{
	struct r5_tray_look look;
	pthread_mutex_lock(&sTrayLock);
	look.style = sTrayStyle;
	look.color = sTrayColor;
	pthread_mutex_unlock(&sTrayLock);
	return look;
}


bool
r5_tray_look_update(struct r5_tray_look* look, const BMessage* message)
{
	if (look == NULL || message == NULL
		|| message->what != R5_DESKBAR_TRAY_STYLE_CHANGED)
		return false;
	struct r5_tray_look before = *look;
	int32 style;
	if (message->FindInt32("style", &style) == B_OK) {
		look->style = style == R5_TRAY_STYLE_SYMBOLS ? R5_TRAY_STYLE_SYMBOLS
			: R5_TRAY_STYLE_CLASSIC;
	}
	rgb_color color;
	if (message->FindColor("color", &color) == B_OK) {
		color.alpha = 255;
		look->color = color;
	}
	return look->style != before.style || look->color != before.color;
}


static const char* kSettingsSignature = "application/x-vnd.R5OS-Settings";


status_t
r5_settings_open_page(const char* pageId)
{
	bool hasPage = pageId != NULL && pageId[0] != '\0';

	// BRoster::Launch() refuses to launch the calling team itself
	// (B_BAD_VALUE, nothing sent; stick 51). Inside Settings the same
	// arguments go to Settings directly, as B_ARGV_RECEIVED.
	app_info info;
	if (be_app != NULL && be_app->GetAppInfo(&info) == B_OK
		&& strcasecmp(info.signature, kSettingsSignature) == 0) {
		if (!hasPage)
			return B_OK;
		BMessage argv(B_ARGV_RECEIVED);
		argv.AddInt32("argc", 3);
		argv.AddString("argv", "Settings");
		argv.AddString("argv", "--page");
		argv.AddString("argv", pageId);
		return be_app->PostMessage(&argv);
	}

	status_t status;
	if (hasPage) {
		const char* args[] = { "--page", pageId, NULL };
		status = be_roster->Launch(kSettingsSignature, 2, args);
	} else
		status = be_roster->Launch(kSettingsSignature);
	// A running Settings gets the arguments as B_ARGV_RECEIVED.
	return status == B_ALREADY_RUNNING ? B_OK : status;
}


void
r5_draw_bitmap_1to1(BView* view, const BBitmap* bitmap, BRect frame)
{
	if (view == NULL || bitmap == NULL || !bitmap->IsValid())
		return;

	float width = bitmap->Bounds().Width() + 1.0f;
	float height = bitmap->Bounds().Height() + 1.0f;
	float x = floorf(frame.left + (frame.Width() + 1.0f - width) * 0.5f);
	float y = floorf(frame.top + (frame.Height() + 1.0f - height) * 0.5f);

	drawing_mode oldMode = view->DrawingMode();
	source_alpha srcAlpha;
	alpha_function alphaFunc;
	view->GetBlendingMode(&srcAlpha, &alphaFunc);

	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->DrawBitmap(bitmap, BPoint(x, y));

	view->SetBlendingMode(srcAlpha, alphaFunc);
	view->SetDrawingMode(oldMode);
}


static status_t
replace_file(const char* path, const void* data, size_t size,
	const char* mimeType)
{
	// The work is libr5admin's r5_admin_replace_file() (7 Dec 2026), which
	// non-UI kits and services use too; this call keeps its own contract:
	// mode 0644, owned by the caller.
	return r5_admin_replace_file(path, data, size, 0644, (uid_t)-1,
		(gid_t)-1, mimeType);
}


status_t
r5_replace_file(const char* path, const void* data, size_t size)
{
	return replace_file(path, data, size, NULL);
}


status_t
r5_replace_file_typed(const char* path, const void* data, size_t size,
	const char* mimeType)
{
	if (mimeType == NULL || mimeType[0] == '\0')
		return B_BAD_VALUE;
	return replace_file(path, data, size, mimeType);
}


namespace {


//! B_OP_ALPHA with B_ALPHA_COMPOSITE while it lives; the modes put back.
class CompositeFill {
public:
	CompositeFill(BView* view)
		:
		fView(view),
		fMode(view->DrawingMode())
	{
		view->GetBlendingMode(&fSource, &fFunction);
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	}

	~CompositeFill()
	{
		fView->SetDrawingMode(fMode);
		fView->SetBlendingMode(fSource, fFunction);
	}

private:
	BView*			fView;
	drawing_mode	fMode;
	source_alpha	fSource;
	alpha_function	fFunction;
};


}	// namespace


void
r5_fill_round_rect(BView* view, BRect rect, float xRadius, float yRadius)
{
	if (view == NULL || !rect.IsValid())
		return;
	CompositeFill fill(view);
	if (xRadius <= 0 || yRadius <= 0)
		view->FillRect(rect);
	else
		view->FillRoundRect(rect, xRadius, yRadius);
}


void
r5_fill_ellipse(BView* view, BRect rect)
{
	if (view == NULL || !rect.IsValid())
		return;
	CompositeFill fill(view);
	view->FillEllipse(rect);
}


void
r5_fill_ellipse(BView* view, BPoint center, float xRadius, float yRadius)
{
	if (view == NULL || xRadius < 0 || yRadius < 0)
		return;
	CompositeFill fill(view);
	view->FillEllipse(center, xRadius, yRadius);
}


void
r5_menu_field_set_frame_height(BMenuField* field, float height)
{
	if (field == NULL || field->MenuBar() == NULL)
		return;
	// BMenuField::_DrawMenuBar() gives the look the bar's frame plus
	// kVMargin; the bar's height is the font's plus its item margins
	// (BMenu::_ComputeRowLayout()).
	BMenuBar* bar = field->MenuBar();
	float extra = height - 2 * kVMargin - bar->MinSize().height;
	if (extra <= 0)
		return;
	// The item margins are protected in BMenu; Tracker (IconMenuItem.cpp)
	// and Deskbar (ExpandoMenuBar.cpp) reach them through MenuPrivate.
	BPrivate::MenuPrivate menu(bar);
	float left, top, right, bottom;
	menu.GetItemMargins(&left, &top, &right, &bottom);
	menu.SetItemMargins(left, top + floorf(extra / 2), right,
		bottom + ceilf(extra / 2));
	// SetItemMargins() only sets the pad: the bar keeps the preferred size
	// MinSize() cached until its layout is invalidated
	// (BMenu::LayoutInvalidated()).
	bar->InvalidateLayout();
}


// #pragma mark - Settings pages (issue #5695)


/*!	The newest modification time, in seconds, of the add-ons/Settings
	folders and the files in them, and of settings-index, which has the
	pictures of the pages in it: the same files and the same rule as
	newest_settings_addon() in Settings (distro/settings/SettingsWindow.cpp),
	which writes the time into the index. A change of either is a change of
	the index format.
*/
static int64
newest_settings_addon()
{
	static const directory_which kWhich[] = {
		B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
		B_USER_NONPACKAGED_ADDONS_DIRECTORY,
		B_SYSTEM_ADDONS_DIRECTORY,
		B_USER_ADDONS_DIRECTORY
	};
	int64 newest = 0;
	for (uint32 i = 0; i < sizeof(kWhich) / sizeof(kWhich[0]); i++) {
		BPath path;
		if (find_directory(kWhich[i], &path) != B_OK
			|| path.Append("Settings") != B_OK) {
			continue;
		}
		struct stat st;
		if (stat(path.Path(), &st) != 0)
			continue;
		newest = std::max(newest, (int64)st.st_mtime);
		BDirectory directory(path.Path());
		BEntry entry;
		while (directory.GetNextEntry(&entry) == B_OK) {
			if (entry.GetStat(&st) == B_OK)
				newest = std::max(newest, (int64)st.st_mtime);
		}
	}
	BPath helper;
	struct stat st;
	if (find_directory(B_SYSTEM_BIN_DIRECTORY, &helper) == B_OK
		&& helper.Append("settings-index") == B_OK
		&& stat(helper.Path(), &st) == 0) {
		newest = std::max(newest, (int64)st.st_mtime);
	}
	return newest;
}


//!	The first preferred language, as Settings writes it into the index.
static BString
settings_index_language()
{
	BMessage languages;
	BString language;
	if (BLocaleRoster::Default() != NULL
		&& BLocaleRoster::Default()->GetPreferredLanguages(&languages)
			== B_OK) {
		languages.FindString("language", 0, &language);
	}
	return language;
}


status_t
r5_settings_find_pages(const char* query, BMessage* results)
{
	if (results == NULL)
		return B_BAD_VALUE;
	results->MakeEmpty();

	// ~/config/cache/r5-settings/pages, written by Settings
	BMessage index;
	bool fresh = false;
	BPath path;
	if (find_directory(B_USER_CACHE_DIRECTORY, &path) == B_OK
		&& path.Append("r5-settings/pages") == B_OK) {
		BFile file(path.Path(), B_READ_ONLY);
		if (file.InitCheck() == B_OK && index.Unflatten(&file) == B_OK) {
			fresh = index.GetString("language", "")
					== settings_index_language()
				&& index.GetInt64("newest", -1) == newest_settings_addon()
				&& index.GetFloat("icon side", -1)
					== r5_settings_page_icon_side()
				&& index.GetFloat("icon scale", 1) == r5_sharp_scale();
		}
	}

	// A stale index is written again in the background, at most once a
	// minute per program, so a Settings that cannot write it is not
	// started on every key.
	static bigtime_t sLastStart = 0;
	app_info info;
	bool insideSettings = be_app != NULL && be_app->GetAppInfo(&info) == B_OK
		&& strcasecmp(info.signature, kSettingsSignature) == 0;
	if (!fresh && !insideSettings
		&& (sLastStart == 0 || system_time() - sLastStart > 60000000)) {
		sLastStart = system_time();
		// settings-index, a background program, so writing the index does
		// not put Settings in Recent (lead's QEMU run 5)
		BPath helper;
		entry_ref helperRef;
		if (find_directory(B_SYSTEM_BIN_DIRECTORY, &helper) == B_OK
			&& helper.Append("settings-index") == B_OK
			&& get_ref_for_path(helper.Path(), &helperRef) == B_OK) {
			be_roster->Launch(&helperRef);
		}
	}

	// A name that starts with the query first, then a name that contains
	// it, then a match on the description or keywords only.
	bool all = query == NULL || query[0] == '\0';
	for (int32 rank = 0; rank < (all ? 1 : 3); rank++) {
		const char* id;
		for (int32 i = 0; index.FindString("id", i, &id) == B_OK; i++) {
			BString name = index.GetString("name", i, "");
			BString description = index.GetString("description", i, "");
			int32 at = all ? 0 : name.IFindFirst(query);
			int32 pageRank;
			if (at == 0)
				pageRank = 0;
			else if (at > 0)
				pageRank = 1;
			else if (description.IFindFirst(query) >= 0
				|| BString(index.GetString("keywords", i, "")).IFindFirst(
					query) >= 0) {
				pageRank = 2;
			} else
				continue;
			if (pageRank != rank)
				continue;
			BMessage icon;
			index.FindMessage("icon", i, &icon);
			results->AddString("id", id);
			results->AddString("name", name);
			results->AddString("description", description);
			results->AddMessage("icon", &icon);
		}
	}
	return B_OK;
}


float
r5_settings_page_icon_side()
{
	// 20 px at 12 points, as the Deskbar scales its sizes (DeskbarStyle.cpp)
	float size = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	return floorf(20.0f * std::max(size, 12.0f) / 12.0f + 0.5f);
}


// #pragma mark - Account pictures


// The largest picture file Sign in keeps (distro/users/AccountAdmin.cpp,
// read_profile_files()).
static const off_t kMaxPictureFile = 512 * 1024;


BBitmap*
r5_account_picture_from_data(const void* data, size_t size)
{
	// Sign in's format, the same as the separate Users & Accounts program:
	// width, height, bytes per row and colour space as int32, then the rows.
	if (data == NULL || size < sizeof(int32) * 4)
		return NULL;
	const uint8* bytes = (const uint8*)data;
	int32 width = 0;
	int32 height = 0;
	int32 bpr = 0;
	int32 space = 0;
	memcpy(&width, bytes, 4);
	memcpy(&height, bytes + 4, 4);
	memcpy(&bpr, bytes + 8, 4);
	memcpy(&space, bytes + 12, 4);
	if (width < 1 || height < 1 || width > 512 || height > 512)
		return NULL;
	if (space != B_RGBA32 && space != B_RGB32)
		return NULL;
	if (bpr < width * 4 || bpr > width * 4 + 64)
		return NULL;
	if (size < 16 + (size_t)bpr * height)
		return NULL;
	BBitmap* bitmap = new(std::nothrow) BBitmap(
		BRect(0, 0, width - 1, height - 1), (color_space)space);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK
		|| bitmap->BytesPerRow() < width * 4) {
		delete bitmap;
		return NULL;
	}
	uint8* dest = (uint8*)bitmap->Bits();
	int32 copy = width * 4;
	for (int32 y = 0; y < height; y++)
		memcpy(dest + y * bitmap->BytesPerRow(), bytes + 16 + y * bpr, copy);
	if (space == B_RGB32) {
		for (int32 y = 0; y < height; y++) {
			uint8* row = dest + y * bitmap->BytesPerRow();
			for (int32 x = 0; x < width; x++)
				row[x * 4 + 3] = 255;
		}
	}
	return bitmap;
}


static BBitmap*
round_picture(const BBitmap* photo, int32 side)
{
	if (photo == NULL || !photo->IsValid() || side < 4
		|| (photo->ColorSpace() != B_RGBA32
			&& photo->ColorSpace() != B_RGB32)) {
		return NULL;
	}
	BBitmap* round = new(std::nothrow) BBitmap(
		BRect(0, 0, side - 1, side - 1), B_RGBA32);
	if (round == NULL || round->InitCheck() != B_OK) {
		delete round;
		return NULL;
	}
	int32 srcSide = photo->Bounds().IntegerWidth() + 1;
	int32 srcHeight = photo->Bounds().IntegerHeight() + 1;
	if (srcHeight < srcSide)
		srcSide = srcHeight;
	const uint8* src = (const uint8*)photo->Bits();
	int32 srcBpr = photo->BytesPerRow();
	uint8* bits = (uint8*)round->Bits();
	float center = side / 2.0f;
	for (int32 y = 0; y < side; y++) {
		uint8* row = bits + y * round->BytesPerRow();
		for (int32 x = 0; x < side; x++) {
			float dx = x + 0.5f - center;
			float dy = y + 0.5f - center;
			float edge = center - sqrtf(dx * dx + dy * dy);
			uint8* pixel = row + x * 4;
			if (edge <= 0) {
				memset(pixel, 0, 4);
				continue;
			}
			// the mean of the source pixels under this one, so a photo of
			// 256 is as smooth at 40 as one of 128 (a photo smaller than
			// the circle repeats its pixels)
			int32 x0 = x * srcSide / side;
			int32 x1 = std::max(x0 + 1, (x + 1) * srcSide / side);
			int32 y0 = y * srcSide / side;
			int32 y1 = std::max(y0 + 1, (y + 1) * srcSide / side);
			uint32 sum[3] = { 0, 0, 0 };
			for (int32 sy = y0; sy < y1; sy++) {
				const uint8* sample = src + sy * srcBpr + x0 * 4;
				for (int32 sx = x0; sx < x1; sx++, sample += 4) {
					sum[0] += sample[0];
					sum[1] += sample[1];
					sum[2] += sample[2];
				}
			}
			uint32 count = (uint32)((x1 - x0) * (y1 - y0));
			pixel[0] = (uint8)(sum[0] / count);
			pixel[1] = (uint8)(sum[1] / count);
			pixel[2] = (uint8)(sum[2] / count);
			pixel[3] = edge >= 1.0f ? 255 : (uint8)(255 * edge);
		}
	}
	return round;
}


BBitmap*
r5_account_picture_round(const BBitmap* photo, float sideFloat)
{
	int32 side = (int32)floorf(sideFloat + 0.5f);
	BBitmap* round = round_picture(photo, side);
	float scale = r5_sharp_scale();
	if (round == NULL || scale == 1.0f)
		return round;
	// on a larger desktop the circle is cut from the photo once more, with
	// more of its pixels
	BBitmap* sharp = round_picture(photo, (int32)floorf(side * scale));
	if (sharp != NULL)
		r5_bitmap_set_sharp(round, sharp);
	return round;
}


/*!	The picture file of the account \a pwd: config/settings/r5-account/
	picture in its home, which Sign in writes as the account's own (mode
	0600). No part of the path is followed when it is a link
	(r5_admin_open_nofollow()), and the file must be a regular file of the
	account with one name, as Sign in reads it (read_profile_files()).
*/
static BBitmap*
read_account_picture(const struct passwd* pwd)
{
	if (pwd == NULL || pwd->pw_dir == NULL || pwd->pw_dir[0] == '\0')
		return NULL;
	int fd = r5_admin_open_nofollow(pwd->pw_dir,
		"config/settings/r5-account/picture", O_RDONLY);
	if (fd < 0)
		return NULL;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1
		|| st.st_uid != pwd->pw_uid || st.st_size < 16
		|| st.st_size > kMaxPictureFile) {
		close(fd);
		return NULL;
	}
	uint8* bytes = new(std::nothrow) uint8[st.st_size];
	if (bytes == NULL) {
		close(fd);
		return NULL;
	}
	ssize_t got = read(fd, bytes, st.st_size);
	close(fd);
	BBitmap* photo = got == st.st_size
		? r5_account_picture_from_data(bytes, got) : NULL;
	delete[] bytes;
	return photo;
}


BBitmap*
r5_account_picture(const char* accountName, float side)
{
	// The caller's own account, and every account for uid 0 (Sign in, the
	// lock screen and the administrator prompt run inside Sign in): the
	// file, read here. Asking Sign in from inside Sign in would wait for
	// itself. Anyone else asks Sign in's profile request, as Settings >
	// Accounts does, which answers only for an account the caller may edit.
	BBitmap* photo = NULL;
	char buffer[2048];
	struct passwd entry;
	struct passwd* pwd = NULL;
	bool own = accountName == NULL || accountName[0] == '\0';
	if (own) {
		getpwuid_r(geteuid(), &entry, buffer, sizeof(buffer), &pwd);
	} else {
		getpwnam_r(accountName, &entry, buffer, sizeof(buffer), &pwd);
		own = pwd != NULL && (geteuid() == 0 || pwd->pw_uid == geteuid());
	}
	if (own)
		photo = read_account_picture(pwd);
	else if (pwd != NULL) {
		BMessenger login(kAdminLockLoginSignature);
		BMessage request(kMsgAdminGetProfile);
		request.AddString("name", accountName);
		BMessage reply;
		int32 code = B_ERROR;
		const void* data = NULL;
		ssize_t size = 0;
		if (login.IsValid() && r5_admin_send(login, &request, &reply) == B_OK
			&& reply.FindInt32("error", &code) == B_OK && code == B_OK
			&& reply.FindData("picture", B_RAW_TYPE, &data, &size) == B_OK
			&& size > 0) {
			photo = r5_account_picture_from_data(data, size);
		}
	}
	if (photo == NULL || side <= 0)
		return photo;
	BBitmap* round = r5_account_picture_round(photo, side);
	delete photo;
	return round;
}


void
r5_account_picture_draw(BView* view, BRect circle, const BBitmap* picture,
	const BBitmap* icon, bool highlighted)
{
	if (view == NULL || !circle.IsValid())
		return;
	if (picture == NULL || !picture->IsValid()
		|| picture->Bounds().IntegerWidth() != circle.IntegerWidth()
		|| picture->Bounds().IntegerHeight() != circle.IntegerHeight()) {
		r5_avatar_draw(view, circle, icon, highlighted);
		return;
	}
	// the photo fills the circle, 1:1, with a thin ring (Settings >
	// Accounts, 16 Nov 2026)
	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->DrawBitmap(picture, circle.LeftTop());
	view->SetDrawingMode(B_OP_OVER);
	view->SetHighColor(mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_DOCUMENT_TEXT_COLOR), 60));
	view->StrokeEllipse(circle);
	view->PopState();
}


rgb_color
r5_label_color_on(rgb_color fill)
{
	// white on a dark fill, nearly black on a light one (BT.601 luma)
	int32 luma = (fill.red * 299 + fill.green * 587 + fill.blue * 114) / 1000;
	return luma > 170 ? make_color(20, 20, 20) : make_color(255, 255, 255);
}


void
r5_draw_text_matches(BView* view, const BFont& font, const char* text,
	BPoint start, const char* query, rgb_color row, bool selected)
{
	if (view == NULL || text == NULL || query == NULL || text[0] == '\0'
		|| query[0] == '\0') {
		return;
	}
	BString drawn(text);
	rgb_color plate = selected ? mix_color(row, make_color(255, 255, 255), 90)
		: mix_color(row, ui_color(B_WINDOW_TAB_COLOR), 140);
	float radius = BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CONTROL) > 0 ? 2 : 0;
	font_height height;
	font.GetHeight(&height);
	view->SetHighColor(plate);
	BString words(query);
	// a word of one letter is marked only when it is the whole query, so
	// one letter typed shows its marks but "a" in "a game" marks nothing
	bool oneWord = words.FindFirst(' ') < 0;
	int32 begin = 0;
	while (begin < words.Length()) {
		int32 end = words.FindFirst(' ', begin);
		if (end < 0)
			end = words.Length();
		BString word;
		words.CopyInto(word, begin, end - begin);
		begin = end + 1;
		if (word.Length() < (oneWord ? 1 : 2))
			continue;
		int32 from = 0;
		int32 found;
		while ((found = drawn.IFindFirst(word, from)) >= 0) {
			BString before;
			drawn.CopyInto(before, 0, found);
			BString part;
			drawn.CopyInto(part, found, word.Length());
			float left = start.x + font.StringWidth(before.String());
			float right = left + font.StringWidth(part.String());
			view->FillRoundRect(BRect(left - 1, start.y - ceilf(height.ascent) - 1, right,
				start.y + ceilf(height.descent)), radius, radius);
			from = found + word.Length();
		}
	}
	// the text goes over the plates
	view->SetDrawingMode(B_OP_OVER);
}


// #pragma mark - Work area


status_t
r5_screen_work_area(screen_id id, BRect* _area)
{
	if (_area == NULL)
		return B_BAD_VALUE;

	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_GET_WORK_AREA);
	link.Attach<int32>(id.id);
	int32 code;
	status_t status = link.FlushWithReply(code);
	if (status == B_OK)
		status = code;
	BRect area;
	if (status == B_OK)
		status = link.Read<BRect>(&area);
	if (status == B_OK)
		*_area = area;
	return status;
}


void
r5_draw_picture_whole(BView* view, const BBitmap* picture, BRect source, BRect frame)
{
	if (view == NULL || picture == NULL || !frame.IsValid())
		return;
	source = source & picture->Bounds();
	if (!source.IsValid())
		return;

	float frameWidth = frame.Width() + 1;
	float frameHeight = frame.Height() + 1;
	float scale = std::min(frameWidth / (source.Width() + 1),
		frameHeight / (source.Height() + 1));
	float width = std::max(1.0f, std::min(frameWidth, roundf((source.Width() + 1) * scale)));
	float height = std::max(1.0f, std::min(frameHeight, roundf((source.Height() + 1) * scale)));
	BRect inside(0, 0, width - 1, height - 1);
	inside.OffsetTo(frame.left + floorf((frameWidth - width) / 2),
		frame.top + floorf((frameHeight - height) / 2));

	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	// one row or column of the edge, stretched over what stays free beside it
	BRect edge(source);
	BRect free(inside);
	if (inside.left > frame.left) {
		edge.right = edge.left;
		free.left = frame.left;
		free.right = inside.left - 1;
		view->DrawBitmap(picture, edge, free);
	}
	if (inside.right < frame.right) {
		edge.left = edge.right = source.right;
		free.left = inside.right + 1;
		free.right = frame.right;
		view->DrawBitmap(picture, edge, free);
	}
	edge = source;
	free = BRect(frame.left, inside.top, frame.right, inside.bottom);
	if (inside.top > frame.top) {
		edge.bottom = edge.top;
		free.top = frame.top;
		free.bottom = inside.top - 1;
		view->DrawBitmap(picture, edge, free);
	}
	if (inside.bottom < frame.bottom) {
		edge.top = edge.bottom = source.bottom;
		free.top = inside.bottom + 1;
		free.bottom = frame.bottom;
		view->DrawBitmap(picture, edge, free);
	}
	view->DrawBitmap(picture, source, inside, B_FILTER_BITMAP_BILINEAR);
	view->PopState();
}
