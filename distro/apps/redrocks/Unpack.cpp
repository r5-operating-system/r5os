/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the two packing methods of the game's data files.
 */


#include "Unpack.h"


namespace RedRocks {


namespace {


const uint16_t kRepeatMark = 0xFEFE;

const uint32_t kFirstWidth = 9;
const uint32_t kLastWidth = 12;
const uint32_t kCodeCount = 1 << kLastWidth;
const uint32_t kEndCode = 257;
const uint32_t kFirstFree = 258;
	// 0 to 255 stand for themselves, 256 and 257 are control codes


// Codes of a growing width out of a run of bytes, the high bit first.
class CodeReader {
public:
	CodeReader(const ByteVector& data, size_t offset)
		:
		fData(data),
		fOffset(offset),
		fBits(0),
		fCount(0)
	{
	}

	bool Next(uint32_t width, uint32_t& code)
	{
		while (fCount < width) {
			if (fOffset >= fData.size())
				return false;
			fBits = (fBits << 8) | fData[fOffset++];
			fCount += 8;
		}
		fCount -= width;
		code = (fBits >> fCount) & ((1u << width) - 1);
		return true;
	}

private:
	const ByteVector&	fData;
	size_t				fOffset;
	uint32_t			fBits;
	uint32_t			fCount;
};


// The strings met so far: each is an earlier one plus a byte.
class StringTable {
public:
	StringTable()
		:
		fNext(kFirstFree)
	{
		for (uint32_t i = 0; i < kCodeCount; i++) {
			fPrevious[i] = 0;
			fLast[i] = (uint8_t)i;
			fLength[i] = 1;
		}
	}

	uint32_t Next() const { return fNext; }

	bool Knows(uint32_t code) const
	{
		return code < 256 || (code >= kFirstFree && code < fNext);
	}

	void Add(uint32_t previous, uint8_t last)
	{
		if (fNext >= kCodeCount)
			return;
		fPrevious[fNext] = (uint16_t)previous;
		fLast[fNext] = last;
		fLength[fNext] = fLength[previous] + 1;
		fNext++;
	}

	uint8_t First(uint32_t code) const
	{
		while (code >= kFirstFree && code < kCodeCount)
			code = fPrevious[code];
		return (uint8_t)code;
	}

	void Append(uint32_t code, ByteVector& bytes) const
	{
		size_t end = bytes.size() + fLength[code];
		bytes.resize(end);
		while (code >= kFirstFree && code < kCodeCount) {
			bytes[--end] = fLast[code];
			code = fPrevious[code];
		}
		bytes[--end] = (uint8_t)code;
	}

private:
	uint16_t	fPrevious[kCodeCount];
	uint8_t		fLast[kCodeCount];
	uint32_t	fLength[kCodeCount];
	uint32_t	fNext;
};


}	// namespace


bool
unpack_words(const ByteVector& packed, size_t maxWords,
	std::vector<uint16_t>& words)
{
	words.clear();
	ByteReader reader(packed);
	uint32_t size = reader.Long(0);
	if (!reader.Has(0, 4) || (size & 1) != 0 || size / 2 > maxWords)
		return false;

	size_t count = size / 2;
	words.reserve(count);
	size_t offset = 4;
	while (words.size() < count) {
		if (!reader.Has(offset, 2))
			return false;
		uint16_t word = reader.Word(offset);
		offset += 2;
		if (word != kRepeatMark) {
			words.push_back(word);
			continue;
		}
		if (!reader.Has(offset, 4))
			return false;
		size_t repeat = reader.Word(offset);
		if (repeat > count - words.size())
			return false;
		words.insert(words.end(), repeat, reader.Word(offset + 2));
		offset += 4;
	}
	return true;
}


bool
unpack_lzw(const ByteVector& packed, size_t maxSize, ByteVector& bytes)
{
	bytes.clear();
	ByteReader reader(packed);
	uint32_t size = reader.Long(0);
	if (!reader.Has(0, 6) || size > maxSize || reader.Word(4) != kLastWidth)
		return false;

	bytes.reserve(size + kCodeCount);
	CodeReader codes(packed, 6);
	StringTable strings;
	uint32_t width = kFirstWidth;
	uint32_t previous = 0;
	bool first = true;
	while (bytes.size() < size) {
		uint32_t code;
		if (!codes.Next(width, code) || code == kEndCode)
			return false;
		if (first) {
			if (!strings.Knows(code))
				return false;
			strings.Append(code, bytes);
			first = false;
		} else if (strings.Knows(code)) {
			strings.Append(code, bytes);
			strings.Add(previous, strings.First(code));
		} else if (code == strings.Next() && code < kCodeCount) {
			// The string that is being made right now: the previous one and
			// its own first byte.
			strings.Add(previous, strings.First(previous));
			strings.Append(code, bytes);
		} else
			return false;
		previous = code;
		if (strings.Next() + 1 >= (1u << width) && width < kLastWidth)
			width++;
	}
	bytes.resize(size);
	return true;
}


}	// namespace RedRocks
