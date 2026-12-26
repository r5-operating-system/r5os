/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The four ways in which the files of the game are packed. Each call
 * returns false when the data is damaged; what it wrote is then of no use.
 */
#ifndef REDROCKS_UNPACK_H
#define REDROCKS_UNPACK_H


#include "Bytes.h"


// No file of the game is larger than this when it is unpacked.
static const size_t kMaxUnpacked = 1024 * 1024;


// The picture files: a dictionary packer with codes of 9 to 12 bits.
bool					unpack_lzw(const Bytes& packed, Bytes& out);

// The levels: runs of 16-bit words.
bool					unpack_words(const Bytes& packed, Bytes& out);

// The full pictures: runs of bytes.
bool					unpack_runs(const Bytes& packed, Bytes& out);

// The program file, packed with PKLITE 1.5 for large programs. `start` is
// where the packed data begins, `size` what comes out.
bool					unpack_program(const Bytes& packed, size_t start,
							size_t size, Bytes& out);


#endif	// REDROCKS_UNPACK_H
