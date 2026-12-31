/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a player window shows for "Play on" (docs/design/CHROMECAST.md): the
 * button beside the controls, the picture where the film was, and the red
 * note when the TV stops.
 */
#ifndef PLAY_ON_H
#define PLAY_ON_H


#include <Button.h>
#include <GroupView.h>
#include <String.h>


namespace BAppearanceKit {
	class BAccentButton;
	class BNote;
}


class PlayOnButton : public BButton {
public:
								PlayOnButton(BMessage* message);

	virtual	void				Draw(BRect updateRect);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

			// The TV plays: the button is blue.
			void				SetPlaysElsewhere(bool elsewhere);
			// Full screen has larger controls.
			void				SetScale(float scale);

private:
			bool				fPlaysElsewhere;
			float				fScale;
};


/*!	Lies over the film area while the film plays somewhere else. */
class PlayOnView : public BView {
public:
								PlayOnView(BRect frame);

	virtual	void				Draw(BRect updateRect);

			void				SetText(const char* headline,
									const char* title);

private:
			BString				fHeadline;
			BString				fTitle;
};


/*!	The red note with two answers. The second one is the main one. */
class PlayOnNote : public BGroupView {
public:
								PlayOnNote();

			void				SetTo(const char* text, const char* first,
									uint32 firstWhat, const char* second,
									uint32 secondWhat);
			float				HeightFor(float width);

private:
			BAppearanceKit::BNote* fNote;
			BButton*			fFirst;
			BAppearanceKit::BAccentButton* fSecond;
};


#endif	// PLAY_ON_H
