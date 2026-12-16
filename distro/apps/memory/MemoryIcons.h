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
 * still cover the original work. Haiku's Pairs collects the vector icons
 * of the installed programs (src/apps/pairs/Pairs.cpp, _GetVectorIcons());
 * Memory keeps that way of collecting them (docs/design/PAIRS.md, choice
 * 1), in a class of its own.
 */
#ifndef MEMORY_ICONS_H
#define MEMORY_ICONS_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <SupportDefs.h>

#include <vector>


// The faces of the cards: the vector icons of the programs on the system,
// each once. Loaded once at the start; read by the render thread
// afterwards, so it does not change while a window shows them.
class MemoryIcons {
public:
								MemoryIcons();
								~MemoryIcons();

			// B_OK when enough icons were found for the largest board.
			status_t			Load();
			int32				CountIcons() const;
			const uint8*		IconData(int32 index, size_t* size) const;

private:
	static	bool				_CanDraw(const uint8* data, size_t size);

			struct Icon {
				uint8*			data;
				size_t			size;
			};

								MemoryIcons(const MemoryIcons&);
			MemoryIcons&		operator=(const MemoryIcons&);

			std::vector<Icon>	fIcons;
};
// SPDX-SnippetEnd


#endif	// MEMORY_ICONS_H
