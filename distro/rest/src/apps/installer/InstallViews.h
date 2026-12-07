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
#include <GroupView.h>
#include <R5IconView.h>
#include <String.h>
#include <StringView.h>
#include <TextView.h>
#include <View.h>


class BBitmap;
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

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Apply();

			float				fSize;
			bool				fBold;
			uint8				fAmount;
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

	virtual	void				AttachedToWindow();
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
};


// Wave pebble, the gray subtitle and the screen title: a BIconView and two
// InstallLabels in a group layout, sized from the font.
class InstallHeader : public BGroupView {
public:
								InstallHeader();

			void				SetTitle(const char* title);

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


#endif	// INSTALL_VIEWS_H
