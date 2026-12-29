/*
 * Copyright 2008 Ralf Schülke, ralf.schuelke@googlemail.com.
 * Copyright 2014 Haiku, Inc. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 * SPDX-License-Identifier: MIT
 *
 * Authors:
 *		Ralf Schülke, ralf.schuelke@googlemail.com
 *		John Scipione, jscipione@gmail.com
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work. MemoryIcons::Load() is Haiku's
 * Pairs::_GetVectorIcons() (src/apps/pairs/Pairs.cpp), renamed and
 * returning a status; the lines outside the snippets are Haiku's as they
 * are. R5 keeps the icons in a vector of its own, drops an icon that
 * cannot be drawn, and asks for as many as the largest board needs.
 */


#include "MemoryIcons.h"

#include <MimeType.h>
#include <Message.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Bitmap.h>

#include <R5Icons.h>

#include <set>

#include "MemoryPlay.h"


static const size_t kMinIconCount = MemoryPlay::kMaxPairs;
	// Expert, 8 x 8, needs 32 different pictures (Haiku asked for 64)
static const size_t kMaxIconCount = 384;
	// Haiku's limit: enough to choose from
static const float kTrySide = 32;
	// an icon is drawn once at this size to see that it can be drawn


MemoryIcons::MemoryIcons()
{
}


MemoryIcons::~MemoryIcons()
{
	for (size_t i = 0; i < fIcons.size(); i++)
		delete[] fIcons[i].data;
}


int32
MemoryIcons::CountIcons() const
{
	return (int32)fIcons.size();
}


const uint8*
MemoryIcons::IconData(int32 index, size_t* size) const
{
	if (index < 0 || (size_t)index >= fIcons.size()) {
		if (size != NULL)
			*size = 0;
		return NULL;
	}
	if (size != NULL)
		*size = fIcons[index].size;
	return fIcons[index].data;
}


/*static*/ bool
MemoryIcons::_CanDraw(const uint8* data, size_t size)
{
	// The cards draw each icon with r5_vector_icon_bitmap() at their own
	// size; data that it cannot read would leave a face empty.
	BBitmap* bitmap = r5_vector_icon_bitmap(data, size, kTrySide);
	bool drawn = bitmap != NULL && bitmap->InitCheck() == B_OK;
	delete bitmap;
	return drawn;
}
// SPDX-SnippetEnd


status_t
MemoryIcons::Load()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	std::set<size_t> hashes;
		// the hashes of the icons taken, where Haiku had its map's keys
	// SPDX-SnippetEnd

	// Load vector icons from the MIME type database and add a pointer to them
	// into a std::map keyed by a generated hash.

	BMessage types;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (BMimeType::GetInstalledTypes("application", &types) != B_OK)
		return B_ERROR;
	// SPDX-SnippetEnd

	const char* type;
	for (int32 i = 0; types.FindString("types", i, &type) == B_OK; i++) {
		BMimeType mimeType(type);
		if (mimeType.InitCheck() != B_OK)
			continue;

		uint8* data;
		size_t size;

		if (mimeType.GetIcon(&data, &size) != B_OK) {
			// didn't find an icon
			continue;
		}

		size_t hash = 0xdeadbeef;
		for (size_t i = 0; i < size; i++)
			hash = 31 * hash + data[i];

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The same picture under two types is used once, and a picture
		// that cannot be drawn is not used at all: it is not counted
		// toward the icons the largest board needs.
		if (hashes.find(hash) != hashes.end() || !_CanDraw(data, size)) {
			delete[] data;
			continue;
		}
		hashes.insert(hash);

		Icon icon = { data, size };
		fIcons.push_back(icon);
		if (fIcons.size() >= kMaxIconCount)
			break;
		// SPDX-SnippetEnd
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return fIcons.size() >= kMinIconCount ? B_OK : B_ENTRY_NOT_FOUND;
	// SPDX-SnippetEnd
}
