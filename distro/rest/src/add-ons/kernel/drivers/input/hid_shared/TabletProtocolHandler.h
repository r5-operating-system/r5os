/*
 * Copyright 2013 Stephan Aßmus <superstippi@gmx.de>
 * Copyright 2010-2011 Enrique Medina Gremaldos <quiqueiii@gmail.com>
 * Copyright 2008-2011 Michael Lotz <mmlr@mlotz.ch>
 * Distributed under the terms of the MIT license.
 */
#ifndef USB_TABLET_PROTOCOL_HANDLER_H
#define USB_TABLET_PROTOCOL_HANDLER_H


#include <InterfaceDefs.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
#include <keyboard_mouse_driver.h>

#include "HIDFinger.h"
// SPDX-SnippetEnd
#include "ProtocolHandler.h"


class HIDCollection;
class HIDReportItem;


#ifndef B_MAX_MOUSE_BUTTONS
#	define B_MAX_MOUSE_BUTTONS		8
#endif

#ifndef B_MAX_DIGITIZER_SWITCHES
	#define B_MAX_DIGITIZER_SWITCHES	5
#endif

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// How many fingers of one frame are kept, more than two hands have.
const uint32 kMaxTabletContacts = 10;
// SPDX-SnippetEnd


class TabletProtocolHandler : public ProtocolHandler {
public:
								TabletProtocolHandler(HIDReport &report,
									HIDReportItem &xAxis,
									HIDReportItem &yAxis);

	static	void				AddHandlers(HIDDevice &device,
									HIDCollection &collection,
									ProtocolHandler *&handlerList);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	virtual	status_t			Open(uint32 flags, uint32* cookie);
	// SPDX-SnippetEnd
	virtual	status_t			Control(uint32 *cookie, uint32 op, void *buffer,
									size_t length);

private:
			status_t			_ReadReport(void *buffer, uint32 *cookie);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
			struct Contact {
				uint32			id;
				float			x;
				float			y;
			};

			void				_SetOnDisplay(HIDCollection& collection,
									uint32 flags);
			bool				_ReadContacts();
			bool				_FollowFinger();
	// SPDX-SnippetEnd

			HIDReport &			fReport;

			HIDReportItem &		fXAxis;
			HIDReportItem &		fYAxis;
			HIDReportItem *		fWheel;
			HIDReportItem *		fButtons[B_MAX_MOUSE_BUTTONS];
			HIDReportItem *		fSwitches[B_MAX_DIGITIZER_SWITCHES];

			HIDReportItem *		fPressure;
			HIDReportItem *		fInRange;
			HIDReportItem *		fTip;
			HIDReportItem *		fBarrelSwitch;
			HIDReportItem *		fEraser;
			HIDReportItem *		fXTilt;
			HIDReportItem *		fYTilt;

			uint32				fLastButtons;
			uint32				fLastSwitches;
			uint32				fClickCount;
			bigtime_t			fLastClickTime;
			bigtime_t			fClickSpeed;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
			tablet_specs		fSpecs;

			// a touch screen with fingers of their own in its reports
			HIDFinger			fFingers[kMaxTabletContacts];
			uint32				fFingerSlots;
			HIDReportItem *		fContactCount;
			uint32				fFrameSlots;
			uint32				fFrameRemaining;
			Contact				fContacts[kMaxTabletContacts];
			uint32				fContactTotal;

			// the finger that came down first
			enum {
				NO_FINGER,
				FINGER_DOWN,
				WAIT_FOR_ALL_UP
			}					fFingerState;
			Contact				fFinger;
	// SPDX-SnippetEnd
};

#endif // USB_TABLET_PROTOCOL_HANDLER_H
