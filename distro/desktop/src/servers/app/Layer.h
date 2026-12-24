/*
 * Copyright 2015 Julian Harnath <julian.harnath@rwth-aachen.de>
 * All rights reserved. Distributed under the terms of the MIT license.
 */
#ifndef LAYER_H
#define LAYER_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Rect.h>
// SPDX-SnippetEnd

#include "ServerPicture.h"

#include "IntPoint.h"


class AlphaMask;
class Canvas;
class UtilityBitmap;


class Layer : public ServerPicture {
public:
								Layer(uint8 opacity);
	virtual						~Layer();

			void				PushLayer(Layer* layer);
			Layer*				PopLayer();

			UtilityBitmap*		RenderToBitmap(Canvas* canvas);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Where the bitmap goes, in the canvas' units. With display
			// scaling the bitmap has the size of the pixels there.
			BRect				R5Bounds() const { return fR5Bounds; }
// SPDX-SnippetEnd

			IntPoint			LeftTopOffset() const;
			uint8				Opacity() const;

private:
			BRect				_DetermineBoundingBox(Canvas* canvas);
			UtilityBitmap*		_AllocateBitmap(const BRect& bounds);

private:
			uint8				fOpacity;
			IntPoint			fLeftTopOffset;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BRect				fR5Bounds;
// SPDX-SnippetEnd
};


#endif // LAYER_H
