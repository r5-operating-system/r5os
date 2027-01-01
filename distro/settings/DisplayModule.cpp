/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Display page. Sets the screen mode through BScreen, the same call the
 * separate Screen program uses. That program stays installed.
 */



#include "DisplayScreens.h"
#include "NetworkPage.h"
#include "SettingsFont.h"
#include "SettingsMessages.h"
#include "SettingsModule.h"

#include <AdminLock.h>
#include <Alert.h>
#include <Box.h>
#include <Button.h>
#include <Card.h>
#include <CheckBox.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <InterfacePrivate.h>
#include <LayoutBuilder.h>
#include <GridView.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageFilter.h>
#include <MessageRunner.h>
#include <OS.h>
#include <PopUpMenu.h>
#include <R5ScreenPlaces.h>
#include <R5UI.h>
#include <Screen.h>
#include <Slider.h>
#include <ScreenArrangement.h>
#include <SensorRoster.h>
#include <Spinner.h>
#include <String.h>
#include <StringFormat.h>
#include <StringView.h>
#include <TextView.h>

#include <driver_settings.h>
#include <drivers/safemode_settings.h>
#include <r5_gpu_maker.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Display"


using BAppearanceKit::BCard;
using BAppearanceKit::BScreenArrangement;
using BAppearanceKit::screen_tile;


static const uint32 kMsgResolution = 'dres';
static const uint32 kMsgColors = 'dcol';
static const uint32 kMsgRefresh = 'dref';
static const uint32 kMsgScope = 'dscp';
static const uint32 kMsgColumns = 'dcln';
static const uint32 kMsgRows = 'drow';
static const uint32 kMsgApply = 'dapp';
static const uint32 kMsgDisplayChoice = 'ddch';
static const uint32 kMsgDisplayTimeout = 'ddto';
static const uint32 kMsgScreen = 'dscr';
// Round 10 (docs/DISPLAY-CORE.md): a screen dragged to a new place, and the
// check for a monitor plugged in or out.
static const uint32 kMsgPlace = 'dplc';
static const uint32 kMsgScreensPoll = 'dspl';
static const uint32 kMsgMainScreen = 'dmai';
static const uint32 kMsgScale = 'dscl';
static const uint32 kMsgHDR = 'dhdr';
static const uint32 kMsgWhite = 'dwht';
static const uint32 kMsgWhiteMoves = 'dwhm';
static const int32 kMaxScreens = 8;
// room for r5_screen_scale_steps()
static const int32 kMaxScales = 16;
// In units of unit(). With these the page fits the window as it opens, 1030 by
// 610 at font 12, with every row and two lines of hint under Scale.
static const float kArrangementHeight = 132.0f;
static const float kRowSpacing = 5.0f;
	// the mockup's (docs/design/scaling-mockup)
static const int32 kMaxWorkspaces = 32;
// cd/m2; app_server's least for ordinary white in HDR (HDRScreen.h)
static const int32 kLeastWhite = 100;
	// as app_server's
static const float kSameRefresh = 0.05f;
	// display_refresh_rate() rounds to 0.1 Hz; 59.9 and 60 are two choices


struct DisplayChoice {
	int32		width;
	int32		height;
	color_space	space;
	float		refresh;
	bool		allWorkspaces;
	uint32		columns;
	uint32		rows;

	bool		operator==(const DisplayChoice& other) const
	{
		return width == other.width && height == other.height
			&& space == other.space
			&& fabs(refresh - other.refresh) < kSameRefresh
			&& allWorkspaces == other.allWorkspaces
			&& columns == other.columns && rows == other.rows;
	}

	bool		operator!=(const DisplayChoice& other) const
	{
		return !(*this == other);
	}
};


static float
unit()
{
	float size = be_plain_font != NULL ? be_plain_font->Size() : 13.0f;
	return size / 13.0f;
}


static rgb_color
quiet_color(uint8 amount)
{
	return mix_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
		ui_color(B_DOCUMENT_TEXT_COLOR), amount);
}


static BFont
sized_font(float size, bool bold)
{
	BFont font(bold ? be_bold_font : be_plain_font);
	font.SetSize(size);
	return font;
}


//!	A line of text on a box. A long one is cut off, not the page made wider.
static BStringView*
box_line(const char* name, const char* text = "")
{
	BStringView* view = new BStringView(name, text);
	view->SetViewColor(network_box_fill());
	view->SetLowColor(network_box_fill());
	view->SetTruncation(B_TRUNCATE_END);
	view->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	view->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return view;
}


static void
format_scale(float scale, BString& text)
{
	text.SetToFormat("%" B_PRId32 " %%", (int32)(scale * 100.0f + 0.5f));
}


static void
show_marked_label(BMenu* menu, const char* fallback)
{
	if (menu == NULL || menu->Superitem() == NULL)
		return;
	BMenuItem* marked = menu->FindMarked();
	if (marked != NULL)
		menu->Superitem()->SetLabel(marked->Label());
	else if (fallback != NULL)
		menu->Superitem()->SetLabel(fallback);
}


class DisplayModule;


class WorkspaceGrid : public BView {
public:
								WorkspaceGrid();
			void				SetGrid(uint32 columns, uint32 rows);
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	BSize				MinSize();
	virtual	BSize				PreferredSize();

private:
			BRect				_Cell(int32 column, int32 row) const;
			BSize				_Size() const;

			uint32				fColumns;
			uint32				fRows;
			BMessageFilter*		fFilter;
};


class WorkspaceWatch : public BMessageFilter {
public:
								WorkspaceWatch(WorkspaceGrid* grid)
									:
									BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE),
									fGrid(grid)
								{
								}

	virtual	filter_result		Filter(BMessage* message, BHandler** target)
								{
									(void)target;
									if (message->what == B_WORKSPACE_ACTIVATED
										|| message->what
											== B_WORKSPACES_CHANGED)
										fGrid->Invalidate();
									return B_DISPATCH_MESSAGE;
								}

private:
			WorkspaceGrid*		fGrid;
};


class DisplayView : public BGroupView {
public:
								DisplayView(DisplayModule* module);
	virtual						~DisplayView();
	virtual	void				AttachedToWindow();
	virtual	void				AllAttached();
	virtual	void				MessageReceived(BMessage* message);
			void				ShowChoice(const DisplayChoice& choice,
									bool hardware);
			void				CancelConfirm();
			// Scale, and the tiles that choose the screen it is for. A tile
			// that is moved asks for the lock itself (_Placed()).
			bool				IsPersonal(BView* view) const
									{ return view == fScaleField
										|| view == fScreens || view == fWhite; }

private:
			void				_ApplySizes();
			void				_FillGraphics();
			void				_FillMenus();
			void				_UpdateHDR();
			void				_AskToKeep();
			void				_ShowHDRError(bool on, status_t status);
			void				_FillRefresh();
			void				_FillScale();
			void				_MarkChoice();
			void				_ReadMenus();
			void				_UpdatePicture();
			void				_UpdateApply();
			void				_Edited(bool workspaces);
			void				_Placed();
			void				_MakeMain();
			bool				_StoreLayout(const char* mainKey,
									int32 mainId);
			void				_PollScreens();
			void				_ScreenListChanged();

			DisplayModule*		fModule;
			bool				fUpdating;
			bool				fConfirming;
			bool				fKeepTiles;
			BAlert*				fAlert;
			BMessageRunner*		fConfirmRunner;
			BCard*				fArrangement;
			BStringView*		fArrangeTitle;
			BStringView*		fArrangeHint;
			BScreenArrangement*	fScreens;
			BGroupView*			fScreenGroup;
			BBox*				fScreenBox;
			BGroupView*			fWorkGroup;
			BStringView*		fScreenLabel;
			BMenuField*			fResolutionField;
			BMenuField*			fColorsField;
			BMenuField*			fRefreshField;
			BMenuField*			fScopeField;
			BMenuField*			fScaleField;
			BPopUpMenu*			fScaleMenu;
			BTextView*			fScaleHint;
			BLayoutItem*		fColorsLabelItem;
			BLayoutItem*		fColorsMenuItem;
			BStringView*		fHDRLabel;
			BStringView*		fHDRValue;
			BGroupView*			fHDRGroup;
			BCheckBox*			fHDRCheck;
			BStringView*		fWhiteLabel;
			BSlider*			fWhite;
			BSpinner*			fColumns;
			BSpinner*			fRows;
			BTextView*			fWorkspaceLine;
			WorkspaceGrid*		fGrid;
			BPopUpMenu*			fScopeMenu;
			BMenuItem*			fAllItem;
			BPopUpMenu*			fResolutionMenu;
			BPopUpMenu*			fColorsMenu;
			BPopUpMenu*			fRefreshMenu;
			BButton*			fApply;
			BCheckBox*			fMainCheck;
			bool				fSelectMain;
			BGridView*			fSpinners;
			BGroupLayout*		fWorkRow;
			BGroupLayout*		fBoxRow;
			BGroupLayout*		fBoxColumn;
			BGroupView*			fGraphicsGroup;
			BStringView*		fCardName;
			BStringView*		fCardDriver;
			BStringView*		fCardAccelerated;
			BMessageRunner*		fPollRunner;
			BString				fScreensSeen;
			int32				fKeyIds[kMaxScreens];
			BString				fKeys[kMaxScreens];
			int32				fKeyCount;
};


class DisplayModule : public SettingsModule, public SettingsPersonalPart {
public:
								DisplayModule();
	virtual						~DisplayModule();

	virtual	const char*			Identifier() const { return "display"; }
	virtual	const char*			Name() const { return B_TRANSLATE("Display"); }
	virtual	const char*			Category() const { return "system"; }
	virtual	const char*			Description() const
		{ return B_TRANSLATE("Screens, resolution and workspaces"); }
	virtual	const char*			Keywords() const
		{ return B_TRANSLATE_COMMENT(
			"screen display resolution refresh colors workspaces scale "
			"larger text zoom dpi",
			"Search words, separated by spaces. Keep the English "
			"words and add words in your language."); }
	virtual	bool				RequiresAdmin() const { return true; }
			bool				Unlocked() const;

	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame);
	virtual	status_t			LoadSettings(SettingsContext* context);
	virtual	status_t			SaveSettings(SettingsContext* context);
	virtual	status_t			RevertSettings(SettingsContext* context);
	virtual	bool				IsModified() const;
	virtual	bool				CanApplyDefaults() const;
	virtual	status_t			ApplyDefaults(SettingsContext* context);

	// Scale is the person's own and does not wait for the lock, and neither
	// does choosing the screen it is for.
	virtual	bool				IsPersonalControl(BView* view) const;
	virtual	bool				IsPersonalModified() const;

			// The selected screen's (docs/design/SCALING.md): what
			// app_server uses now.
			void				ReadScale();
			float				Scale() const { return fScale; }
			float				RecommendedScale() const
									{ return fRecommendedScale; }
			const float*		Scales() const { return fScales; }
			int32				CountScales() const { return fScaleCount; }
			status_t			SetScale(float scale);
			// Every place of the tiles in pixels, relative to the main
			// screen's, as display_screen_store_layout() stores them.
			static void			PlacesInPixels(const int32* ids,
									const BRect* frames, int32 count,
									int32 mainIndex, int32* x, int32* y);

			const DisplayChoice& Selected() const { return fSelected; }
			const DisplayChoice& Active() const { return fActive; }
			display_mode*		Modes() const { return fModes; }
			uint32				ModeCount() const { return fModeCount; }
			void				UserEdited(const DisplayChoice& choice,
									bool workspaces);
			status_t			Apply();
			// An error: HDR was not kept, and would not go off.
			status_t			Settle(bool keep);
			// On waits for Settle(); off is stored at once.
			status_t			SetHDR(bool on);
			void				SetWhite(int32 white, bool store);
			BString				ScreenKey(int32 id) const;
			void				ClearView(DisplayView* view);
			// Round 10: the screen the menus are for, and where a further
			// screen goes.
			int32				ScreenId() const { return fScreenId; }
			bool				SelectScreen(int32 id);
			// A screen came, went or became the main one.
			void				ScreensChanged();
			status_t			StorePlace(const char* key, int32 x, int32 y);
			// The places of several monitors relative to the main screen,
			// and the main screen (mainKey NULL: unchanged).
			status_t			StoreLayout(const char* mainKey,
									const char* const* keys, const int32* x,
									const int32* y, int32 count);

private:
			struct opened_screen {
				int32			id;
				display_mode	mode;
				display_mode	modes[kMaxWorkspaces];
					// per workspace; mode is that of the one on screen
				bool			hasMode;
				bool			main;
				BString			key;
				bool			placed;
					// there when the page opened: x and y hold
				int32			x;
				int32			y;
				float			scale;
					// the person's choice, 0 without one
				DisplayHDR		hdr;
			};
			bool				_WhiteChanged() const;
			bool				_HDRChanged() const;
			void				_CaptureOpened();
			void				_CaptureScreen(const DisplayScreen& screen);
			void				_LoadScreen();
			bool				_OtherScreenChanged() const;
			bool				_Match(const DisplayChoice& choice,
									display_mode& mode) const;
			status_t			_SetMode(const display_mode& mode,
									bool all, bool makeDefault);
			void				_RestoreHardware();
			status_t			_RestoreScales();
			// The person's choice, 0 without one; false when that screen
			// is not there.
			bool				_ChosenScale(int32 id, float& scale) const;
			// The scale that choice gives.
			static float		_ScaleFor(int32 id, float chosen);

			DisplayView*		fView;
			SettingsContext*	fContext;
			display_mode*		fModes;
			uint32				fModeCount;
			DisplayChoice		fOpened;
			DisplayChoice		fActive;
			DisplayChoice		fSelected;
			display_mode		fPreviousMode;
			DisplayChoice		fPreviousChoice;
			int32				fSettled;
			bool				fTiming;
			int32				fScreenId;
			opened_screen		fOpenedScreens[kMaxScreens];
			int32				fOpenedCount;
			uint32				fOpenedColumns;
			uint32				fOpenedRows;
			bool				fPlaced;
			float				fScale;
			float				fRecommendedScale;
			float				fScales[kMaxScales];
			int32				fScaleCount;
			// the person's choice, 0 without one
			float				fChosenScale;
			// the screen whose HDR waits for Keep or Undo, by its key
			BString				fTriedHDR;
};


WorkspaceGrid::WorkspaceGrid()
	:
	BView("workspaces", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fColumns(1),
	fRows(1),
	fFilter(NULL)
{
	SetViewColor(network_box_fill());
}


void
WorkspaceGrid::SetGrid(uint32 columns, uint32 rows)
{
	if (columns < 1)
		columns = 1;
	if (rows < 1)
		rows = 1;
	fColumns = columns;
	fRows = rows;
	Invalidate();
	InvalidateLayout();
}


BSize
WorkspaceGrid::_Size() const
{
	float u = unit();
	float width = u * 4.0f * 2.0f + fColumns * u * 34.0f
		+ (fColumns > 1 ? (fColumns - 1) * u * 3.0f : 0);
	float height = u * 4.0f * 2.0f + fRows * u * 22.0f
		+ (fRows > 1 ? (fRows - 1) * u * 3.0f : 0);
	return BSize(width, height);
}


BSize
WorkspaceGrid::MinSize()
{
	return _Size();
}


BSize
WorkspaceGrid::PreferredSize()
{
	return _Size();
}


BRect
WorkspaceGrid::_Cell(int32 column, int32 row) const
{
	float u = unit();
	float left = u * 4.0f + column * (u * 34.0f + u * 3.0f);
	float top = u * 4.0f + row * (u * 22.0f + u * 3.0f);
	return BRect(left, top, left + u * 34.0f - 1, top + u * 22.0f - 1);
}


void
WorkspaceGrid::Draw(BRect updateRect)
{
	(void)updateRect;
	float u = unit();
	SetHighColor(network_box_fill());
	FillRect(Bounds());
	int32 current = current_workspace();
	// The frame and the gaps are one dark plate (#3b3f46). The cells sit on
	// it: the current one in the selection colour, the others in a lighter
	// desktop colour.
	rgb_color frame = mix_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		ui_color(B_DOCUMENT_TEXT_COLOR), 200);
	BSize size = _Size();
	BRect plate(0, 0, size.width - 1, size.height - 1);
	SetHighColor(frame);
	r5_fill_round_rect(this, plate, u * 3.0f, u * 3.0f);
	// The desktop colour itself, so a change on the Wallpaper page or a colour
	// dropped on the desktop shows here (issue #4615).
	rgb_color other = tint_color(BScreen(Window()).DesktopColor(),
		B_LIGHTEN_2_TINT);
	for (uint32 row = 0; row < fRows; row++) {
		for (uint32 column = 0; column < fColumns; column++) {
			BRect cell = _Cell(column, row);
			int32 index = (int32)(row * fColumns + column);
			SetHighColor(index == current
				? ui_color(B_STATUS_BAR_COLOR) : other);
			FillRect(cell);
		}
	}
}


void
WorkspaceGrid::MouseDown(BPoint where)
{
	for (uint32 row = 0; row < fRows; row++) {
		for (uint32 column = 0; column < fColumns; column++) {
			if (_Cell(column, row).Contains(where)) {
				activate_workspace((int32)(row * fColumns + column));
				Invalidate();
				return;
			}
		}
	}
}


void
WorkspaceGrid::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (fFilter == NULL && Window() != NULL) {
		fFilter = new WorkspaceWatch(this);
		Window()->AddCommonFilter(fFilter);
	}
}


void
WorkspaceGrid::DetachedFromWindow()
{
	if (fFilter != NULL && Window() != NULL)
		Window()->RemoveCommonFilter(fFilter);
	delete fFilter;
	fFilter = NULL;
	BView::DetachedFromWindow();
}


DisplayModule::DisplayModule()
	:
	fView(NULL),
	fContext(NULL),
	fModes(NULL),
	fModeCount(0),
	fSettled(1),
	fTiming(false),
	fScreenId(B_MAIN_SCREEN_ID.id),
	fOpenedCount(0),
	fOpenedColumns(1),
	fOpenedRows(1),
	fPlaced(false),
	fScale(1.0f),
	fRecommendedScale(1.0f),
	fScaleCount(0),
	fChosenScale(0)
{
	memset(&fPreviousMode, 0, sizeof(fPreviousMode));
	fOpened.width = 0;
	fOpened.height = 0;
	fOpened.space = B_RGB32;
	fOpened.refresh = 0;
	fOpened.allWorkspaces = true;
	fOpened.columns = 1;
	fOpened.rows = 1;
	fActive = fOpened;
	fSelected = fOpened;
	fPreviousChoice = fOpened;
}


DisplayModule::~DisplayModule()
{
	free(fModes);
}


BView*
DisplayModule::CreateView(SettingsContext* context, BRect frame)
{
	(void)frame;
	fContext = context;
	fView = new DisplayView(this);
	return fView;
}


bool
DisplayModule::Unlocked() const
{
	return fContext != NULL && fContext->AdminChangeAllowed();
}


void
DisplayModule::ClearView(DisplayView* view)
{
	if (fView == view)
		fView = NULL;
}


status_t
DisplayModule::LoadSettings(SettingsContext* context)
{
	fContext = context;
	fScreenId = B_MAIN_SCREEN_ID.id;
	fPlaced = false;
	ReadScale();
	BPrivate::get_workspaces_layout(&fOpenedColumns, &fOpenedRows);
	_CaptureOpened();
	_LoadScreen();
	return B_OK;
}


/*!	Round 10: every screen as the page found it (mode and place), for
	Revert. The first is the main screen.
*/
void
DisplayModule::_CaptureOpened()
{
	fOpenedCount = 0;
	BObjectList<DisplayScreen, true> screens;
	if (display_screens_get(screens) != B_OK)
		return;
	int32 ids[kMaxScreens];
	BRect frames[kMaxScreens];
	int32 xs[kMaxScreens];
	int32 ys[kMaxScreens];
	int32 count = min_c(screens.CountItems(), kMaxScreens);
	for (int32 i = 0; i < count; i++) {
		ids[i] = screens.ItemAt(i)->id;
		frames[i] = screens.ItemAt(i)->frame;
	}
	PlacesInPixels(ids, frames, count, 0, xs, ys);
	for (int32 i = 0; i < count; i++) {
		_CaptureScreen(*screens.ItemAt(i));
		// in pixels, as they are stored
		fOpenedScreens[i].placed = true;
		fOpenedScreens[i].x = xs[i];
		fOpenedScreens[i].y = ys[i];
	}
}


void
DisplayModule::_CaptureScreen(const DisplayScreen& screen)
{
	opened_screen& opened = fOpenedScreens[fOpenedCount++];
	opened.id = screen.id;
	opened.main = screen.main;
	opened.key = screen.key;
	opened.placed = false;
	opened.x = 0;
	opened.y = 0;
	opened.scale = 0;
	_ChosenScale(screen.id, opened.scale);
	display_screen_hdr(screen.id, opened.hdr);
	screen_id id = { screen.id };
	BScreen opener(id);
	opened.hasMode = opener.GetMode(&opened.mode) == B_OK;
	for (int32 j = 0; opened.hasMode && j < kMaxWorkspaces; j++) {
		// A workspace without a mode of its own has the screen's.
		if (opener.GetMode(j, &opened.modes[j]) != B_OK)
			opened.modes[j] = opened.mode;
	}
}


/*!	app_server swaps the ids when another screen becomes the main one: what
	Revert puts back follows the monitor (its key), not the id. A screen that
	came while the page is open is kept as it came, one that went is left
	alone until it is back.
*/
void
DisplayModule::ScreensChanged()
{
	BObjectList<DisplayScreen, true> screens;
	if (display_screens_get(screens) != B_OK || screens.CountItems() == 0)
		return;
	int32 known = fOpenedCount;
	bool found[kMaxScreens] = {};
	int32 ids[kMaxScreens];
	for (int32 i = 0; i < screens.CountItems(); i++) {
		const DisplayScreen& screen = *screens.ItemAt(i);
		int32 match = -1;
		for (int32 j = 0; j < known && match < 0; j++) {
			if (!found[j] && fOpenedScreens[j].key == screen.key
				&& (screen.key.Length() > 0
					|| fOpenedScreens[j].id == screen.id))
				match = j;
		}
		if (match >= 0) {
			found[match] = true;
			ids[match] = screen.id;
		} else if (fOpenedCount < kMaxScreens) {
			_CaptureScreen(screen);
			// Revert's main screen stays the one of the opened page.
			fOpenedScreens[fOpenedCount - 1].main = false;
		}
	}
	for (int32 j = 0; j < known; j++)
		fOpenedScreens[j].id = found[j] ? ids[j] : -1;
}


/*!	Round 10: the modes and the choice of the selected screen
	(fScreenId). The workspaces are the same for every screen.
*/
void
DisplayModule::_LoadScreen()
{
	free(fModes);
	fModes = NULL;
	fModeCount = 0;

	display_mode* modes = NULL;
	uint32 count = 0;
	if (display_screen_modes(fScreenId, &modes, &count) == B_OK) {
		fModes = modes;
		fModeCount = count;
	}

	DisplayChoice current = fSelected;
	display_mode mode;
	screen_id id = { fScreenId };
	BScreen screen(id);
	if (screen.GetMode(&mode) == B_OK) {
		current.width = mode.virtual_width;
		current.height = mode.virtual_height;
		current.space = (color_space)mode.space;
		current.refresh = display_refresh_rate(mode);
	}
	current.allWorkspaces = true;
	BPrivate::get_workspaces_layout(&current.columns, &current.rows);
	fActive = current;
	fSelected = current;

	fOpened = current;
	fOpened.columns = fOpenedColumns;
	fOpened.rows = fOpenedRows;
	for (int32 i = 0; i < fOpenedCount; i++) {
		const opened_screen& opened = fOpenedScreens[i];
		if (opened.id != fScreenId || !opened.hasMode)
			continue;
		fOpened.width = opened.mode.virtual_width;
		fOpened.height = opened.mode.virtual_height;
		fOpened.space = (color_space)opened.mode.space;
		fOpened.refresh = display_refresh_rate(opened.mode);
	}
}


void
DisplayModule::ReadScale()
{
	fScale = 1.0f;
	fRecommendedScale = 1.0f;
	fChosenScale = 0;
	screen_id id = { fScreenId };
	r5_screen_scale(id, &fScale);
	r5_screen_recommended_scale(id, &fRecommendedScale);
	r5_screen_chosen_scale(id, &fChosenScale);
	int32 count = kMaxScales;
	if (r5_screen_scale_steps(id, fScales, &count) != B_OK)
		count = 0;
	fScaleCount = count < kMaxScales ? count : kMaxScales;
}


status_t
DisplayModule::SetScale(float scale)
{
	screen_id id = { fScreenId };
	status_t status = r5_set_screen_scale(id, scale);
	// also when it failed: the menu shows what is there
	if (fView != NULL)
		fView->ShowChoice(fSelected, false);
	else
		ReadScale();
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
	return status;
}


bool
DisplayModule::_ChosenScale(int32 id, float& scale) const
{
	screen_id screen = { id };
	return id >= 0 && r5_screen_chosen_scale(screen, &scale) == B_OK;
}


/*static*/ float
DisplayModule::_ScaleFor(int32 id, float chosen)
{
	if (chosen > 0)
		return chosen;
	screen_id screen = { id };
	float recommended = 1.0f;
	r5_screen_recommended_scale(screen, &recommended);
	return r5_scale_without_choice((int32)(recommended * 100.0f + 0.5f))
		/ 100.0f;
}


//!	Every screen back to the scale from when the page was opened.
status_t
DisplayModule::_RestoreScales()
{
	status_t status = B_OK;
	for (int32 i = 0; i < fOpenedCount; i++) {
		const opened_screen& opened = fOpenedScreens[i];
		float scale;
		if (!_ChosenScale(opened.id, scale)
			|| fabs(scale - opened.scale) <= 0.01f)
			continue;
		screen_id id = { opened.id };
		status_t result = r5_set_screen_scale(id, opened.scale);
		if (result != B_OK)
			status = result;
	}
	return status;
}


/*!	The tiles are in the units of the desktop and each screen can have a
	scale of its own. As app_server makes the units from the pixels
	(VirtualScreen::_R5PlaceLogical()): the main screen first, then each
	screen beside the placed one it shares the longest edge with.
*/
/*static*/ void
DisplayModule::PlacesInPixels(const int32* ids, const BRect* frames,
	int32 count, int32 mainIndex, int32* x, int32* y)
{
	BRect real[kMaxScreens];
	int32 widths[kMaxScreens];
	int32 heights[kMaxScreens];
	count = min_c(count, kMaxScreens);
	for (int32 i = 0; i < count; i++) {
		widths[i] = frames[i].IntegerWidth() + 1;
		heights[i] = frames[i].IntegerHeight() + 1;
		screen_id id = { ids[i] };
		display_mode mode;
		if (BScreen(id).GetMode(&mode) == B_OK) {
			widths[i] = mode.virtual_width;
			heights[i] = mode.virtual_height;
		}
		x[i] = 0;
		y[i] = 0;
	}
	if (mainIndex < 0 || mainIndex >= count)
		return;
	real[mainIndex].Set(0, 0, widths[mainIndex] - 1, heights[mainIndex] - 1);
	for (int32 placed = 1; placed < count; placed++) {
		int32 next = -1;
		int32 longest = -1;
		BRect place;
		for (int32 i = 0; i < count; i++) {
			if (real[i].IsValid())
				continue;
			for (int32 j = 0; j < count; j++) {
				if (!real[j].IsValid())
					continue;
				int32 shared = 0;
				BRect beside = r5_place_beside(frames[i], widths[i],
					heights[i], frames[j], real[j], shared);
				if (beside.IsValid() && shared > longest) {
					longest = shared;
					next = i;
					place = beside;
				}
			}
		}
		if (next < 0)
			break;
		real[next] = place;
	}
	for (int32 i = 0; i < count; i++) {
		// one that touches none: app_server finds the nearest place
		BPoint place = real[i].IsValid() ? real[i].LeftTop()
			: frames[i].LeftTop() - frames[mainIndex].LeftTop();
		x[i] = (int32)place.x;
		y[i] = (int32)place.y;
	}
}


bool
DisplayModule::IsPersonalControl(BView* view) const
{
	return fView != NULL && fView->IsPersonal(view);
}


bool
DisplayModule::IsPersonalModified() const
{
	if (_WhiteChanged())
		return true;
	if (fScaleCount == 0)
		return false;
	for (int32 i = 0; i < fOpenedCount; i++) {
		// The same scale with and without a choice is no change.
		int32 id = fOpenedScreens[i].id;
		float scale;
		if (_ChosenScale(id, scale)
			&& fabs(_ScaleFor(id, scale)
				- _ScaleFor(id, fOpenedScreens[i].scale)) > 0.01f)
			return true;
	}
	return false;
}


bool
DisplayModule::CanApplyDefaults() const
{
	for (int32 i = 0; i < fOpenedCount; i++) {
		DisplayHDR hdr;
		if (fOpenedScreens[i].id >= 0
			&& display_screen_hdr(fOpenedScreens[i].id, hdr) == B_OK && hdr.on
			&& hdr.chosenWhite != 0)
			return true;
	}
	if (fScaleCount == 0)
		return false;
	for (int32 i = 0; i < fOpenedCount; i++) {
		int32 id = fOpenedScreens[i].id;
		float scale;
		if (_ChosenScale(id, scale)
			&& fabs(_ScaleFor(id, scale) - _ScaleFor(id, 0)) > 0.01f)
			return true;
	}
	return false;
}


/*!	Only the scale and the brightness in HDR have a factory setup: on no screen a
	choice of the person's own. The modes, HDR and the workspaces stay.
*/
status_t
DisplayModule::ApplyDefaults(SettingsContext* context)
{
	(void)context;
	status_t status = B_OK;
	for (int32 i = 0; i < fOpenedCount; i++) {
		int32 id = fOpenedScreens[i].id;
		DisplayHDR hdr;
		if (id >= 0 && display_screen_hdr(id, hdr) == B_OK
			&& hdr.chosenWhite != 0)
			display_screen_set_white(id, 0, true);
		float scale;
		if (id == fScreenId || !_ChosenScale(id, scale) || scale == 0)
			continue;
		screen_id screen = { id };
		status_t result = r5_set_screen_scale(screen, 0);
		if (result != B_OK)
			status = result;
	}
	status_t result = SetScale(0);
	return result != B_OK ? result : status;
}


bool
DisplayModule::SelectScreen(int32 id)
{
	// Not while a new mode waits for Keep or Undo.
	if (fTiming || fTriedHDR.Length() > 0 || id == fScreenId)
		return false;
	screen_id screenId = { id };
	if (!BScreen(screenId).IsValid())
		return false;
	fScreenId = id;
	const bool edited = fSelected != fActive;
	_LoadScreen();
	ReadScale();
	// A choice that was not applied is gone, and Revert with it.
	if (edited && fContext != NULL)
		fContext->NotifyChanged(Identifier());
	return true;
}


status_t
DisplayModule::StoreLayout(const char* mainKey, const char* const* keys,
	const int32* x, const int32* y, int32 count)
{
	if (fContext == NULL || !fContext->AdminChangeAllowed())
		return B_PERMISSION_DENIED;
	status_t status = display_screen_store_layout(mainKey, keys, x, y, count);
	if (status == B_OK) {
		fPlaced = true;
		fContext->NotifyChanged(Identifier());
	}
	return status;
}


status_t
DisplayModule::StorePlace(const char* key, int32 x, int32 y)
{
	if (fContext == NULL || !fContext->AdminChangeAllowed())
		return B_PERMISSION_DENIED;
	status_t status = display_screen_store_place(key, x, y);
	if (status == B_OK) {
		fPlaced = true;
		fContext->NotifyChanged(Identifier());
	}
	return status;
}


bool
DisplayModule::_OtherScreenChanged() const
{
	for (int32 i = 0; i < fOpenedCount; i++) {
		const opened_screen& opened = fOpenedScreens[i];
		if (opened.id == fScreenId || !opened.hasMode)
			continue;
		screen_id id = { opened.id };
		display_mode mode;
		if (BScreen(id).GetMode(&mode) != B_OK)
			continue;
		if (mode.virtual_width != opened.mode.virtual_width
			|| mode.virtual_height != opened.mode.virtual_height
			|| mode.space != opened.mode.space
			|| fabs(display_refresh_rate(mode)
				- display_refresh_rate(opened.mode)) >= kSameRefresh)
			return true;
	}
	return false;
}


status_t
DisplayModule::SaveSettings(SettingsContext* context)
{
	(void)context;
	return B_OK;
}


status_t
DisplayModule::RevertSettings(SettingsContext* context)
{
	(void)context;
	if (fView != NULL)
		fView->CancelConfirm();
	const status_t settled = Settle(false);
	status_t scaleStatus = B_OK;
	if (IsPersonalModified()) {
		scaleStatus = _RestoreScales();
		for (int32 i = 0; i < fOpenedCount; i++) {
			DisplayHDR hdr;
			const opened_screen& opened = fOpenedScreens[i];
			if (opened.id >= 0 && display_screen_hdr(opened.id, hdr) == B_OK
				&& hdr.chosenWhite != opened.hdr.chosenWhite)
				display_screen_set_white(opened.id, opened.hdr.chosenWhite, true);
		}
		if (fView != NULL)
			fView->ShowChoice(fSelected, false);
		if (fContext != NULL)
			fContext->NotifyChanged(Identifier());
	}
	// The rest waits for the lock.
	if (!Unlocked())
		return settled != B_OK ? settled : scaleStatus;
	BPrivate::set_workspaces_layout(fOpenedColumns, fOpenedRows);
	// Round 10: every screen back to its mode and its place from when the
	// page was opened, not only the selected one.
	status_t status = settled;
	for (int32 i = 0; i < fOpenedCount; i++) {
		const opened_screen& opened = fOpenedScreens[i];
		if (!opened.hasMode)
			continue;
		screen_id id = { opened.id };
		BScreen screen(id);
		// Keep stores the mode for every workspace, so each one goes back.
		int32 count = min_c(count_workspaces(), kMaxWorkspaces);
		for (int32 j = 0; j < count; j++) {
			display_mode mode;
			if (screen.GetMode(j, &mode) == B_OK
				&& memcmp(&mode, &opened.modes[j], sizeof(mode)) == 0)
				continue;
			mode = opened.modes[j];
			status_t result = screen.SetMode(j, &mode, true);
			if (result != B_OK && opened.id == fScreenId)
				status = result;
		}
	}
	for (int32 i = 0; i < fOpenedCount; i++) {
		const opened_screen& opened = fOpenedScreens[i];
		DisplayHDR hdr;
		if (opened.id < 0 || display_screen_hdr(opened.id, hdr) != B_OK
			|| !hdr.canSwitch || hdr.on == opened.hdr.on)
			continue;
		status_t result = display_screen_set_hdr(opened.id, opened.hdr.on);
		if (result != B_OK)
			status = result;
		if (result == B_OK || !opened.hdr.on) {
			result = display_screen_store_hdr(opened.key, opened.hdr.on);
			if (result != B_OK)
				status = result;
		}
	}
	// The scale the page opened with may not fit the mode there was until now.
	if (scaleStatus != B_OK)
		scaleStatus = _RestoreScales();
	if (fPlaced && fContext != NULL && fContext->AdminChangeAllowed()) {
		// The places and the main screen from when the page was opened.
		const char* keys[kMaxScreens];
		int32 xs[kMaxScreens];
		int32 ys[kMaxScreens];
		int32 count = 0;
		const char* mainKey = "";
		for (int32 i = 0; i < fOpenedCount; i++) {
			const opened_screen& opened = fOpenedScreens[i];
			if (opened.key.Length() == 0 || !opened.placed)
				continue;
			if (opened.main) {
				mainKey = opened.key.String();
				continue;
			}
			keys[count] = opened.key.String();
			xs[count] = opened.x;
			ys[count] = opened.y;
			count++;
		}
		display_screen_store_layout(mainKey, keys, xs, ys, count);
		fPlaced = false;
	}
	_LoadScreen();
	if (fView != NULL)
		fView->ShowChoice(fActive, true);
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
	return status != B_OK ? status : scaleStatus;
}


bool
DisplayModule::IsModified() const
{
	return fSelected != fOpened || fPlaced || _OtherScreenChanged()
		|| IsPersonalModified() || _HDRChanged();
}


void
DisplayModule::UserEdited(const DisplayChoice& choice, bool workspaces)
{
	fSelected = choice;
	// another size may not have the rate of the last one: the nearest that it has
	display_mode mode;
	if (_Match(fSelected, mode))
		fSelected.refresh = display_refresh_rate(mode);
	if (workspaces && fContext != NULL && fContext->AdminChangeAllowed()) {
		BPrivate::set_workspaces_layout(choice.columns, choice.rows);
		uint32 columns = choice.columns;
		uint32 rows = choice.rows;
		BPrivate::get_workspaces_layout(&columns, &rows);
		fSelected.columns = columns;
		fSelected.rows = rows;
	}
	if (fView != NULL)
		fView->ShowChoice(fSelected, false);
	// The window enables Revert from IsModified(). Without this call it
	// never asked, and Revert stayed grey.
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


bool
DisplayModule::_Match(const DisplayChoice& choice, display_mode& mode) const
{
	return display_screen_match(fModes, fModeCount, choice.width, choice.height,
		choice.space, choice.refresh, &mode);
}


status_t
DisplayModule::_SetMode(const display_mode& mode, bool all, bool makeDefault)
{
	return display_screen_set_mode(fScreenId, mode, all, makeDefault);
}


void
DisplayModule::_RestoreHardware()
{
	// fActive is the trial mode at this point. Go back to the choice from
	// before Apply, so the menus show the picture that returned.
	_SetMode(fPreviousMode, fPreviousChoice.allWorkspaces, false);
	fActive = fPreviousChoice;
	fActive.columns = fSelected.columns;
	fActive.rows = fSelected.rows;
	fSelected = fActive;
}


status_t
DisplayModule::Apply()
{
	if (fContext == NULL || !fContext->AdminChangeAllowed())
		return B_PERMISSION_DENIED;
	if (fTiming && atomic_add(&fSettled, 0) == 0)
		return B_BUSY;

	display_mode wanted;
	if (!_Match(fSelected, wanted))
		return B_ENTRY_NOT_FOUND;

	screen_id id = { fScreenId };
	BScreen screen(id);
	display_mode previous;
	if (screen.GetMode(&previous) != B_OK)
		return B_ERROR;

	// The trial does not become the boot mode. Keep writes that afterwards.
	// A second thread must not call SetMode: that froze the desktop.
	status_t status = _SetMode(wanted, fSelected.allWorkspaces, false);
	if (status != B_OK)
		return status;

	fPreviousMode = previous;
	fPreviousChoice = fActive;
	fActive = fSelected;
	fSettled = 0;
	fTiming = true;
	return B_OK;
}


status_t
DisplayModule::SetHDR(bool on)
{
	if (fContext == NULL || !fContext->AdminChangeAllowed())
		return B_PERMISSION_DENIED;
	if (fTiming || fTriedHDR.Length() > 0)
		return B_BUSY;
	const BString key = ScreenKey(fScreenId);
	if (key.Length() == 0)
		return B_NOT_SUPPORTED;
	status_t status = display_screen_set_hdr(fScreenId, on);
	if (status == B_OK && on)
		fTriedHDR = key;
	else if (!on) {
		// off for the next start in any case
		status_t stored = display_screen_store_hdr(key, false);
		if (status == B_OK)
			status = stored;
	}
	fContext->NotifyChanged(Identifier());
	return status;
}


void
DisplayModule::SetWhite(int32 white, bool store)
{
	display_screen_set_white(fScreenId, white, store);
	if (store && fContext != NULL)
		fContext->NotifyChanged(Identifier());
}


BString
DisplayModule::ScreenKey(int32 id) const
{
	for (int32 i = 0; i < fOpenedCount; i++) {
		if (fOpenedScreens[i].id == id)
			return fOpenedScreens[i].key;
	}
	return BString();
}


bool
DisplayModule::_WhiteChanged() const
{
	for (int32 i = 0; i < fOpenedCount; i++) {
		DisplayHDR hdr;
		if (fOpenedScreens[i].id >= 0
			&& display_screen_hdr(fOpenedScreens[i].id, hdr) == B_OK
			&& hdr.chosenWhite != fOpenedScreens[i].hdr.chosenWhite)
			return true;
	}
	return false;
}


bool
DisplayModule::_HDRChanged() const
{
	for (int32 i = 0; i < fOpenedCount; i++) {
		DisplayHDR hdr;
		if (fOpenedScreens[i].id >= 0
			&& display_screen_hdr(fOpenedScreens[i].id, hdr) == B_OK
			&& hdr.canSwitch && hdr.on != fOpenedScreens[i].hdr.on)
			return true;
	}
	return false;
}


status_t
DisplayModule::Settle(bool keep)
{
	if (fTriedHDR.Length() > 0) {
		const BString key = fTriedHDR;
		fTriedHDR = "";
		status_t status = B_OK;
		// the monitor may have another id by now, or be gone
		BObjectList<DisplayScreen, true> screens;
		display_screens_get(screens);
		for (int32 i = 0; i < screens.CountItems() && !keep; i++) {
			if (screens.ItemAt(i)->key == key)
				status = display_screen_set_hdr(screens.ItemAt(i)->id, false);
		}
		if (keep && display_screen_store_hdr(key, true) != B_OK)
			syslog(LOG_WARNING, "Settings: HDR is not stored for the next start\n");
		if (fContext != NULL)
			fContext->NotifyChanged(Identifier());
		return status;
	}
	if (!fTiming)
		return B_OK;
	if (atomic_add(&fSettled, 1) != 0)
		return B_OK;
	fTiming = false;
	if (keep) {
		display_mode mode;
		if (_Match(fSelected, mode))
			_SetMode(mode, fSelected.allWorkspaces, true);
		fActive = fSelected;
		if (fContext != NULL)
			fContext->NotifyChanged(Identifier());
		return B_OK;
	}
	_RestoreHardware();
	if (fContext != NULL)
		fContext->NotifyChanged(Identifier());
	return B_OK;
}


DisplayView::DisplayView(DisplayModule* module)
	:
	// the name is for hey (scripts/scaling-wallpaper-guest.sh)
	BGroupView("display", B_VERTICAL, 0),
	fModule(module),
	fUpdating(false),
	fConfirming(false),
	fKeepTiles(false),
	fAlert(NULL),
	fConfirmRunner(NULL),
	fArrangement(NULL),
	fArrangeTitle(NULL),
	fArrangeHint(NULL),
	fScreens(NULL),
	fScreenGroup(NULL),
	fScreenBox(NULL),
	fWorkGroup(NULL),
	fScreenLabel(NULL),
	fResolutionField(NULL),
	fColorsField(NULL),
	fRefreshField(NULL),
	fScopeField(NULL),
	fScaleField(NULL),
	fScaleMenu(NULL),
	fScaleHint(NULL),
	fColorsLabelItem(NULL),
	fColorsMenuItem(NULL),
	fHDRLabel(NULL),
	fHDRValue(NULL),
	fHDRGroup(NULL),
	fHDRCheck(NULL),
	fWhiteLabel(NULL),
	fWhite(NULL),
	fColumns(NULL),
	fRows(NULL),
	fWorkspaceLine(NULL),
	fGrid(NULL),
	fScopeMenu(NULL),
	fAllItem(NULL),
	fResolutionMenu(NULL),
	fColorsMenu(NULL),
	fRefreshMenu(NULL),
	fApply(NULL),
	fMainCheck(NULL),
	fSelectMain(false),
	fSpinners(NULL),
	fWorkRow(NULL),
	fBoxRow(NULL),
	fBoxColumn(NULL),
	fGraphicsGroup(NULL),
	fCardName(NULL),
	fCardDriver(NULL),
	fCardAccelerated(NULL),
	fPollRunner(NULL),
	fKeyCount(0)
{
	float u = unit();
	fArrangement = new BCard("arrangement", BAppearanceKit::B_CARD_DOCUMENT,
		B_VERTICAL);
	fArrangeTitle = new BStringView("arrange title", B_TRANSLATE("Arrangement"));
	fArrangeHint = new BStringView("arrange hint",
		B_TRANSLATE("Drag the screens to match your desk. Click one to change it."));
	fScreens = new BScreenArrangement("screens", new BMessage(kMsgScreen));
	fScreens->SetModificationMessage(new BMessage(kMsgPlace));
	fScreens->SetDraggable(false);

	fScreenBox = new FilledBox("screen");
	fScreenLabel = new BoxTitle(B_TRANSLATE("Screen"));
	fScreenBox->SetLabel(fScreenLabel);

	fScopeMenu = new BPopUpMenu("scope", true, true);
	fAllItem = new BMenuItem(B_TRANSLATE("All workspaces"), new BMessage(kMsgScope));
	fScopeMenu->AddItem(fAllItem);
	fScopeMenu->AddItem(new BMenuItem(B_TRANSLATE("This workspace"),
		new BMessage(kMsgScope)));
	fAllItem->SetMarked(true);
	fScopeField = new BMenuField("scope field", B_TRANSLATE("Apply to:"), fScopeMenu);

	fResolutionMenu = new BPopUpMenu("resolution", true, true);
	fColorsMenu = new BPopUpMenu("colors", true, true);
	fRefreshMenu = new BPopUpMenu("refresh", true, true);
	fResolutionField = new BMenuField("resolution field", B_TRANSLATE("Resolution:"),
		fResolutionMenu);
	fColorsField = new BMenuField("colors field", B_TRANSLATE("Colors:"), fColorsMenu);
	fRefreshField = new BMenuField("refresh field", B_TRANSLATE("Refresh rate:"),
		fRefreshMenu);

	fScaleMenu = new BPopUpMenu("scale", true, true);
	fScaleField = new BMenuField("scale field", B_TRANSLATE("Scale:"),
		fScaleMenu);
	fScaleHint = network_hint("");

	fApply = new BButton("apply", B_TRANSLATE("Apply"), new BMessage(kMsgApply));
	fApply->SetEnabled(false);
	// Windows' "Make this my main display": the Deskbar, Sign in and the
	// desktop icons go to this screen (owner, 30 Nov 2026).
	fMainCheck = new BCheckBox("main screen",
		B_TRANSLATE("Make this my main screen"), new BMessage(kMsgMainScreen));
	fMainCheck->SetViewColor(network_box_fill());
	fMainCheck->SetLowColor(network_box_fill());
	fMainCheck->Hide();

	fScreenGroup = new BGroupView(B_VERTICAL, 0);
	fScreenGroup->SetViewColor(network_box_fill());
	fScreenBox->AddChild(fScreenGroup);
	BGridView* controls = new BGridView(u * 12.0f, kRowSpacing * u);
	controls->SetViewColor(network_box_fill());
	fColorsLabelItem = fColorsField->CreateLabelLayoutItem();
	fColorsMenuItem = fColorsField->CreateMenuBarLayoutItem();
	controls->GridLayout()->AddItem(
		fResolutionField->CreateLabelLayoutItem(), 0, 0);
	controls->GridLayout()->AddItem(
		fResolutionField->CreateMenuBarLayoutItem(), 1, 0);
	controls->GridLayout()->AddItem(
		fRefreshField->CreateLabelLayoutItem(), 0, 1);
	controls->GridLayout()->AddItem(
		fRefreshField->CreateMenuBarLayoutItem(), 1, 1);
	controls->GridLayout()->AddItem(
		fScaleField->CreateLabelLayoutItem(), 0, 2);
	controls->GridLayout()->AddItem(
		fScaleField->CreateMenuBarLayoutItem(), 1, 2);
	controls->GridLayout()->AddView(fScaleHint, 1, 3);
	controls->GridLayout()->AddItem(fColorsLabelItem, 0, 4);
	controls->GridLayout()->AddItem(fColorsMenuItem, 1, 4);
	controls->GridLayout()->AddItem(fScopeField->CreateLabelLayoutItem(), 0, 5);
	controls->GridLayout()->AddItem(
		fScopeField->CreateMenuBarLayoutItem(), 1, 5);
	// Only for a screen that can show it (owner, 31 Dec 2026)
	fHDRLabel = new BStringView("hdr label", B_TRANSLATE("HDR:"));
	fHDRLabel->SetViewColor(network_box_fill());
	fHDRLabel->SetLowColor(network_box_fill());
	fHDRValue = box_line("hdr", B_TRANSLATE_COMMENT("Supported",
		"The screen can show HDR"));
	controls->GridLayout()->AddView(fHDRLabel, 0, 6);
	fHDRLabel->Hide();
	// Where R5 can show it: a switch, and while it is on the light of ordinary
	// things (owner, 31 Dec 2026).
	fHDRCheck = new BCheckBox("hdr switch", B_TRANSLATE_COMMENT("On",
		"Switches HDR of the screen on"), new BMessage(kMsgHDR));
	fHDRCheck->SetViewColor(network_box_fill());
	fHDRCheck->SetLowColor(network_box_fill());
	fWhiteLabel = box_line("hdr brightness label", B_TRANSLATE("Brightness:"));
	fWhite = new BSlider("hdr brightness", NULL, new BMessage(kMsgWhite), 0, 1,
		B_HORIZONTAL);
	fWhite->SetModificationMessage(new BMessage(kMsgWhiteMoves));
	fWhite->SetExplicitMinSize(BSize(roundf(u * 90.0f), B_SIZE_UNSET));
	fWhite->SetViewColor(network_box_fill());
	fWhite->SetLowColor(network_box_fill());
	fHDRGroup = new BGroupView(B_HORIZONTAL, 0);
	fHDRGroup->SetViewColor(network_box_fill());
	BLayoutBuilder::Group<>(fHDRGroup)
		.Add(fHDRValue, 0.0f)
		.Add(fHDRCheck, 0.0f)
		.AddStrut(u * 24.0f)
		.Add(fWhiteLabel, 0.0f)
		.AddStrut(u * 8.0f)
		.Add(fWhite);
	fHDRGroup->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
		B_ALIGN_VERTICAL_UNSET));
	controls->GridLayout()->AddView(fHDRGroup, 1, 6);
	fHDRGroup->Hide();
	fHDRValue->Hide();
	fHDRCheck->Hide();
	fWhiteLabel->Hide();
	fWhite->Hide();
	// Weight 0: the note under Scale has no largest height, and in a large
	// window the glue is to take the room, not the note.
	BLayoutBuilder::Group<>(fScreenGroup)
		.Add(controls, 0.0f)
		.AddGroup(B_HORIZONTAL, 0)
			.Add(fMainCheck)
			.AddGlue()
			.Add(fApply)
			.End()
		.AddGlue();

	BBox* workBox = new FilledBox("workspaces");
	BStringView* workLabel = new BoxTitle(B_TRANSLATE("Workspaces"));
	workBox->SetLabel(workLabel);
	fColumns = new BSpinner("columns", B_TRANSLATE("Columns:"), new BMessage(kMsgColumns));
	fRows = new BSpinner("rows", B_TRANSLATE("Rows:"), new BMessage(kMsgRows));
	fColumns->SetRange(1, 32);
	fRows->SetRange(1, 32);
	fGrid = new WorkspaceGrid();
	// It wraps, so that it does not make the page wider than its room.
	fWorkspaceLine = network_hint("");
	fWorkGroup = new BGroupView(B_VERTICAL, 0);
	fWorkGroup->SetViewColor(network_box_fill());
	workBox->AddChild(fWorkGroup);
	// A spinner placed as one view sizes its field from what the label
	// leaves over, so Columns and Rows got fields of different widths.
	// Label and field as separate grid items line both fields up.
	fSpinners = new BGridView(B_USE_DEFAULT_SPACING, u * 6.0f);
	fSpinners->SetViewColor(network_box_fill());
	fSpinners->GridLayout()->AddItem(fColumns->CreateLabelLayoutItem(), 0, 0);
	fSpinners->GridLayout()->AddItem(fColumns->CreateTextViewLayoutItem(),
		1, 0);
	fSpinners->GridLayout()->AddItem(fRows->CreateLabelLayoutItem(), 0, 1);
	fSpinners->GridLayout()->AddItem(fRows->CreateTextViewLayoutItem(), 1, 1);
	fSpinners->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT, B_ALIGN_TOP));
	BLayoutBuilder::Group<>(fWorkGroup)
		.AddGroup(B_HORIZONTAL, u * 12.0f)
			.GetLayout(&fWorkRow)
			.Add(fGrid)
			.Add(fSpinners)
			.AddGlue()
			.End()
		.Add(fWorkspaceLine, 0.0f)
		.AddGlue();
	fGrid->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT, B_ALIGN_TOP));

	BBox* graphicsBox = new FilledBox("graphics");
	graphicsBox->SetLabel(new BoxTitle(B_TRANSLATE("Graphics")));
	fCardName = box_line("card");
	fCardDriver = box_line("driver");
	fCardAccelerated = box_line("accelerated");
	fGraphicsGroup = new BGroupView(B_VERTICAL, 0);
	fGraphicsGroup->SetViewColor(network_box_fill());
	graphicsBox->AddChild(fGraphicsGroup);
	BLayoutBuilder::Group<>(fGraphicsGroup)
		.Add(fCardName)
		.Add(fCardDriver)
		.Add(fCardAccelerated)
		.AddGlue();

	// BLayoutBuilder::Group<>(BView*) would replace the card's vertical
	// layout with a horizontal one. Build into the layout BCard made.
	BLayoutBuilder::Group<>(
		dynamic_cast<BGroupLayout*>(fArrangement->GetLayout()))
		.AddGroup(B_HORIZONTAL, u * 10.0f)
			.Add(fArrangeTitle)
			.Add(fArrangeHint)
			.AddGlue()
			.End()
		.Add(fScreens);

	BLayoutBuilder::Group<>(this)
		.SetInsets(0)
		.Add(fArrangement, 0)
		.AddGroup(B_HORIZONTAL, u * 10.0f, 1.0f)
			.GetLayout(&fBoxRow)
			.Add(fScreenBox, 1.6f)
			.AddGroup(B_VERTICAL, u * 10.0f, 1.0f)
				.GetLayout(&fBoxColumn)
				.Add(workBox, 1.0f)
				.Add(graphicsBox, 1.0f)
				.End()
			.End();

	_ApplySizes();
}


void
DisplayView::_ApplySizes()
{
	float u = unit();
	BFont title = sized_font(u * 12.5f, true);
	BFont hint = sized_font(u * 11.5f, false);
	// The background of these two is the card's: they take it by themselves.
	fArrangeTitle->SetFont(&title);
	fArrangeTitle->SetHighColor(ui_color(B_DOCUMENT_TEXT_COLOR));
	fArrangeHint->SetFont(&hint);
	fArrangeHint->SetHighColor(quiet_color(140));
	fScreens->SetExplicitMinSize(BSize(u * 220.0f, kArrangementHeight * u));
	fScreens->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, kArrangementHeight * u));
	fScreens->SetExplicitPreferredSize(BSize(B_SIZE_UNLIMITED, kArrangementHeight * u));

	float side = u * 14.0f;
	BGroupLayout* arrangeLayout
		= dynamic_cast<BGroupLayout*>(fArrangement->GetLayout());
	if (arrangeLayout != NULL) {
		arrangeLayout->SetInsets(side, u * 10.0f, side, u * 12.0f);
		arrangeLayout->SetSpacing(u * 6.0f);
	}

	BFont label = sized_font(u * 12.0f, false);
	fResolutionField->SetFont(&label);
	fRefreshField->SetFont(&label);
	fColorsField->SetFont(&label);
	fScopeField->SetFont(&label);
	fScaleField->SetFont(&label);
	fHDRLabel->SetFont(&label);
	fHDRValue->SetFont(&label);
	fHDRCheck->SetFont(&label);
	fWhiteLabel->SetFont(&label);
	fWhite->SetFont(&label);
	rgb_color quiet = quiet_color(140);
	fScaleHint->SetFontAndColor(0, fScaleHint->TextLength(), &hint,
		B_FONT_ALL, &quiet);
	BFont button = sized_font(be_plain_font->Size(), true);
	fApply->SetFont(&button);
	fApply->SetExplicitMinSize(BSize(B_SIZE_UNSET, u * 28.0f));
	fApply->SetExplicitMaxSize(BSize(B_SIZE_UNSET, u * 28.0f));

	BGroupLayout* screenLayout
		= fScreenGroup != NULL
			? dynamic_cast<BGroupLayout*>(fScreenGroup->GetLayout()) : NULL;
	if (screenLayout != NULL) {
		screenLayout->SetInsets(side, u * 8.0f, side, u * 12.0f);
		screenLayout->SetSpacing(kRowSpacing * u);
	}
	BGroupLayout* workLayout
		= fWorkGroup != NULL
			? dynamic_cast<BGroupLayout*>(fWorkGroup->GetLayout()) : NULL;
	if (workLayout != NULL) {
		workLayout->SetInsets(side, u * 8.0f, side, u * 12.0f);
		workLayout->SetSpacing(u * 8.0f);
	}
	BGroupLayout* graphicsLayout
		= dynamic_cast<BGroupLayout*>(fGraphicsGroup->GetLayout());
	if (graphicsLayout != NULL) {
		graphicsLayout->SetInsets(side, u * 8.0f, side, u * 12.0f);
		graphicsLayout->SetSpacing(u * 6.0f);
	}
	fCardName->SetFont(&label);
	fCardDriver->SetFont(&label);
	fCardAccelerated->SetFont(&label);

	BFont line = sized_font(u * 11.5f, false);
	rgb_color lineColor = quiet_color(160);
	fWorkspaceLine->SetFontAndColor(0, fWorkspaceLine->TextLength(), &line,
		B_FONT_ALL, &lineColor);
	// A BBox does not pass on that this text wraps, so without room for two
	// lines of its own the second one covered the box's border.
	font_height height;
	line.GetHeight(&height);
	fWorkspaceLine->SetExplicitMinSize(BSize(B_SIZE_UNSET, 2.0f
		* ceilf(height.ascent + height.descent + height.leading)));

	BMenuBar* bars[] = {
		fResolutionField->MenuBar(), fRefreshField->MenuBar(),
		fColorsField->MenuBar(), fScopeField->MenuBar(),
		fScaleField->MenuBar()
	};
	for (size_t index = 0; index < B_COUNT_OF(bars); index++) {
		if (bars[index] == NULL)
			continue;
		bars[index]->SetExplicitMinSize(BSize(B_SIZE_UNSET, u * 26.0f));
		bars[index]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, u * 26.0f));
	}

	if (fSpinners != NULL)
		fSpinners->GridLayout()->SetVerticalSpacing(u * 6.0f);
	if (fWorkRow != NULL)
		fWorkRow->SetSpacing(u * 12.0f);

	if (GetLayout() != NULL) {
		BGroupLayout* layout = dynamic_cast<BGroupLayout*>(GetLayout());
		if (layout != NULL) {
			layout->SetSpacing(u * 10.0f);
			if (fBoxRow != NULL)
				fBoxRow->SetSpacing(u * 10.0f);
			if (fBoxColumn != NULL)
				fBoxColumn->SetSpacing(u * 10.0f);
		}
	}
}


void
DisplayView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fColumns->SetTarget(this);
	fRows->SetTarget(this);
	fApply->SetTarget(this);
	fMainCheck->SetTarget(this);
	fHDRCheck->SetTarget(this);
	fWhite->SetTarget(this);
	fScopeMenu->SetTargetForItems(this);
	fScreens->SetTarget(this);
	_ApplySizes();
	// Round 10: a monitor plugged in or out changes the list.
	delete fPollRunner;
	fPollRunner = new BMessageRunner(BMessenger(this),
		new BMessage(kMsgScreensPoll), 1000000);
}


void
DisplayView::AllAttached()
{
	BGroupView::AllAttached();
	_FillMenus();
	_FillGraphics();
	if (fModule != NULL)
		ShowChoice(fModule->Selected(), true);
}


/*!	Whether a maker's driver should draw on this computer and did not start. Its
	name goes to _driver, and the reason to _error.
*/
static bool
maker_driver_failed(BString* _driver, status_t* _error)
{
	static const char* const kScreenDrivers[] = { "intel_extreme", "radeon_hd" };
	for (size_t i = 0; i < B_COUNT_OF(kScreenDrivers); i++) {
		BString path;
		path.SetToFormat(R5_GPU_MAKER_FAILED_FILE, kScreenDrivers[i]);
		FILE* file = fopen(path.String(), "r");
		if (file == NULL)
			continue;
		unsigned int vendor;
		char name[32];
		int32 error;
		bool complete = fscanf(file, R5_GPU_MAKER_FAILED_READ, &vendor, name,
			&error) == 3;
		fclose(file);
		if (complete) {
			r5_graphics_driver_name(r5_gpu_maker_name(vendor), name, _driver);
			*_error = error;
			return true;
		}
	}
	return false;
}


//!	The card, the driver that draws, and whether the card draws the desktop.
void
DisplayView::_FillGraphics()
{
	BString name(B_TRANSLATE("Unknown"));
	r5_graphics_card_name(&name);
	fCardName->SetText(name);

	// Without a maker's driver R5's own draws. When the driver does not
	// answer, the page does not know which one it is, and names none.
	BString driver;
	r5_gpu_activity_info info;
	status_t status = r5_get_gpu_activity(0, &info);
	if (status == B_OK) {
		r5_graphics_driver_name(r5_gpu_maker_name(info.vendor), info.driver,
			&driver);
	}

	// When the card does not draw while a maker's driver should: why.
	BString speed;
	status_t error;
	if (r5_is_gpu_accelerated())
		speed = B_TRANSLATE("Hardware accelerated");
	else if (status == B_OK && info.driver[0] != '\0')
		speed = B_TRANSLATE("Stopped until the next start");
	else if (status != B_OK && maker_driver_failed(&driver, &error)) {
		speed = B_TRANSLATE_COMMENT("Did not start: %error%",
			"For example: Did not start: Out of memory");
		speed.ReplaceFirst("%error%", strerror(error));
	}
	fCardAccelerated->SetText(speed);

	fCardDriver->SetText(driver);
	if (driver.IsEmpty() != fCardDriver->IsHidden(fCardDriver)) {
		if (driver.IsEmpty())
			fCardDriver->Hide();
		else
			fCardDriver->Show();
	}

	if (speed.IsEmpty() != fCardAccelerated->IsHidden(fCardAccelerated)) {
		if (speed.IsEmpty())
			fCardAccelerated->Hide();
		else
			fCardAccelerated->Show();
	}
}


void
DisplayView::_FillMenus()
{
	if (fModule == NULL)
		return;
	fUpdating = true;
	while (fResolutionMenu->CountItems() > 0)
		delete fResolutionMenu->RemoveItem((int32)0);
	while (fColorsMenu->CountItems() > 0)
		delete fColorsMenu->RemoveItem((int32)0);

	display_mode recommended;
	bool hasRecommended = display_screen_recommended(fModule->ScreenId(),
		&recommended);

	int32 previousWidth = -1;
	int32 previousHeight = -1;
	bool spaces[6];
	memset(spaces, 0, sizeof(spaces));
	color_space spaceOrder[] = {
		B_CMAP8, B_RGB15, B_RGB16, B_RGB24, B_RGB32, B_RGB30
	};
	for (uint32 i = 0; i < fModule->ModeCount(); i++) {
		display_mode mode = fModule->Modes()[i];
		for (int32 s = 0; s < 6; s++) {
			if ((color_space)mode.space == spaceOrder[s])
				spaces[s] = true;
		}
		if (mode.virtual_width == previousWidth
			&& mode.virtual_height == previousHeight)
			continue;
		previousWidth = mode.virtual_width;
		previousHeight = mode.virtual_height;
		BMessage* message = new BMessage(kMsgResolution);
		message->AddInt32("width", mode.virtual_width);
		message->AddInt32("height", mode.virtual_height);
		BString name;
		name.SetToFormat("%" B_PRId32 " × %" B_PRId32,
			mode.virtual_width, mode.virtual_height);
		if (hasRecommended
			&& mode.virtual_width == recommended.virtual_width
			&& mode.virtual_height == recommended.virtual_height) {
			BString recommendedName(B_TRANSLATE("%resolution% (recommended)"));
			recommendedName.ReplaceFirst("%resolution%", name.String());
			name = recommendedName;
		}
		fResolutionMenu->AddItem(new BMenuItem(name.String(), message));
	}
	int32 colorCount = 0;
	for (int32 s = 0; s < 6; s++) {
		if (!spaces[s])
			continue;
		colorCount++;
		BMessage* message = new BMessage(kMsgColors);
		message->AddInt32("space", spaceOrder[s]);
		BString name;
		BString bits;
		bits << display_bits_per_pixel(spaceOrder[s]);
		name = B_TRANSLATE("%bits% bits/pixel");
		name.ReplaceFirst("%bits%", bits.String());
		fColorsMenu->AddItem(new BMenuItem(name.String(), message));
	}
	bool showColors = colorCount > 1;
	if (fColorsLabelItem != NULL)
		fColorsLabelItem->SetVisible(showColors);
	if (fColorsMenuItem != NULL)
		fColorsMenuItem->SetVisible(showColors);
	fResolutionMenu->SetTargetForItems(this);
	fColorsMenu->SetTargetForItems(this);
	fUpdating = false;
}


void
DisplayView::_FillRefresh()
{
	if (fModule == NULL)
		return;
	fUpdating = true;
	while (fRefreshMenu->CountItems() > 0)
		delete fRefreshMenu->RemoveItem((int32)0);

	DisplayChoice choice = fModule->Selected();
	float seen = -1.0f;
	for (uint32 i = 0; i < fModule->ModeCount(); i++) {
		display_mode mode = fModule->Modes()[i];
		if (mode.virtual_width != choice.width
			|| mode.virtual_height != choice.height
			|| (color_space)mode.space != choice.space)
			continue;
		float rate = display_refresh_rate(mode);
		if (seen >= 0.0f && fabs(seen - rate) < 0.05f)
			continue;
		seen = rate;
		BMessage* message = new BMessage(kMsgRefresh);
		message->AddFloat("refresh", rate);
		BString name;
		display_format_refresh(rate, name);
		fRefreshMenu->AddItem(new BMenuItem(name.String(), message));
	}
	if (fRefreshMenu->CountItems() == 0) {
		BString name;
		display_format_refresh(choice.refresh, name);
		BMessage* message = new BMessage(kMsgRefresh);
		message->AddFloat("refresh", choice.refresh);
		BMenuItem* item = new BMenuItem(name.String(), message);
		fRefreshMenu->AddItem(item);
		item->SetEnabled(false);
	}
	fRefreshMenu->SetTargetForItems(this);
	fUpdating = false;
}


//!	The steps and the scale of the selected screen.
void
DisplayView::_FillScale()
{
	if (fModule == NULL)
		return;
	fUpdating = true;
	while (fScaleMenu->CountItems() > 0)
		delete fScaleMenu->RemoveItem((int32)0);

	int32 count = fModule->CountScales();
	for (int32 i = 0; i < count; i++) {
		float scale = fModule->Scales()[i];
		BString name;
		format_scale(scale, name);
		if (fabs(scale - fModule->RecommendedScale()) < 0.01f) {
			BString recommended(B_TRANSLATE("%scale% (recommended)"));
			recommended.ReplaceFirst("%scale%", name.String());
			name = recommended;
		}
		BMessage* message = new BMessage(kMsgScale);
		message->AddFloat("scale", scale);
		BMenuItem* item = new BMenuItem(name.String(), message);
		item->SetMarked(fabs(scale - fModule->Scale()) < 0.01f);
		fScaleMenu->AddItem(item);
	}
	fScaleMenu->SetTargetForItems(this);
	BString label;
	format_scale(fModule->Scale(), label);
	show_marked_label(fScaleMenu, label.String());

	const char* hint;
	if (count == 0) {
		hint = __get_safemode_boolean(B_SAFEMODE_SAFE_MODE, false)
			? B_TRANSLATE("Safe mode always draws at 100 %.")
			: B_TRANSLATE("The screen can only be drawn at 100 % now.");
	} else if (fKeyCount > 1) {
		hint = B_TRANSLATE("Makes text, apps and the desktop larger on this "
			"screen. Changes right away.");
	} else {
		hint = B_TRANSLATE("Makes text, apps and the desktop larger. "
			"Changes right away.");
	}
	if (strcmp(fScaleHint->Text(), hint) != 0) {
		fScaleHint->SetText(hint);
		fScaleHint->InvalidateLayout();
	}
	fUpdating = false;
}


void
DisplayView::_MarkChoice()
{
	if (fModule == NULL)
		return;
	DisplayChoice choice = fModule->Selected();
	fUpdating = true;
	for (int32 i = 0; i < fResolutionMenu->CountItems(); i++) {
		BMenuItem* item = fResolutionMenu->ItemAt(i);
		BMessage* message = item->Message();
		int32 width = 0;
		int32 height = 0;
		if (message != NULL) {
			message->FindInt32("width", &width);
			message->FindInt32("height", &height);
		}
		item->SetMarked(width == choice.width && height == choice.height);
	}
	for (int32 i = 0; i < fColorsMenu->CountItems(); i++) {
		BMenuItem* item = fColorsMenu->ItemAt(i);
		int32 space = 0;
		if (item->Message() != NULL)
			item->Message()->FindInt32("space", &space);
		item->SetMarked((color_space)space == choice.space);
	}
	BMenuItem* refreshMarked = NULL;
	float best = 999.0f;
	for (int32 i = 0; i < fRefreshMenu->CountItems(); i++) {
		BMenuItem* item = fRefreshMenu->ItemAt(i);
		float rate = 0;
		if (item->Message() != NULL)
			item->Message()->FindFloat("refresh", &rate);
		float diff = fabs(rate - choice.refresh);
		item->SetMarked(false);
		if (diff < best) {
			best = diff;
			refreshMarked = item;
		}
	}
	if (refreshMarked != NULL)
		refreshMarked->SetMarked(true);

	BString resolutionLabel;
	resolutionLabel.SetToFormat("%" B_PRId32 " × %" B_PRId32,
		choice.width, choice.height);
	show_marked_label(fResolutionMenu, resolutionLabel.String());
	BString colorLabel;
	BString bits;
	bits << display_bits_per_pixel(choice.space);
	colorLabel = B_TRANSLATE("%bits% bits/pixel");
	colorLabel.ReplaceFirst("%bits%", bits.String());
	show_marked_label(fColorsMenu, colorLabel.String());
	BString refreshLabel;
	display_format_refresh(choice.refresh, refreshLabel);
	show_marked_label(fRefreshMenu, refreshLabel.String());

	if (fAllItem != NULL)
		fAllItem->SetMarked(choice.allWorkspaces);
	if (fScopeMenu->ItemAt(1) != NULL)
		fScopeMenu->ItemAt(1)->SetMarked(!choice.allWorkspaces);
	fColumns->SetValue(choice.columns);
	fRows->SetValue(choice.rows);
	fGrid->SetGrid(choice.columns, choice.rows);
	int32 count = (int32)(choice.columns * choice.rows);
	BString line;
	BStringFormat lineFormat(B_TRANSLATE("{0, plural, "
		"one{# workspace. Changes right away. "
		"Every screen follows the same workspace.} "
		"other{# workspaces. Changes right away. "
		"Every screen follows the same workspace.}}"));
	lineFormat.Format(line, count);
	if (line != fWorkspaceLine->Text()) {
		fWorkspaceLine->SetText(line.String());
		fWorkspaceLine->InvalidateLayout();
	}
	fUpdating = false;
}


void
DisplayView::_UpdatePicture()
{
	if (fModule == NULL || fScreens == NULL)
		return;
	BObjectList<DisplayScreen, true> screens;
	if (display_screens_get(screens) != B_OK || screens.CountItems() == 0) {
		fScreenLabel->SetText(B_TRANSLATE("Screen"));
		fScreens->SetScreens(NULL, 0);
		fScreens->SetCaption(NULL);
		fScreens->SetDraggable(false);
		return;
	}
	screen_tile* tiles = new screen_tile[screens.CountItems()];
	fKeyCount = 0;
	for (int32 index = 0; index < screens.CountItems(); index++) {
		DisplayScreen* screen = screens.ItemAt(index);
		if (fKeyCount < kMaxScreens) {
			fKeyIds[fKeyCount] = screen->id;
			fKeys[fKeyCount] = screen->key;
			fKeyCount++;
		}
		tiles[index].id = screen->id;
		tiles[index].frame = screen->frame;
		tiles[index].name = screen->name.String();
		tiles[index].main = screen->main;
		tiles[index].enabled = true;
	}
	int32 selected = fModule->ScreenId();
	// After a click on a tile the view already shows it; new tiles would
	// end the drag that starts with that click (stick, 30 Nov 2026: no
	// screen could be picked up).
	if (!fKeepTiles)
		fScreens->SetScreens(tiles, screens.CountItems());
	delete[] tiles;
	for (int32 index = 0; index < screens.CountItems(); index++) {
		screen_id id = { screens.ItemAt(index)->id };
		float scale = 1.0f;
		r5_screen_scale(id, &scale);
		BString text;
		format_scale(scale, text);
		fScreens->SetScreenCaption(id.id, text.String());
	}
	int32 selectedIndex = 0;
	int32 mainIndex = 0;
	for (int32 index = 0; index < screens.CountItems(); index++) {
		if (screens.ItemAt(index)->id == selected)
			selectedIndex = index;
		if (screens.ItemAt(index)->main)
			mainIndex = index;
	}
	fScreens->SetSelected(screens.ItemAt(selectedIndex)->id);
	BString caption;
	if (screens.CountItems() > 1) {
		BString number;
		number << mainIndex + 1;
		caption = B_TRANSLATE("The Deskbar is on screen %number%.");
		caption.ReplaceFirst("%number%", number.String());
	}
	fScreens->SetCaption(caption.String());
	// Round 10 (docs/DISPLAY-CORE.md): a further screen is dragged to its
	// place; app_server reads it from the radeon_hd settings.
	fScreens->SetDraggable(screens.CountItems() > 1);

	// The main screen choice: checked (and fixed) on the main screen; on
	// another one it makes that one the main screen. A screen without a
	// monitor key cannot be remembered, so it cannot be chosen.
	if (fMainCheck != NULL) {
		DisplayScreen* shown = screens.ItemAt(selectedIndex);
		bool isMain = shown->main;
		fMainCheck->SetValue(isMain ? B_CONTROL_ON : B_CONTROL_OFF);
		r5_admin_enable_locked(fMainCheck,
			!isMain && shown->key.Length() > 0, fModule->Unlocked());
		if (screens.CountItems() > 1) {
			if (fMainCheck->IsHidden(fMainCheck))
				fMainCheck->Show();
		} else if (!fMainCheck->IsHidden(fMainCheck))
			fMainCheck->Hide();
	}

	_UpdateHDR();

	// With one screen the title has no number.
	BString title;
	if (screens.CountItems() == 1) {
		title = B_TRANSLATE("Screen – %name%");
		title.ReplaceFirst("%name%", screens.ItemAt(0)->name.String());
	} else {
		BString number;
		number << selectedIndex + 1;
		title = B_TRANSLATE("Screen %number% – %name%");
		title.ReplaceFirst("%number%", number.String());
		title.ReplaceFirst("%name%",
			screens.ItemAt(selectedIndex)->name.String());
	}
	fScreenLabel->SetText(title.String());
	fScreenBox->InvalidateLayout();
}


static void
show_if(BView* view, bool show)
{
	if (show != view->IsHidden(view))
		return;
	if (show)
		view->Show();
	else
		view->Hide();
}


/*!	The HDR row of the selected screen: nothing, "Supported", or the switch with the
	slider while it is on.
*/
void
DisplayView::_UpdateHDR()
{
	if (fHDRCheck == NULL || fModule == NULL)
		return;
	DisplayHDR hdr;
	display_screen_hdr(fModule->ScreenId(), hdr);
	const bool can = hdr.supported && hdr.canSwitch
		&& fModule->ScreenKey(fModule->ScreenId()).Length() > 0;
	show_if(fHDRLabel, hdr.supported);
	show_if(fHDRValue, hdr.supported && !can);
	show_if(fHDRGroup, hdr.supported);
	show_if(fHDRCheck, can);
	show_if(fWhiteLabel, can && hdr.on);
	show_if(fWhite, can && hdr.on);
	if (!can)
		return;
	fHDRCheck->SetValue(hdr.on ? B_CONTROL_ON : B_CONTROL_OFF);
	r5_admin_enable_locked(fHDRCheck, !fConfirming, fModule->Unlocked());
	fWhite->SetLimits(kLeastWhite, max_c(hdr.mostWhite, kLeastWhite + 1));
	fWhite->SetValue(hdr.white);
	// the person's own: no lock (IsPersonalControl())
	fWhite->SetEnabled(!fConfirming);
}


//!	The new picture is there; it goes back when nobody says that it is good.
void
DisplayView::_AskToKeep()
{
	fConfirming = true;
	_UpdateApply();
	delete fConfirmRunner;
	fConfirmRunner = new BMessageRunner(BMessenger(this),
		new BMessage(kMsgDisplayTimeout), 12000000, 1);
	fAlert = new BAlert(B_TRANSLATE("Display"),
		B_TRANSLATE("Do you wish to keep these settings?\n"
		"The previous picture returns after 12 seconds."),
		B_TRANSLATE("Undo"), B_TRANSLATE("Keep"), NULL, B_WIDTH_AS_USUAL,
		B_WARNING_ALERT);
	fAlert->SetFlags(fAlert->Flags() | B_CLOSE_ON_ESCAPE);
	fAlert->Go(new BInvoker(new BMessage(kMsgDisplayChoice), this));
}


void
DisplayView::_UpdateApply()
{
	if (fApply == NULL || fModule == NULL)
		return;
	bool same = fModule->Selected().width == fModule->Active().width
		&& fModule->Selected().height == fModule->Active().height
		&& fModule->Selected().space == fModule->Active().space
		&& fabs(fModule->Selected().refresh - fModule->Active().refresh)
			< kSameRefresh
		&& fModule->Selected().allWorkspaces
			== fModule->Active().allWorkspaces;
	bool unlocked = fModule->Unlocked();
	r5_admin_enable_locked(fApply, !same && !fConfirming, unlocked);
	bool menus = !fConfirming;
	if (fResolutionField != NULL)
		r5_admin_enable_locked(fResolutionField, menus, unlocked);
	if (fColorsField != NULL)
		r5_admin_enable_locked(fColorsField, menus, unlocked);
	if (fRefreshField != NULL)
		r5_admin_enable_locked(fRefreshField, menus, unlocked);
	if (fScopeField != NULL)
		r5_admin_enable_locked(fScopeField, menus, unlocked);
	// the person's own: no lock (IsPersonalControl())
	if (fScaleField != NULL)
		fScaleField->SetEnabled(menus && fModule->CountScales() > 0);
	if (fHDRCheck != NULL) {
		r5_admin_enable_locked(fHDRCheck, menus, unlocked);
		fWhite->SetEnabled(menus);
	}
}


void
DisplayView::ShowChoice(const DisplayChoice& choice, bool hardware)
{
	(void)choice;
	(void)hardware;
	_FillRefresh();
	_MarkChoice();
	if (fModule != NULL)
		fModule->ReadScale();
	_UpdatePicture();
	_FillScale();
	_UpdateApply();
}


void
DisplayView::_ReadMenus()
{
	if (fModule == NULL || fUpdating || fConfirming)
		return;
	DisplayChoice choice = fModule->Selected();
	BMenuItem* resolution = fResolutionMenu->FindMarked();
	if (resolution != NULL && resolution->Message() != NULL) {
		resolution->Message()->FindInt32("width", &choice.width);
		resolution->Message()->FindInt32("height", &choice.height);
	}
	BMenuItem* colors = fColorsMenu->FindMarked();
	if (colors != NULL && colors->Message() != NULL) {
		int32 space = choice.space;
		colors->Message()->FindInt32("space", &space);
		choice.space = (color_space)space;
	}
	BMenuItem* refresh = fRefreshMenu->FindMarked();
	if (refresh != NULL && refresh->Message() != NULL)
		refresh->Message()->FindFloat("refresh", &choice.refresh);
	choice.allWorkspaces = fAllItem != NULL && fAllItem->IsMarked();
	choice.columns = (uint32)fColumns->Value();
	choice.rows = (uint32)fRows->Value();
	fModule->UserEdited(choice, false);
}


void
DisplayView::_Edited(bool workspaces)
{
	if (fUpdating || fModule == NULL)
		return;
	_ReadMenus();
	if (workspaces) {
		DisplayChoice choice = fModule->Selected();
		choice.columns = (uint32)fColumns->Value();
		choice.rows = (uint32)fRows->Value();
		fModule->UserEdited(choice, true);
	}
}


/*!	Round 10: a screen was dragged. The main screen stays at (0, 0); every
	further screen is stored relative to it, on any side (left of or above
	it is negative, as BScreen::Frame() gives it since 1 Dec 2026). When
	nothing could be stored the tiles go back, and while the lock is closed
	the administrator prompt opens, as for the other parts that wait for it.
*/
void
DisplayView::_Placed()
{
	if (fModule == NULL)
		return;
	if (fConfirming || !fModule->Unlocked()) {
		_UpdatePicture();
		if (!fConfirming)
			r5_admin_press_locked(fScreens);
		return;
	}
	int32 mainId = -1;
	int32 count = fScreens->CountScreens();
	for (int32 i = 0; i < count; i++) {
		screen_tile tile;
		if (fScreens->ScreenAt(i, &tile) && tile.main)
			mainId = tile.id;
	}
	if (mainId < 0 || !_StoreLayout(NULL, mainId))
		_UpdatePicture();
}


/*!	The selected screen becomes the main screen. Every other place is
	stored again relative to it, in the same write.
*/
void
DisplayView::_MakeMain()
{
	if (fModule == NULL || fConfirming)
		return;
	int32 id = fModule->ScreenId();
	const char* key = NULL;
	for (int32 k = 0; k < fKeyCount; k++) {
		if (fKeyIds[k] == id && fKeys[k].Length() > 0)
			key = fKeys[k].String();
	}
	if (key == NULL || !_StoreLayout(key, id)) {
		_UpdatePicture();
		return;
	}
	// app_server swaps the ids once it read the file; the new main screen
	// is then B_MAIN_SCREEN_ID (_ScreenListChanged()).
	fSelectMain = true;
	fMainCheck->SetEnabled(false);
}


/*!	Stores every screen with a monitor key, except the one with mainId,
	relative to that one (on any side; owner, 30 Nov 2026), and with
	mainKey the main screen choice too.
*/
bool
DisplayView::_StoreLayout(const char* mainKey, int32 mainId)
{
	int32 ids[kMaxScreens];
	BRect frames[kMaxScreens];
	int32 count = 0;
	int32 mainIndex = -1;
	for (int32 i = 0; i < fScreens->CountScreens() && count < kMaxScreens;
			i++) {
		screen_tile tile;
		if (!fScreens->ScreenAt(i, &tile))
			continue;
		if (tile.id == mainId)
			mainIndex = count;
		ids[count] = tile.id;
		frames[count++] = tile.frame;
	}
	if (mainIndex < 0 || !frames[mainIndex].IsValid())
		return false;
	// The tiles are in the units of the desktop, the places are stored in
	// pixels: they stay right at every scale.
	int32 left[kMaxScreens];
	int32 top[kMaxScreens];
	DisplayModule::PlacesInPixels(ids, frames, count, mainIndex, left, top);
	const char* keys[kMaxScreens];
	int32 xs[kMaxScreens];
	int32 ys[kMaxScreens];
	int32 stored = 0;
	for (int32 i = 0; i < count && stored < kMaxScreens; i++) {
		if (i == mainIndex)
			continue;
		for (int32 k = 0; k < fKeyCount; k++) {
			if (fKeyIds[k] != ids[i] || fKeys[k].Length() == 0)
				continue;
			keys[stored] = fKeys[k].String();
			xs[stored] = left[i];
			ys[stored] = top[i];
			stored++;
		}
	}
	return fModule->StoreLayout(mainKey, keys, xs, ys, stored) == B_OK;
}


void
DisplayView::_PollScreens()
{
	if (fModule == NULL || fConfirming)
		return;
	BObjectList<DisplayScreen, true> screens;
	BString seen;
	if (display_screens_get(screens) == B_OK) {
		for (int32 i = 0; i < screens.CountItems(); i++) {
			DisplayScreen* screen = screens.ItemAt(i);
			seen << screen->id << ":" << screen->name << ":"
				<< (int32)screen->frame.left << "," << (int32)screen->frame.top
				<< "," << (int32)screen->frame.right << ","
				<< (int32)screen->frame.bottom << ";";
		}
	}
	if (seen == fScreensSeen)
		return;
	bool first = fScreensSeen.Length() == 0;
	fScreensSeen = seen;
	if (!first)
		_ScreenListChanged();
}


void
DisplayView::_ScreenListChanged()
{
	fModule->ScreensChanged();
	// The selected screen may be gone; then the main screen is selected.
	screen_id id = { fModule->ScreenId() };
	BRect frame = BScreen(id).Frame();
	if (!frame.IsValid() || fSelectMain) {
		// After "Make this my main screen" the chosen one has the main id.
		fModule->SelectScreen(B_MAIN_SCREEN_ID.id);
		fSelectMain = false;
	}
	_FillMenus();
	ShowChoice(fModule->Selected(), true);
}


void
DisplayView::CancelConfirm()
{
	if (fAlert != NULL) {
		BAlert* alert = fAlert;
		fAlert = NULL;
		alert->PostMessage(B_QUIT_REQUESTED);
	}
	delete fConfirmRunner;
	fConfirmRunner = NULL;
	fConfirming = false;
	_UpdateApply();
}


void
DisplayView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgDesktopColorChanged:
			if (fGrid != NULL)
				fGrid->Invalidate();
			break;
		case kMsgRefreshPage:
		case B_COLORS_UPDATED:
		case B_FONTS_UPDATED:
			_ApplySizes();
			_UpdateApply();
			Invalidate();
			break;
		case kMsgResolution:
		case kMsgColors:
		case kMsgRefresh:
		case kMsgScope:
			if (fConfirming)
				break;
			_ReadMenus();
			break;
		case kMsgScale:
		{
			float scale;
			if (fModule == NULL || fConfirming || fUpdating
				|| message->FindFloat("scale", &scale) != B_OK)
				break;
			status_t status = fModule->SetScale(scale);
			if (status != B_OK) {
				BString text(B_TRANSLATE("Couldn't change the scale.\n"));
				text << strerror(status);
				BAlert* alert = new BAlert(B_TRANSLATE("Display"),
					text.String(), B_TRANSLATE("OK"), NULL, NULL,
					B_WIDTH_AS_USUAL, B_WARNING_ALERT);
				alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
				alert->Go(NULL);
			}
			break;
		}
		case kMsgHDR:
		{
			if (fModule == NULL || fConfirming)
				break;
			const bool on = fHDRCheck->Value() == B_CONTROL_ON;
			status_t status = fModule->SetHDR(on);
			_UpdateHDR();
			_ShowHDRError(on, status);
			if (status == B_OK && on)
				_AskToKeep();
			break;
		}
		case kMsgWhite:
		case kMsgWhiteMoves:
			if (fModule != NULL)
				fModule->SetWhite(fWhite->Value(), message->what == kMsgWhite);
			break;
		case kMsgColumns:
		case kMsgRows:
			_Edited(true);
			break;
		case kMsgScreen:
		{
			// Round 10: the menus are for the screen that was clicked.
			int32 id = 0;
			if (fModule != NULL && !fConfirming
				&& message->FindInt32("be:screen", &id) == B_OK
				&& fModule->SelectScreen(id)) {
				_FillMenus();
				// The tiles stay: this click may start a drag.
				fKeepTiles = true;
				ShowChoice(fModule->Selected(), true);
				fKeepTiles = false;
			} else if (fModule != NULL && id != fModule->ScreenId())
				_UpdatePicture();
			// The same screen clicked again changes nothing; a new set of
			// tiles would end the drag that this click starts.
			break;
		}
		case kMsgPlace:
			_Placed();
			break;
		case kMsgMainScreen:
			_MakeMain();
			break;
		case kMsgScreensPoll:
			_PollScreens();
			break;
		case kMsgApply:
		{
			if (fModule == NULL || fConfirming)
				break;
			status_t status = fModule->Apply();
			if (status != B_OK) {
				BString text(B_TRANSLATE("Couldn't set the screen mode.\n"));
				text << strerror(status);
				BAlert* alert = new BAlert(B_TRANSLATE("Display"), text.String(),
					B_TRANSLATE("OK"),
					NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
				alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
				alert->Go();
				break;
			}
			_AskToKeep();
			break;
		}
		case kMsgDisplayChoice:
		case kMsgDisplayTimeout:
		{
			bool keep = false;
			if (message->what == kMsgDisplayChoice) {
				int32 which = 0;
				message->FindInt32("which", &which);
				keep = which == 1;
			}
			if (fAlert != NULL) {
				BAlert* alert = fAlert;
				fAlert = NULL;
				alert->PostMessage(B_QUIT_REQUESTED);
			}
			delete fConfirmRunner;
			fConfirmRunner = NULL;
			fConfirming = false;
			if (fModule != NULL)
				_ShowHDRError(false, fModule->Settle(keep));
			if (fModule != NULL)
				ShowChoice(fModule->Selected(), true);
			break;
		}
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


void
DisplayView::_ShowHDRError(bool on, status_t status)
{
	if (status == B_OK)
		return;
	BString text(on ? B_TRANSLATE("Couldn't turn on HDR.\n")
		: B_TRANSLATE("Couldn't turn off HDR.\n"));
	text << strerror(status);
	BAlert* alert = new BAlert(B_TRANSLATE("Display"), text.String(),
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


DisplayView::~DisplayView()
{
	delete fPollRunner;
	fPollRunner = NULL;
	delete fConfirmRunner;
	fConfirmRunner = NULL;
	if (fAlert != NULL) {
		fAlert->PostMessage(B_QUIT_REQUESTED);
		fAlert = NULL;
	}
	if (fModule != NULL && fConfirming)
		fModule->Settle(false);
	if (fModule != NULL)
		fModule->ClearView(this);
}


// The add-on settings_display (distro/settings/ModuleAPI.md): every
// Settings page is an add-on of its own.
extern "C" _EXPORT int32
settings_api_version()
{
	return kSettingsApiVersion;
}


extern "C" _EXPORT SettingsModule*
instantiate_settings_module()
{
	return new DisplayModule();
}
