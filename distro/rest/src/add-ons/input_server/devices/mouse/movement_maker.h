/*
 * Copyright 2008-2011, Clemens Zeidler <haiku@clemens-zeidler.de>
 * Copyright 2022-2025, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef MOVEMENT_MAKER_H
#define MOVEMENT_MAKER_H

#include <Input.h>
#include <OS.h>

#include <keyboard_mouse_driver.h>
#include <touchpad_settings.h>


class MovementMaker {
public:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
								MovementMaker();
// SPDX-SnippetEnd
			void				SetSpecs(const touchpad_specs& specs);
			void				SetSettings(const touchpad_settings& settings);

			float				xDelta;
			float				yDelta;

			float				scrolling_x;
			float				scrolling_y;

			// the last scroll movement in wheel steps, before rounding
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			float				precise_x;
			float				precise_y;
			// SPDX-SnippetEnd

protected:
			void				StartNewMovment();
			void				GetMovement(uint32 posX, uint32 posY);
			void				GetScrolling(uint32 posX, uint32 posY, bool reverse);

			touchpad_specs		fSpecs;
			touchpad_settings	fSettings;

			int8				fSpeed;
			int16				fAreaWidth;
			int16				fAreaHeight;

private:
			void				_GetRawMovement(uint32 posX, uint32 posY);
			void				_ComputeAcceleration(int8 accel_factor);

			
			bool				fMovementMakerStarted;

protected:
			uint32				fPreviousX;
			uint32				fPreviousY;

private:
			float				fDeltaSumX;
			float				fDeltaSumY;

			int8				fSmallMovement;
};


enum button_ids
{
	kNoButton = 0x00,
	kLeftButton = 0x01,
	kRightButton = 0x02,
	kMiddleButton = 0x04
};


// What a touchpad scroll gesture did, for pixel-precise scrolling.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
struct scroll_movement {
	float	x;		// wheel steps, not rounded to whole ones
	float	y;
	int32	phase;	// input_wheel_phase; B_WHEEL_PHASE_NONE: not scrolling
};
// SPDX-SnippetEnd


class TouchpadMovement : public MovementMaker {
public:
								TouchpadMovement();
	virtual						~TouchpadMovement();

			status_t			EventToMovement(const touchpad_movement *event,
									mouse_movement *movement, bigtime_t &repeatTimeout,
									scroll_movement *scroll);

			bigtime_t			click_speed;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// what two fingers did in the last event: an input_wheel_phase
			// (B_WHEEL_PHASE_NONE: no pinch) and how far apart they are
			int32				pinch_phase;
			float				pinch_scale;
			// SPDX-SnippetEnd
private:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bool				_CheckPinch(const touchpad_movement* event);

			float				fPinchSpan;
				// what the two fingers began with, 0 when they are new
			uint32				fPinchX;
			uint32				fPinchY;
			enum {
				PINCH_UNDECIDED,
				PINCH_STARTED,
				PINCH_IS_SCROLL
			}					fPinchState;
			// SPDX-SnippetEnd
			void				_UpdateButtons(mouse_movement *movement);
			bool				_EdgeMotion(const touchpad_movement *event,
									mouse_movement *movement, bool validStart);
	inline	bool				_ClickFingerButtonEmulator(touchpad_movement *event);
	inline	void				_SoftwareButtonAreas(touchpad_movement *event);
	inline	void				_NoTouchToMovement(const touchpad_movement *event,
									mouse_movement *movement);
	inline	void				_MoveToMovement(const touchpad_movement *event,
									mouse_movement *movement);
	inline	bool				_CheckScrollingToMovement(const touchpad_movement *event,
									mouse_movement *movement);
	inline	void				_CheckTapStarted(const touchpad_movement *event);


			bool				fMovementStarted;
			bool				fScrollingStarted;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			bool				fScrollPhaseActive;
			// SPDX-SnippetEnd
			bool				fTapStarted;
			bigtime_t			fTapTime;
			int32				fTapDeltaX;
			int32				fTapDeltaY;
			int32				fTapClicks;
			int32				fTapFingers;
			bool				fTapdragStarted;

			bool				fValidEdgeMotion;
			bigtime_t			fLastEdgeMotion;
			float				fRestEdgeMotion;

			bool				fDoubleClick;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			uint32				fFingers;
			// SPDX-SnippetEnd

			bigtime_t			fClickLastTime;
			int32				fClickCount;
			uint32				fButtonsState;
};


#endif
