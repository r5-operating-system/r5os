/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef INTEL_SLEEP_SCREEN_H
#define INTEL_SLEEP_SCREEN_H


/*!	Turns the screens of a graphics version 9 card off and on again, as Linux
	7.3's i915 does around sleep. R5 did not set these screens up itself: the
	firmware did, and R5 only changed the mode on top. So every value is read
	while the screen works and written back in Linux's order.
	docs/GRAPHICS.md, "The screen of an Intel card around sleep".
*/


#include <SupportDefs.h>


struct intel_info;


struct intel_saved_plane {
	uint32	values[19];
	uint32	control;
	uint32	surface;
};


//! What must be known of a screen to turn it off
struct intel_screen {
	uint8	transcoder;			// 0 to 2: A to C, 3: the one of the panel
	uint8	pipe;
	uint8	port;				// 0: A
	uint8	pll;
	uint8	lanes;
	bool	displayPort;
	bool	panel;				// built in, with the power sequencer of the PCH
	bool	answers;			// DisplayPort: at the other end of the cable
	uint32	function;			// TRANS_DDI_FUNC_CTL
};


struct intel_saved_screen : intel_screen {
	uint32	config;				// TRANSCONF
	uint32	chicken;
	uint32	multiplier;
	uint32	attributes;			// TRANS_MSA_MISC
	uint32	timing[15];
	uint32	source;
	uint32	pipeMisc;
	uint32	bottomColor;
	uint32	lineTime;
	uint32	scaler[2][5];
	uint32	colors[256];
	uint32	gammaMode;
	uint32	colorSpace[12];
	uint32	colorSpaceMode;
	intel_saved_plane	planes[3];
	uint32	cursorValues[11];
	uint32	cursorControl;
	uint32	cursorPosition;
	uint32	cursorBase;

	uint32	buffer;				// DDI_BUF_CTL
	uint32	levels[20];			// DDI_BUF_TRANS
	bool	enhancedFraming;
	uint32	infoControl;		// HDMI: VIDEO_DIP_CTL
	uint32	infoGeneral;
	uint32	infoData[4][8];

	// DisplayPort: the other end of the cable
	uint8	revision;
	uint8	trainingDelay;
	bool	pattern3;
	uint8	bandwidth;			// 0: rateIndex counts
	uint8	rateIndex;
};


struct intel_saved_screens {
	uint32	count;
	intel_saved_screen	screens[4];

	bool	cannonPoint;		// the PCH, otherwise Sunrise Point
	uint32	wells;				// the requests of HSW_PWR_WELL_CTL2
	uint32	clock;				// CDCLK_CTL
	uint32	plls;				// DPLL_CTRL1
	uint32	pllClocks;			// DPLL_CTRL2
	uint32	pllConfig[3][2];
	uint32	common[6];
	uint32	south[6];
	uint32	vga;

	uint32	panelControl;
	bool	panelPower;
	uint32	panelOnDelays;
	uint32	panelOffDelays;
	uint32	panelDivisor;
	uint32	light[3];			// the lamp behind the panel
	bigtime_t	panelOff;		// when its power went off
};


/*!	Whether the screens are on in a way that this file can bring back. Changes
	nothing and does not wait. False: \a _why says what is not known.
*/
bool intel_screens_known(intel_info& info, const char** _why);

/*!	Reads everything, also from the screens themselves. An error: \a _why says
	why, and the screens work as before.
*/
status_t intel_screens_read(intel_info& info, intel_saved_screens& saved,
	const char** _why);

void intel_screens_off(intel_info& info, intel_saved_screens& saved);
	// The clocks and the power behind them, when all screens are off
void intel_screens_power_off(intel_info& info, intel_saved_screens& saved);

/*!	Turns off what the firmware may have turned on by itself in the wake, and
	brings clocks and power back. An error: a clock or a part of the power did
	not come.
*/
status_t intel_screens_power_on(intel_info& info, intel_saved_screens& saved);

/*!	An error: no screen has a picture, also after another try. A screen that
	was pulled out meanwhile does not count.
*/
status_t intel_screens_on(intel_info& info, intel_saved_screens& saved);


#endif	/* INTEL_SLEEP_SCREEN_H */
