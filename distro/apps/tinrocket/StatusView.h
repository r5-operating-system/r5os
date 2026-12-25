/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the row over the picture: the score, the lives, the shots,
 * the ship parts and the keys of this level.
 */
#ifndef STATUS_VIEW_H
#define STATUS_VIEW_H


#include <String.h>
#include <View.h>


namespace TinRocket {
	struct Progress;
}


class StatusView : public BView {
public:
								StatusView();

			void				SetTo(const TinRocket::Progress& progress,
									uint32 keys);
			void				MakeEmpty();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			void				_SetText(const char* text, uint32 keys);
			float				_Height() const;

			BString				fText;
			uint32				fKeys;
};


#endif	// STATUS_VIEW_H
