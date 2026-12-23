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
#ifndef _R5_OVERLAY_SCROLL_BAR_H
#define _R5_OVERLAY_SCROLL_BAR_H


#include <Handler.h>
#include <InterfaceDefs.h>
#include <Rect.h>


class BMessageRunner;
class BView;


namespace BAppearanceKit {


// A thin scroll bar that floats over the edge of a view's own content and
// fades out when the scrolling stops (13 Dec 2026, owner's decisions for
// Aomi, #5428): 6 pixels wide, 10 when the pointer is on it, a pill in ink
// (light) or white (dark) with a 1 pixel contrasting edge; it fades 0.3 s
// long, 0.8 s after the last scroll, and stays while pointed at or dragged.
// A click beside the knob moves a page, Shift and a click jumps there.

// It is not a view: Haiku has no child views one can see through, so the
// view it floats over (the target) draws it. The target calls Draw() at the
// end of its own Draw(), and passes MouseDown(), MouseMoved() and MouseUp()
// on first; a call that returns true was for the bar. The values are those
// of BScrollBar: the range is 0 to the content size less the visible size,
// the proportion the visible part. With no range the bar is not drawn.

// It is a BHandler for its fade timer and adds itself to the target's
// looper; create and use it in the target's thread, after the target is
// attached to a window.
class BOverlayScrollBar : public BHandler {
public:
								BOverlayScrollBar(BView* target,
									orientation direction);
	virtual						~BOverlayScrollBar();

			BView*				Target() const;
			orientation			Orientation() const;

			// SetValue() does not call ValueChanged(): it says where the
			// content is (it scrolled itself). While the person drags the
			// knob it is ignored.
			void				SetValue(float value);
			float				Value() const;
			void				SetRange(float min, float max);
			void				GetRange(float* min, float* max) const;
			void				SetProportion(float proportion);
			float				Proportion() const;
			void				SetSteps(float smallStep, float largeStep);
			void				GetSteps(float* smallStep,
									float* largeStep) const;

			// Leaves the corner free at the end, for the other bar.
			void				SetCornerSpace(bool space);
			bool				CornerSpace() const;

			// Shows the bar (the content scrolled); it fades again later.
			void				Flash();
			bool				IsShown() const;
			bool				IsTracking() const;
			// Ends a drag and forgets the pointer (the target was hidden,
			// its window deactivated, or its content replaced); the bar then
			// fades as after a scroll. No ValueChanged().
			void				CancelTracking();

			// The area the bar may draw in, at the target's edge, in the
			// target's coordinates. Pointing there makes the bar wide.
			BRect				Frame() const;

			// The part of the target the bar floats over, in the target's
			// coordinates, instead of its whole Bounds(): a list inside the
			// target (BOverlayScrollView). An invalid rectangle, as at
			// first, is the whole target. Added 23 Dec 2026.
			void				SetArea(BRect area);
			BRect				Area() const;

			void				Draw(BRect updateRect);
			bool				MouseDown(BPoint where);
			bool				MouseMoved(BPoint where, uint32 transit);
			bool				MouseUp(BPoint where);

	// Called when the person moved the bar, with the new value.
	virtual	void				ValueChanged(float newValue);

	virtual	void				MessageReceived(BMessage* message);

private:
			float				_Scale() const;
			float				_Opacity(bigtime_t now) const;
			BRect				_KnobFrame(bool wide) const;
			void				_SetValueFromPerson(float value);
			void				_Schedule();
			void				_Invalidate();

	virtual	void				_ReservedOverlayScrollBar1();
	virtual	void				_ReservedOverlayScrollBar2();
	virtual	void				_ReservedOverlayScrollBar3();
	virtual	void				_ReservedOverlayScrollBar4();

								BOverlayScrollBar(const BOverlayScrollBar&);
			BOverlayScrollBar&	operator=(const BOverlayScrollBar&);

			BView*				fTarget;
			orientation			fOrientation;
			float				fValue;
			float				fMin;
			float				fMax;
			float				fProportion;
			float				fSmallStep;
			float				fLargeStep;
			bool				fCornerSpace;
			bool				fHover;
			bool				fTracking;
			float				fGrabOffset;
			bigtime_t			fShownSince;
			bigtime_t			fLastActivity;
			BMessageRunner*		fRunner;
			BRect				fArea;
				// in the place of the four reserved words, the same size
};


}	// namespace BAppearanceKit


#endif	// _R5_OVERLAY_SCROLL_BAR_H
