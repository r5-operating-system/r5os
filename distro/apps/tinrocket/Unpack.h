/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the two packing methods of the game's data files. Both take
 * the largest size the caller accepts, so a damaged file cannot ask for more
 * memory than a real one needs.
 */
#ifndef UNPACK_H
#define UNPACK_H


#include "ByteReader.h"


namespace TinRocket {


// Level maps: a 32 bit size in bytes, then 16 bit words, where 0xFEFE is
// followed by a count and the word to repeat. False when the size is odd,
// over `maxWords`, or the data ends early.
bool unpack_words(const ByteVector& packed, size_t maxWords,
	std::vector<uint16_t>& words);

// Pictures: a 32 bit size, the largest code width (12), then LZW codes from
// 9 bits up, the high bit first. False when the data is not that, is over
// `maxSize`, or ends early.
bool unpack_lzw(const ByteVector& packed, size_t maxSize, ByteVector& bytes);


}	// namespace TinRocket


#endif	// UNPACK_H
