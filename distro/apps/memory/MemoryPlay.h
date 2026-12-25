/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory: the rules and the board layout (docs/design/PAIRS.md). Dealing
 * the pairs, turning a card over, a match, a miss, the moves, the end of
 * a game, the cards in the window and moving the ring. Only the C++
 * standard library, so the host test (tests/memory_rules_test.cpp)
 * builds it on Linux as it is.
 */
#ifndef MEMORY_PLAY_H
#define MEMORY_PLAY_H


#include <stddef.h>
#include <stdint.h>


namespace MemoryPlay {


enum {
	kMinSide = 2,
	kMaxSide = 8,
	kMaxCards = kMaxSide * kMaxSide,
	kMaxPairs = kMaxCards / 2
};

// The three sizes of Haiku's Pairs: Beginner, Intermediate and Expert.
enum {
	kBeginnerSide = 4,
	kIntermediateSide = 6,
	kExpertSide = 8
};

// What a turn did (Game::Turn()).
enum {
	kTurnIgnored = 0,
		// a found card, the open first card, or the game is over; a card
		// of an open miss turns the miss back (TurnResult::closed)
	kTurnFirst,
		// the first card of a move is open
	kTurnMatch,
		// the second card shows the same picture: a pair is found
	kTurnMiss
		// the second card does not match; both stay open until CloseMiss()
		// or the next turn
};

struct TurnResult {
	int32_t				result;
	int32_t				other;
		// kTurnMatch, kTurnMiss: the other open card
	int32_t				closed[2];
		// cards of an earlier miss that were turned back first, or -1
};


// A small random generator of its own, so a seed deals the same board on
// every system (the host test relies on it).
class Random {
public:
								Random(uint32_t seed);
			uint32_t			Next();
			// 0 to limit - 1; 0 when limit is 0.
			uint32_t			Below(uint32_t limit);

private:
			uint32_t			fState;
};


// `count` different numbers below `available`, in a random order: the
// pictures of a new game, out of the icons that were found.
bool					pick_faces(uint32_t available, uint32_t count,
							uint32_t seed, uint32_t* faces);


class Game {
public:
								Game();

			// A new game of side x side cards (an even count, kMinSide to
			// kMaxSide): faces[0] to faces[side * side / 2 - 1] each on two
			// cards, shuffled with `seed`.
			bool				Deal(uint32_t side, const uint32_t* faces,
									uint32_t seed);

			uint32_t			Side() const { return fSide; }
			uint32_t			CardCount() const { return fSide * fSide; }
			uint32_t			Face(uint32_t card) const;
			bool				IsOpen(uint32_t card) const;
									// face up: open in a move, or found
			bool				IsFound(uint32_t card) const;
			uint32_t			Moves() const { return fMoves; }
									// a move is two cards turned over
			uint32_t			FoundPairs() const { return fFoundPairs; }
			uint32_t			PairCount() const { return CardCount() / 2; }
			bool				IsWon() const;
			// The open cards that are not found yet: 0, 1 or 2.
			uint32_t			OpenCount() const { return fOpenCount; }
			int32_t				OpenCard(uint32_t index) const;

			TurnResult			Turn(uint32_t card);
			// Turns the two cards of a miss back. False when there are
			// none.
			bool				CloseMiss();

private:
			uint32_t			fSide;
			uint32_t			fFaces[kMaxCards];
			bool				fFound[kMaxCards];
			int32_t				fOpen[2];
			uint32_t			fOpenCount;
			uint32_t			fMoves;
			uint32_t			fFoundPairs;
};


struct Frame {
	float				left;
	float				top;
	float				right;
	float				bottom;

	float				Width() const { return right - left; }
	float				Height() const { return bottom - top; }
	bool				Contains(float x, float y) const
							{ return x >= left && x <= right && y >= top
								&& y <= bottom; }
};


// Where the board and its cards lie in a view of `width` by `height`
// pixels: a square board in the middle, Doubles' 8 pixel edge, the cards
// 4 pixels apart (docs/design/PAIRS.md, "Look").
class Layout {
public:
								Layout();

			void				Set(float width, float height, uint32_t side);
			// The texture the icons are kept in: `size` pixels square,
			// `padding` pixels around each icon. IconSide() stays small
			// enough that the icons of a whole board fit in it at once, with
			// `scale` pixels to a unit.
			void				SetAtlas(int32_t size, int32_t padding,
									float scale = 1);

			uint32_t			Side() const { return fSide; }
			Frame				Board() const;
			float				BoardSide() const { return fBoardSide; }
			float				CardSide() const { return fCard; }
			float				CardRadius() const;
			float				BoardRadius() const;
			// The icon on a face: a whole number of pixels, so it is drawn
			// 1:1 and sharp; 72 % of the card, or less when the board's
			// icons would not fit in the atlas.
			float				IconSide() const;
			Frame				Card(uint32_t card) const;
			// The card at a point (a gap counts to its nearest card), or
			// -1 outside the board.
			int32_t				CardAt(float x, float y) const;

private:
			uint32_t			fSide;
			float				fLeft;
			float				fTop;
			float				fBoardSide;
			float				fEdge;
			float				fGap;
			float				fCard;
			int32_t				fAtlasSize;
			int32_t				fAtlasPadding;
			float				fAtlasScale;
};


// The largest side at which `count` square icons fit at once in a square
// atlas of `atlasSize` pixels, with `padding` pixels around each, on rows
// as the atlas fills them. At least 1.
float					max_icon_side(uint32_t count, int32_t atlasSize,
							int32_t padding);


// Moves the ring from `card` by (dx, dy) and comes back on the other
// side, as Sudoku's selection does. -1 starts at the first card.
int32_t					move_ring(int32_t card, int32_t dx, int32_t dy,
							uint32_t side);


}	// namespace MemoryPlay


#endif	// MEMORY_PLAY_H
