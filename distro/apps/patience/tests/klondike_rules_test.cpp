/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of Patience's Klondike rules (docs/design/PATIENCE.md,
 * "Tests"): the deal, legal and illegal moves, turning the stock with draw
 * one and draw three, unlimited passes, the win check, undo and redo, the
 * best place of a tap and the hint. scripts/test-patience-rules.sh.
 */


#include "Klondike.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


using namespace Klondike;


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			sFailures++; \
		} \
	} while (0)


static Slot
up(int32_t card)
{
	Slot slot = { (int8_t)card, true };
	return slot;
}


static Slot
down(int32_t card)
{
	Slot slot = { (int8_t)card, false };
	return slot;
}


// A layout with every card once: the given piles, the rest in the stock.
static State
layout(const State& partial)
{
	State state = partial;
	bool used[kCardCount] = {};
	const std::vector<Slot>* piles[] = { &state.stock, &state.waste,
		&state.foundations[0], &state.foundations[1], &state.foundations[2],
		&state.foundations[3], &state.columns[0], &state.columns[1],
		&state.columns[2], &state.columns[3], &state.columns[4],
		&state.columns[5], &state.columns[6] };
	for (size_t i = 0; i < sizeof(piles) / sizeof(piles[0]); i++) {
		for (size_t j = 0; j < piles[i]->size(); j++)
			used[(*piles[i])[j].card] = true;
	}
	for (int32_t card = 0; card < kCardCount; card++) {
		if (!used[card])
			state.stock.push_back(down(card));
	}
	return state;
}


static State
empty_state()
{
	State state;
	state.moves = 0;
	state.passes = 0;
	return state;
}


static void
test_deal()
{
	Game game;
	game.Deal(12345, 1);
	const State& state = game.GetState();
	int32_t total = (int32_t)state.stock.size();
	CHECK(state.stock.size() == 24);
	CHECK(state.waste.empty());
	for (int32_t i = 0; i < kColumnCount; i++) {
		CHECK((int32_t)state.columns[i].size() == i + 1);
		for (int32_t j = 0; j <= i; j++)
			CHECK(state.columns[i][j].faceUp == (j == i));
		total += (int32_t)state.columns[i].size();
	}
	CHECK(total == kCardCount);
	CHECK(game.Moves() == 0);
	CHECK(!game.CanUndo());

	// The same seed deals the same game; another seed another one.
	Game same;
	same.Deal(12345, 3);
	CHECK(same.TopCard(Pile(kPileColumn, 6))
		== game.TopCard(Pile(kPileColumn, 6)));
	CHECK(same.DrawCount() == 3);
	int8_t a[kCardCount];
	int8_t b[kCardCount];
	shuffle_deck(1, a);
	shuffle_deck(2, b);
	CHECK(memcmp(a, b, sizeof(a)) != 0);
	bool seen[kCardCount] = {};
	for (int32_t i = 0; i < kCardCount; i++) {
		int32_t card = a[i];
		bool inDeck = card >= 0 && card < kCardCount;
		CHECK(inDeck);
		if (!inDeck)
			continue;
		CHECK(!seen[card]);
		seen[card] = true;
	}
}


static void
test_moves()
{
	// Column 0: a black 8 face up on a face-down card; column 1: a red 9;
	// column 2: empty; column 3: a red king.
	State partial = empty_state();
	partial.columns[0].push_back(down(make_card(kClubs, 2)));
	partial.columns[0].push_back(up(make_card(kSpades, 8)));
	partial.columns[1].push_back(up(make_card(kHearts, 9)));
	partial.columns[3].push_back(up(make_card(kDiamonds, 13)));
	partial.columns[4].push_back(up(make_card(kHearts, 8)));
	partial.waste.push_back(up(make_card(kSpades, 1)));
	Game game;
	CHECK(game.Restore(layout(partial), 1));

	Pile c0(kPileColumn, 0);
	Pile c1(kPileColumn, 1);
	Pile c2(kPileColumn, 2);
	Pile c3(kPileColumn, 3);
	Pile c4(kPileColumn, 4);
	Pile waste(kPileWaste);
	Pile spades(kPileFoundation, kSpades);
	Pile hearts(kPileFoundation, kHearts);

	// Not on the same colour, not on a wrong rank, not a face-down card.
	CHECK(!game.CanMove(c4, 0, c1));
	CHECK(!game.CanLift(c0, 0));
	CHECK(!game.CanMove(c0, 0, c2));
	// Only a king on an empty column.
	CHECK(!game.CanMove(c0, 1, c2));
	CHECK(game.CanMove(c3, 0, c2));
	// The ace to its own foundation only.
	CHECK(game.CanMove(waste, 0, spades));
	CHECK(!game.CanMove(waste, 0, hearts));
	// The stock is never a target, and never lifted.
	CHECK(!game.CanMove(waste, 0, Pile(kPileStock)));

	// A black 8 on a red 9: the card under it turns over.
	CHECK(game.Move(c0, 1, c1));
	CHECK(game.CountCards(c1) == 2);
	CHECK(game.GetState().columns[0].back().faceUp);
	CHECK(game.LastChange().turnedOver);
	CHECK(game.Moves() == 1);

	// A run of two moves together.
	partial = empty_state();
	partial.columns[0].push_back(up(make_card(kHearts, 9)));
	partial.columns[0].push_back(up(make_card(kSpades, 8)));
	partial.columns[0].push_back(up(make_card(kDiamonds, 7)));
	partial.columns[1].push_back(up(make_card(kClubs, 10)));
	CHECK(game.Restore(layout(partial), 1));
	CHECK(game.CanMove(c0, 0, c1));
	CHECK(game.Move(c0, 0, c1));
	CHECK(game.CountCards(c1) == 4);
	CHECK(game.CountCards(c0) == 0);
	// Several cards never go to a foundation.
	CHECK(!game.CanMove(c1, 2, Pile(kPileFoundation, kDiamonds)));

	// A card back from the foundation onto a column.
	partial = empty_state();
	partial.foundations[kHearts].push_back(up(make_card(kHearts, 1)));
	partial.foundations[kHearts].push_back(up(make_card(kHearts, 2)));
	partial.columns[0].push_back(up(make_card(kSpades, 3)));
	CHECK(game.Restore(layout(partial), 1));
	CHECK(game.CanMove(hearts, 1, c0));
	CHECK(!game.CanLift(hearts, 0));

	// A foundation that does not hold one suit from the ace is refused.
	partial = empty_state();
	partial.foundations[kHearts].push_back(up(make_card(kHearts, 2)));
	CHECK(!game.Restore(layout(partial), 1));
	State twice = layout(empty_state());
	twice.waste.push_back(up(twice.stock[0].card));
	CHECK(!game.Restore(twice, 1));
}


static void
test_stock()
{
	Game game;
	game.Deal(7, 1);
	Pile stock(kPileStock);
	Pile waste(kPileWaste);
	int32_t top = game.TopCard(stock);
	CHECK(game.TurnStock());
	CHECK(game.CountCards(waste) == 1);
	CHECK(game.TopCard(waste) == top);
	CHECK(game.GetState().waste.back().faceUp);
	CHECK(game.LastChange().kind == Change::kDraw);

	// Draw three: three at a time, the last of them on top.
	game.Deal(7, 3);
	const std::vector<Slot>& cards = game.GetState().stock;
	int32_t third = cards[cards.size() - 3].card;
	CHECK(game.TurnStock());
	CHECK(game.CountCards(waste) == 3);
	CHECK(game.TopCard(waste) == third);
	CHECK(game.CountCards(stock) == 21);
	for (int32_t i = 0; i < 7; i++)
		game.TurnStock();
	CHECK(game.CountCards(stock) == 0);
	CHECK(game.CountCards(waste) == 24);

	// Unlimited passes: the waste goes back in its first order.
	game.Deal(7, 3);
	int32_t first = game.TopCard(stock);
	for (int32_t pass = 0; pass < 5; pass++) {
		while (game.CountCards(stock) > 0)
			CHECK(game.TurnStock());
		CHECK(game.TurnStock());
		CHECK(game.LastChange().kind == Change::kRecycle);
		CHECK(game.CountCards(waste) == 0);
		CHECK(game.CountCards(stock) == 24);
		CHECK(game.TopCard(stock) == first);
		CHECK(!game.GetState().stock.back().faceUp);
	}
	CHECK(game.GetState().passes == 5);

	// Three when fewer are left: what is left.
	{
		State partial = empty_state();
		State full = layout(partial);
		// Leave two cards in the stock and move the rest to the waste.
		while (full.stock.size() > 2) {
			Slot slot = full.stock.back();
			full.stock.pop_back();
			slot.faceUp = true;
			full.waste.push_back(slot);
		}
		CHECK(game.Restore(full, 3));
		CHECK(game.TurnStock());
		CHECK(game.CountCards(stock) == 0);
		CHECK(game.LastChange().count == 2);
	}

	// Draw one or three only changes the next turn.
	game.Deal(9, 1);
	game.SetDrawCount(3);
	CHECK(game.TurnStock());
	CHECK(game.CountCards(waste) == 3);
	game.SetDrawCount(2);
	CHECK(game.DrawCount() == 1);
}


static void
test_win()
{
	// Everything on the foundations but the four kings, one per column.
	State partial = empty_state();
	for (int32_t suit = 0; suit < 4; suit++) {
		for (int32_t rank = 1; rank <= 12; rank++)
			partial.foundations[suit].push_back(up(make_card(suit, rank)));
		partial.columns[suit].push_back(up(make_card(suit, 13)));
	}
	Game game;
	CHECK(game.Restore(partial, 1));
	CHECK(!game.IsWon());
	for (int32_t suit = 0; suit < 4; suit++) {
		Pile column(kPileColumn, suit);
		CHECK(game.FoundationTarget(column) == Pile(kPileFoundation, suit));
		CHECK(game.Move(column, 0, Pile(kPileFoundation, suit)));
	}
	CHECK(game.IsWon());
	CHECK(game.Moves() == 4);
	CHECK(!game.CanTurnStock());
	Pile from;
	int32_t index;
	Pile to;
	CHECK(!game.FindHint(from, index, to));
}


static void
test_undo()
{
	Game game;
	game.Deal(42, 1);
	State before = game.GetState();
	CHECK(game.TurnStock());
	CHECK(game.TurnStock());
	CHECK(game.Moves() == 2);
	CHECK(game.CanUndo());
	CHECK(game.Undo());
	CHECK(game.Moves() == 1);
	CHECK(game.CanRedo());
	CHECK(game.Undo());
	CHECK(!game.CanUndo());
	CHECK(game.Moves() == 0);
	CHECK(game.GetState().stock.size() == before.stock.size());
	CHECK(game.TopCard(Pile(kPileStock)) == before.stock.back().card);
	CHECK(game.CountCards(Pile(kPileWaste)) == 0);
	CHECK(game.Redo());
	CHECK(game.Redo());
	CHECK(!game.Redo());
	CHECK(game.CountCards(Pile(kPileWaste)) == 2);

	// A move after an undo drops the redo.
	CHECK(game.Undo());
	CHECK(game.TurnStock());
	CHECK(!game.CanRedo());

	// Undo turns a card face down again.
	State partial = empty_state();
	partial.columns[0].push_back(down(make_card(kClubs, 2)));
	partial.columns[0].push_back(up(make_card(kSpades, 8)));
	partial.columns[1].push_back(up(make_card(kHearts, 9)));
	CHECK(game.Restore(layout(partial), 1));
	CHECK(game.Move(Pile(kPileColumn, 0), 1, Pile(kPileColumn, 1)));
	CHECK(game.Undo());
	CHECK(!game.GetState().columns[0][0].faceUp);
	CHECK(game.CountCards(Pile(kPileColumn, 0)) == 2);
	CHECK(game.Moves() == 0);
}


static void
test_best_and_hint()
{
	State partial = empty_state();
	partial.columns[0].push_back(down(make_card(kClubs, 5)));
	partial.columns[0].push_back(up(make_card(kHearts, 1)));
	partial.columns[1].push_back(up(make_card(kSpades, 13)));
	partial.columns[3].push_back(down(make_card(kClubs, 6)));
	partial.columns[3].push_back(up(make_card(kHearts, 6)));
	partial.columns[4].push_back(up(make_card(kClubs, 7)));
	partial.columns[5].push_back(up(make_card(kSpades, 7)));
	partial.waste.push_back(up(make_card(kDiamonds, 12)));
	Game game;
	CHECK(game.Restore(layout(partial), 1));

	// A tap: the foundation first.
	CHECK(game.BestTarget(Pile(kPileColumn, 0), 1)
		== Pile(kPileFoundation, kHearts));
	// A king alone in its column stays; a queen goes on the king.
	CHECK(game.BestTarget(Pile(kPileColumn, 1), 0).kind == kPileNone);
	CHECK(game.BestTarget(Pile(kPileWaste), 0) == Pile(kPileColumn, 1));
	// The first column from the left that takes it.
	CHECK(game.BestTarget(Pile(kPileColumn, 3), 1) == Pile(kPileColumn, 4));
	// Nothing takes a face-down card.
	CHECK(game.BestTarget(Pile(kPileColumn, 3), 0).kind == kPileNone);

	// The hint: the ace first.
	Pile from;
	int32_t index;
	Pile to;
	CHECK(game.FindHint(from, index, to));
	CHECK(from == Pile(kPileColumn, 0) && index == 1
		&& to == Pile(kPileFoundation, kHearts));
	CHECK(game.Move(from, index, to));
	// Then a move that turns a card over.
	CHECK(game.FindHint(from, index, to));
	CHECK(from == Pile(kPileColumn, 3) && index == 1
		&& to == Pile(kPileColumn, 4));
	CHECK(game.Move(from, index, to));
	// Then the waste onto a column.
	CHECK(game.FindHint(from, index, to));
	CHECK(from == Pile(kPileWaste) && to == Pile(kPileColumn, 1));
	CHECK(game.Move(from, index, to));
	// Else the stock.
	CHECK(game.FindHint(from, index, to));
	CHECK(from == Pile(kPileStock) && to.kind == kPileNone);

	// A whole pass through the stock without a move: no more hints, there
	// are no moves left. A move starts the count again.
	State idle = game.GetState();
	int32_t perPass = (int32_t)(idle.stock.size() + idle.waste.size()) + 1;
	idle.idleTurns = perPass - 1;
	CHECK(game.Restore(idle, 1));
	CHECK(game.FindHint(from, index, to));
	CHECK(from == Pile(kPileStock));
	idle.idleTurns = perPass;
	CHECK(game.Restore(idle, 1));
	CHECK(!game.FindHint(from, index, to) || from.kind != kPileStock);
	CHECK(game.TurnStock());
	CHECK(game.GetState().idleTurns == perPass + 1);
	CHECK(game.Undo());
	CHECK(game.GetState().idleTurns == perPass);
	// A move of a card starts the count again.
	partial = empty_state();
	partial.columns[0].push_back(up(make_card(kHearts, 1)));
	State moved = layout(partial);
	moved.idleTurns = 100;
	CHECK(game.Restore(moved, 1));
	CHECK(game.Move(Pile(kPileColumn, 0), 0, Pile(kPileFoundation, kHearts)));
	CHECK(game.GetState().idleTurns == 0);

	// Following the hints always ends: in a won game, or with no hint.
	for (uint32_t seed = 1; seed <= 40; seed++) {
		Game play;
		play.Deal(seed, seed % 2 == 0 ? 3 : 1);
		int32_t steps = 0;
		while (play.FindHint(from, index, to) && steps < 5000) {
			steps++;
			if (from.kind == kPileStock)
				CHECK(play.TurnStock());
			else
				CHECK(play.Move(from, index, to));
		}
		CHECK(steps < 5000);
		CHECK(play.IsWon() || !play.FindHint(from, index, to));
	}

	// A king that waits: moving a whole column (a queen at the bottom)
	// onto another column is worth a hint only then.
	partial = empty_state();
	partial.columns[0].push_back(up(make_card(kHearts, 12)));
	partial.columns[1].push_back(up(make_card(kSpades, 13)));
	partial.columns[2].push_back(down(make_card(kClubs, 9)));
	partial.columns[2].push_back(up(make_card(kClubs, 13)));
	CHECK(game.Restore(layout(partial), 1));
	CHECK(game.FindHint(from, index, to));
	CHECK(from == Pile(kPileColumn, 0) && index == 0
		&& to == Pile(kPileColumn, 1));
	// Without the waiting king, the same move is no hint.
	partial.columns[2].clear();
	CHECK(game.Restore(layout(partial), 1));
	CHECK(game.FindHint(from, index, to));
	CHECK(from == Pile(kPileStock));

	// A column that is not a run is refused.
	partial = empty_state();
	partial.columns[0].push_back(up(make_card(kHearts, 9)));
	partial.columns[0].push_back(up(make_card(kDiamonds, 8)));
	CHECK(!game.Restore(layout(partial), 1));
	partial = empty_state();
	partial.columns[0].push_back(up(make_card(kHearts, 9)));
	partial.columns[0].push_back(down(make_card(kSpades, 8)));
	CHECK(!game.Restore(layout(partial), 1));
}


static void
test_time()
{
	char text[32];
	format_time(0, text, sizeof(text));
	CHECK(strcmp(text, "0:00") == 0);
	format_time(245, text, sizeof(text));
	CHECK(strcmp(text, "4:05") == 0);
	format_time(3723, text, sizeof(text));
	CHECK(strcmp(text, "1:02:03") == 0);
	format_time(-5, text, sizeof(text));
	CHECK(strcmp(text, "0:00") == 0);
}


int
main()
{
	test_deal();
	test_moves();
	test_stock();
	test_win();
	test_undo();
	test_best_and_hint();
	test_time();
	if (sFailures != 0) {
		fprintf(stderr, "klondike_rules_test: %d failed\n", sFailures);
		return 1;
	}
	printf("klondike_rules_test: ok\n");
	return 0;
}
