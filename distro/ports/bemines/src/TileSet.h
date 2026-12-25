/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The pictures of the field at the size they are shown: R5's own set,
 * drawn by the program, or one of BeMines' picture sets in the folder
 * "themes" beside it.
 */
#ifndef TILE_SET_H
#define TILE_SET_H


#include <Bitmap.h>
#include <GraphicsDefs.h>
#include <String.h>

#include <vector>


enum TilePicture {
	kPictureClosed = 0,
	kPicturePressed,
	kPictureOpen,
	kPictureOne,
	kPictureEight = kPictureOne + 7,
	kPictureFlag,
	kPictureQuestion,
	kPictureMine,
	kPictureHit,
	kPictureWrongFlag,
	kPictureCount
};

enum Face {
	kFacePlain = 0,
	kFaceWorried,
	kFaceWon,
	kFaceLost,
	kFaceCount
};


class TileSet {
public:
	struct Name {
		const char*			key;
			// in the settings file, and the folder of a picture set
		const char*			label;
			// for B_TRANSLATE()
	};

								TileSet();
								~TileSet();

	static	int32				CountSets();
	static	Name				SetAt(int32 index);

			// B_NAME_NOT_FOUND for an unknown set, or the error of a
			// picture that cannot be read; the set in use then stays.
			status_t			Use(const char* key);
			const char*			Key() const { return fKey.String(); }

			// Makes the tiles `side` by `side` screen pixels. `corner` is
			// the theme's corner radius in screen pixels; only R5's set
			// uses it and `dark`.
			void				Prepare(int32 side, float corner, bool dark);
			int32				Side() const { return fSide; }
			// side * side pixels of B_RGBA32, or NULL.
			const uint32*		Tile(TilePicture which) const;

			// A new picture of the face, `side` units large and sharp on
			// a scaled screen, or NULL. The caller deletes it.
			BBitmap*			MakeFace(Face face, float side) const;

private:
			struct Source;

			bool				_IsDrawn() const { return fSources == NULL; }

			BString				fKey;
			Source*				fSources;
				// the pictures of a set, NULL for R5's own
			int32				fSide;
			float				fCorner;
			bool				fDark;
			std::vector<uint32>	fTiles[kPictureCount];
};


#endif	// TILE_SET_H
