/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef _R5_CHROME_VIEW_H
#define _R5_CHROME_VIEW_H


#include <GroupView.h>
#include <MenuBar.h>
#include <View.h>


namespace BAppearanceKit {


// The parts of a window around its content that show glass in the GPU mode:
// the menu bar, a toolbar, a side column, a status line. Each keeps the
// panel colour as its view colour, so app_server erases it with that colour,
// at alpha 0 on a glass view (docs/LIBR5.md, "Window effects"), and draws
// with B_ALPHA_COMPOSITE. Make them glass with set_chrome_glass() after the
// window is shown. Each follows B_WINDOW_EFFECTS_CHANGED: post that message
// to it from the window. It does not pass that message on to its parent,
// which would hand it back to the window. First users: Writan's design,
// Sendan.


// Makes the view and every view under it glass, as set_view_glass() does
// for one view. A child with B_TRANSPARENT_COLOR gets the panel colour, so
// it is erased. The window must be locked and the views attached.
status_t	set_chrome_glass(BView* root, bool glass = true);


enum chrome_edge {
	B_CHROME_EDGE_NONE		= 0,
	B_CHROME_EDGE_BOTTOM	= 1,
	B_CHROME_EDGE_TOP		= 2,
	B_CHROME_EDGE_LEFT		= 3,
	B_CHROME_EDGE_RIGHT		= 4
};


// A panel of chrome laid out as a BGroupView, with a hairline on the edge
// that faces the content.
class BChromeView : public BGroupView {
public:
								BChromeView(const char* name,
									orientation direction = B_HORIZONTAL,
									float spacing = 0,
									chrome_edge edge = B_CHROME_EDGE_NONE);
	virtual						~BChromeView();

			void				SetEdge(chrome_edge edge);
			chrome_edge			Edge() const;

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MessageReceived(BMessage* message);

private:
	virtual	void				_ReservedChromeView1();
	virtual	void				_ReservedChromeView2();
	virtual	void				_ReservedChromeView3();
	virtual	void				_ReservedChromeView4();

								BChromeView(const BChromeView&);
			BChromeView&		operator=(const BChromeView&);

			chrome_edge			fEdge;
			uint32				_reserved[4];
};


// A menu bar that, on glass, draws only its titles and a hairline under
// them, so the blur runs from the tab down to the content. Without the
// frosted effect it is Haiku's menu bar. SetBorders() without
// B_BOTTOM_BORDER leaves the hairline out, on glass and off it.
class BChromeMenuBar : public BMenuBar {
public:
								BChromeMenuBar(const char* name);
	virtual						~BChromeMenuBar();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);

private:
	virtual	void				_ReservedChromeMenuBar1();
	virtual	void				_ReservedChromeMenuBar2();
	virtual	void				_ReservedChromeMenuBar3();
	virtual	void				_ReservedChromeMenuBar4();

								BChromeMenuBar(const BChromeMenuBar&);
			BChromeMenuBar&		operator=(const BChromeMenuBar&);

			bool				fGlass;
			uint32				_reserved[4];
};


// An upright hairline between groups of a toolbar: 1 wide in the middle of
// 13 at font size 12, 3 in from the top and the bottom. An explicit size
// changes that.
class BToolSeparator : public BView {
public:
								BToolSeparator(const char* name = NULL);
	virtual						~BToolSeparator();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
	virtual	void				_ReservedToolSeparator1();
	virtual	void				_ReservedToolSeparator2();

								BToolSeparator(const BToolSeparator&);
			BToolSeparator&		operator=(const BToolSeparator&);

			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_CHROME_VIEW_H
