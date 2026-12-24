/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "WorkArea.h"

#include <strings.h>

#include <AutoLocker.h>

#include <PrivateScreen.h>
#include <R5ServerProtocol.h>

#include "Desktop.h"
#include "ServerApp.h"
#include "ServerWindow.h"
#include "VirtualScreen.h"
#include "Window.h"


static const char* kDeskbarSignature = "application/x-vnd.Be-TSKB";

// Between the Deskbar and a window beside it, as BWindow::Zoom() always had.
static const float kGap = 2.0f;


/*!	The Deskbar's window \a token keeps the strip along \a edge free
	(R5_EDGE_*), or none. \a margin is what a floating Deskbar leaves between
	itself and the edge; the strip has it on both sides.
*/
status_t
r5_reserve_screen_edge(Desktop* desktop, ServerApp* app, int32 token,
	int32 edge, float margin)
{
	if (edge < R5_EDGE_NONE || edge > R5_EDGE_BOTTOM
		|| !(margin >= 0.0f && margin <= 1024.0f))
		return B_BAD_VALUE;
	if (app->Signature() == NULL
		|| strcasecmp(app->Signature(), kDeskbarSignature) != 0)
		return B_NOT_ALLOWED;

	if (!desktop->LockAllWindows())
		return B_ERROR;
	status_t status = B_BAD_VALUE;
	for (Window* window = desktop->AllWindows().FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->ServerWindow()->App() == app
			&& window->ServerWindow()->ClientToken() == token) {
			window->SetReservedEdge(edge, margin);
			status = B_OK;
			break;
		}
	}
	desktop->UnlockAllWindows();
	return status;
}


/*!	The part of a screen that is not the Deskbar's, on the current workspace,
	in the coordinates and logical units of Desktop::GetScreenFrame().

	The strip follows from the size of the Deskbar's window, not from its
	place: right after a change of the resolution or the scale the Deskbar is
	not at its new place yet.
*/
status_t
r5_get_work_area(Desktop* desktop, int32 screenID, BRect& _area)
{
	// No screen, scale or window changes while the windows are locked.
	if (!desktop->LockSingleWindow())
		return B_ERROR;

	BRect area;
	status_t status = desktop->GetScreenFrame(B_CURRENT_WORKSPACE_INDEX,
		screenID, area);
	if (status != B_OK) {
		desktop->UnlockSingleWindow();
		return status;
	}

	const Screen* screen;
	bool isMain;
	{
		AutoReadLocker _(desktop->ScreenLocker());
		screen = desktop->VirtualScreen().ScreenByID(screenID);
		isMain = screenID == desktop->VirtualScreen().R5ClientScreenID(
			B_MAIN_SCREEN_ID.id);
	}

	const BRect frame = area;
	for (Window* window = desktop->AllWindows().FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		int32 edge = window->ReservedEdge();
		if (edge == R5_EDGE_NONE)
			continue;
		// A desktop that is not shown has no screens: its Deskbar is on the
		// main one.
		if (screen != NULL && window->Screen() != NULL
				? window->Screen() != screen : !isMain)
			continue;

		float around = 2 * window->ReservedMargin() + kGap;
		float width = window->Frame().Width() + around;
		float height = window->Frame().Height() + around;
		switch (edge) {
			case R5_EDGE_LEFT:
				area.left = max_c(area.left, frame.left + width);
				break;
			case R5_EDGE_TOP:
				area.top = max_c(area.top, frame.top + height);
				break;
			case R5_EDGE_RIGHT:
				area.right = min_c(area.right, frame.right - width);
				break;
			case R5_EDGE_BOTTOM:
				area.bottom = min_c(area.bottom, frame.bottom - height);
				break;
		}
	}
	desktop->UnlockSingleWindow();

	_area = area.IsValid() ? area : frame;
	return B_OK;
}
