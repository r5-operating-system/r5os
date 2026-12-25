/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the pictures the board draws from a bitmap (docs/design/
 * DOUBLES.md, "What is reused": numbers drawn with BFont into an offscreen
 * BBitmap and uploaded once as a texture). Tile numbers and the texts of
 * the end card in their final colour, the R5 pebble at the size it is
 * shown, and pictures such as Memory's program icons. One B_RGBA32
 * bitmap, packed in shelves; the Vulkan renderer uploads it when
 * Generation() changes, the BView fallback draws from it.
 *
 * Sizes go in and come out in the units of the scene; the pictures are made
 * at SetScale() times that, in the pixels of the screen (docs/design/
 * SCALING.md).
 */
#ifndef DOUBLES_ATLAS_H
#define DOUBLES_ATLAS_H


#include <Font.h>
#include <GraphicsDefs.h>
#include <Rect.h>
#include <Size.h>
#include <String.h>

#include <map>


class BBitmap;
class BView;


class Atlas {
public:
	enum {
		kSize = 1024,
		kPadding = 1
			// empty pixels around each entry
	};

								Atlas();
								~Atlas();

			status_t			InitCheck() const;

			// Pixels to a unit. Another scale empties the bitmap.
			void				SetScale(float scale);
			float				Scale() const { return fScale; }
			// The size in units of the picture at `source` in the bitmap.
			// Inline: Patience uses GlassTiles without an atlas.
			BSize				SizeOf(BRect source) const
								{
									return BSize((source.Width() + 1) / fScale,
										(source.Height() + 1) / fScale);
								}

			// The rectangle of the text in the bitmap (made the first time
			// it is asked for), or an invalid rectangle when the bitmap is
			// full: call Reset() and build the frame again.
			BRect				Text(const char* text, const BFont& font,
									rgb_color color);
			BRect				Pebble(float side);
			// Any picture (Memory's program icons), in the pixels of the
			// screen (its size in units times Scale()), copied 1:1 under
			// `key`; Find() gives the rectangle of a key added before, or
			// an invalid rectangle. AddPicture() returns an invalid
			// rectangle when the bitmap is full, as Text() does.
			BRect				Find(const char* key) const;
			BRect				AddPicture(const char* key,
									const BBitmap* picture);

			void				Reset();
			uint32				Generation() const { return fGeneration; }
			const BBitmap*		Bitmap() const { return fBitmap; }

private:
			bool				_Place(int32 width, int32 height,
									BRect& frame);

			BBitmap*			fBitmap;
			BView*				fView;
			std::map<BString, BRect> fEntries;
			float				fScale;
			int32				fShelfX;
			int32				fShelfY;
			int32				fShelfHeight;
			uint32				fGeneration;
};


#endif	// DOUBLES_ATLAS_H
