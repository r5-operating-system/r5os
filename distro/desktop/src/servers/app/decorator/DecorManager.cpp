/*
 * Copyright (c) 2001-2020 Haiku, Inc. All right reserved.
 * Distributed under the terms of the MIT license.
 *
 * Author:
 *		DarkWyrm <bpmagic@columbus.rr.com>
 *		Clemens Zeidler <haiku@clemens-zeidler.de>
 *		Joseph Groover <looncraz@satx.rr.com>
 *		John Scipione <jscipione@gmail.com>
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#include "DecorManager.h"

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>
#include <Rect.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Autolock.h>
#include <R5Admin.h>

#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
// SPDX-SnippetEnd
#include <syslog.h>

#include "AppServer.h"
#include "Desktop.h"
#include "DesktopSettings.h"
#include "ServerConfig.h"
#include "SATDecorator.h"
#include "Window.h"

typedef float get_version(void);
typedef DecorAddOn* create_decor_addon(image_id id, const char* name);

// Globals
DecorManager gDecorManager;


DecorAddOn::DecorAddOn(image_id id, const char* name)
	:
	fImageID(id),
 	fName(name)
{
}


DecorAddOn::~DecorAddOn()
{
}


status_t
DecorAddOn::InitCheck() const
{
	return B_OK;
}


Decorator*
DecorAddOn::AllocateDecorator(Desktop* desktop, DrawingEngine* engine,
	BRect rect, const char* title, window_look look, uint32 flags)
{
	if (!desktop->LockSingleWindow())
		return NULL;

	DesktopSettings settings(desktop);
	Decorator* decorator;
	decorator = _AllocateDecorator(settings, rect, desktop);
	desktop->UnlockSingleWindow();
	if (!decorator)
		return NULL;

	decorator->UpdateColors(settings);

	if (decorator->AddTab(settings, title, look, flags) == NULL) {
		delete decorator;
		return NULL;
	}

	decorator->SetDrawingEngine(engine);
	return decorator;
}


WindowBehaviour*
DecorAddOn::AllocateWindowBehaviour(Window* window)
{
	return new (std::nothrow)SATWindowBehaviour(window,
		window->Desktop()->GetStackAndTile());
}


const DesktopListenerList&
DecorAddOn::GetDesktopListeners()
{
	return fDesktopListeners;
}


Decorator*
DecorAddOn::_AllocateDecorator(DesktopSettings& settings, BRect rect,
	Desktop* desktop)
{
	return new (std::nothrow)SATDecorator(settings, rect, desktop);
}


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Audit R1 (docs/reviews/AUDIT-ROOT-SERVICES-2026-12.md): app_server runs as
// uid 0, so a decorator add-on runs as root. Only a decorator in the system
// decorator folders is loaded (r5_add_on_path_is_trusted(); the
// runtime_loader refuses any other add-on of a uid 0 team too). Each desktop,
// that is each person, has its own decorator, kept in that person's own
// config/settings/system/app_server/decorator_settings. A desktop of uid 0
// (Sign in) always has the system decorator. One add-on image is shared by
// every desktop that chose it, and unloaded when the last one leaves it.


struct DecorManager::LoadedDecor {
	BString		path;
	DecorAddOn*	decor;
	int32		references;
};


struct DecorManager::DesktopDecor {
	Desktop*	desktop;
	DecorAddOn*	decor;
	BString		path;
};


static const char* kSettingsDir = "config/settings/system/app_server";
static const char* kSettingsFile = "decorator_settings";
static const off_t kMaxSettingsSize = 4096;


DecorManager::DecorManager()
	:
	fLock("decor manager"),
	fDefaultDecor(-1, "Default"),
	fSystemDecor(&fDefaultDecor),
	fSystemDecorPath("Default"),
	fLoaded(4),
	fDesktops(4),
	fPreviewDecor(NULL),
	fPreviewWindow(NULL)
{
	// The R5 window frame is the system default. Without it, Haiku's
	// built-in one stays. DecorInfoUtility::DefaultDecorator() names the same
	// add-on.
	BPath path;
	if (find_directory(B_SYSTEM_ADDONS_DIRECTORY, &path) != B_OK
		|| path.Append("decorators/R5Decorator") != B_OK) {
		return;
	}

	status_t error = B_OK;
	DecorAddOn* decor = _Acquire(path.Path(), error);
	if (decor == NULL) {
		syslog(LOG_WARNING, "app_server: decorator r5 not loaded: %s\n",
			strerror(error));
		return;
	}
	fSystemDecor = decor;
	fSystemDecorPath = path.Path();
}


DecorManager::~DecorManager()
{
}


Decorator*
DecorManager::AllocateDecorator(Window* window)
{
	// Create a new instance of the desktop's decorator.
	// Ownership is that of the caller

	DecorAddOn* decor = NULL;
	{
		BAutolock _(fLock);
		// Are we previewing a specific decorator?
		if (window == fPreviewWindow) {
			if (fPreviewDecor != NULL)
				decor = fPreviewDecor;
			else
				fPreviewWindow = NULL;
		}
		if (decor == NULL)
			decor = _DecorFor(window->Desktop());
	}

	return decor->AllocateDecorator(window->Desktop(),
		window->GetDrawingEngine(), window->Frame(), window->Title(),
		window->Look(), window->Flags());
}


WindowBehaviour*
DecorManager::AllocateWindowBehaviour(Window* window)
{
	DecorAddOn* decor;
	{
		BAutolock _(fLock);
		decor = _DecorFor(window->Desktop());
	}
	return decor->AllocateWindowBehaviour(window);
}


void
DecorManager::CleanupForWindow(Window* window)
{
	// Given window is being deleted, do any cleanup needed
	BAutolock _(fLock);
	if (fPreviewWindow == window && window != NULL){
		fPreviewWindow = NULL;

		if (fPreviewDecor != NULL)
			unload_add_on(fPreviewDecor->ImageID());

		fPreviewDecor = NULL;
	}
}


status_t
DecorManager::PreviewDecorator(BString path, Window* window)
{
	if (fPreviewWindow != NULL && fPreviewWindow != window){
		// Reset other window to current decorator - only one can preview
		Window* oldPreviewWindow = fPreviewWindow;
		fPreviewWindow = NULL;
		oldPreviewWindow->ReloadDecor();
	}

	if (window == NULL)
		return B_BAD_VALUE;

	// We have to jump some hoops because the window must be able to
	// delete its decorator before we unload the add-on
	status_t error = B_OK;
	DecorAddOn* decorPtr = _LoadDecor(path, error);
	if (decorPtr == NULL)
		return error == B_OK ? B_ERROR : error;

	BRegion border;
	window->GetBorderRegion(&border);

	DecorAddOn* oldDecor;
	{
		BAutolock _(fLock);
		oldDecor = fPreviewDecor;
		fPreviewDecor = decorPtr;
		fPreviewWindow = window;
	}
	// After this call, the window has deleted its decorator.
	window->ReloadDecor();

	BRegion newBorder;
	window->GetBorderRegion(&newBorder);

	border.Include(&newBorder);
	window->Desktop()->RebuildAndRedrawAfterWindowChange(window, border);

	if (oldDecor != NULL && oldDecor != &fDefaultDecor)
		unload_add_on(oldDecor->ImageID());

	return B_OK;
}


const DesktopListenerList&
DecorManager::GetDesktopListeners(Desktop* desktop)
{
	DecorAddOn* decor;
	{
		BAutolock _(fLock);
		decor = _DecorFor(desktop);
	}
	return decor->GetDesktopListeners();
}


BString
DecorManager::GetCurrentDecorator(Desktop* desktop)
{
	BAutolock _(fLock);
	DesktopDecor* entry = _EntryFor(desktop);
	return entry != NULL ? entry->path : fSystemDecorPath;
}


status_t
DecorManager::SetDecorator(BString path, Desktop* desktop)
{
	if (desktop == NULL)
		return B_BAD_VALUE;

	status_t error = B_OK;
	DecorAddOn* newDecor;
	DecorAddOn* oldDecor;
	BString oldPath;
	{
		BAutolock _(fLock);
		DesktopDecor* entry = _EntryFor(desktop);
		if (entry == NULL)
			return B_NO_MEMORY;

		newDecor = _Acquire(path, error);
		if (newDecor == NULL)
			return error == B_OK ? B_ERROR : error;

		oldDecor = entry->decor;
		oldPath = entry->path;
		entry->decor = newDecor;
		entry->path = path;
	}

	if (desktop->ReloadDecor(oldDecor)) {
		// now safe to unload all old decorator data
		BAutolock _(fLock);
		_Release(oldDecor);
		_SaveSettingsToDisk(desktop, path);
		return B_OK;
	}

	// As before: some windows may already use the new decorator, so it stays
	// loaded; the desktop keeps the old one.
	syslog(LOG_WARNING,
		"app_server:DecorManager:SetDecorator:\"%s\" *partly* failed\n",
		path.String());

	BAutolock _(fLock);
	DesktopDecor* entry = _EntryFor(desktop);
	if (entry != NULL) {
		entry->decor = oldDecor;
		entry->path = oldPath;
	}
	return B_ERROR;
}


void
DecorManager::ForgetDesktop(Desktop* desktop)
{
	BAutolock _(fLock);
	for (int32 i = 0; i < fDesktops.CountItems(); i++) {
		DesktopDecor* entry = fDesktops.ItemAt(i);
		if (entry->desktop != desktop)
			continue;
		_Release(entry->decor);
		fDesktops.RemoveItemAt(i);
		delete entry;
		return;
	}
}


DecorAddOn*
DecorManager::_LoadDecor(BString _path, status_t& error )
{
	if (_path == "Default") {
		error = B_OK;
		return &fDefaultDecor;
	}

	// The name itself is checked, not the target of a link.
	if (!r5_add_on_path_is_trusted(_path.String())) {
		syslog(LOG_WARNING, "app_server: decorator %s refused: only a "
			"decorator in the system folders can be used\n", _path.String());
		error = B_NOT_ALLOWED;
		return NULL;
	}

	BEntry entry(_path.String(), true);
	if (!entry.Exists()) {
		error = B_ENTRY_NOT_FOUND;
		return NULL;
	}

	BPath path(&entry);
	image_id image = load_add_on(path.Path());
	if (image < 0) {
		error = B_BAD_IMAGE_ID;
		return NULL;
	}

	// An add-on built against another Decorator layout would crash
	// app_server, so only the current ABI version is loaded.
	int32* abiVersion = NULL;
	if (get_image_symbol(image, R5_DECORATOR_ABI_SYMBOL, B_SYMBOL_TYPE_DATA,
			(void**)&abiVersion) != B_OK) {
		abiVersion = NULL;
	}
	int32 version = abiVersion != NULL ? *abiVersion : 0;
	if (version != R5_DECORATOR_ABI_VERSION) {
		syslog(LOG_WARNING, "app_server: decorator %s refused: abi %" B_PRId32
			", need %d\n", path.Leaf(), version, R5_DECORATOR_ABI_VERSION);
		unload_add_on(image);
		error = B_MISMATCHED_VALUES;
		return NULL;
	}

	create_decor_addon*	createFunc;
	if (get_image_symbol(image, "instantiate_decor_addon", B_SYMBOL_TYPE_TEXT,
			(void**)&createFunc) != B_OK) {
		unload_add_on(image);
		error = B_MISSING_SYMBOL;
		return NULL;
	}

	char name[B_FILE_NAME_LENGTH];
	entry.GetName(name);
	DecorAddOn* newDecor = createFunc(image, name);
	if (newDecor == NULL || newDecor->InitCheck() != B_OK) {
		unload_add_on(image);
		error = B_ERROR;
		return NULL;
	}

	return newDecor;
}


//!	Called with fLock held. Shares one image between desktops.
DecorAddOn*
DecorManager::_Acquire(const BString& path, status_t& error)
{
	error = B_OK;
	if (path == "Default")
		return &fDefaultDecor;

	for (int32 i = 0; i < fLoaded.CountItems(); i++) {
		LoadedDecor* loaded = fLoaded.ItemAt(i);
		if (loaded->path == path) {
			loaded->references++;
			return loaded->decor;
		}
	}

	DecorAddOn* decor = _LoadDecor(path, error);
	if (decor == NULL)
		return NULL;
	if (decor == &fDefaultDecor)
		return decor;

	LoadedDecor* loaded = new(std::nothrow) LoadedDecor;
	if (loaded == NULL || !fLoaded.AddItem(loaded)) {
		delete loaded;
		unload_add_on(decor->ImageID());
		error = B_NO_MEMORY;
		return NULL;
	}
	loaded->path = path;
	loaded->decor = decor;
	loaded->references = 1;
	return decor;
}


//!	Called with fLock held.
void
DecorManager::_Release(DecorAddOn* decor)
{
	if (decor == NULL || decor == &fDefaultDecor)
		return;

	for (int32 i = 0; i < fLoaded.CountItems(); i++) {
		LoadedDecor* loaded = fLoaded.ItemAt(i);
		if (loaded->decor != decor)
			continue;
		if (--loaded->references > 0)
			return;
		// As in Haiku, the DecorAddOn object lives in the image and is not
		// deleted; the image goes.
		unload_add_on(decor->ImageID());
		fLoaded.RemoveItemAt(i);
		delete loaded;
		return;
	}
}


//!	Called with fLock held. Makes the entry on first use.
DecorManager::DesktopDecor*
DecorManager::_EntryFor(Desktop* desktop)
{
	if (desktop == NULL)
		return NULL;

	for (int32 i = 0; i < fDesktops.CountItems(); i++) {
		DesktopDecor* entry = fDesktops.ItemAt(i);
		if (entry->desktop == desktop)
			return entry;
	}

	DesktopDecor* entry = new(std::nothrow) DesktopDecor;
	if (entry == NULL || !fDesktops.AddItem(entry)) {
		delete entry;
		return NULL;
	}
	entry->desktop = desktop;
	entry->decor = NULL;

	BString path;
	status_t error = B_OK;
	if (_LoadSettingsFromDisk(desktop, path))
		entry->decor = _Acquire(path, error);
	if (entry->decor != NULL) {
		entry->path = path;
	} else {
		if (path.Length() > 0) {
			syslog(LOG_WARNING, "app_server: decorator %s of uid %" B_PRId32
				" not used: %s\n", path.String(), (int32)desktop->UserID(),
				strerror(error));
		}
		entry->decor = _Acquire(fSystemDecorPath, error);
		if (entry->decor == NULL)
			entry->decor = &fDefaultDecor;
		entry->path = entry->decor == &fDefaultDecor
			? BString("Default") : fSystemDecorPath;
	}
	return entry;
}


//!	Called with fLock held.
DecorAddOn*
DecorManager::_DecorFor(Desktop* desktop)
{
	DesktopDecor* entry = _EntryFor(desktop);
	if (entry != NULL)
		return entry->decor;
	return fSystemDecor;
}


/*!	The person's own settings file. A desktop of uid 0 has none: its
	B_USER_SETTINGS_DIRECTORY is the administrator's home.
*/
bool
DecorManager::_SettingsPath(Desktop* desktop, BPath& path)
{
	if (desktop == NULL || desktop->UserID() == 0)
		return false;

	struct passwd pwd;
	struct passwd* result = NULL;
	char buffer[1024];
	if (getpwuid_r(desktop->UserID(), &pwd, buffer, sizeof(buffer), &result)
			!= 0 || result == NULL || pwd.pw_dir == NULL
		|| pwd.pw_dir[0] != '/') {
		return false;
	}

	return path.SetTo(pwd.pw_dir, kSettingsDir) == B_OK
		&& path.Append(kSettingsFile) == B_OK;
}


/*!	The file is in a folder the person owns: it is opened without following
	a link and without blocking, and only a small regular file is read.
*/
bool
DecorManager::_LoadSettingsFromDisk(Desktop* desktop, BString& decorPath)
{
	BPath path;
	if (!_SettingsPath(desktop, path))
		return false;

	int fd = open(path.Path(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
	if (fd < 0)
		return false;

	struct stat st;
	char data[kMaxSettingsSize];
	ssize_t length = -1;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)
		&& (st.st_uid == desktop->UserID() || st.st_uid == 0)
		&& st.st_size <= kMaxSettingsSize) {
		length = read(fd, data, sizeof(data));
	}
	close(fd);
	if (length <= 0)
		return false;

	BMessage settings;
	if (settings.Unflatten(data, length) != B_OK
		|| settings.FindString("decorator", &decorPath) != B_OK) {
		return false;
	}
	return true;
}


/*!	Written as that person, through r5_admin_replace_file(), which never
	follows a link at the temporary name.
*/
bool
DecorManager::_SaveSettingsToDisk(Desktop* desktop, const BString& decorPath)
{
	BPath path;
	if (!_SettingsPath(desktop, path))
		return false;

	struct passwd pwd;
	struct passwd* result = NULL;
	char buffer[1024];
	if (getpwuid_r(desktop->UserID(), &pwd, buffer, sizeof(buffer), &result)
			!= 0 || result == NULL) {
		return false;
	}

	BMessage settings;
	if (settings.AddString("decorator", decorPath.String()) != B_OK)
		return false;

	ssize_t size = settings.FlattenedSize();
	if (size <= 0 || size > kMaxSettingsSize)
		return false;
	char data[kMaxSettingsSize];
	if (settings.Flatten(data, size) != B_OK)
		return false;

	status_t status = r5_admin_replace_file(path.Path(), data, size, 0644,
		pwd.pw_uid, pwd.pw_gid);
	if (status != B_OK) {
		syslog(LOG_WARNING, "app_server: decorator choice not saved: %s\n",
			strerror(status));
		return false;
	}
	return true;
}
// SPDX-SnippetEnd
