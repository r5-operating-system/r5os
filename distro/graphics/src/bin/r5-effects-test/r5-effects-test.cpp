/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M11 step 4 test tool: sets the window effects from a shell, through the
 * same <WindowEffects.h> calls the Settings page uses, and opens a window
 * with or without glass for the measurement.
 *
 *   r5-effects-test get
 *   r5-effects-test shadow|frosted|animations on|off
 *   r5-effects-test strength quiet|balanced|glassy
 *   r5-effects-test workspace <index>   (step 4b: the slide)
 *   r5-effects-test glass|plain|full|tick|slide [seconds]
 *
 * glass and plain open the same window with and without set_window_glass(),
 * full a glass window over the whole screen, tick a window below them that
 * draws a moving bar every 16 ms, so there is damage under the glass.
 * slide is a plain window that moves itself across the others every 16 ms,
 * the way a drag moves it (Desktop::MoveWindowBy).
 *
 *   r5-effects-test screens-off [seconds]
 *
 * screens-off (30 Dec 2026) turns the screens off as the screen saver does, and
 * on again after the seconds (5 without a number).
 *
 *   r5-effects-test round [radius] [seconds]
 *
 * round (the window outline, 22 Nov 2026) opens three bordered windows, the
 * kind Deskbar uses, each with set_window_corner_radius(): one whose colour
 * bars reach every edge and a bar that moves (damage in the corners), one
 * with a text view and both scroll bars meeting in the bottom-right corner,
 * and one with glass. The radius is in pixels; without one, 18 scaled with
 * the font size. Radius 0 opens the same windows square, for the compare.
 *
 *   r5-effects-test corners [seconds]
 *
 * corners (28 Dec 2026) opens a titled window with a bar on glass along its
 * bottom, a window of its own as TowerUp's. Its lower corners follow the
 * frame of the titled window (get_window_frame_radii(),
 * set_window_corner_radii()), its upper corners stay square. The radii are
 * printed when they change: choose another decorator while it runs.
 *
 *   r5-effects-test tab [seconds]
 *
 * tab (28 Dec 2026) opens a titled window with a bar over its bottom, and
 * on the bar a window of which only the tab shows
 * (set_window_tab_button()). That tab must look as the one of the active
 * window under every decorator and theme. The right half of the bar gives
 * the ordinary tab back and takes it again; each click is printed.
 *
 *   r5-effects-test round-move [radius] [seconds]
 *   r5-effects-test zoom [autohide]
 *   r5-effects-test deskbar-add <path>
 *
 * round-move (step 1.5, 22 Nov 2026) opens one round bordered window with
 * the colour bars that moves itself sideways every 16 ms and grows and
 * shrinks every second, so a move and a resize of a round window can be
 * watched (a bordered window has no tab to drag).
 *
 *   r5-effects-test decorator list|<name>
 *   r5-effects-test soft [seconds]
 *
 * decorator (Default (R5 Modern), 22 Nov 2026) lists the window decorators
 * in the order and with the names Appearance shows, or chooses one by its
 * name or file name, as Appearance does. soft opens the two windows of
 * board 4 "Soft" of the mockup at its places: an ordinary active window
 * with white content ("StyledEdit") and an inactive one that asks for
 * glass ("Sign in"), for the comparison with the mockup.
 */


#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include <Application.h>
#include <Button.h>
#include <Deskbar.h>
#include <Entry.h>
#include <InterfaceDefs.h>
#include <MessageRunner.h>
#include <Screen.h>
#include <ScrollView.h>
#include <String.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>
#include <View.h>
#include <Window.h>

#include <R5UI.h>
#include <WindowEffects.h>
#include <Themes.h>

#include <CheckBox.h>
#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <RadioButton.h>
#include <Slider.h>
#include <StatusBar.h>
#include <TabView.h>

#include <DecorInfo.h>


using namespace BAppearanceKit;


static const uint32 kMsgTick = 'tick';
static const uint32 kMsgSlide = 'slid';


class SlideWindow : public BWindow {
public:
	SlideWindow(BRect frame)
		:
		BWindow(frame, "Slide", B_TITLED_WINDOW, B_QUIT_ON_WINDOW_CLOSE),
		fStep(6),
		fRunner(NULL)
	{
		BMessage slide(kMsgSlide);
		fRunner = new BMessageRunner(BMessenger(this), &slide, 16000);
	}

	virtual ~SlideWindow()
	{
		delete fRunner;
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what != kMsgSlide) {
			BWindow::MessageReceived(message);
			return;
		}
		BRect frame = Frame();
		if (frame.left + fStep < 40 || frame.right + fStep > 900)
			fStep = -fStep;
		MoveBy(fStep, 0);
	}

private:
	float			fStep;
	BMessageRunner*	fRunner;
};


class TextView : public BView {
public:
	TextView(BRect frame, bool composite, bool tick)
		:
		BView(frame, "text", B_FOLLOW_ALL, B_WILL_DRAW),
		fComposite(composite),
		fTick(tick),
		fPosition(0),
		fRunner(NULL)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	}

	virtual ~TextView()
	{
		delete fRunner;
	}

	virtual void AttachedToWindow()
	{
		if (fTick) {
			BMessage tick(kMsgTick);
			fRunner = new BMessageRunner(BMessenger(this), &tick, 16000);
		}
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == kMsgTick) {
			fPosition = (fPosition + 4) % (int32)Bounds().Width();
			Invalidate();
			return;
		}
		BView::MessageReceived(message);
	}

	virtual void Draw(BRect)
	{
		// Text with alpha over glass: B_OP_ALPHA with B_ALPHA_COMPOSITE
		// writes correct alpha; B_OP_OVER would be opaque.
		if (fComposite) {
			SetDrawingMode(B_OP_ALPHA);
			SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		}
		SetHighColor(0, 0, 0);
		BFont font;
		GetFont(&font);
		font.SetSize(24);
		SetFont(&font);
		DrawString(fTick ? "R5 tick" : "R5 glass", BPoint(20, 40));
		FillRect(BRect(20, 60, 120, 90));
		if (fTick) {
			SetHighColor(0, 90, 200);
			FillRect(BRect(fPosition, 100, fPosition + 40, Bounds().bottom));
		}
	}

private:
	bool			fComposite;
	bool			fTick;
	int32			fPosition;
	BMessageRunner*	fRunner;
};


/*!	Colour bars that reach every edge of the window, so the cut corners
	show, and a bar that moves through the bottom corners every 16 ms.
*/
class EdgeView : public BView {
public:
	EdgeView(BRect frame)
		:
		BView(frame, "edges", B_FOLLOW_ALL, B_WILL_DRAW),
		fPosition(0),
		fRunner(NULL)
	{
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual ~EdgeView()
	{
		delete fRunner;
	}

	virtual void AttachedToWindow()
	{
		BMessage tick(kMsgTick);
		fRunner = new BMessageRunner(BMessenger(this), &tick, 16000);
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == kMsgTick) {
			fPosition = (fPosition + 3) % (int32)Bounds().Width();
			Invalidate();
			return;
		}
		BView::MessageReceived(message);
	}

	virtual void Draw(BRect)
	{
		BRect bounds = Bounds();
		const rgb_color colors[] = {
			{ 230, 60, 60, 255 }, { 240, 180, 40, 255 },
			{ 60, 170, 90, 255 }, { 40, 120, 230, 255 }
		};
		float band = ceilf(bounds.Height() / 4);
		for (int32 i = 0; i < 4; i++) {
			SetHighColor(colors[i]);
			// the last band reaches the last row (step 1.5: a row was left
			// unpainted, and the moving bar's trace stayed there)
			float bottom = i == 3 ? bounds.bottom
				: std::min(bounds.bottom, bounds.top + (i + 1) * band - 1);
			FillRect(BRect(bounds.left, bounds.top + i * band, bounds.right,
				bottom));
		}
		SetHighColor(20, 30, 50);
		FillRect(BRect(fPosition, bounds.bottom - 30, fPosition + 50,
			bounds.bottom));
		SetHighColor(255, 255, 255);
		BFont font;
		GetFont(&font);
		font.SetSize(18);
		SetFont(&font);
		DrawString("R5 round", BPoint(bounds.left + 40, bounds.top + 40));
	}

private:
	int32			fPosition;
	BMessageRunner*	fRunner;
};


// A bar over the bottom of TabWindow. A press in it tells that window which
// half it was.
class TabBarView : public BView {
public:
	TabBarView(BRect frame, BWindow* over)
		:
		BView(frame, "bar", B_FOLLOW_ALL, B_WILL_DRAW),
		fOver(over)
	{
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	}

	virtual void MouseDown(BPoint where)
	{
		if (where.x > Bounds().Width() / 2)
			fOver->PostMessage('swch');
	}

private:
	BWindow*	fOver;
};


// The window on the bar: only its tab shows.
class TabButtonWindow : public BWindow {
public:
	TabButtonWindow(BWindow* over)
		:
		BWindow(BRect(0, 0, 300, 20), "Tab", B_TITLED_WINDOW_LOOK,
			B_FLOATING_SUBSET_WINDOW_FEEL, B_AVOID_FOCUS | B_NOT_MOVABLE
				| B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE),
		fClicks(0),
		fOn(true)
	{
		AddToSubset(over);
		status_t status = set_window_tab_button(this, 'tabb');
		printf("r5-effects-test: tab button: %s\n", strerror(status));
		fflush(stdout);
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case 'tabb':
				printf("r5-effects-test: click %" B_PRId32 "\n", ++fClicks);
				fflush(stdout);
				break;
			case 'swch':
				fOn = !fOn;
				printf("r5-effects-test: tab button %s: %s\n",
					fOn ? "on" : "off",
					strerror(set_window_tab_button(this, fOn ? 'tabb' : 0)));
				fflush(stdout);
				break;
			default:
				BWindow::MessageReceived(message);
		}
	}

	virtual bool QuitRequested()
	{
		// Without a message the program itself asks, because its time is over.
		if (CurrentMessage() == NULL)
			return true;
		printf("r5-effects-test: B_QUIT_REQUESTED\n");
		fflush(stdout);
		return false;
	}

	virtual void WindowActivated(bool active)
	{
		printf("r5-effects-test: the tab's window %s active\n",
			active ? "is" : "is not");
		fflush(stdout);
	}

private:
	int32	fClicks;
	bool	fOn;
};


class TabWindow : public BWindow {
public:
	TabWindow(BRect frame)
		:
		BWindow(frame, "Active window", B_TITLED_WINDOW,
			B_QUIT_ON_WINDOW_CLOSE | B_ASYNCHRONOUS_CONTROLS),
		fTab(new TabButtonWindow(this)),
		fBar(new BWindow(BRect(0, 0, 100, 60), "Bar",
			B_NO_BORDER_WINDOW_LOOK, B_FLOATING_SUBSET_WINDOW_FEEL,
			B_AVOID_FOCUS | B_NOT_CLOSABLE | B_WILL_ACCEPT_FIRST_CLICK))
	{
		AddChild(new EdgeView(Bounds()));
		fBar->AddToSubset(this);
		fBar->AddChild(new TabBarView(fBar->Bounds(), this));
		_Place();
		// the tab last, so the shadow of the bar does not fall on it
		fBar->Show();
		fTab->Show();
	}

	virtual void FrameMoved(BPoint where)
	{
		_Place();
	}

	virtual void FrameResized(float width, float height)
	{
		_Place();
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == 'swch')
			fTab->PostMessage(message);
		else
			BWindow::MessageReceived(message);
	}

private:
	void _Place()
	{
		BRect inside = Frame();
		fBar->MoveTo(inside.left, inside.bottom - 60);
		fBar->ResizeTo(inside.Width(), 60);
		float border = fTab->Frame().left - fTab->DecoratorFrame().left;
		fTab->MoveTo(inside.left + border, inside.bottom - 60 + border);
	}

	BWindow*	fTab;
	BWindow*	fBar;
};


// A titled window with a bar on glass along its bottom; the bar is a window
// of its own and has the lower corners of the frame.
class CornersWindow : public BWindow {
public:
	CornersWindow(BRect frame)
		:
		BWindow(frame, "Corners", B_TITLED_WINDOW, B_QUIT_ON_WINDOW_CLOSE
			| B_ASYNCHRONOUS_CONTROLS),
		fBar(new BWindow(BRect(0, 0, 100, 60), "Bar",
			B_NO_BORDER_WINDOW_LOOK, B_FLOATING_SUBSET_WINDOW_FEEL,
			B_AVOID_FOCUS | B_NOT_CLOSABLE))
	{
		for (int32 i = 0; i < 4; i++)
			fShown[i] = -1;
		AddChild(new EdgeView(Bounds()));
		fBar->AddToSubset(this);
		set_window_glass(fBar, true);
		_Place();
		fBar->Show();
		SetPulseRate(200000);
		BView* pulse = new BView(BRect(0, 0, 1, 1), "pulse", B_FOLLOW_NONE,
			B_PULSE_NEEDED);
		AddChild(pulse);
	}

	virtual void FrameMoved(BPoint where)
	{
		_Place();
	}

	virtual void FrameResized(float width, float height)
	{
		_Place();
	}

	virtual void DispatchMessage(BMessage* message, BHandler* handler)
	{
		BWindow::DispatchMessage(message, handler);
		if (message->what == B_PULSE)
			_Place();
	}

private:
	void _Place()
	{
		BRect inside = Frame();
		fBar->MoveTo(inside.left, inside.bottom - 60);
		fBar->ResizeTo(inside.Width(), 60);
		float radii[4] = { 0, 0, 0, 0 };
		status_t status = get_window_frame_radii(this, &radii[0], &radii[1],
			&radii[2], &radii[3]);
		if (memcmp(radii, fShown, sizeof(radii)) == 0)
			return;
		memcpy(fShown, radii, sizeof(radii));
		float border = inside.left - DecoratorFrame().left;
		status_t set = set_window_corner_radii(fBar, 0, 0,
			max_c(0.0f, radii[2] - border), max_c(0.0f, radii[3] - border));
		printf("r5-effects-test: frame %g %g %g %g (%s), border %g, bar"
			" (%s)\n", radii[0], radii[1], radii[2], radii[3],
			strerror(status), border, strerror(set));
		fflush(stdout);
	}

	BWindow*	fBar;
	float		fShown[4];
};


/*!	A bordered window that moves itself sideways every 16 ms, the way a drag
	moves it, and grows and shrinks every second, the way a resize does.
*/
class MovingWindow : public BWindow {
public:
	MovingWindow(BRect frame)
		:
		BWindow(frame, "Round moving", B_BORDERED_WINDOW_LOOK,
			B_NORMAL_WINDOW_FEEL, B_QUIT_ON_WINDOW_CLOSE),
		fStep(4),
		fTicks(0),
		fRunner(NULL)
	{
		BMessage slide(kMsgSlide);
		fRunner = new BMessageRunner(BMessenger(this), &slide, 16000);
	}

	virtual ~MovingWindow()
	{
		delete fRunner;
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what != kMsgSlide) {
			BWindow::MessageReceived(message);
			return;
		}
		BRect frame = Frame();
		if (frame.left + fStep < 40 || frame.right + fStep > 900)
			fStep = -fStep;
		MoveBy(fStep, 0);
		// every second: 40 x 30 larger, the next second back
		if (++fTicks % 60 == 0) {
			float grow = (fTicks / 60) % 2 == 1 ? 1 : -1;
			ResizeBy(40 * grow, 30 * grow);
		}
	}

private:
	float			fStep;
	int32			fTicks;
	BMessageRunner*	fRunner;
};


class TestApp : public BApplication {
public:
	TestApp(int argc, char** argv)
		:
		BApplication("application/x-vnd.R5OS-effects-test"),
		fArgc(argc),
		fArgv(argv),
		fResult(0)
	{
	}

	virtual void ReadyToRun()
	{
		fResult = _Run();
		if (fWindowSeconds <= 0)
			PostMessage(B_QUIT_REQUESTED);
	}

	int Result() const { return fResult; }

private:
	int _Run()
	{
		fWindowSeconds = 0;
		if (fArgc < 2)
			return _Usage();
		const char* what = fArgv[1];
		const char* value = fArgc > 2 ? fArgv[2] : NULL;

		if (strcmp(what, "get") == 0) {
			uint32 effects = window_effects();
			const char* names[] = { "", "quiet", "balanced", "glassy" };
			printf("shadow %s frosted %s animations %s strength %s\n",
				(effects & B_WINDOW_SHADOW) != 0 ? "on" : "off",
				(effects & B_WINDOW_FROSTED_GLASS) != 0 ? "on" : "off",
				(effects & B_WINDOW_ANIMATIONS) != 0 ? "on" : "off",
				names[window_effect_strength()]);
			return 0;
		}
		if (strcmp(what, "workspace") == 0 && value != NULL) {
			int32 index = atoi(value);
			if (count_workspaces() <= index)
				set_workspace_count(index + 1);
			activate_workspace(index);
			return 0;
		}
		if (strcmp(what, "strength") == 0 && value != NULL) {
			enum window_effect_strength strength = B_WINDOW_EFFECTS_BALANCED;
			if (strcmp(value, "quiet") == 0)
				strength = B_WINDOW_EFFECTS_QUIET;
			else if (strcmp(value, "glassy") == 0)
				strength = B_WINDOW_EFFECTS_GLASSY;
			else if (strcmp(value, "balanced") != 0)
				return _Usage();
			return _Check(set_window_effect_strength(strength));
		}
		uint32 flag = 0;
		if (strcmp(what, "shadow") == 0)
			flag = B_WINDOW_SHADOW;
		else if (strcmp(what, "frosted") == 0)
			flag = B_WINDOW_FROSTED_GLASS;
		else if (strcmp(what, "animations") == 0)
			flag = B_WINDOW_ANIMATIONS;
		if (flag != 0 && value != NULL) {
			uint32 effects = window_effects() & ~flag;
			if (strcmp(value, "on") == 0)
				effects |= flag;
			else if (strcmp(value, "off") != 0)
				return _Usage();
			return _Check(set_window_effects(effects));
		}

		if (strcmp(what, "screens-off") == 0) {
			int seconds = value != NULL ? atoi(value) : 5;
			if (seconds < 1 || seconds > 60)
				return _Usage();
			BScreen screen;
			status_t status = screen.SetDPMS(B_DPMS_OFF);
			if (status == B_OK)
				snooze(seconds * 1000000LL);
			status_t on = screen.SetDPMS(B_DPMS_ON);
			return _Check(status != B_OK ? status : on);
		}
		if (strcmp(what, "decorator") == 0 && value != NULL)
			return _Decorator(value);
		if (strcmp(what, "soft") == 0)
			return _Soft(value);
		if (strcmp(what, "round") == 0)
			return _Round(value, fArgc > 3 ? fArgv[3] : NULL);
		if (strcmp(what, "corners") == 0)
			return _Corners(value);
		if (strcmp(what, "tab") == 0)
			return _Tab(value);
		if (strcmp(what, "round-move") == 0)
			return _RoundMove(value, fArgc > 3 ? fArgv[3] : NULL);
		if (strcmp(what, "zoom") == 0)
			return _Zoom(value != NULL && strcmp(value, "autohide") == 0);
		if (strcmp(what, "deskbar-add") == 0 && value != NULL)
			return _DeskbarAdd(value);
		if (strcmp(what, "theme") == 0 && value != NULL)
			return _Theme(value, fArgc > 3 ? fArgv[3] : NULL);
		if (strcmp(what, "controls") == 0)
			return _Controls(value);

		bool glass = strcmp(what, "glass") == 0;
		bool full = strcmp(what, "full") == 0;
		bool tick = strcmp(what, "tick") == 0;
		bool slide = strcmp(what, "slide") == 0;
		if (!glass && !full && !tick && !slide && strcmp(what, "plain") != 0)
			return _Usage();
		fWindowSeconds = value != NULL ? atoi(value) : 30;
		if (fWindowSeconds <= 0)
			fWindowSeconds = 30;
		BRect frame(120, 120, 520, 400);
		// the glass window lies over the tick window and the desktop
		if (glass)
			frame.Set(600, 140, 1000, 420);
		if (tick)
			frame.Set(260, 220, 760, 560);
		if (slide) {
			BWindow* window = new SlideWindow(BRect(60, 180, 300, 360));
			window->AddChild(new TextView(window->Bounds(), false, false));
			window->Show();
			SetPulseRate(fWindowSeconds * 1000000LL);
			return 0;
		}
		window_look look = B_TITLED_WINDOW_LOOK;
		if (full) {
			frame = BScreen().Frame();
			look = B_NO_BORDER_WINDOW_LOOK;
		}
		BWindow* window = new BWindow(frame, full ? "Full glass"
				: glass ? "Glass" : tick ? "Tick" : "Plain", look,
			B_NORMAL_WINDOW_FEEL,
			B_QUIT_ON_WINDOW_CLOSE | B_ASYNCHRONOUS_CONTROLS);
		TextView* view = new TextView(window->Bounds(), glass || full, tick);
		window->AddChild(view);
		window->Show();
		int result = 0;
		if (glass || full) {
			// The window's top view, and the view that fills it: a child
			// with its own colour stays opaque otherwise. M11 review: a
			// refused call is the exit code, not only a printed line.
			result = _Check(set_window_glass(window, true));
			if (window->Lock()) {
				if (_Check(set_view_glass(view, true)) != 0)
					result = 1;
				window->Unlock();
			}
		}
		SetPulseRate(fWindowSeconds * 1000000LL);
		return result;
	}

	int _Decorator(const char* name)
	{
		BPrivate::DecorInfoUtility utility;
		if (strcmp(name, "list") != 0) {
			BPrivate::DecorInfo* decor = utility.FindDecorator(name);
			if (decor == NULL) {
				fprintf(stderr, "r5-effects-test: no decorator %s\n", name);
				return 1;
			}
			int result = _Check(utility.SetDecorator(decor));
			printf("r5-effects-test: decorator %s\n",
				decor->Name().String());
			return result;
		}
		// the order of Appearance: the add-ons by name, then the built-in
		BPrivate::DecorInfo* current = utility.CurrentDecorator();
		int32 count = utility.CountDecorators();
		for (int32 pass = 0; pass < 2; pass++) {
			BObjectList<BPrivate::DecorInfo> list(20);
			for (int32 i = 0; i < count; i++) {
				BPrivate::DecorInfo* decor = utility.DecoratorAt(i);
				if (decor == NULL || decor->IsDefault() != (pass == 1))
					continue;
				int32 index = 0;
				while (index < list.CountItems()
					&& strcmp(list.ItemAt(index)->Name().String(),
						decor->Name().String()) <= 0)
					index++;
				list.AddItem(decor, index);
			}
			for (int32 i = 0; i < list.CountItems(); i++) {
				BPrivate::DecorInfo* decor = list.ItemAt(i);
				printf("decorator: %s%s (%s)\n", decor->Name().String(),
					current != NULL && current->Path() == decor->Path()
						? " [current]" : "", decor->Path().String());
			}
		}
		return 0;
	}

	int _Soft(const char* secondsArg)
	{
		fWindowSeconds = secondsArg != NULL ? atoi(secondsArg) : 120;
		if (fWindowSeconds <= 0)
			fWindowSeconds = 120;
		uint32 flags = B_QUIT_ON_WINDOW_CLOSE | B_ASYNCHRONOUS_CONTROLS;
		int result = 0;

		// Board 4: the outer edge of a window at (60, 58) and (700, 148),
		// 560 x (46 + 330 - 14) and 500 x (46 + 300 - 14); the content is
		// inside the 1 px line, under the 32 px of the tab.
		BWindow* glass = new BWindow(BRect(701, 181, 1198, 478), "Sign in",
			B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL, flags);
		BView* panel = new BView(glass->Bounds(), "panel", B_FOLLOW_ALL,
			B_WILL_DRAW);
		panel->SetViewColor(232, 238, 247);
		glass->AddChild(panel);
		BStringView* label = new BStringView(BRect(40, 26, 440, 44),
			"label", "Password");
		panel->AddChild(label);
		BTextControl* field = new BTextControl(BRect(40, 50, 457, 80),
			"password", NULL, "", NULL);
		field->TextView()->HideTyping(true);
		panel->AddChild(field);
		BButton* button = new BButton(BRect(40, 96, 457, 130), "signin",
			"Sign in", NULL);
		panel->AddChild(button);
		BStringView* note = new BStringView(BRect(40, 150, 457, 168), "note",
			"The glass body is only for a program that asks for it.");
		note->SetAlignment(B_ALIGN_CENTER);
		panel->AddChild(note);
		glass->Show();
		if (_Check(set_window_glass(glass, true)) != 0)
			result = 1;
		if (glass->Lock()) {
			if (_Check(set_view_glass(panel, true)) != 0)
				result = 1;
			glass->Unlock();
		}

		BWindow* plain = new BWindow(BRect(61, 91, 618, 418), "StyledEdit",
			B_TITLED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL, flags);
		BRect textRect = plain->Bounds().InsetByCopy(20, 16);
		textRect.OffsetTo(20, 16);
		BTextView* text = new BTextView(plain->Bounds(), "text",
			textRect, B_FOLLOW_ALL, B_WILL_DRAW);
		text->SetViewColor(255, 255, 255);
		text->SetText("Same soul. Fresh pixels.\n\n"
			"The tab is a soft yellow card with large round corners. It sits"
			" behind the window, which overlaps its lower edge.\n\n"
			"Haiku's own close and zoom buttons: close on the left, zoom on"
			" the right of the tab. The window is resized by its edge.");
		text->MakeEditable(false);
		plain->AddChild(text);
		plain->Show();
		plain->Activate();

		printf("r5-effects-test: soft, %" B_PRId32 " s\n", fWindowSeconds);
		SetPulseRate(fWindowSeconds * 1000000LL);
		return result;
	}

	int _Corners(const char* secondsArg)
	{
		fWindowSeconds = secondsArg != NULL ? atoi(secondsArg) : 60;
		if (fWindowSeconds <= 0)
			fWindowSeconds = 60;
		(new CornersWindow(BRect(200, 160, 800, 560)))->Show();
		printf("r5-effects-test: corners, %" B_PRId32 " s\n",
			fWindowSeconds);
		SetPulseRate(fWindowSeconds * 1000000LL);
		return 0;
	}

	int _Tab(const char* secondsArg)
	{
		fWindowSeconds = secondsArg != NULL ? atoi(secondsArg) : 60;
		if (fWindowSeconds <= 0)
			fWindowSeconds = 60;
		(new TabWindow(BRect(200, 160, 800, 560)))->Show();
		printf("r5-effects-test: tab, %" B_PRId32 " s\n", fWindowSeconds);
		SetPulseRate(fWindowSeconds * 1000000LL);
		return 0;
	}

	int _RoundMove(const char* radiusArg, const char* secondsArg)
	{
		float radius = roundf(18.0f * be_plain_font->Size() / 12.0f);
		if (radiusArg != NULL)
			radius = atof(radiusArg);
		fWindowSeconds = secondsArg != NULL ? atoi(secondsArg) : 60;
		if (fWindowSeconds <= 0)
			fWindowSeconds = 60;
		BWindow* window = new MovingWindow(BRect(80, 200, 400, 420));
		window->AddChild(new EdgeView(window->Bounds()));
		window->Show();
		int result = _Check(set_window_corner_radius(window, radius));
		printf("r5-effects-test: round-move, radius %g, %" B_PRId32 " s\n",
			radius, fWindowSeconds);
		SetPulseRate(fWindowSeconds * 1000000LL);
		return result;
	}

	int _Round(const char* radiusArg, const char* secondsArg)
	{
		float radius = roundf(18.0f * be_plain_font->Size() / 12.0f);
		if (radiusArg != NULL)
			radius = atof(radiusArg);
		fWindowSeconds = secondsArg != NULL ? atoi(secondsArg) : 60;
		if (fWindowSeconds <= 0)
			fWindowSeconds = 60;
		uint32 flags = B_QUIT_ON_WINDOW_CLOSE | B_ASYNCHRONOUS_CONTROLS;
		int result = 0;

		BWindow* edges = new BWindow(BRect(80, 100, 460, 380), "Round edges",
			B_BORDERED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL, flags);
		edges->AddChild(new EdgeView(edges->Bounds()));
		edges->Show();
		if (_Check(set_window_corner_radius(edges, radius)) != 0)
			result = 1;

		BWindow* text = new BWindow(BRect(520, 100, 900, 380), "Round text",
			B_BORDERED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL, flags);
		BRect inner = text->Bounds();
		inner.right -= B_V_SCROLL_BAR_WIDTH;
		inner.bottom -= B_H_SCROLL_BAR_HEIGHT;
		BRect textRect = inner.OffsetToCopy(B_ORIGIN);
		textRect.InsetBy(4, 4);
		BTextView* textView = new BTextView(inner, "text", textRect,
			B_FOLLOW_ALL, B_WILL_DRAW);
		BString lines;
		for (int32 i = 1; i <= 60; i++) {
			lines << "Line " << i << ": the corners of this window are"
				" round, and so is its content.\n";
		}
		textView->SetText(lines.String());
		textView->SetWordWrap(false);
		text->AddChild(new BScrollView("scroll", textView, B_FOLLOW_ALL, 0,
			true, true, B_NO_BORDER));
		text->Show();
		if (_Check(set_window_corner_radius(text, radius)) != 0)
			result = 1;

		BWindow* glass = new BWindow(BRect(300, 300, 680, 560), "Round glass",
			B_BORDERED_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL, flags);
		TextView* glassView = new TextView(glass->Bounds(), true, false);
		glass->AddChild(glassView);
		glass->Show();
		if (_Check(set_window_glass(glass, true)) != 0)
			result = 1;
		if (glass->Lock()) {
			if (_Check(set_view_glass(glassView, true)) != 0)
				result = 1;
			glass->Unlock();
		}
		if (_Check(set_window_corner_radius(glass, radius)) != 0)
			result = 1;

		printf("r5-effects-test: round, radius %g, %" B_PRId32 " s\n", radius,
			fWindowSeconds);
		SetPulseRate(fWindowSeconds * 1000000LL);
		return result;
	}

	int _Zoom(bool autoHide)
	{
		// Deskbar styles (docs/design/DESKBAR-STYLES.md): BWindow::Zoom()
		// as a program calls it, with Deskbar's frame and place as BDeskbar
		// answers them; the caller holds Shift for the Shift test
		BDeskbar deskbar;
		bool wasAutoHide = deskbar.IsAutoHide();
		if (autoHide && !wasAutoHide) {
			deskbar.SetAutoHide(true);
			snooze(1500000);
		}
		BWindow* window = new BWindow(BRect(200, 200, 500, 400), "Zoom",
			B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS);
		window->Show();
		snooze(500000);
		BRect zoomed;
		if (window->Lock()) {
			window->Zoom();
			zoomed = window->Frame();
			window->Unlock();
		}
		bool expanded = false;
		deskbar_location location = deskbar.Location(&expanded);
		BRect frame = deskbar.Frame();
		BRect area;
		r5_screen_work_area(B_MAIN_SCREEN_ID, &area);
		printf("window %.0f %.0f %.0f %.0f deskbar %.0f %.0f %.0f %.0f "
			"location %d expanded %d shift %d autohide %d "
			"area %.0f %.0f %.0f %.0f\n", zoomed.left,
			zoomed.top, zoomed.right, zoomed.bottom, frame.left, frame.top,
			frame.right, frame.bottom, (int)location, expanded ? 1 : 0,
			(modifiers() & B_SHIFT_KEY) != 0 ? 1 : 0,
			deskbar.IsAutoHide() ? 1 : 0, area.left, area.top, area.right,
			area.bottom);
		snooze(1500000);
		if (window->Lock())
			window->Quit();
		if (autoHide && !wasAutoHide)
			deskbar.SetAutoHide(false);
		return 0;
	}

	int _DeskbarAdd(const char* path)
	{
		// a tray item of another program, as BDeskbar adds one
		BEntry entry(path);
		entry_ref ref;
		status_t status = entry.GetRef(&ref);
		int32 id = -1;
		if (status == B_OK)
			status = BDeskbar().AddItem(&ref, &id);
		printf("deskbar-add %s: %s, id %" B_PRId32 "\n", path,
			strerror(status), id);
		return status == B_OK ? 0 : 1;
	}

	int _Theme(const char* name, const char* mode)
	{
		// Themes (docs/design/THEMING.md): list them, show the one in use,
		// or apply one, as the Theme page of Settings does
		if (strcmp(name, "list") == 0) {
			for (int32 i = 0; i < count_themes(); i++) {
				theme_info info;
				if (get_theme_at(i, &info) == B_OK)
					printf("%s\n", info.name);
			}
			return 0;
		}
		theme_info info;
		if (strcmp(name, "get") == 0) {
			if (get_theme(&info) != B_OK)
				return 1;
			printf("name \"%s\" base \"%s\" windows \"%s\" controls \"%s\" "
				"scrollbars %s arrows %s deskbar %d/%d rounded %d floating %d "
				"mode %s width %d bar %d panel #%02x%02x%02x\n", info.name,
				info.base,
				info.decorator, info.control_look,
				info.modern_scroll_bars ? "modern" : "haiku",
				info.double_arrows ? "double" : "single",
				(int)info.deskbar_style, (int)info.deskbar_layout,
				info.deskbar_rounded ? 1 : 0, info.deskbar_floating ? 1 : 0,
				info.mode == B_THEME_DARK ? "dark" : "light",
				static_cast<int>(info.scroll_bar_width),
				static_cast<int>(be_control_look->GetScrollBarWidth(
					B_VERTICAL)),
				ui_color(B_PANEL_BACKGROUND_COLOR).red,
				ui_color(B_PANEL_BACKGROUND_COLOR).green,
				ui_color(B_PANEL_BACKGROUND_COLOR).blue);
			return 0;
		}
		if (strcmp(name, "width") == 0 && mode != NULL) {
			// the scroll bar width of the theme in use (0: Haiku's)
			if (get_theme(&info) != B_OK)
				return 1;
			info.scroll_bar_width = atoi(mode);
			return _Check(set_theme(&info, B_THEME_SCROLL_BARS));
		}
		if (strcmp(name, "mode") == 0 && mode != NULL) {
			if (get_theme(&info) != B_OK)
				return 1;
			info.mode = strcmp(mode, "dark") == 0 ? B_THEME_DARK
				: B_THEME_LIGHT;
			return _Check(set_theme(&info, B_THEME_COLORS));
		}
		if (find_theme(name, &info) != B_OK) {
			fprintf(stderr, "r5-effects-test: no theme \"%s\"\n", name);
			return 1;
		}
		uint32 parts = info.parts;
		if (mode != NULL) {
			info.mode = strcmp(mode, "dark") == 0 ? B_THEME_DARK
				: B_THEME_LIGHT;
			parts |= B_THEME_COLORS;
		}
		return _Check(set_theme(&info, parts));
	}

	int _Controls(const char* secondsArg)
	{
		// every control the R5 Modern look draws, in one window, for the
		// screenshots next to the mockup (docs/design/THEMING.md)
		fWindowSeconds = secondsArg != NULL ? atoi(secondsArg) : 60;
		if (fWindowSeconds <= 0)
			fWindowSeconds = 60;

		BWindow* window = new BWindow(BRect(60, 70, 700, 560), "Controls",
			B_TITLED_WINDOW, B_QUIT_ON_WINDOW_CLOSE | B_ASYNCHRONOUS_CONTROLS
				| B_AUTO_UPDATE_SIZE_LIMITS);

		BMenuBar* bar = new BMenuBar("menu bar");
		BMenu* file = new BMenu("File");
		file->AddItem(new BMenuItem("New", NULL, 'N'));
		file->AddItem(new BMenuItem("Open" B_UTF8_ELLIPSIS, NULL, 'O'));
		file->AddSeparatorItem();
		file->AddItem(new BMenuItem("Quit", new BMessage(B_QUIT_REQUESTED),
			'Q'));
		bar->AddItem(file);
		bar->AddItem(new BMenu("Edit"));
		bar->AddItem(new BMenu("View"));

		BButton* save = new BButton("Save", NULL);
		BButton* cancel = new BButton("Cancel", NULL);
		BButton* off = new BButton("Disabled", NULL);
		off->SetEnabled(false);
		BTextControl* name = new BTextControl("Name", "Evening", NULL);
		BTextControl* empty = new BTextControl("Place", "", NULL);
		BPopUpMenu* sizes = new BPopUpMenu("sizes");
		sizes->AddItem(new BMenuItem("Balanced", NULL));
		sizes->AddItem(new BMenuItem("Quiet", NULL));
		sizes->ItemAt(0)->SetMarked(true);
		BMenuField* menu = new BMenuField("Strength", sizes);
		BCheckBox* checkOn = new BCheckBox("Rounded");
		checkOn->SetValue(B_CONTROL_ON);
		BCheckBox* checkOff = new BCheckBox("Animations");
		BCheckBox* checkPartly = new BCheckBox("Some");
		checkPartly->SetValue(B_CONTROL_PARTIALLY_ON);
		BRadioButton* radioOn = new BRadioButton("Light", NULL);
		radioOn->SetValue(B_CONTROL_ON);
		BRadioButton* radioOff = new BRadioButton("Dark", NULL);
		BSlider* slider = new BSlider("slider", "Volume", NULL, 0, 100,
			B_HORIZONTAL);
		slider->SetValue(60);
		BStatusBar* status = new BStatusBar("status", "Copying");
		status->SetMaxValue(100);
		status->Update(45);

		BListView* list = new BListView("list");
		const char* items[] = { "Tracker", "Settings", "StyledEdit",
			"Terminal", "WebPositive", "Mail", "People", "Icon-O-Matic",
			"MediaPlayer", "ShowImage", "Pe", "Debugger" };
		for (uint32 i = 0; i < sizeof(items) / sizeof(items[0]); i++)
			list->AddItem(new BStringItem(items[i]));
		list->Select(1);
		BScrollView* listScroll = new BScrollView("list scroll", list, 0,
			false, true);

		BTabView* tabs = new BTabView("tabs");
		BView* page = new BView("Controls", 0);
		page->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		BLayoutBuilder::Group<>(page, B_HORIZONTAL, B_USE_DEFAULT_SPACING)
			.SetInsets(B_USE_DEFAULT_SPACING)
			.AddGroup(B_VERTICAL, B_USE_SMALL_SPACING)
				.AddGroup(B_HORIZONTAL)
					.Add(save)
					.Add(cancel)
					.Add(off)
				.End()
				.Add(name)
				.Add(empty)
				.Add(menu)
				.AddGroup(B_HORIZONTAL)
					.Add(checkOn)
					.Add(checkOff)
					.Add(checkPartly)
				.End()
				.AddGroup(B_HORIZONTAL)
					.Add(radioOn)
					.Add(radioOff)
				.End()
				.Add(slider)
				.Add(status)
				.AddGlue()
			.End()
			.Add(listScroll);
		tabs->AddTab(page);
		BView* second = new BView("Text", 0);
		second->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		tabs->AddTab(second);
		BView* third = new BView("More", 0);
		third->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		tabs->AddTab(third);

		BLayoutBuilder::Group<>(window, B_VERTICAL, 0)
			.Add(bar)
			.AddGroup(B_VERTICAL)
				.SetInsets(B_USE_WINDOW_SPACING)
				.Add(tabs)
			.End();
		window->SetDefaultButton(save);
		window->Show();
		if (window->Lock()) {
			name->MakeFocus(true);
			window->Unlock();
		}

		printf("r5-effects-test: controls, %" B_PRId32 " s\n", fWindowSeconds);
		SetPulseRate(fWindowSeconds * 1000000LL);
		return 0;
	}

	virtual void Pulse()
	{
		PostMessage(B_QUIT_REQUESTED);
	}

	int _Check(status_t status)
	{
		if (status != B_OK) {
			fprintf(stderr, "r5-effects-test: %s\n", strerror(status));
			return 1;
		}
		return 0;
	}

	int _Usage()
	{
		fprintf(stderr, "usage: r5-effects-test get\n"
			"       r5-effects-test shadow|frosted|animations on|off\n"
			"       r5-effects-test strength quiet|balanced|glassy\n"
			"       r5-effects-test workspace <index>\n"
			"       r5-effects-test glass|plain|full|tick|slide [seconds]\n"
			"       r5-effects-test screens-off [seconds]\n"
			"       r5-effects-test round [radius] [seconds]\n"
			"       r5-effects-test corners [seconds]\n"
			"       r5-effects-test tab [seconds]\n"
			"       r5-effects-test round-move [radius] [seconds]\n"
			"       r5-effects-test zoom [autohide]\n"
			"       r5-effects-test deskbar-add <path>\n"
			"       r5-effects-test decorator list|<name>\n"
			"       r5-effects-test soft [seconds]\n"
			"       r5-effects-test theme list|get|mode light|dark|width <n>\n"
			"       r5-effects-test theme <name> [light|dark]\n"
			"       r5-effects-test controls [seconds]\n");
		return 2;
	}

	int		fArgc;
	char**	fArgv;
	int		fResult;
	int32	fWindowSeconds;
};


int
main(int argc, char** argv)
{
	TestApp app(argc, argv);
	app.Run();
	return app.Result();
}
