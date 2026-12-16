/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the rules of Klondike.
 */


#include "Klondike.h"

#include <stdio.h>
#include <string.h>


namespace Klondike {


namespace {

// splitmix32: a small generator that gives the same deal everywhere.
uint32_t
next_random(uint32_t& state)
{
	uint32_t z = (state += 0x9e3779b9u);
	z = (z ^ (z >> 16)) * 0x85ebca6bu;
	z = (z ^ (z >> 13)) * 0xc2b2ae35u;
	return z ^ (z >> 16);
}


// A number from 0 to bound - 1, without the bias of a plain modulo.
uint32_t
random_below(uint32_t& state, uint32_t bound)
{
	uint32_t limit = UINT32_MAX - UINT32_MAX % bound;
	uint32_t value;
	do {
		value = next_random(state);
	} while (value >= limit);
	return value % bound;
}


const std::vector<Slot> kNoCards;

}	// namespace


bool
Pile::IsValid() const
{
	switch (kind) {
		case kPileStock:
		case kPileWaste:
			return true;
		case kPileFoundation:
			return index >= 0 && index < kFoundationCount;
		case kPileColumn:
			return index >= 0 && index < kColumnCount;
		default:
			return false;
	}
}


void
shuffle_deck(uint32_t seed, int8_t deck[kCardCount])
{
	for (int32_t i = 0; i < kCardCount; i++)
		deck[i] = (int8_t)i;
	uint32_t state = seed;
	for (int32_t i = kCardCount - 1; i > 0; i--) {
		int32_t j = (int32_t)random_below(state, (uint32_t)i + 1);
		int8_t swap = deck[i];
		deck[i] = deck[j];
		deck[j] = swap;
	}
}


void
format_time(int64_t seconds, char* text, size_t size)
{
	if (seconds < 0)
		seconds = 0;
	if (seconds >= 3600) {
		snprintf(text, size, "%d:%02d:%02d", (int)(seconds / 3600),
			(int)(seconds / 60 % 60), (int)(seconds % 60));
	} else {
		snprintf(text, size, "%d:%02d", (int)(seconds / 60),
			(int)(seconds % 60));
	}
}


// #pragma mark - Game


Game::Game()
	:
	fDrawCount(1),
	fSeed(0)
{
	fChange = Change();
	Deal(1, 1);
}


void
Game::Deal(uint32_t seed, int32_t drawCount)
{
	SetDrawCount(drawCount);
	fSeed = seed;
	int8_t deck[kCardCount];
	shuffle_deck(seed, deck);

	State state;
	state.moves = 0;
	state.passes = 0;
	int32_t next = 0;
	for (int32_t row = 0; row < kColumnCount; row++) {
		for (int32_t column = row; column < kColumnCount; column++) {
			Slot slot = { deck[next++], column == row };
			state.columns[column].push_back(slot);
		}
	}
	// The rest is the stock; the last card of the deck is its top.
	while (next < kCardCount) {
		Slot slot = { deck[next++], false };
		state.stock.push_back(slot);
	}
	fState = state;
	fUndo.clear();
	fRedo.clear();
	fChange = Change();
}


bool
Game::Restore(const State& state, int32_t drawCount)
{
	// Every card once, nothing else.
	bool seen[kCardCount] = {};
	int32_t count = 0;
	const std::vector<Slot>* piles[2 + kFoundationCount + kColumnCount];
	int32_t pileCount = 0;
	piles[pileCount++] = &state.stock;
	piles[pileCount++] = &state.waste;
	for (int32_t i = 0; i < kFoundationCount; i++)
		piles[pileCount++] = &state.foundations[i];
	for (int32_t i = 0; i < kColumnCount; i++)
		piles[pileCount++] = &state.columns[i];
	for (int32_t i = 0; i < pileCount; i++) {
		for (size_t j = 0; j < piles[i]->size(); j++) {
			int32_t card = (*piles[i])[j].card;
			if (card < 0 || card >= kCardCount || seen[card])
				return false;
			seen[card] = true;
			count++;
		}
	}
	if (count != kCardCount || state.moves < 0 || state.passes < 0
		|| state.idleTurns < 0)
		return false;
	// A column: cards face down, then one run face up, each card one lower
	// than the one under it and of the other colour.
	for (int32_t i = 0; i < kColumnCount; i++) {
		const std::vector<Slot>& column = state.columns[i];
		bool faceUp = false;
		for (size_t j = 0; j < column.size(); j++) {
			if (!column[j].faceUp) {
				if (faceUp)
					return false;
				continue;
			}
			if (faceUp) {
				int32_t under = column[j - 1].card;
				int32_t card = column[j].card;
				if (card_is_red(under) == card_is_red(card)
					|| card_rank(under) != card_rank(card) + 1)
					return false;
			}
			faceUp = true;
		}
		// The top card of a column always shows its face.
		if (!column.empty() && !column.back().faceUp)
			return false;
	}
	// A foundation holds one suit, from the ace up, face up.
	for (int32_t i = 0; i < kFoundationCount; i++) {
		for (size_t j = 0; j < state.foundations[i].size(); j++) {
			const Slot& slot = state.foundations[i][j];
			if (card_suit(slot.card) != i
				|| card_rank(slot.card) != (int32_t)j + 1 || !slot.faceUp)
				return false;
		}
	}

	SetDrawCount(drawCount);
	fState = state;
	for (size_t i = 0; i < fState.stock.size(); i++)
		fState.stock[i].faceUp = false;
	for (size_t i = 0; i < fState.waste.size(); i++)
		fState.waste[i].faceUp = true;
	fUndo.clear();
	fRedo.clear();
	fChange = Change();
	return true;
}


void
Game::SetDrawCount(int32_t count)
{
	fDrawCount = count == 3 ? 3 : 1;
}


bool
Game::IsWon() const
{
	for (int32_t i = 0; i < kFoundationCount; i++) {
		if (fState.foundations[i].size() != 13)
			return false;
	}
	return true;
}


const std::vector<Slot>&
Game::PileCards(Pile pile) const
{
	switch (pile.kind) {
		case kPileStock:
			return fState.stock;
		case kPileWaste:
			return fState.waste;
		case kPileFoundation:
			if (pile.IsValid())
				return fState.foundations[pile.index];
			break;
		case kPileColumn:
			if (pile.IsValid())
				return fState.columns[pile.index];
			break;
		default:
			break;
	}
	return kNoCards;
}


std::vector<Slot>&
Game::_Cards(Pile pile)
{
	switch (pile.kind) {
		case kPileStock:
			return fState.stock;
		case kPileWaste:
			return fState.waste;
		case kPileFoundation:
			return fState.foundations[pile.index];
		default:
			return fState.columns[pile.index];
	}
}


int32_t
Game::CountCards(Pile pile) const
{
	return (int32_t)PileCards(pile).size();
}


int32_t
Game::TopCard(Pile pile) const
{
	const std::vector<Slot>& cards = PileCards(pile);
	return cards.empty() ? -1 : cards.back().card;
}


void
Game::_Push()
{
	fUndo.push_back(fState);
	if (fUndo.size() > (size_t)kMaxUndo)
		fUndo.erase(fUndo.begin());
	fRedo.clear();
}


bool
Game::CanTurnStock() const
{
	return !fState.stock.empty() || !fState.waste.empty();
}


bool
Game::TurnStock()
{
	if (!CanTurnStock())
		return false;
	_Push();
	fChange = Change();
	if (!fState.stock.empty()) {
		int32_t count = 0;
		while (count < fDrawCount && !fState.stock.empty()) {
			Slot slot = fState.stock.back();
			fState.stock.pop_back();
			slot.faceUp = true;
			fState.waste.push_back(slot);
			if (count == 0)
				fChange.firstCard = slot.card;
			count++;
		}
		fChange.kind = Change::kDraw;
		fChange.from = Pile(kPileStock);
		fChange.to = Pile(kPileWaste);
		fChange.count = count;
	} else {
		// Unlimited passes: the waste goes back, turned over, so its first
		// card is the stock's top again.
		fChange.kind = Change::kRecycle;
		fChange.from = Pile(kPileWaste);
		fChange.to = Pile(kPileStock);
		fChange.count = (int32_t)fState.waste.size();
		fChange.firstCard = fState.waste.back().card;
		while (!fState.waste.empty()) {
			Slot slot = fState.waste.back();
			fState.waste.pop_back();
			slot.faceUp = false;
			fState.stock.push_back(slot);
		}
		fState.passes++;
	}
	fState.idleTurns++;
	fState.moves++;
	return true;
}


bool
Game::CanLift(Pile from, int32_t index) const
{
	if (!from.IsValid() || from.kind == kPileStock)
		return false;
	const std::vector<Slot>& cards = PileCards(from);
	if (index < 0 || index >= (int32_t)cards.size())
		return false;
	if (from.kind != kPileColumn)
		return index == (int32_t)cards.size() - 1;
	// A face-up run; face-up cards in a column always form one.
	return cards[index].faceUp;
}


bool
Game::_Fits(int32_t card, Pile to, int32_t count) const
{
	const std::vector<Slot>& cards = PileCards(to);
	if (to.kind == kPileFoundation) {
		if (count != 1 || card_suit(card) != to.index)
			return false;
		return card_rank(card) == (int32_t)cards.size() + 1;
	}
	if (to.kind != kPileColumn)
		return false;
	if (cards.empty())
		return card_rank(card) == 13;
	const Slot& top = cards.back();
	return top.faceUp && card_is_red(top.card) != card_is_red(card)
		&& card_rank(top.card) == card_rank(card) + 1;
}


bool
Game::CanMove(Pile from, int32_t index, Pile to) const
{
	if (!to.IsValid() || from == to || !CanLift(from, index))
		return false;
	const std::vector<Slot>& cards = PileCards(from);
	return _Fits(cards[index].card, to, (int32_t)cards.size() - index);
}


bool
Game::Move(Pile from, int32_t index, Pile to)
{
	if (!CanMove(from, index, to))
		return false;
	_Push();
	std::vector<Slot>& source = _Cards(from);
	std::vector<Slot>& target = _Cards(to);
	fChange = Change();
	fChange.kind = Change::kMove;
	fChange.from = from;
	fChange.to = to;
	fChange.count = (int32_t)source.size() - index;
	fChange.firstCard = source[index].card;
	target.insert(target.end(), source.begin() + index, source.end());
	source.erase(source.begin() + index, source.end());
	if (from.kind == kPileColumn && !source.empty()
		&& !source.back().faceUp) {
		source.back().faceUp = true;
		fChange.turnedOver = true;
	}
	fState.idleTurns = 0;
	fState.moves++;
	return true;
}


Pile
Game::FoundationTarget(Pile from) const
{
	int32_t count = CountCards(from);
	if (count == 0 || from.kind == kPileFoundation)
		return Pile();
	Pile to(kPileFoundation, card_suit(TopCard(from)));
	return CanMove(from, count - 1, to) ? to : Pile();
}


Pile
Game::BestTarget(Pile from, int32_t index) const
{
	if (!CanLift(from, index))
		return Pile();
	const std::vector<Slot>& cards = PileCards(from);
	int32_t card = cards[index].card;
	if (index == (int32_t)cards.size() - 1 && from.kind != kPileFoundation) {
		Pile foundation(kPileFoundation, card_suit(card));
		if (CanMove(from, index, foundation))
			return foundation;
	}
	bool aloneKing = from.kind == kPileColumn && index == 0
		&& card_rank(card) == 13;
	for (int32_t i = 0; i < kColumnCount; i++) {
		Pile column(kPileColumn, i);
		if (!CanMove(from, index, column))
			continue;
		if (aloneKing && fState.columns[i].empty())
			continue;
		return column;
	}
	return Pile();
}


bool
Game::_IsUseful(Pile from, int32_t index, Pile to) const
{
	if (to.kind == kPileFoundation)
		return true;
	if (from.kind == kPileWaste)
		return true;
	if (from.kind == kPileFoundation)
		return false;
	// A column run: useful when it turns a card over, or empties the
	// column while a king waits for one. A king that already lies at the
	// bottom gains nothing from another place.
	if (index > 0)
		return !PileCards(from)[index - 1].faceUp;
	if (to.kind == kPileColumn && PileCards(to).empty())
		return false;
	return card_rank(PileCards(from)[0].card) != 13 && _KingWaits(from);
}


bool
Game::_KingWaits(Pile except) const
{
	// A king on top of the waste, or a king face up on face-down cards in
	// another column: an empty column lets it go there.
	int32_t waste = TopCard(Pile(kPileWaste));
	if (waste >= 0 && card_rank(waste) == 13)
		return true;
	for (int32_t i = 0; i < kColumnCount; i++) {
		if (except == Pile(kPileColumn, i))
			continue;
		const std::vector<Slot>& cards = fState.columns[i];
		for (size_t j = 1; j < cards.size(); j++) {
			if (cards[j].faceUp && !cards[j - 1].faceUp
				&& card_rank(cards[j].card) == 13)
				return true;
		}
	}
	return false;
}


int32_t
Game::_TurnsPerPass() const
{
	// Every card of the stock and the waste once on top of the waste: the
	// draws of a whole stock, and the turn that puts the waste back.
	int32_t cards = (int32_t)(fState.stock.size() + fState.waste.size());
	return (cards + fDrawCount - 1) / fDrawCount + 1;
}


bool
Game::FindHint(Pile& from, int32_t& index, Pile& to) const
{
	// The waste and the column tops to their foundation.
	Pile sources[1 + kColumnCount];
	int32_t sourceCount = 0;
	sources[sourceCount++] = Pile(kPileWaste);
	for (int32_t i = 0; i < kColumnCount; i++)
		sources[sourceCount++] = Pile(kPileColumn, i);
	for (int32_t i = 0; i < sourceCount; i++) {
		Pile target = FoundationTarget(sources[i]);
		if (target.kind != kPileNone) {
			from = sources[i];
			index = CountCards(sources[i]) - 1;
			to = target;
			return true;
		}
	}

	// A column's whole face-up run onto another column, when that turns a
	// card over; then the waste onto a column.
	for (int32_t i = 0; i < kColumnCount; i++) {
		Pile column(kPileColumn, i);
		const std::vector<Slot>& cards = PileCards(column);
		int32_t first = (int32_t)cards.size();
		while (first > 0 && cards[first - 1].faceUp)
			first--;
		if (first >= (int32_t)cards.size())
			continue;
		for (int32_t j = 0; j < kColumnCount; j++) {
			Pile target(kPileColumn, j);
			if (CanMove(column, first, target)
				&& _IsUseful(column, first, target)) {
				from = column;
				index = first;
				to = target;
				return true;
			}
		}
	}
	int32_t wasteCount = CountCards(Pile(kPileWaste));
	if (wasteCount > 0) {
		Pile target = BestTarget(Pile(kPileWaste), wasteCount - 1);
		if (target.kind == kPileColumn) {
			from = Pile(kPileWaste);
			index = wasteCount - 1;
			to = target;
			return true;
		}
	}

	// The stock, until a whole pass went by without a move: then turning
	// it on shows nothing new.
	if (CanTurnStock() && fState.idleTurns < _TurnsPerPass()) {
		from = Pile(kPileStock);
		index = CountCards(from) - 1;
		to = Pile();
		return true;
	}
	return false;
}


bool
Game::CanUndo() const
{
	return !fUndo.empty();
}


bool
Game::CanRedo() const
{
	return !fRedo.empty();
}


bool
Game::Undo()
{
	if (fUndo.empty())
		return false;
	fRedo.push_back(fState);
	fState = fUndo.back();
	fUndo.pop_back();
	fChange = Change();
	return true;
}


bool
Game::Redo()
{
	if (fRedo.empty())
		return false;
	fUndo.push_back(fState);
	fState = fRedo.back();
	fRedo.pop_back();
	fChange = Change();
	return true;
}


}	// namespace Klondike
