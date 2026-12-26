/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Lights Off.
 */


#include "LightGame.h"

#include <algorithm>
#include <bitset>

#include "PuzzleData.h"


namespace {


int32_t
count_bits(uint64_t bits)
{
	return (int32_t)std::bitset<64>(bits).count();
}


// Every press turns the same lights whenever it comes, so a puzzle is a set
// of linear equations modulo 2: this solves them for one side.
class Solver {
public:
	Solver(int32_t side)
	{
		std::fill(fLights, fLights + 64, (uint64_t)0);
		std::fill(fPresses, fPresses + 64, (uint64_t)0);
		std::vector<uint64_t> quiet;
		for (int32_t i = 0; i < side * side; i++) {
			uint64_t lights = Puzzles::press_mask(side, i);
			uint64_t presses = (uint64_t)1 << i;
			if (_Reduce(lights, presses)) {
				// These presses together change nothing.
				quiet.push_back(presses);
				continue;
			}
			const int32_t top = _Top(lights);
			fLights[top] = lights;
			fPresses[top] = presses;
		}
		// Every sum of quiet patterns is quiet too: 16 on a side of 4, four
		// on a side of 5 and only the empty one on the other sides.
		fQuiet.push_back(0);
		for (size_t i = 0; i < quiet.size(); i++) {
			const size_t count = fQuiet.size();
			for (size_t j = 0; j < count; j++)
				fQuiet.push_back(fQuiet[j] ^ quiet[i]);
		}
	}

	int32_t FewestMoves(uint64_t lights) const
	{
		uint64_t presses = 0;
		if (!_Reduce(lights, presses))
			return -1;
		return FewestOf(presses);
	}

	// The fewest presses that do the same as these.
	int32_t FewestOf(uint64_t presses) const
	{
		int32_t fewest = 64;
		for (size_t i = 0; i < fQuiet.size(); i++)
			fewest = std::min(fewest, count_bits(presses ^ fQuiet[i]));
		return fewest;
	}

private:
	static int32_t _Top(uint64_t bits)
	{
		int32_t top = 63;
		while ((bits >> top & 1) == 0)
			top--;
		return top;
	}

	// True when nothing is left of `lights`.
	bool _Reduce(uint64_t& lights, uint64_t& presses) const
	{
		while (lights != 0) {
			const int32_t top = _Top(lights);
			if (fLights[top] == 0)
				return false;
			lights ^= fLights[top];
			presses ^= fPresses[top];
		}
		return true;
	}

	uint64_t				fLights[64];
	uint64_t				fPresses[64];
	std::vector<uint64_t>	fQuiet;
};


// splitmix64
uint64_t
next_random(uint64_t& state)
{
	uint64_t value = state += 0x9e3779b97f4a7c15ULL;
	value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
	value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
	return value ^ (value >> 31);
}


struct Pack {
	const char*		key;
	const uint32_t*	lights;
	int32_t			size;
	int32_t			moves;
		// 0: six for the first five levels, then one more every five
};

const Pack kPacks[Puzzles::kPackCount] = {
	{ "Classic", kClassicPack, 50, 0 },
	{ "Six move puzzles", kSixPack, 100, 6 },
	{ "Seven move puzzles", kSevenPack, 100, 7 },
	{ "Eight move puzzles", kEightPack, 100, 8 },
	{ "Nine move puzzles", kNinePack, 100, 9 },
	{ "Ten move puzzles", kTenPack, 100, 10 },
	{ "Eleven move puzzles", kElevenPack, 100, 11 },
	{ "Twelve move puzzles", kTwelvePack, 100, 12 },
	{ "Thirteen move puzzles", kThirteenPack, 100, 13 },
	{ "Fourteen move puzzles", kFourteenPack, 100, 14 },
	{ "Fifteen move puzzles", kFifteenPack, 100, 15 }
};


}	// namespace


LightGame::LightGame()
	:
	fSide(kMinSide),
	fStart(0),
	fLights(0),
	fAt(0)
{
}


void
LightGame::Start(int32_t side, uint64_t lights)
{
	fSide = std::max((int32_t)kMinSide, std::min(side, (int32_t)kMaxSide));
	if (fSide < 8)
		lights &= ((uint64_t)1 << (fSide * fSide)) - 1;
	fStart = lights;
	fLights = lights;
	fMoves.clear();
	fAt = 0;
}


bool
LightGame::Restore(int32_t side, uint64_t lights, const uint8_t* moves,
	size_t count, int32_t at)
{
	if (side < kMinSide || side > kMaxSide || count > (size_t)kMaxMoves
		|| at < 0 || (size_t)at > count
		|| (side < 8 && lights >> (side * side) != 0))
		return false;
	uint64_t now = lights;
	for (size_t i = 0; i < count; i++) {
		if (moves[i] >= side * side)
			return false;
		if ((int32_t)i < at)
			now ^= Puzzles::press_mask(side, moves[i]);
	}
	if (now == 0)
		return false;
		// solved: a game that is over is not kept
	Start(side, lights);
	fMoves.assign(moves, moves + count);
	fAt = at;
	fLights = now;
	return true;
}


bool
LightGame::IsOn(int32_t index) const
{
	return index >= 0 && index < CountLights() && (fLights >> index & 1) != 0;
}


bool
LightGame::Press(int32_t index)
{
	if (index < 0 || index >= CountLights() || IsSolved())
		return false;
	if (fAt > 0 && fMoves[fAt - 1] == index)
		return Undo();
	if (fAt >= kMaxMoves)
		return false;
	fMoves.resize(fAt);
	fMoves.push_back((uint8_t)index);
	fLights ^= Puzzles::press_mask(fSide, index);
	fAt++;
	return true;
}


bool
LightGame::Undo()
{
	if (fAt == 0)
		return false;
	fAt--;
	fLights ^= Puzzles::press_mask(fSide, fMoves[fAt]);
	return true;
}


bool
LightGame::Redo()
{
	if (!CanRedo())
		return false;
	fLights ^= Puzzles::press_mask(fSide, fMoves[fAt]);
	fAt++;
	return true;
}


bool
LightGame::Restart()
{
	bool changed = false;
	while (Undo())
		changed = true;
	return changed;
}


bool
LightGame::Restore()
{
	bool changed = false;
	while (Redo())
		changed = true;
	return changed;
}


// #pragma mark - puzzles


const char*
Puzzles::pack_key(int32_t pack)
{
	return pack >= 0 && pack < kPackCount ? kPacks[pack].key : NULL;
}


int32_t
Puzzles::pack_size(int32_t pack)
{
	return pack >= 0 && pack < kPackCount ? kPacks[pack].size : 0;
}


uint64_t
Puzzles::pack_lights(int32_t pack, int32_t level)
{
	return level >= 0 && level < pack_size(pack)
		? kPacks[pack].lights[level] : 0;
}


int32_t
Puzzles::pack_moves(int32_t pack, int32_t level)
{
	if (level < 0 || level >= pack_size(pack))
		return 0;
	return kPacks[pack].moves != 0 ? kPacks[pack].moves : 6 + level / 5;
}


int32_t
Puzzles::random_levels(int32_t side)
{
	// On a side of 4 and 5 no puzzle takes more. On the others the last
	// one would be every light once, so it is left out.
	static const int32_t kLevels[] = { 8, 7, 15, 35, 48, 63 };
	if (side < LightGame::kMinSide || side > LightGame::kMaxSide)
		return 0;
	return kLevels[side - LightGame::kMinSide];
}


uint64_t
Puzzles::press_mask(int32_t side, int32_t index)
{
	if (side < LightGame::kMinSide || side > LightGame::kMaxSide || index < 0
		|| index >= side * side) {
		return 0;
	}
	const int32_t column = index % side;
	uint64_t mask = (uint64_t)1 << index;
	if (column > 0)
		mask |= (uint64_t)1 << (index - 1);
	if (column < side - 1)
		mask |= (uint64_t)1 << (index + 1);
	if (index >= side)
		mask |= (uint64_t)1 << (index - side);
	if (index < side * (side - 1))
		mask |= (uint64_t)1 << (index + side);
	return mask;
}


int32_t
Puzzles::fewest_moves(int32_t side, uint64_t lights)
{
	if (side < LightGame::kMinSide || side > LightGame::kMaxSide
		|| (side < 8 && lights >> (side * side) != 0))
		return -1;
	return Solver(side).FewestMoves(lights);
}


uint64_t
Puzzles::random_puzzle(int32_t side, int32_t moves, uint64_t seed)
{
	side = std::max((int32_t)LightGame::kMinSide,
		std::min(side, (int32_t)LightGame::kMaxSide));
	moves = std::max((int32_t)1, std::min(moves, random_levels(side)));
	const Solver solver(side);
	const int32_t count = side * side;
	uint8_t order[64];
	for (int32_t i = 0; i < count; i++)
		order[i] = (uint8_t)i;
	while (true) {
		// Press that many different lights. On a side of 4 and 5 the same
		// can sometimes be done with fewer; then again. Every level has
		// puzzles, so this ends (the test counts how soon).
		uint64_t presses = 0;
		uint64_t lights = 0;
		for (int32_t i = 0; i < moves; i++) {
			std::swap(order[i], order[i + next_random(seed) % (count - i)]);
			presses |= (uint64_t)1 << order[i];
			lights ^= press_mask(side, order[i]);
		}
		if (solver.FewestOf(presses) == moves)
			return lights;
	}
}
