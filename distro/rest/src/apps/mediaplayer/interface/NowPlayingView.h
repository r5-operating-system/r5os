/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What plays, for a file without a film: the cover, or the icon of the file
 * type, with the title and a second line beside it.
 */
#ifndef NOW_PLAYING_VIEW_H
#define NOW_PLAYING_VIEW_H


#include <String.h>
#include <View.h>


class NowPlayingView : public BView {
public:
								NowPlayingView();
	virtual						~NowPlayingView();

	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

			// Every song gets a new title; the cover before it goes. path
			// can be NULL (a stream).
			void				SetTo(const char* title, const char* line,
									const char* path);
			// Takes the picture over.
			void				SetCover(BBitmap* cover);
			// In place of the second line; an empty one brings that back.
			void				SetNote(const char* note);
			// While nothing is open.
			void				SetMessage(const char* message);

	static	float				Height();

private:
			void				_MakePicture();

			BString				fTitle;
			BString				fLine;
			BString				fNote;
			BString				fPath;
			BBitmap*			fCover;
			BBitmap*			fPicture;
				// at the size it is shown
};


// The cover at the size it is shown, with the corners of a card in the theme.
// The caller deletes it.
BBitmap* make_cover_picture(const BBitmap* cover, float side);


#endif	// NOW_PLAYING_VIEW_H
