/*
 * Copyright 2001-2016, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		DarkWyrm <bpmagic@columbus.rr.com>
 *		Adrian Oanca <adioanca@cotty.iren.ro>
 *		Stephan Aßmus <superstippi@gmx.de>
 *		Stefano Ceccherini (burton666@libero.it)
 *		Axel Dörfler, axeld@pinc-software.de
 *		Jérôme Duval, jerome.duval@free.fr
 *		Andrej Spielmann, <andrej.spielmann@seh.ox.ac.uk>
 *		Philippe Saint-Pierre, stpere@gmail.com
 *		Wim van der Meer, <WPJvanderMeer@gmail.com>
 *		Joseph Groover <looncraz@looncraz.net>
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



/*!	\class ServerApp ServerApp.h
	\brief Counterpart to BApplication within the app_server
*/


#include "ServerApp.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

#include <OS.h>
#include <R5Admin.h>
#include <String.h>
#include <pwd.h>


/*!	Accounts and privilege audit P19 (9 Dec 2026, R5 Operating System
	Contributors). Every program of an administrator could change the
	screen without the lock, while an administrator also starts locked
	(owner's choice, 2 Dec 2026). The owner's rule of 9 Dec 2026:
	- a change for now (a game going full screen) is free for the person
	  whose desktop is shown;
	- a change that is kept (Screen, "make default") needs the lock opened
	  (r5_admin_sender_elevated(): uid 0 or Login's grant), also for an
	  administrator.
*/
static bool
r5_screen_change_allowed(team_id team, bool makeDefault)
{
	team_info info;
	if (get_team_info(team, &info) != B_OK)
		return false;
	r5_admin_sender sender;
	sender.uid = info.uid;
	sender.gid = info.gid;
	sender.team = team;
	if (r5_admin_sender_elevated(sender))
		return true;
	if (makeDefault)
		return false;

	BString login;
	if (r5_admin_active_session(login) != B_OK)
		return false;
	struct passwd entry;
	struct passwd* result = NULL;
	char buffer[2048];
	return getpwnam_r(login.String(), &entry, buffer, sizeof(buffer), &result)
			== 0
		&& result != NULL && result->pw_uid == info.uid;
}


// SPDX-SnippetEnd

#include <new>
#include <stdio.h>
#include <string.h>
#include <syslog.h>

#include <AppDefs.h>
#include <Autolock.h>
#include <AutoLocker.h>
#include <Debug.h>
#include <List.h>
#include <ScrollBar.h>
#include <Shape.h>
#include <String.h>
#include <StackOrHeapArray.h>

#include <FontPrivate.h>
#include <MessengerPrivate.h>
#include <PrivateScreen.h>
#include <RosterPrivate.h>
#include <ServerProtocol.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5ServerProtocol.h>
// SPDX-SnippetEnd
#include <WindowPrivate.h>

#include "AppFontManager.h"
#include "AppServer.h"
#include "BitmapManager.h"
#include "CursorManager.h"
#include "CursorSet.h"
#include "Desktop.h"
#include "DecorManager.h"
#include "DrawingEngine.h"
#include "EventStream.h"
#include "GlobalFontManager.h"
#include "HWInterface.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "RenderingBuffer.h"
// SPDX-SnippetEnd
#include "InputManager.h"
#include "OffscreenServerWindow.h"
#include "Screen.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "R5ScaleBits.h"
// SPDX-SnippetEnd
#include "ServerBitmap.h"
#include "ServerConfig.h"
#include "ServerCursor.h"
#include "ServerPicture.h"
#include "ServerTokenSpace.h"
#include "ServerWindow.h"
#include "Window.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "Compositor.h"
#include "DelayedMessage.h"
#include "DrawCompare.h"
#include "SkiaGpu.h"
#include "View.h"
#include "WindowEffectLevels.h"
#include "WindowOutline.h"
#include "WorkArea.h"


/*!	M11 step 4: one line when the user changes a window effect, in both
	modes (docs/APP-SERVER-COMPOSITOR.md, "Settings").
*/
static void
log_window_effects(uint32 before, uint32 after, int32 strengthBefore,
	int32 strengthAfter)
{
	struct {
		uint32		flag;
		const char*	name;
	} effects[] = {
		{ kWindowEffectShadow, "shadow" },
		{ kWindowEffectFrostedGlass, "frosted" },
		{ kWindowEffectAnimations, "animations" }
	};
	for (size_t i = 0; i < sizeof(effects) / sizeof(effects[0]); i++) {
		if (((before ^ after) & effects[i].flag) == 0)
			continue;
		const char* state = (after & effects[i].flag) != 0 ? "on" : "off";
		fprintf(stderr, "app_server: %s %s\n", effects[i].name, state);
		syslog(LOG_INFO, "app_server: %s %s\n", effects[i].name, state);
	}
	if (strengthBefore != strengthAfter) {
		const char* name = window_effect_level_for(strengthAfter).name;
		fprintf(stderr, "app_server: effect strength %s\n", name);
		syslog(LOG_INFO, "app_server: effect strength %s\n", name);
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	#5613: the shared view \a viewToken of this team starts or stops being
	see-through (View::SetSeeThrough()). A view with B_TRANSPARENT_COLOR is
	drawn again, so the window's pixels under it get the colour it lies over.
*/
static void
set_view_see_through(Desktop* desktop, BPrivate::BTokenSpace& viewTokens,
	int32 viewToken, bool seeThrough)
{
	if (!desktop->LockAllWindows())
		return;
	View* view = NULL;
	if (viewTokens.GetToken(viewToken, B_HANDLER_TOKEN, (void**)&view) == B_OK
		&& view != NULL && view->Window() != NULL
		&& view->IsSeeThrough() != seeThrough) {
		view->SetSeeThrough(seeThrough);
		if (view->ViewColor() == B_TRANSPARENT_COLOR) {
			BRegion area;
			area.Set((clipping_rect)view->Bounds());
			view->Window()->InvalidateView(view, area);
		}
	}
	desktop->UnlockAllWindows();
}


/*!	The interface of the screen with this id, or that of the main screen when there
	is none. Called with the desktop's ScreenLocker() held.
*/
static HWInterface*
screen_interface(Desktop* desktop, int32 id)
{
	Screen* screen = desktop->VirtualScreen().ScreenByExactID(id);
	return screen != NULL ? screen->HWInterface() : desktop->HWInterface();
}
// SPDX-SnippetEnd


//#define DEBUG_SERVERAPP
#ifdef DEBUG_SERVERAPP
#	define STRACE(x) debug_printf x
#else
#	define STRACE(x) ;
#endif

//#define DEBUG_SERVERAPP_FONT
#ifdef DEBUG_SERVERAPP_FONT
#	define FTRACE(x) debug_printf x
#else
#	define FTRACE(x) ;
#endif

using std::nothrow;

static const uint32 kMsgUpdateShowAllDraggers = '_adg';
static const uint32 kMsgAppQuit = 'appQ';


ServerApp::ServerApp(Desktop* desktop, port_id clientReplyPort,
		port_id clientLooperPort, team_id clientTeam,
		int32 clientToken, const char* signature)
	:
	MessageLooper("application"),

	fMessagePort(-1),
	fClientReplyPort(clientReplyPort),
	fDesktop(desktop),
	fSignature(signature),
	fClientTeam(clientTeam),
	fWindowListLock("window list"),
	fInitialWorkspace(desktop->CurrentWorkspace()),
		// TODO: this should probably be retrieved when the app is loaded!
	fTemporaryDisplayModeChange(0),
	fMapLocker("server app maps"),
	fAppCursor(NULL),
	fViewCursor(NULL),
	fCursorHideLevel(0),
	fIsActive(false),
	fMemoryAllocator(new (std::nothrow) ClientMemoryAllocator(this), true),
	fAppFontManager(NULL)
{
	if (fSignature.IsEmpty())
		fSignature = "application/no-signature";

	char name[B_OS_NAME_LENGTH];
	snprintf(name, sizeof(name), "a<%" B_PRId32 ":%s", fClientTeam,
		SignatureLeaf());

	fMessagePort = create_port(DEFAULT_MONITOR_PORT_SIZE, name);
	if (fMessagePort < B_OK)
		return;

	fLink.SetSenderPort(fClientReplyPort);
	fLink.SetReceiverPort(fMessagePort);
	fLink.SetTargetTeam(fClientTeam);

	// we let the application own the port, so that we get aware when it's gone
	if (set_port_owner(fMessagePort, fClientTeam) < B_OK) {
		delete_port(fMessagePort);
		fMessagePort = -1;
		return;
	}

	BMessenger::Private(fHandlerMessenger).SetTo(fClientTeam,
		clientLooperPort, clientToken);

	// record the current system wide fonts..
	desktop->LockSingleWindow();
	DesktopSettings settings(desktop);
	settings.GetDefaultPlainFont(fPlainFont);
	settings.GetDefaultBoldFont(fBoldFont);
	settings.GetDefaultFixedFont(fFixedFont);
	desktop->UnlockSingleWindow();

	fAppFontManager = new AppFontManager();

	STRACE(("ServerApp %s:\n", Signature()));
	STRACE(("\tBApp port: %" B_PRId32 "\n", fClientReplyPort));
	STRACE(("\tReceiver port: %" B_PRId32 "\n", fMessagePort));
}


ServerApp::~ServerApp()
{
	STRACE(("*ServerApp %s:~ServerApp()\n", Signature()));
	ASSERT(fQuitting);

	// quit all server windows

	fWindowListLock.Lock();
	for (int32 i = fWindowList.CountItems(); i-- > 0;) {
		ServerWindow* window = fWindowList.ItemAt(i);
		window->Quit();
	}
	fWindowListLock.Unlock();

	// wait for the windows to quit
	snooze(20000);

	fDesktop->RevertScreenModes(fTemporaryDisplayModeChange);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// GitHub #3933: everything the windows still use (the view token space,
	// this window list, the bitmaps) is freed below, so the app must not go
	// while one of its ServerWindows is still in its destructor. That
	// destructor removes the view tokens and then takes itself off this list,
	// and it can wait seconds for the all-windows lock. Haiku went on after
	// 3 seconds; the window then erased tokens from a token space that was
	// already freed ("double free" in BTokenSpace::RemoveToken). A window
	// leaves the list in its destructor, so wait until the list is empty.
	// A slow window is logged once, and waited for.
	ServerWindow* slowWindow = NULL;
	fWindowListLock.Lock();
	while (!fWindowList.IsEmpty()) {
		ServerWindow* window = fWindowList.LastItem();
		sem_id deathSemaphore = window->DeathSemaphore();
		fWindowListLock.Unlock();

		// The semaphore is deleted at the end of ~ServerWindow, after the
		// window left the list.
		status_t status = MessageLooper::WaitForQuit(deathSemaphore, 3000000);

		fWindowListLock.Lock();
		if (!fWindowList.HasItem(window))
			continue;

		if (status == B_TIMED_OUT) {
			if (window != slowWindow) {
				slowWindow = window;
#ifndef HAIKU_TARGET_PLATFORM_LIBBE_TEST
				// audit A1-1: name the window and its thread, so the thread
				// list shows what it waits for (Haiku's read lock does not
				// record its readers)
				syslog(LOG_ERR, "ServerApp %s: ServerWindow \"%s\" (thread %"
					B_PRId32 ") doesn't respond after 3 s, still waiting\n",
					Signature(), window->Title(), window->Thread());
#else
				debugger("ServerWindow doesn't respond!\n");
#endif
			}
		} else {
			// No semaphore to wait on (it could not be created): look again
			// shortly.
			fWindowListLock.Unlock();
			snooze(1000);
			fWindowListLock.Lock();
		}
	}
	fWindowListLock.Unlock();
// SPDX-SnippetEnd

	if (fMemoryAllocator != NULL)
		fMemoryAllocator->Detach();
	fMapLocker.Lock();

	while (!fBitmapMap.empty())
		_DeleteBitmap(fBitmapMap.begin()->second);

	while (!fPictureMap.empty())
		fPictureMap.begin()->second->SetOwner(NULL);

	fDesktop->GetCursorManager().DeleteCursors(fClientTeam);

	delete fAppFontManager;

	STRACE(("ServerApp %s::~ServerApp(): Exiting\n", Signature()));
}


/*!	\brief Checks if the application was initialized correctly
*/
status_t
ServerApp::InitCheck()
{
	if (fMessagePort < B_OK)
		return fMessagePort;

	if (fClientReplyPort < B_OK)
		return fClientReplyPort;

	if (fWindowListLock.InitCheck() < B_OK)
		return fWindowListLock.InitCheck();

	if (fMemoryAllocator == NULL)
		return B_NO_MEMORY;

	return B_OK;
}


void
ServerApp::Quit()
{
	Quit(-1);
}


/*!	\brief This quits the application and deletes it. You're not supposed
		to call its destructor directly.

	At the point you're calling this method, the application should already
	be removed from the application list.
*/
void
ServerApp::Quit(sem_id shutdownSemaphore)
{
	if (fThread < B_OK) {
		delete this;
		return;
	}

	// execute application deletion in the message looper thread

	fQuitting = true;
	PostMessage(kMsgAppQuit);

	send_data(fThread, 'QUIT', &shutdownSemaphore, sizeof(sem_id));
}


/*!	\brief Sets the ServerApp's active status
	\param value The new status of the ServerApp.

	This changes an internal flag and also sets the current cursor to the one
	specified by the application
*/
void
ServerApp::Activate(bool value)
{
	if (fIsActive == value)
		return;

	fIsActive = value;

	if (fIsActive) {
		// notify registrar about the active app
		BRoster::Private roster;
		roster.UpdateActiveApp(ClientTeam());

		if (_HasWindowUnderMouse()) {
			// Set the cursor to the application cursor, if any
			fDesktop->SetCursor(CurrentCursor());
		}
		fDesktop->HWInterface()->SetCursorVisible(fCursorHideLevel == 0);
	}
}


void
ServerApp::SetCurrentCursor(ServerCursor* cursor)
{
	fViewCursor.SetTo(cursor, false);

	fDesktop->SetCursor(CurrentCursor());
}


ServerCursor*
ServerApp::CurrentCursor() const
{
	if (fViewCursor != NULL)
		return fViewCursor;

	return fAppCursor;
}


bool
ServerApp::AddWindow(ServerWindow* window)
{
	BAutolock locker(fWindowListLock);

	return fWindowList.AddItem(window);
}


void
ServerApp::RemoveWindow(ServerWindow* window)
{
	BAutolock locker(fWindowListLock);

	fWindowList.RemoveItem(window);
}


bool
ServerApp::InWorkspace(int32 index) const
{
	BAutolock locker(fWindowListLock);

	// we could cache this, but then we'd have to recompute the cached
	// value every time a window has closed or changed workspaces

	// TODO: support initial application workspace!

	for (int32 i = fWindowList.CountItems(); i-- > 0;) {
		ServerWindow* serverWindow = fWindowList.ItemAt(i);

		const Window* window = serverWindow->Window();
		if (window == NULL || window->IsOffscreenWindow())
			continue;

		// only normal and unhidden windows count

		if (window->IsNormal() && !window->IsHidden()
			&& window->InWorkspace(index))
			return true;
	}

	return false;
}


uint32
ServerApp::Workspaces() const
{
	uint32 workspaces = 0;

	BAutolock locker(fWindowListLock);

	// we could cache this, but then we'd have to recompute the cached
	// value every time a window has closed or changed workspaces

	for (int32 i = fWindowList.CountItems(); i-- > 0;) {
		ServerWindow* serverWindow = fWindowList.ItemAt(i);

		const Window* window = serverWindow->Window();
		if (window == NULL || window->IsOffscreenWindow())
			continue;

		// only normal and unhidden windows count

		if (window->IsNormal() && !window->IsHidden())
			workspaces |= window->Workspaces();
	}

	// TODO: add initial application workspace!
	return workspaces;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static const int32 kR5MaxShotScreens = 16;

// The most strings one request can hold: a message has at most 64 KiB
// (link_message.h), and each string takes at least its length.
static const int32 kMaxStringCount = 64 * 1024 / (int32)sizeof(int32);

static const int32 kMaxGlyphShapes = 64 * 1024;


/*!	Whether a program's pointer has a size that fits the 32 bit sizes of
	ServerBitmap, with 8 bytes per pixel.
*/
static bool
valid_cursor_size(const BRect& frame)
{
	return frame.left <= frame.right && frame.top <= frame.bottom
		&& frame.right - frame.left < 8192 && frame.bottom - frame.top < 8192;
}


/*!	Pixels of the screens (\a real, in desktop coordinates) as width by height
	at \a to in \a bitmap. The caller has exclusive access.
*/
static bool
r5_read_pixels(Desktop* desktop, ServerBitmap* bitmap, bool drawCursor,
	BRect real, BPoint to, int32 width, int32 height)
{
	::HWInterface* interface = desktop->HWInterface();
	if (interface->R5CountOutputs() > 0) {
		RenderingBuffer* back = interface->BackBuffer();
		return back != NULL && r5_import_scaled(bitmap, back, real, to, width,
			height) == B_OK;
	}
	RenderingBuffer* front = interface->FrontBuffer();
	if (front == NULL)
		return false;
	BRect part = real & BRect(0, 0, front->Width() - 1, front->Height() - 1);
	if (!part.IsValid())
		return true;
	// as many pixels as units: nothing to scale
	if (to == B_ORIGIN && part.IntegerWidth() + 1 == width
		&& part.IntegerHeight() + 1 == height) {
		return desktop->GetDrawingEngine()->ReadBitmap(bitmap, drawCursor,
			part) == B_OK;
	}
	BReference<UtilityBitmap> pixels(new(std::nothrow) UtilityBitmap(
		part.OffsetToCopy(B_ORIGIN), B_RGB32, 0), true);
	BReference<UtilityBitmap> scaled;
	if (pixels.IsSet() && pixels->IsValid()
		&& desktop->GetDrawingEngine()->ReadBitmap(pixels.Get(), drawCursor,
			part) == B_OK)
		scaled.SetTo(r5_scaled_bitmap(pixels.Get(), width, height), true);
	return scaled.IsSet() && bitmap->ImportBits(scaled->Bits(),
		scaled->BitsLength(), scaled->BytesPerRow(), scaled->ColorSpace(),
		B_ORIGIN, to, width, height) == B_OK;
}


bool
r5_read_desktop_pixels(Desktop* desktop, ServerBitmap* bitmap,
	bool drawCursor, BRect real, int32 width, int32 height)
{
	if (desktop->HWInterface() == NULL || bitmap->Bits() == NULL)
		return false;
	memset(bitmap->Bits(), 0, bitmap->BitsLength());
	if (!desktop->GetDrawingEngine()->LockExclusiveAccess())
		return false;
	bool success = r5_read_pixels(desktop, bitmap, drawCursor, real, B_ORIGIN,
		width, height);
	desktop->GetDrawingEngine()->UnlockExclusiveAccess();
	return success;
}


/*!	r5_read_desktop_screen() with display scaling: each screen's pixels, made
	as small as the logical units of bounds (desktop coordinates).
*/
static bool
r5_read_scaled_screen(Desktop* desktop, ServerBitmap* bitmap,
	bool drawCursor, BRect bounds)
{
	if (desktop->HWInterface() == NULL || bitmap->Bits() == NULL)
		return false;
	BRect logical[kR5MaxShotScreens];
	BRect real[kR5MaxShotScreens];
	int32 count = 0;
	{
		AutoReadLocker _(desktop->ScreenLocker());
		const VirtualScreen& screens = desktop->VirtualScreen();
		for (int32 i = 0; i < screens.CountScreens()
				&& count < kR5MaxShotScreens; i++) {
			BRect part = screens.ScreenFrameAt(i) & bounds;
			if (!part.IsValid())
				continue;
			logical[count] = part;
			real[count++] = screens.R5MapFor(part.LeftTop()).ToReal(part);
		}
	}
	memset(bitmap->Bits(), 0, bitmap->BitsLength());

	if (!desktop->GetDrawingEngine()->LockExclusiveAccess())
		return false;
	bool success = count > 0;
	for (int32 i = 0; i < count; i++) {
		success = r5_read_pixels(desktop, bitmap, drawCursor, real[i],
			logical[i].LeftTop() - bounds.LeftTop(),
			logical[i].IntegerWidth() + 1, logical[i].IntegerHeight() + 1)
			&& success;
	}
	desktop->GetDrawingEngine()->UnlockExclusiveAccess();
	return success;
}


// AS_READ_BITMAP for one desktop; moved here from ServerApp::_DispatchMessage
// (Sign in reads the shown desktop with AppServer::R5ReadShownScreen()).
// The area is in client coordinates (main screen at (0, 0)).
static bool
r5_read_desktop_screen(Desktop* desktop, ServerBitmap* bitmap,
	bool drawCursor, BRect bounds)
{
	bounds = desktop->VirtualScreen().R5FromClient(bounds);

	// Display scaling: the picture has the logical size (owner, 24 Dec 2026)
	if (desktop->VirtualScreen().R5IsScaled())
		return r5_read_scaled_screen(desktop, bitmap, drawCursor, bounds);

	bool success = false;
	// More than one screen (docs/DISPLAY-CORE.md): the front buffer is the
	// first screen's only, at its own place; the back buffer is the whole
	// desktop in desktop coordinates. Only the parts on a screen are read;
	// a gap between screens stays black. The pointer is not drawn in
	// (Screenshot draws its own).
	::HWInterface* r5Interface = desktop->HWInterface();
	if (r5Interface != NULL && r5Interface->R5CountOutputs() > 0) {
		BRegion r5Screens;
		{
			AutoReadLocker _(desktop->ScreenLocker());
			desktop->VirtualScreen().GetScreenRegion(r5Screens);
		}
		BRegion r5Bounds(bounds);
		r5Screens.IntersectWith(&r5Bounds);
		if (desktop->GetDrawingEngine()->LockExclusiveAccess()) {
			RenderingBuffer* back = r5Interface->BackBuffer();
			if (back != NULL && bitmap->Bits() != NULL) {
				memset(bitmap->Bits(), 0, bitmap->BitsLength());
				success = true;
				for (int32 i = 0; i < r5Screens.CountRects(); i++) {
					BRect part = r5Screens.RectAt(i)
						& BRect(0, 0, back->Width() - 1, back->Height() - 1);
					if (!part.IsValid())
						continue;
					success = bitmap->ImportBits(back->Bits(),
						back->BitsLength(), back->BytesPerRow(),
						back->ColorSpace(), part.LeftTop(),
						BPoint(part.left - bounds.left,
							part.top - bounds.top),
						part.IntegerWidth() + 1,
						part.IntegerHeight() + 1) == B_OK && success;
				}
			}
			desktop->GetDrawingEngine()->UnlockExclusiveAccess();
		}
		return success;
	}

	if (desktop->GetDrawingEngine()->LockExclusiveAccess()) {
		success = desktop->GetDrawingEngine()->ReadBitmap(bitmap, drawCursor,
			bounds) == B_OK;
		desktop->GetDrawingEngine()->UnlockExclusiveAccess();
	}
	return success;
}
// SPDX-SnippetEnd


/*!	\brief Acquires a reference of the desired bitmap, if available.
	\param token ID token of the bitmap to find
	\return The bitmap having that ID or NULL if not found
*/
ServerBitmap*
ServerApp::GetBitmap(int32 token) const
{
	if (token < 1)
		return NULL;

	BAutolock _(fMapLocker);

	ServerBitmap* bitmap = _FindBitmap(token);
	if (bitmap == NULL)
		return NULL;

	bitmap->AcquireReference();

	return bitmap;
}


ServerPicture*
ServerApp::CreatePicture(const ServerPicture* original)
{
	BReference<ServerPicture> picture;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 DruSatori
// SPDX-License-Identifier: MIT
	if (original != NULL) {
		picture.SetTo(new(std::nothrow) ServerPicture(*original), true);
		if (picture != NULL && !picture->NestCopies(*original, this))
			return NULL;
	} else
		picture.SetTo(new(std::nothrow) ServerPicture(), true);
// SPDX-SnippetEnd

	if (picture != NULL && !picture->SetOwner(this))
		return NULL;

	return picture.Detach();
}


ServerPicture*
ServerApp::GetPicture(int32 token) const
{
	if (token < 1)
		return NULL;

	BAutolock _(fMapLocker);

	ServerPicture* picture = _FindPicture(token);
	if (picture == NULL)
		return NULL;

	picture->AcquireReference();

	return picture;
}


/*! To be called only by ServerPicture itself.*/
bool
ServerApp::AddPicture(ServerPicture* picture)
{
	BAutolock _(fMapLocker);

	ASSERT(picture->Owner() == NULL);

	try {
		fPictureMap.insert(std::make_pair(picture->Token(), BReference<ServerPicture>(picture, false)));
	} catch (std::bad_alloc& exception) {
		return false;
	}

	return true;
}


/*! To be called only by ServerPicture itself.*/
void
ServerApp::RemovePicture(ServerPicture* picture)
{
	BAutolock _(fMapLocker);

	ASSERT(picture->Owner() == this);

	fPictureMap.erase(picture->Token());
}


/*!	\brief Send a message to the ServerApp's BApplication
	\param message The message to send
*/
void
ServerApp::SendMessageToClient(BMessage* message) const
{
	status_t status = fHandlerMessenger.SendMessage(message, (BHandler*)NULL,
		100000);
	if (status != B_OK) {
		syslog(LOG_ERR, "app %s send to client failed: %s\n", Signature(),
			strerror(status));
	}
}


// #pragma mark - private methods


void
ServerApp::_GetLooperName(char* name, size_t length)
{
	snprintf(name, length, "a:%" B_PRId32 ":%s", ClientTeam(), SignatureLeaf());
}


/*!	\brief Handler function for BApplication API messages
	\param code Identifier code for the message. Equivalent to BMessage::what
	\param buffer Any attachments

	Note that the buffer's exact format is determined by the particular message.
	All attachments are placed in the buffer via a PortLink, so it will be a
	matter of casting and incrementing an index variable to access them.
*/
void
ServerApp::_DispatchMessage(int32 code, BPrivate::LinkReceiver& link)
{
	switch (code) {
		case AS_REGISTER_INPUT_SERVER:
		{
			EventStream* stream
				= new(std::nothrow) InputServerStream(fHandlerMessenger);
			if (stream != NULL
				&& (!stream->IsValid() || !gInputManager->AddStream(stream))) {
				delete stream;
				break;
			}

			// TODO: this should be done using notifications (so that an
			// abandoned stream will get noticed directly)
			if (fDesktop->EventDispatcher().InitCheck() != B_OK)
				fDesktop->EventDispatcher().SetTo(gInputManager->GetStream());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The desktop was laid out before input_server started: it gets
			// all screens now, not only the main one (#4760).
			fDesktop->R5SendScreensToInput();
// SPDX-SnippetEnd
			break;
		}

		case AS_APP_CRASHED:
			// Allow the debugger to show its window: if needed, remove any
			// kWindowScreenFeels from the windows of this application
			if (fDesktop->LockAllWindows()) {
				if (fWindowListLock.Lock()) {
					for (int32 i = fWindowList.CountItems(); i-- > 0;) {
						ServerWindow* serverWindow = fWindowList.ItemAt(i);

						Window* window = serverWindow->Window();
						if (window == NULL || window->IsOffscreenWindow())
							continue;

						if (window->Feel() == kWindowScreenFeel)
							fDesktop->SetWindowFeel(window, B_NORMAL_WINDOW_FEEL);
					}

					fWindowListLock.Unlock();
				}
				fDesktop->UnlockAllWindows();
			}
			break;

		case AS_DUMP_ALLOCATOR:
			fMemoryAllocator->Dump();
			break;
		case AS_DUMP_BITMAPS:
		{
			fMapLocker.Lock();

			debug_printf("Application %" B_PRId32 ", %s: %d bitmaps:\n",
				ClientTeam(), Signature(), (int)fBitmapMap.size());

			BitmapMap::const_iterator iterator = fBitmapMap.begin();
			for (; iterator != fBitmapMap.end(); iterator++) {
				ServerBitmap* bitmap = iterator->second;
				debug_printf("  [%" B_PRId32 "] %" B_PRId32 "x%" B_PRId32 ", "
					"area %" B_PRId32 ", size %" B_PRId32 "\n",
					bitmap->Token(), bitmap->Width(), bitmap->Height(),
					bitmap->Area(), bitmap->BitsLength());
			}
			fMapLocker.Unlock();
			break;
		}

		case AS_CREATE_WINDOW:
		case AS_CREATE_OFFSCREEN_WINDOW:
		{
			port_id clientReplyPort = -1;
			status_t status = _CreateWindow(code, link, clientReplyPort);

			// if successful, ServerWindow::Run() will already have replied
			if (status < B_OK) {
				// window creation failed, we need to notify the client
				BPrivate::LinkSender reply(clientReplyPort);
				reply.StartMessage(status);
				reply.Flush();
			}
			break;
		}

		case AS_GET_WINDOW_LIST:
		{
			team_id team;
			if (link.Read<team_id>(&team) == B_OK)
				fDesktop->WriteWindowList(team, fLink.Sender());
			break;
		}

		case AS_GET_WINDOW_INFO:
		{
			int32 serverToken;
			if (link.Read<int32>(&serverToken) == B_OK)
				fDesktop->WriteWindowInfo(serverToken, fLink.Sender());
			break;
		}

		case AS_GET_WINDOW_ORDER:
		{
			int32 workspace;
			if (link.Read<int32>(&workspace) == B_OK)
				fDesktop->WriteWindowOrder(workspace, fLink.Sender());
			break;
		}

		case AS_GET_APPLICATION_ORDER:
		{
			int32 workspace;
			if (link.Read<int32>(&workspace) == B_OK)
				fDesktop->WriteApplicationOrder(workspace, fLink.Sender());
			break;
		}

		case AS_MINIMIZE_TEAM:
		{
			team_id team;
			if (link.Read<team_id>(&team) == B_OK)
				fDesktop->MinimizeApplication(team);
			break;
		}

		case AS_BRING_TEAM_TO_FRONT:
		{
			team_id team;
			if (link.Read<team_id>(&team) == B_OK)
				fDesktop->BringApplicationToFront(team);
			break;
		}

		case AS_WINDOW_ACTION:
		{
			int32 token;
			int32 action;

			link.Read<int32>(&token);
			if (link.Read<int32>(&action) != B_OK)
				break;

			fDesktop->WindowAction(token, action);
			break;
		}

		// Decorator commands

		case AS_SET_DECORATOR:
		{
			// Attached Data:
			// path to decorator add-on

			BString path;
			link.ReadString(path);

			status_t error = gDecorManager.SetDecorator(path, fDesktop);

			fLink.StartMessage(error);
			fLink.Flush();

			break;
		}

		case AS_GET_DECORATOR:
		{
			fLink.StartMessage(B_OK);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			fLink.AttachString(
				gDecorManager.GetCurrentDecorator(fDesktop).String());
// SPDX-SnippetEnd
			fLink.Flush();
			break;
		}

		case AS_SET_CONTROL_LOOK:
		{
			STRACE(("ServerApp %s: Set ControlLook\n", Signature()));

			BString path;
			status_t error = B_ERROR;
			if (link.ReadString(path) == B_OK) {
				LockedDesktopSettings settings(fDesktop);
				error = settings.SetControlLook(path.String());
			}

			fLink.StartMessage(error);
			fLink.Flush();
			break;
		}

		case AS_GET_CONTROL_LOOK:
		{
			STRACE(("ServerApp %s: Get ControlLook\n", Signature()));

			if (fDesktop->LockSingleWindow()) {
				DesktopSettings settings(fDesktop);

				fLink.StartMessage(B_OK);
				fLink.AttachString(settings.ControlLook().String());
				fDesktop->UnlockSingleWindow();
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;
		}

		case AS_CREATE_BITMAP:
		{
			STRACE(("ServerApp %s: Received BBitmap creation request\n",
				Signature()));

			// Allocate a bitmap for an application

			// Attached Data:
			// 1) BRect bounds
			// 2) color_space space
			// 3) int32 bitmap_flags
			// 4) int32 bytes_per_row
			// 5) int32 screen_id

			// Reply Data:
			//	1) int32 server token
			//	2) area_id id of the area in which the bitmap data resides
			//	3) int32 area pointer offset used to calculate fBasePtr

			// First, let's attempt to allocate the bitmap
			BReference<ServerBitmap> bitmap;
			uint8 allocationFlags = kAllocator;

			BRect frame;
			color_space colorSpace;
			uint32 flags;
			int32 bytesPerRow;
			int32 screenID;

			link.Read<BRect>(&frame);
			link.Read<color_space>(&colorSpace);
			link.Read<uint32>(&flags);
			link.Read<int32>(&bytesPerRow);
			if (link.Read<int32>(&screenID) == B_OK) {
				// TODO: choose the right HWInterface with regards to the
				// screenID
				bitmap.SetTo(gBitmapManager->CreateBitmap(fMemoryAllocator,
					*fDesktop->HWInterface(), frame, colorSpace, flags,
					bytesPerRow, screenID, &allocationFlags), true);
			}

			STRACE(("ServerApp %s: Create Bitmap (%.1fx%.1f)\n",
				Signature(), frame.Width() + 1, frame.Height() + 1));

			if (bitmap != NULL && _AddBitmap(bitmap)) {
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(bitmap->Token());
				fLink.Attach<uint8>(allocationFlags);

				fLink.Attach<area_id>(bitmap->Area());
				fLink.Attach<ssize_t>(bitmap->AreaOffset());

				if ((allocationFlags & kFramebuffer) != 0)
					fLink.Attach<int32>(bitmap->BytesPerRow());
			} else {
				fLink.StartMessage(B_NO_MEMORY);
			}

			fLink.Flush();
			break;
		}

		case AS_DELETE_BITMAP:
		{
			STRACE(("ServerApp %s: received BBitmap delete request\n",
				Signature()));

			// Attached Data:
			// 1) int32 token
			int32 token;
			link.Read<int32>(&token);

			fMapLocker.Lock();

			ServerBitmap* bitmap = _FindBitmap(token);
			if (bitmap != NULL) {
				STRACE(("ServerApp %s: Deleting Bitmap %" B_PRId32 "\n",
					Signature(), token));

				_DeleteBitmap(bitmap);
			}

			fMapLocker.Unlock();
			break;
		}

		case AS_GET_BITMAP_OVERLAY_RESTRICTIONS:
		{
			overlay_restrictions restrictions;
			status_t status = B_ERROR;

			int32 token;
			if (link.Read<int32>(&token) != B_OK)
				break;

			BReference<ServerBitmap> bitmap(GetBitmap(token), true);
			if (bitmap != NULL) {
				STRACE(("ServerApp %s: Get overlay restrictions for bitmap "
					"%" B_PRId32 "\n", Signature(), token));

				status = fDesktop->HWInterface()->GetOverlayRestrictions(
					bitmap->Overlay(), &restrictions);
			}

			fLink.StartMessage(status);
			if (status == B_OK)
				fLink.Attach(&restrictions, sizeof(overlay_restrictions));

			fLink.Flush();
			break;
		}

		case AS_GET_BITMAP_SUPPORT_FLAGS:
		{
			uint32 colorSpace;
			if (link.Read<uint32>(&colorSpace) != B_OK)
				break;

			bool overlay = fDesktop->HWInterface()->CheckOverlayRestrictions(
				64, 64, (color_space)colorSpace);
			uint32 flags = overlay ? B_BITMAPS_SUPPORT_OVERLAY : 0;

			fLink.StartMessage(B_OK);
			fLink.Attach<int32>(flags);
			fLink.Flush();
			break;
		}

		case AS_RECONNECT_BITMAP:
		{
			// First, let's attempt to allocate the bitmap
			BReference<ServerBitmap> bitmap;

			BRect frame;
			color_space colorSpace;
			uint32 flags;
			int32 bytesPerRow;
			int32 screenID;
			area_id clientArea;
			size_t areaOffset;

			link.Read<BRect>(&frame);
			link.Read<color_space>(&colorSpace);
			link.Read<uint32>(&flags);
			link.Read<int32>(&bytesPerRow);
			link.Read<int32>(&screenID);
			link.Read<int32>(&clientArea);
			if (link.Read<size_t>(&areaOffset) == B_OK) {
				// TODO: choose the right HWInterface with regards to the
				// screenID
				bitmap.SetTo(gBitmapManager->CloneFromClient(clientArea, areaOffset,
					frame, colorSpace, flags, bytesPerRow), true);
			}

			if (bitmap != NULL && _AddBitmap(bitmap)) {
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(bitmap->Token());

				fLink.Attach<area_id>(bitmap->Area());

			} else {
				fLink.StartMessage(B_NO_MEMORY);
			}

			fLink.Flush();
			break;
		}

		// Picture ops

		case AS_CREATE_PICTURE:
		{
			// TODO: Maybe rename this to AS_UPLOAD_PICTURE ?
			STRACE(("ServerApp %s: Create Picture\n", Signature()));
			status_t status = B_NO_MEMORY;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 DruSatori
// SPDX-License-Identifier: MIT
			BReference<ServerPicture> picture(CreatePicture(), true);
			if (picture != NULL) {
				bool nested = true;
				int32 subPicturesCount = 0;
				link.Read<int32>(&subPicturesCount);
				for (int32 i = 0; i < subPicturesCount; i++) {
					int32 token = -1;
					if (link.Read<int32>(&token) != B_OK)
						break;

					BAutolock _(fMapLocker);
					if (ServerPicture* subPicture = _FindPicture(token)) {
						if (picture->NestPicture(subPicture) < 0)
							nested = false;
					}
				}
				status = picture->ImportData(link);
				if (status == B_OK && !nested)
					status = B_ERROR;
				if (status != B_OK)
					picture->SetOwner(NULL);
			}
// SPDX-SnippetEnd
			if (status == B_OK) {
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(picture->Token());
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_DELETE_PICTURE:
		{
			STRACE(("ServerApp %s: Delete Picture\n", Signature()));
			int32 token;
			if (link.Read<int32>(&token) == B_OK) {
				BAutolock _(fMapLocker);

				ServerPicture* picture = _FindPicture(token);
				if (picture != NULL)
					picture->SetOwner(NULL);
			}
			break;
		}

		case AS_CLONE_PICTURE:
		{
			STRACE(("ServerApp %s: Clone Picture\n", Signature()));
			int32 token;
			BReference<ServerPicture> original;
			if (link.Read<int32>(&token) == B_OK)
				original.SetTo(GetPicture(token), true);

			if (original != NULL) {
				BReference<ServerPicture> cloned(CreatePicture(original), true);
				if (cloned != NULL) {
					fLink.StartMessage(B_OK);
					fLink.Attach<int32>(cloned->Token());
				} else
					fLink.StartMessage(B_NO_MEMORY);
			} else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();
			break;
		}

		case AS_DOWNLOAD_PICTURE:
		{
			STRACE(("ServerApp %s: Download Picture\n", Signature()));
			int32 token;
			link.Read<int32>(&token);
			BReference<ServerPicture> picture(GetPicture(token), true);
			if (picture != NULL) {
				picture->ExportData(fLink);
					// ExportData() calls StartMessage() already
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;
		}

		case AS_CURRENT_WORKSPACE:
			STRACE(("ServerApp %s: get current workspace\n", Signature()));

			if (fDesktop->LockSingleWindow()) {
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(fDesktop->CurrentWorkspace());
				fDesktop->UnlockSingleWindow();
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;

		case AS_ACTIVATE_WORKSPACE:
		{
			STRACE(("ServerApp %s: activate workspace\n", Signature()));

			// TODO: See above
			int32 index;
			link.Read<int32>(&index);

			bool takeFocusWindowThere;
			link.Read<bool>(&takeFocusWindowThere);

			fDesktop->SetWorkspace(index, takeFocusWindowThere);
			break;
		}

		case AS_SET_WORKSPACE_LAYOUT:
		{
			int32 newColumns;
			int32 newRows;
			if (link.Read<int32>(&newColumns) == B_OK
				&& link.Read<int32>(&newRows) == B_OK)
				fDesktop->SetWorkspacesLayout(newColumns, newRows);
			break;
		}

		case AS_GET_WORKSPACE_LAYOUT:
		{
			if (fDesktop->LockSingleWindow()) {
				DesktopSettings settings(fDesktop);

				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(settings.WorkspacesColumns());
				fLink.Attach<int32>(settings.WorkspacesRows());

				fDesktop->UnlockSingleWindow();
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;
		}

		case AS_IDLE_TIME:
			STRACE(("ServerApp %s: idle time\n", Signature()));

			fLink.StartMessage(B_OK);
			fLink.Attach<bigtime_t>(fDesktop->EventDispatcher().IdleTime());
			fLink.Flush();
			break;

		case AS_SHOW_CURSOR:
		{
			STRACE(("ServerApp %s: Show Cursor\n", Signature()));
			fCursorHideLevel--;
			if (fCursorHideLevel < 0)
				fCursorHideLevel = 0;
			fDesktop->HWInterface()->SetCursorVisible(fCursorHideLevel == 0);
			break;
		}

		case AS_HIDE_CURSOR:
		{
			STRACE(("ServerApp %s: Hide Cursor\n", Signature()));
			fCursorHideLevel++;
			fDesktop->HWInterface()->SetCursorVisible(fCursorHideLevel == 0);
			break;
		}

		case AS_OBSCURE_CURSOR:
		{
			STRACE(("ServerApp %s: Obscure Cursor\n", Signature()));
			fDesktop->HWInterface()->ObscureCursor();
			break;
		}

		case AS_QUERY_CURSOR_HIDDEN:
		{
			STRACE(("ServerApp %s: Received IsCursorHidden request\n",
				Signature()));

			fLink.StartMessage(fCursorHideLevel > 0 ? B_OK : B_ERROR);
			fLink.Flush();
			break;
		}

		case AS_SET_CURSOR:
		{
			STRACE(("ServerApp %s: SetCursor\n", Signature()));

			// Attached data:
			// 1) bool flag to send a reply
			// 2) int32 token ID of the cursor to set
			// 3) port_id port to receive a reply. Only exists if the sync flag
			//    is true.
			bool sync;
			int32 token;

			link.Read<bool>(&sync);
			if (link.Read<int32>(&token) != B_OK)
				break;

			if (!fDesktop->GetCursorManager().Lock())
				break;

			fAppCursor.SetTo(fDesktop->GetCursorManager().FindCursor(token), false);

			fDesktop->GetCursorManager().Unlock();

			if (_HasWindowUnderMouse())
				fDesktop->SetCursor(CurrentCursor());

			if (sync) {
				// The application is expecting a reply
				fLink.StartMessage(B_OK);
				fLink.Flush();
			}
			break;
		}

		case AS_SET_VIEW_CURSOR:
		{
			STRACE(("ServerApp %s: AS_SET_VIEW_CURSOR:\n", Signature()));

			ViewSetViewCursorInfo info;
			if (link.Read<ViewSetViewCursorInfo>(&info) != B_OK)
				break;

			if (fDesktop->GetCursorManager().Lock()) {
				BReference<ServerCursor> cursor(fDesktop->GetCursorManager().FindCursor(
					info.cursorToken), false);

				fDesktop->GetCursorManager().Unlock();

				// We need to acquire the write lock here, since we cannot
				// afford that the window thread to which the view belongs
				// is running and messing with that same view.
				fDesktop->LockAllWindows();

				// Find the corresponding view by the given token. It's ok
				// if this view does not exist anymore, since it may have
				// already be deleted in the window thread before this
				// message got here.
				View* view;
				if (fViewTokens.GetToken(info.viewToken, B_HANDLER_TOKEN,
					(void**)&view) == B_OK) {
					// Set the cursor on the view.
					view->SetCursor(cursor);

					// The cursor might need to be updated now.
					Window* window = view->Window();
					if (window != NULL && window->IsFocus()) {
						if (fDesktop->ViewUnderMouse(window) == view->Token())
							SetCurrentCursor(cursor);
					}
				}

				fDesktop->UnlockAllWindows();
			}

			if (info.sync) {
				// sync the client (it can now delete the cursor)
				fLink.StartMessage(B_OK);
				fLink.Flush();
			}
			break;
		}

		case AS_CREATE_CURSOR:
		{
			STRACE(("ServerApp %s: Create Cursor\n", Signature()));

			// Attached data:
			// 1) 68 bytes of fAppCursor data
			// 2) port_id reply port

			status_t status = B_ERROR;
			uint8 cursorData[68];
			ServerCursor* cursor = NULL;

//			if (link.Read(cursorData, sizeof(cursorData)) >= B_OK) {
//				cursor = new (nothrow) ServerCursor(cursorData);
//				if (cursor == NULL)
//					status = B_NO_MEMORY;
//			}
//
//			if (cursor != NULL) {
//				cursor->SetOwningTeam(fClientTeam);
//				fDesktop->GetCursorManager().AddCursor(cursor);
//
//				// Synchronous message - BApplication is waiting on the cursor's ID
//				fLink.StartMessage(B_OK);
//				fLink.Attach<int32>(cursor->Token());
//			} else
//				fLink.StartMessage(status);

			if (link.Read(cursorData, sizeof(cursorData)) >= B_OK) {
				cursor = fDesktop->GetCursorManager().CreateCursor(fClientTeam,
					cursorData);
				if (cursor == NULL)
					status = B_NO_MEMORY;
			}

			if (cursor != NULL) {
				// Synchronous message - BApplication is waiting on the
				// cursor's ID
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(cursor->Token());
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_CREATE_CURSOR_BITMAP:
		{
			STRACE(("ServerApp %s: Create Cursor bitmap\n", Signature()));

			status_t status = B_ERROR;

			int32 size = 0, bytesPerRow = 0;
			BRect cursorRect;
			color_space colorspace = B_RGBA32;
			BPoint hotspot;
			ServerCursor* cursor = NULL;

			if (link.Read<BRect>(&cursorRect) == B_OK
				&& link.Read<BPoint>(&hotspot) == B_OK
				&& link.Read<color_space>(&colorspace) == B_OK
				&& link.Read<int32>(&bytesPerRow) == B_OK
				&& link.Read<int32>(&size) == B_OK
				&& size > 0) {

				BStackOrHeapArray<uint8, 256> byteArray(size);
				if (!byteArray.IsValid()) {
					status = B_NO_MEMORY;
				} else if (link.Read(byteArray, size) == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					if (valid_cursor_size(cursorRect)) {
						cursor = fDesktop->GetCursorManager().CreateCursor(
							fClientTeam, cursorRect, colorspace, 0, hotspot);
					}
					if (cursor != NULL && cursor->Bits() == NULL) {
						// an unknown color space, or no memory
						fDesktop->GetCursorManager().RemoveCursor(cursor);
						cursor = NULL;
					}
// SPDX-SnippetEnd
					if (cursor == NULL)
						status = B_NO_MEMORY;
					else
						cursor->ImportBits(byteArray, size, bytesPerRow, colorspace);
				}
			}

			if (cursor != NULL) {
				// Synchronous message - BApplication is waiting on the
				// cursor's ID
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(cursor->Token());
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_CLONE_CURSOR:
		{
			STRACE(("ServerApp %s: Reference BCursor\n", Signature()));

			// Attached data:
			// 1) int32 token ID of the cursor to clone

			int32 token;
			if (link.Read<int32>(&token) != B_OK)
				break;

			status_t status = B_ERROR;
			ServerCursor* cursor = NULL;

			if (fDesktop->GetCursorManager().Lock()) {
				ServerCursor* existingCursor
					= fDesktop->GetCursorManager().FindCursor(token);
				if (existingCursor != NULL)
					cursor = new(std::nothrow) ServerCursor(existingCursor);
				if (cursor != NULL) {
					cursor->SetOwningTeam(fClientTeam);
					token = fDesktop->GetCursorManager().AddCursor(cursor);
					if (token < 0) {
						delete cursor;
						cursor = NULL;
					}
				}

				fDesktop->GetCursorManager().Unlock();
			}

			if (cursor != NULL) {
				// Synchronous message - BApplication is waiting on the
				// cursor's ID
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(cursor->Token());
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_DELETE_CURSOR:
		{
			STRACE(("ServerApp %s: Delete BCursor\n", Signature()));

			// Attached data:
			// 1) int32 token ID of the cursor to delete

			int32 token;
			if (link.Read<int32>(&token) != B_OK)
				break;

			if (!fDesktop->GetCursorManager().Lock())
				break;

			ServerCursor* cursor
				= fDesktop->GetCursorManager().FindCursor(token);
			if (cursor != NULL && cursor->OwningTeam() == fClientTeam)
				fDesktop->GetCursorManager().RemoveCursor(cursor);

			fDesktop->GetCursorManager().Unlock();

			break;
		}

		case AS_GET_CURSOR_POSITION:
		{
			STRACE(("ServerApp %s: Get Cursor position\n", Signature()));

			// Returns
			// 1) BPoint mouse location
			// 2) int32 button state

			BPoint where;
			int32 buttons;
			fDesktop->GetLastMouseState(&where, &buttons);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			where = fDesktop->VirtualScreen().R5ToClient(where);
// SPDX-SnippetEnd
			fLink.StartMessage(B_OK);
			fLink.Attach<BPoint>(where);
			fLink.Attach<int32>(buttons);
			fLink.Flush();
			break;
		}

		case AS_GET_CURSOR_BITMAP:
		{
			STRACE(("ServerApp %s: Get Cursor bitmap\n", Signature()));

			// Returns
			// 1) uint32 number of data bytes of the bitmap
			// 2) uint32 cursor width in number of pixels
			// 3) uint32 cursor height in number of pixels
			// 4) BPoint cursor hot spot
			// 5) cursor bitmap data

			ServerCursorReference cursorRef = fDesktop->Cursor();
			ServerCursor* cursor = cursorRef.Get();
			if (cursor != NULL) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				// Display scaling: the system's own pointers have the size
				// of the pixels; a program gets the logical size, as in a
				// screen shot. Its own pointer is the one it made.
				float scale = fDesktop->VirtualScreen().R5Scale();
				if (scale != 1.0f && cursor->OwningTeam() < 0) {
					BReference<UtilityBitmap> scaled(r5_scaled_bitmap(cursor,
						max_c((int32)(cursor->Width() / scale + 0.5f), 1),
						max_c((int32)(cursor->Height() / scale + 0.5f), 1)),
						true);
					if (scaled.IsSet()) {
						BPoint spot = cursor->GetHotSpot();
						fLink.StartMessage(B_OK);
						fLink.Attach<uint32>(scaled->BitsLength());
						fLink.Attach<uint32>(scaled->Width());
						fLink.Attach<uint32>(scaled->Height());
						fLink.Attach<color_space>(scaled->ColorSpace());
						fLink.Attach<BPoint>(BPoint(floorf(spot.x / scale),
							floorf(spot.y / scale)));
						fLink.Attach(scaled->Bits(), scaled->BitsLength());
						fLink.Flush();
						break;
					}
				}
// SPDX-SnippetEnd
				uint32 size = cursor->BitsLength();
				fLink.StartMessage(B_OK);
				fLink.Attach<uint32>(size);
				fLink.Attach<uint32>(cursor->Width());
				fLink.Attach<uint32>(cursor->Height());
				fLink.Attach<color_space>(cursor->ColorSpace());
				fLink.Attach<BPoint>(cursor->GetHotSpot());
				fLink.Attach(cursor->Bits(), size);
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();

			break;
		}

		case AS_GET_SCROLLBAR_INFO:
		{
			STRACE(("ServerApp %s: Get ScrollBar info\n", Signature()));

			if (fDesktop->LockSingleWindow()) {
				scroll_bar_info info;
				DesktopSettings settings(fDesktop);
				settings.GetScrollBarInfo(info);

				fLink.StartMessage(B_OK);
				fLink.Attach<scroll_bar_info>(info);
				fDesktop->UnlockSingleWindow();
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;
		}

		case AS_SET_SCROLLBAR_INFO:
		{
			STRACE(("ServerApp %s: Set ScrollBar info\n", Signature()));

			// Attached Data:
			// 1) scroll_bar_info scroll bar info structure

			scroll_bar_info info;
			if (link.Read<scroll_bar_info>(&info) == B_OK) {
				LockedDesktopSettings settings(fDesktop);
				settings.SetScrollBarInfo(info);
			}

			fLink.StartMessage(B_OK);
			fLink.Flush();
			break;
		}

		case AS_GET_MENU_INFO:
		{
			STRACE(("ServerApp %s: Get menu info\n", Signature()));
			if (fDesktop->LockSingleWindow()) {
				menu_info info;
				DesktopSettings settings(fDesktop);
				settings.GetMenuInfo(info);

				fLink.StartMessage(B_OK);
				fLink.Attach<menu_info>(info);

				fDesktop->UnlockSingleWindow();
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;
		}

		case AS_SET_MENU_INFO:
		{
			STRACE(("ServerApp %s: Set menu info\n", Signature()));
			menu_info info;
			if (link.Read<menu_info>(&info) == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				info.f_family[sizeof(info.f_family) - 1] = '\0';
				info.f_style[sizeof(info.f_style) - 1] = '\0';
// SPDX-SnippetEnd
				LockedDesktopSettings settings(fDesktop);
				settings.SetMenuInfo(info);
					// TODO: SetMenuInfo() should do some validity check, so
					//	that the answer we're giving can actually be useful
			}

			fLink.StartMessage(B_OK);
			fLink.Flush();

			BMessage message(B_MENU_INFO_UPDATED);
			fDesktop->BroadcastToAllClients(&message);
			break;
		}

		case AS_SET_MOUSE_MODE:
		{
			STRACE(("ServerApp %s: Set Mouse Focus mode\n",
				Signature()));

			// Attached Data:
			// 1) enum mode_mouse mouse focus mode

			mode_mouse mouseMode;
			if (link.Read<mode_mouse>(&mouseMode) == B_OK) {
				LockedDesktopSettings settings(fDesktop);
				settings.SetMouseMode(mouseMode);
			}
			break;
		}

		case AS_GET_MOUSE_MODE:
		{
			STRACE(("ServerApp %s: Get Mouse Focus mode\n",
				Signature()));

			if (fDesktop->LockSingleWindow()) {
				DesktopSettings settings(fDesktop);

				fLink.StartMessage(B_OK);
				fLink.Attach<mode_mouse>(settings.MouseMode());

				fDesktop->UnlockSingleWindow();
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;
		}

		case AS_SET_FOCUS_FOLLOWS_MOUSE_MODE:
		{
			STRACE(("ServerApp %s: Set Focus Follows Mouse mode\n", Signature()));

			// Attached Data:
			// 1) enum mode_focus_follows_mouse FFM mouse mode

			mode_focus_follows_mouse focusFollowsMousMode;
			if (link.Read<mode_focus_follows_mouse>(&focusFollowsMousMode) == B_OK) {
				LockedDesktopSettings settings(fDesktop);
				settings.SetFocusFollowsMouseMode(focusFollowsMousMode);
			}
			break;
		}

		case AS_GET_FOCUS_FOLLOWS_MOUSE_MODE:
		{
			STRACE(("ServerApp %s: Get Focus Follows Mouse mode\n", Signature()));

			if (fDesktop->LockSingleWindow()) {
				DesktopSettings settings(fDesktop);

				fLink.StartMessage(B_OK);
				fLink.Attach<mode_focus_follows_mouse>(
					settings.FocusFollowsMouseMode());

				fDesktop->UnlockSingleWindow();
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;
		}

		case AS_SET_ACCEPT_FIRST_CLICK:
		{
			STRACE(("ServerApp %s: Set Accept First Click\n", Signature()));

			// Attached Data:
			// 1) bool accept_first_click

			bool acceptFirstClick;
			if (link.Read<bool>(&acceptFirstClick) == B_OK) {
				LockedDesktopSettings settings(fDesktop);
				settings.SetAcceptFirstClick(acceptFirstClick);
			}
			break;
		}

		case AS_GET_ACCEPT_FIRST_CLICK:
		{
			STRACE(("ServerApp %s: Get Accept First Click\n", Signature()));

			if (fDesktop->LockSingleWindow()) {
				DesktopSettings settings(fDesktop);

				fLink.StartMessage(B_OK);
				fLink.Attach<bool>(settings.AcceptFirstClick());

				fDesktop->UnlockSingleWindow();
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;
		}

		case AS_GET_SHOW_ALL_DRAGGERS:
		{
			STRACE(("ServerApp %s: Get Show All Draggers\n", Signature()));

			if (fDesktop->LockSingleWindow()) {
				DesktopSettings settings(fDesktop);

				fLink.StartMessage(B_OK);
				fLink.Attach<bool>(settings.ShowAllDraggers());

				fDesktop->UnlockSingleWindow();
			} else
				fLink.StartMessage(B_ERROR);

			fLink.Flush();
			break;
		}

		case AS_SET_SHOW_ALL_DRAGGERS:
		{
			STRACE(("ServerApp %s: Set Show All Draggers\n", Signature()));

			bool changed = false;
			bool show;
			if (link.Read<bool>(&show) == B_OK) {
				LockedDesktopSettings settings(fDesktop);
				if (show != settings.ShowAllDraggers()) {
					settings.SetShowAllDraggers(show);
					changed = true;
				}
			}

			if (changed)
				fDesktop->BroadcastToAllApps(kMsgUpdateShowAllDraggers);
			break;
		}

		case kMsgUpdateShowAllDraggers:
		{
			bool show = false;
			if (fDesktop->LockSingleWindow()) {
				DesktopSettings settings(fDesktop);
				show = settings.ShowAllDraggers();
				fDesktop->UnlockSingleWindow();
			}
			BMessage update(_SHOW_DRAG_HANDLES_);
			update.AddBool("show", show);

			SendMessageToClient(&update);
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case kMsgWindowEffectsChanged:
		{
			// To the program: whether the effects show now, and which are on
			// (BAppearanceKit::B_WINDOW_EFFECTS_CHANGED, docs/LIBR5.md)
			uint32 effects = 0;
			if (fDesktop->LockSingleWindow()) {
				DesktopSettings settings(fDesktop);
				effects = settings.WindowEffects();
				fDesktop->UnlockSingleWindow();
			}
			Compositor* compositor = fDesktop->GetCompositor();
			BMessage update(kWindowEffectsChangedMessage);
			update.AddBool("active", compositor != NULL
				&& compositor->IsActive());
			update.AddUInt32("effects", effects);
			SendMessageToClient(&update);
			break;
		}
// SPDX-SnippetEnd

		/* font messages */

		case AS_ADD_FONT_FILE:
		{
			FTRACE(("ServerApp %s: Received BFont creation request\n",
				Signature()));

			// Add a font for an application from a file

			// Attached Data:
			// 1) char* - path to font on disk
			// 2) uint16 - index in font file
			// 3) uint16 - instance

			// Returns:
			// 1) uint16 - family ID of added font
			// 2) uint16 - style ID of added font
			// 3) uint16 - face of added font

			AutoLocker< ::FontManager> fontLock(fAppFontManager);

			if (fAppFontManager->CountFamilies() > MAX_USER_FONTS) {
				fLink.StartMessage(B_NOT_ALLOWED);
				fLink.Flush();
				break;
			}

			uint16 familyID, styleID;
			char* fontPath;
			uint16 index, instance;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t status = link.ReadString(&fontPath);
			if (status == B_OK) {
				link.Read<uint16>(&index);
				status = link.Read<uint16>(&instance);
				if (status == B_OK) {
					status = fAppFontManager->AddUserFontFromFile(fontPath,
						index, instance, familyID, styleID);
				}
				free(fontPath);
			}
// SPDX-SnippetEnd

			if (status != B_OK) {
				fLink.StartMessage(status);
			} else {
				ServerFont font;
				status = font.SetFamilyAndStyle(familyID, styleID,
					fAppFontManager);

				fLink.StartMessage(status);
				if (status == B_OK) {
					fLink.Attach<uint16>(font.FamilyID());
					fLink.Attach<uint16>(font.StyleID());
					fLink.Attach<uint16>(font.Face());
				}
			}

			fLink.Flush();
			break;
		}

		case AS_ADD_FONT_MEMORY:
		{
			FTRACE(("ServerApp %s: Received BFont memory creation request\n",
				Signature()));

			// Add a font for an application from a memory area

			// Attached Data:
			// 1) area_id - id of memory area where font resides
			// 2) size_t - size of memory area for font
			// 3) size_t - offset to start of font memory
			// 4) uint16 - index in font buffer
			// 5) uint16 - instance

			// Returns:
			// 1) uint16 - family ID of added font
			// 2) uint16 - style ID of added font
			// 3) uint16 - face of added font

			AutoLocker< ::FontManager> fontLock(fAppFontManager);

			if (fAppFontManager->CountFamilies() > MAX_USER_FONTS) {
				fLink.StartMessage(B_NOT_ALLOWED);
				fLink.Flush();
				break;
			}

			area_id fontAreaID, fontAreaCloneID;
			area_info fontAreaInfo;
			char* area_addr;
			size_t size, offset;
			uint16 index, instance;

			link.Read<int32>(&fontAreaID);
			link.Read<size_t>(&size);
			link.Read<size_t>(&offset);
			link.Read<uint16>(&index);
			link.Read<uint16>(&instance);
			fontAreaCloneID = clone_area("user font",
				(void **)&area_addr,
				B_ANY_ADDRESS,
				B_READ_AREA,
				fontAreaID);

			if (fontAreaCloneID < B_OK) {
				fLink.StartMessage(fontAreaCloneID);
				fLink.Flush();
				break;
			}

			status_t status = get_area_info(fontAreaCloneID, &fontAreaInfo);
			if (status == B_OK && offset >= fontAreaInfo.size)
				status = B_BAD_VALUE;
			if (status != B_OK) {
				fLink.StartMessage(status);
				fLink.Flush();
				delete_area(fontAreaCloneID);
				break;
			}

			size_t fontMemorySize = fontAreaInfo.size - offset;

			if (size == 0)
				size = fontMemorySize;

			// Check size of font area and reject if it's too large
			if (size > MAX_FONT_DATA_SIZE_BYTES
				|| size > fontMemorySize) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				delete_area(fontAreaCloneID);
				break;
			}

			FT_Byte* fontData = (FT_Byte*)(malloc (sizeof(FT_Byte) * size));
			if (fontData == NULL) {
				delete_area(fontAreaCloneID);
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}

			memcpy(fontData, (FT_Byte*)fontAreaInfo.address + offset, size);

			delete_area(fontAreaCloneID);

			uint16 familyID, styleID;

			status = fAppFontManager->AddUserFontFromMemory(fontData, size, index, instance,
				familyID, styleID);

			if (status != B_OK) {
				fLink.StartMessage(status);
				free(fontData);
			} else {
				ServerFont font;
				status = font.SetFamilyAndStyle(familyID, styleID,
					fAppFontManager);

				if (status == B_OK) {
					font.SetFontData(fontData, size);
					fLink.StartMessage(B_OK);
					fLink.Attach<uint16>(font.FamilyID());
					fLink.Attach<uint16>(font.StyleID());
					fLink.Attach<uint16>(font.Face());
				} else {
					fLink.StartMessage(status);
					free(fontData);
				}
			}

			fLink.Flush();
			break;
		}

		case AS_REMOVE_FONT:
		{
			STRACE(("ServerApp %s: Received BFont removal request\n",
				Signature()));

			// Remove an application-added font

			// Attached Data:
			// 1) uint16 - familyID of font to remove
			// 2) uint16 - styleID of font to remove

			uint16 familyID, styleID;
			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);

			status_t status = B_OK;

			AutoLocker< ::FontManager> fontLock(fAppFontManager);
			status = fAppFontManager->RemoveUserFont(familyID, styleID);

			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_SET_SYSTEM_FONT:
		{
			FTRACE(("ServerApp %s: AS_SET_SYSTEM_FONT\n", Signature()));
			// gets:
			//	1) string - font type ("plain", ...)
			//	2) string - family
			//	3) string - style
			//	4) float - size

			char type[B_OS_NAME_LENGTH];
			font_family familyName;
			font_style styleName;
			float size;

			if (link.ReadString(type, sizeof(type)) == B_OK
				&& link.ReadString(familyName, sizeof(familyName)) == B_OK
				&& link.ReadString(styleName, sizeof(styleName)) == B_OK
				&& link.Read<float>(&size) == B_OK) {
				gFontManager->Lock();

				FontStyle* style
					= gFontManager->GetStyle(familyName, styleName);
				if (style != NULL) {
					ServerFont font(*style, size);
					gFontManager->Unlock();
						// We must not have locked the font manager when
						// locking the desktop (through LockedDesktopSettings
						// below)

					LockedDesktopSettings settings(fDesktop);

					// TODO: Should we also update our internal copies now?
					if (strcmp(type, "plain") == 0)
						settings.SetDefaultPlainFont(font);
					else if (strcmp(type, "bold") == 0)
						settings.SetDefaultBoldFont(font);
					else if (strcmp(type, "fixed") == 0)
						settings.SetDefaultFixedFont(font);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					// Every program follows (#5284), as for the colors: the
					// Desktop tells them once, 100 ms after the first of a
					// row of changes (Defaults sets three fonts).
					DelayedMessage delayed(AS_R5_SYSTEM_FONTS_CHANGED,
						DM_LONG_DELAY);
					delayed.AddTarget(fDesktop->MessagePort());
					delayed.SetMerge(DM_MERGE_CANCEL);
					delayed.Attach<bool>(true);
					delayed.Flush();
// SPDX-SnippetEnd
				} else
					gFontManager->Unlock();
			}
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case AS_R5_CURSOR_SCALE_CHANGED:
		{
			// The Mouse page wrote the pointer size of this desktop's
			// person (#5670): the Desktop makes its cursors again, once
			// for a row of changes (a slider dragged).
			DelayedMessage delayed(AS_R5_CURSOR_SCALE_CHANGED,
				DM_LONG_DELAY);
			delayed.AddTarget(fDesktop->MessagePort());
			delayed.SetMerge(DM_MERGE_CANCEL);
			delayed.Attach<bool>(true);
			delayed.Flush();
			break;
		}

// SPDX-SnippetEnd
		case AS_GET_SYSTEM_DEFAULT_FONT:
		{
			// input:
			//	1) string - font type ("plain", ...)

			ServerFont font;

			char type[B_OS_NAME_LENGTH];
			status_t status = link.ReadString(type, sizeof(type));
			if (status == B_OK) {
				if (strcmp(type, "plain") == 0)
					font = *gFontManager->DefaultPlainFont();
				else if (strcmp(type, "bold") == 0)
					font = *gFontManager->DefaultBoldFont();
				else if (strcmp(type, "fixed") == 0)
					font = *gFontManager->DefaultFixedFont();
				else
					status = B_BAD_VALUE;
			}

			if (status == B_OK) {
				// returns:
				//	1) string - family
				//	2) string - style
				//	3) float - size

				fLink.StartMessage(B_OK);
				fLink.AttachString(font.Family());
				fLink.AttachString(font.Style());
				fLink.Attach<float>(font.Size());
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_SYSTEM_FONTS:
		{
			FTRACE(("ServerApp %s: AS_GET_SYSTEM_FONTS\n", Signature()));
			// Returns:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) float - size in points
			// 4) uint16 - face flags
			// 5) uint32 - font flags

			if (!fDesktop->LockSingleWindow()) {
				fLink.StartMessage(B_OK);
				fLink.Flush();
				break;
			}

			// The client is requesting the system fonts, this
			// could have happened either at application start up,
			// or because the client is resyncing with the global
			// fonts. So we record the current system wide fonts
			// into our own copies at this point.
			DesktopSettings settings(fDesktop);

			settings.GetDefaultPlainFont(fPlainFont);
			settings.GetDefaultBoldFont(fBoldFont);
			settings.GetDefaultFixedFont(fFixedFont);

			fLink.StartMessage(B_OK);

			for (int32 i = 0; i < 3; i++) {
				ServerFont* font = NULL;
				switch (i) {
					case 0:
						font = &fPlainFont;
						fLink.AttachString("plain");
						break;

					case 1:
						font = &fBoldFont;
						fLink.AttachString("bold");
						break;

					case 2:
						font = &fFixedFont;
						fLink.AttachString("fixed");
						break;
				}

				fLink.Attach<uint16>(font->FamilyID());
				fLink.Attach<uint16>(font->StyleID());
				fLink.Attach<float>(font->Size());
				fLink.Attach<uint16>(font->Face());
				fLink.Attach<uint32>(font->Flags());
			}

			fDesktop->UnlockSingleWindow();
			fLink.Flush();
			break;
		}

		case AS_GET_FONT_LIST_REVISION:
		{
			FTRACE(("ServerApp %s: AS_GET_FONT_LIST_REVISION\n", Signature()));

			fLink.StartMessage(B_OK);
			gFontManager->Lock();
			fLink.Attach<uint32>(gFontManager->Revision());
				// TODO: get value per fDesktop->UserID()
			gFontManager->Unlock();
			fLink.Flush();
			break;
		}

		case AS_GET_FAMILY_AND_STYLES:
		{
			FTRACE(("ServerApp %s: AS_GET_FAMILY_AND_STYLES\n", Signature()));

			// Attached Data:
			// 1) int32 the index of the font family to get

			// Returns:
			// 1) string - name of family
			// 2) uint32 - flags of font family (B_IS_FIXED || B_HAS_TUNED_FONT)
			// 3) count of styles in that family
			// For each style:
			//		1) string - name of style
			//		2) uint16 - face of style
			//		3) uint32 - flags of style

			int32 index;
			link.Read<int32>(&index);

			AutoLocker< ::FontManager> fontLock(gFontManager);

			FontFamily* family = gFontManager->FamilyAt(index);
			if (family == NULL) {
				fontLock.SetTo(fAppFontManager, false);

				family = fAppFontManager->FamilyAt(index);
			}

			if (family) {
				fLink.StartMessage(B_OK);
				fLink.AttachString(family->Name());
				fLink.Attach<uint32>(family->Flags());

				int32 count = family->CountStyles();

				fLink.Attach<int32>(count);

				for (int32 i = 0; i < count; i++) {
					FontStyle* style = family->StyleAt(i);

					fLink.AttachString(style->Name());
					fLink.Attach<uint16>(style->Face());
					fLink.Attach<uint32>(style->Flags());
				}
			} else
				fLink.StartMessage(B_BAD_VALUE);


			fLink.Flush();
			break;
		}

		case AS_GET_FAMILY_AND_STYLE:
		{
			FTRACE(("ServerApp %s: AS_GET_FAMILY_AND_STYLE\n", Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID

			// Returns:
			// 1) font_family The name of the font family
			// 2) font_style - name of the style

			uint16 familyID, styleID;
			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);

			AutoLocker< ::FontManager> fontLock(gFontManager);

			FontStyle* fontStyle = gFontManager->GetStyle(familyID, styleID);
			if (fontStyle == NULL) {
				fontLock.SetTo(fAppFontManager, false);

				fontStyle = fAppFontManager->GetStyle(familyID, styleID);
			}

			if (fontStyle != NULL) {
				fLink.StartMessage(B_OK);
				fLink.AttachString(fontStyle->Family()->Name());
				fLink.AttachString(fontStyle->Name());
			} else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();

			break;
		}

		case AS_GET_FAMILY_AND_STYLE_IDS:
		{
			FTRACE(("ServerApp %s: AS_GET_FAMILY_AND_STYLE_IDS\n",
				Signature()));

			// Attached Data:
			// 1) font_family - name of font family to use
			// 2) font_style - name of style in family
			// 3) family ID - only used if 1) is empty
			// 4) style ID - only used if 1) and 2) are empty
			// 5) face - the font's current face

			// Returns:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) uint16 - face

			font_family family;
			font_style style;
			uint16 familyID, styleID;
			uint16 face;
			if (link.ReadString(family, sizeof(font_family)) == B_OK
				&& link.ReadString(style, sizeof(font_style)) == B_OK
				&& link.Read<uint16>(&familyID) == B_OK
				&& link.Read<uint16>(&styleID) == B_OK
				&& link.Read<uint16>(&face) == B_OK) {
				// get the font and return IDs and face
				AutoLocker< ::FontManager> fontLock(gFontManager);

				FontStyle* fontStyle = gFontManager->GetStyle(family, style,
					familyID, styleID, face);
				if (fontStyle == NULL) {
					fontLock.SetTo(fAppFontManager, false);

					fontStyle = fAppFontManager->GetStyle(family, style,
						familyID, styleID, face);
				}

				if (fontStyle != NULL) {
					fLink.StartMessage(B_OK);
					fLink.Attach<uint16>(fontStyle->Family()->ID());
					fLink.Attach<uint16>(fontStyle->ID());

					// we try to keep the font face close to what we got
					face = fontStyle->PreservedFace(face);

					fLink.Attach<uint16>(face);
				} else
					fLink.StartMessage(B_NAME_NOT_FOUND);
			} else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();
			break;
		}

		case AS_GET_FONT_FILE_FORMAT:
		{
			FTRACE(("ServerApp %s: AS_GET_FONT_FILE_FORMAT\n", Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID

			// Returns:
			// 1) uint16 font_file_format of font

			int32 familyID, styleID;
			link.Read<int32>(&familyID);
			link.Read<int32>(&styleID);

			AutoLocker< ::FontManager> fontLock(gFontManager);

			FontStyle* fontStyle = gFontManager->GetStyle(familyID, styleID);
			if (fontStyle == NULL) {
				fontLock.SetTo(fAppFontManager, false);

				fontStyle = fAppFontManager->GetStyle(familyID, styleID);
			}

			if (fontStyle != NULL) {
				fLink.StartMessage(B_OK);
				fLink.Attach<uint16>((uint16)fontStyle->FileFormat());
			} else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();
			break;
		}

		case AS_GET_STRING_WIDTHS:
		{
			FTRACE(("ServerApp %s: AS_GET_STRING_WIDTHS\n", Signature()));

			// Attached Data:
			// 1) uint16 ID of family
			// 2) uint16 ID of style
			// 3) float point size of font
			// 4) uint8 spacing to use
			// 5) int32 numStrings
			// 6) int32 string length to measure (numStrings times)
			// 7) string String to measure (numStrings times)

			// Returns:
			// 1) float - width of the string in pixels (numStrings times)

			uint16 familyID, styleID;
			float size;
			uint8 spacing;

			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);
			link.Read<float>(&size);
			link.Read<uint8>(&spacing);
			int32 numStrings;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
			if (link.Read<int32>(&numStrings) != B_OK || numStrings < 0) {
// SPDX-SnippetEnd
				// this results in a B_BAD_VALUE return
				numStrings = 0;
				size = 0.0f;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (numStrings > kMaxStringCount) {
				numStrings = 0;
				size = 0.0f;
			}
// SPDX-SnippetEnd

			BStackOrHeapArray<float, 64> widthArray(numStrings);
			BStackOrHeapArray<size_t, 64> lengthArray(numStrings);
			BStackOrHeapArray<char*, 64> stringArray(numStrings);
			if (!widthArray.IsValid() || !lengthArray.IsValid()
				|| !stringArray.IsValid()) {
				fLink.StartMessage(B_NO_MEMORY);
				fLink.Flush();
				break;
			}

			for (int32 i = 0; i < numStrings; i++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
				// This version of ReadString allocates the strings, we free
				// them below. It writes a size_t length, and leaves the
				// string alone when it fails.
				stringArray[i] = NULL;
				lengthArray[i] = 0;
				if (link.ReadString(&stringArray[i], &lengthArray[i]) != B_OK) {
					free(stringArray[i]);
					stringArray[i] = NULL;
					lengthArray[i] = 0;
				}
// SPDX-SnippetEnd
			}

			ServerFont font;

			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK && size > 0) {
				font.SetSize(size);
				font.SetSpacing(spacing);

				for (int32 i = 0; i < numStrings; i++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-License-Identifier: MIT
					if (!stringArray[i] || lengthArray[i] == 0)
// SPDX-SnippetEnd
						widthArray[i] = 0.0;
					else {
						widthArray[i] = font.StringWidth(stringArray[i],
							lengthArray[i]);
					}
				}

				fLink.StartMessage(B_OK);
				fLink.Attach(widthArray, numStrings * sizeof(float));
			} else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();

			for (int32 i = 0; i < numStrings; i++)
				free(stringArray[i]);
			break;
		}

		case AS_GET_FONT_BOUNDING_BOX:
		{
			FTRACE(("ServerApp %s: AS_GET_BOUNDING_BOX\n",
				Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) float - font size

			// Returns:
			// 1) BRect - box holding entire font

			uint16 familyID, styleID;
			float size;

			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);
			link.Read<float>(&size);

			ServerFont font;

			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK && size > 0) {
				font.SetSize(size);

				fLink.StartMessage(B_OK);
				fLink.Attach<BRect>(font.BoundingBox());
			} else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();
			break;
		}

		case AS_GET_TUNED_COUNT:
		{
			FTRACE(("ServerApp %s: AS_GET_TUNED_COUNT\n", Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID

			// Returns:
			// 1) int32 - number of font strikes available

			uint16 familyID, styleID;
			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);

			AutoLocker< ::FontManager> fontLock(gFontManager);

			FontStyle* fontStyle = gFontManager->GetStyle(familyID, styleID);
			if (fontStyle == NULL) {
				fontLock.SetTo(fAppFontManager, false);

				fontStyle = fAppFontManager->GetStyle(familyID, styleID);
			}

			if (fontStyle != NULL) {
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(fontStyle->TunedCount());
			} else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();
			break;
		}

		case AS_GET_TUNED_INFO:
		{
			FTRACE(("ServerApp %s: AS_GET_TUNED_INFO unimplmemented\n",
				Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) uint32 - index of the particular font strike

			// Returns:
			// 1) tuned_font_info - info on the strike specified
			// ToDo: implement me!

			fLink.StartMessage(B_ERROR);
			fLink.Flush();
			break;
		}

		case AS_GET_EXTRA_FONT_FLAGS:
		{
			FTRACE(("ServerApp %s: AS_GET_EXTRA_FONT_FLAGS\n",
				Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID

			// Returns:
			// 1) uint32 - extra font flags

			uint16 familyID, styleID;
			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);

			AutoLocker< ::FontManager> fontLock(gFontManager);

			FontStyle* fontStyle = gFontManager->GetStyle(familyID, styleID);
			if (fontStyle == NULL) {
				fontLock.SetTo(fAppFontManager, false);

				fontStyle = fAppFontManager->GetStyle(familyID, styleID);
			}

			if (fontStyle != NULL) {
				fLink.StartMessage(B_OK);
				fLink.Attach<uint32>(fontStyle->Flags());
			} else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();
			break;
		}

		case AS_GET_FONT_HEIGHT:
		{
			FTRACE(("ServerApp %s: AS_GET_FONT_HEIGHT\n", Signature()));

			// Attached Data:
			// 1) uint16 family ID
			// 2) uint16 style ID
			// 3) float size

			uint16 familyID, styleID;
			float size;
			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);
			link.Read<float>(&size);

			AutoLocker< ::FontManager> fontLock(gFontManager);

			FontStyle* fontStyle = gFontManager->GetStyle(familyID, styleID);
			if (fontStyle == NULL) {
				fontLock.SetTo(fAppFontManager, false);

				fontStyle = fAppFontManager->GetStyle(familyID, styleID);
			}

			if (fontStyle != NULL) {
				font_height height;
				fontStyle->GetHeight(size, height);

				fLink.StartMessage(B_OK);
				fLink.Attach<font_height>(height);
			} else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();
			break;
		}

		case AS_GET_UNICODE_BLOCKS:
		{
			FTRACE(("ServerApp %s: AS_GET_UNICODE_BLOCKS\n", Signature()));

			// Attached Data:
			// 1) uint16 family ID
			// 2) uint16 style ID

			// Returns:
			// 1) unicode_block - bitfield of Unicode blocks in font

			uint16 familyID, styleID;
			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);

			ServerFont font;
			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK) {
				unicode_block blocksForFont;
				font.GetUnicodeBlocks(blocksForFont);

				fLink.StartMessage(B_OK);
				fLink.Attach<unicode_block>(blocksForFont);
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_HAS_UNICODE_BLOCK:
		{
			FTRACE(("ServerApp %s: AS_INCLUDES_UNICODE_BLOCK\n", Signature()));

			// Attached Data:
			// 1) uint16 family ID
			// 2) uint16 style ID
			// 3) uint32 start of unicode block
			// 4) uint32 end of unicode block

			// Returns:
			// 1) bool - whether or not font includes specified block range

			uint16 familyID, styleID;
			uint32 start, end;
			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);
			link.Read<uint32>(&start);
			link.Read<uint32>(&end);

			ServerFont font;
			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK) {
				bool hasBlock;

				status = font.IncludesUnicodeBlock(start, end, hasBlock);
				fLink.StartMessage(status);
				fLink.Attach<bool>(hasBlock);
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_GLYPH_SHAPES:
		{
			FTRACE(("ServerApp %s: AS_GET_GLYPH_SHAPES\n", Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) float - point size
			// 4) float - shear
			// 5) float - rotation
			// 6) float - false bold width
			// 6) uint32 - flags
			// 7) int32 - numChars
			// 8) int32 - numBytes
			// 8) char - chars (numBytes times)

			// Returns:
			// 1) BShape - glyph shape
			// numChars times

			uint16 familyID, styleID;
			uint32 flags;
			float size, shear, rotation, falseBoldWidth;

			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);
			link.Read<float>(&size);
			link.Read<float>(&shear);
			link.Read<float>(&rotation);
			link.Read<float>(&falseBoldWidth);
			link.Read<uint32>(&flags);

			int32 numChars = 0, numBytes = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (link.Read<int32>(&numChars) != B_OK
				|| link.Read<int32>(&numBytes) != B_OK
				|| numChars < 0 || (uint32)numBytes >= INT32_MAX) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
			// A shape is made for each character, also past the end of the text.
			if (numChars > kMaxGlyphShapes) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
			// one more byte to terminate the characters, so that reading
			// them stops in the array
			BStackOrHeapArray<char, 256> charArray(numBytes + 1);
// SPDX-SnippetEnd
			BStackOrHeapArray<BShape*, 64> shapes(numChars);
			if (numChars <= 0 || numBytes <= 0
					|| !charArray.IsValid() || !shapes.IsValid()) {
				fLink.StartMessage(B_NO_MEMORY);
				fLink.Flush();
				break;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (link.Read(charArray, numBytes) != B_OK) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
// SPDX-SnippetEnd
			charArray[numBytes] = '\0';

			ServerFont font;
			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK) {
				font.SetSize(size);
				font.SetShear(shear);
				font.SetRotation(rotation);
				font.SetFalseBoldWidth(falseBoldWidth);
				font.SetFlags(flags);

				status = font.GetGlyphShapes(charArray, numChars, shapes);
				if (status == B_OK) {
					fLink.StartMessage(B_OK);
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					// every shape is deleted, also after one did not fit
					for (int32 i = 0; i < numChars; i++) {
						if (status == B_OK)
							status = fLink.AttachShape(*shapes[i]);
						delete shapes[i];
					}
					// SPDX-SnippetEnd
				}
			}

			if (status != B_OK) {
				fLink.CancelMessage();
				fLink.StartMessage(status);
			}

			fLink.Flush();
			break;
		}

		case AS_GET_HAS_GLYPHS:
		{
			FTRACE(("ServerApp %s: AS_GET_HAS_GLYPHS\n", Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) int32 - numChars
			// 4) int32 - numBytes
			// 5) char - the char buffer with size numBytes
			// 6) bool - whether to try fallback fonts

			uint16 familyID, styleID;
			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);

			int32 numChars = 0, numBytes = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (link.Read<int32>(&numChars) != B_OK
				|| link.Read<int32>(&numBytes) != B_OK
				|| numChars < 0 || (uint32)numBytes >= INT32_MAX) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
			// one more byte to terminate the characters, so that reading
			// them stops in the array
			BStackOrHeapArray<char, 256> charArray(numBytes + 1);
// SPDX-SnippetEnd
			BStackOrHeapArray<bool, 256> hasArray(numChars);
			if (numChars <= 0 || numBytes <= 0
					|| !charArray.IsValid() || !hasArray.IsValid()) {
				fLink.StartMessage(B_NO_MEMORY);
				fLink.Flush();
				break;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (link.Read(charArray, numBytes) != B_OK) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
// SPDX-SnippetEnd
			charArray[numBytes] = '\0';

			bool useFallbacks;
			link.Read<bool>(&useFallbacks);

			ServerFont font;
			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK) {
				status = font.GetHasGlyphs(charArray, numBytes, numChars, hasArray, useFallbacks);
				if (status == B_OK) {
					fLink.StartMessage(B_OK);
					fLink.Attach(hasArray, numChars * sizeof(bool));
				}
			}

			if (status != B_OK)
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_EDGES:
		{
			FTRACE(("ServerApp %s: AS_GET_EDGES\n", Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) int32 - numChars
			// 4) int32 - numBytes
			// 5) char - the char buffer with size numBytes

			uint16 familyID, styleID;
			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);

			int32 numChars = 0;
			uint32 numBytes = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (link.Read<int32>(&numChars) != B_OK
				|| link.Read<uint32>(&numBytes) != B_OK
				|| numChars < 0 || (uint32)numBytes >= INT32_MAX) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
			// one more byte to terminate the characters, so that reading
			// them stops in the array
			BStackOrHeapArray<char, 256> charArray(numBytes + 1);
// SPDX-SnippetEnd
			BStackOrHeapArray<edge_info, 64> edgeArray(numChars);
			if (numChars <= 0 || numBytes <= 0
					|| !charArray.IsValid() || !edgeArray.IsValid()) {
				fLink.StartMessage(B_NO_MEMORY);
				fLink.Flush();
				break;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (link.Read(charArray, numBytes) != B_OK) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
// SPDX-SnippetEnd
			charArray[numBytes] = '\0';

			ServerFont font;
			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK) {
				status = font.GetEdges(charArray, numBytes, numChars,
					edgeArray);
				if (status == B_OK) {
					fLink.StartMessage(B_OK);
					fLink.Attach(edgeArray, numChars * sizeof(edge_info));
				}
			}

			if (status != B_OK)
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_ESCAPEMENTS:
		{
			FTRACE(("ServerApp %s: AS_GET_ESCAPEMENTS\n", Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) float - point size
			// 4) uint8 - spacing
			// 5) float - rotation
			// 6) uint32 - flags
			// 7) int32 - numChars
			// 8) char - char     -\       both
			// 9) BPoint - offset -/ (numChars times)

			// Returns:
			// 1) BPoint - escapement
			// numChars times

			uint16 familyID, styleID;
			uint32 flags;
			float size, rotation;
			uint8 spacing;

			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);
			link.Read<float>(&size);
			link.Read<uint8>(&spacing);
			link.Read<float>(&rotation);
			link.Read<uint32>(&flags);

			escapement_delta delta;
			link.Read<float>(&delta.nonspace);
			link.Read<float>(&delta.space);

			bool wantsOffsets;
			link.Read<bool>(&wantsOffsets);

			int32 numChars = 0;
			uint32 numBytes = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (link.Read<int32>(&numChars) != B_OK
				|| link.Read<uint32>(&numBytes) != B_OK
				|| numChars < 0 || (uint32)numBytes >= INT32_MAX) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
			// one more byte to terminate the characters, so that reading
			// them stops in the array
			BStackOrHeapArray<char, 256> charArray(numBytes + 1);
// SPDX-SnippetEnd
			BStackOrHeapArray<BPoint, 64> escapements(numChars);
			BPoint* offsets = NULL;
			if (wantsOffsets)
				offsets = new(std::nothrow) BPoint[numChars];

			if (numChars <= 0 || numBytes <= 0
					|| !charArray.IsValid() || !escapements.IsValid()
					|| (offsets == NULL && wantsOffsets)) {
				delete[] offsets;
				fLink.StartMessage(B_NO_MEMORY);
				fLink.Flush();
				break;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (link.Read(charArray, numBytes) != B_OK) {
				delete[] offsets;
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
// SPDX-SnippetEnd
			charArray[numBytes] = '\0';

			ServerFont font;
			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK) {
				font.SetSize(size);
				font.SetSpacing(spacing);
				font.SetRotation(rotation);
				font.SetFlags(flags);

				status = font.GetEscapements(charArray, numBytes, numChars,
					delta, escapements, offsets);

				if (status == B_OK) {
					fLink.StartMessage(B_OK);
					for (int32 i = 0; i < numChars; i++)
						fLink.Attach<BPoint>(escapements[i]);

					if (wantsOffsets) {
						for (int32 i = 0; i < numChars; i++)
							fLink.Attach<BPoint>(offsets[i]);
					}
				}
			}

			if (status != B_OK)
				fLink.StartMessage(status);

			delete[] offsets;
			fLink.Flush();
			break;
		}

		case AS_GET_ESCAPEMENTS_AS_FLOATS:
		{
			FTRACE(("ServerApp %s: AS_GET_ESCAPEMENTS_AS_FLOATS\n", Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) float - point size
			// 4) uint8 - spacing
			// 5) float - rotation
			// 6) uint32 - flags
			// 7) float - additional "nonspace" delta
			// 8) float - additional "space" delta
			// 9) int32 - numChars
			// 10) int32 - numBytes
			// 11) char - the char buffer with size numBytes

			// Returns:
			// 1) float - escapement buffer with numChar entries

			uint16 familyID, styleID;
			uint32 flags;
			float size, rotation;
			uint8 spacing;

			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);
			link.Read<float>(&size);
			link.Read<uint8>(&spacing);
			link.Read<float>(&rotation);
			link.Read<uint32>(&flags);

			escapement_delta delta;
			link.Read<float>(&delta.nonspace);
			link.Read<float>(&delta.space);

			int32 numChars = 0;
			uint32 numBytes = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (link.Read<int32>(&numChars) != B_OK
				|| link.Read<uint32>(&numBytes) != B_OK
				|| numChars < 0 || (uint32)numBytes >= INT32_MAX) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
			// one more byte to terminate the characters, so that reading
			// them stops in the array
			BStackOrHeapArray<char, 256> charArray(numBytes + 1);
// SPDX-SnippetEnd
			BStackOrHeapArray<float, 64> escapements(numChars);
			if (numChars <= 0 || numBytes <= 0
					|| !charArray.IsValid() || !escapements.IsValid()) {
				fLink.StartMessage(B_NO_MEMORY);
				fLink.Flush();
				break;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (link.Read(charArray, numBytes) != B_OK) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
// SPDX-SnippetEnd
			charArray[numBytes] = '\0';

			// figure out escapements

			ServerFont font;
			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK) {
				font.SetSize(size);
				font.SetSpacing(spacing);
				font.SetRotation(rotation);
				font.SetFlags(flags);

				status = font.GetEscapements(charArray, numBytes, numChars,
					delta, escapements);

				if (status == B_OK) {
					fLink.StartMessage(B_OK);
					fLink.Attach(escapements, numChars * sizeof(float));
				}
			}

			if (status != B_OK)
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_BOUNDINGBOXES_CHARS:
		case AS_GET_BOUNDINGBOXES_STRING:
		{
			FTRACE(("ServerApp %s: AS_GET_BOUNDINGBOXES_CHARS\n", Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) float - point size
			// 4) float - rotation
			// 5) float - shear
			// 6) float - false bold width
			// 7) uint8 - spacing
			// 8) uint32 - flags
			// 9) font_metric_mode - mode
			// 10) bool - string escapement
			// 11) escapement_delta - additional delta
			// 12) int32 - numChars
			// 13) int32 - numBytes
			// 14) char - the char buffer with size numBytes

			// Returns:
			// 1) BRect - rects with numChar entries

			uint16 familyID, styleID;
			uint32 flags;
			float size, rotation, shear, falseBoldWidth;
			uint8 spacing;
			font_metric_mode mode;
			bool stringEscapement;

			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);
			link.Read<float>(&size);
			link.Read<float>(&rotation);
			link.Read<float>(&shear);
			link.Read<float>(&falseBoldWidth);
			link.Read<uint8>(&spacing);
			link.Read<uint32>(&flags);
			link.Read<font_metric_mode>(&mode);
			link.Read<bool>(&stringEscapement);

			escapement_delta delta;
			link.Read<escapement_delta>(&delta);

			int32 numChars = 0;
			uint32 numBytes = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 wainohito
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (link.Read<int32>(&numChars) != B_OK
				|| link.Read<uint32>(&numBytes) != B_OK
				|| numChars < 0 || (uint32)numBytes >= INT32_MAX) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
			// one more byte to terminate the characters, so that reading
			// them stops in the array
			BStackOrHeapArray<char, 256> charArray(numBytes + 1);
// SPDX-SnippetEnd
			BStackOrHeapArray<BRect, 64> rectArray(numChars);
			if (numChars <= 0 || numBytes <= 0
					|| !charArray.IsValid() || !rectArray.IsValid()) {
				fLink.StartMessage(B_NO_MEMORY);
				fLink.Flush();
				break;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (link.Read(charArray, numBytes) != B_OK) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
// SPDX-SnippetEnd
			charArray[numBytes] = '\0';

			// figure out escapements

			ServerFont font;
			status_t status = font.SetFamilyAndStyle(familyID, styleID,
				fAppFontManager);

			if (status == B_OK) {
				font.SetSize(size);
				font.SetRotation(rotation);
				font.SetShear(shear);
				font.SetFalseBoldWidth(falseBoldWidth);
				font.SetSpacing(spacing);
				font.SetFlags(flags);

				// TODO: implement for real
				status = font.GetBoundingBoxes(charArray, numBytes,
					numChars, rectArray, stringEscapement, mode, delta,
					code == AS_GET_BOUNDINGBOXES_STRING);
				if (status == B_OK) {
					fLink.StartMessage(B_OK);
					for (int32 i = 0; i < numChars; i++)
						fLink.Attach<BRect>(rectArray[i]);
				}
			}

			if (status != B_OK)
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_BOUNDINGBOXES_STRINGS:
		{
			FTRACE(("ServerApp %s: AS_GET_BOUNDINGBOXES_STRINGS\n",
				Signature()));

			// Attached Data:
			// 1) uint16 - family ID
			// 2) uint16 - style ID
			// 3) float - point size
			// 4) float - rotation
			// 5) float - shear
			// 6) float - false bold width
			// 7) uint8 - spacing
			// 8) uint32 - flags
			// 9) font_metric_mode - mode
			// 10) int32 numStrings
			// 11) string - string (numStrings times)
			// 12) escapement_delta - additional delta (numStrings times)

			// Returns:
			// 1) BRect - rects with numStrings entries

			uint16 familyID, styleID;
			uint32 flags;
			float ptsize, rotation, shear, falseBoldWidth;
			uint8 spacing;
			font_metric_mode mode;

			link.Read<uint16>(&familyID);
			link.Read<uint16>(&styleID);
			link.Read<float>(&ptsize);
			link.Read<float>(&rotation);
			link.Read<float>(&shear);
			link.Read<float>(&falseBoldWidth);
			link.Read<uint8>(&spacing);
			link.Read<uint32>(&flags);
			link.Read<font_metric_mode>(&mode);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 DruSatori
// SPDX-License-Identifier: MIT
			int32 numStrings;
			if (link.Read<int32>(&numStrings) != B_OK || numStrings < 0
				|| numStrings > kMaxStringCount) {
				fLink.StartMessage(B_BAD_DATA);
				fLink.Flush();
				break;
			}
// SPDX-SnippetEnd

			BStackOrHeapArray<escapement_delta, 64> deltaArray(numStrings);
			BStackOrHeapArray<char*, 64> stringArray(numStrings);
			BStackOrHeapArray<size_t, 64> lengthArray(numStrings);
			BStackOrHeapArray<BRect, 64> rectArray(numStrings);
			if (!deltaArray.IsValid() || !stringArray.IsValid()
				|| !lengthArray.IsValid() || !rectArray.IsValid()) {
				fLink.StartMessage(B_NO_MEMORY);
				fLink.Flush();
				break;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 DruSatori
// SPDX-License-Identifier: MIT
			status_t status = B_OK;
			int32 stringsRead = 0;
			while (stringsRead < numStrings) {
				// This version of ReadString allocates the strings, we free
				// them below. It leaves the string alone when it fails.
				status = link.ReadString(&stringArray[stringsRead],
					&lengthArray[stringsRead]);
				if (status != B_OK)
					break;
				stringsRead++;
			}
			for (int32 i = 0; status == B_OK && i < numStrings; i++)
				status = link.Read<escapement_delta>(&deltaArray[i]);

			ServerFont font;
			if (status == B_OK) {
				status = font.SetFamilyAndStyle(familyID, styleID,
					fAppFontManager);
			}
// SPDX-SnippetEnd

			if (status == B_OK) {
				font.SetSize(ptsize);
				font.SetRotation(rotation);
				font.SetShear(shear);
				font.SetFalseBoldWidth(falseBoldWidth);
				font.SetSpacing(spacing);
				font.SetFlags(flags);

				status = font.GetBoundingBoxesForStrings(stringArray,
					lengthArray, numStrings, rectArray, mode, deltaArray);
				if (status == B_OK) {
					fLink.StartMessage(B_OK);
					fLink.Attach(rectArray, numStrings * sizeof(BRect));
				}
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 DruSatori
// SPDX-License-Identifier: MIT
			for (int32 i = 0; i < stringsRead; i++)
				free(stringArray[i]);
// SPDX-SnippetEnd

			if (status != B_OK)
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		// Screen commands

		case AS_VALID_SCREEN_ID:
		{
			// Attached data
			// 1) int32 screen

			int32 id;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Step 4 (docs/DISPLAY-CORE.md): every screen of the desktop.
			bool valid = false;
			if (link.Read<int32>(&id) == B_OK) {
				AutoReadLocker _(fDesktop->ScreenLocker());
				valid = id == B_MAIN_SCREEN_ID.id
					|| fDesktop->VirtualScreen().ScreenByExactID(
						fDesktop->VirtualScreen().R5ClientScreenID(id)) != NULL;
			}
			if (valid)
				fLink.StartMessage(B_OK);
			else
				fLink.StartMessage(B_ERROR);
// SPDX-SnippetEnd

			fLink.Flush();
			break;
		}

		case AS_GET_NEXT_SCREEN_ID:
		{
			// Attached data
			// 1) int32 screen

			int32 id;
			link.Read<int32>(&id);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Step 4: the screen after this one, if there is one.
			int32 next = -1;
			bool found;
			{
				AutoReadLocker _(fDesktop->ScreenLocker());
				found = fDesktop->VirtualScreen().NextScreenID(id, next);
			}
			if (found) {
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(next);
			} else
				fLink.StartMessage(B_ENTRY_NOT_FOUND);
// SPDX-SnippetEnd
			fLink.Flush();
			break;
		}

		case AS_GET_SCREEN_ID_FROM_WINDOW:
		{
			status_t status = B_BAD_VALUE;

			// Attached data
			// 1) int32 - window client token

			int32 clientToken;
			if (link.Read<int32>(&clientToken) != B_OK)
				status = B_BAD_DATA;
			else {
				BAutolock locker(fWindowListLock);

				for (int32 i = fWindowList.CountItems(); i-- > 0;) {
					ServerWindow* serverWindow = fWindowList.ItemAt(i);

					if (serverWindow->ClientToken() == clientToken) {
						AutoReadLocker _(fDesktop->ScreenLocker());

						// found it!
						Window* window = serverWindow->Window();
						const Screen* screen = NULL;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
						// More than one screen (docs/DISPLAY-CORE.md): the
						// screen with most of the window where it is now,
						// also while it is hidden (a menu or a window that
						// was moved before Show()); the main screen when it
						// is on none. Window::Screen() is only updated for
						// shown windows. BMenu, BToolTip and BWindow clamp
						// to this screen.
						if (window != NULL && !window->IsOffscreenWindow()
							&& fDesktop->VirtualScreen().CountScreens() > 0) {
							screen = fDesktop->VirtualScreen().ScreenFor(
								window->Frame());
						}
// SPDX-SnippetEnd

						if (screen == NULL) {
							// The window hasn't been added to the desktop yet,
							// or it's an offscreen window
							break;
						}

						fLink.StartMessage(B_OK);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
						fLink.Attach<int32>(fDesktop->VirtualScreen()
							.R5ClientScreenID(screen->ID()));
// SPDX-SnippetEnd
						status = B_OK;
						break;
					}
				}
			}

			if (status != B_OK)
				fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_SCREEN_GET_MODE:
		{
			STRACE(("ServerApp %s: AS_SCREEN_GET_MODE\n", Signature()));

			// Attached data
			// 1) int32 screen
			// 2) uint32 workspace index

			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd
			uint32 workspace;
			link.Read<uint32>(&workspace);

			display_mode mode;
			status_t status = fDesktop->GetScreenMode(workspace, id, mode);

			fLink.StartMessage(status);
			if (status == B_OK)
				fLink.Attach<display_mode>(mode);
			fLink.Flush();
			break;
		}

		case AS_SCREEN_SET_MODE:
		{
			STRACE(("ServerApp %s: AS_SCREEN_SET_MODE\n", Signature()));

			// Attached data
			// 1) int32 screen
			// 2) workspace index
			// 3) display_mode to set
			// 4) 'makeDefault' boolean

			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd
			uint32 workspace;
			link.Read<uint32>(&workspace);

			display_mode mode;
			link.Read<display_mode>(&mode);

			bool makeDefault = false;
			status_t status = link.Read<bool>(&makeDefault);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (status == B_OK
				&& !r5_screen_change_allowed(ClientTeam(), makeDefault))
				status = B_PERMISSION_DENIED;

// SPDX-SnippetEnd
			if (status == B_OK) {
				status = fDesktop->SetScreenMode(workspace, id, mode,
					makeDefault);
			}
			if (status == B_OK) {
				if (workspace == (uint32)B_CURRENT_WORKSPACE_INDEX
					&& fDesktop->LockSingleWindow()) {
					workspace = fDesktop->CurrentWorkspace();
					fDesktop->UnlockSingleWindow();
				}

				if (!makeDefault) {
					// Memorize the screen change, so that it can be reverted
					// later
					fTemporaryDisplayModeChange |= 1 << workspace;
				} else
					fTemporaryDisplayModeChange &= ~(1 << workspace);
			}

			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_PROPOSE_MODE:
		{
			STRACE(("ServerApp %s: AS_PROPOSE_MODE\n", Signature()));
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			display_mode target, low, high;
			link.Read<display_mode>(&target);
			link.Read<display_mode>(&low);
			link.Read<display_mode>(&high);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t status;
			{
				AutoReadLocker _(fDesktop->ScreenLocker());
				status = screen_interface(fDesktop, id)->ProposeMode(&target, &low,
					&high);
			}
// SPDX-SnippetEnd

			// ProposeMode() returns B_BAD_VALUE to hint that the candidate is
			// not within the given limits (but is supported)
			if (status == B_OK || status == B_BAD_VALUE) {
				fLink.StartMessage(B_OK);
				fLink.Attach<display_mode>(target);
				fLink.Attach<bool>(status == B_OK);
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_MODE_LIST:
		{
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			display_mode* modeList;
			uint32 count;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t status;
			{
				AutoReadLocker _(fDesktop->ScreenLocker());
				status = screen_interface(fDesktop, id)->GetModeList(&modeList,
					&count);
			}
// SPDX-SnippetEnd
			if (status == B_OK) {
				fLink.StartMessage(B_OK);
				fLink.Attach<uint32>(count);
				fLink.Attach(modeList, sizeof(display_mode) * count);

				delete[] modeList;
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_SCREEN_FRAME:
		{
			STRACE(("ServerApp %s: AS_GET_SCREEN_FRAME\n", Signature()));

			// Attached data
			// 1) int32 screen
			// 2) uint32 workspace index

			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd
			uint32 workspace;
			link.Read<uint32>(&workspace);

			BRect frame;
			status_t status = fDesktop->GetScreenFrame(workspace, id, frame);

			fLink.StartMessage(status);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Client coordinates: the main screen is (0, 0), a screen left
			// of or above it is negative.
			if (status == B_OK)
				frame = fDesktop->VirtualScreen().R5ToClient(frame);
// SPDX-SnippetEnd
			if (status == B_OK)
				fLink.Attach<BRect>(frame);

			fLink.Flush();
			break;
		}

		case AS_GET_DESKTOP_COLOR:
		{
			STRACE(("ServerApp %s: get desktop color\n", Signature()));

			uint32 index;
			link.Read<uint32>(&index);

			fLink.StartMessage(B_OK);
			fDesktop->LockSingleWindow();

			// we're nice to our children (and also take the default case
			// into account which asks for the current workspace)
			if (index >= (uint32)kMaxWorkspaces)
				index = fDesktop->CurrentWorkspace();

			Workspace workspace(*fDesktop, index, true);
			fLink.Attach<rgb_color>(workspace.Color());

			fDesktop->UnlockSingleWindow();
			fLink.Flush();
			break;
		}

		case AS_SET_DESKTOP_COLOR:
		{
			STRACE(("ServerApp %s: set desktop color\n", Signature()));

			rgb_color color;
			uint32 index;
			bool makeDefault;

			link.Read<rgb_color>(&color);
			link.Read<uint32>(&index);
			if (link.Read<bool>(&makeDefault) != B_OK)
				break;

			fDesktop->LockAllWindows();

			// we're nice to our children (and also take the default case
			// into account which asks for the current workspace)
			if (index >= (uint32)kMaxWorkspaces)
				index = fDesktop->CurrentWorkspace();

			Workspace workspace(*fDesktop, index);
			workspace.SetColor(color, makeDefault);

			fDesktop->UnlockAllWindows();
			break;
		}

		case AS_GET_ACCELERANT_INFO:
		{
			STRACE(("ServerApp %s: get accelerant info\n", Signature()));

			// We aren't using the screen_id for now...
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			accelerant_device_info accelerantInfo;
			// TODO: I wonder if there should be a "desktop" lock...
			status_t status
				= fDesktop->HWInterface()->GetDeviceInfo(&accelerantInfo);
			if (status == B_OK) {
				fLink.StartMessage(B_OK);
				fLink.Attach<accelerant_device_info>(accelerantInfo);
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_MONITOR_INFO:
		{
			STRACE(("ServerApp %s: get monitor info\n", Signature()));

			// We aren't using the screen_id for now...
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			monitor_info info;
			// TODO: I wonder if there should be a "desktop" lock...
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Step 4: the monitor of that screen.
			status_t status;
			{
				AutoReadLocker _(fDesktop->ScreenLocker());
				Screen* screen = fDesktop->VirtualScreen().ScreenByExactID(id);
				status = screen != NULL
					? screen->HWInterface()->GetMonitorInfo(&info)
					: fDesktop->HWInterface()->GetMonitorInfo(&info);
			}
// SPDX-SnippetEnd
			if (status == B_OK) {
				fLink.StartMessage(B_OK);
				fLink.Attach<monitor_info>(info);
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_RETRACE_SEMAPHORE:
		{
			STRACE(("ServerApp %s: get retrace semaphore\n", Signature()));

			// We aren't using the screen_id for now...
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			fLink.StartMessage(B_OK);
			fLink.Attach<sem_id>(fDesktop->HWInterface()->RetraceSemaphore());
			fLink.Flush();
			break;
		}

		case AS_GET_TIMING_CONSTRAINTS:
		{
			STRACE(("ServerApp %s: get timing constraints\n", Signature()));

			// We aren't using the screen_id for now...
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			display_timing_constraints constraints;
			status_t status = fDesktop->HWInterface()->GetTimingConstraints(
				&constraints);
			if (status == B_OK) {
				fLink.StartMessage(B_OK);
				fLink.Attach<display_timing_constraints>(constraints);
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_PIXEL_CLOCK_LIMITS:
		{
			STRACE(("ServerApp %s: get pixel clock limits\n", Signature()));
			// We aren't using the screen_id for now...
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd
			display_mode mode;
			link.Read<display_mode>(&mode);

			uint32 low, high;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t status;
			{
				AutoReadLocker _(fDesktop->ScreenLocker());
				status = screen_interface(fDesktop, id)->GetPixelClockLimits(&mode,
					&low, &high);
			}
// SPDX-SnippetEnd
			if (status == B_OK) {
				fLink.StartMessage(B_OK);
				fLink.Attach<uint32>(low);
				fLink.Attach<uint32>(high);
			} else
				fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_SET_DPMS:
		{
			STRACE(("ServerApp %s: AS_SET_DPMS\n", Signature()));
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			uint32 mode;
			link.Read<uint32>(&mode);

			status_t status = fDesktop->HWInterface()->SetDPMSMode(mode);
			fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_GET_DPMS_STATE:
		{
			STRACE(("ServerApp %s: AS_GET_DPMS_STATE\n", Signature()));

			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			uint32 state = fDesktop->HWInterface()->DPMSMode();
			fLink.StartMessage(B_OK);
			fLink.Attach<uint32>(state);
			fLink.Flush();
			break;
		}

		case AS_GET_DPMS_CAPABILITIES:
		{
			STRACE(("ServerApp %s: AS_GET_DPMS_CAPABILITIES\n", Signature()));
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			uint32 capabilities = fDesktop->HWInterface()->DPMSCapabilities();
			fLink.StartMessage(B_OK);
			fLink.Attach<uint32>(capabilities);
			fLink.Flush();
			break;
		}

		case AS_SCREEN_SET_BRIGHTNESS:
		{
			STRACE(("ServerApp %s: AS_SCREEN_SET_BRIGHTNESS\n", Signature()));
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			float brightness;
			link.Read<float>(&brightness);

			status_t status = fDesktop->SetBrightness(id, brightness);
			fLink.StartMessage(status);

			fLink.Flush();
			break;
		}

		case AS_SCREEN_GET_BRIGHTNESS:
		{
			STRACE(("ServerApp %s: AS_SCREEN_GET_BRIGHTNESS\n", Signature()));
			int32 id;
			link.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			float brightness;
			status_t result = fDesktop->HWInterface()->GetBrightness(&brightness);
			fLink.StartMessage(result);
			if (result == B_OK)
				fLink.Attach<float>(brightness);
			fLink.Flush();
			break;
		}

		case AS_READ_BITMAP:
		{
			STRACE(("ServerApp %s: AS_READ_BITMAP\n", Signature()));
			int32 id;
			int32 token;
			link.Read<int32>(&id);
			link.Read<int32>(&token);

			bool drawCursor = true;
			link.Read<bool>(&drawCursor);

			BRect bounds;
			link.Read<BRect>(&bounds);
			bool success = false;

			BReference<ServerBitmap> bitmap(GetBitmap(token), true);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Sign in's own desktop is hidden while a person's desktop is
			// shown; for the administrator prompt it reads the shown one
			// (only programs of uid 0 are on that desktop).
			if (bitmap != NULL && fDesktop->UserID() == 0
				&& !fDesktop->IsShown()) {
				success = AppServer::R5ReadShownScreen(fDesktop, bitmap,
					drawCursor, bounds);
			} else if (bitmap != NULL) {
				success = r5_read_desktop_screen(fDesktop, bitmap, drawCursor,
					bounds);
			}
// SPDX-SnippetEnd

			if (success)
				fLink.StartMessage(B_OK);
			else
				fLink.StartMessage(B_BAD_VALUE);

			fLink.Flush();
			break;
		}

		case AS_GET_ACCELERANT_PATH:
		{
			int32 id;
			fLink.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			BString path;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			status_t status = fDesktop->IsShown()
				? fDesktop->HWInterface()->GetAccelerantPath(path)
				: B_PERMISSION_DENIED;
// SPDX-SnippetEnd
			fLink.StartMessage(status);
			if (status == B_OK)
				fLink.AttachString(path.String());

			fLink.Flush();
			break;
		}

		case AS_GET_DRIVER_PATH:
		{
			int32 id;
			fLink.Read<int32>(&id);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The client sees the chosen main screen as B_MAIN_SCREEN_ID
			// (VirtualScreen::R5ClientScreenID(), its own inverse).
			id = fDesktop->VirtualScreen().R5ClientScreenID(id);
// SPDX-SnippetEnd

			BString path;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			status_t status = fDesktop->IsShown()
				? fDesktop->HWInterface()->GetDriverPath(path)
				: B_PERMISSION_DENIED;
// SPDX-SnippetEnd
			fLink.StartMessage(status);
			if (status == B_OK)
				fLink.AttachString(path.String());

			fLink.Flush();
			break;
		}

		// BWindowScreen communication

		case AS_DIRECT_SCREEN_LOCK:
		{
			bool lock;
			link.Read<bool>(&lock);

			status_t status;
			if (lock) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				status = fDesktop->IsShown()
					? fDesktop->LockDirectScreen(ClientTeam())
					: B_PERMISSION_DENIED;
// SPDX-SnippetEnd
			} else
				status = fDesktop->UnlockDirectScreen(ClientTeam());

			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		// Hinting and aliasing

		case AS_SET_SUBPIXEL_ANTIALIASING:
		{
			bool subpix;
			if (link.Read<bool>(&subpix) == B_OK) {
				LockedDesktopSettings settings(fDesktop);
				settings.SetSubpixelAntialiasing(subpix);
			}
			fDesktop->Redraw();
			break;
		}

		case AS_GET_SUBPIXEL_ANTIALIASING:
		{
			DesktopSettings settings(fDesktop);
			fLink.StartMessage(B_OK);
			fLink.Attach<bool>(settings.SubpixelAntialiasing());
			fLink.Flush();
			break;
		}

		case AS_SET_HINTING:
		{
			uint8 hinting;
			if (link.Read<uint8>(&hinting) == B_OK && hinting < 3) {
				LockedDesktopSettings settings(fDesktop);
				if (hinting != settings.Hinting()) {
					settings.SetHinting(hinting);
					fDesktop->Redraw();
				}
			}
			break;
		}

		case AS_GET_HINTING:
		{
			DesktopSettings settings(fDesktop);
			fLink.StartMessage(B_OK);
			fLink.Attach<uint8>(settings.Hinting());
			fLink.Flush();
			break;
		}

		case AS_SET_SUBPIXEL_AVERAGE_WEIGHT:
		{
			uint8 averageWeight;
			if (link.Read<uint8>(&averageWeight) == B_OK) {
				LockedDesktopSettings settings(fDesktop);
				settings.SetSubpixelAverageWeight(averageWeight);
			}
			fDesktop->Redraw();
			break;
		}

		case AS_GET_SUBPIXEL_AVERAGE_WEIGHT:
		{
			DesktopSettings settings(fDesktop);
			fLink.StartMessage(B_OK);
			fLink.Attach<uint8>(settings.SubpixelAverageWeight());
			fLink.Flush();
			break;
		}

		case AS_SET_SUBPIXEL_ORDERING:
		{
			bool subpixelOrdering;
			if (link.Read<bool>(&subpixelOrdering) == B_OK) {
				LockedDesktopSettings settings(fDesktop);
				settings.SetSubpixelOrderingRegular(subpixelOrdering);
			}
			fDesktop->Redraw();
			break;
		}

		case AS_GET_SUBPIXEL_ORDERING:
		{
			DesktopSettings settings(fDesktop);
			fLink.StartMessage(B_OK);
			fLink.Attach<bool>(settings.IsSubpixelOrderingRegular());
			fLink.Flush();
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// M12 step 2: one operation of r5-draw-compare, drawn by Painter
		// and by Skia and compared in app_server (DrawCompare.h). The
		// pictures come as AS_CREATE_PICTURE data; they are not kept.
		case AS_R5_DRAW_COMPARE:
		{
			Compositor* compositor = fDesktop->GetCompositor();
			const char* refused = NULL;
			if (compositor == NULL || !compositor->DebugEnabled())
				refused = "gpu_debug off";
			else if (compositor->Skia() == NULL)
				refused = "gpu_draw off";
			else if (!compositor->IsActive())
				refused = "cpu mode";
			if (refused != NULL) {
				fLink.StartMessage(B_NOT_ALLOWED);
				fLink.AttachString(refused);
				fLink.Flush();
				break;
			}

			draw_compare_request request;
			int32 repeat = 1;
			link.Read<int32>(&request.width);
			link.Read<int32>(&request.height);
			link.Read<uint32>(&request.background);
			link.Read<int32>(&request.compareClass);
			link.Read<int32>(&request.subpixel);
			link.Read<float>(&request.scale);
			link.Read<int32>(&repeat);
			link.Read<int32>(&request.dump);
			link.Read<int32>(&request.look);
			// each picture with its nested ones (ClipToPicture())
			BReference<ServerPicture> picture;
			BReference<ServerPicture> scaled;
			status_t status = draw_compare_import(link, picture);
			if (status == B_OK)
				status = draw_compare_import(link, scaled);

			draw_compare_result result;
			memset(&result, 0, sizeof(result));
			if (status == B_OK) {
				status = draw_compare(compositor->Skia(), request,
					picture.Get(), scaled.Get(), repeat, result);
			}
			if (status != B_OK) {
				fLink.StartMessage(status);
				fLink.AttachString(result.gpuFailed ? "gpu failed"
					: strerror(status));
			} else {
				fLink.StartMessage(B_OK);
				fLink.Attach<int32>(result.maxDifference);
				fLink.Attach<float>(result.share);
				fLink.Attach<int32>(result.innerDifferences);
				fLink.Attach<float>(result.edge);
				fLink.Attach<int32>(result.penEqual ? 1 : 0);
				fLink.Attach<float>(result.inkBox);
				fLink.Attach<int32>(result.pixels);
				fLink.Attach<int32>(result.ok ? 1 : 0);
				fLink.Attach<int64>(result.gpuTime);
				fLink.Attach<int64>(result.cpuTime);
			}
			fLink.Flush();
			break;
		}

		// M12 step 4, Q13: the GPU draws the letters now (gpu_draw, the
		// compositor active, Skia running), so the average weight of
		// Painter's subpixel filter has no effect.
		case AS_R5_GPU_DRAWS_TEXT:
		{
			Compositor* compositor = fDesktop->GetCompositor();
			bool gpu = compositor != NULL && compositor->IsActive()
				&& compositor->Skia() != NULL
				&& !compositor->Skia()->IsShutDown();
			fLink.StartMessage(B_OK);
			fLink.Attach<bool>(gpu);
			fLink.Flush();
			break;
		}

		// M11 step 3b (docs/APP-SERVER-COMPOSITOR.md, "The link message"):
		// a Vulkan view's swapchain images. The view is found by its token
		// in this application's token space, so a view of another
		// application is never found. The team that goes to BO_IMPORT is
		// this connection's, never one from the message.
		case AS_R5_SHARE_IMAGES:
		{
			int32 viewToken = -1;
			uint32 count = 0;
			link.Read<int32>(&viewToken);
			status_t status = link.Read<uint32>(&count);
			// The rest of a refused message is skipped by the link.
			if (status == B_OK && count > kMaxShareImages)
				status = B_BAD_VALUE;
			compositor_share_image images[kMaxShareImages];
			for (uint32 i = 0; status == B_OK && i < count; i++) {
				link.Read(images[i].token, sizeof(images[i].token));
				link.Read<sem_id>(&images[i].sem);
				link.Read<uint32>(&images[i].width);
				link.Read<uint32>(&images[i].height);
				link.Read<uint32>(&images[i].pitch);
				status = link.Read<uint32>(&images[i].format);
			}

			int32 shareId = -1;
			Compositor* compositor = fDesktop->GetCompositor();
			// Step 5: also while paused for direct access; the view is
			// composed again after the resume.
			if (status == B_OK && (compositor == NULL
					|| !compositor->IsEnabled()))
				status = B_NOT_ALLOWED;
			if (status == B_OK) {
				status = B_BAD_VALUE;
				if (fDesktop->LockAllWindows()) {
					View* view = NULL;
					if (fViewTokens.GetToken(viewToken, B_HANDLER_TOKEN,
							(void**)&view) == B_OK && view != NULL
						&& view->Window() != NULL) {
						if (count == 0) {
							compositor->ShareDeclined(view->Window());
							status = B_NOT_ALLOWED;
						} else {
							status = compositor->ShareImages(view->Window(),
								viewToken, fClientTeam, count, images,
								&shareId);
						}
					}
					fDesktop->UnlockAllWindows();
				}
			}
			fLink.StartMessage(status);
			if (status == B_OK) {
				fLink.Attach<int32>(shareId);
				for (uint32 i = 0; i < count; i++)
					fLink.Attach<int32>(B_OK);
			}
			fLink.Flush();
			break;
		}

		case AS_R5_SHARE_PRESENT:
		{
			int32 viewToken = -1;
			int32 shareId = -1;
			uint32 index = 0;
			link.Read<int32>(&viewToken);
			link.Read<int32>(&shareId);
			status_t status = link.Read<uint32>(&index);
			Compositor* compositor = fDesktop->GetCompositor();
			if (status == B_OK)
				status = compositor != NULL
					? compositor->SharePresent(fClientTeam, viewToken,
						shareId, index)
					: B_NOT_ALLOWED;
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_SHARE_END:
		{
			int32 viewToken = -1;
			int32 shareId = -1;
			link.Read<int32>(&viewToken);
			status_t status = link.Read<int32>(&shareId);
			Compositor* compositor = fDesktop->GetCompositor();
			if (status == B_OK && compositor != NULL)
				compositor->ShareEnd(fClientTeam, viewToken, shareId);
			// #5613: the view is no longer see-through
			if (status == B_OK)
				set_view_see_through(fDesktop, fViewTokens, viewToken, false);
			fLink.StartMessage(B_OK);
			fLink.Flush();
			break;
		}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// A present without a reply (docs/APP-SERVER-COMPOSITOR.md, "The
		// link message"). The handshake has a reply, so an app_server
		// without these codes answers B_ERROR (default:) and the WSI keeps
		// AS_R5_SHARE_PRESENT. A refused present releases the program's
		// refused semaphore; the program then asks AS_R5_SHARE_STATUS.
		case AS_R5_SHARE_ASYNC:
		{
			int32 viewToken = -1;
			int32 shareId = -1;
			sem_id refused = -1;
			link.Read<int32>(&viewToken);
			link.Read<int32>(&shareId);
			status_t status = link.Read<sem_id>(&refused);
			Compositor* compositor = fDesktop->GetCompositor();
			if (status == B_OK)
				status = compositor != NULL
					? compositor->ShareAsync(fClientTeam, viewToken, shareId,
						refused)
					: B_NOT_ALLOWED;
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_SHARE_PRESENT_ASYNC:
		{
			int32 viewToken = -1;
			int32 shareId = -1;
			uint32 index = 0;
			sem_id refused = -1;
			link.Read<int32>(&viewToken);
			link.Read<int32>(&shareId);
			link.Read<uint32>(&index);
			status_t status = link.Read<sem_id>(&refused);
			Compositor* compositor = fDesktop->GetCompositor();
			if (status != B_OK || compositor == NULL)
				break;
			if (compositor->SharePresent(fClientTeam, viewToken, shareId,
					index) != B_OK) {
				compositor->ShareRefused(fClientTeam, viewToken, shareId,
					index, refused);
			}
			break;
		}

		case AS_R5_SHARE_STATUS:
		{
			int32 viewToken = -1;
			int32 shareId = -1;
			link.Read<int32>(&viewToken);
			status_t status = link.Read<int32>(&shareId);
			Compositor* compositor = fDesktop->GetCompositor();
			if (status == B_OK)
				status = compositor != NULL
					? compositor->ShareStatus(fClientTeam, viewToken, shareId)
					: B_NOT_ALLOWED;
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// #5548: the share's wake and changed semaphores
		// (R5ServerProtocol.h, Compositor::ShareWake)
		case AS_R5_SHARE_WAKE:
		{
			int32 viewToken = -1;
			int32 shareId = -1;
			sem_id wake = -1;
			sem_id changed = -1;
			link.Read<int32>(&viewToken);
			link.Read<int32>(&shareId);
			link.Read<sem_id>(&wake);
			status_t status = link.Read<sem_id>(&changed);
			Compositor* compositor = fDesktop->GetCompositor();
			if (status == B_OK)
				status = compositor != NULL
					? compositor->ShareWake(fClientTeam, viewToken, shareId,
						wake, changed)
					: B_NOT_ALLOWED;
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		// GPU performance round 1, M1: a FIFO share queues its presents
		// (R5ServerProtocol.h, Compositor::ShareFifo)
		case AS_R5_SHARE_FIFO:
		{
			int32 viewToken = -1;
			int32 shareId = -1;
			link.Read<int32>(&viewToken);
			status_t status = link.Read<int32>(&shareId);
			Compositor* compositor = fDesktop->GetCompositor();
			if (status == B_OK)
				status = compositor != NULL
					? compositor->ShareFifo(fClientTeam, viewToken, shareId)
					: B_NOT_ALLOWED;
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		// Display scaling: the pixels a view covers (R5ServerProtocol.h)
		case AS_R5_VIEW_PIXELS:
		{
			int32 viewToken = -1;
			uint32 width = 0;
			uint32 height = 0;
			link.Read<int32>(&viewToken);
			link.Read<uint32>(&width);
			status_t status = link.Read<uint32>(&height);
			if (status == B_OK && (width == 0 || height == 0
					|| width > INT16_MAX || height > INT16_MAX))
				status = B_BAD_VALUE;
			if (status == B_OK && !fDesktop->LockSingleWindow())
				status = B_ERROR;
			if (status == B_OK) {
				View* view = NULL;
				if (fViewTokens.GetToken(viewToken, B_HANDLER_TOKEN,
						(void**)&view) != B_OK || view == NULL
					|| view->Window() == NULL) {
					status = B_BAD_VALUE;
				} else if (!view->Window()->IsOffscreenWindow()) {
					// as Compositor::_ShareShape() places the images
					r5_scale_map map = view->Window()->R5Map();
					IntPoint origin(view->Bounds().left, view->Bounds().top);
					view->LocalToScreenTransform().Apply(&origin);
					BRect real = map.ToReal(BRect(origin.x, origin.y,
						origin.x + (float)width - 1,
						origin.y + (float)height - 1));
					width = (uint32)real.IntegerWidth() + 1;
					height = (uint32)real.IntegerHeight() + 1;
				}
				fDesktop->UnlockSingleWindow();
			}
			fLink.StartMessage(status);
			if (status == B_OK) {
				fLink.Attach<uint32>(width);
				fLink.Attach<uint32>(height);
			}
			fLink.Flush();
			break;
		}

		// Display scaling: Settings > Display and r5_screen_scale()
		case AS_R5_GET_SCREEN_SCALE:
		{
			int32 id = -1;
			status_t status = link.Read<int32>(&id);
			float scale = 1.0f;
			int32 chosen = 0;
			int32 recommended = 100;
			int32 steps[kR5ScaleStepCount];
			int32 count = 0;
			if (status == B_OK) {
				status = fDesktop->R5GetScale(id, scale, chosen, recommended,
					steps, count);
			}
			fLink.StartMessage(status);
			if (status == B_OK) {
				fLink.Attach<float>(scale);
				fLink.Attach<int32>(chosen);
				fLink.Attach<int32>(recommended);
				fLink.Attach<int32>(count);
				for (int32 i = 0; i < count; i++)
					fLink.Attach<int32>(steps[i]);
			}
			fLink.Flush();
			break;
		}

		case AS_R5_SET_SCREEN_SCALE:
		{
			int32 id = -1;
			int32 percent = 0;
			link.Read<int32>(&id);
			status_t status = link.Read<int32>(&percent);
			if (status == B_OK)
				status = fDesktop->R5SetScale(id, percent);
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		// Settings > Display (docs/design/HDR.md)
		case AS_R5_GET_SCREEN_HDR:
		{
			int32 id = -1;
			Desktop::screen_hdr hdr;
			status_t status = link.Read<int32>(&id);
			if (status == B_OK)
				status = fDesktop->R5GetHDR(id, hdr);
			fLink.StartMessage(status);
			if (status == B_OK) {
				fLink.Attach<bool>(hdr.supported);
				fLink.Attach<bool>(hdr.canSwitch);
				fLink.Attach<bool>(hdr.on);
				fLink.Attach<int32>(hdr.white);
				fLink.Attach<int32>(hdr.chosenWhite);
				fLink.Attach<int32>(hdr.mostWhite);
			}
			fLink.Flush();
			break;
		}

		case AS_R5_SET_SCREEN_HDR:
		{
			int32 id = -1;
			bool on = false;
			link.Read<int32>(&id);
			status_t status = link.Read<bool>(&on);
			if (status == B_OK)
				status = fDesktop->R5SetHDR(id, on);
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_SET_SCREEN_WHITE:
		{
			int32 id = -1;
			int32 white = 0;
			bool store = false;
			link.Read<int32>(&id);
			link.Read<int32>(&white);
			status_t status = link.Read<bool>(&store);
			if (status == B_OK)
				status = fDesktop->R5SetWhite(id, white, store);
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_SET_SHARP_BITMAP:
		{
			int32 token = -1;
			int32 sharpToken = -1;
			link.Read<int32>(&token);
			status_t status = link.Read<int32>(&sharpToken);
			if (status == B_OK) {
				BReference<ServerBitmap> bitmap(GetBitmap(token), true);
				BReference<ServerBitmap> sharp(GetBitmap(sharpToken), true);
				if (!bitmap.IsSet() || (sharpToken >= 0 && !sharp.IsSet()))
					status = B_BAD_VALUE;
				else
					status = bitmap->SetSharp(sharp);
			}
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_CHECK_SHARP_BITMAP:
		{
			int32 token = -1;
			status_t status = link.Read<int32>(&token);
			if (status == B_OK) {
				BReference<ServerBitmap> bitmap(GetBitmap(token), true);
				if (!bitmap.IsSet() || !bitmap->Sharp().IsSet())
					status = B_ENTRY_NOT_FOUND;
			}
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		// #5613: a see-through shared view (R5ServerProtocol.h,
		// Compositor::ShareAlpha)
		case AS_R5_SHARE_ALPHA:
		{
			int32 viewToken = -1;
			int32 shareId = -1;
			link.Read<int32>(&viewToken);
			status_t status = link.Read<int32>(&shareId);
			Compositor* compositor = fDesktop->GetCompositor();
			if (status == B_OK)
				status = compositor != NULL
					? compositor->ShareAlpha(fClientTeam, viewToken, shareId)
					: B_NOT_ALLOWED;
			// the window's pixels under the view are its colour, or its
			// parent's (View::IsSeeThrough())
			if (status == B_OK)
				set_view_see_through(fDesktop, fViewTokens, viewToken, true);
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// M11 step 4: <WindowEffects.h>. Stored in the appearance file in
		// both modes; only the GPU mode shows them.
		case AS_R5_GET_WINDOW_EFFECTS:
		{
			DesktopSettings settings(fDesktop);
			fLink.StartMessage(B_OK);
			fLink.Attach<uint32>(settings.WindowEffects());
			fLink.Flush();
			break;
		}

		case AS_R5_GET_WINDOW_EFFECT_STRENGTH:
		{
			DesktopSettings settings(fDesktop);
			fLink.StartMessage(B_OK);
			fLink.Attach<int32>(settings.WindowEffectStrength());
			fLink.Flush();
			break;
		}

		case AS_R5_SET_WINDOW_EFFECTS:
		case AS_R5_SET_WINDOW_EFFECT_STRENGTH:
		{
			int32 value = 0;
			status_t status = link.Read<int32>(&value);
			if (status == B_OK && code == AS_R5_SET_WINDOW_EFFECT_STRENGTH
				&& (value < kWindowEffectsQuiet
					|| value > kWindowEffectsGlassy))
				status = B_BAD_VALUE;
			if (status == B_OK && code == AS_R5_SET_WINDOW_EFFECTS
				&& ((uint32)value & ~(uint32)kWindowEffectsAll) != 0)
				status = B_BAD_VALUE;
			if (status == B_OK) {
				uint32 before;
				int32 strengthBefore;
				uint32 after;
				int32 strengthAfter;
				{
					// all windows locked while it lives
					LockedDesktopSettings settings(fDesktop);
					before = settings.WindowEffects();
					strengthBefore = settings.WindowEffectStrength();
					if (code == AS_R5_SET_WINDOW_EFFECTS)
						status = settings.SetWindowEffects((uint32)value);
					else
						status = settings.SetWindowEffectStrength(value);
					after = settings.WindowEffects();
					strengthAfter = settings.WindowEffectStrength();
					Compositor* compositor = fDesktop->GetCompositor();
					if (compositor != NULL)
						compositor->SetEffects(after, strengthAfter);
				}
				log_window_effects(before, after, strengthBefore,
					strengthAfter);
				// Default (R5 Modern) draws its tab and edge softly with
				// shadow or glass and plainly without: its frames are
				// drawn again when that changes.
				const uint32 soft = kWindowEffectShadow
					| kWindowEffectFrostedGlass;
				if (((before ^ after) & soft) != 0
					&& ((before & soft) == 0 || (after & soft) == 0))
					fDesktop->Redraw();
				// the programs that follow the effects (Deskbar)
				if (before != after || strengthBefore != strengthAfter)
					fDesktop->BroadcastToAllApps(kMsgWindowEffectsChanged);
				// M11 review: the value is applied and on screen; a failed
				// save is logged, not reported, or the Settings box and
				// the screen would disagree.
				if (status != B_OK) {
					syslog(LOG_WARNING, "app_server: window effects not saved: "
						"%s\n", strerror(status));
					status = B_OK;
				}
			}
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_SET_WINDOW_GLASS:
		case AS_R5_SET_VIEW_GLASS:
		{
			int32 token = -1;
			bool glass = false;
			link.Read<int32>(&token);
			status_t status = link.Read<bool>(&glass);
			if (status == B_OK && !fDesktop->LockAllWindows())
				status = B_ERROR;
			if (status == B_OK) {
				// Only this team's own windows and views: both tokens are
				// looked up in this ServerApp's lists.
				View* view = NULL;
				if (code == AS_R5_SET_VIEW_GLASS) {
					if (fViewTokens.GetToken(token, B_HANDLER_TOKEN,
							(void**)&view) != B_OK)
						view = NULL;
				} else {
					// With all windows locked no window goes away.
					for (Window* window = fDesktop->AllWindows().FirstWindow();
							window != NULL;
							window = window->NextWindow(kAllWindowList)) {
						if (window->ServerWindow()->App() == this
							&& window->ServerWindow()->ClientToken() == token) {
							view = window->TopView();
							break;
						}
					}
				}
				if (view == NULL || view->Window() == NULL)
					status = B_BAD_VALUE;
				else if (view->IsGlass() != glass) {
					view->SetGlass(glass);
					Compositor* compositor = fDesktop->GetCompositor();
					if (compositor != NULL)
						compositor->GlassViewChanged(view->Window(), view);
				}
				fDesktop->UnlockAllWindows();
			}
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_SET_WINDOW_CORNER_RADIUS:
		case AS_R5_SET_WINDOW_CORNER_RADII:
		{
			// The round outline of one of this team's own windows: one
			// radius for its four corners, or four. The window keeps its
			// frame; its corners leave its regions.
			int32 token = -1;
			float radii[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
			status_t status = link.Read<int32>(&token);
			for (int32 kind = 0; kind < 4 && status == B_OK; kind++) {
				if (kind > 0 && code == AS_R5_SET_WINDOW_CORNER_RADIUS)
					radii[kind] = radii[0];
				else
					status = link.Read<float>(&radii[kind]);
				if (status == B_OK && !(radii[kind] >= 0.0f))
					status = B_BAD_VALUE;
				// compared as the window keeps it (review: a radius above
				// the largest rebuilt the clipping at every call)
				if (radii[kind] > R5_WINDOW_CORNER_MAX_RADIUS)
					radii[kind] = R5_WINDOW_CORNER_MAX_RADIUS;
			}
			if (status == B_OK && !fDesktop->LockAllWindows())
				status = B_ERROR;
			if (status == B_OK) {
				Window* found = NULL;
				for (Window* window = fDesktop->AllWindows().FirstWindow();
						window != NULL;
						window = window->NextWindow(kAllWindowList)) {
					if (window->ServerWindow()->App() == this
						&& window->ServerWindow()->ClientToken() == token) {
						found = window;
						break;
					}
				}
				if (found == NULL)
					status = B_BAD_VALUE;
				else if (memcmp(found->CornerRadii(), radii, sizeof(radii))
						!= 0) {
					BRegion dirty;
					found->GetFullRegion(&dirty);
					// the corners of the old outline come back into the
					// window and are drawn by the program again (as
					// Window::ResizeBy(), step 1.5; Deskbar styles)
					BRegion corners;
					found->GetOutlineCorners(&corners);
					found->SetCornerRadii(radii);
					BRegion after;
					found->GetFullRegion(&after);
					dirty.Include(&after);
					corners.IntersectWith(&after);
					// the shadow's reach changes with the outline too
					BRect reach = dirty.Frame();
					reach.InsetBy(-R5_WINDOW_CORNER_MAX_RADIUS,
						-R5_WINDOW_CORNER_MAX_RADIUS);
					fDesktop->RebuildAndRedrawAfterWindowChange(found, dirty);
					if (corners.CountRects() > 0)
						found->ProcessDirtyRegion(corners);
					// GPU mode: the whole window is composed again, its
					// corners' arc and edge line too, not only what the
					// clipping revealed (22 Nov 2026, QEMU: the top
					// corners kept the square picture)
					Compositor* compositor = fDesktop->GetCompositor();
					if (compositor != NULL && compositor->IsActive()) {
						compositor->ClippingChanged();
						compositor->DamageLogical(BRegion(reach));
					}
				}
				fDesktop->UnlockAllWindows();
			}
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case AS_R5_SET_WINDOW_SHADOW:
		{
			// The shadow of one of this team's own windows (libr5ui,
			// set_window_shadow(); docs/design/DESKBAR-STYLES.md): 0 as the
			// decorator gives it, 1 the full shadow of the step whatever the
			// focus, 2 the same without the offset (against a screen edge).
			int32 token = -1;
			int32 kind = 0;
			link.Read<int32>(&token);
			status_t status = link.Read<int32>(&kind);
			if (status == B_OK && (kind < 0 || kind > 2))
				status = B_BAD_VALUE;
			if (status == B_OK && !fDesktop->LockAllWindows())
				status = B_ERROR;
			if (status == B_OK) {
				Window* found = NULL;
				for (Window* window = fDesktop->AllWindows().FirstWindow();
						window != NULL;
						window = window->NextWindow(kAllWindowList)) {
					if (window->ServerWindow()->App() == this
						&& window->ServerWindow()->ClientToken() == token) {
						found = window;
						break;
					}
				}
				if (found == NULL)
					status = B_BAD_VALUE;
				else if (found->ShadowKind() != kind) {
					found->SetShadowKind(kind);
					Compositor* compositor = fDesktop->GetCompositor();
					if (compositor != NULL && compositor->IsActive()) {
						BRegion full;
						found->GetFullRegion(&full);
						BRect reach = full.Frame();
						// the largest step's shadow reaches less than this
						reach.InsetBy(-64, -64);
						compositor->ClippingChanged();
						compositor->DamageLogical(BRegion(reach));
					}
				}
				fDesktop->UnlockAllWindows();
			}
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_SET_WINDOW_EDGE_LINE:
		{
			// The line along the outer edge of one of this team's own
			// windows, carried round the arc of its round corners (libr5ui,
			// set_window_edge_line()). A decorator's own line comes first.
			int32 token = -1;
			rgb_color color = make_color(0, 0, 0);
			float width = 0.0f;
			link.Read<int32>(&token);
			link.Read<rgb_color>(&color);
			status_t status = link.Read<float>(&width);
			if (status == B_OK && !(width >= 0.0f && width <= 4.0f))
				status = B_BAD_VALUE;
			if (status == B_OK && !fDesktop->LockAllWindows())
				status = B_ERROR;
			if (status == B_OK) {
				Window* found = NULL;
				for (Window* window = fDesktop->AllWindows().FirstWindow();
						window != NULL;
						window = window->NextWindow(kAllWindowList)) {
					if (window->ServerWindow()->App() == this
						&& window->ServerWindow()->ClientToken() == token) {
						found = window;
						break;
					}
				}
				if (found == NULL)
					status = B_BAD_VALUE;
				else if (found->SetEdgeLine(color, width)) {
					// only a change rebuilds the clipping (review 1)
					BRegion dirty;
					found->GetFullRegion(&dirty);
					fDesktop->RebuildAndRedrawAfterWindowChange(found, dirty);
					Compositor* compositor = fDesktop->GetCompositor();
					if (compositor != NULL && compositor->IsActive()) {
						compositor->ClippingChanged();
						compositor->DamageLogical(dirty);
					}
				}
				fDesktop->UnlockAllWindows();
			}
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_WINDOW_EFFECTS_ACTIVE:
		{
			// Whether the window effects show now: the compositor composes
			// the screen (the GPU mode). False in the CPU mode.
			Compositor* compositor = fDesktop->GetCompositor();
			fLink.StartMessage(B_OK);
			fLink.Attach<bool>(compositor != NULL && compositor->IsActive());
			fLink.Flush();
			break;
		}

		case AS_R5_GPU_RENDERS_DESKTOP:
		{
			// False on Lavapipe too, where the effects show but the processor
			// does the work.
			Compositor* compositor = fDesktop->GetCompositor();
			fLink.StartMessage(B_OK);
			fLink.Attach<bool>(compositor != NULL
				&& compositor->OnGraphicsCard());
			fLink.Flush();
			break;
		}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case AS_R5_SET_WINDOW_TAB_BUTTON:
		{
			// The tab of one of this team's own windows is a button of the
			// program (libr5ui, set_window_tab_button()); 0: an ordinary
			// tab again.
			int32 token = -1;
			uint32 what = 0;
			link.Read<int32>(&token);
			status_t status = link.Read<uint32>(&what);
			if (status == B_OK && !fDesktop->LockAllWindows())
				status = B_ERROR;
			if (status == B_OK) {
				Window* found = NULL;
				for (Window* window = fDesktop->AllWindows().FirstWindow();
						window != NULL;
						window = window->NextWindow(kAllWindowList)) {
					if (window->ServerWindow()->App() == this
						&& window->ServerWindow()->ClientToken() == token) {
						found = window;
						break;
					}
				}
				if (found == NULL)
					status = B_BAD_VALUE;
				else if ((found->TabButton() != 0) == (what != 0))
					found->SetTabButton(what);
				else {
					// what it covered before and what it covers now
					BRegion dirty;
					found->GetFullRegion(&dirty);
					found->SetTabButton(what);
					BRegion after;
					found->GetFullRegion(&after);
					dirty.Include(&after);
					fDesktop->RebuildAndRedrawAfterWindowChange(found, dirty);
					found->ProcessDirtyRegion(after);
					// out of its stack and tile group
					if (what != 0)
						fDesktop->NotifyWindowLookChanged(found, found->Look());
					// its shadow goes or comes back
					Compositor* compositor = fDesktop->GetCompositor();
					if (compositor != NULL && compositor->IsActive()) {
						BRegion full;
						found->GetFullRegion(&full);
						BRect reach = full.Frame();
						// the largest step's shadow reaches less than this
						reach.InsetBy(-64, -64);
						compositor->ClippingChanged();
						compositor->DamageLogical(BRegion(reach));
					}
				}
				fDesktop->UnlockAllWindows();
			}
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}

		case AS_R5_GET_WINDOW_FRAME_RADII:
		{
			// The corners of the frame round one of this team's own windows
			// (libr5ui, get_window_frame_radii())
			int32 token = -1;
			float radii[4];
			status_t status = link.Read<int32>(&token);
			if (status == B_OK && !fDesktop->LockSingleWindow())
				status = B_ERROR;
			if (status == B_OK) {
				status = B_BAD_VALUE;
				for (Window* window = fDesktop->AllWindows().FirstWindow();
						window != NULL;
						window = window->NextWindow(kAllWindowList)) {
					if (window->ServerWindow()->App() == this
						&& window->ServerWindow()->ClientToken() == token) {
						window->GetFrameRadii(radii);
						status = B_OK;
						break;
					}
				}
				fDesktop->UnlockSingleWindow();
			}
			fLink.StartMessage(status);
			if (status == B_OK) {
				for (int32 kind = 0; kind < 4; kind++)
					fLink.Attach<float>(radii[kind]);
			}
			fLink.Flush();
			break;
		}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case AS_R5_SET_WINDOW_TRANSITION:
		{
			// How one of this team's own windows shows and hides in the
			// compositor (libr5ui, set_window_transition()). Read at the
			// next show or hide; nothing is drawn now.
			int32 token = -1;
			int32 edge = 0;
			float distance = 0.0f;
			bigtime_t show = 0;
			bigtime_t hide = 0;
			link.Read<int32>(&token);
			link.Read<int32>(&edge);
			link.Read<float>(&distance);
			link.Read<bigtime_t>(&show);
			status_t status = link.Read<bigtime_t>(&hide);
			if (status == B_OK && (edge < 0 || edge > 4
					|| !(distance >= 0.0f && distance <= 64.0f)
					|| show < 0 || show > 1000000 || hide < 0
					|| hide > 1000000)) {
				status = B_BAD_VALUE;
			}
			if (status == B_OK && !fDesktop->LockAllWindows())
				status = B_ERROR;
			if (status == B_OK) {
				Window* found = NULL;
				for (Window* window = fDesktop->AllWindows().FirstWindow();
						window != NULL;
						window = window->NextWindow(kAllWindowList)) {
					if (window->ServerWindow()->App() == this
						&& window->ServerWindow()->ClientToken() == token) {
						found = window;
						break;
					}
				}
				if (found == NULL)
					status = B_BAD_VALUE;
				else
					found->SetTransition(edge, distance, show, hide);
				fDesktop->UnlockAllWindows();
			}
			fLink.StartMessage(status);
			fLink.Flush();
			break;
		}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The work area (WorkArea.h, R5ServerProtocol.h)
		case AS_R5_RESERVE_SCREEN_EDGE:
		{
			int32 token = -1;
			int32 edge = R5_EDGE_NONE;
			float margin = 0.0f;
			link.Read<int32>(&token);
			link.Read<int32>(&edge);
			if (link.Read<float>(&margin) == B_OK)
				r5_reserve_screen_edge(fDesktop, this, token, edge, margin);
			break;
		}

		case AS_R5_GET_WORK_AREA:
		{
			int32 id = 0;
			BRect area;
			status_t status = link.Read<int32>(&id);
			if (status == B_OK) {
				// client ids and coordinates, as AS_GET_SCREEN_FRAME
				status = r5_get_work_area(fDesktop,
					fDesktop->VirtualScreen().R5ClientScreenID(id), area);
			}
			fLink.StartMessage(status);
			if (status == B_OK) {
				fLink.Attach<BRect>(
					fDesktop->VirtualScreen().R5ToClient(area));
			}
			fLink.Flush();
			break;
		}
// SPDX-SnippetEnd

		default:
			printf("ServerApp %s received unhandled message code %" B_PRId32
				"\n", Signature(), code);

			if (link.NeedsReply()) {
				// the client is now blocking and waiting for a reply!
				fLink.StartMessage(B_ERROR);
				fLink.Flush();
			} else
				puts("message doesn't need a reply!");
			break;
	}
}


/*!	\brief The thread function ServerApps use to monitor messages
*/
void
ServerApp::_MessageLooper()
{
	// Message-dispatching loop for the ServerApp

	// get our own team ID
	thread_info threadInfo;
	get_thread_info(fThread, &threadInfo);

	// First let's tell the client how to talk with us.
	fLink.StartMessage(B_OK);
	fLink.Attach<port_id>(fMessagePort);
	fLink.Attach<area_id>(fDesktop->SharedReadOnlyArea());
	fLink.Attach<team_id>(threadInfo.team);
	fLink.Flush();

	BPrivate::LinkReceiver &receiver = fLink.Receiver();

	int32 code;
	status_t err = B_OK;

	while (!fQuitting) {
		STRACE(("info: ServerApp::_MessageLooper() listening on port %" B_PRId32
			".\n", fMessagePort));

		err = receiver.GetNextMessage(code);
		if (err != B_OK || code == B_QUIT_REQUESTED) {
			STRACE(("ServerApp: application seems to be gone...\n"));

			// Tell desktop to quit us
			BPrivate::LinkSender link(fDesktop->MessagePort());
			link.StartMessage(AS_DELETE_APP);
			link.Attach<thread_id>(Thread());
			link.Flush();
			break;
		}

		switch (code) {
			case kMsgAppQuit:
				// we receive this from our destructor on quit
				fQuitting = true;
				break;

			case AS_QUIT_APP:
			{
				// This message is received only when the app_server is asked
				// to shut down in test/debug mode. Of course, if we are testing
				// while using AccelerantDriver, we do NOT want to shut down
				// client applications. The server can be quit in this fashion
				// through the driver's interface, such as closing the
				// ViewDriver's window.

				STRACE(("ServerApp %s:Server shutdown notification received\n",
					Signature()));

				// If we are using the real, accelerated version of the
				// DrawingEngine, we do NOT want the user to be able shut down
				// the server. The results would NOT be pretty
#if TEST_MODE
				BMessage pleaseQuit(B_QUIT_REQUESTED);
				SendMessageToClient(&pleaseQuit);
#endif
				break;
			}

			default:
				STRACE(("ServerApp %s: Got a Message to dispatch\n",
					Signature()));
				_DispatchMessage(code, receiver);
				break;
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M11 step 5: a BWindowScreen program that ends without giving the
	// screen back (killed, crashed) kept the direct screen lock, and the
	// compositor paused, for good. This thread took the lock, so it can
	// give it back; a team that does not hold it gets B_PERMISSION_DENIED.
	fDesktop->UnlockDirectScreen(fClientTeam, true);
// SPDX-SnippetEnd

	// Quit() will send us a message; we're handling the exiting procedure
	thread_id sender;
	sem_id shutdownSemaphore;
	receive_data(&sender, &shutdownSemaphore, sizeof(sem_id));

	delete this;

	if (shutdownSemaphore >= B_OK)
		release_sem(shutdownSemaphore);
}


status_t
ServerApp::_CreateWindow(int32 code, BPrivate::LinkReceiver& link,
	port_id& clientReplyPort)
{
	// Attached data:
	// 1) int32 bitmap token (only for AS_CREATE_OFFSCREEN_WINDOW)
	// 2) BRect window frame
	// 3) uint32 window look
	// 4) uint32 window feel
	// 5) uint32 window flags
	// 6) uint32 workspace index
	// 7) int32 BHandler token of the window
	// 8) port_id window's reply port
	// 9) port_id window's looper port
	// 10) const char * title

	BRect frame;
	int32 bitmapToken;
	uint32 look;
	uint32 feel;
	uint32 flags;
	uint32 workspaces;
	int32 token;
	port_id looperPort;
	char* title;

	if (code == AS_CREATE_OFFSCREEN_WINDOW)
		link.Read<int32>(&bitmapToken);

	link.Read<BRect>(&frame);
	link.Read<uint32>(&look);
	link.Read<uint32>(&feel);
	link.Read<uint32>(&flags);
	link.Read<uint32>(&workspaces);
	link.Read<int32>(&token);
	link.Read<port_id>(&clientReplyPort);
	link.Read<port_id>(&looperPort);
	if (link.ReadString(&title) != B_OK)
		return B_ERROR;

	if (!frame.IsValid()) {
		// make sure we pass a valid rectangle to ServerWindow
		frame.right = frame.left + 1;
		frame.bottom = frame.top + 1;
	}

	status_t status = B_NO_MEMORY;
	ServerWindow *window = NULL;

	if (code == AS_CREATE_OFFSCREEN_WINDOW) {
		ServerBitmap* bitmap = GetBitmap(bitmapToken);

		if (bitmap != NULL) {
			window = new (nothrow) OffscreenServerWindow(title, this,
				clientReplyPort, looperPort, token, bitmap);
		} else
			status = B_ERROR;
	} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// Client coordinates (VirtualScreen::R5Origin()): the application
		// gave a frame with the main screen at (0, 0). A new window opens
		// where the application asks; Desktop::ShowWindow() moves one that
		// is on no screen to the main screen.
		frame = fDesktop->VirtualScreen().R5FromClient(frame);
// SPDX-SnippetEnd
		window = new (nothrow) ServerWindow(title, this, clientReplyPort,
			looperPort, token);
		STRACE(("\nServerApp %s: New Window %s (%g:%g, %g:%g)\n",
			Signature(), title, frame.left, frame.top,
			frame.right, frame.bottom));
	}

	free(title);

	// NOTE: the reply to the client is handled in ServerWindow::Run()
	if (window != NULL) {
		status = window->Init(frame, (window_look)look, (window_feel)feel,
			flags, workspaces);
		if (status == B_OK) {
			status = window->Run();
			if (status != B_OK) {
				syslog(LOG_ERR, "ServerApp::_CreateWindow() - failed to run "
					"the window thread\n");
			}
		}

		if (status != B_OK)
			delete window;
	}

	return status;
}


bool
ServerApp::_HasWindowUnderMouse()
{
	BAutolock locker(fWindowListLock);

	for (int32 i = fWindowList.CountItems(); i-- > 0;) {
		ServerWindow* serverWindow = fWindowList.ItemAt(i);

		if (fDesktop->ViewUnderMouse(serverWindow->Window()) != B_NULL_TOKEN)
			return true;
	}

	return false;
}


bool
ServerApp::_AddBitmap(ServerBitmap* bitmap)
{
	BAutolock _(fMapLocker);

	try {
		fBitmapMap.insert(std::make_pair(bitmap->Token(), BReference<ServerBitmap>(bitmap, false)));
	} catch (std::bad_alloc& exception) {
		return false;
	}

	bitmap->SetOwner(this);
	return true;
}


void
ServerApp::_DeleteBitmap(ServerBitmap* bitmap)
{
	ASSERT(fMapLocker.IsLocked());

	gBitmapManager->BitmapRemoved(bitmap);
	fBitmapMap.erase(bitmap->Token());
}


ServerBitmap*
ServerApp::_FindBitmap(int32 token) const
{
	ASSERT(fMapLocker.IsLocked());

	BitmapMap::const_iterator iterator = fBitmapMap.find(token);
	if (iterator == fBitmapMap.end())
		return NULL;

	return iterator->second;
}


ServerPicture*
ServerApp::_FindPicture(int32 token) const
{
	ASSERT(fMapLocker.IsLocked());

	PictureMap::const_iterator iterator = fPictureMap.find(token);
	if (iterator == fPictureMap.end())
		return NULL;

	return iterator->second;
}
