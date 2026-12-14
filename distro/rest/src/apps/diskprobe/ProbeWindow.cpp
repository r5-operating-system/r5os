/*
 * Copyright 2004-2018, Axel Dörfler, axeld@pinc-software.de.
 * All rights reserved. Distributed under the terms of the MIT license.
 */


/*!	Abstract base class for probe windows. It only provides the following
	functionality:
		- Access to the basic entry_ref
		- Common BWindow flags
		- Stores size in settings on QuitRequested()
		- Redirects drops to BApplication
		- Notifies BApplication about closed window
		- Forwards mouse wheel to the DataView
		- Contains() checks whether or not the ref/attribute is what this
		  window contains
*/


#include "ProbeWindow.h"

#include <Application.h>
#include <View.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Layout.h>
#include <ScrollView.h>

#include <algorithm>
// SPDX-SnippetEnd

#include "DiskProbe.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "DataView.h"
// SPDX-SnippetEnd


ProbeWindow::ProbeWindow(BRect rect, entry_ref* ref)
	:
	BWindow(rect, ref->name, B_DOCUMENT_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS),
	fRef(*ref)
{
}


ProbeWindow::~ProbeWindow()
{
}


void 
ProbeWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_MOUSE_WHEEL_CHANGED:
			if (BView* view = FindView("dataView"))
				view->MessageReceived(message);
			break;

		case B_SIMPLE_DATA:
		{
			BMessage refsReceived(*message);
			refsReceived.what = B_REFS_RECEIVED;
			be_app_messenger.SendMessage(&refsReceived);
			break;
		}

		default:
			BWindow::MessageReceived(message);
	}
}


bool 
ProbeWindow::QuitRequested()
{
	BMessage update(kMsgSettingsChanged);
	update.AddRect("window_frame", Frame());
	be_app_messenger.SendMessage(&update);

	be_app_messenger.SendMessage(kMsgWindowClosed);
	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
ProbeWindow::Zoom(BPoint origin, float width, float height)
{
	// The zoom button fits the window to what it shows (Haiku #17343).
	// Only the height of the data view has a maximum, so the default
	// made the window as wide as the screen.
	if (BLayout* layout = GetLayout()) {
		BSize preferred = layout->PreferredSize();
		if (preferred.IsWidthSet())
			width = std::min(width, preferred.width);
	}

	// The layout does not follow the data view's height, which the data
	// view only sets while it is resized; the window gets what the data
	// view lacks to show the rows of data it has (a whole block at most).
	BScrollView* scroller = dynamic_cast<BScrollView*>(FindView("scroller"));
	DataView* data = scroller != NULL
		? dynamic_cast<DataView*>(scroller->Target()) : NULL;
	if (data != NULL) {
		float dataWidth;
		float dataHeight;
		data->GetShownSize(&dataWidth, &dataHeight);
		height = std::min(height,
			Frame().Height() + dataHeight - data->Bounds().Height());
	}
	BWindow::Zoom(origin, width, height);
}
// SPDX-SnippetEnd
