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
#ifndef _R5_FORMAT_BAR_H
#define _R5_FORMAT_BAR_H


#include <GroupView.h>


class BMenuField;


namespace BAppearanceKit {


class BRichTextView;
class BSegmentedControl;
class BToolButton;


// The items of a BFormatBar, for SetItemEnabled().
enum format_bar_item {
	B_FORMAT_UNDO			= 0,
	B_FORMAT_REDO,
	B_FORMAT_FONT,
	B_FORMAT_SIZE,
	B_FORMAT_BOLD,
	B_FORMAT_ITALIC,
	B_FORMAT_UNDERLINE,
	B_FORMAT_COLOR,
	B_FORMAT_HIGHLIGHT,
	B_FORMAT_ALIGNMENT,
	B_FORMAT_BULLETS,
	B_FORMAT_NUMBERS,
	B_FORMAT_IMAGE,
	B_FORMAT_LINK
};


// What the image button sends to the window: the bar cannot put a
// picture in the text itself, so the program does what fits (an
// attachment, a picture in the message). The button is disabled until
// the program enables it with SetItemEnabled(B_FORMAT_IMAGE, true).
enum {
	B_FORMAT_INSERT_IMAGE	= 'fbIm'
};


// The formatting bar of a BRichTextView, in one row: undo and redo, font
// and size, bold, italic and underline, text colour and highlight, the
// alignment, bulleted and numbered lists, a picture and a link. It acts
// on its target and follows it: the buttons show the look at the caret
// (B_RICH_TEXT_CHANGED). Flat BToolButtons, so it can sit on glass or on a
// plain panel; put it in a BChromeView for the hairline. First user:
// Sendan's compose window.
class BFormatBar : public BGroupView {
public:
								BFormatBar(const char* name,
									BRichTextView* target = NULL);
	virtual						~BFormatBar();

			void				SetTarget(BRichTextView* target);
			BRichTextView*		Target() const;

			void				SetItemEnabled(format_bar_item item,
									bool enabled);
			bool				IsItemEnabled(format_bar_item item) const;

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

private:
			struct Data;

			void				_Build();
			void				_Update();
			void				_ShowColorMenu(bool highlight);
			void				_ShowLinkWindow();

	virtual	void				_ReservedFormatBar1();
	virtual	void				_ReservedFormatBar2();
	virtual	void				_ReservedFormatBar3();
	virtual	void				_ReservedFormatBar4();

								BFormatBar(const BFormatBar&);
			BFormatBar&			operator=(const BFormatBar&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_FORMAT_BAR_H
