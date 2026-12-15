/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the pictures of the cards at the size they are shown. The
 * faces are the English pattern deck by Dmitry Fomin (Wikimedia Commons,
 * CC0 1.0), one atlas in the program's resources (cards.png, made by
 * scripts/generate-patience-cards.py); they are scaled down once per size
 * with an area average, so the lines stay clean, and drawn 1:1. The back
 * is R5's own (docs/design/PATIENCE.md, choice 2): R5 blue glass, thin
 * white wave lines, a white inner edge and the R5 wave pebble in the
 * middle, drawn with r5_pebble_bitmap() at the size it is shown.
 */
#ifndef PATIENCE_CARD_ART_H
#define PATIENCE_CARD_ART_H


#include <Rect.h>


class BBitmap;


class CardArt {
public:
								CardArt();
								~CardArt();

			// Reads the faces from the resources. B_OK, or the error;
			// without them a face is drawn as a plain card with its rank.
			status_t			Load();
			bool				HasFaces() const;

			// Makes the faces and the back for cards `width` pixels wide
			// (and one and a half times as high). Nothing happens when the
			// width did not change.
			void				SetWidth(float width);
			float				Width() const { return fWidth; }
			float				Height() const { return fHeight; }
			float				Radius() const;

			// The scaled faces, and where a card is on them.
			const BBitmap*		Faces() const { return fFaces; }
			BRect				FaceFrame(int32 card) const;
			const BBitmap*		Back() const { return fBack; }

private:
			void				_MakeFaces();
			void				_MakeBack();

			BBitmap*			fSource;
			BBitmap*			fFaces;
			BBitmap*			fBack;
			float				fWidth;
			float				fHeight;
};


#endif	// PATIENCE_CARD_ART_H
