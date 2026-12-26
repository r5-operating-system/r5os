/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The top of the window, beside the time (ScoreView of R5's games): the
 * mines that have no flag yet, and the face that starts a new game.
 */
#ifndef TOP_VIEWS_H
#define TOP_VIEWS_H


#include <ToolButton.h>
#include <View.h>

#include "TileSet.h"


class MinesView : public BView {
public:
								MinesView();

			void				SetCount(int32 count);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			BFont				_Font() const;

			int32				fCount;
};


class FaceButton : public BAppearanceKit::BToolButton {
public:
								FaceButton(const TileSet& tiles,
									BMessage* message);
	virtual						~FaceButton();

			void				SetFace(Face face);
			// Other pictures.
			void				TilesChanged();

	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			const TileSet&		fTiles;
			Face				fFace;
			BBitmap*			fPicture;
};


#endif	// TOP_VIEWS_H
