/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Part of libr5ui.so (docs/LIBR5.md, "Administrator lock"). Relicensed from
 * GPL-3.0-or-later to MIT by the rights holder in November 2026, so any
 * program, Device Manager included, can use it.
 *
 * Lock for machine settings. The program stays the signed-in person.
 * Sign in (Login, uid 0) checks an administrator password and applies the
 * change. A function or field that shipped does not change; add new ones at
 * the end.
 */
#ifndef R5_ADMIN_LOCK_H
#define R5_ADMIN_LOCK_H


#include <GroupView.h>
#include <List.h>
#include <Messenger.h>
#include <SupportDefs.h>


class BButton;
class BHandler;
class BMessage;
class BMessageFilter;
class BMessageRunner;
class BString;
class BStringView;


const uint32 kMsgAdminLockChanged = 'r5ac';
// To the window: someone clicked a part that waits for the lock
// (r5_admin_mark_locked()). The window opens the prompt, as its lock does.
const uint32 kMsgAdminLockPressed = 'r5kp';
// To the window: other parts wait for the lock than before, or other parts
// are shown (a tab). The window looks again with r5_admin_shows_locked().
const uint32 kMsgAdminLockedParts = 'r5kn';


bool r5_admin_change_allowed();
// administrator is the signed-in account. unlocked is that, or a grant
// that is still running. Both are false when Login cannot be asked.
status_t r5_admin_query(bool& administrator, bool& unlocked);
// Asks for an administrator name and password. On success, sends
// kMsgAdminLockChanged to target. The password is not logged.
void r5_admin_prompt_unlock(BMessenger target);
status_t r5_admin_unlock(const char* name, const char* password, BString& error);
status_t r5_admin_relock();
// Marks view as a part that would work if the lock were open, or takes that
// mark away. It does not gray the view: the caller does. Leave the mark off a
// view that is gray for another reason as well, or opening the lock would
// not help. A click on a marked view sends its window kMsgAdminLockPressed and
// nothing else. With clicks false the view keeps its clicks (a list that can
// still be folded) and calls r5_admin_press_locked() itself.
void r5_admin_mark_locked(BView* view, bool locked, bool clicks = true);
bool r5_admin_is_marked_locked(BView* view);
// True when view or a view in it is marked, and not hidden inside view.
bool r5_admin_shows_locked(BView* view);
void r5_admin_press_locked(BView* view);


// For a control that waits for the lock. usable: it would work with the lock
// open. Control is anything with SetEnabled(): a BControl, a BMenuField.
template<class Control> inline void
r5_admin_enable_locked(Control* control, bool usable, bool unlocked)
{
	control->SetEnabled(usable && unlocked);
	r5_admin_mark_locked(control, usable && !unlocked);
}


status_t r5_admin_set_clock(unsigned long seconds);
status_t r5_admin_set_timezone(int32 offset, const char* name);
status_t r5_admin_set_clock_gmt(bool gmt);
// Blocks or unblocks one packaged driver under /boot/system. Login checks
// the grant and refuses drivers the system needs to start.
status_t r5_admin_set_driver_blocked(const char* driver, bool blocked,
	BString& error);

// Driver settings: files in the kernel/drivers directory that the kernel
// reads (load_driver_settings()): /boot/system/settings/kernel/drivers since
// the home layout of 9 Dec 2026, settings of the computer that only root
// writes.
// DriverSettings.cpp.
// True when this program may write that directory itself.
bool r5_driver_settings_writable();
// The value after key on its line. B_NAME_NOT_FOUND without that line.
status_t r5_driver_settings_read(const char* fileName, const char* key,
	BString& value);
// Replaces the lines that start with one of keys by lines (each ending in a
// newline) and keeps the others. With replaceFile the file is only lines.
// Written to a temporary file and renamed.
status_t r5_driver_settings_write(const char* fileName,
	const char* const* keys, int32 keyCount, const char* lines,
	bool replaceFile);
// The same write through Login, which checks the grant and only accepts the
// files and keys it knows (the Media settings).
status_t r5_admin_set_driver_setting(const char* fileName,
	const char* const* keys, int32 keyCount, const char* lines,
	bool replaceFile, BString& error);


namespace BAppearanceKit {


class BAdminLockBar : public BGroupView {
public:
								BAdminLockBar();
	virtual						~BAdminLockBar();
	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MessageReceived(BMessage* message);

			bool				AcceptsInput(BHandler* target) const;
			// A view under here stays usable while the machine lock is on.
			// Used for the signed-in person's own account card.
			void				SetExempt(BView* view, bool exempt);

private:
			void				_Reload();
			void				_SyncControls();
			void				_Prune();
			void				_DisableTree(BView* view);
			bool				_IsExempt(BView* view) const;

			BStringView*		fLabel;
			BButton*			fButton;
			BMessageRunner*		fRunner;
			BMessageRunner*		fWatch;
			BMessageFilter*		fFilter;
			BList				fForced;
			BList				fExempt;
			bool				fAdmin;
			bool				fUnlocked;
			bool				fSyncing;

			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


// The name the system preferences have always used.
typedef BAppearanceKit::BAdminLockBar AdminLockBar;

// Shows the modal shut-down / restart warning listing other signed-in people
// and open app counts. When requireUnlock is true (e.g. from Login's Lock or
// Sign in screen), the proceed button stays disabled until an administrator
// unlocks via r5_admin_prompt_unlock(). On confirmation, sends a locally
// marked message (proceedWhat) to target.
void r5_show_shutdown_warning(bool reboot, const BMessage& sessions,
	BMessenger target, uint32 proceedWhat, bool requireUnlock = false);


#endif
