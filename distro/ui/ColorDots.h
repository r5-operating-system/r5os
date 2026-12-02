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
#ifndef _R5_COLOR_DOTS_H
#define _R5_COLOR_DOTS_H


#include <Control.h>


namespace BAppearanceKit {


// A row of round colour dots of which one is chosen: a ring round the
// chosen dot, the keyboard mark in the navigation colour. Value() is the
// index of the chosen dot, -1 for none. A click or the left and right arrow
// keys choose a dot and send the message once per change. The caller hands
// in the colours. First user: the accent on the Theme page; the Wallpaper
// page (Solid color) is the second. Sizes follow the plain font.
class BColorDots : public BControl {
public:
								BColorDots(const char* name,
									BMessage* message);
								BColorDots(BMessage* archive);
	virtual						~BColorDots();

	static	BArchivable*		Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

			// Copies the colours; keeps the chosen index when it still
			// exists, else chooses none.
			void				SetColors(const rgb_color* colors,
									int32 count);
			int32				CountColors() const;
			rgb_color			ColorAt(int32 index) const;
			// Chooses the dot of this colour without a message; -1 and no
			// dot chosen when none has it. Returns the index.
			int32				SelectColor(rgb_color color);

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

			BRect				_Dot(int32 index) const;
			void				_Choose(int32 index);

	virtual	void				_ReservedColorDots1();
	virtual	void				_ReservedColorDots2();
	virtual	void				_ReservedColorDots3();
	virtual	void				_ReservedColorDots4();

								BColorDots(const BColorDots&);
			BColorDots&			operator=(const BColorDots&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_COLOR_DOTS_H
