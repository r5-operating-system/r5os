/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small views of the R5 installer panel (docs/design/INSTALLER.md and
 * docs/design/installer-mockup): the header with the wave pebble, the step
 * line, the pulsing pebble, and labels and text that follow the theme.
 * The bar while files are copied is Haiku's BStatusBar and the list on
 * "Check and install" is a BGridLayout (InstallWindow.cpp). Sizes are the
 * mockup's pixels at a 12 point font, scaled with the font.
 */
#ifndef INSTALL_VIEWS_H
#define INSTALL_VIEWS_H


#include <Card.h>
#include <Control.h>
#include <GroupView.h>
#include <R5IconView.h>
#include <StatusBar.h>
#include <String.h>
#include <StringView.h>
#include <TextView.h>
#include <View.h>
#include <Window.h>


class BBitmap;
class BButton;
class BCheckBox;
class BMessageRunner;


// One mockup pixel at the current font size (12 points is 1).
float		install_px(float mockupPixels);
// The gray of the small texts (#64748b in the mockup), mixed from the
// panel colours.
rgb_color	install_soft_text();
// A font of the mockup's size; "bold" also stands for weights 600 and 800.
BFont		install_font(float mockupSize, bool bold);
// The wave pebble at the given side, or NULL.
BBitmap*	install_pebble(float side);
// A Haiku system icon ("dialog-error", "dialog-information") at the given
// side, or NULL.
BBitmap*	install_system_icon(const char* name, float side);
// A button of the bottom row: the mockup's 13 point font, 32 pixels high;
// bold on an accent button (.btn.accent and .btn.red, font-weight 700).
void		install_footer_button(BButton* button);

// The panel window of the installer and of the welcome screen (owner, 7 Dec
// 2026): a real titled window, so the R5 decorator draws its yellow tab
// with this title, the product name, which is not translated.
static const char* const kInstallPanelTitle = "R5 Operating System";
// Full screen: no buttons on the tab, and the panel cannot be moved,
// resized, zoomed or minimised (also not by a double click on the tab).
// The flags are the window's own other flags.
uint32		install_window_flags(uint32 flags);
// Places the panel with its tab and border in the middle of the screen,
// the same in both programs, so the hand-over from the welcome screen to
// the installer does not jump. The content keeps its 800 by 580.
void		install_place_panel(BWindow* window);
// True when the installer runs from the welcome screen of the installation
// media (root, r5_is_live_medium(), and no Tracker): then it is
// full screen, with the wallpaper behind the glass panel and Deskbar's
// installer pill (docs/design/INSTALLER.md, step 2).
bool		install_full_screen();
// The drawing mode for text on the panel: on glass a letter's antialiased
// edge keeps its coverage (B_OP_ALPHA, B_PIXEL_ALPHA, B_ALPHA_COMPOSITE),
// as Deskbar's text on glass; otherwise B_OP_COPY, as before.
void		install_text_mode(BView* view);
// "About 4 minutes left" for a copy of "parts" copies (the "part"th, from
// 0) that has done "done" of "total" bytes in "elapsed": empty in the first
// seconds, whole minutes through BDurationFormat. The installer and
// Recovery's erase show it at the right above the bar (n5r). Added 8 Dec
// 2026.
BString		install_time_left(off_t done, off_t total, bigtime_t elapsed,
				int32 part, int32 parts);


// The white card of the mockup (".card"): libr5ui's BCard
// (B_CARD_DOCUMENT) with a vertical group layout, its insets in mockup
// pixels at 12 points.
BAppearanceKit::BCard*	install_card(const char* name, float padX,
							float padY);


// A label (Haiku's BStringView) in the mockup's font. Its colour is the
// text colour mixed into the view colour by \a amount (255 is the full
// text colour). It follows a change of theme or font size.
class InstallLabel : public BStringView {
public:
								InstallLabel(const char* name,
									const char* text, float mockupSize,
									bool bold, uint8 amount);

			void				SetAmount(uint8 amount);
			// A colour of its own instead of the mixed text colour, as the
			// amber "RECOVERY MODE" of the recovery app (INSTALLER.md,
			// section 16). Added 8 Dec 2026.
			void				SetFixedColor(rgb_color color);

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Apply();

			float				fSize;
			bool				fBold;
			uint8				fAmount;
			bool				fHasFixedColor;
			rgb_color			fFixedColor;
};


// A link (mockup .linkish and .chg): bold text in the link colour, no
// underline, which sends its message on a click, Space or Enter. A control,
// so Tab reaches it and it can be gray; keyboard focus underlines it. Made
// as Settings' LinkControl (NetworkPage.h), with the installer's font.
// Added 8 Dec 2026.
class InstallLink : public BControl {
public:
								InstallLink(const char* name,
									const char* label, BMessage* message,
									float mockupSize);

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				GetPreferredSize(float* width,
									float* height);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			float				fSize;
};


// Wrapped text that cannot be edited (Haiku's BTextView) in the mockup's
// font, coloured as InstallLabel. Paragraphs are separated by an empty
// line. With SetToggle() a click on the text ticks the check box, so a
// long consent sentence can wrap beside an unlabeled BCheckBox.
class InstallText : public BTextView {
public:
								InstallText(const char* name,
									const char* text, float mockupSize,
									bool bold, uint8 amount);

			void				SetToggle(BCheckBox* checkBox);
			// Replaces the text and gives it the view's font and colour
			// again (BTextView::SetText() alone would not).
			void				SetLabelText(const char* text);
			// The height of "lines" lines in the view's font, for a hint
			// that must not change the layout when its text changes.
			float				LinesHeight(int32 lines) const;

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);

private:
			void				_AdoptColors();
			void				_Apply();

			float				fSize;
			bool				fBold;
			uint8				fAmount;
			BCheckBox*			fToggle;
			// Straight on the glass panel, with no view between that draws
			// a face of its own: Draw() first puts the glass back.
			bool				fClearsGlass;
			rgb_color			fGlassColor;
};


// Wave pebble, the gray subtitle and the screen title: a BIconView and two
// InstallLabels in a group layout, sized from the font.
class InstallHeader : public BGroupView {
public:
								InstallHeader();

			void				SetTitle(const char* title);
			// The small line above the title; the installer's own is
			// "Install R5 Operating System", the welcome screen's
			// "R5 Operating System".
			void				SetSubtitle(const char* subtitle);
			// The recovery app's amber subtitle (InstallLabel's
			// SetFixedColor()). Added 8 Dec 2026.
			void				SetSubtitleColor(rgb_color color);

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_UpdateSizes();

			BAppearanceKit::BIconView*	fPebble;
			InstallLabel*		fSubtitle;
			InstallLabel*		fTitle;
			BGroupLayout*		fText;
};


// "1 How › 2 Disk › 3 Account › 4 Check › 5 Install". The steps before
// the current one are darker, the current one is bold.
class InstallStepLine : public BView {
public:
								InstallStepLine();

			void				SetCurrent(int32 index);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			int32				fCurrent;
};


// The backdrop of the full-screen installer: the R5 wallpaper on every
// screen, filled as the Wallpaper page's Fill does (the picture scaled to
// cover the screen, its middle shown). Without the picture, the desktop
// colour. It is a desktop window, as Tracker's desktop is
// (kDesktopWindowFeel): app_server keeps it behind every other window,
// also after a click on it, and it never takes the focus. Like Tracker's
// desktop it covers every screen from the top left of the desktop, where
// app_server keeps a desktop window. With a view function, each screen
// shows the view that function makes for that screen's frame instead of the
// wallpaper (the Recovery app's dark backdrop).
typedef BView* (*install_backdrop_view_func)(BRect frame);

class InstallBackdrop : public BWindow {
public:
								InstallBackdrop(
									install_backdrop_view_func viewFunc
										= NULL);

	virtual	void				ScreenChanged(BRect frame,
									color_space space);

private:
			void				_Layout();

			install_backdrop_view_func fViewFunc;
};


// The panel's own view, under every other view of the installer window.
// Full screen it draws the panel's 1 pixel edge (mockup .panel): white at
// three quarters on glass, the control border colour on the plain panel.
// On glass the panel is a glass view, and the views on it that only hold
// other views or draw text get a transparent background, as CPU Info does,
// so the blur shows through; controls, cards, fields and notes keep their
// own faces.
// While an alert is open over it the panel is dimmed (mockup .scrim,
// rgba(15, 23, 42, .18)): send it kMsgInstallPanelDim with the bool
// "dimmed", so the alert's thread does not lock the panel's window. The
// message with "dimmed" false also activates the panel's window again.
const uint32 kMsgInstallPanelDim = 'r5PD';

class InstallPanelView : public BGroupView {
public:
								InstallPanelView();

	virtual	void				AttachedToWindow();
	virtual	void				AllAttached();
	virtual	void				Draw(BRect updateRect);
	virtual	void				DrawAfterChildren(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

			void				SetDimmed(bool dimmed);

private:
			bool				fDimmed;
};


// The large wave pebble while installing. It pulses from fully visible to
// 55 % and back, a cosine of 1.6 s, as the start splash does; only while
// the compositor shows the window effects and animations are on. In Safe
// mode it stands still (docs/design/INSTALLER.md, section 11).
class InstallPulse : public BView {
public:
								InstallPulse();
	virtual						~InstallPulse();

			void				SetRunning(bool running);

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();

private:
			void				_Restart();
			void				_UpdatePebble();
			void				_Fade();

			BBitmap*			fPebble;
			BBitmap*			fFaded;
			BMessageRunner*		fRunner;
			bigtime_t			fStart;
			bool				fRunning;
			uint8				fAlpha;
};


// Haiku's BStatusBar for the bar while R5 is installed. Haiku's Draw()
// fills everything around the bar, the text row too, with the low colour:
// on the glass panel that was a lighter band behind "Installing operating
// system" (owner, 8 Dec 2026). On glass this view lets Haiku draw only the
// bar, and draws the two texts itself on the glass, as InstallLabel does.
// Off the glass it is Haiku's BStatusBar.
class InstallProgress : public BStatusBar {
public:
								InstallProgress(const char* name);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
};


// The gray small text (#64748b in the mockup).
BStringView*	install_small_text(const char* name, const char* text);
// The label beside a field on the account and location screens.
BStringView*	install_form_label(const char* text);


#endif	// INSTALL_VIEWS_H
