/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The row over the picture: the score, the lives, the shots, the pogo
 * stick, the parts of the ship and the keys, with the pictures of the
 * person's own files.
 */
#ifndef REDROCKS_STATUS_VIEW_H
#define REDROCKS_STATUS_VIEW_H


#include <String.h>
#include <View.h>

#include <vector>

#include "GameData.h"
#include "Progress.h"


class StatusView : public BView {
public:
								StatusView(const GameData& data);

			// `keys` is NULL outside a level; `playing` false shows
			// nothing.
			void				SetGame(const Progress& game,
									const bool* keys, bool playing);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
	struct Item {
		const Picture*	picture;
		BString			text;
			// after the picture
		bool			faint;
			// a part that is not found yet
	};

			void				_MakeItems();
			float				_Width(int32 zoom, const BFont& font) const;
			int32				_Zoom() const;

			const GameData&		fData;
			Progress			fGame;
			bool				fKeys[kKeyCount];
			bool				fPlaying;
			std::vector<Item>	fItems;
};


#endif	// REDROCKS_STATUS_VIEW_H
