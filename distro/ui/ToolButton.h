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
#ifndef _R5_TOOL_BUTTON_H
#define _R5_TOOL_BUTTON_H


#include <Control.h>


namespace BAppearanceKit {


// A flat button for a toolbar: a line glyph from libr5icons (r5_glyph) or
// a short label, and nothing else at rest. Under the mouse it gets a soft
// face; pressed, or on as a toggle, a tint of the accent. It draws only
// with alpha, so on glass (set_view_glass) the blur shows around it, and
// on a plain panel it looks the same. An optional colour bar under the
// glyph shows a current colour (text colour, highlight). Value() is
// B_CONTROL_ON or B_CONTROL_OFF; a click on a toggle flips it before the
// message is sent. 28 by 28 at font size 12; sizes follow the plain font.
// BControl::SetIcon() puts a picture left of the label, as in Haiku
// Mail's toolbar (pass B_CREATE_DISABLED_ICON_BITMAPS for the gray one).
// First user: the Writan toolbar.
class BToolButton : public BControl {
public:
								BToolButton(const char* name, int32 glyph,
									BMessage* message);
								BToolButton(const char* name,
									const char* label, BMessage* message);
								BToolButton(BMessage* archive);
	virtual						~BToolButton();

	static	BArchivable*		Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

			void				SetGlyph(int32 glyph);
			int32				Glyph() const;
			void				SetToggle(bool toggle);
			bool				IsToggle() const;
			// A bar under the glyph or label in this colour; alpha 0 shows
			// an empty outline (no highlight).
			void				SetColorBar(rgb_color color);
			void				RemoveColorBar();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	void				SetValue(int32 value);
	virtual	void				SetEnabled(bool enabled);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

			// Added 21 Dec 2026 (Appsolutely round 2). A count in a small
			// pill in the theme's failure colour after the label or
			// picture (Updates); 0 hides it.
			void				SetCount(int32 count);
			int32				Count() const;
			// On (a toggle that is on, or pressed), the button is filled
			// with the accent and its label is white, as a chosen tab of a
			// bottom bar, instead of a tint of the accent.
			void				SetFilledWhenOn(bool filled);
			bool				IsFilledWhenOn() const;

			// No tool tip after a press until the pointer has left: it
			// would cover a menu that the button opened (26 Dec 2026).
	virtual	bool				GetToolTipAt(BPoint point, BToolTip** _tip);

private:
			struct Data;

	virtual	void				_ReservedToolButton1();
	virtual	void				_ReservedToolButton2();
	virtual	void				_ReservedToolButton3();
	virtual	void				_ReservedToolButton4();

								BToolButton(const BToolButton&);
			BToolButton&		operator=(const BToolButton&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_TOOL_BUTTON_H
