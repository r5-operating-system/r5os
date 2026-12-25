/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: what the game keeps in its program.
 */


#include "ProgramFile.h"

#include "StubMachine.h"

#include <string.h>


namespace TinRocket {


namespace {


// Where the tables are in the unpacked program.
const size_t kTileTableAt = 0x1340A;
const size_t kPointsAt = 0x1538E;
const size_t kStatueTextAt = 0x15398;
const size_t kStatueTextEnd = 0x15777;
const size_t kProgramSize = 0x18000;
	// enough for all of them

const size_t kMaxFile = 512 * 1024;


uint32_t
header_word(const ByteReader& file, int32_t index)
{
	return file.Word(index * 2);
}


}	// namespace


// #pragma mark - TileTable


TileTable::TileTable()
{
	memset(fValues, 0, sizeof(fValues));
	memset(fFirstPicture, 0, sizeof(fFirstPicture));
}


bool
TileTable::Load(const ByteReader& program, size_t offset)
{
	if (!program.Has(offset, kColumnCount * kTileCount * 2))
		return false;
	for (int32_t column = 0; column < kColumnCount; column++) {
		for (int32_t tile = 0; tile < kTileCount; tile++) {
			int16_t value = (int16_t)program.Word(offset);
			offset += 2;
			// Another version of the program has other bytes here.
			bool valid = column == kAnimation
				? value == 1 || value == 2 || value == 4
				: column == kAction ? value >= kTileInFront
					&& value <= kTileLastAction
				: value >= kTopOpen && value <= kTopIce;
			if (!valid)
				return false;
			fValues[column][tile] = value;
		}
	}

	// Tiles that move are kept in groups of two or four after each other.
	for (int32_t tile = 0; tile < kTileCount;) {
		int32_t count = fValues[kAnimation][tile];
		if (count > kTileCount - tile)
			return false;
		for (int32_t i = 0; i < count; i++) {
			fFirstPicture[tile + i] = (int16_t)tile;
			fValues[kAnimation][tile + i] = (int16_t)count;
		}
		tile += count;
	}
	return true;
}


int32_t
TileTable::_Value(int32_t column, int32_t tile) const
{
	return tile >= 0 && tile < kTileCount ? fValues[column][tile] : 0;
}


int32_t
TileTable::Action(int32_t tile) const
{
	return _Value(kAction, tile);
}


int32_t
TileTable::Side(TileSide side, int32_t tile) const
{
	return _Value(kFirstSide + side, tile);
}


bool
TileTable::IsOpen(int32_t tile) const
{
	return tile >= 0 && tile < kTileCount && Side(kSideTop, tile) == 0
		&& Side(kSideRight, tile) == 0 && Side(kSideBottom, tile) == 0
		&& Side(kSideLeft, tile) == 0;
}


int32_t
TileTable::Picture(int32_t tile, uint32_t phase) const
{
	if (tile < 0 || tile >= kTileCount)
		return tile;
	int32_t first = fFirstPicture[tile];
	return first + (int32_t)((tile - first + phase)
		% (uint32_t)fValues[kAnimation][tile]);
}


// #pragma mark - ProgramFile


bool
ProgramFile::Load(const ByteVector& file)
{
	ByteVector data;
	if (!_Unpack(file, data))
		return false;
	ByteReader program(data);
	if (!fTiles.Load(program, kTileTableAt))
		return false;
	for (int32_t i = 0; i < 5; i++) {
		fPoints[i] = program.Word(kPointsAt + i * 2);
		if (fPoints[i] == 0 || fPoints[i] > 10000)
			return false;
	}
	_LoadStatueTexts(program);
	return true;
}


int32_t
ProgramFile::PointsFor(int32_t action) const
{
	if (action < kTileFirstPoints || action > kTileLastPoints)
		return 0;
	return fPoints[action - kTileFirstPoints];
}


const std::string&
ProgramFile::StatueText(int32_t index) const
{
	if (index < 0 || (size_t)index >= fStatueTexts.size())
		return fNoText;
	return fStatueTexts[index];
}


bool
ProgramFile::_Unpack(const ByteVector& file, ByteVector& program) const
{
	// The header of a DOS program, in 16 bit words: 1 and 2 are the size,
	// 3 and 12 the places that hold a segment, 4 the size of the header, 7
	// and 8 the stack, 10 and 11 the start.
	ByteReader reader(file);
	if (!reader.Has(0, 28) || file.size() > kMaxFile || file[0] != 'M'
		|| file[1] != 'Z')
		return false;
	size_t header = header_word(reader, 4) * 16;
	size_t size = header_word(reader, 2) * 512;
	if (header_word(reader, 1) != 0 && size >= 512)
		size -= 512 - (header_word(reader, 1) & 511);
	if (size > file.size())
		size = file.size();
	if (header >= size)
		return false;

	static const char kPacked[] = "PKLITE";
	if (!reader.Has(30, sizeof(kPacked) - 1)
		|| memcmp(&file[30], kPacked, sizeof(kPacked) - 1) != 0) {
		// Unpacked already, by the person.
		program.assign(file.begin() + header, file.begin() + size);
		program.resize(kProgramSize, 0);
		return true;
	}

	StubMachine machine;
	const uint16_t load = StubMachine::kLoadSegment;
	const uint16_t prefix = load - 0x10;
	ByteVector& memory = machine.Memory();
	const size_t start = StubMachine::Address(load, 0);
	if (size - header > memory.size() - start)
		return false;
	memcpy(&memory[start], &file[header], size - header);

	for (uint32_t i = 0; i < header_word(reader, 3); i++) {
		size_t entry = header_word(reader, 12) + i * 4;
		if (!reader.Has(entry, 4))
			return false;
		uint32_t place = StubMachine::Address(
			(uint16_t)(load + reader.Word(entry + 2)), reader.Word(entry));
		if (place + 1 >= memory.size())
			return false;
		uint16_t value = (uint16_t)(ByteReader(memory).Word(place) + load);
		memory[place] = (uint8_t)value;
		memory[place + 1] = (uint8_t)(value >> 8);
	}

	// The prefix says how much memory there is, up to 640 KB.
	const size_t top = StubMachine::Address(prefix, 2);
	memory[top] = 0x00;
	memory[top + 1] = 0xA0;
	machine.SetSegment(StubMachine::kDS, prefix);
	machine.SetSegment(StubMachine::kES, prefix);
	machine.SetSegment(StubMachine::kSS,
		(uint16_t)(load + header_word(reader, 7)));
	machine.SetRegister(StubMachine::kSP, (uint16_t)header_word(reader, 8));
	machine.SetSegment(StubMachine::kCS,
		(uint16_t)(load + header_word(reader, 11)));
	machine.SetStart((uint16_t)header_word(reader, 10));
	if (!machine.Run())
		return false;
	program.assign(memory.begin() + start,
		memory.begin() + start + kProgramSize);
	return true;
}


void
ProgramFile::_LoadStatueTexts(const ByteReader& program)
{
	// Lines filled up with spaces, each closed by a zero. A text begins with
	// two lines that say who speaks, then an empty one.
	std::vector<std::string> lines;
	std::string line;
	for (size_t at = kStatueTextAt; at < kStatueTextEnd; at++) {
		uint8_t byte = program.Byte(at);
		if (byte >= ' ' && byte < 127) {
			line += (char)byte;
			continue;
		}
		if (byte != 0)
			continue;
		size_t length = line.find_last_not_of(' ');
		line.erase(length == std::string::npos ? 0 : length + 1);
		lines.push_back(line);
		line.clear();
	}

	while (!lines.empty() && lines.back().empty())
		lines.pop_back();

	fStatueTexts.clear();
	for (size_t i = 0; i < lines.size(); i++) {
		if (i == 0 || (i + 2 < lines.size() && lines[i + 2].empty()))
			fStatueTexts.push_back(lines[i]);
		else
			fStatueTexts.back() += "\n" + lines[i];
	}
}


}	// namespace TinRocket
