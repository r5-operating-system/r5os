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
#ifndef _R5_COLOR_PICKER_H
#define _R5_COLOR_PICKER_H


#include <Control.h>


class BTextControl;


namespace BAppearanceKit {


// A colour of one's own: a field of saturation (left to right) and
// brightness (top to bottom) for one hue, a hue bar beside it, a preview,
// and a Hex field (#RRGGBB). A click or a drag in the field or the bar, or
// a Hex value with Enter, sends the message at once, as Haiku's
// BColorControl does; there is no OK button. Value() is the colour packed
// as BColorControl packs it. Sizes follow the plain font; colours of the
// frame come from ui_color(). First user: "Custom color…" on the Wallpaper
// page of Settings.
class BColorPicker : public BControl {
public:
								BColorPicker(const char* name,
									BMessage* message);
								BColorPicker(BMessage* archive);
	virtual						~BColorPicker();

	static	BArchivable*		Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

			void				SetValue(rgb_color color);
	virtual	void				SetValue(int32 value);
			rgb_color			ValueAsColor() const;

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	void				SetEnabled(bool enabled);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			struct Data;

			BRect				_Field() const;
			BRect				_HueBar() const;
			BRect				_Preview() const;
			void				_Layout();
			void				_MakeField();
			void				_MakeHueBar();
			void				_FromHSV(bool invoke);
			void				_ToHSV(rgb_color color);
			void				_ShowHex();
			void				_Track(BPoint where);

	virtual	void				_ReservedColorPicker1();
	virtual	void				_ReservedColorPicker2();
	virtual	void				_ReservedColorPicker3();
	virtual	void				_ReservedColorPicker4();

								BColorPicker(const BColorPicker&);
			BColorPicker&		operator=(const BColorPicker&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_COLOR_PICKER_H
