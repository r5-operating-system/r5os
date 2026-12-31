/*
 * Copyright 2012, Haiku, Inc.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 * 		Aaron Hill <serac@hillvisions.com>
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef _GLIFE_GLIFEVIEW_H
#define _GLIFE_GLIFEVIEW_H


#include <GLView.h>

#include "GLifeState.h"
#include "GLifeGrid.h"


// GLifeView Class Declaration
class GLifeView : public BGLView {
public:
	// Constructor & Destructor
						GLifeView(BRect, const char*, ulong,
							ulong, GLifeState*);
						~GLifeView(void);

	// Public Methods
			void		AttachedToWindow(void);
			void		Advance(void);

private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void		_DrawFrame();
// SPDX-SnippetEnd

			GLifeState*	m_pglsState;
			GLifeGrid*	m_pglgGrid;

			GLfloat		m_glfDelta;
			int32		m_iStep;
};


#endif /* _GLIFE_GLIFEVIEW_H */
