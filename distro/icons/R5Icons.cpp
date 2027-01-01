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
 *
 * The pictures in standard_icons.inc are unmodified Tracker HVIF.
 * Their license is distro/icons/TRACKER_ICON_NOTICE.txt, not this header.
 * The pictures in lock_icons.inc stay under distro/icons/HAIKU_ICON_NOTICE.txt.
 * The pictures in user_folder_icons.inc are Tracker's folder with Haiku icons
 * as the badge: both notices apply to those bytes. The clapperboard on Videos
 * and the two people on the shared folder are R5's (MIT).
 */


#include "R5Icons.h"

#include <Bitmap.h>
#include <BitmapPrivate.h>
#include <Button.h>
#include <ControlLook.h>
#include <Font.h>
#include <IconUtils.h>
#include <MimeType.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Shape.h>
#include <View.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <string.h>


#include "standard_icons.inc"
#include "lock_icons.inc"
#include "user_folder_icons.inc"


static int32
icon_pixels(float side)
{
	if (side < 1.0f)
		return 0;
	return (int32)side;
}


static BBitmap*
bitmap_from_vector(const uint8* data, size_t size, int32 pixels)
{
	if (data == NULL || size == 0 || pixels < 1)
		return NULL;

	BBitmap* bitmap = new BBitmap(BRect(0, 0, pixels - 1, pixels - 1),
		B_RGBA32);
	if (bitmap->InitCheck() != B_OK
		|| BIconUtils::GetVectorIcon(data, size, bitmap) != B_OK) {
		delete bitmap;
		return NULL;
	}
	return bitmap;
}


static float
icon_side_for_button(float buttonHeight)
{
	float left;
	float top;
	float right;
	float bottom;
	be_control_look->GetInsets(BControlLook::B_BUTTON_FRAME,
		BControlLook::B_BUTTON_BACKGROUND, 0, left, top, right, bottom);
	// One pixel of air so the glyph does not sit on the button border.
	return buttonHeight - top - bottom - 2.0f;
}


static status_t
apply_button_bitmap(BButton* button, BBitmap* icon, float buttonHeight)
{
	if (button == NULL || buttonHeight < 1.0f) {
		delete icon;
		return B_BAD_VALUE;
	}

	status_t status = B_ERROR;
	if (icon != NULL)
		status = button->SetIcon(icon);
	delete icon;

	BSize box(buttonHeight, buttonHeight);
	button->SetExplicitMinSize(box);
	button->SetExplicitMaxSize(box);
	button->SetExplicitPreferredSize(box);
	return status;
}


BBitmap*
r5_icon_bitmap(r5_icon which, float side)
{
	const uint8* data = NULL;
	size_t size = 0;
	switch (which) {
		case R5_ICON_BACK:
			data = kBackIcon;
			size = kBackIconSize;
			break;
		case R5_ICON_FORWARD:
			data = kForwardIcon;
			size = kForwardIconSize;
			break;
		case R5_ICON_UP:
			data = kUpIcon;
			size = kUpIconSize;
			break;
		case R5_ICON_HOME:
			data = kHomeIcon;
			size = kHomeIconSize;
			break;
		case R5_ICON_UNLOCKED:
			data = kUnlockedIcon;
			size = kUnlockedIconSize;
			break;
		case R5_ICON_LOCKED:
			data = kLockedIcon;
			size = kLockedIconSize;
			break;
		case R5_ICON_MAIL_FOLDER:
			data = kMailFolderIcon;
			size = kMailFolderIconSize;
			break;
		case R5_ICON_QUERY_FOLDER:
			data = kQueryFolderIcon;
			size = kQueryFolderIconSize;
			break;
		case R5_ICON_TRASH:
			data = kTrashIcon;
			size = kTrashIconSize;
			break;
		case R5_ICON_DOCUMENTS_FOLDER:
			data = kDocumentsFolderIcon;
			size = kDocumentsFolderIconSize;
			break;
		case R5_ICON_PICTURES_FOLDER:
			data = kPicturesFolderIcon;
			size = kPicturesFolderIconSize;
			break;
		case R5_ICON_VIDEOS_FOLDER:
			data = kVideosFolderIcon;
			size = kVideosFolderIconSize;
			break;
		case R5_ICON_MUSIC_FOLDER:
			data = kMusicFolderIcon;
			size = kMusicFolderIconSize;
			break;
		case R5_ICON_SHARED_FOLDER:
			data = kSharedFolderIcon;
			size = kSharedFolderIconSize;
			break;
		default:
			return NULL;
	}
	return bitmap_from_vector(data, size, icon_pixels(side));
}


BBitmap*
r5_vector_icon_bitmap(const uint8* data, size_t size, float side)
{
	return bitmap_from_vector(data, size, icon_pixels(side));
}


BBitmap*
r5_file_icon_bitmap(const char* path, float side)
{
	int32 pixels = icon_pixels(side);
	if (path == NULL || path[0] == '\0' || pixels < 1)
		return NULL;

	BNode node(path);
	if (node.InitCheck() != B_OK)
		return NULL;

	BBitmap* bitmap = new BBitmap(BRect(0, 0, pixels - 1, pixels - 1),
		B_RGBA32);
	BNodeInfo info(&node);
	if (bitmap->InitCheck() != B_OK
		|| info.GetTrackerIcon(bitmap, static_cast<icon_size>(pixels))
			!= B_OK) {
		delete bitmap;
		return NULL;
	}
	return bitmap;
}


BBitmap*
r5_mime_icon_bitmap(const char* type, float side)
{
	if (type == NULL || type[0] == '\0')
		return NULL;

	BMimeType mime(type);
	uint8* data = NULL;
	size_t size = 0;
	if (mime.InitCheck() != B_OK || mime.GetIcon(&data, &size) != B_OK
		|| data == NULL || size == 0) {
		delete[] data;
		return NULL;
	}

	BBitmap* bitmap = bitmap_from_vector(data, size, icon_pixels(side));
	delete[] data;
	return bitmap;
}


status_t
r5_button_set_icon(BButton* button, r5_icon which, float buttonHeight)
{
	float side = icon_side_for_button(buttonHeight);
	return apply_button_bitmap(button, r5_icon_bitmap(which, side),
		buttonHeight);
}


status_t
r5_button_set_vector(BButton* button, const uint8* data, size_t size,
	float buttonHeight)
{
	float side = icon_side_for_button(buttonHeight);
	return apply_button_bitmap(button,
		r5_vector_icon_bitmap(data, size, side), buttonHeight);
}


status_t
r5_button_set_file_icon(BButton* button, const char* path,
	float buttonHeight)
{
	float side = icon_side_for_button(buttonHeight);
	return apply_button_bitmap(button, r5_file_icon_bitmap(path, side),
		buttonHeight);
}


status_t
r5_button_set_mime_icon(BButton* button, const char* type,
	float buttonHeight)
{
	float side = icon_side_for_button(buttonHeight);
	return apply_button_bitmap(button, r5_mime_icon_bitmap(type, side),
		buttonHeight);
}


status_t
r5_button_set_lock(BButton* button, bool locked, float buttonHeight)
{
	return r5_button_set_icon(button,
		locked ? R5_ICON_LOCKED : R5_ICON_UNLOCKED, buttonHeight);
}


// #pragma mark - line glyphs


// The glyphs are drawn on a 24 x 24 grid, with a 2.2 unit pen and round
// ends. The shapes follow the common open line symbols for power,
// restart, clock, and show or hide password.
static const float kGlyphGrid = 24.0f;

// A glyph in a bitmap is painted at this many times its size and filtered
// down, so arcs and diagonals are smooth at button size (12 to 16 pixels).
static const int32 kGlyphSupersample = 4;
static const int32 kGlyphSupersampleMax = 128;


struct glyph_space {
	BRect	frame;
	float	scale;
	// Bitmap pixels per final pixel; 0 for a glyph drawn straight into a
	// view, which is not snapped.
	float	factor;
	// Moves the glyph so grid 12 lies where a line of the pen is sharp.
	float	offsetX;
	float	offsetY;
	// 0.5 when the pen is an odd number of final pixels: its center then
	// lies on a pixel center.
	float	half;

	glyph_space()
		:
		scale(1),
		factor(0),
		offsetX(0),
		offsetY(0),
		half(0)
	{
	}

	BPoint Map(float x, float y) const
	{
		return BPoint(frame.left + x * scale + offsetX,
			frame.top + y * scale + offsetY);
	}

	float Size(float v) const
	{
		return v * scale;
	}

	// A coordinate of a straight horizontal or vertical stroke, put on the
	// final pixel grid.
	float Snap(float v) const
	{
		if (factor <= 0)
			return v;
		return (floorf(v / factor - half + 0.5f) + half) * factor;
	}
};


static void
glyph_pen(BView* view, glyph_space& space, float width)
{
	// The pen keeps the weight of the grid (at least one final pixel); only
	// where its center lies follows the whole pixels.
	float factor = space.factor > 0 ? space.factor : 1;
	float pixels = std::max(1.0f, space.Size(width) / factor);
	view->SetPenSize(pixels * factor);
	space.half = ((int32)roundf(pixels) % 2) != 0 ? 0.5f : 0.0f;
}


static void
glyph_arc(BView* view, const glyph_space& space, float cx, float cy,
	float radius, float startAngle, float arcAngle)
{
	// One open polygon in the same coordinates as glyph_line(), so a ring
	// and a line through its center line up. StrokeArc() places the arc
	// by its bounding rectangle, half a pixel off from a line.
	const int32 kMaxPoints = 65;
	int32 count = (int32)ceilf(fabsf(arcAngle) / 360.0f * 64) + 1;
	if (count < 2)
		count = 2;
	if (count > kMaxPoints)
		count = kMaxPoints;
	BPoint points[kMaxPoints];
	for (int32 i = 0; i < count; i++) {
		float angle = (startAngle + arcAngle * i / (count - 1)) * M_PI / 180;
		points[i] = space.Map(cx + radius * cosf(angle),
			cy - radius * sinf(angle));
	}
	view->StrokePolygon(points, count, fabsf(arcAngle) >= 360.0f);
}


static void
glyph_line(BView* view, const glyph_space& space, float x1, float y1,
	float x2, float y2)
{
	BPoint a = space.Map(x1, y1);
	BPoint b = space.Map(x2, y2);
	if (x1 == x2)
		a.x = b.x = space.Snap(a.x);
	if (y1 == y2)
		a.y = b.y = space.Snap(a.y);
	view->StrokeLine(a, b);
}


static void
glyph_polygon(BView* view, const glyph_space& space, const float* coords,
	int32 count, bool closed)
{
	// Like glyph_line(): a straight horizontal or vertical edge is put on
	// the pixel grid, the other edges stay where the grid puts them.
	const int32 kMaxPoints = 10;
	if (count < 2 || count > kMaxPoints)
		return;
	BPoint points[kMaxPoints];
	for (int32 i = 0; i < count; i++)
		points[i] = space.Map(coords[i * 2], coords[i * 2 + 1]);
	for (int32 i = 0; i < count; i++) {
		for (int32 side = -1; side <= 1; side += 2) {
			int32 j = i + side;
			if (j < 0 || j >= count) {
				if (!closed)
					continue;
				j = (j + count) % count;
			}
			if (coords[i * 2] == coords[j * 2])
				points[i].x = space.Snap(space.Map(coords[i * 2], 0).x);
			if (coords[i * 2 + 1] == coords[j * 2 + 1])
				points[i].y = space.Snap(space.Map(0, coords[i * 2 + 1]).y);
		}
	}
	view->StrokePolygon(points, count, closed);
}


static void
glyph_eye(BView* view, const glyph_space& space)
{
	// The outline is two arcs that meet at the corners (1, 12) and
	// (23, 12): the upper lid reaches y 4.5, the lower lid y 19.5. Arcs,
	// because a stroked BShape is not drawn on every app_server path.
	glyph_arc(view, space, 12, 16.32f, 11.82f, 21.4f, 137.2f);
	glyph_arc(view, space, 12, 7.68f, 11.82f, 201.4f, 137.2f);

	glyph_arc(view, space, 12, 12, 3, 0, 360);
}


static void
glyph_box(BView* view, const glyph_space& space, float left, float top,
	float right, float bottom)
{
	const float coords[8] = { left, top, right, top, right, bottom,
		left, bottom };
	glyph_polygon(view, space, coords, 4, true);
}


static void
glyph_wifi(BView* view, const glyph_space& space, int32 steps)
{
	// the dot and three arcs of the mockup: M2.5 9a14 14 0 0 1 19 0,
	// M5.5 12.5a9.5 9.5 0 0 1 13 0, M8.7 16a5 5 0 0 1 6.6 0, and a dot of
	// 1.4 at (12, 19.2); \a steps of them, the dot first
	if (steps >= 1) {
		BPoint center = space.Map(12, 19.2f);
		float radius = space.Size(1.4f);
		view->FillEllipse(center, radius, radius);
	}
	if (steps >= 2)
		glyph_arc(view, space, 12, 19.76f, 5, 48.7f, 82.6f);
	if (steps >= 3)
		glyph_arc(view, space, 12, 19.43f, 9.5f, 46.8f, 86.4f);
	if (steps >= 4)
		glyph_arc(view, space, 12, 19.28f, 14, 47.3f, 85.4f);
}


static void
glyph_paint(BView* view, r5_glyph which, BRect frame, float factor)
{
	// factor: bitmap pixels per final pixel, or 0 when drawing straight
	// into a view (no snapping)
	glyph_space space;
	float side = std::min(frame.Width(), frame.Height());
	space.scale = side / kGlyphGrid;
	space.factor = factor;
	space.frame = BRect(frame.left + (frame.Width() - side) / 2,
		frame.top + (frame.Height() - side) / 2, 0, 0);
	space.frame.right = space.frame.left + side;
	space.frame.bottom = space.frame.top + side;

	glyph_pen(view, space, 2.2f);
	view->SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);

	// The center of the grid where a stroke of this pen is sharp, so the
	// stem of the power symbol and its ring land on the same pixels.
	BPoint center = space.Map(12, 12);
	space.offsetX = space.Snap(center.x) - center.x;
	space.offsetY = space.Snap(center.y) - center.y;

	switch (which) {
		case R5_GLYPH_POWER:
			// An open ring with the gap at the top, and the stem.
			glyph_arc(view, space, 12, 13, 9, 135, 270);
			glyph_line(view, space, 12, 2, 12, 12);
			break;

		case R5_GLYPH_RESTART:
		{
			// A ring that is open at the upper right, with the arrow
			// head on its upper end: a filled triangle, so it stays one
			// clear point at button size.
			glyph_arc(view, space, 12, 12, 9.5f, 30, 305);
			BPoint head[3] = {
				space.Map(21.5f, 2), space.Map(21.5f, 9.5f), space.Map(14, 9.5f)
			};
			view->FillPolygon(head, 3);
			break;
		}

		case R5_GLYPH_CLOCK:
			glyph_arc(view, space, 12, 12, 10, 0, 360);
			glyph_line(view, space, 12, 6, 12, 12);
			glyph_line(view, space, 12, 12, 16, 14);
			break;

		case R5_GLYPH_EYE:
			glyph_eye(view, space);
			break;

		case R5_GLYPH_EYE_OFF:
		{
			// The eye, with a band cut out around the slash, then the
			// slash itself.
			view->PushState();
			BShape band;
			float w = 2.4f;
			band.MoveTo(space.Map(1 - w, 1 + w));
			band.LineTo(space.Map(1 + w, 1 - w));
			band.LineTo(space.Map(23 + w, 23 - w));
			band.LineTo(space.Map(23 - w, 23 + w));
			band.Close();
			view->ClipToInverseShape(&band);
			glyph_eye(view, space);
			view->PopState();
			glyph_line(view, space, 2, 2, 22, 22);
			break;
		}

		case R5_GLYPH_LOG_OUT:
			// An open door frame on the left, an arrow out to the right.
			glyph_line(view, space, 9, 3, 4, 3);
			glyph_line(view, space, 4, 3, 4, 21);
			glyph_line(view, space, 4, 21, 9, 21);
			glyph_line(view, space, 9, 12, 21, 12);
			glyph_line(view, space, 16, 7, 21, 12);
			glyph_line(view, space, 21, 12, 16, 17);
			break;

		case R5_GLYPH_BLUETOOTH:
		{
			// The Bluetooth rune: the stem, and the two arrow heads that
			// cross it, as one line, in the tray's weight.
			glyph_pen(view, space, 1.6f);
			const float points[12] = {
				7, 7.5f, 17, 16.5f, 12, 21, 12, 3, 17, 7.5f, 7, 16.5f
			};
			glyph_polygon(view, space, points, 6, false);
			break;
		}

		// The four face button symbols of a PlayStation-style game
		// controller (docs/GAME-CONTROLLERS.md): plain geometric shapes in
		// the same pen, no logo.
		case R5_GLYPH_CROSS:
			glyph_line(view, space, 5, 5, 19, 19);
			glyph_line(view, space, 19, 5, 5, 19);
			break;

		case R5_GLYPH_CIRCLE:
			glyph_arc(view, space, 12, 12, 8, 0, 360);
			break;

		case R5_GLYPH_SQUARE:
		{
			glyph_box(view, space, 5, 5, 19, 19);
			break;
		}

		case R5_GLYPH_TRIANGLE:
		{
			const float points[6] = { 12, 4, 20.5f, 19, 3.5f, 19 };
			glyph_polygon(view, space, points, 3, true);
			break;
		}

		// The Deskbar tray symbols: a pen of 2 on the grid, as the mockup
		// (Design canvas "R5 Deskbar styles", 22 Nov 2026) draws them
		case R5_GLYPH_WIFI:
			glyph_pen(view, space, 1.6f);
			glyph_wifi(view, space, 4);
			break;

		case R5_GLYPH_VOLUME:
		case R5_GLYPH_VOLUME_OFF:
		{
			glyph_pen(view, space, 1.6f);
			// the speaker: M4 9.5h4l5-4v13l-5-4H4z, filled
			BPoint body[6] = {
				space.Map(4, 9.5f), space.Map(8, 9.5f), space.Map(13, 5.5f),
				space.Map(13, 18.5f), space.Map(8, 14.5f), space.Map(4, 14.5f)
			};
			view->FillPolygon(body, 6);
			if (which == R5_GLYPH_VOLUME) {
				// one wave: M16.5 9a4.5 4.5 0 0 1 0 6
				glyph_arc(view, space, 13.15f, 12, 4.5f, -41.8f, 83.6f);
			} else {
				// muted: a cross where the wave was
				glyph_line(view, space, 16, 9.5f, 21, 14.5f);
				glyph_line(view, space, 21, 9.5f, 16, 14.5f);
			}
			break;
		}

		case R5_GLYPH_NETWORK:
		case R5_GLYPH_NETWORK_OFF:
		{
			// three boxes on a wire, the common wired-network symbol; a
			// thinner line and larger boxes, so they stay open at tray size
			// (external review A5)
			glyph_pen(view, space, 1.6f);
			glyph_box(view, space, 8.5f, 2, 15.5f, 9);
			glyph_box(view, space, 2, 15, 9, 22);
			glyph_box(view, space, 15, 15, 22, 22);
			glyph_line(view, space, 12, 9, 12, 12);
			glyph_line(view, space, 5.5f, 12, 18.5f, 12);
			glyph_line(view, space, 5.5f, 12, 5.5f, 15);
			glyph_line(view, space, 18.5f, 12, 18.5f, 15);
			if (which == R5_GLYPH_NETWORK_OFF)
				glyph_line(view, space, 2.5f, 2.5f, 21.5f, 21.5f);
			break;
		}

		case R5_GLYPH_AIRPLAY:
		{
			// the tray's line weight, 1.6 (external review A5)
			glyph_pen(view, space, 1.6f);
			// a screen open at the bottom, and the triangle under it
			const float screen[12] = { 6, 17, 3, 17, 3, 4, 21, 4, 21, 17,
				18, 17 };
			glyph_polygon(view, space, screen, 6, false);
			const float triangle[6] = { 12, 14.5f, 17, 20.5f, 7, 20.5f };
			glyph_polygon(view, space, triangle, 3, true);
			break;
		}

		case R5_GLYPH_MAIL:
		case R5_GLYPH_MAIL_NEW:
		{
			glyph_pen(view, space, 1.6f);
			float right = which == R5_GLYPH_MAIL_NEW ? 19.5f : 21.5f;
			float top = which == R5_GLYPH_MAIL_NEW ? 7.5f : 5.5f;
			glyph_box(view, space, 2.5f, top, right, 19.5f);
			const float flap[6] = { 2.5f, top + 1.5f, (2.5f + right) / 2,
				top + 7.5f, right, top + 1.5f };
			glyph_polygon(view, space, flap, 3, false);
			if (which == R5_GLYPH_MAIL_NEW) {
				// a new message: a filled dot at the corner
				BPoint center = space.Map(19.5f, 5.5f);
				float radius = space.Size(3.5f);
				view->FillEllipse(center, radius, radius);
			}
			break;
		}

		case R5_GLYPH_SUN:
		{
			// the mockup's sun: a ring of 4 and eight rays of 2
			glyph_pen(view, space, 2.2f);
			glyph_arc(view, space, 12, 12, 4, 0, 360);
			glyph_line(view, space, 12, 2, 12, 4);
			glyph_line(view, space, 12, 20, 12, 22);
			glyph_line(view, space, 4.9f, 4.9f, 6.3f, 6.3f);
			glyph_line(view, space, 17.7f, 17.7f, 19.1f, 19.1f);
			glyph_line(view, space, 2, 12, 4, 12);
			glyph_line(view, space, 20, 12, 22, 12);
			glyph_line(view, space, 4.9f, 19.1f, 6.3f, 17.7f);
			glyph_line(view, space, 17.7f, 6.3f, 19.1f, 4.9f);
			break;
		}

		case R5_GLYPH_MOON:
		{
			// the mockup's crescent: M20 14.5 A8 8 0 0 1 9.5 4
			// a8 8 0 1 0 10.5 10.5 z
			glyph_pen(view, space, 2.2f);
			float radius = space.Size(8);
			BShape moon;
			moon.MoveTo(space.Map(20, 14.5f));
			moon.ArcTo(radius, radius, 0, false, false, space.Map(9.5f, 4));
			moon.ArcTo(radius, radius, 0, true, true, space.Map(20, 14.5f));
			moon.Close();
			view->StrokeShape(&moon);
			break;
		}

		case R5_GLYPH_BACK:
			glyph_line(view, space, 15, 5, 8, 12);
			glyph_line(view, space, 8, 12, 15, 19);
			break;

		case R5_GLYPH_FORWARD:
			glyph_line(view, space, 9, 5, 16, 12);
			glyph_line(view, space, 16, 12, 9, 19);
			break;

		case R5_GLYPH_RELOAD:
			glyph_arc(view, space, 12, 12, 8, 10, 300);
			glyph_line(view, space, 20, 4, 20, 11);
			glyph_line(view, space, 20, 11, 13, 11);
			break;

		case R5_GLYPH_STAR:
		{
			const float points[20] = {
				12, 3, 14.7f, 8.6f, 20.8f, 9.5f, 16.4f, 13.8f, 17.4f, 19.9f,
				12, 17, 6.6f, 19.9f, 7.6f, 13.8f, 3.2f, 9.5f, 9.3f, 8.6f
			};
			glyph_polygon(view, space, points, 10, true);
			break;
		}

		case R5_GLYPH_DOWNLOAD:
			glyph_line(view, space, 12, 4, 12, 15);
			glyph_line(view, space, 7, 10, 12, 15);
			glyph_line(view, space, 12, 15, 17, 10);
			glyph_line(view, space, 5, 20, 19, 20);
			break;

		case R5_GLYPH_MENU:
			glyph_line(view, space, 4, 7, 20, 7);
			glyph_line(view, space, 4, 12, 20, 12);
			glyph_line(view, space, 4, 17, 20, 17);
			break;

		case R5_GLYPH_LOCK:
			glyph_box(view, space, 5, 11, 19, 20);
			glyph_line(view, space, 8, 11, 8, 8);
			glyph_arc(view, space, 12, 8, 4, 180, -180);
			glyph_line(view, space, 16, 8, 16, 11);
			break;

		case R5_GLYPH_SEARCH:
			glyph_arc(view, space, 11, 11, 6, 0, 360);
			glyph_line(view, space, 15.5f, 15.5f, 20, 20);
			break;

		case R5_GLYPH_MASK:
			glyph_line(view, space, 3, 10, 12, 9);
			glyph_line(view, space, 12, 9, 21, 10);
			glyph_line(view, space, 21, 10, 16, 17);
			glyph_line(view, space, 16, 17, 12, 15);
			glyph_line(view, space, 12, 15, 8, 17);
			glyph_line(view, space, 8, 17, 3, 10);
			{
				BPoint eye = space.Map(8.5f, 12);
				float radius = space.Size(1);
				view->FillEllipse(eye, radius, radius);
				eye = space.Map(15.5f, 12);
				view->FillEllipse(eye, radius, radius);
			}
			break;

		case R5_GLYPH_PLUS:
			glyph_line(view, space, 12, 5, 12, 19);
			glyph_line(view, space, 5, 12, 19, 12);
			break;

		case R5_GLYPH_HOME:
			glyph_line(view, space, 4, 11, 12, 4);
			glyph_line(view, space, 12, 4, 20, 11);
			glyph_line(view, space, 6, 10, 6, 20);
			glyph_line(view, space, 6, 20, 18, 20);
			glyph_line(view, space, 18, 20, 18, 10);
			break;

		// Writan's toolbar: the stand-ins of docs/design/writan-mockup on
		// the 24 grid.
		case R5_GLYPH_UNDO:
		case R5_GLYPH_REDO:
		{
			// An arrow to the left and a hook back under it; Redo is the
			// mirror image.
			bool redo = which == R5_GLYPH_REDO;
			float m = redo ? -1 : 1;
			float o = redo ? 24 : 0;
			const float head[6] = { o + m * 7.5f, 6, o + m * 3, 10.5f,
				o + m * 7.5f, 15 };
			glyph_polygon(view, space, head, 3, false);
			glyph_line(view, space, o + m * 3, 10.5f, o + m * 14.25f, 10.5f);
			glyph_arc(view, space, o + m * 14.25f, 15.75f, 5.25f, 90,
				redo ? 180 : -180);
			glyph_line(view, space, o + m * 14.25f, 21, o + m * 10.5f, 21);
			break;
		}

		case R5_GLYPH_ALIGN_LEFT:
		case R5_GLYPH_ALIGN_CENTER:
		case R5_GLYPH_ALIGN_RIGHT:
		case R5_GLYPH_ALIGN_JUSTIFY:
		{
			// Four lines; the second and fourth are short and show where
			// the text sits.
			float shortLeft = 3;
			float shortRight = 15;
			if (which == R5_GLYPH_ALIGN_CENTER) {
				shortLeft = 6;
				shortRight = 18;
			} else if (which == R5_GLYPH_ALIGN_RIGHT) {
				shortLeft = 9;
				shortRight = 21;
			} else if (which == R5_GLYPH_ALIGN_JUSTIFY) {
				shortLeft = 3;
				shortRight = 21;
			}
			glyph_line(view, space, 3, 5, 21, 5);
			glyph_line(view, space, shortLeft, 10, shortRight, 10);
			glyph_line(view, space, 3, 15, 21, 15);
			glyph_line(view, space, shortLeft, 20, shortRight, 20);
			break;
		}

		case R5_GLYPH_BULLETED_LIST:
		{
			float radius = space.Size(1.6f);
			for (int32 row = 0; row < 3; row++) {
				float y = 6 + row * 6;
				view->FillEllipse(space.Map(4.5f, y), radius, radius);
				glyph_line(view, space, 9, y, 21, y);
			}
			break;
		}

		case R5_GLYPH_NUMBERED_LIST:
		{
			for (int32 row = 0; row < 3; row++)
				glyph_line(view, space, 9, 6 + row * 6, 21, 6 + row * 6);
			// a 1 and a 2
			glyph_line(view, space, 4, 3.5f, 4, 9);
			const float two[8] = { 2.5f, 14, 5.5f, 14, 2.5f, 19, 5.5f, 19 };
			glyph_polygon(view, space, two, 4, false);
			break;
		}

		case R5_GLYPH_TABLE:
			glyph_box(view, space, 3, 4.5f, 21, 19.5f);
			glyph_line(view, space, 3, 9.5f, 21, 9.5f);
			glyph_line(view, space, 3, 14.5f, 21, 14.5f);
			glyph_line(view, space, 9.5f, 4.5f, 9.5f, 19.5f);
			break;

		case R5_GLYPH_IMAGE:
		{
			glyph_box(view, space, 3, 4.5f, 21, 19.5f);
			glyph_arc(view, space, 9, 9.75f, 1.8f, 0, 360);
			const float hills[10] = { 3.75f, 18, 9.5f, 12.5f, 13.5f, 16,
				16, 13.75f, 20.25f, 18 };
			glyph_polygon(view, space, hills, 5, false);
			break;
		}

		case R5_GLYPH_HIGHLIGHT:
		{
			// A marker over the line it colours; the program draws the
			// colour under it.
			const float pen[10] = { 14.25f, 3.75f, 20.25f, 9.75f,
				11.25f, 18.75f, 5.25f, 18.75f, 5.25f, 12.75f };
			glyph_polygon(view, space, pen, 5, true);
			glyph_line(view, space, 3, 22, 21, 22);
			break;
		}

		case R5_GLYPH_PANEL:
			glyph_box(view, space, 3, 4, 21, 20);
			glyph_line(view, space, 15, 4, 15, 20);
			break;

		case R5_GLYPH_PREVIEW:
			// the back square, only where the front one does not cover it
			glyph_line(view, space, 3.5f, 3.5f, 14.5f, 3.5f);
			glyph_line(view, space, 14.5f, 3.5f, 14.5f, 9.5f);
			glyph_line(view, space, 3.5f, 3.5f, 3.5f, 14.5f);
			glyph_line(view, space, 3.5f, 14.5f, 9.5f, 14.5f);
			glyph_box(view, space, 9.5f, 9.5f, 20.5f, 20.5f);
			break;

		case R5_GLYPH_KEYBOARD:
			// The installer mockup's keyboard (20 by 14) on the 24 grid:
			// the body, two rows of four keys and the space bar.
			glyph_pen(view, space, 1.6f);
			glyph_box(view, space, 2.75f, 5.75f, 21.25f, 18.25f);
			for (int32 row = 0; row < 2; row++) {
				float y = row == 0 ? 9.5f : 12.5f;
				for (int32 key = 0; key < 4; key++) {
					float x = 6 + key * 3.5f;
					glyph_line(view, space, x, y, x + 1, y);
				}
			}
			glyph_line(view, space, 8, 15.3f, 16, 15.3f);
			break;

		case R5_GLYPH_TERMINAL:
		{
			// The recovery mockup's terminal (18 by 14) on the 24 grid:
			// the screen, the ">" prompt and the cursor line.
			glyph_pen(view, space, 1.6f);
			glyph_box(view, space, 3.75f, 5.75f, 20.25f, 18.25f);
			const float prompt[6] = { 7, 10, 9.5f, 12, 7, 14 };
			glyph_polygon(view, space, prompt, 3, false);
			glyph_line(view, space, 11.5f, 14.5f, 15.5f, 14.5f);
			break;
		}

		case R5_GLYPH_DRIVE:
			// The recovery mockup's drive (18 by 9): the body, the slot
			// and the light.
			glyph_pen(view, space, 1.6f);
			glyph_box(view, space, 3.75f, 7.75f, 20.25f, 16.75f);
			glyph_line(view, space, 7, 12.25f, 13, 12.25f);
			glyph_arc(view, space, 16.5f, 12.25f, 1, 0, 360);
			break;

		case R5_GLYPH_LINK:
		{
			// The mail mockup's link (docs/design/mail-mockup/sendan.html,
			// object G): two links of a chain on the diagonal. Each is a
			// short arc where it holds the other, a straight side and a
			// half circle at its outer end; the second is the first turned
			// half a circle around the middle of the grid.
			const float kHalf = 4.243f;
			for (int32 turn = 0; turn < 2; turn++) {
				float sign = turn == 0 ? 1 : -1;
				float offset = turn == 0 ? 0 : 180;
				glyph_arc(view, space, 12 + sign * 1, 12 - sign * 0.646f, 4,
					41.4f + offset, 97.2f);
				glyph_line(view, space, 12 + sign * 4, 12 + sign * 2,
					12 + sign * 7, 12 - sign * 1);
				glyph_arc(view, space, 12 + sign * 4, 12 - sign * 4, kHalf,
					-135 + offset, 180);
				glyph_line(view, space, 12 + sign * 1, 12 - sign * 7,
					12, 12 - sign * 6);
			}
			break;
		}

		case R5_GLYPH_PAPERCLIP:
			// An upright clip: the outer loop down the left, round the
			// bottom, up the right and round the top, then the inner loop
			// down to its own small bend.
			glyph_line(view, space, 8, 8, 8, 17);
			glyph_arc(view, space, 11.5f, 17, 3.5f, 180, 180);
			glyph_line(view, space, 15, 17, 15, 6);
			glyph_arc(view, space, 12.5f, 6, 2.5f, 0, 180);
			glyph_line(view, space, 10, 6, 10, 15);
			glyph_arc(view, space, 11.25f, 15, 1.25f, 180, 180);
			glyph_line(view, space, 12.5f, 15, 12.5f, 9);
			break;

		case R5_GLYPH_FLAG:
		{
			// A pole and a pennant with a notch in its free end.
			glyph_line(view, space, 6, 3, 6, 21);
			const float points[10] = {
				6, 4, 18, 4, 15, 8.5f, 18, 13, 6, 13
			};
			glyph_polygon(view, space, points, 5, true);
			break;
		}

		// The glyph row of Doubles (docs/design/DOUBLES.md), on the 24
		// grid of docs/design/doubles-mockup/demo.html.
		case R5_GLYPH_GRID:
			glyph_box(view, space, 3, 3, 21, 21);
			glyph_line(view, space, 9, 3, 9, 21);
			glyph_line(view, space, 15, 3, 15, 21);
			glyph_line(view, space, 3, 9, 21, 9);
			glyph_line(view, space, 3, 15, 21, 15);
			break;

		case R5_GLYPH_TROPHY:
			// The bowl, the two handles, the stem and the foot.
			glyph_line(view, space, 7, 4, 17, 4);
			glyph_line(view, space, 7, 4, 7, 9);
			glyph_arc(view, space, 12, 9, 5, 180, 180);
			glyph_line(view, space, 17, 9, 17, 4);
			glyph_line(view, space, 7, 6, 4, 6);
			glyph_arc(view, space, 7, 7, 3, 160, 110);
			glyph_line(view, space, 17, 6, 20, 6);
			glyph_arc(view, space, 17, 7, 3, 20, -110);
			glyph_line(view, space, 12, 14, 12, 18);
			glyph_line(view, space, 8, 21, 16, 21);
			break;

		case R5_GLYPH_MORE:
		{
			float radius = space.Size(1.6f);
			for (int32 dot = 0; dot < 3; dot++)
				view->FillEllipse(space.Map(5 + dot * 7.0f, 12), radius, radius);
			break;
		}

		// The glyph row of Sudoku (docs/design/SUDOKU.md), on the 24 grid
		// of docs/design/sudoku-mockup/demo.html.
		case R5_GLYPH_PENCIL:
		{
			// The body from the point at the lower left to the end at the
			// upper right, and the line where the end begins.
			const float body[10] = { 4, 20, 8, 20, 19, 9, 15, 5, 4, 16 };
			glyph_polygon(view, space, body, 5, true);
			glyph_line(view, space, 13, 7, 17, 11);
			break;
		}

		case R5_GLYPH_LIGHT_BULB:
		{
			// The glass, round over the top, its neck, and the two lines
			// of the screw base.
			glyph_arc(view, space, 12, 9, 6, -54.5f, 289);
			const float neck[8] = { 8.5f, 13.9f, 9.5f, 16, 14.5f, 16,
				15.5f, 13.9f };
			glyph_polygon(view, space, neck, 4, false);
			glyph_line(view, space, 9, 18, 15, 18);
			glyph_line(view, space, 10, 21, 14, 21);
			break;
		}

		// Patience (docs/design/PATIENCE.md): the card of the moves.
		case R5_GLYPH_CARD:
		{
			glyph_box(view, space, 6, 3, 18, 21);
			const float pip[8] = { 12, 8, 15, 12, 12, 16, 9, 12 };
			glyph_polygon(view, space, pip, 4, true);
			break;
		}

		// The Deskbar menu (docs/design/DESKBAR-MENU.md): Switch user. The
		// person in front at the left, the shoulders of the one behind
		// going behind them.
		case R5_GLYPH_PEOPLE:
			glyph_arc(view, space, 9, 8, 3.5f, 0, 360);
			glyph_arc(view, space, 9, 21, 6.5f, 0, 180);
			glyph_arc(view, space, 16.5f, 7.5f, 3, 0, 360);
			glyph_arc(view, space, 17, 19, 5, 0, 115);
			break;

		case R5_GLYPH_TV:
			glyph_pen(view, space, 1.6f);
			glyph_box(view, space, 3, 4, 21, 17);
			glyph_line(view, space, 8, 20.5f, 16, 20.5f);
			break;

		case R5_GLYPH_COMPUTER:
			glyph_pen(view, space, 1.6f);
			glyph_box(view, space, 5, 5, 19, 15);
			glyph_line(view, space, 2.5f, 19, 21.5f, 19);
			break;

		case R5_GLYPH_SPEAKER:
			glyph_pen(view, space, 1.6f);
			glyph_box(view, space, 6, 3, 18, 21);
			glyph_arc(view, space, 12, 14.5f, 3.4f, 0, 360);
			glyph_arc(view, space, 12, 7, 0.6f, 0, 360);
			break;

		case R5_GLYPH_PLAY:
		{
			glyph_pen(view, space, 1.6f);
			const float points[6] = { 7.5f, 5, 18.5f, 12, 7.5f, 19 };
			glyph_polygon(view, space, points, 3, true);
			break;
		}

		case R5_GLYPH_PAUSE:
			glyph_pen(view, space, 1.6f);
			glyph_line(view, space, 8.5f, 5.5f, 8.5f, 18.5f);
			glyph_line(view, space, 15.5f, 5.5f, 15.5f, 18.5f);
			break;

		case R5_GLYPH_PREVIOUS:
		case R5_GLYPH_NEXT:
		{
			glyph_pen(view, space, 1.6f);
			const bool next = which == R5_GLYPH_NEXT;
			const float bar = next ? 18 : 6;
			const float points[6] = { 24 - bar, 5.5f, 24 - bar, 18.5f,
				next ? 15.0f : 9.0f, 12 };
			glyph_line(view, space, bar, 5.5f, bar, 18.5f);
			glyph_polygon(view, space, points, 3, true);
			break;
		}

		case R5_GLYPH_FULL_SCREEN:
		case R5_GLYPH_LEAVE_FULL_SCREEN:
		{
			// Four corners: to the outside, or back to the middle.
			glyph_pen(view, space, 1.6f);
			const bool leave = which == R5_GLYPH_LEAVE_FULL_SCREEN;
			const float corner = leave ? 9 : 4;
			const float end = leave ? 4 : 9;
			for (int32 i = 0; i < 4; i++) {
				const bool right = (i & 1) != 0;
				const bool bottom = (i & 2) != 0;
				const float x = right ? 24 - corner : corner;
				const float y = bottom ? 24 - corner : corner;
				const float points[6] = { x, bottom ? 24 - end : end, x, y,
					right ? 24 - end : end, y };
				glyph_polygon(view, space, points, 3, false);
			}
			break;
		}

		default:
			break;
	}
}


// Paints the glyph into `paint` of a new transparent B_RGBA32 bitmap of
// `bounds`, `factor` times as large. The coverage stays in the alpha
// channel.
static BBitmap*
glyph_paint_bitmap(r5_glyph which, BRect paint, BRect bounds,
	rgb_color color, int32 factor)
{
	BRect large(0, 0, (bounds.IntegerWidth() + 1) * factor - 1,
		(bounds.IntegerHeight() + 1) * factor - 1);
	BBitmap* bitmap = new(std::nothrow) BBitmap(large,
		B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK) {
		delete bitmap;
		return NULL;
	}
	memset(bitmap->Bits(), 0, bitmap->BitsLength());

	// Subpixel precise: the points of an arc are not cut to whole pixels.
	// The pixel grid of the final size is kept by glyph_space::Snap().
	BView* view = new BView(large, "glyph", B_FOLLOW_NONE,
		B_SUBPIXEL_PRECISE);
	bitmap->AddChild(view);
	if (bitmap->Lock()) {
		color.alpha = 255;
		view->SetHighColor(color);
		// Composite keeps the coverage in the alpha channel, so the
		// edges stay smooth on any background.
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_COMPOSITE);
		BRect frame(paint.left * factor, paint.top * factor,
			paint.right * factor, paint.bottom * factor);
		glyph_paint(view, which, frame, factor);
		view->Sync();
		bitmap->RemoveChild(view);
		bitmap->Unlock();
	} else
		bitmap->RemoveChild(view);
	delete view;
	return bitmap;
}


// Paints the glyph into `paint` of a new transparent B_RGBA32 bitmap of
// `bounds`: kGlyphSupersample times as large, then each block of pixels
// averaged into one (a box filter), so arcs are smooth and the lines that
// were put on the pixel grid stay sharp.
static BBitmap*
glyph_render(r5_glyph which, BRect paint, BRect bounds, rgb_color color)
{
	// The last glyph of enum r5_glyph; update it with every new glyph.
	if (which < R5_GLYPH_POWER || which > R5_GLYPH_PEOPLE)
		return NULL;

	int32 width = bounds.IntegerWidth() + 1;
	int32 height = bounds.IntegerHeight() + 1;
	int32 factor = kGlyphSupersample;
	if (width > kGlyphSupersampleMax || height > kGlyphSupersampleMax)
		factor = 1;

	BBitmap* large = glyph_paint_bitmap(which, paint, bounds, color, factor);
	if (large == NULL)
		return NULL;
	if (factor == 1) {
		// without the view: a bitmap that takes views has no sharp picture
		BBitmap* plain = new(std::nothrow) BBitmap(*large, (uint32)0);
		delete large;
		if (plain != NULL && plain->InitCheck() != B_OK) {
			delete plain;
			return NULL;
		}
		return plain;
	}

	BBitmap* bitmap = new(std::nothrow) BBitmap(bounds, 0, B_RGBA32);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK) {
		delete bitmap;
		delete large;
		return NULL;
	}
	memset(bitmap->Bits(), 0, bitmap->BitsLength());

	const uint8* source = (const uint8*)large->Bits();
	int32 sourceRow = large->BytesPerRow();
	uint8* target = (uint8*)bitmap->Bits();
	int32 targetRow = bitmap->BytesPerRow();
	int32 samples = factor * factor;
	for (int32 y = 0; y < height; y++) {
		for (int32 x = 0; x < width; x++) {
			uint32 sum = 0;
			for (int32 sy = 0; sy < factor; sy++) {
				const uint8* line = source + (y * factor + sy) * sourceRow
					+ x * factor * 4;
				for (int32 sx = 0; sx < factor; sx++)
					sum += line[sx * 4 + 3];
			}
			uint8 alpha = (uint8)((sum + samples / 2) / samples);
			if (alpha == 0)
				continue;
			// B_RGBA32 is blue, green, red, alpha in memory
			uint8* pixel = target + y * targetRow + x * 4;
			pixel[0] = color.blue;
			pixel[1] = color.green;
			pixel[2] = color.red;
			pixel[3] = alpha;
		}
	}
	delete large;
	return bitmap;
}


// glyph_render(), with the sharp picture for a scaled desktop: the lines are
// put on the pixels of the screen, not enlarged.
static BBitmap*
glyph_bitmap(r5_glyph which, BRect paint, BRect bounds, rgb_color color)
{
	BBitmap* bitmap = glyph_render(which, paint, bounds, color);
	float scale = r5_sharp_scale();
	if (bitmap == NULL || scale == 1.0f)
		return bitmap;

	float width = bounds.IntegerWidth() + 1;
	float height = bounds.IntegerHeight() + 1;
	BRect sharpBounds(0, 0, floorf(width * scale) - 1,
		floorf(height * scale) - 1);
	float byX = (sharpBounds.Width() + 1) / width;
	float byY = (sharpBounds.Height() + 1) / height;
	BBitmap* sharp = glyph_render(which, BRect(paint.left * byX,
		paint.top * byY, paint.right * byX, paint.bottom * byY), sharpBounds,
		color);
	if (sharp != NULL)
		r5_bitmap_set_sharp(bitmap, sharp);
	return bitmap;
}


void
r5_glyph_draw(BView* view, r5_glyph which, BRect frame, rgb_color color)
{
	if (view == NULL || !frame.IsValid())
		return;

	color.alpha = 255;

	// The glyph is painted into a bitmap first and drawn from there. Drawn
	// straight into the view, its shapes take the subpixel antialiasing
	// of the CPU mode (app_server Painter, with the subpixel setting on)
	// and get colored fringes; the bitmap's alpha composite does not.
	BPoint origin(floorf(frame.left), floorf(frame.top));
	BRect bounds(0, 0, ceilf(frame.right) - origin.x,
		ceilf(frame.bottom) - origin.y);
	BBitmap* bitmap = glyph_bitmap(which,
		frame.OffsetByCopy(-origin.x, -origin.y), bounds, color);
	if (bitmap != NULL) {
		view->PushState();
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		view->DrawBitmap(bitmap, origin);
		view->PopState();
		delete bitmap;
		return;
	}

	view->PushState();
	view->SetHighColor(color);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
	glyph_paint(view, which, frame, 0);
	view->PopState();
}


BBitmap*
r5_glyph_bitmap(r5_glyph which, float side, rgb_color color)
{
	int32 pixels = icon_pixels(side);
	if (pixels < 1)
		return NULL;

	return glyph_bitmap(which, BRect(0, 0, pixels, pixels),
		BRect(0, 0, pixels - 1, pixels - 1), color);
}


status_t
r5_button_set_glyph(BButton* button, r5_glyph which)
{
	if (button == NULL)
		return B_BAD_VALUE;

	BFont font;
	button->GetFont(&font);
	float side = floorf(font.Size() * 1.15f + 0.5f);
	BBitmap* glyph = r5_glyph_bitmap(which, side,
		ui_color(B_CONTROL_TEXT_COLOR));
	if (glyph == NULL)
		return B_NO_MEMORY;

	status_t status = button->SetIcon(glyph);
	delete glyph;
	return status;
}


// #pragma mark - Level glyphs


static const int32 kLevelSteps = 4;


static rgb_color
level_tint(rgb_color foreground, rgb_color background, float amount)
{
	// amount is the share of the foreground color (R5WiFiGlyphs.h used the
	// same mix before it moved here).
	return mix_color(background, foreground, (uint8)(255 * amount));
}


static void
level_colors(rgb_color foreground, rgb_color background, r5_level_style style,
	rgb_color& filled, rgb_color& empty)
{
	filled = foreground;
	empty = level_tint(foreground, background, 0.25f);
	if (style == R5_LEVEL_STYLE_DISABLED) {
		filled = level_tint(foreground, background, 0.45f);
		empty = level_tint(foreground, background, 0.2f);
	} else if (style == R5_LEVEL_STYLE_OFF)
		filled = empty = level_tint(foreground, background, 0.45f);
}


static void
level_signal(BView* view, BRect frame, int32 level, rgb_color filled,
	rgb_color empty, bool outline)
{
	// The geometry of DrawWiFiSignalBars() as it shipped, so the Wi-Fi list
	// and the Deskbar replicant draw the same pixels after the move.
	float gap = std::max(1.0f, floorf(frame.Width() / 12));
	float width = floorf((frame.Width() + 1 - gap * (kLevelSteps - 1))
		/ kLevelSteps);
	if (width < 1)
		width = 1;
	float totalWidth = width * kLevelSteps + gap * (kLevelSteps - 1);
	float left = floorf(frame.left + (frame.Width() + 1 - totalWidth) / 2);
	float bottom = floorf(frame.bottom);
	float height = frame.Height() + 1;

	for (int32 i = 0; i < kLevelSteps; i++) {
		float barHeight = std::max(2.0f,
			floorf(height * (i + 1) / kLevelSteps));
		BRect bar(left, bottom - barHeight + 1, left + width - 1, bottom);
		view->SetHighColor(i < level ? filled : empty);
		if (outline)
			view->StrokeRect(bar);
		else
			view->FillRect(bar);
		left += width + gap;
	}
}


static void
level_battery(BView* view, BRect frame, int32 level, rgb_color filled,
	rgb_color empty, bool outline)
{
	// A body twice as wide as it is high, centered, with a cap on the right
	// and four segments inside a one-pixel margin.
	float height = floorf(std::min(frame.Height() + 1,
		(frame.Width() + 1) / 2));
	if (height < 5)
		height = 5;
	float capWidth = std::max(1.0f, floorf(height / 5));
	float bodyWidth = floorf(height * 2) - capWidth;
	float left = floorf(frame.left + (frame.Width() + 1 - bodyWidth
		- capWidth) / 2);
	float top = floorf(frame.top + (frame.Height() + 1 - height) / 2);
	BRect body(left, top, left + bodyWidth - 1, top + height - 1);
	float capHeight = std::max(1.0f, floorf(height / 2));
	float capTop = floorf(body.top + (height - capHeight) / 2);
	BRect cap(body.right + 1, capTop, body.right + capWidth,
		capTop + capHeight - 1);

	// The outline is always in the filled color, so an empty battery still
	// shows; only the segments go faint.
	view->SetHighColor(filled);
	view->StrokeRect(body);
	view->FillRect(cap);

	BRect inside = body.InsetByCopy(2, 2);
	if (!inside.IsValid())
		return;
	float gap = 1;
	float segment = floorf((inside.Width() + 1 - gap * (kLevelSteps - 1))
		/ kLevelSteps);
	if (segment < 1)
		segment = 1;
	float x = inside.left;
	for (int32 i = 0; i < kLevelSteps; i++) {
		BRect cell(x, inside.top, std::min(x + segment - 1, inside.right),
			inside.bottom);
		if (cell.IsValid()) {
			view->SetHighColor(i < level ? filled : empty);
			if (outline)
				view->StrokeRect(cell);
			else
				view->FillRect(cell);
		}
		x += segment + gap;
	}
}


static void
level_symbol(BView* view, r5_level_glyph which, BRect frame, int32 level,
	rgb_color filled, rgb_color empty)
{
	// line symbols in the pen of the tray glyphs: the empty steps faint
	glyph_space space;
	float side = std::min(frame.Width(), frame.Height());
	space.scale = side / kGlyphGrid;
	space.frame = BRect(frame.left + (frame.Width() - side) / 2,
		frame.top + (frame.Height() - side) / 2, 0, 0);
	space.frame.right = space.frame.left + side;
	space.frame.bottom = space.frame.top + side;
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
	view->SetPenSize(std::max(1.0f, space.Size(2)));
	view->SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);

	if (which == R5_LEVEL_WIFI) {
		// the faint arcs first, then the filled ones over them
		view->SetHighColor(empty);
		glyph_wifi(view, space, kLevelSteps);
		view->SetHighColor(filled);
		glyph_wifi(view, space, level);
		return;
	}

	// the battery of the mockup: a body of 17 x 10 with corners of 2, a cap
	// line, and a fill of up to 10 x 5 inside
	view->SetHighColor(filled);
	BRect body(space.Map(2.5f, 7).x, space.Map(2.5f, 7).y,
		space.Map(19.5f, 17).x, space.Map(19.5f, 17).y);
	float radius = space.Size(2);
	view->StrokeRoundRect(body, radius, radius);
	glyph_line(view, space, 21.5f, 10.5f, 21.5f, 13.5f);
	if (level > 0) {
		float width = 12.0f * level / kLevelSteps;
		BRect fill(space.Map(5, 9.5f).x, space.Map(5, 9.5f).y,
			space.Map(5 + width, 14.5f).x, space.Map(5, 14.5f).y);
		float inner = space.Size(1);
		view->FillRoundRect(fill, inner, inner);
	}
}


void
r5_level_glyph_draw(BView* view, r5_level_glyph which, BRect frame,
	int32 level, rgb_color foreground, rgb_color background,
	r5_level_style style)
{
	if (view == NULL || !frame.IsValid())
		return;
	if (level < 0)
		level = 0;
	if (level > kLevelSteps)
		level = kLevelSteps;

	rgb_color filled;
	rgb_color empty;
	level_colors(foreground, background, style, filled, empty);
	bool outline = style == R5_LEVEL_STYLE_OFF;

	view->PushState();
	view->SetDrawingMode(B_OP_COPY);
	switch (which) {
		case R5_LEVEL_SIGNAL:
			level_signal(view, frame, level, filled, empty, outline);
			break;
		case R5_LEVEL_BATTERY:
			level_battery(view, frame, level, filled, empty, outline);
			break;
		case R5_LEVEL_WIFI:
		case R5_LEVEL_BATTERY_SYMBOL:
			level_symbol(view, which, frame, level, filled, empty);
			break;
	}
	view->PopState();
}


status_t
r5_icon_apply_overlay(BBitmap* icon, const uint8* data, size_t size,
	float fraction)
{
	return r5_icon_apply_overlay_at(icon, data, size, fraction,
		R5_ICON_CORNER_BOTTOM_RIGHT);
}


static status_t
blend_overlay(BBitmap* icon, const uint8* data, size_t size, float fraction,
	r5_icon_corner corner)
{
	int32 width = icon->Bounds().IntegerWidth() + 1;
	int32 height = icon->Bounds().IntegerHeight() + 1;
	int32 side = std::max((int32)1,
		(int32)roundf(std::min(width, height) * fraction));
	BBitmap overlay(BRect(0, 0, side - 1, side - 1), B_BITMAP_NO_SERVER_LINK,
		B_RGBA32);
	status_t status = overlay.InitCheck();
	if (status != B_OK)
		return status;
	status = BIconUtils::GetVectorIcon(data, size, &overlay);
	if (status != B_OK)
		return status;

	// Blended over the chosen corner.
	bool right = corner == R5_ICON_CORNER_TOP_RIGHT
		|| corner == R5_ICON_CORNER_BOTTOM_RIGHT;
	bool bottom = corner == R5_ICON_CORNER_BOTTOM_LEFT
		|| corner == R5_ICON_CORNER_BOTTOM_RIGHT;
	int32 left = right ? width - side : 0;
	int32 top = bottom ? height - side : 0;
	uint8* dstRow = (uint8*)icon->Bits() + top * icon->BytesPerRow()
		+ left * 4;
	const uint8* srcRow = (const uint8*)overlay.Bits();
	for (int32 y = 0; y < side; y++) {
		uint8* dst = dstRow;
		const uint8* src = srcRow;
		for (int32 x = 0; x < side; x++) {
			uint8 alpha = src[3];
			if (alpha == 255) {
				dst[0] = src[0];
				dst[1] = src[1];
				dst[2] = src[2];
				dst[3] = 255;
			} else if (alpha != 0) {
				dst[0] = (uint8)((src[0] * alpha + dst[0] * (255 - alpha))
					/ 255);
				dst[1] = (uint8)((src[1] * alpha + dst[1] * (255 - alpha))
					/ 255);
				dst[2] = (uint8)((src[2] * alpha + dst[2] * (255 - alpha))
					/ 255);
				dst[3] = (uint8)(alpha + (dst[3] * (255 - alpha)) / 255);
			}
			dst += 4;
			src += 4;
		}
		dstRow += icon->BytesPerRow();
		srcRow += overlay.BytesPerRow();
	}
	return B_OK;
}


status_t
r5_icon_apply_overlay_at(BBitmap* icon, const uint8* data, size_t size,
	float fraction, r5_icon_corner corner)
{
	if (icon == NULL || icon->ColorSpace() != B_RGBA32 || data == NULL
		|| size == 0 || fraction <= 0 || fraction > 1) {
		return B_BAD_VALUE;
	}

	// The sharp picture of the icon gets the overlay too. It is asked for
	// before the icon changes: after that it is no longer the icon's.
	const BBitmap* sharp = r5_bitmap_sharp(icon);
	BBitmap* newSharp = sharp != NULL
		? new(std::nothrow) BBitmap(*sharp) : NULL;
	status_t status = blend_overlay(icon, data, size, fraction, corner);
	if (newSharp == NULL)
		return status;
	if (status != B_OK || newSharp->InitCheck() != B_OK
		|| blend_overlay(newSharp, data, size, fraction, corner) != B_OK) {
		delete newSharp;
		return status;
	}
	r5_bitmap_set_sharp(icon, newSharp);
	return status;
}


// #pragma mark - sharp pictures


float
r5_sharp_scale()
{
	return BBitmap::Private::SharpScale();
}


status_t
r5_bitmap_set_sharp(BBitmap* bitmap, BBitmap* sharp)
{
	if (bitmap == NULL || !bitmap->IsValid()) {
		delete sharp;
		return B_BAD_VALUE;
	}
	return BBitmap::Private(bitmap).SetSharp(sharp);
}


const BBitmap*
r5_bitmap_sharp(const BBitmap* bitmap)
{
	if (bitmap == NULL || !bitmap->IsValid())
		return NULL;
	return BBitmap::Private(const_cast<BBitmap*>(bitmap)).Sharp();
}


status_t
r5_bitmap_copy_sharp(const BBitmap* from, BBitmap* to)
{
	if (from == NULL || to == NULL || !from->IsValid() || !to->IsValid()
		|| from->ColorSpace() != to->ColorSpace()
		|| from->BytesPerRow() != to->BytesPerRow()
		|| from->BitsLength() != to->BitsLength()
		|| memcmp(from->Bits(), to->Bits(), from->BitsLength()) != 0)
		return B_BAD_VALUE;

	const BBitmap* sharp = r5_bitmap_sharp(from);
	BBitmap* copy = NULL;
	if (sharp != NULL) {
		copy = new(std::nothrow) BBitmap(*sharp);
		if (copy == NULL)
			return B_NO_MEMORY;
	}
	return r5_bitmap_set_sharp(to, copy);
}


BBitmap*
r5_bitmap_copy(const BBitmap* bitmap)
{
	if (bitmap == NULL || !bitmap->IsValid())
		return NULL;
	// without views: the pixels are what a copy is for
	BBitmap* copy = new(std::nothrow) BBitmap(*bitmap,
		bitmap->Flags() & ~B_BITMAP_ACCEPTS_VIEWS);
	if (copy == NULL || copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	if (r5_sharp_scale() != 1.0f)
		r5_bitmap_copy_sharp(bitmap, copy);
	return copy;
}


static BBitmap*
copy_changed(const BBitmap* bitmap, void (*change)(uint8*, void*), void* data)
{
	BBitmap* copy = new(std::nothrow) BBitmap(*bitmap,
		bitmap->Flags() & ~B_BITMAP_ACCEPTS_VIEWS);
	if (copy == NULL || copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	int32 width = copy->Bounds().IntegerWidth() + 1;
	int32 height = copy->Bounds().IntegerHeight() + 1;
	for (int32 y = 0; y < height; y++) {
		uint8* pixel = (uint8*)copy->Bits() + y * copy->BytesPerRow();
		for (int32 x = 0; x < width; x++, pixel += 4)
			change(pixel, data);
	}
	return copy;
}


BBitmap*
r5_bitmap_copy_changed(const BBitmap* bitmap,
	void (*change)(uint8* pixel, void* data), void* data)
{
	if (bitmap == NULL || change == NULL || !bitmap->IsValid()
		|| bitmap->ColorSpace() != B_RGBA32)
		return NULL;
	BBitmap* copy = copy_changed(bitmap, change, data);
	if (copy == NULL || r5_sharp_scale() == 1.0f)
		return copy;
	const BBitmap* sharp = r5_bitmap_sharp(bitmap);
	if (sharp != NULL) {
		BBitmap* sharpCopy = copy_changed(sharp, change, data);
		if (sharpCopy != NULL)
			r5_bitmap_set_sharp(copy, sharpCopy);
	}
	return copy;
}
