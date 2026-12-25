/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * Public Settings module API. Version 1.
 * Add a virtual method only at the end, then bump kSettingsApiVersion.
 * A module built for a different version is not loaded.
 */
#ifndef R5_SETTINGS_MODULE_H
#define R5_SETTINGS_MODULE_H


#include <Rect.h>
#include <SupportDefs.h>


class BMessage;
class BView;


static const int32 kSettingsApiVersion = 2;


class SettingsContext {
public:
	virtual						~SettingsContext() {}

	virtual	status_t			ReadSettings(const char* moduleId,
									BMessage& settings) = 0;
	virtual	status_t			WriteSettings(const char* moduleId,
									const BMessage& settings) = 0;
	virtual	bool				AdminChangeAllowed() const = 0;
	virtual	status_t			OpenPage(const char* moduleId) = 0;
	virtual	status_t			LaunchLegacy(const char* signature) = 0;
	virtual	void				NotifyChanged(const char* moduleId) = 0;
	virtual	void				Log(const char* message) = 0;
};


class SettingsModule {
public:
	virtual						~SettingsModule() {}

	virtual	int32				ApiVersion() const
									{ return kSettingsApiVersion; }
	virtual	const char*			Identifier() const = 0;
	virtual	const char*			Name() const = 0;
	virtual	const char*			Category() const = 0;
	virtual	const char*			Description() const = 0;
	virtual	const char*			Keywords() const { return ""; }
	virtual	bool				RequiresAdmin() const { return false; }
	virtual	bool				CanSave() const { return true; }

	// The window owns the returned view. The module must not delete it.
	virtual	BView*				CreateView(SettingsContext* context,
									BRect frame) = 0;

	virtual	status_t			LoadSettings(SettingsContext* context) = 0;
	virtual	status_t			SaveSettings(SettingsContext* context) = 0;
	virtual	status_t			RevertSettings(SettingsContext* context) = 0;
	virtual	bool				IsModified() const { return false; }

	// True when Defaults would change this page. The window applies it
	// immediately. A module without a factory setup returns false.
	virtual	bool				CanApplyDefaults() const { return false; }
	virtual	status_t			ApplyDefaults(SettingsContext* context)
									{ (void)context; return B_OK; }
};


// Added 24 Dec 2026 (Scale on Display). A second base class for a page that
// waits for the lock, RequiresAdmin(), except for a part that is the person's
// own. The window leaves that part and Defaults alone while the lock is
// closed, and Revert too when IsPersonalModified(). RevertSettings() and
// ApplyDefaults() then change the personal part only. The window finds it with
// dynamic_cast, so a page without it needs no new build.
class SettingsPersonalPart {
public:
	virtual						~SettingsPersonalPart() {}

	virtual	bool				IsPersonalControl(BView* view) const = 0;
	virtual	bool				IsPersonalModified() const = 0;
};


// Added 25 Dec 2026 (issue #5977). A second base class for a page that works
// out its sizes when CreateView() makes it. After a change of the font or the
// scale the window makes such a page again: it deletes the view and calls
// CreateView(), without LoadSettings(), so what the module read when the page
// was opened stays. The window finds the class with dynamic_cast, so a page
// without it needs no new build; it keeps the sizes it was made with.
class SettingsRemadePage {
public:
	virtual						~SettingsRemadePage() {}

	// False while the page is doing something the view belongs to, such as a
	// search or a sign-in. The window asks again later. It looks at open
	// windows, open menus and text that is being typed itself.
	virtual	bool				CanRemakePage(BView* page) const
									{ (void)page; return true; }

	// For what only the view knows, such as the values for Revert. The window
	// keeps the tab, "More" and the chosen row itself.
	virtual	void				SavePageState(BView* page,
									BMessage* state) const
									{ (void)page; (void)state; }
	virtual	void				RestorePageState(BView* page,
									const BMessage& state)
									{ (void)page; (void)state; }
};


#endif
