/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the rules of Klondike, as Windows played it (docs/design/
 * PATIENCE.md, choice 1). Draw one or three, unlimited passes through the
 * stock, undo and redo. No Haiku code, so scripts/test-patience-rules.sh
 * tests it on the host.
 */
#ifndef PATIENCE_KLONDIKE_H
#define PATIENCE_KLONDIKE_H


#include <stddef.h>
#include <stdint.h>

#include <vector>


namespace Klondike {


// A card is 0 to 51: suit * 13 + rank - 1. The suits in the order of the
// deck picture: spades, hearts, diamonds, clubs.
enum {
	kSpades = 0,
	kHearts,
	kDiamonds,
	kClubs
};

enum {
	kCardCount = 52,
	kColumnCount = 7,
	kFoundationCount = 4,
	kMaxUndo = 2000
};

inline int32_t	card_suit(int32_t card) { return card / 13; }
inline int32_t	card_rank(int32_t card) { return card % 13 + 1; }
inline bool		card_is_red(int32_t card)
					{ return card_suit(card) == kHearts
						|| card_suit(card) == kDiamonds; }
inline int32_t	make_card(int32_t suit, int32_t rank)
					{ return suit * 13 + rank - 1; }


// The piles. A pile is a kind and, for foundations and columns, which.
enum PileKind {
	kPileNone = -1,
	kPileStock = 0,
	kPileWaste,
	kPileFoundation,
	kPileColumn
};


struct Pile {
	PileKind			kind;
	int32_t				index;

						Pile() : kind(kPileNone), index(0) {}
						Pile(PileKind k, int32_t i = 0) : kind(k), index(i) {}
	bool				operator==(const Pile& other) const
							{ return kind == other.kind
								&& (kind == kPileStock || kind == kPileWaste
									|| index == other.index); }
	bool				operator!=(const Pile& other) const
							{ return !(*this == other); }
	bool				IsValid() const;
};


// A card in a pile, with whether it shows its face.
struct Slot {
	int8_t				card;
	bool				faceUp;
};


struct State {
	std::vector<Slot>	stock;
		// the top is the back
	std::vector<Slot>	waste;
	std::vector<Slot>	foundations[kFoundationCount];
	std::vector<Slot>	columns[kColumnCount];
	int32_t				moves = 0;
	int32_t				passes = 0;
		// how often the waste went back to the stock
	int32_t				idleTurns = 0;
		// turns of the stock since the last move of a card
};


// What the last change did, for the animation.
struct Change {
	enum Kind {
		kNone = 0,
		kDraw,
			// cards from the stock face up on the waste
		kRecycle,
			// the waste back on the stock, face down
		kMove
			// `count` cards from `from` to `to`
	};

	Kind				kind;
	Pile				from;
	Pile				to;
	int32_t				count;
	int32_t				firstCard;
		// the first (deepest) card that moved
	bool				turnedOver;
		// the card under it in `from` turned face up
};


class Game {
public:
								Game();

			// A new deal from `seed`: 28 cards in the seven columns, the
			// last of each face up, the rest in the stock.
			void				Deal(uint32_t seed, int32_t drawCount);
			// The same rules with a set layout (tests, a saved game).
			bool				Restore(const State& state,
									int32_t drawCount);

			const State&		GetState() const { return fState; }
			int32_t				DrawCount() const { return fDrawCount; }
			// Draw one or three. It only changes the next turn of the stock.
			void				SetDrawCount(int32_t count);
			uint32_t			Seed() const { return fSeed; }

			int32_t				Moves() const { return fState.moves; }
			bool				IsWon() const;

			// The cards of a pile, bottom first.
			const std::vector<Slot>& PileCards(Pile pile) const;
			int32_t				CountCards(Pile pile) const;
			// The card on top, or -1.
			int32_t				TopCard(Pile pile) const;

			// Turns the stock: draws one or three onto the waste, or puts
			// the waste back when the stock is empty. False when both are
			// empty.
			bool				TurnStock();
			bool				CanTurnStock() const;

			// Whether the cards from `index` up in `from` may be lifted:
			// face up, and from the waste or a foundation only the top.
			bool				CanLift(Pile from, int32_t index) const;
			// Whether that run may be put on `to`.
			bool				CanMove(Pile from, int32_t index,
									Pile to) const;
			bool				Move(Pile from, int32_t index, Pile to);

			// The best place for the run from `index` in `from`, as a tap
			// sends it: its foundation first (only a single card), then a
			// column, the first one from the left that takes it. A king
			// that already lies alone in an empty column does not move to
			// another empty one. kPileNone when there is none.
			Pile				BestTarget(Pile from, int32_t index) const;
			// The foundation for the top card of `from`, or kPileNone.
			Pile				FoundationTarget(Pile from) const;

			// A useful move: `from` and `index` lift, `to` takes it. To the
			// foundation first, then a move that turns a card over or
			// empties a column for a king that waits for one, then the
			// waste to a column. When there is none but the stock can
			// turn, `from` is the stock and `to` kPileNone, until a whole
			// pass through the stock went by without a move. False when
			// nothing helps: there are no moves left.
			bool				FindHint(Pile& from, int32_t& index,
									Pile& to) const;

			bool				CanUndo() const;
			bool				CanRedo() const;
			bool				Undo();
			bool				Redo();

			const Change&		LastChange() const { return fChange; }

private:
			std::vector<Slot>&	_Cards(Pile pile);
			void				_Push();
			bool				_Fits(int32_t card, Pile to,
									int32_t count) const;
			bool				_IsUseful(Pile from, int32_t index,
									Pile to) const;
			bool				_KingWaits(Pile except) const;
			int32_t				_TurnsPerPass() const;

			State				fState;
			int32_t				fDrawCount;
			uint32_t			fSeed;
			std::vector<State>	fUndo;
			std::vector<State>	fRedo;
			Change				fChange;
};


// The deck in the order of a deal from `seed`: a Fisher-Yates shuffle
// with its own generator, the same on every machine.
void					shuffle_deck(uint32_t seed, int8_t deck[kCardCount]);

// "4:05", "1:02:03": a time in seconds as the clock shows it.
void					format_time(int64_t seconds, char* text,
							size_t size);


}	// namespace Klondike


#endif	// PATIENCE_KLONDIKE_H
