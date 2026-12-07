/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small views of the R5 installer panel (docs/design/INSTALLER.md and
 * docs/design/installer-mockup): the header with the wave pebble, the step
 * line, the pulsing pebble, the list on "Check and install" and the bar
 * while files are copied. Sizes are the mockup's pixels at a 12 point
 * font, scaled with the font.
 */
#ifndef INSTALL_VIEWS_H
#define INSTALL_VIEWS_H


#include <ObjectList.h>
#include <String.h>
#include <View.h>


class BBitmap;
class BMessageRunner;


// One mockup pixel at the current font size (12 points is 1).
float		install_px(float mockupPixels);
// The gray of the small texts (#64748b in the mockup) and the darker gray
// of the summaries (#475569), mixed from the panel colours.
rgb_color	install_soft_text();
rgb_color	install_mid_text();
// A font of the mockup's size; "bold" also stands for weights 600 and 800.
BFont		install_font(float mockupSize, bool bold);
// The wave pebble at the given side, or NULL.
BBitmap*	install_pebble(float side);
// A Haiku system icon ("dialog-error", "dialog-information") at the given
// side, or NULL.
BBitmap*	install_system_icon(const char* name, float side);


// The white card of the mockup (".card"): the document colour with the
// border BChoiceCard uses, square in the R5 look. Holds a group layout.
class InstallCard : public BView {
public:
								InstallCard(const char* name,
									float padX, float padY);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
};


// Paragraphs of wrapped text with the mockup's line height (1.55) and a
// gap between paragraphs, for "Before you install".
class InstallParagraphs : public BView {
public:
								InstallParagraphs(const char* name);

			void				AddParagraph(const char* text);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();

private:
			BObjectList<BString, true> fParagraphs;
};


// Wave pebble, the gray subtitle and the screen title.
class InstallHeader : public BView {
public:
								InstallHeader();
	virtual						~InstallHeader();

			void				SetTitle(const char* title);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			void				_UpdatePebble();

			BBitmap*			fPebble;
			BString				fTitle;
};


// "1 How › 2 Disk › 3 Account › 4 Check › 5 Install". The steps before
// the current one are darker, the current one is bold.
class InstallStepLine : public BView {
public:
								InstallStepLine();

			void				SetCurrent(int32 index);

	virtual	void				Draw(BRect updateRect);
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

			BBitmap*			fPebble;
			BMessageRunner*		fRunner;
			bigtime_t			fStart;
			bool				fRunning;
			uint8				fAlpha;
};


// The bar while installing, with "2.1 GB of 3.6 GB copied" at the left
// and the time left at the right under it.
class InstallProgress : public BView {
public:
								InstallProgress();

			void				SetProgress(off_t done, off_t total,
									bigtime_t elapsed);
			void				SetText(const char* left, const char* right);

	virtual	void				Draw(BRect updateRect);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			float				fFraction;
			BString				fLeft;
			BString				fRight;
};


// The white list on "Check and install": a key, a value and an optional
// "Change" link per row. A click on "Change" sends the row's message.
class InstallOverviewList : public BView {
public:
								InstallOverviewList();
	virtual						~InstallOverviewList();

			void				MakeEmpty();
			void				AddRow(const char* key, const char* value,
									BMessage* change);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			struct Row;

			float				_RowHeight() const;
			BRect				_ChangeRect(int32 index) const;

			BObjectList<Row, true> fRows;
};


#endif	// INSTALL_VIEWS_H
