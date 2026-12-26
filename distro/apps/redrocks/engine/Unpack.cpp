/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Unpacking the files of the game.
 */


#include "Unpack.h"


namespace {


// #pragma mark - the picture files


const int kFirstWidth = 9;
const int kLastWidth = 12;
const uint32_t kClearCode = 256;
const uint32_t kEndCode = 257;
const uint32_t kFirstString = 258;
const uint32_t kMaxStrings = 1 << kLastWidth;


// Codes of a changing width, the highest bit first.
class CodeReader {
public:
	CodeReader(ByteReader& bytes)
		:
		fBytes(bytes),
		fBits(0),
		fCount(0)
	{
	}

	bool Read(int width, uint32_t& code)
	{
		while (fCount < width) {
			fBits = fBits << 8 | fBytes.U8();
			fCount += 8;
			if (!fBytes.IsGood())
				return false;
		}
		fCount -= width;
		code = fBits >> fCount & ((1u << width) - 1);
		return true;
	}

private:
	ByteReader&	fBytes;
	uint32_t	fBits;
	int			fCount;
};


// Every string is an earlier string and one byte more.
struct StringTable {
	uint16_t	before[kMaxStrings];
	uint8_t		last[kMaxStrings];
	uint16_t	length[kMaxStrings];
	uint32_t	next;

	StringTable()
	{
		for (uint32_t i = 0; i < kMaxStrings; i++) {
			before[i] = 0;
			last[i] = (uint8_t)i;
			length[i] = 1;
		}
		next = kFirstString;
	}

	uint8_t First(uint32_t code) const
	{
		while (code >= kFirstString) {
			// A code has at most kLastWidth bits, so it is in the table.
			// cppcheck-suppress arrayIndexOutOfBoundsCond
			code = before[code];
		}
		return last[code];
	}

	void Add(uint32_t previous, uint8_t byte)
	{
		if (next >= kMaxStrings)
			return;
		before[next] = (uint16_t)previous;
		last[next] = byte;
		length[next] = (uint16_t)(length[previous] + 1);
		next++;
	}

	void Write(uint32_t code, Bytes& out) const
	{
		const size_t start = out.size();
		out.resize(start + length[code]);
		for (size_t i = length[code]; i > 0; i--) {
			out[start + i - 1] = last[code];
			code = before[code];
		}
	}
};


// #pragma mark - the program file


// The control bits come in words between the bytes of the data. The next
// word is read as soon as the last bit of this one is used.
class ControlBits {
public:
	ControlBits(ByteReader& bytes)
		:
		fBytes(bytes),
		fWord(bytes.U16()),
		fLeft(16)
	{
	}

	uint32_t Next()
	{
		const uint32_t bit = fWord & 1;
		fWord >>= 1;
		if (--fLeft == 0) {
			fWord = fBytes.U16();
			fLeft = 16;
		}
		return bit;
	}

private:
	ByteReader&	fBytes;
	uint32_t	fWord;
	int			fLeft;
};


// A row of codes that follow each other in number: `count` codes of `bits`
// bits from `code` on stand for `value` and up.
struct CodeRow {
	int			bits;
	uint32_t	code;
	int			count;
	int			value;
};

const int kLongLength = -1;
	// a byte with the length follows

const CodeRow kLengthCodes[] = {
	{ 2, 0x02, 2, 2 },
	{ 3, 0x00, 1, 4 },
	{ 4, 0x02, 3, 5 },
	{ 5, 0x0a, 3, 8 },
	{ 6, 0x1a, 2, 11 },
	{ 6, 0x1c, 1, kLongLength },
	{ 7, 0x3a, 3, 13 },
	{ 8, 0x7a, 3, 16 },
	{ 9, 0xfa, 6, 19 }
};

const CodeRow kDistanceCodes[] = {
	{ 1, 0x01, 1, 0 },
	{ 4, 0x00, 2, 1 },
	{ 5, 0x04, 4, 3 },
	{ 6, 0x10, 7, 7 },
	{ 7, 0x2e, 18, 14 }
};

const int kLongestCode = 9;
const int kNothing = 254;
const int kEnd = 255;
const int kLongBase = 25;


template<size_t kCount>
bool
read_code(ControlBits& control, const CodeRow (&rows)[kCount], int& value)
{
	uint32_t code = 0;
	for (int bits = 1; bits <= kLongestCode; bits++) {
		code = code << 1 | control.Next();
		for (size_t i = 0; i < kCount; i++) {
			if (rows[i].bits == bits && code >= rows[i].code
				&& code < rows[i].code + rows[i].count) {
				value = rows[i].value + (int)(code - rows[i].code);
				return true;
			}
		}
	}
	return false;
}


}	// namespace


// #pragma mark -


bool
unpack_lzw(const Bytes& packed, Bytes& out)
{
	ByteReader bytes(packed);
	const uint32_t size = bytes.U32();
	const uint32_t widest = bytes.U16();
	out.clear();
	if (!bytes.IsGood() || size > kMaxUnpacked || widest != kLastWidth)
		return false;
	out.reserve(size);

	CodeReader codes(bytes);
	std::vector<StringTable> memory(1);
	StringTable& strings = memory[0];
	int width = kFirstWidth;
	bool first = true;
	uint32_t previous = 0;
	while (true) {
		uint32_t code;
		if (!codes.Read(width, code))
			return out.size() == size;
		if (code == kEndCode)
			return out.size() == size;
		if (code == kClearCode) {
			strings.next = kFirstString;
			width = kFirstWidth;
			first = true;
			continue;
		}
		if (first) {
			if (code > 255)
				return false;
			first = false;
		} else {
			if (code > strings.next
				|| (code == strings.next && strings.next == kMaxStrings))
				return false;
			// The string that is made now may be the one that is meant.
			strings.Add(previous,
				strings.First(code == strings.next ? previous : code));
		}
		if (out.size() + strings.length[code] > size)
			return false;
		strings.Write(code, out);
		previous = code;
		// One code earlier than elsewhere.
		if (width < kLastWidth && strings.next == (1u << width) - 1)
			width++;
	}
}


bool
unpack_words(const Bytes& packed, Bytes& out)
{
	const uint16_t kRun = 0xfefe;
	ByteReader bytes(packed);
	const uint32_t size = bytes.U32();
	out.clear();
	if (!bytes.IsGood() || size > kMaxUnpacked || size % 2 != 0)
		return false;
	out.reserve(size);
	while (out.size() < size) {
		uint32_t count = 1;
		uint16_t value = bytes.U16();
		if (value == kRun) {
			count = bytes.U16();
			value = bytes.U16();
		}
		if (!bytes.IsGood() || count > (size - out.size()) / 2)
			return false;
		for (uint32_t i = 0; i < count; i++) {
			out.push_back((uint8_t)value);
			out.push_back((uint8_t)(value >> 8));
		}
	}
	return true;
}


bool
unpack_runs(const Bytes& packed, Bytes& out)
{
	ByteReader bytes(packed);
	const uint32_t size = bytes.U32();
	out.clear();
	if (!bytes.IsGood() || size > kMaxUnpacked)
		return false;
	out.reserve(size);
	while (out.size() < size) {
		const uint8_t head = bytes.U8();
		const bool copy = head >= 128;
		const int count = copy ? head - 127 : head + 3;
		const uint8_t value = copy ? 0 : bytes.U8();
		for (int i = 0; i < count && out.size() < size; i++)
			out.push_back(copy ? bytes.U8() : value);
		if (!bytes.IsGood())
			return false;
	}
	// The last run may go past the end; it is cut off there.
	return true;
}


bool
unpack_program(const Bytes& packed, size_t start, size_t size, Bytes& out)
{
	ByteReader bytes(packed, start);
	ControlBits control(bytes);
	out.clear();
	if (size > kMaxUnpacked)
		return false;
	out.reserve(size);
	while (bytes.IsGood()) {
		if (control.Next() == 0) {
			if (out.size() == size)
				return false;
			out.push_back(bytes.U8());
			continue;
		}
		int length;
		if (!read_code(control, kLengthCodes, length))
			return false;
		if (length == kLongLength) {
			const int more = bytes.U8();
			if (more == kEnd)
				return bytes.IsGood() && out.size() == size;
			if (more == kNothing)
				continue;
			length = kLongBase + more;
		}
		int high = 0;
		if (length != 2 && !read_code(control, kDistanceCodes, high))
			return false;
		const size_t distance = (size_t)high << 8 | bytes.U8();
		if (!bytes.IsGood() || distance == 0 || distance > out.size()
			|| size - out.size() < (size_t)length)
			return false;
		for (int i = 0; i < length; i++)
			out.push_back(out[out.size() - distance]);
	}
	return false;
}
