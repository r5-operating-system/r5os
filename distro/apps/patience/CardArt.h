/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the pictures of the cards at the size they are shown. The
 * faces are the English pattern deck by Dmitry Fomin (Wikimedia Commons,
 * CC0 1.0), one atlas in the program's resources (cards.png, made by
 * scripts/generate-patience-cards.py); they are scaled down once per size
 * with an area average, so the lines stay clean, and drawn 1:1, also on a
 * scaled desktop (docs/design/SCALING.md): they have the pixels of the
 * screen, Scale() times as many as the card is wide. The back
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

			// Makes the faces, the back and the pebble for cards `width`
			// units wide (and one and a half times as high), with `scale`
			// pixels a unit. Nothing happens when neither changed. The
			// decoded deck is let go after; a new width reads it again.
			void				SetWidth(float width, float scale);
			float				Width() const { return fWidth; }
			float				Height() const { return fHeight; }
			float				Scale() const { return fScale; }
			// One card in pixels: whole ones, so a little less than
			// Width() times Scale() where that is no whole number.
			float				PixelWidth() const { return fPixelWidth; }
			float				PixelHeight() const { return fPixelHeight; }
			float				Radius() const;
			// The size and corner of a card `width` wide, as SetWidth()
			// makes it.
	static	float				WidthFor(float width);
	static	float				HeightFor(float width);
	static	float				RadiusFor(float width);

			// The scaled faces, and where a card is on them, in pixels.
			const BBitmap*		Faces() const { return fFaces; }
			BRect				FaceFrame(int32 card) const;
			// The back without the pebble: it may be drawn at any size.
			const BBitmap*		Back() const { return fBack; }
			// The pebble of the back, at the size it is shown, drawn 1:1
			// over the middle of a back that lies still; `alpha` fades it
			// in (AGENTS.md, "The pebble": it is never scaled, only faded).
			const BBitmap*		Pebble(float alpha);

private:
			BBitmap*			_ReadSource() const;
			void				_MakeFaces();
			void				_MakeBack();
			void				_MakePebble();

			BBitmap*			fSource;
			bool				fHasSource;
			BBitmap*			fFaces;
			BBitmap*			fBack;
			BBitmap*			fPebble;
			BBitmap*			fFadedPebbles[16];
				// fPebble at alpha 1/16 to 16/16, made when first asked
			float				fWidth;
			float				fHeight;
			float				fScale;
			float				fPixelWidth;
			float				fPixelHeight;
};


#endif	// PATIENCE_CARD_ART_H
