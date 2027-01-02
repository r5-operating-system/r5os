/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */
#ifndef STORE_VIEWS_H
#define STORE_VIEWS_H


#include <AccentButton.h>
#include <Card.h>
#include <Font.h>
#include <String.h>
#include <Themes.h>
#include <View.h>

#include <vector>


class BBitmap;
class BMessageRunner;
class BStringView;
class BView;


// The store's look, from docs/design/appsolutely/sources-mockup.html: the
// mockup's pixels at 12 points.
extern const rgb_color kStoreR5Gold;
	// the dot of the faint "Made for R5"

float store_unit();
	// 1 at 12 points
BFont store_font(float pixels, bool bold);
	// the plain or bold font at the mockup's size
BBitmap* store_copy_bitmap(const BBitmap* bitmap);
	// a copy the caller owns; NULL when there is none or it fails
void store_empty_group(BView* group);
	// removes and deletes the views and the spacers of the group
BString store_capitals(const char* text);
	// the text in capitals, also outside ASCII ("Catégorie"), which
	// BString::ToUpper() leaves small
float store_pill_radius(float height);
	// the corner of a label or a dot of that height, round in every theme
BBitmap* store_copy_part(const BBitmap* bitmap, BRect part);
	// a copy of whole pixels inside the bitmap; NULL when that fails
void store_draw_cover(BView* view, const BBitmap* picture, BRect part,
	BRect frame);
	// fills the frame with \a part of the picture, in its pixels, keeping
	// the shape, cut from the top (object-fit: cover, object-position: top)
float store_faint_label_width(const char* text);
void store_draw_faint_label(BView* view, const char* text, BPoint where,
	rgb_color face);
	// the faint "Made for R5" of cards and lists (L23): a gold dot and gray
	// text; \a where is the left end of the baseline
BView* store_section_title(const char* text, BMessage* seeAll = NULL,
	BLooper* target = NULL);
	// a heading of a page (14, heavy) with "See all" at the right when
	// \a seeAll is set: HaikuDepot's LinkView, named "see all", which
	// sends it to \a target (the window; SetTarget() later otherwise)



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
	every few seconds, with dots to pick one at the lower left. The text at
	the left (a kicker, the name, one line, Get and the faint "Made for
	R5"), the piece of the screenshot at the right (1 : 1.25) with a shadow,
	250 high, and behind both the colours of that piece, turned and blurred
	(L28, StoreBackdrop.h). Get installs
	the app, Open opens one that is installed; a click elsewhere opens its
	page (MSG_STORE_SHOW_APP to the window). The turn fades in while the
	window effects show (a GPU); without them it swaps.
*/
class StoreBanner : public BAppearanceKit::BCard {
public:
								StoreBanner(const char* name);
	virtual						~StoreBanner();

			void				MakeEmpty();
			void				AddApp(const char* packageName,
									const char* kicker, const char* title,
									const char* summary, bool madeForR5,
									bool installed, bool canOpen,
									bool canInstall);
			void				SetPicture(const char* packageName,
									const BBitmap* picture, BRect part,
									bool whole);
				// copies \a part of the screenshot, in its pixels; \a whole
				// shows all of it, otherwise it fills the place from its
				// top
			int32				CountApps() const;
			const char*			PackageNameAt(int32 index) const;
			void				RemoveApp(const char* packageName);

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				DoLayout();
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
	struct App {
		BString		name;
		BString		kicker;
		BString		title;
		BString		summary;
		bool		madeForR5;
		bool		installed;
		bool		canOpen;
		bool		canInstall;
		BBitmap*	picture;
		bool		whole;
		BBitmap*	backdrop;
		rgb_color	backdropFace;
			// the face the backdrop was made for; another theme makes it
			// again
	};

			void				_Show(int32 index);
			void				_StartTurning();
			BRect				_DotFrame(int32 index) const;
			BRect				_PictureFrame() const;
			void				_DrawBackdrop(App& app, rgb_color face);
			void				_DrawPicture(const App& app);
			BRect				_TextFrame() const;
			float				_TextTop(const App& app,
									std::vector<BString>& lines) const;
			void				_PlaceButton();
			void				_MoveButton();

			std::vector<App>	fApps;
			BAppearanceKit::BAccentButton*
								fGetButton;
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
			// A screenshot: fills the view from the top (cover), in a thin
			// line, its corners from the theme (the mockup's .big2, .strip)
			void				SetCover(bool cover);
			// The chosen thumbnail: a 2 pixel accent line; the others faint
			void				SetMarked(bool marked);
			// With SetCover(): the whole picture, scaled to fit and centred
			// on the faint fill, not cut (the large screenshot)
			void				SetFit(bool fit);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	BSize				MinSize();

private:
			BBitmap*			fPicture;
			BString				fEmptyText;
			BMessage*			fMessage;
			BHandler*			fTarget;
			bool				fCover;
			bool				fMarked;
			bool				fFit;
};


#endif // STORE_VIEWS_H
