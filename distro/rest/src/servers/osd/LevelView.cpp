/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "LevelView.h"

#include <math.h>
#include <syslog.h>

#include <algorithm>

#include <Application.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <NumberFormat.h>
#include <Resources.h>
#include <Window.h>

#include <R5Icons.h>

#include "NotificationStyle.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "LevelView"


// the approved mockup at 12 points (generated/LEVEL-OSD-MOCKUP.html), scaled
// with the font
static const float kWidth = 240;
static const float kPaddingX = 12;
static const float kPaddingY = 10;
static const float kIconSize = 24;
static const float kGap = 10;
static const float kBarHeight = 6;
static const float kClassicBarHeight = 12;
static const float kValueWidth = 36;


LevelView::LevelView()
	:
	BView("level", B_WILL_DRAW | B_SUBPIXEL_PRECISE),
	fKind(B_OSD_VOLUME),
	fLevel(0),
	fMuted(false),
	fSteps(0),
	fIcon(NULL)
{
}


LevelView::~LevelView()
{
	delete fIcon;
}


void
LevelView::SetLevel(const BMessage* message)
{
	int32 kind;
	if (message->FindInt32("kind", &kind) != B_OK || kind < B_OSD_VOLUME
		|| kind > B_OSD_KEYBOARD_LIGHT) {
		kind = B_OSD_VOLUME;
	}
	fKind = (osd_level_kind)kind;

	float level;
	if (message->FindFloat("level", &level) != B_OK || isnan(level))
		level = 0;
	fLevel = std::min(1.0f, std::max(0.0f, level));
	fMuted = message->GetBool("muted", false);
	fSteps = message->GetInt32("steps", 0);

	if (fKind == B_OSD_MICROPHONE) {
		fValue = fMuted ? B_TRANSLATE("Microphone off")
			: B_TRANSLATE("Microphone on");
	} else if (fKind == B_OSD_VOLUME && fMuted) {
		fValue = B_TRANSLATE("Muted");
	} else if (fSteps == 2) {
		int32 step = (int32)roundf(fLevel * fSteps);
		fValue = step == 0 ? B_TRANSLATE("Off")
			: step == 1 ? B_TRANSLATE("Low") : B_TRANSLATE("High");
	} else if (BNumberFormat().FormatPercent(fValue,
			roundf(fLevel * 100) / 100) != B_OK) {
		fValue.SetToFormat("%d%%", (int)roundf(fLevel * 100));
	}

	_UpdateIcon();

	// For the QEMU check of the mute state (14 Dec 2026): every field that
	// arrived, and what will be drawn. Goes once that check passed.
	BString fields;
	char* name;
	type_code type;
	for (int32 i = 0; message->GetInfo(B_ANY_TYPE, i, &name, &type) == B_OK;
			i++) {
		if (type == B_INT32_TYPE)
			fields << " " << name << "=" << message->GetInt32(name, 0);
		else if (type == B_FLOAT_TYPE)
			fields << " " << name << "=" << message->GetFloat(name, 0);
		else if (type == B_BOOL_TYPE)
			fields << " " << name << "=" << (int32)message->GetBool(name);
		else
			fields << " " << name << "(type " << (int32)type << ")";
	}
	syslog(LOG_INFO, "osd_server: got%s; draws kind %d muted %d \"%s\" %s",
		fields.String(), (int)fKind, (int)fMuted, fValue.String(),
		fIconName.String());
	Invalidate();
}


void
LevelView::StyleChanged()
{
	style_notification_view(this);
	delete fIcon;
	fIcon = NULL;
	fIconName = "";
	_UpdateIcon();
	Invalidate();
}


void
LevelView::AttachedToWindow()
{
	StyleChanged();
}


void
LevelView::Draw(BRect updateRect)
{
	// For the QEMU check (14 Dec 2026): what each draw shows, and whether
	// the window is on screen then. Goes once that check passed.
	syslog(LOG_INFO, "osd_server: draws \"%s\" %s, window %s",
		fValue.String(), fIconName.String(),
		Window() != NULL && !Window()->IsHidden() ? "shown" : "hidden");
	const NotificationLook& look = notification_look();
	BRect bounds = Bounds();

	PushState();
	if (look.IsR5())
		begin_r5_drawing(this);
	else
		SetDrawingMode(B_OP_ALPHA);

	float iconSize = look.Size(kIconSize);
	float left = look.Size(kPaddingX);
	float right = bounds.right - look.Size(kPaddingX);
	float middle = floorf((bounds.top + bounds.bottom) / 2);

	if (fIcon != NULL) {
		DrawBitmap(fIcon, BPoint(left,
			floorf(middle - iconSize / 2 + 0.5f)));
	}
	left += iconSize + look.Size(kGap);

	BFont font = look.IsR5() ? look.contentFont : *be_plain_font;
	SetFont(&font);
	font_height height;
	font.GetHeight(&height);
	float baseline = floorf(middle + (height.ascent - height.descent) / 2
		+ 0.5f);
	rgb_color text = look.IsR5() ? look.title : ui_color(B_PANEL_TEXT_COLOR);

	if (fKind == B_OSD_MICROPHONE) {
		// no level: the state in words where the bar would be
		SetHighColor(text);
		DrawString(fValue.String(), BPoint(left, baseline));
		PopState();
		return;
	}

	float valueWidth = _ValueWidth();
	SetHighColor(text);
	DrawString(fValue.String(),
		BPoint(right - StringWidth(fValue.String()), baseline));
	BRect bar(left, 0, right - valueWidth - look.Size(kGap), 0);

	if (!look.IsR5()) {
		// Haiku's status bar, as BStatusBar draws it
		bar.top = floorf(middle - look.Size(kClassicBarHeight) / 2);
		bar.bottom = bar.top + look.Size(kClassicBarHeight) - 1;
		rgb_color base = ui_color(B_PANEL_BACKGROUND_COLOR);
		rgb_color fill = fMuted ? tint_color(base, B_DARKEN_2_TINT)
			: ui_color(B_STATUS_BAR_COLOR);
		be_control_look->DrawStatusBar(this, bar, updateRect, base, fill,
			bar.left + (bar.Width() + 1) * fLevel - 1);
		PopState();
		return;
	}

	// the R5 bar: track and fill in the theme's corners, as the
	// notifications' progress bar
	bar.top = floorf(middle - look.Size(kBarHeight) / 2);
	bar.bottom = bar.top + look.Size(kBarHeight) - 1;
	draw_level_bar(this, bar, fLevel, look.track,
		fMuted ? look.header : look.fill);
	PopState();
}


void
LevelView::MouseDown(BPoint where)
{
	Window()->Hide();
}


void
LevelView::GetPreferredSize(float* _width, float* _height)
{
	const NotificationLook& look = notification_look();
	font_height height;
	(look.IsR5() ? look.contentFont : *be_plain_font).GetHeight(&height);
	float line = ceilf(height.ascent + height.descent);
	if (_width != NULL) {
		*_width = look.Size(kWidth);
		if (fKind == B_OSD_MICROPHONE) {
			// The microphone has no bar: the panel is as wide as its icon
			// and the wider of its two states, so it does not change size
			// between on and off (owner, 14 Dec 2026, option D).
			BFont font = look.IsR5() ? look.contentFont : *be_plain_font;
			float text = std::max(
				font.StringWidth(B_TRANSLATE("Microphone on")),
				font.StringWidth(B_TRANSLATE("Microphone off")));
			*_width = ceilf(2 * look.Size(kPaddingX) + look.Size(kIconSize)
				+ look.Size(kGap) + text);
		}
	}
	if (_height != NULL) {
		*_height = std::max(look.Size(kIconSize), line)
			+ 2 * look.Size(kPaddingY);
	}
}


const char*
LevelView::_IconName() const
{
	switch (fKind) {
		case B_OSD_BRIGHTNESS:
			// one sun; the bar says how bright (owner, 14 Dec 2026)
			return fLevel <= 0 ? "brightness-off" : "brightness";
		case B_OSD_MICROPHONE:
			return fMuted ? "microphone-off" : "microphone-on";
		case B_OSD_KEYBOARD_LIGHT:
			return fLevel <= 0 ? "keyboard-light-0"
				: fLevel < 0.75f ? "keyboard-light-1" : "keyboard-light-2";
		case B_OSD_VOLUME:
		default:
			// one speaker; the bar says how loud (owner, 14 Dec 2026)
			return fMuted || fLevel <= 0 ? "volume-muted" : "volume";
	}
}


void
LevelView::_UpdateIcon()
{
	const char* name = _IconName();
	if (fIcon != NULL && fIconName == name)
		return;

	delete fIcon;
	fIcon = NULL;
	fIconName = name;

	// the icons of scripts/generate-level-icons.py, in this program's
	// resources, drawn at the size they are shown
	BResources* resources = be_app->AppResources();
	size_t size;
	const void* data = resources != NULL
		? resources->LoadResource(B_VECTOR_ICON_TYPE, name, &size) : NULL;
	if (data != NULL) {
		fIcon = r5_vector_icon_bitmap((const uint8*)data, size,
			notification_look().Size(kIconSize));
	}
}


float
LevelView::_ValueWidth() const
{
	// wide enough for any value, so the bar does not change its length
	const NotificationLook& look = notification_look();
	BFont font = look.IsR5() ? look.contentFont : *be_plain_font;
	float width = look.Size(kValueWidth);
	const char* values[] = {
		"100%", fValue.String(), B_TRANSLATE("Muted"), B_TRANSLATE("Off"),
		B_TRANSLATE("Low"), B_TRANSLATE("High")
	};
	for (size_t i = 0; i < B_COUNT_OF(values); i++)
		width = std::max(width, ceilf(font.StringWidth(values[i])));
	return width;
}
