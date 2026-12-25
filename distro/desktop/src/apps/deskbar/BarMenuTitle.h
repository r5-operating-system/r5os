/*
Open Tracker License

Terms and Conditions

Copyright (c) 1991-2000, Be Incorporated. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice applies to all licensees
and shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF TITLE, MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
BE INCORPORATED BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF, OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of Be Incorporated shall not be
used in advertising or otherwise to promote the sale, use or other dealings in
this Software without prior written authorization from Be Incorporated.

Tracker(TM), Be(R), BeOS(R), and BeIA(TM) are trademarks or registered
trademarks of Be Incorporated in the United States and other countries. Other
brand product names are registered trademarks or trademarks of their respective
holders.
All rights reserved.
*/
/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#ifndef BARMENUTITLE_H
#define BARMENUTITLE_H


//
//	Be Menu - 	Be Logo menu item in expanded mode
//				Team/App menu item in mini mode


#include <MenuItem.h>


class TBarView;

class TBarMenuTitle : public BMenuItem {
public:
	TBarMenuTitle(float width, float height, const BBitmap* icon,
		BMenu* menu, TBarView* barView = NULL);
	virtual ~TBarMenuTitle();

	void SetContentSize(float width, float height);
	void Draw();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// takes `icon`, the same picture for another scale of the desktop
	void RenewIcon(const BBitmap* icon);
// SPDX-SnippetEnd

	status_t Invoke(BMessage* message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	void SetHover(bool hover) { fHover = hover; }
	bool Hover() const { return fHover; }
// SPDX-SnippetEnd

protected:
	void DrawContent();
	void GetContentSize(float* width, float* height);

private:
	float fWidth;
	float fHeight;
	const BBitmap* fIcon;
	BMenu* fMenu;
	TBarView* fBarView;
	status_t fInitStatus;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	bool fHover;
	void _DrawModern();
// SPDX-SnippetEnd
};


#endif	// BARMENUTITLE_H
