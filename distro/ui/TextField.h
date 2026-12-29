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
#ifndef _R5_TEXT_FIELD_H
#define _R5_TEXT_FIELD_H


#include <Control.h>
#include <String.h>


class BMessage;
class BTextView;


namespace BAppearanceKit {


// A one-line text field with the same frame as BPasswordControl: the same
// radius, the same focus ring, and the same height. It has a gray
// placeholder while it is empty, and an optional gray hint at the right
// edge. It is not a password field and it has no eye.
//
// The control's message is sent on Enter and when the focus leaves a field
// whose text changed. SetModificationMessage() is sent on every change.
// SetCompact(true) uses the lower height (30 mockup pixels instead of 38)
// so the field lines up with a menu and a button on a Settings page.
// GetFrameInsets() says where the frame sits inside the bounds, to line up
// another control with it, such as a menu (r5_menu_field_set_frame_height()
// in R5UI.h; added 12 Dec 2026).
// Not archived.
class BTextField : public BControl {
public:
								BTextField(const char* name,
									BMessage* message = NULL);
	virtual						~BTextField();

			const char*			Text() const;
			void				SetText(const char* text);
			BTextView*			TextView() const;

			void				SetPlaceholder(const char* text);
			const char*			Placeholder() const;

			void				SetRightHint(const char* text);
			const char*			RightHint() const;

			void				SetModificationMessage(BMessage* message);
			// Haiku's BControl icon (BButton's call): drawn 1:1 at the left
			// inside the frame, the text after it, as a search field's
			// magnifier. NULL takes it away. Added 21 Dec 2026.
	virtual	status_t			SetIcon(const BBitmap* icon, uint32 flags = 0);
			void				SetCompact(bool compact);
			bool				IsCompact() const;

			void				GetFrameInsets(float* _left, float* _top,
									float* _right, float* _bottom) const;

			void				TextChanged();
			void				EditingDone();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				FrameResized(float width, float height);
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				SetEnabled(bool enabled);
	virtual	void				WindowActivated(bool active);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	void				DoLayout();

private:
			void				_LayoutText();
			void				_ApplyColors();

	virtual	void				_ReservedTextField1();
	virtual	void				_ReservedTextField2();
	virtual	void				_ReservedTextField3();
	virtual	void				_ReservedTextField4();

								BTextField(const BTextField&);
			BTextField&			operator=(const BTextField&);

			class FieldTextView;
			FieldTextView*		fTextView;
			BString				fPlaceholder;
			BString				fRightHint;
			BString				fLastSent;
			BMessage*			fModification;
			bool				fCompact;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_TEXT_FIELD_H
