/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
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
#ifndef _R5_SEGMENTED_CONTROL_H
#define _R5_SEGMENTED_CONTROL_H


#include <Control.h>


namespace BAppearanceKit {


enum segmented_control_size {
	// 28 high at font size 12, as a button: a toolbar, a side panel.
	B_SEGMENTED_CONTROL_NORMAL	= 0,
	// 32 high at font size 12: a choice that leads a page (Mode on Theme).
	B_SEGMENTED_CONTROL_LARGE	= 1
};


// Choices side by side in one well, of which one is chosen. Each segment
// has a label, a line glyph from libr5icons (r5_glyph), or both. Value() is
// the chosen index. A click or the left and right arrow keys choose a
// segment and send the message once per change. The chosen label uses the
// chosen font, by default the view's font in bold. Sizes follow the plain
// font. First user: Mode and Arrows on the Theme page; Writan is the second.
class BSegmentedControl : public BControl {
public:
								BSegmentedControl(const char* name,
									BMessage* message,
									segmented_control_size size
										= B_SEGMENTED_CONTROL_NORMAL);
								BSegmentedControl(BMessage* archive);
	virtual						~BSegmentedControl();

	static	BArchivable*		Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

			// label may be NULL for a glyph alone; glyph 0 for none.
			void				AddSegment(const char* label,
									int32 glyph = 0);
			int32				CountSegments() const;
			void				SetSegmentLabel(int32 index,
									const char* label);
			void				SetSegmentEnabled(int32 index, bool enabled);
			bool				IsSegmentEnabled(int32 index) const;
			// Copies the font; NULL goes back to the view font in bold.
			void				SetChosenFont(const BFont* font);
			// Every segment as wide as the widest, so the control can fill
			// a column (the tabs of a side panel). An explicit size wider
			// than the segments need is shared among them only with this on.
			void				SetEqualWidths(bool equal);
			// The chosen segment filled with the accent, its glyph and
			// label white, the segments divided by a line, in a box 28
			// high at font size 12 (Writan's toolbar and side panel). Off:
			// the well with a light chosen face (the Theme page).
			void				SetAccentChosen(bool accent);
			bool				IsAccentChosen() const;

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				SetValue(int32 value);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			struct Data;

			BSize				_OwnSize() const;
			float				_SegmentWidth(int32 index) const;
			BRect				_SegmentFrame(int32 index) const;
			void				_Choose(int32 index);

	virtual	void				_ReservedSegmentedControl1();
	virtual	void				_ReservedSegmentedControl2();
	virtual	void				_ReservedSegmentedControl3();
	virtual	void				_ReservedSegmentedControl4();

								BSegmentedControl(const BSegmentedControl&);
			BSegmentedControl&	operator=(const BSegmentedControl&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_SEGMENTED_CONTROL_H
