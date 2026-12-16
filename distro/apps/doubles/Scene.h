/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: what the board shows at a given moment, as a list of quads
 * (docs/design/DOUBLES.md, "Look" and "Movement"). Both the Vulkan
 * renderer and the BView fallback draw the same list, so the game looks
 * the same either way; the fallback leaves out the light (the glass
 * highlight, the shadows, the glow and the streaks).
 */
#ifndef DOUBLES_SCENE_H
#define DOUBLES_SCENE_H


#include <GraphicsDefs.h>
#include <OS.h>
#include <Point.h>
#include <Rect.h>
#include <String.h>

#include <PartyEffect.h>

#include <vector>

#include "Board.h"


class Atlas;


enum QuadKind {
	kQuadFill = 0,
		// a rounded rectangle in one colour
	kQuadGlass = 1,
		// a tile of tinted glass: highlight over the upper half and a thin
		// light edge; param is the strength of the edge
	kQuadShadow = 2,
		// a soft shadow; param is the blur in pixels
	kQuadRing = 3,
		// a ring with a glow outside it; param is the width
	kQuadGlow = 4,
		// a soft glow that fades outside the rectangle; param is the spread
	kQuadStreak = 5,
		// a band of light across the rectangle; uv: position 0 to 1, 0
		// along x or 1 along y, the band's width as a share
	kQuadImage = 6
		// a picture of the atlas; uv: its rectangle, 0 to 1
};


// As the shaders read it: four vec4 per instance.
struct Quad {
	float				rect[4];
		// left, top, width, height in pixels of the board
	float				color[4];
		// red, green, blue, alpha, 0 to 1, not premultiplied
	float				shape[4];
		// corner radius, kind, turn in radians, param
	float				uv[4];
};


enum CardKind {
	kCardNone = 0,
	kCardWon,
	kCardLost
};


enum SceneState {
	kSceneStill = 0,
		// nothing moves: draw once and wait
	kScenePulsing,
		// only the slow light of a 2048 tile: a lower frame rate will do
	kSceneMoving
};


class BoardScene {
public:
								BoardScene();
								~BoardScene();

			void				SetSize(float width, float height);
			float				Width() const { return fWidth; }
			float				Height() const { return fHeight; }
			void				SetDark(bool dark, rgb_color panel);
			bool				IsDark() const { return fDark; }
			rgb_color			ClearColor() const;

			// The board as it is, without movement (a new game, undo, a
			// saved game).
			void				ShowBoard(const Board& board);
			void				AnimateMove(const Board& board,
									Direction direction,
									const Board::MoveResult& result,
									const TileSpawn* spawn, bigtime_t now);
			void				Nudge(Direction direction, bigtime_t now);
			// Reaching 2048 at that square.
			void				StartParty(int32 x, int32 y, int32 value,
									bigtime_t now);
			bool				IsPartying(bigtime_t now) const;

			void				SetCardTexts(const char* won,
									const char* lost, const char* fromR5,
									const char* keepGoing,
									const char* newGame);
			void				ShowCard(CardKind kind, bigtime_t now);
			CardKind			Card() const { return fCard; }
			int32				CountCardButtons() const;
			int32				CardSelection() const
									{ return fCardSelection; }
			void				SetCardSelection(int32 selection);
			// The button at that point of the card (0 the first), or -1.
			int32				CardButtonAt(BPoint where) const;

			// The tiles, the empty squares and the board fade out (for the
			// high score list) or back in.
			void				FadeBoard(bool out, bigtime_t now);
			bool				IsFadedOut(bigtime_t now) const;

			// The quads at `now`. The atlas gets the pictures it does not
			// have yet. Returns whether the next frame looks different.
			SceneState			Build(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads);

private:
			struct TileVisual {
				uint32			id;
				int32			value;
				float			fromX;
				float			fromY;
				float			toX;
				float			toY;
				bigtime_t		moveStart;
				Direction		direction;
				bigtime_t		showAt;
				bigtime_t		hideAt;
				bigtime_t		grow;
				bigtime_t		pop;
			};
			struct Floater {
				BString			text;
				float			x;
				float			y;
				bigtime_t		start;
			};
			struct Ring {
				float			x;
				float			y;
				bigtime_t		start;
			};
			struct Streak {
				int32			line;
				Direction		direction;
				bigtime_t		start;
			};

			float				_Gap() const;
			float				_TileSide() const;
			float				_CellLeft(float x) const;
			float				_CellTop(float y) const;
			float				_Radius() const;
			TileVisual*			_Find(uint32 id);
			bool				_BuildAll(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads,
									SceneState& state);
			void				_AddTile(const TileVisual& tile,
									bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads,
									SceneState& state, bool& atlasFull);
			void				_AddPixels(const char* text, BPoint center,
									float pixel, rgb_color color,
									float alpha, bool shadow,
									std::vector<Quad>& quads);
			void				_AddCard(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads,
									bool& atlasFull);
			void				_PartyOffset(bigtime_t now, float& dx,
									float& dy) const;

			float				fWidth;
			float				fHeight;
			bool				fDark;
			rgb_color			fPanel;
			int32				fSize;

			std::vector<TileVisual> fTiles;
			std::vector<Floater> fFloaters;
			std::vector<Ring>	fRings;
			std::vector<Streak>	fStreaks;

			Direction			fNudgeDirection;
			bigtime_t			fNudgeStart;

			bool				fParty;
			bigtime_t			fPartyStart;
			int32				fPartyX;
			int32				fPartyY;
			int32				fPartyValue;
			BGameKit::BPartyEffect fPartyEffect;

			CardKind			fCard;
			bigtime_t			fCardStart;
			int32				fCardSelection;
			BRect				fCardButtons[2];
			BString				fWonText;
			BString				fLostText;
			BString				fFromR5Text;
			BString				fKeepGoingText;
			BString				fNewGameText;

			bool				fFadeOut;
			bigtime_t			fFadeStart;
};


#endif	// DOUBLES_SCENE_H
