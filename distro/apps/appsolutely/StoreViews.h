/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef STORE_VIEWS_H
#define STORE_VIEWS_H


#include <AccentButton.h>
#include <Card.h>
#include <String.h>
#include <View.h>

#include <vector>


class BBitmap;
class BMessageRunner;
class BView;


/*!	Shows or hides a view once: BView::Show() and Hide() count, and
	IsHidden() alone also answers true while the window is not shown yet.
*/
void set_view_shown(BView* view, bool shown);


/*!	The narrowest an app or category card gets, and how many of them fit
	side by side in a page of that width (one to four). The pages place
	their cards in that many columns, so the cards follow the window's
	width instead of making the window wider than the screen shows.
*/
float store_card_min_width();
int32 store_card_columns(float pageWidth);


/*!	The banner at the top of Discover (L3): three or four apps in turn,
	every few seconds, with dots to pick one. A click on the app opens its
	page (MSG_STORE_SHOW_APP to the window). The turn fades in while the
	window effects show (a GPU); without them it swaps.
*/
class StoreBanner : public BAppearanceKit::BCard {
public:
								StoreBanner(const char* name);
	virtual						~StoreBanner();

			void				MakeEmpty();
			void				AddApp(const char* packageName,
									const char* title, const char* summary,
									bool madeForR5, BBitmap* icon);
				// takes the icon
			void				SetPicture(const char* packageName,
									const BBitmap* picture);
				// copies the screenshot
			int32				CountApps() const;
			const char*			PackageNameAt(int32 index) const;

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
	struct App {
		BString		name;
		BString		title;
		BString		summary;
		bool		madeForR5;
		BBitmap*	icon;
		BBitmap*	picture;
	};

			void				_Show(int32 index);
			void				_StartTurning();
			BRect				_DotFrame(int32 index) const;
			BRect				_PictureFrame(const App& app) const;

			std::vector<App>	fApps;
			int32				fCurrent;
			float				fFade;
			BMessageRunner*		fTurnRunner;
			BMessageRunner*		fFadeRunner;
};


/*!	Install (L16): the accent button that fills as a progress bar while
	the app is downloaded, with the percentage. SetProgress(-1) shows the
	plain button again.
*/
class InstallButton : public BAppearanceKit::BAccentButton {
public:
								InstallButton(const char* name,
									const char* label, BMessage* message);

			void				SetProgress(float progress);
			float				Progress() const;

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	BSize				MinSize();

private:
			float				fProgress;
};


/*!	A small text that acts as a link ("Install other version…"). */
class LinkLabel : public BView {
public:
								LinkLabel(const char* name, const char* label,
									BMessage* message);
	virtual						~LinkLabel();

			void				SetLabel(const char* label);
			void				SetTarget(BHandler* target);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			BString				fLabel;
			BMessage*			fMessage;
			BHandler*			fTarget;
			bool				fHover;
};


/*!	A picture scaled to fit, or a quiet frame with a text when there is
	none yet (a screenshot that is still loading).
*/
class PictureView : public BView {
public:
								PictureView(const char* name);
	virtual						~PictureView();

			void				SetPicture(const BBitmap* picture);
				// copies it; NULL shows the text
			void				SetEmptyText(const char* text);
			void				SetMessage(BMessage* message);
			void				SetTarget(BHandler* target);
				// where the message goes; the window when none is set
			bool				HasPicture() const;

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	BSize				MinSize();

private:
			BBitmap*			fPicture;
			BString				fEmptyText;
			BMessage*			fMessage;
			BHandler*			fTarget;
};


#endif // STORE_VIEWS_H
