/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_THIN_SLIDER_H
#define _R5_THIN_SLIDER_H


#include <Slider.h>


namespace BAppearanceKit {


// A horizontal BSlider without a frame, for the place in a song or a film
// and for the volume: a thin line, filled in the accent
// (B_STATUS_BAR_COLOR) up to the value. Under the mouse, while it is dragged
// and with the keyboard focus the line is thicker and has a round grip; the
// view keeps its size. A click anywhere in the view goes there. Values,
// messages, dragging and keys are those of BSlider. Labels, limit labels,
// hash marks and bar colours are not drawn.
//
// It draws with alpha only, so on glass (set_view_glass()) the blur shows
// around it. The line is dark on a light LowColor() and light on a dark one:
// on a surface with a colour of its own, set the view and low colour after
// the view is attached. BarFrame() lies half a grip inside the view at both
// ends, so take that off the spacing to what stands beside it. 20 high at
// font size 12; sizes follow the plain font. First user: MediaPlayer.
class BThinSlider : public BSlider {
public:
								BThinSlider(const char* name,
									BMessage* message, int32 minValue,
									int32 maxValue);
	virtual						~BThinSlider();

			// Everything larger by this factor, for controls in full
			// screen. 1 at first.
			void				SetScale(float scale);
			float				Scale() const;
			// false: the line stays empty, as the volume of a player that is
			// muted. The grip still shows the value. true at first.
			void				SetFilled(bool filled);
			bool				IsFilled() const;
			// The width of a slider that has no room to grow; 60 at first,
			// at font size 12 and scale 1.
			void				SetMinimumWidth(float width);

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseUp(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);

	virtual	BRect				BarFrame() const;
	virtual	BRect				ThumbFrame() const;

	virtual	void				GetPreferredSize(float* _width,
									float* _height);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			float				_Pixels(float size) const;

	virtual	void				_ReservedThinSlider1();
	virtual	void				_ReservedThinSlider2();
	virtual	void				_ReservedThinSlider3();
	virtual	void				_ReservedThinSlider4();

								BThinSlider(const BThinSlider&);
			BThinSlider&		operator=(const BThinSlider&);

			float				fScale;
			float				fMinimumWidth;
			bool				fFilled;
			bool				fHover;
			uint32				_reserved[8];
};


}	// namespace BAppearanceKit


#endif	// _R5_THIN_SLIDER_H
