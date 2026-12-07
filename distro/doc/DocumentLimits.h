/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_DOCUMENT_LIMITS_H
#define _R5_DOCUMENT_LIMITS_H


#include <SupportDefs.h>

#include <stdint.h>


namespace BDocumentKit {


// How far a file from outside may push a reader. A normal document stays
// under these. Past a cap the reader clips or returns an error. It does
// not grow without a bound.
//
// kMaxDocumentBytes is the cap BDocument::Unflatten already shipped with
// (512 MiB). A file saved before this change still opens.

const uint32	kMaxDocumentBytes = 512u * 1024u * 1024u;
const uint32	kMaxStyledTextBytes = 64u * 1024u * 1024u;
const uint64	kMaxZipPartBytes = 32ull * 1024ull * 1024ull;
// document.xml and content.xml. A long Word table is larger than the
// other parts, and it does not share the picture budget.
const uint64	kMaxZipMainBytes = 128ull * 1024ull * 1024ull;
const uint64	kMaxZipImageBytes = 64ull * 1024ull * 1024ull;
const uint64	kMaxZipTotalBytes = 256ull * 1024ull * 1024ull;
const int32		kMaxNestingDepth = 256;
const int32		kMaxFlowDepth = 16;
const int32		kMaxTableRows = 10000;
const int32		kMaxTableColumns = 64;
const int32		kMaxTableCells = 50000;
const int32		kMaxSpaceRun = 4096;
const int32		kMaxParagraphChars = 1024 * 1024;
const int32		kMaxTocParagraphs = 256;
const int32		kMaxTabStops = 64;
// Sections of one document (a translator reads the rest into the last).
const int32		kMaxSections = 1000;
// What a translator keeps of a file as it was read (BDocument::AddKept(),
// AddKeptPart()): markup and package parts together.
const uint64	kMaxKeptBytes = 64ull * 1024ull * 1024ull;
const int32		kMaxKeptParts = 1000;
// Entries of one table of a document: styles, lists, links, bookmarks,
// notes, changes, comments, kept items and equations. Reading a table from
// a file takes longer with each entry; past this many it would take
// seconds (review 2.14).
const int32		kMaxSharedEntries = 32768;
// Equations of one document (BDocument::AddEquation()); their Office Math
// counts toward kMaxKeptBytes.
const int32		kMaxEquations = kMaxSharedEntries;


inline bool
finite_in(float value, float low, float high)
{
	return value >= low && value <= high;
}


inline float
finite_or(float value, float low, float high, float fallback)
{
	return finite_in(value, low, high) ? value : fallback;
}


inline int32
clamp_count(int32 count, int32 limit)
{
	if (count < 0)
		return 0;
	if (count > limit)
		return limit;
	return count;
}


inline bool
table_fits(int32 rows, int32 columns)
{
	if (rows < 1 || columns < 1 || rows > kMaxTableRows
		|| columns > kMaxTableColumns)
		return false;
	return (int64)rows * (int64)columns <= (int64)kMaxTableCells;
}


// `room` bytes of `text` that end on a character. A cap in the middle of
// a UTF-8 sequence stops before that sequence.
inline int32
utf8_prefix(const char* text, int32 length, int32 room)
{
	if (text == NULL || length <= 0 || room <= 0)
		return 0;
	if (length <= room)
		return length;
	while (room > 0 && ((uint8)text[room] & 0xc0) == 0x80)
		room--;
	return room;
}


}	// namespace BDocumentKit


#endif	// _R5_DOCUMENT_LIMITS_H
