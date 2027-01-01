/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SettingsWindow.h"

#include "AdminLock.h"
#include "HomeView.h"
#include "SettingsFont.h"
#include "SettingsHost.h"
#include "SettingsIndex.h"
#include "SettingsManager.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"
#include "SettingsStorage.h"

#include <ActionCard.h>
#include <Alert.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <Card.h>
#include <Catalog.h>
#include <Collator.h>
#include <CardLayout.h>
#include <Control.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <ControlLook.h>
#include <FindDirectory.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <IconUtils.h>
#include <LayoutBuilder.h>
#include <LayoutItem.h>
#include <Locale.h>
#include <ListView.h>
#include <LocaleRoster.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <MenuField.h>
#include <Mime.h>
#include <OverlayScrollView.h>
#include <PageHeader.h>
#include <Screen.h>
#include <ScreenArrangement.h>
#include <Path.h>
#include <MimeType.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <Resources.h>
#include <Roster.h>
#include <ScrollBar.h>
#include <StringList.h>
#include <ScrollView.h>
#include <SegmentedControl.h>
#include <Shape.h>
#include <Spinner.h>
#include <String.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>

#include "about_icons.inc"
#include "page_icons.inc"
#include "personalization_icon.inc"
#include "touchpad_icon.inc"
#include "touchscreen_icon.inc"
#include <R5Pebble.h>

#include <algorithm>
#include <math.h>
#include <new>
#include <vector>
#include <sys/stat.h>
#include <syslog.h>
#include <stdio.h>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings window"


struct SettingsCategory {
	const char* id;
	const char* name;
	const char* summary;
	const char* iconSignature;
	color_which tint;
	// R5's own icon for the category, or NULL for the icon of the program
	// with iconSignature.
	const uint8* icon;
	size_t iconSize;
};


static const char* module_icon(const char* moduleId);
static BBitmap* category_icon(const SettingsCategory& category, float side);
static int32 modules_in_category(SettingsManager* manager,
	const char* categoryId, SettingsModule** out, int32 maxOut);


// What's new, Credits, License info and, since 13 Dec 2026 (owner),
// Software update: the pages under About R5, in this order.
static const char* kAboutSubPages[] = {
	"whatsnew", "credits", "licenses", "softwareupdate"
};


static const SettingsCategory kCategories[] = {
	{ "personalization", B_TRANSLATE_MARK("Personalization"),
		B_TRANSLATE_MARK("Fonts, look and feel, wallpaper, and the Deskbar."),
		"application/x-vnd.Haiku-Appearance", B_CONTROL_HIGHLIGHT_COLOR,
		kPersonalizationIcon, sizeof(kPersonalizationIcon) },
	{ "system", B_TRANSLATE_MARK("System"),
		B_TRANSLATE_MARK("Display, sound, notifications, virtual memory, and this computer."),
		"application/x-vnd.R5-DeviceManager", B_PANEL_TEXT_COLOR,
		kSystemIcon, sizeof(kSystemIcon) },
	{ "devices", B_TRANSLATE_MARK("Devices"),
		B_TRANSLATE_MARK("Keyboard, mouse, touchpad, printers, and Bluetooth."),
		"application/x-vnd.Haiku-Devices", B_SUCCESS_COLOR, NULL, 0 },
	{ "network", B_TRANSLATE_MARK("Network"),
		B_TRANSLATE_MARK("Wired and Wi-Fi connections, and network shares."),
		"application/x-vnd.Haiku-Network", B_LINK_TEXT_COLOR, NULL, 0 },
	{ "accounts", B_TRANSLATE_MARK("Accounts"),
		B_TRANSLATE_MARK("The people who use this computer, and how they sign in."),
		"application/x-vnd.Be-PEPL", B_WINDOW_TAB_COLOR, NULL, 0 }
};


class SettingsList : public BAppearanceKit::BSidebar {
public:
								SettingsList();
	virtual	void				ScrollTo(BPoint where);
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
};


// The baseline that puts the capital letters in the middle of a box of
// this height. Manrope has much room above its capitals, so centring on
// ascent plus descent puts the letters low.
static float
search_baseline(const BFont& font, float height)
{
	BRect box;
	font.GetBoundingBoxesAsGlyphs("H", 1, B_SCREEN_METRIC, &box);
	float cap = -box.top;
	if (cap <= 0) {
		font_height metrics;
		font.GetHeight(&metrics);
		cap = metrics.ascent * 0.7f;
	}
	return floorf(height / 2.0f + cap / 2.0f);
}


// The word Search in the empty field, on the same baseline as typed text.
// A click on it, or on the magnifier, puts the cursor in the field.
class SearchHint : public BView {
public:
								SearchHint(BView* target);
	virtual	void				Draw(BRect update);
	virtual	void				MouseDown(BPoint where);

private:
			BView*				fTarget;
};


SearchHint::SearchHint(BView* target)
	:
	BView("hint", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fTarget(target)
{
	SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
	SetFont(r5_settings_plain_font());
}


void
SearchHint::Draw(BRect update)
{
	(void)update;
	BFont font;
	GetFont(&font);
	SetHighColor(mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
		ui_color(B_DOCUMENT_TEXT_COLOR), 140));
	DrawString(B_TRANSLATE("Search"), BPoint(0, search_baseline(font, Bounds().Height())));
}


void
SearchHint::MouseDown(BPoint where)
{
	(void)where;
	if (fTarget != NULL)
		fTarget->MakeFocus(true);
}


// The magnifier at the left of Search. A sibling on top of the text view,
// so the text view cannot paint over it.
class SearchGlass : public BView {
public:
								SearchGlass();
	virtual	void				Draw(BRect update);
	virtual	void				MouseDown(BPoint where);
};


SearchGlass::SearchGlass()
	:
	BView("glass", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
{
	SetViewUIColor(B_DOCUMENT_BACKGROUND_COLOR);
}


void
SearchGlass::Draw(BRect update)
{
	(void)update;
	// The shared magnifier (reuse audit A8). On its 24 grid the circle has
	// radius 6 around (11, 11): at 18 units that is the circle of before,
	// in the same place.
	float u = be_plain_font->Size() / 13.0f;
	float side = u * 18.0f;
	float top = floorf((Bounds().Height() - side) / 2.0f);
	BRect frame(u * 6.0f, top, u * 6.0f + side, top + side);
	r5_glyph_draw(this, R5_GLYPH_SEARCH, frame,
		mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
			ui_color(B_DOCUMENT_TEXT_COLOR), 140));
}


void
SearchGlass::MouseDown(BPoint where)
{
	(void)where;
	BTextControl* field = dynamic_cast<BTextControl*>(Parent());
	if (field != NULL && field->TextView() != NULL)
		field->TextView()->MakeFocus(true);
}


class SearchField : public BTextControl {
public:
								SearchField();
	virtual	void				AttachedToWindow();
	virtual	void				DoLayout();
	virtual	void				FrameResized(float width, float height);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);

private:
			void				_SyncHint();
			SearchHint*			fHint;
			SearchGlass*		fGlass;
			BMessageFilter*		fWatch;
};


static BView*
first_navigable(BView* view)
{
	if (view == NULL)
		return NULL;
	if ((view->Flags() & B_NAVIGABLE) != 0 && !view->IsHidden())
		return view;
	for (int32 i = 0; i < view->CountChildren(); i++) {
		BView* found = first_navigable(view->ChildAt(i));
		if (found != NULL)
			return found;
	}
	return NULL;
}


SettingsList::SettingsList()
	:
	BAppearanceKit::BSidebar("nav")
{
}


/*!	Scrolling copies pixels, the masked corners of the list's frame
	("nav-frame", ListFrame below) with them: the frame draws its corners
	again (review of the external fixes).
*/
void
SettingsList::ScrollTo(BPoint where)
{
	BAppearanceKit::BSidebar::ScrollTo(where);
	BView* frame = Parent() != NULL ? Parent()->Parent() : NULL;
	if (frame == NULL || strcmp(frame->Name(), "nav-frame") != 0)
		return;
	BRect bounds = frame->Bounds();
	float r = roundf(8 * be_plain_font->Size() / 12.0f) + 1;
	frame->Invalidate(BRect(bounds.left, bounds.top, bounds.left + r,
		bounds.top + r));
	frame->Invalidate(BRect(bounds.right - r, bounds.top, bounds.right,
		bounds.top + r));
	frame->Invalidate(BRect(bounds.left, bounds.bottom - r, bounds.left + r,
		bounds.bottom));
	frame->Invalidate(BRect(bounds.right - r, bounds.bottom - r,
		bounds.right, bounds.bottom));
}


/*!	The id of a category's row in the list. It is not the bare id of the
	category: the page Users and accounts and its category are both "accounts".
*/
static const char* const kCategoryRow = "category:";


static BString
category_row(const char* categoryId)
{
	BString id(kCategoryRow);
	id << categoryId;
	return id;
}


static const char*
category_of(const char* rowId)
{
	const size_t length = strlen(kCategoryRow);
	return strncmp(rowId, kCategoryRow, length) == 0 ? rowId + length : rowId;
}


void
SettingsList::MouseDown(BPoint where)
{
	int32 index = IndexOf(where);
	BAppearanceKit::BSidebarItem* item = index >= 0
		? dynamic_cast<BAppearanceKit::BSidebarItem*>(ItemAt(index)) : NULL;
	if (item == NULL || !item->IsEnabled() || Window() == NULL)
		return;
	if (item->OutlineLevel() == 0 && CountItemsUnder(item, true) > 0) {
		Select(index);
		ExpandOnly(item);
		BMessage message(kMsgOpenCategory);
		message.AddString("category", category_of(item->Id()));
		Window()->PostMessage(&message);
		return;
	}
	if (strcmp(item->Id(), "home") == 0) {
		Select(index);
		ExpandOnly(NULL);
		Window()->PostMessage(kMsgOpenHome);
		return;
	}
	BAppearanceKit::BSidebar::MouseDown(where);
	BMessage message(kMsgOpenPage);
	message.AddString("module", item->Id());
	Window()->PostMessage(&message);
}


void
SettingsList::KeyDown(const char* bytes, int32 numBytes)
{
	if (bytes != NULL && numBytes > 0 && bytes[0] == B_TAB) {
		BTextControl* search = Window() != NULL
			? dynamic_cast<BTextControl*>(Window()->FindView("search")) : NULL;
		if (search != NULL && search->TextView() != NULL)
			search->TextView()->MakeFocus(true);
		return;
	}
	if (bytes != NULL && numBytes > 0 && bytes[0] == B_ENTER) {
		int32 index = CurrentSelection();
		BAppearanceKit::BSidebarItem* item = index >= 0
			? dynamic_cast<BAppearanceKit::BSidebarItem*>(ItemAt(index)) : NULL;
		if (item == NULL || Window() == NULL)
			return;
		if (strcmp(item->Id(), "home") == 0)
			Window()->PostMessage(kMsgOpenHome);
		else if (item->OutlineLevel() == 0 && CountItemsUnder(item, true) > 0) {
			BMessage message(kMsgOpenCategory);
			message.AddString("category", category_of(item->Id()));
			Window()->PostMessage(&message);
		} else {
			BMessage message(kMsgOpenPage);
			message.AddString("module", item->Id());
			Window()->PostMessage(&message);
		}
		return;
	}
	BAppearanceKit::BSidebar::KeyDown(bytes, numBytes);
}


/*!	The frame of the list (external review 1.14, mockups A1 and A2): one
	pixel round the scroll view, as B_PLAIN_BORDER gives, so nothing moves.
	With the R5 Modern controls the frame is round (8 at 12 points): the
	line is drawn round, and after the list has drawn, its corners outside
	the arc take the panel colour again (B_DRAW_ON_CHILDREN), which a scroll
	view's own frame cannot do. With other controls it is the look's plain
	scroll view frame, as before. The R5 Modern look answers more than 1
	for B_MENU_BACKGROUND (docs/design/THEMING.md, "Menus").
*/
class ListFrame : public BView {
public:
	ListFrame(BView* child)
		:
		BView("nav-frame", B_WILL_DRAW | B_DRAW_ON_CHILDREN
			| B_FULL_UPDATE_ON_RESIZE)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
		BGroupLayout* layout = new BGroupLayout(B_VERTICAL, 0);
		SetLayout(layout);
		layout->SetInsets(1, 1, 1, 1);
		layout->AddView(child);
	}

	virtual void Draw(BRect updateRect)
	{
		BRect frame(Bounds());
		if (!_Round()) {
			be_control_look->DrawScrollViewFrame(this, frame, updateRect,
				BRect(), BRect(), ViewColor(), B_PLAIN_BORDER);
			return;
		}
		SetHighColor(ViewColor());
		FillRect(frame);
		_StrokeLine();
	}

	virtual void DrawAfterChildren(BRect updateRect)
	{
		if (!_Round())
			return;
		// the corners outside the arc: the panel again, then the line
		BRect frame(Bounds());
		float r = _Radius();
		PushState();
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(ViewColor());
		for (int32 i = 0; i < 4; i++) {
			bool left = i == 0 || i == 2;
			bool top = i < 2;
			float x = left ? frame.left : frame.right + 1;
			float y = top ? frame.top : frame.bottom + 1;
			float dx = left ? r : -r;
			float dy = top ? r : -r;
			BShape wedge;
			wedge.MoveTo(BPoint(x, y));
			wedge.LineTo(BPoint(x + dx, y));
			wedge.ArcTo(r, r, 0, false, left == top, BPoint(x, y + dy));
			wedge.Close();
			MovePenTo(B_ORIGIN);
			FillShape(&wedge);
		}
		PopState();
		_StrokeLine();
	}

private:
	bool _Round() const
	{
		float left = 0, top = 0, right = 0, bottom = 0;
		be_control_look->GetBackgroundInsets(
			BControlLook::B_MENU_BAR_BACKGROUND, 0, left, top, right, bottom);
		return left > 6;
	}

	float _Radius() const
	{
		return roundf(8 * be_plain_font->Size() / 12.0f);
	}

	void _StrokeLine()
	{
		// the R5 Modern line on the panel: #d5dae2 light, #3a404c dark
		rgb_color panel = ViewColor();
		rgb_color line = panel.IsLight()
			? mix_color(panel, make_color(15, 23, 42), 28)
			: mix_color(panel, make_color(255, 255, 255), 33);
		BRect frame(Bounds());
		float r = _Radius();
		PushState();
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(line);
		StrokeRoundRect(frame, r, r);
		PopState();
	}
};


class SearchWatch : public BMessageFilter {
public:
								SearchWatch(BHandler* target)
									:
									BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE),
									fTarget(target)
								{
								}
	virtual	filter_result		Filter(BMessage* message, BHandler** target)
								{
									(void)target;
									if (message->what == B_KEY_DOWN
										|| message->what == B_PASTE
										|| message->what == B_MOUSE_DOWN) {
										if (fTarget != NULL && fTarget->Looper()
											!= NULL) {
											fTarget->Looper()->PostMessage(
												'shnt', fTarget);
										}
									}
									return B_DISPATCH_MESSAGE;
								}

private:
			BHandler*			fTarget;
};


SearchField::SearchField()
	:
	BTextControl("search", "", "", NULL),
	fHint(NULL),
	fGlass(NULL),
	fWatch(NULL)
{
	SetFlags(Flags() | B_FULL_UPDATE_ON_RESIZE);
	SetDivider(0);
	fHint = new SearchHint(TextView());
	AddChild(fHint);
	fGlass = new SearchGlass();
	AddChild(fGlass);
}


void
SearchField::AttachedToWindow()
{
	BTextControl::AttachedToWindow();
	if (TextView() != NULL && fWatch == NULL) {
		fWatch = new SearchWatch(this);
		TextView()->AddFilter(fWatch);
	}
	_SyncHint();
}


void
SearchField::DoLayout()
{
	// BTextControl keeps the text view inside the look's round face
	// (B_TEXT_CONTROL_FRAME), so the text, the magnifier and the hint never
	// cover the field's corners, and the field draws its own frame (w39).
	BTextControl::DoLayout();
	_SyncHint();
}


void
SearchField::FrameResized(float width, float height)
{
	BTextControl::FrameResized(width, height);
	_SyncHint();
}


void
SearchField::MessageReceived(BMessage* message)
{
	if (message->what == 'shnt') {
		_SyncHint();
		return;
	}
	if (message->what == B_COLORS_UPDATED
		|| message->what == B_FONTS_UPDATED) {
		BTextControl::MessageReceived(message);
		DoLayout();
		Invalidate();
		return;
	}
	BTextControl::MessageReceived(message);
}


void
SearchField::_SyncHint()
{
	if (fHint == NULL || fGlass == NULL || TextView() == NULL)
		return;
	float u = be_plain_font->Size() / 13.0f;
	float left = u * 30.0f;
	BRect text = TextView()->Frame();
	// Room for the magnifier. The typed text sits on the same baseline as
	// the hint: the capitals centred in the field.
	BFont font;
	font_height metrics;
	TextView()->GetFontAndColor(0, &font);
	font.GetHeight(&metrics);
	float top = search_baseline(font, text.Height()) - ceilf(metrics.ascent);
	if (top < 0)
		top = 0;
	float oldLeft, oldTop, oldRight, oldBottom;
	TextView()->GetInsets(&oldLeft, &oldTop, &oldRight, &oldBottom);
	if (oldLeft != left || oldTop != top)
		TextView()->SetInsets(left, top, u * 6.0f, 0);
	fGlass->MoveTo(text.left, text.top);
	fGlass->ResizeTo(left - u * 2.0f, text.Height());
	bool empty = Text() == NULL || Text()[0] == '\0';
	fHint->MoveTo(text.left + left, text.top);
	fHint->ResizeTo(text.Width() - left, text.Height());
	if (empty && fHint->IsHidden(fHint))
		fHint->Show();
	else if (!empty && !fHint->IsHidden(fHint))
		fHint->Hide();
}


void
SearchField::KeyDown(const char* bytes, int32 numBytes)
{
	if (bytes != NULL && numBytes > 0 && bytes[0] == B_TAB && Window() != NULL) {
		BView* deck = Window()->FindView("deck");
		BView* page = deck != NULL ? deck->ChildAt(0) : NULL;
		for (int32 i = 0; deck != NULL && i < deck->CountChildren(); i++) {
			if (!deck->ChildAt(i)->IsHidden())
				page = deck->ChildAt(i);
		}
		BView* next = first_navigable(page);
		if (next != NULL) {
			next->MakeFocus(true);
			return;
		}
	}
	BTextControl::KeyDown(bytes, numBytes);
}


class PageBar;


// Shows the page at its real height. When that is taller than the area
// under the subtitle, the scrollbar appears. The list, title, and bottom
// row stay where they are.
class PageScroller : public BView {
public:
								PageScroller(BView* content);
	virtual						~PageScroller();
	virtual	void				DoLayout();
	virtual	void				GetPreferredSize(float* width, float* height);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	void				MessageReceived(BMessage* message);
			void				ScrollToValue(float value);

			BView*				Content() const { return fContent; }
			void				DeleteContent();
			void				SetContent(BView* content);
			// The font or the scale is not the one the page was made with.
			bool				IsOutOfDate() const;

private:
			float				_ContentHeight(float width);
			BView*				fContent;
			BFont				fMadeFont;
			float				fMadeScale;
			PageBar*			fBar;
			bool				fScrolling;
};


class PageBar : public BScrollBar {
public:
								PageBar(PageScroller* owner);
	virtual	void				ValueChanged(float newValue);

private:
			PageScroller*		fOwner;
};


PageBar::PageBar(PageScroller* owner)
	:
	BScrollBar(BRect(0, 0, 14, 14), "page-bar", NULL, 0, 0, B_VERTICAL),
	fOwner(owner)
{
}


void
PageBar::ValueChanged(float newValue)
{
	if (fOwner != NULL)
		fOwner->ScrollToValue(newValue);
	SetValue(newValue);
}


PageScroller::PageScroller(BView* content)
	:
	BView("page-scroll", B_WILL_DRAW | B_FRAME_EVENTS),
	fContent(content),
	fMadeFont(be_plain_font),
	fMadeScale(r5_sharp_scale()),
	fBar(NULL),
	fScrolling(false)
{
	SetFlags(Flags() | B_SUPPORTS_LAYOUT);
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fBar = new PageBar(this);
	if (fContent != NULL)
		AddChild(fContent);
	AddChild(fBar);
	fBar->Hide();
}


PageScroller::~PageScroller()
{
}


void
PageScroller::DeleteContent()
{
	if (fContent == NULL)
		return;
	BView* content = fContent;
	fContent = NULL;
	content->RemoveSelf();
	delete content;
}


void
PageScroller::SetContent(BView* content)
{
	fContent = content;
	fMadeFont = *be_plain_font;
	fMadeScale = r5_sharp_scale();
	AddChild(fContent, fBar);
	InvalidateLayout();
}


bool
PageScroller::IsOutOfDate() const
{
	return fMadeFont != *be_plain_font || fMadeScale != r5_sharp_scale();
}


void
PageScroller::GetPreferredSize(float* width, float* height)
{
	if (width != NULL)
		*width = 360;
	if (height != NULL)
		*height = 240;
}


BSize
PageScroller::MinSize()
{
	// The cards must not set the window's minimum size.
	return BSize(280, 80);
}


BSize
PageScroller::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
}


void
PageScroller::MessageReceived(BMessage* message)
{
	// The mouse wheel over a page reaches this view through its parents.
	// It moves the page scrollbar, as dragging the bar does.
	if (message->what == B_MOUSE_WHEEL_CHANGED && fBar != NULL
		&& !fBar->IsHidden()) {
		fBar->MessageReceived(message);
		return;
	}
	BView::MessageReceived(message);
}


void
PageScroller::ScrollToValue(float value)
{
	if (fContent == NULL || fScrolling)
		return;
	fContent->MoveTo(0, -value);
}


float
PageScroller::_ContentHeight(float width)
{
	if (fContent != NULL && fContent->HasHeightForWidth()) {
		float minHeight = 0;
		float maxHeight = 0;
		float preferred = 0;
		fContent->GetHeightForWidth(width, &minHeight, &maxHeight, &preferred);
	// An unlimited maximum must not become the page height.
	if (preferred > 1 && preferred < 100000)
		return preferred;
	if (minHeight > 1 && minHeight < 100000)
		return minHeight;
}
	float preferred = fContent != NULL ? fContent->PreferredSize().height : 0;
	if (preferred < 1)
		preferred = Bounds().Height();
	return preferred;
}


void
PageScroller::DoLayout()
{
	if (fContent == NULL || fBar == NULL || fScrolling)
		return;

	fScrolling = true;
	// Size the page before laying it out. A layout at the old height
	// leaves a tab body at zero. Height follows the real width, so a
	// card is not measured as if it were only 280 wide.
	float width = Bounds().Width();
	float height = Bounds().Height();
	float barWidth = fBar->PreferredSize().width;
	float contentWidth = width;
	float contentHeight = _ContentHeight(contentWidth);
	bool overflow = contentHeight > height + 1.0f;
	if (overflow) {
		contentWidth = width - barWidth - 1.0f;
		if (contentWidth < 0)
			contentWidth = 0;
		contentHeight = _ContentHeight(contentWidth);
		overflow = contentHeight > height + 1.0f;
	}
	if (contentHeight < 1 || !overflow)
		contentHeight = height;

	float value = fBar->Value();
	float maxValue = 0;
	if (overflow)
		maxValue = contentHeight - height;
	if (value > maxValue)
		value = maxValue;
	if (value < 0)
		value = 0;

	fContent->MoveTo(0, overflow ? -value : 0);
	fContent->ResizeTo(contentWidth, contentHeight);
	fContent->InvalidateLayout(true);
	fContent->Layout(true);
	// IsHidden(fBar): the bar's own state. Plain IsHidden() is also true
	// while this page is a hidden card, and Show() would then run twice.
	if (overflow) {
		if (fBar->IsHidden(fBar))
			fBar->Show();
		fBar->MoveTo(width - barWidth, 0);
		fBar->ResizeTo(barWidth, height);
		fBar->SetRange(0, maxValue);
		fBar->SetSteps(20, height);
		if (contentHeight > 0)
			fBar->SetProportion(height / contentHeight);
		if (fBar->Value() != value)
			fBar->SetValue(value);
	} else {
		fBar->SetRange(0, 0);
		if (!fBar->IsHidden(fBar))
			fBar->Hide();
	}
	fScrolling = false;
}


// The list is 200 wide and a home card at least 280 (AGENTS.md, "Settings
// window"). The list and the window are for text of 12 points and grow with
// larger text (owner, 1 Jan 2027, #6008): see text_growth().
static const float kWindowWidth = 1030.0f;
static const float kSidebarWidth = 200.0f;
static const float kWindowHeight = 610.0f;
static const float kMinWindowWidth = 910.0f;
static const float kMinWindowHeight = 560.0f;
// The narrowest page for text of 12 points. Where the screen has no room for
// both, the page comes before a wider list.
static const float kMinPageWidth = 560.0f;

// How long _IsPageInUse() waits for another window of Settings.
static const bigtime_t kWindowLockTimeout = 10000;


//! How much larger than 12 points the text is; smaller text changes nothing.
static float
text_growth()
{
	return std::max(1.0f, be_plain_font->Size() / 12.0f);
}


SettingsWindow::SettingsWindow(SettingsManager* manager,
	SettingsStorage* storage)
	:
	BWindow(BRect(80, 60, 1109, 669), B_TRANSLATE_SYSTEM_NAME("Settings"),
		B_TITLED_WINDOW,
		B_QUIT_ON_WINDOW_CLOSE),
	fManager(manager),
	fStorage(storage),
	fContext(NULL),
	fSearch(NULL),
	fList(NULL),
	fHeader(NULL),
	fHomeView(NULL),
	fTip(NULL),
	fCards(NULL),
	fDeck(NULL),
	fRevert(NULL),
	fDefaults(NULL),
	fCurrent(NULL),
	fAdjusting(false),
	fLastApplyError(B_OK),
	fLock(NULL),
	fLockRunner(NULL),
	fLockHint(NULL),
	fLockAdmin(false),
	fLockOpen(false),
	fLockButtonHeight(0),
	fRootLayout(NULL),
	fColumnsLayout(NULL),
	fListLayout(NULL),
	fPageLayout(NULL),
	fButtonsLayout(NULL),
	fGrowth(text_growth()),
	fListWidth(roundf(kSidebarWidth * fGrowth)),
	fListFrame(NULL),
	fWantedSize(roundf(kWindowWidth * fGrowth),
		roundf(kWindowHeight * fGrowth)),
	fFittedSize(fWantedSize)
{
	fTileFill = r5_settings_tile_fill();
	fQuietText = r5_settings_quiet_text();
	fDisabledText = r5_settings_disabled_text();
	fContext = new SettingsHost(fStorage, BMessenger(this));

	fSearch = new SearchField();
	fSearch->SetModificationMessage(new BMessage(kMsgSearch));

	fList = new SettingsList();
	// the frame is ListFrame's (one pixel, as B_PLAIN_BORDER): round with
	// the R5 Modern controls (external review 1.14)
	BScrollView* scrollView = new BAppearanceKit::BOverlayScrollView(
		"nav-scroll", fList, 0, false, true, B_NO_BORDER);
	scrollView->SetViewUIColor(B_LIST_BACKGROUND_COLOR);
	fListFrame = new ListFrame(scrollView);

	fLock = new BButton("lock", NULL, new BMessage(kMsgLockButton));
	fLockHint = new BStringView("lock hint",
		B_TRANSLATE("Click the lock to make changes."));
	fLockHint->SetHighColor(fQuietText);
	// A long translation does not make the window wider.
	fLockHint->SetTruncation(B_TRUNCATE_END);
	fLockHint->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	fLockHint->Hide();
	fHeader = new BAppearanceKit::BPageHeader("heading");

	fDeck = new BView("deck", 0);
	fCards = new BCardLayout();
	fDeck->SetLayout(fCards);
	fDeck->SetExplicitMinSize(BSize(kMinPageWidth, 160));

	fRevert = new BButton("revert", B_TRANSLATE("Revert"), new BMessage(kMsgRevert));
	fDefaults = new BButton("defaults", B_TRANSLATE("Defaults"),
		new BMessage(kMsgDefaults));

	// Search sits under the list. The lock, Revert, and Defaults sit on the
	// bottom row of the right column. _ApplySizes() sets the width of the
	// list and the room between them.
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.GetLayout(&fRootLayout)
		.AddGroup(B_HORIZONTAL, 0, 1)
			.GetLayout(&fColumnsLayout)
			.AddGroup(B_VERTICAL, 0, 1)
				.GetLayout(&fListLayout)
				.Add(fListFrame, 1)
				.Add(fSearch)
				.End()
			.AddGroup(B_VERTICAL, 0, 1)
				.GetLayout(&fPageLayout)
				.Add(fHeader)
				.Add(fDeck, 1)
				.AddGroup(B_HORIZONTAL, 0, 0)
					.GetLayout(&fButtonsLayout)
					.Add(fLock)
					.Add(fLockHint)
					.AddGlue()
					.Add(fRevert)
					.Add(fDefaults)
					.End()
				.End()
			.End();
	for (int32 i = 0; i < CountChildren(); i++)
		r5_settings_apply_plain(ChildAt(i));
	_ApplySizes();
	fLock->SetToolTip(B_TRANSLATE("Unlock"));
	_ReloadLock(false);
	fLockRunner = new BMessageRunner(BMessenger(this),
		new BMessage(kMsgLockTick), 2000000);

	fRevert->SetEnabled(false);
	fDefaults->SetEnabled(false);
	SetSizeLimits(kMinWindowWidth, 4096, kMinWindowHeight, 4096);
	ResizeTo(fWantedSize.width, fWantedSize.height);
	CenterOnScreen();
}


SettingsWindow::~SettingsWindow()
{
	delete fLockRunner;
	delete fContext;
}


bool
SettingsWindow::QuitRequested()
{
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


void
SettingsWindow::ModulesLoaded()
{
	fHomeView = new HomeView(true);
	float side = roundf(be_plain_font->Size() / 13.0f * 44.0f);
	for (uint32 i = 0; i < sizeof(kCategories) / sizeof(kCategories[0]); i++) {
		SettingsModule* modules[16];
		int32 count = modules_in_category(fManager, kCategories[i].id,
			modules, 16);
		if (count == 0)
			continue;
		BMessage* message = new BMessage(kMsgOpenCategory);
		message->AddString("category", kCategories[i].id);
		BAppearanceKit::BActionCard* card
			= new BAppearanceKit::BActionCard(kCategories[i].id, message);
		card->SetTitle(B_TRANSLATE_NOCOLLECT(kCategories[i].name));
		card->SetSummary(B_TRANSLATE_NOCOLLECT(kCategories[i].summary));
		card->SetTagColor(ui_color(kCategories[i].tint));
		BBitmap* icon = category_icon(kCategories[i], side);
		card->SetIcon(icon);
		delete icon;
		BMessage* tags = new BMessage(kMsgOpenPage);
		tags->AddString("category", kCategories[i].id);
		card->SetTagMessage(tags);
		for (int32 page = 0; page < count; page++)
			card->AddTag(modules[page]->Name());
		card->SetTarget(this);
		fHomeView->AddCard(card);
	}
	fCards->AddView(new PageScroller(fHomeView));
	_ShowRecent();
	_BuildSidebar();
	_ShowHome();
	SetSizeLimits(kMinWindowWidth, 4096, kMinWindowHeight, 4096);
	ResizeTo(fWantedSize.width, fWantedSize.height);
	_FitOnScreen();
}


void
SettingsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSearch:
		{
			fQuery = fSearch->Text();
			fList->SetFilter(fQuery.String());
			_UpdateTip();
			break;
		}
		case kMsgOpenHome:
			_ShowHome();
			break;
		case kMsgOpenCategory:
		{
			const char* category = NULL;
			if (message->FindString("category", &category) != B_OK)
				break;
			if (strcmp(category, "about") == 0)
				_ShowModule("about");
			else
				_ShowCategory(category);
			break;
		}
		case kMsgDesktopColorChanged:
		{
			// Every page that was opened gets it, shown or not.
			for (int32 i = 0; fDeck != NULL && i < fDeck->CountChildren(); i++) {
				BView* scroller = fDeck->ChildAt(i);
				if (scroller->Name() == NULL
					|| strncmp(scroller->Name(), "module:", 7) != 0)
					continue;
				for (int32 j = 0; j < scroller->CountChildren(); j++) {
					BView* child = scroller->ChildAt(j);
					if (dynamic_cast<BScrollBar*>(child) == NULL)
						child->MessageReceived(message);
				}
			}
			break;
		}
		case kMsgOpenPage:
		{
			const char* moduleId = NULL;
			if (message->FindString("module", &moduleId) == B_OK) {
				_ShowModule(moduleId);
				// A page opened from a search gets the search text, so it
				// can show the part that was searched for (#5702: Software
				// update's Repositories tab). A page that has no use for it
				// ignores "--search".
				if (!message->HasString("args") && fQuery.Length() > 0) {
					message->AddString("args", "--search");
					message->AddString("args", fQuery);
				}
				_PassPageArguments(moduleId, message);
				break;
			}
			int32 tag = -1;
			const char* category = NULL;
			if (message->FindInt32("be:tag", &tag) == B_OK
				&& message->FindString("category", &category) == B_OK) {
				SettingsModule* modules[16];
				int32 count = modules_in_category(fManager, category,
					modules, 16);
				if (tag >= 0 && tag < count)
					_ShowModule(modules[tag]->Identifier());
			}
			break;
		}
		case kMsgRevert:
			if (_WaitsForLock())
				break;
			if (fCurrent != NULL && fCurrent->CanSave()) {
				fLastApplyError = B_OK;
				status_t status = fCurrent->RevertSettings(fContext);
				if (status != B_OK) {
					BString text(B_TRANSLATE("Couldn't revert %name%."));
					text.ReplaceFirst("%name%", fCurrent->Name());
					text << "\n" << strerror(status);
					BAlert* alert = new BAlert("Settings", text.String(), B_TRANSLATE("OK"),
						NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
					alert->Go(NULL);
				}
				_UpdateActions();
			}
			break;
		case kMsgDefaults:
			if (_WaitsForLock())
				break;
			if (fCurrent != NULL && fCurrent->CanApplyDefaults()) {
				fLastApplyError = B_OK;
				status_t status = fCurrent->ApplyDefaults(fContext);
				if (status != B_OK) {
					BString text(B_TRANSLATE("Couldn't restore defaults for %name%."));
					text.ReplaceFirst("%name%", fCurrent->Name());
					text << "\n" << strerror(status);
					BAlert* alert = new BAlert("Settings", text.String(), B_TRANSLATE("OK"),
						NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
					alert->Go(NULL);
				}
				_UpdateActions();
			}
			break;
		case kMsgModuleChanged:
			_ApplyCurrent();
			_UpdateActions();
			break;
		case kMsgLockButton:
			// The administrator prompt (2 Dec 2026): an administrator also
			// opens the lock (Yes or No on Sign in's screen).
			if (fLockOpen)
				r5_admin_relock();
			else
				r5_admin_prompt_unlock(BMessenger(this));
			_ReloadLock(false);
			break;
		case kMsgAdminLockPressed:
			// A click on something that waits for the lock: only the prompt.
			// What was clicked is not done after a Yes.
			if (!fLockOpen)
				r5_admin_prompt_unlock(BMessenger(this));
			break;
		case kMsgLockTick:
			// a page that was in use when the font changed
			_RemakePage(fCurrent);
			_ReloadLock(false);
			break;
		case kMsgAdminLockedParts:
		case kMsgAdminLockChanged:
			_ReloadLock(false);
			break;
		case B_COLORS_UPDATED:
		{
			// The tiles and boxes of the pages took the tile fill as a color
			// of their own, which a change of theme does not update; every
			// view that still has the previous fill gets the new one.
			rgb_color now = r5_settings_tile_fill();
			// The same for text that took one of the shared colors.
			rgb_color quiet = r5_settings_quiet_text();
			rgb_color disabled = r5_settings_disabled_text();
			for (int32 i = 0; BView* child = ChildAt(i); i++) {
				r5_settings_follow_tile_fill(child, fTileFill, now);
				r5_settings_follow_text(child, fQuietText, quiet);
				r5_settings_follow_text(child, fDisabledText, disabled);
			}
			fTileFill = now;
			fQuietText = quiet;
			fDisabledText = disabled;
			BWindow::MessageReceived(message);
			break;
		}
		case B_FONTS_UPDATED:
			_FollowText();
			_ApplySizes();
			_ReloadIcons();
			_RemakePage(fCurrent);
			BWindow::MessageReceived(message);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


static bool
module_before(const SettingsModule* left, const SettingsModule* right)
{
	// Information stays first under System. Every other page is
	// alphabetical by its name, in every category. Do not change this
	// order unless the user explicitly asks. See AGENTS.md.
	bool leftInfo = left->Identifier() != NULL
		&& strcmp(left->Identifier(), "information") == 0;
	bool rightInfo = right->Identifier() != NULL
		&& strcmp(right->Identifier(), "information") == 0;
	if (leftInfo != rightInfo)
		return leftInfo;
	// The names are translated, so compare them in the order of the
	// user's language.
	BCollator collator;
	BLocale::Default()->GetCollator(&collator);
	int compare = collator.Compare(left->Name() != NULL ? left->Name() : "",
		right->Name() != NULL ? right->Name() : "");
	if (compare != 0)
		return compare < 0;
	BString leftId(left->Identifier() != NULL ? left->Identifier() : "");
	BString rightId(right->Identifier() != NULL ? right->Identifier() : "");
	return leftId.ICompare(rightId) < 0;
}


static int32
modules_in_category(SettingsManager* manager, const char* categoryId,
	SettingsModule** out, int32 maxOut)
{
	int32 count = 0;
	if (manager == NULL || categoryId == NULL || out == NULL || maxOut <= 0)
		return 0;
	for (int32 i = 0; i < manager->Count(); i++) {
		SettingsModule* module = manager->ModuleAt(i);
		if (module == NULL || module->Category() == NULL
			|| strcmp(module->Category(), categoryId) != 0)
			continue;
		if (count >= maxOut)
			continue;
		int32 at = count;
		while (at > 0 && module_before(module, out[at - 1])) {
			out[at] = out[at - 1];
			at--;
		}
		out[at] = module;
		count++;
	}
	return count;
}


static BBitmap*
home_icon(float side)
{
	// Home and its header show the Settings application's own icon, the
	// blue gear (owner, 19 Dec 2026). The pebble only when that is missing.
	size_t bytes = 0;
	const void* data = be_app->AppResources() != NULL
		? be_app->AppResources()->LoadResource(B_VECTOR_ICON_TYPE,
			"BEOS:ICON", &bytes) : NULL;
	BBitmap* icon = NULL;
	if (data != NULL)
		icon = r5_vector_icon_bitmap(static_cast<const uint8*>(data), bytes,
			side);
	if (icon == NULL)
		icon = r5_pebble_bitmap(side);
	return icon;
}


static BBitmap*
about_page_icon(const char* moduleId, float side)
{
	if (moduleId == NULL)
		return NULL;
	if (strcmp(moduleId, "about") == 0)
		return r5_pebble_bitmap(side);
	if (strcmp(moduleId, "whatsnew") == 0)
		return r5_vector_icon_bitmap(kIconNewsFeed, sizeof(kIconNewsFeed), side);
	if (strcmp(moduleId, "credits") == 0) {
		return r5_vector_icon_bitmap(kIconFolderPeople,
			sizeof(kIconFolderPeople), side);
	}
	if (strcmp(moduleId, "licenses") == 0)
		return r5_vector_icon_bitmap(kIconScroll, sizeof(kIconScroll), side);
	if (strcmp(moduleId, "softwareupdate") == 0) {
		// 13 Dec 2026: Haiku's SoftwareUpdater icon
		return r5_vector_icon_bitmap(kIconSoftwareUpdater,
			sizeof(kIconSoftwareUpdater), side);
	}
	return NULL;
}


/*!	The icon of a page outside About R5: a picture of its own, or its
	program's icon. Nothing is laid over it (owner, 31 Dec 2026), except on
	Online accounts (owner, 9 Dec 2026), which is Haiku's Locale globe with
	People at the lower left (docs/design/MAIL.md, decision 21).
*/
static BBitmap*
module_page_icon(const char* moduleId, float side)
{
	// Six pages have a picture of their own, as they had the icon of another
	// page or of their category (owner, 31 Dec 2026, page_icons.inc). Touch
	// screen is the flat screen with a hand on the glass (owner, 25 Dec
	// 2026). Input's touchpad picture is a resource of Input, not a MIME
	// type (#5670).
	static const struct {
		const char*		id;
		const uint8*	icon;
		size_t			size;
	} kPageIcons[] = {
		{ "theme", kThemeIcon, sizeof(kThemeIcon) },
		{ "fonts", kFontsIcon, sizeof(kFontsIcon) },
		{ "connections", kConnectionsIcon, sizeof(kConnectionsIcon) },
		{ "discovery", kDiscoveryIcon, sizeof(kDiscoveryIcon) },
		{ "gamecontrollers", kGameControllersIcon,
			sizeof(kGameControllersIcon) },
		{ "information", kInformationIcon, sizeof(kInformationIcon) },
		{ "touchpad", kTouchpadIcon, sizeof(kTouchpadIcon) },
		{ "touchscreen", kTouchscreenIcon, sizeof(kTouchscreenIcon) }
	};

	if (moduleId != NULL && strcmp(moduleId, "online") == 0) {
		BBitmap* icon = r5_mime_icon_bitmap("application/x-vnd.Haiku-Locale",
			side);
		uint8* people = NULL;
		size_t size = 0;
		if (icon != NULL
			&& BMimeType("application/x-vnd.Be-PEPL").GetIcon(&people, &size)
				== B_OK) {
			r5_icon_apply_overlay_at(icon, people, size, 0.5f,
				R5_ICON_CORNER_BOTTOM_LEFT);
			delete[] people;
		}
		return icon;
	}
	for (size_t i = 0; moduleId != NULL
			&& i < sizeof(kPageIcons) / sizeof(kPageIcons[0]); i++) {
		if (strcmp(moduleId, kPageIcons[i].id) == 0) {
			return r5_vector_icon_bitmap(kPageIcons[i].icon,
				kPageIcons[i].size, side);
		}
	}
	return r5_mime_icon_bitmap(module_icon(moduleId), side);
}


static bool
is_about_module(const SettingsModule* module)
{
	return module != NULL && module->Category() != NULL
		&& strcmp(module->Category(), "about") == 0;
}


void
SettingsWindow::_BuildSidebar()
{
	fAdjusting = true;
	float side = roundf(be_plain_font->Size() / 13.0f * 24.0f);
	BBitmap* homeIcon = home_icon(side);
	BAppearanceKit::BSidebarItem* home
		= new BAppearanceKit::BSidebarItem(B_TRANSLATE("Home"), "home", homeIcon);
	home->SetEmphasized(true);
	delete homeIcon;
	fList->AddItem(home);
	fList->AddItem(new BAppearanceKit::BSidebarItem("", ""));
	for (uint32 c = 0; c < sizeof(kCategories) / sizeof(kCategories[0]); c++) {
		SettingsModule* modules[64];
		int32 count = modules_in_category(fManager, kCategories[c].id,
			modules, 64);
		if (count == 0)
			continue;
		BBitmap* icon = category_icon(kCategories[c], side);
		BAppearanceKit::BSidebarItem* section
			= new BAppearanceKit::BSidebarItem(
				B_TRANSLATE_NOCOLLECT(kCategories[c].name),
				category_row(kCategories[c].id).String(), icon);
		delete icon;
		section->SetCount(count);
		fList->AddItem(section);
		for (int32 i = count - 1; i >= 0; i--) {
			BString keywords(modules[i]->Description() != NULL
				? modules[i]->Description() : "");
			keywords << " "
				<< (modules[i]->Keywords() != NULL
					? modules[i]->Keywords() : "")
				<< " " << B_TRANSLATE_NOCOLLECT(kCategories[c].name)
				<< " " << kCategories[c].name
				<< " " << modules[i]->Identifier();
			BAppearanceKit::BSidebarItem* page
				= new BAppearanceKit::BSidebarItem(modules[i]->Name(),
					modules[i]->Identifier());
			page->SetKeywords(keywords.String());
			if (modules[i]->RequiresAdmin())
				page->SetBadge(BAppearanceKit::B_SIDEBAR_BADGE_LOCKED);
			// AddUnder inserts each page directly under the category,
			// so adding from the last page leaves Information first.
			fList->AddUnder(page, section);
		}
		fList->Collapse(section);
	}

	// Separator followed by About R5 and its sub-pages (30 Nov 2026):
	// What's new, Credits, License info and, since 13 Dec 2026 (owner),
	// Software update.
	SettingsModule* about = fManager->Find("about");
	if (about != NULL) {
		fList->AddItem(new BAppearanceKit::BSidebarItem("", ""));
		BBitmap* aboutIcon = r5_pebble_bitmap(side);
		BAppearanceKit::BSidebarItem* section
			= new BAppearanceKit::BSidebarItem(about->Name(), "about",
				aboutIcon);
		delete aboutIcon;
		BString aboutKeys(about->Description() != NULL
			? about->Description() : "");
		aboutKeys << " "
			<< (about->Keywords() != NULL ? about->Keywords() : "")
			<< " about";
		section->SetKeywords(aboutKeys.String());
		fList->AddItem(section);

		int32 subCount = 0;
		for (int32 i = (int32)(sizeof(kAboutSubPages)
				/ sizeof(kAboutSubPages[0])) - 1; i >= 0; i--) {
			SettingsModule* sub = fManager->Find(kAboutSubPages[i]);
			if (sub == NULL)
				continue;
			BString keywords(sub->Description() != NULL
				? sub->Description() : "");
			keywords << " "
				<< (sub->Keywords() != NULL ? sub->Keywords() : "")
				<< " " << about->Name()
				<< " About R5 " << sub->Identifier();
			BAppearanceKit::BSidebarItem* page
				= new BAppearanceKit::BSidebarItem(sub->Name(),
					sub->Identifier());
			page->SetKeywords(keywords.String());
			if (sub->RequiresAdmin())
				page->SetBadge(BAppearanceKit::B_SIDEBAR_BADGE_LOCKED);
			fList->AddUnder(page, section);
			subCount++;
		}
		if (subCount > 0)
			section->SetCount(subCount);
		fList->Collapse(section);
	}

	fAdjusting = false;
}


void
SettingsWindow::_ShowHome()
{
	fCurrent = NULL;
	fCurrentCategory = "";
	fCards->SetVisibleItem((int32)0);
	float side = roundf(be_plain_font->Size() / 13.0f * 48.0f);
	BBitmap* icon = home_icon(side);
	_SetHeader(NULL, B_TRANSLATE_SYSTEM_NAME("Settings"),
		B_TRANSLATE("Choose a category, or search for a setting."), icon);
	delete icon;
	fList->ExpandOnly(NULL);
	fList->SelectId("home");
	_ShowRecent();
	_UpdateActions();
	_ApplyPageLock();
	_UpdateTip();
}


void
SettingsWindow::_ShowCategory(const char* categoryId)
{
	if (categoryId == NULL || categoryId[0] == '\0')
		return;
	fCurrent = NULL;
	fCurrentCategory = categoryId;
	BString name("category:");
	name << categoryId;
	BView* existing = fDeck->FindView(name.String());
	if (existing == NULL) {
		existing = _CategoryView(categoryId, _CategoryName(categoryId));
		existing->SetName(name.String());
		fCards->AddView(existing);
	}
	int32 index = fCards->IndexOfView(existing);
	if (index >= 0)
		fCards->SetVisibleItem(index);
	const SettingsCategory* category = NULL;
	for (uint32 i = 0; i < sizeof(kCategories) / sizeof(kCategories[0]); i++) {
		if (strcmp(kCategories[i].id, categoryId) == 0)
			category = &kCategories[i];
	}
	float side = roundf(be_plain_font->Size() / 13.0f * 48.0f);
	BBitmap* icon = category != NULL ? category_icon(*category, side) : NULL;
	_SetHeader(NULL, _CategoryName(categoryId),
		_CategorySummary(categoryId), icon);
	delete icon;
	fList->SelectId(category_row(categoryId).String());
	_UpdateActions();
	_ApplyPageLock();
	_UpdateTip();
}


void
SettingsWindow::_ShowModule(const char* moduleId)
{
	SettingsModule* module = fManager->Find(moduleId);
	if (module == NULL)
		return;
	BView* view = _ModuleView(module);
	if (view == NULL)
		return;
	int32 index = fCards->IndexOfView(view);
	if (index >= 0)
		fCards->SetVisibleItem(index);
	fCurrent = module;
	fCurrentCategory = "";
	float side = roundf(be_plain_font->Size() / 13.0f * 48.0f);
	BBitmap* icon = NULL;
	const char* eyebrow = _CategoryName(module->Category());
	if (is_about_module(module)) {
		icon = about_page_icon(module->Identifier(), side);
		if (strcmp(module->Identifier(), "about") == 0)
			eyebrow = NULL;
	} else {
		icon = module_page_icon(module->Identifier(), side);
	}
	_SetHeader(eyebrow, module->Name(), module->Description(), icon);
	delete icon;
	fList->SelectId(module->Identifier());
	_UpdateActions();
	_ApplyPageLock();
	_UpdateTip();
}


/*!	"--page <id> <arguments>": the arguments go to that page's own view
	(kMsgPageArguments), inside its PageScroller.
*/
void
SettingsWindow::_PassPageArguments(const char* moduleId, BMessage* message)
{
	if (!message->HasString("args"))
		return;
	SettingsModule* module = fManager->Find(moduleId);
	if (module == NULL)
		return;
	BView* scroller = _ModuleView(module);
	BView* page = NULL;
	for (int32 i = 0; scroller != NULL && i < scroller->CountChildren(); i++) {
		BView* child = scroller->ChildAt(i);
		if (dynamic_cast<BScrollBar*>(child) == NULL) {
			page = child;
			break;
		}
	}
	if (page == NULL)
		return;
	BMessage arguments(kMsgPageArguments);
	BStringList list;
	message->FindStrings("args", &list);
	arguments.AddStrings("args", list);
	PostMessage(&arguments, page);
}


void
SettingsWindow::_ApplyCurrent()
{
	if (fCurrent == NULL || !fCurrent->CanSave())
		return;
	if (fCurrent->RequiresAdmin() && !fContext->AdminChangeAllowed()
		&& dynamic_cast<SettingsPersonalPart*>(fCurrent) == NULL)
		return;
	status_t status = fCurrent->SaveSettings(fContext);
	if (status == B_OK) {
		fLastApplyError = B_OK;
		_NoteRecent(fCurrent->Identifier());
		return;
	}
	if (status == fLastApplyError)
		return;
	fLastApplyError = status;
	BString text(B_TRANSLATE("Couldn't apply %name%."));
	text.ReplaceFirst("%name%", fCurrent->Name());
	text << "\n" << strerror(status);
	BAlert* alert = new BAlert("Settings", text.String(), B_TRANSLATE("OK"),
		NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->Go(NULL);
}


void
SettingsWindow::_SetHeader(const char* eyebrow, const char* title,
	const char* description, const BBitmap* icon)
{
	if (fHeader == NULL)
		return;
	fHeader->SetEyebrow(eyebrow);
	fHeader->SetTitle(title);
	fHeader->SetSubtitle(description);
	fHeader->SetIcon(icon);
}


void
SettingsWindow::_UpdateTip()
{
	if (fList == NULL)
		return;
	bool folded = fQuery.Length() == 0;
	for (int32 i = 0; folded && i < fList->CountItems(); i++) {
		BAppearanceKit::BSidebarItem* item
			= dynamic_cast<BAppearanceKit::BSidebarItem*>(fList->ItemAt(i));
		if (item != NULL && item->OutlineLevel() == 0 && item->IsExpanded()
			&& fList->CountItemsUnder(item, true) > 0)
			folded = false;
	}
	fList->SetFooter(folded
		? "type in Search to jump straight to any page." : "");
}


void
SettingsWindow::_NoteRecent(const char* moduleId)
{
	if (fStorage == NULL || moduleId == NULL || moduleId[0] == '\0')
		return;
	BMessage store;
	fStorage->Read("settings-window", store);
	BMessage next;
	next.AddString("recent", moduleId);
	const char* older = NULL;
	int32 kept = 1;
	for (int32 i = 0; store.FindString("recent", i, &older) == B_OK; i++) {
		if (older == NULL || strcmp(older, moduleId) == 0)
			continue;
		if (kept >= 3)
			break;
		next.AddString("recent", older);
		kept++;
	}
	fStorage->Write("settings-window", next);
	_ShowRecent();
}


void
SettingsWindow::_ShowRecent()
{
	if (fHomeView == NULL || fStorage == NULL)
		return;
	BMessage store;
	fStorage->Read("settings-window", store);
	BString names[3];
	BString ids[3];
	int32 count = 0;
	const char* id = NULL;
	for (int32 i = 0; store.FindString("recent", i, &id) == B_OK; i++) {
		SettingsModule* module = fManager->Find(id);
		if (module == NULL)
			continue;
		if (count >= 3)
			break;
		ids[count] = id;
		names[count] = module->Name();
		count++;
	}
	fHomeView->SetRecent(names, ids, count);
}


void
SettingsWindow::_UpdateActions()
{
	bool locked = _WaitsForLock();
	bool revert = fCurrent != NULL && fCurrent->CanSave()
		&& fCurrent->IsModified();
	bool defaults = fCurrent != NULL && fCurrent->CanApplyDefaults();
	bool revertLocked = locked;
	SettingsPersonalPart* personal
		= dynamic_cast<SettingsPersonalPart*>(fCurrent);
	if (personal != NULL && !fLockOpen)
		revertLocked = !personal->IsPersonalModified();
	fRevert->SetEnabled(revert && !revertLocked);
	r5_admin_mark_locked(fRevert, revert && revertLocked);
	fDefaults->SetEnabled(defaults && !locked);
	r5_admin_mark_locked(fDefaults, defaults && locked);
}


//!	The lock is closed and all of the page waits for it.
bool
SettingsWindow::_WaitsForLock() const
{
	return fCurrent != NULL && fCurrent->RequiresAdmin() && !fLockOpen
		&& dynamic_cast<SettingsPersonalPart*>(fCurrent) == NULL;
}


void
SettingsWindow::_ReloadLock(bool pageChanged)
{
	bool administrator = false;
	bool unlocked = false;
	r5_admin_query(administrator, unlocked);
	bool changed = administrator != fLockAdmin || unlocked != fLockOpen;
	fLockAdmin = administrator;
	fLockOpen = unlocked;
	if (fLock != NULL) {
		r5_button_set_lock(fLock, !fLockOpen, fLockButtonHeight);
		if (fLockOpen)
			fLock->SetToolTip(B_TRANSLATE("Lock"));
		else
			fLock->SetToolTip(B_TRANSLATE("Unlock"));
	}
	if (changed || pageChanged) {
		_ApplyPageLock();
		_UpdateActions();
	} else if (fCurrent != NULL && fCurrent->RequiresAdmin()) {
		// A page may have turned a control on since, or shown a part that was
		// not there when the lock opened or closed (a service on Discovery).
		if (fLockOpen)
			_RestoreLockedControls(_PageContent());
		else
			_DisableLocked(_PageContent());
	}
	_UpdateLockHint();
}


void
SettingsWindow::_ApplyPageLock()
{
	BView* content = _PageContent();
	bool wholePage = fCurrent != NULL && fCurrent->RequiresAdmin();
	// Another page marks and grays its own parts, in kMsgRefreshPage.
	if (wholePage)
		_RestoreLockedControls(content);
	if (content != NULL) {
		BMessage refresh(kMsgRefreshPage);
		content->MessageReceived(&refresh);
	}
	if (wholePage && !fLockOpen)
		_DisableLocked(content);
	_UpdateLockHint();
}


// What the window grays on a page that waits for the lock. A menu field and a
// spinner are not a BControl.
static bool
is_page_control(BView* view)
{
	// The tabs of a page change nothing; everyone may look at each tab.
	if (dynamic_cast<BAppearanceKit::BSegmentedControl*>(view) != NULL
		|| dynamic_cast<BScrollBar*>(view) != NULL) {
		return false;
	}
	return dynamic_cast<BControl*>(view) != NULL
		|| dynamic_cast<BMenuField*>(view) != NULL
		|| dynamic_cast<BSpinner*>(view) != NULL
		|| dynamic_cast<BAppearanceKit::BScreenArrangement*>(view) != NULL;
}


static bool
is_page_control_enabled(BView* view)
{
	if (BControl* control = dynamic_cast<BControl*>(view))
		return control->IsEnabled();
	if (BMenuField* field = dynamic_cast<BMenuField*>(view))
		return field->IsEnabled();
	if (BSpinner* spinner = dynamic_cast<BSpinner*>(view))
		return spinner->IsEnabled();
	if (BAppearanceKit::BScreenArrangement* screens
			= dynamic_cast<BAppearanceKit::BScreenArrangement*>(view)) {
		return screens->IsEnabled();
	}
	return false;
}


static void
enable_page_control(BView* view, bool enabled)
{
	if (BControl* control = dynamic_cast<BControl*>(view))
		control->SetEnabled(enabled);
	else if (BMenuField* field = dynamic_cast<BMenuField*>(view))
		field->SetEnabled(enabled);
	else if (BSpinner* spinner = dynamic_cast<BSpinner*>(view))
		spinner->SetEnabled(enabled);
	else if (BAppearanceKit::BScreenArrangement* screens
			= dynamic_cast<BAppearanceKit::BScreenArrangement*>(view)) {
		screens->SetEnabled(enabled);
	}
}


void
SettingsWindow::_RestoreLockedControls(BView* view)
{
	if (view == NULL)
		return;
	if (r5_admin_is_marked_locked(view)) {
		r5_admin_mark_locked(view, false);
		enable_page_control(view, true);
	}
	for (int32 i = 0; BView* child = view->ChildAt(i); i++)
		_RestoreLockedControls(child);
}


void
SettingsWindow::_DisableLocked(BView* view)
{
	if (view == NULL)
		return;
	if (is_page_control(view)) {
		SettingsPersonalPart* personal
			= dynamic_cast<SettingsPersonalPart*>(fCurrent);
		if (personal != NULL && personal->IsPersonalControl(view))
			return;
		if (is_page_control_enabled(view)) {
			enable_page_control(view, false);
			r5_admin_mark_locked(view, true);
		}
		// Its text field or menu bar goes with it.
		return;
	}
	for (int32 i = 0; BView* child = view->ChildAt(i); i++)
		_DisableLocked(child);
}


/*!	"Click the lock to make changes." is there only when something shown now
	waits for the lock.
*/
void
SettingsWindow::_UpdateLockHint()
{
	bool show = !fLockOpen && r5_admin_shows_locked(_PageContent());
	if (show && fLockHint->IsHidden(fLockHint))
		fLockHint->Show();
	else if (!show && !fLockHint->IsHidden(fLockHint))
		fLockHint->Hide();
}


BView*
SettingsWindow::_PageContent() const
{
	if (fCurrent == NULL || fDeck == NULL)
		return NULL;
	BString name("module:");
	name << fCurrent->Identifier();
	BView* scroller = fDeck->FindView(name.String());
	if (scroller == NULL)
		return NULL;
	for (int32 i = 0; i < scroller->CountChildren(); i++) {
		BView* child = scroller->ChildAt(i);
		if (dynamic_cast<BScrollBar*>(child) == NULL)
			return child;
	}
	return NULL;
}


BView*
SettingsWindow::_ModuleView(SettingsModule* module)
{
	BString name("module:");
	name << module->Identifier();
	BView* existing = fDeck->FindView(name.String());
	if (existing != NULL) {
		_RemakePage(module);
		return existing;
	}

	module->LoadSettings(fContext);
	PageScroller* scroller = new PageScroller(_MakePage(module));
	scroller->SetName(name.String());
	fCards->AddView(scroller);
	return scroller;
}


BView*
SettingsWindow::_MakePage(SettingsModule* module)
{
	BView* view = module->CreateView(fContext, BRect(0, 0, 0, 0));
	if (view == NULL) {
		view = new BStringView("no page",
			B_TRANSLATE("Couldn't open this page."));
	}
	r5_settings_apply_plain(view);
	return view;
}


// What a person chose on a page that is no setting: the tab, "More", and the
// row of a list. The names are part of ModuleAPI.md.
struct PageParts {
	std::vector<BControl*>		choices;
	std::vector<BListView*>		lists;
};


static void
collect_page_parts(BView* view, PageParts& parts)
{
	const char* name = view->Name() != NULL ? view->Name() : "";
	if (strcmp(name, "tabs") == 0 || strcmp(name, "more switch") == 0) {
		if (BControl* control = dynamic_cast<BControl*>(view))
			parts.choices.push_back(control);
	}
	if (BListView* list = dynamic_cast<BListView*>(view))
		parts.lists.push_back(list);
	for (int32 i = 0; BView* child = view->ChildAt(i); i++)
		collect_page_parts(child, parts);
}


static void
save_page_choices(BView* page, BMessage& state)
{
	PageParts parts;
	collect_page_parts(page, parts);
	for (size_t i = 0; i < parts.choices.size(); i++)
		state.AddInt32("choice", parts.choices[i]->Value());
	for (size_t i = 0; i < parts.lists.size(); i++) {
		state.AddInt32("rows", parts.lists[i]->CountItems());
		state.AddInt32("row", parts.lists[i]->CurrentSelection());
	}
}


/*!	The page shows its settings already; only what is different is chosen
	again. A list that is still being filled keeps its own choice.
*/
static void
restore_page_choices(BView* page, const BMessage& state)
{
	PageParts parts;
	collect_page_parts(page, parts);
	for (size_t i = 0; i < parts.choices.size(); i++) {
		BControl* control = parts.choices[i];
		const int32 value = state.GetInt32("choice", i, control->Value());
		if (value != control->Value()) {
			control->SetValue(value);
			control->Invoke();
		}
	}
	for (size_t i = 0; i < parts.lists.size(); i++) {
		BListView* list = parts.lists[i];
		const int32 row = state.GetInt32("row", i, -1);
		if (row >= 0 && row != list->CurrentSelection()
			&& state.GetInt32("rows", i, 0) == list->CountItems()) {
			list->Select(row);
			list->ScrollToSelection();
		}
	}
}


static bool
has_open_menu(BView* view)
{
	BMenuField* field = dynamic_cast<BMenuField*>(view);
	if (field != NULL && field->Menu() != NULL
		&& field->Menu()->Window() != NULL) {
		return true;
	}
	for (int32 i = 0; BView* child = view->ChildAt(i); i++) {
		if (has_open_menu(child))
			return true;
	}
	return false;
}


/*!	True while the person is doing something that a new page would end: typing,
	holding the mouse button, or working in a menu, an alert or a window that
	the page opened.
*/
bool
SettingsWindow::_IsPageInUse(BView* scroller, BView* page) const
{
	BTextView* text = dynamic_cast<BTextView*>(CurrentFocus());
	if (text != NULL && text->IsEditable()) {
		for (BView* view = text; view != NULL; view = view->Parent()) {
			if (view == page)
				return true;
		}
	}

	if (!scroller->IsHidden(scroller)) {
		BPoint where;
		uint32 buttons = 0;
		scroller->GetMouse(&where, &buttons, false);
		if (buttons != 0)
			return true;
	}
	if (has_open_menu(page))
		return true;

	for (int32 i = 0; BWindow* window = be_app->WindowAt(i); i++) {
		if (window == this)
			continue;
		// A window that does not answer at once is busy, so it is there.
		if (window->LockWithTimeout(kWindowLockTimeout) != B_OK)
			return true;
		const bool hidden = window->IsHidden();
		window->Unlock();
		if (!hidden)
			return true;
	}
	return false;
}


/*!	Makes a page again that was made with another font or scale (issue #5977).
	While the page is in use nothing happens; the lock's tick and the next time
	the page is shown try again.
*/
void
SettingsWindow::_RemakePage(SettingsModule* module)
{
	SettingsRemadePage* remade = dynamic_cast<SettingsRemadePage*>(module);
	if (remade == NULL || fDeck == NULL)
		return;
	BString name("module:");
	name << module->Identifier();
	PageScroller* scroller
		= dynamic_cast<PageScroller*>(fDeck->FindView(name.String()));
	if (scroller == NULL || !scroller->IsOutOfDate())
		return;
	BView* page = scroller->Content();
	if (_IsPageInUse(scroller, page) || !remade->CanRemakePage(page))
		return;

	BMessage choices;
	save_page_choices(page, choices);
	BMessage state;
	remade->SavePageState(page, &state);

	DisableUpdates();
	// The old view first: its destructor tells the module that it is gone.
	scroller->DeleteContent();
	page = _MakePage(module);
	scroller->SetContent(page);
	remade->RestorePageState(page, state);
	restore_page_choices(page, choices);
	if (module == fCurrent) {
		_ApplyPageLock();
		_UpdateActions();
	}
	EnableUpdates();
}


static BBitmap*
category_icon(const SettingsCategory& category, float side)
{
	if (category.icon != NULL)
		return r5_vector_icon_bitmap(category.icon, category.iconSize, side);
	return r5_mime_icon_bitmap(category.iconSignature, side);
}


static const char*
module_icon(const char* moduleId)
{
	struct IconRow {
		const char* id;
		const char* signature;
	};
	// The pages in kPageIcons of module_page_icon() are drawn from a picture
	// of their own there.
	static const IconRow rows[] = {
		{ "fonts", "application/x-vnd.Haiku-Appearance" },
		{ "look", "application/x-vnd.Haiku-Appearance" },
		{ "deskbar", "application/x-vnd.Haiku-DeskbarPreferences" },
		{ "theme", "application/x-vnd.Haiku-Appearance" },
		{ "tracker", "application/x-vnd.Haiku-TrackerPreferences" },
		{ "wallpaper", "application/x-vnd.Haiku-Backgrounds" },
		{ "information", "application/x-vnd.Haiku-About" },
		{ "notifications", "application/x-vnd.Haiku-Notifications" },
		{ "virtualmemory", "application/x-vnd.Haiku-VirtualMemory" },
		{ "archives", "application/zip" },
		{ "datatranslations", "application/x-vnd.Haiku-DataTranslations" },
		{ "filetypes", "application/x-vnd.Haiku-FileTypes" },
		{ "datetime", "application/x-vnd.Haiku-Time" },
		{ "language", "application/x-vnd.Haiku-Locale" },
		{ "screensaver", "application/x-vnd.Haiku-ScreenSaver" },
		{ "shortcuts", "application/x-vnd.Haiku-Shortcuts" },
		{ "power", "application/x-vnd.Haiku-PowerStatus" },
		{ "display", "application/x-vnd.Haiku-Screen" },
		{ "sound", "application/x-vnd.Haiku-Sounds" },
		{ "keyboard", "application/x-vnd.Haiku-Keymap" },
		{ "mouse", "application/x-vnd.Haiku-Input" },
		{ "touchpad", "application/x-vnd.Haiku-Input" },
		{ "bluetooth", "application/x-vnd.Haiku-BluetoothPrefs" },
		{ "gamecontrollers", "application/x-vnd.Haiku-Devices" },
		{ "printers", "application/x-vnd.Be-PRNT" },
		{ "network", "application/x-vnd.Haiku-Network" },
		{ "wifi", "application/x-vnd.Haiku-WiFi" },
		{ "connections", "application/x-vnd.Haiku-Network" },
		{ "discovery", "application/x-vnd.Haiku-Network" },
		// The old Users program is gone. Sign in ships the same people picture.
		{ "accounts", "application/x-vnd.Haiku-Login" }
	};
	if (moduleId == NULL)
		return NULL;
	for (uint32 i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
		if (strcmp(rows[i].id, moduleId) == 0)
			return rows[i].signature;
	}
	return NULL;
}


BView*
SettingsWindow::_CategoryView(const char* categoryId, const char* name)
{
	(void)name;
	HomeView* home = new HomeView(false);
	SettingsModule* modules[16];
	int32 count = modules_in_category(fManager, categoryId, modules, 16);
	float side = roundf(be_plain_font->Size() / 13.0f * 44.0f);
	for (int32 i = 0; i < count; i++) {
		BMessage* message = new BMessage(kMsgOpenPage);
		message->AddString("module", modules[i]->Identifier());
		BAppearanceKit::BActionCard* card
			= new BAppearanceKit::BActionCard(modules[i]->Identifier(),
				message);
		card->SetTitle(modules[i]->Name());
		card->SetSummary(modules[i]->Description());
		BBitmap* icon = module_page_icon(modules[i]->Identifier(), side);
		card->SetIcon(icon);
		delete icon;
		card->SetTarget(this);
		home->AddCard(card);
	}
	return new PageScroller(home);
}


bool
SettingsWindow::_Matches(SettingsModule* module, const char* query) const
{
	if (module == NULL)
		return false;
	if (query == NULL || query[0] == '\0')
		return true;
	BString hay(module->Name());
	// The id is the English name ("wallpaper", "display"), so an English
	// word still finds a page when Settings runs in another language.
	hay << " " << module->Description() << " " << module->Keywords()
		<< " " << _CategoryName(module->Category()) << " "
		<< module->Identifier();
	return hay.IFindFirst(query) >= 0;
}


const char*
SettingsWindow::_CategoryName(const char* categoryId) const
{
	if (categoryId == NULL)
		return "";
	if (strcmp(categoryId, "about") == 0)
		return B_TRANSLATE("About R5");
	for (uint32 i = 0; i < sizeof(kCategories) / sizeof(kCategories[0]); i++) {
		if (strcmp(kCategories[i].id, categoryId) == 0)
			return B_TRANSLATE_NOCOLLECT(kCategories[i].name);
	}
	return categoryId;
}


const char*
SettingsWindow::_CategorySummary(const char* categoryId) const
{
	if (categoryId == NULL)
		return "";
	for (uint32 i = 0; i < sizeof(kCategories) / sizeof(kCategories[0]); i++) {
		if (strcmp(kCategories[i].id, categoryId) == 0)
			return B_TRANSLATE_NOCOLLECT(kCategories[i].summary);
	}
	return "";
}


void
SettingsWindow::_SelectSidebar(const char* moduleId)
{
	fAdjusting = true;
	if (moduleId == NULL)
		fList->SelectId("home");
	else
		fList->SelectId(moduleId);
	fAdjusting = false;
}


/*!	The desktop may have another scale: the icons of the window are made
	again, sharp for it. The page hears B_SCREEN_CHANGED itself.
*/
void
SettingsWindow::ScreenChanged(BRect frame, color_space space)
{
	BWindow::ScreenChanged(frame, space);
	_ReloadIcons();
	_RemakePage(fCurrent);
	r5_button_set_lock(fLock, !fLockOpen, fLockButtonHeight);
	_FitOnScreen();
}


/*!	A larger scale leaves fewer units on the screen (docs/design/SCALING.md):
	the window gets no larger than there is room beside the Deskbar, and not
	smaller than its smallest size. When there is room again it gets back the
	size it had. A window that keeps its size is not moved.
*/
void
SettingsWindow::_FitOnScreen()
{
	BScreen screen(this);
	BRect room = screen.Frame();
	r5_screen_work_area(screen.ID(), &room);

	const BSize before = Frame().Size();
	if (before != fFittedSize) {
		// the person's own choice since the last time
		fWantedSize = before;
	}
	BRect outer = DecoratorFrame();
	const float sides = outer.Width() - before.width;
	const float ends = outer.Height() - before.height;
	const BSize free(room.Width() - sides, room.Height() - ends);

	// The smallest size grows with the text as far as the screen has room.
	const BSize least(
		std::max(kMinWindowWidth,
			std::min(roundf(kMinWindowWidth * fGrowth), free.width)),
		std::max(kMinWindowHeight,
			std::min(roundf(kMinWindowHeight * fGrowth), free.height)));
	SetSizeLimits(least.width, 4096, least.height, 4096);

	// 24 and 14 are the insets and the room between the columns, as in
	// _ApplySizes().
	const float columns = ceilf(be_plain_font->Size() / 13.0f * 38.0f);
	const float list = std::max(kSidebarWidth,
		std::min(roundf(kSidebarWidth * fGrowth),
			floorf(least.width - kMinPageWidth * fGrowth - columns)));
	if (list != fListWidth) {
		fListWidth = list;
		_ApplySizes();
	}

	ResizeTo(std::min(fWantedSize.width, free.width),
		std::min(fWantedSize.height, free.height));
	fFittedSize = Frame().Size();
	if (fFittedSize == before)
		return;

	// With its tab and border inside that room. The smallest size may need
	// the part along the Deskbar too.
	outer = DecoratorFrame();
	if (outer.Width() > room.Width() || outer.Height() > room.Height())
		room = screen.Frame();
	const float left = std::max(room.left,
		std::min(outer.left, room.right - outer.Width()));
	const float top = std::max(room.top,
		std::min(outer.top, room.bottom - outer.Height()));
	MoveBy(left - outer.left, top - outer.top);
}


/*!	The text has another size: the window grows or shrinks with it, also one
	that the person gave a size of their own.
*/
void
SettingsWindow::_FollowText()
{
	const float growth = text_growth();
	if (growth == fGrowth)
		return;

	const BSize now = Frame().Size();
	if (now != fFittedSize)
		fWantedSize = now;
	fWantedSize.width = roundf(fWantedSize.width * growth / fGrowth);
	fWantedSize.height = roundf(fWantedSize.height * growth / fGrowth);
	// so that _FitOnScreen() does not take it for the person's choice
	fFittedSize = now;
	fGrowth = growth;
	_FitOnScreen();
}


/*!	The sizes that go with the font: when the window is made, and again when
	the font changes, by the person or with the scale (docs/design/SCALING.md).
*/
void
SettingsWindow::_ApplySizes()
{
	const float u = be_plain_font->Size() / 13.0f;
	// Both columns leave u*12 above their bottom row, so the list and the
	// page end on the same line, as in the mockup.
	fRootLayout->SetSpacing(u * 12.0f);
	fRootLayout->SetInsets(u * 12.0f);
	fColumnsLayout->SetSpacing(u * 14.0f);
	fListLayout->SetSpacing(u * 12.0f);
	fPageLayout->SetSpacing(u * 12.0f);
	fButtonsLayout->SetSpacing(u * 6.0f);

	fListFrame->SetExplicitMinSize(BSize(fListWidth, 160));
	fListFrame->SetExplicitMaxSize(BSize(fListWidth, B_SIZE_UNLIMITED));

	const float height = u * 34.0f;
	const BSize search(fListWidth, height);
	fSearch->SetExplicitMinSize(search);
	fSearch->SetExplicitMaxSize(search);
	fSearch->SetExplicitPreferredSize(search);
	if (fSearch->TextView() != NULL)
		fSearch->TextView()->SetFontAndColor(r5_settings_plain_font());

	fLockButtonHeight = height;
	r5_button_set_lock(fLock, !fLockOpen, height);
	const BSize lock(u * 38.0f, height);
	fLock->SetExplicitMinSize(lock);
	fLock->SetExplicitMaxSize(lock);
	fLock->SetExplicitPreferredSize(lock);
	const BSize button(B_SIZE_UNSET, height);
	fRevert->SetExplicitMinSize(button);
	fRevert->SetExplicitMaxSize(button);
	fDefaults->SetExplicitMinSize(button);
	fDefaults->SetExplicitMaxSize(button);
}


void
SettingsWindow::_ReloadIcons()
{
	if (fList != NULL) {
		float side = roundf(be_plain_font->Size() / 13.0f * 24.0f);
		if (BAppearanceKit::BSidebarItem* home = fList->ItemForId("home")) {
			BBitmap* homeIcon = home_icon(side);
			home->SetIcon(homeIcon);
			delete homeIcon;
		}
		for (uint32 c = 0; c < sizeof(kCategories) / sizeof(kCategories[0]); c++) {
			BAppearanceKit::BSidebarItem* section
				= fList->ItemForId(category_row(kCategories[c].id).String());
			if (section == NULL)
				continue;
			BBitmap* icon = category_icon(kCategories[c],
				side);
			section->SetIcon(icon);
			delete icon;
		}
		if (BAppearanceKit::BSidebarItem* about = fList->ItemForId("about")) {
			BBitmap* pebble = r5_pebble_bitmap(side);
			about->SetIcon(pebble);
			delete pebble;
		}
		fList->Invalidate();
	}

	if (fHomeView != NULL) {
		float cardSide = roundf(be_plain_font->Size() / 13.0f * 44.0f);
		for (uint32 i = 0; i < sizeof(kCategories) / sizeof(kCategories[0]); i++) {
			BAppearanceKit::BActionCard* card
				= dynamic_cast<BAppearanceKit::BActionCard*>(
					fHomeView->FindView(kCategories[i].id));
			if (card == NULL)
				continue;
			BBitmap* icon = category_icon(kCategories[i],
				cardSide);
			card->SetIcon(icon);
			delete icon;
		}
	}

	// the category pages that were opened
	for (uint32 i = 0; i < sizeof(kCategories) / sizeof(kCategories[0]); i++) {
		BString name("category:");
		name << kCategories[i].id;
		BView* page = fDeck->FindView(name.String());
		if (page == NULL)
			continue;
		SettingsModule* modules[16];
		int32 count = modules_in_category(fManager, kCategories[i].id,
			modules, 16);
		float cardSide = roundf(be_plain_font->Size() / 13.0f * 44.0f);
		for (int32 m = 0; m < count; m++) {
			BAppearanceKit::BActionCard* card
				= dynamic_cast<BAppearanceKit::BActionCard*>(
					page->FindView(modules[m]->Identifier()));
			if (card == NULL)
				continue;
			BBitmap* icon = module_page_icon(modules[m]->Identifier(),
				cardSide);
			card->SetIcon(icon);
			delete icon;
		}
	}

	float headerSide = roundf(be_plain_font->Size() / 13.0f * 48.0f);
	if (fCurrent != NULL) {
		BBitmap* icon = NULL;
		if (is_about_module(fCurrent))
			icon = about_page_icon(fCurrent->Identifier(), headerSide);
		else {
			icon = module_page_icon(fCurrent->Identifier(), headerSide);
		}
		if (fHeader != NULL)
			fHeader->SetIcon(icon);
		delete icon;
	} else if (fCurrentCategory.Length() > 0) {
		const SettingsCategory* category = NULL;
		for (uint32 i = 0; i < sizeof(kCategories) / sizeof(kCategories[0]); i++) {
			if (strcmp(kCategories[i].id, fCurrentCategory.String()) == 0)
				category = &kCategories[i];
		}
		BBitmap* icon = category != NULL
			? category_icon(*category, headerSide) : NULL;
		if (fHeader != NULL)
			fHeader->SetIcon(icon);
		delete icon;
	} else if (fHeader != NULL) {
		BBitmap* icon = home_icon(headerSide);
		fHeader->SetIcon(icon);
		delete icon;
	}
}


// #pragma mark - The index of the pages (issue #5695)


/*!	The newest modification time, in seconds, of the add-ons/Settings
	folders and the files in them: the folders of
	SettingsManager::LoadAddOns(), and of settings-index, which has the
	pictures of the pages in it. libr5ui's r5_settings_find_pages() uses
	the same rule (newest_settings_addon() in distro/ui/R5UI.cpp) to see
	that the index is older than those. A change of either is a change
	of the index format.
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


static void
add_index_page(BMessage& index, SettingsModule* module,
	const BString& keywords)
{
	index.AddString("id", module->Identifier());
	index.AddString("name", module->Name());
	index.AddString("description",
		module->Description() != NULL ? module->Description() : "");
	index.AddString("keywords", keywords);
	// The page's own icon, as the list and its header show it, so the
	// Deskbar does not load an add-on. About R5 itself has none here: its
	// icon is the pebble, which every program draws itself (AGENTS.md, "The
	// pebble"), and the Deskbar draws the pebble for it.
	float side = r5_settings_page_icon_side();
	BBitmap* icon = NULL;
	if (strcmp(module->Identifier(), "about") != 0) {
		icon = is_about_module(module)
			? about_page_icon(module->Identifier(), side)
			: module_page_icon(module->Identifier(), side);
	}
	BMessage archive;
	if (icon != NULL && icon->Archive(&archive) != B_OK)
		archive.MakeEmpty();
	// An archive has no sharp picture (R5Icons.h), so it goes along beside it.
	const BBitmap* sharp = r5_bitmap_sharp(icon);
	BMessage sharpArchive;
	if (!archive.IsEmpty() && sharp != NULL
		&& sharp->Archive(&sharpArchive) == B_OK) {
		archive.AddMessage("sharp", &sharpArchive);
	}
	delete icon;
	index.AddMessage("icon", &archive);
}


status_t
write_settings_index(SettingsManager* manager)
{
	if (manager == NULL)
		return B_BAD_VALUE;

	BMessage index('R5pi');
	BMessage languages;
	BString language;
	if (BLocaleRoster::Default() != NULL
		&& BLocaleRoster::Default()->GetPreferredLanguages(&languages)
			== B_OK) {
		languages.FindString("language", 0, &language);
	}
	index.AddString("language", language);
	index.AddInt64("newest", newest_settings_addon());
	index.AddFloat("icon side", r5_settings_page_icon_side());
	index.AddFloat("icon scale", r5_sharp_scale());

	// The category names from Settings' own catalog by its name, as
	// settings-index, a program of its own, has no catalog of this file.
	BCatalog settingsCatalog("x-vnd.R5OS-Settings");

	// The order and the words of the list (_BuildList()): the categories
	// with their pages, then About R5 and its pages.
	for (uint32 c = 0; c < sizeof(kCategories) / sizeof(kCategories[0]); c++) {
		SettingsModule* modules[64];
		int32 count = modules_in_category(manager, kCategories[c].id,
			modules, 64);
		for (int32 i = 0; i < count; i++) {
			BString keywords(modules[i]->Description() != NULL
				? modules[i]->Description() : "");
			keywords << " "
				<< (modules[i]->Keywords() != NULL
					? modules[i]->Keywords() : "")
				<< " " << (settingsCatalog.InitCheck() == B_OK
					? settingsCatalog.GetString(kCategories[c].name,
						B_TRANSLATION_CONTEXT)
					: kCategories[c].name)
				<< " " << kCategories[c].name
				<< " " << modules[i]->Identifier();
			add_index_page(index, modules[i], keywords);
		}
	}
	SettingsModule* about = manager->Find("about");
	if (about != NULL) {
		BString keywords(about->Description() != NULL
			? about->Description() : "");
		keywords << " " << (about->Keywords() != NULL ? about->Keywords() : "")
			<< " about";
		add_index_page(index, about, keywords);
		for (uint32 i = 0;
				i < sizeof(kAboutSubPages) / sizeof(kAboutSubPages[0]); i++) {
			SettingsModule* sub = manager->Find(kAboutSubPages[i]);
			if (sub == NULL)
				continue;
			BString subKeywords(sub->Description() != NULL
				? sub->Description() : "");
			subKeywords << " "
				<< (sub->Keywords() != NULL ? sub->Keywords() : "")
				<< " " << about->Name() << " About R5 " << sub->Identifier();
			add_index_page(index, sub, subKeywords);
		}
	}

	BPath path;
	status_t status = find_directory(B_USER_CACHE_DIRECTORY, &path, true);
	if (status == B_OK)
		status = path.Append("r5-settings");
	if (status == B_OK) {
		status = create_directory(path.Path(), 0700);
		if (status == B_FILE_EXISTS)
			status = B_OK;
	}
	if (status == B_OK)
		status = path.Append("pages");
	ssize_t size = index.FlattenedSize();
	char* data = status == B_OK && size > 0 ? new(std::nothrow) char[size]
		: NULL;
	if (status == B_OK && data == NULL)
		status = B_NO_MEMORY;
	if (status == B_OK)
		status = index.Flatten(data, size);
	if (status == B_OK)
		status = r5_replace_file(path.Path(), data, size);
	delete[] data;
	if (status != B_OK)
		syslog(LOG_ERR, "settings: page index: %s", strerror(status));
	return status;
}
