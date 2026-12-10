/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * R5OS account helper. Login stays uid 0 and applies passwd changes.
 */
#ifndef R5_ACCOUNT_ADMIN_H
#define R5_ACCOUNT_ADMIN_H


#include <OS.h>
#include <R5Admin.h>
#include <SupportDefs.h>

#include <pwd.h>


class BMessage;
class BString;


extern const char* kR5LoginSignature;
extern const char* kAdminGroupName;
extern const char* kGuestAccountName;
extern const char* kGuestHomePath;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The shared folder is next to the homes since 10 Dec 2026. Its old place
// is no link (no compatibility links in /boot/home); ensure_shared_folder()
// moves an old folder.
static const char* const kSharedFolderPath = R5_SHARED_FOLDER_PATH;
static const char* const kOldSharedFolderPath = "/boot/home/Shared";
// SPDX-SnippetEnd
static const uid_t kMinPersonUid = 1000;
static const uid_t kGuestUid = 1999;

const uint32 kMsgAdminAdd = 'r5aa';
const uint32 kMsgAdminDelete = 'r5ad';
const uint32 kMsgAdminSetDisabled = 'r5ax';
// The lock messages below have the same values in libr5ui's
// AdminLockProtocol.h. Change neither.
const uint32 kMsgAdminQuery = 'r5aq';
const uint32 kMsgAdminUnlock = 'r5au';
const uint32 kMsgAdminRelock = 'r5al';
const uint32 kMsgAdminSetClock = 'r5at';
const uint32 kMsgAdminSetTimezone = 'r5az';
const uint32 kMsgAdminSetClockGmt = 'r5ag';
const uint32 kMsgAdminGetProfile = 'r5ah';
const uint32 kMsgAdminSetProfile = 'r5af';
// Device Manager: block or unblock one packaged kernel driver. Fields
// "driver" (string, the driver file under /boot/system) and "blocked" (bool).
const uint32 kMsgAdminSetDriverBlocked = 'r5dv';
// Media, Virtual memory, Display: write a driver setting in
// /boot/system/settings/kernel/drivers. Fields "file" (string),
// "key" (strings, the lines replaced), "lines" (string) and "replace" (bool).
// Login only accepts the files and keys in DriverSettingsAdmin.cpp.
const uint32 kMsgAdminSetDriverSetting = 'r5ds';
// Users and Accounts in Settings. The accounts, one entry per account in
// the repeated fields "name", "real" and "home" (strings), "uid" (int32),
// "admin" and "disabled" (bools), plus "admins" (int32, the enabled
// administrators; only with every account). An administrator, or a team
// with a grant, gets every account; any other sender only its own.
const uint32 kMsgAdminListAccounts = 'r5ay';
// Make an account an administrator or a standard account. Fields "name"
// (string) and "admin" (bool). Needs an administrator. The last enabled
// administrator stays an administrator (every administrator is equal, home
// layout, 9 Dec 2026).
const uint32 kMsgAdminSetAccountType = 'r5ak';
// Guest sign-in switch (off by default, stored machine-wide by Login).
// kMsgAdminGetGuestEnabled replies with bool "enabled".
// kMsgAdminSetGuestEnabled takes bool "enabled" and requires an administrator.
const uint32 kMsgAdminGetGuestEnabled = 'r5ge';
const uint32 kMsgAdminSetGuestEnabled = 'r5gs';

// How long an administrator password keeps one preference app unlocked.
// Not used since the administrator prompt (2 Dec 2026): a grant lasts until
// its team ends.
static const int32 kAdminGrantSeconds = 5 * 60;
// The administrator prompt (2 Dec 2026), on Login's admin port only; the
// same values are in libr5admin's R5Admin.cpp (BAdminKit::BAdminRequest).
// kMsgAdminElevate: string "reason"; replies int32 "error" B_OK (already
// allowed), B_WOULD_BLOCK with int32 "ticket" (asked), or a refusal.
// kMsgAdminElevateStatus: int32 "ticket"; replies "error" B_WOULD_BLOCK
// while the person has not answered, then B_OK, B_CANCELED or
// B_TIMED_OUT. Only the team that asked gets the answer.
const uint32 kMsgAdminElevate = 'r5ev';
const uint32 kMsgAdminElevateStatus = 'r5es';
// Narrowed machine settings writes (#4786, 2 Dec 2026): on Login's admin port
// only. Fields: string "target" (allowlisted under /boot/system/settings/),
// raw "data" (bytes to write), optional bool "remove". Only uid 0 or a team
// with a Yes may write.
// Since 9 Dec 2026 also "kernel/drivers/<name>" for the driver settings
// files of the stick tools (r5-machine-file): radeon_hd,
// radeon_hd_display_core_once, kernel, mt7922wifi and cs35l41.
const uint32 kMsgAdminWriteMachineFile = 'r5mw';


bool is_listed_account(const struct passwd* pwd);
bool is_guest_account(const char* name);
bool is_guest_enabled();
bool is_admin_user(const struct passwd* pwd);
bool is_disabled_user(const char* name);
bool current_user_is_admin();
bool account_password_matches(const struct passwd* pwd, const char* plain);
// Accounts step 5: new sign-in hashes are Argon2id PHC strings made by the
// Security Kit (BPasswordHash); is_kit_password_hash() tells them apart from
// the older scrypt ("$s$") hashes that crypt() checks.
bool is_kit_password_hash(const char* hash);
status_t make_password_hash(const char* password, BString& outHash);
// Accounts step 5: the R5 image is the live medium ("Try R5",
// r5_is_live_medium() in <R5Admin.h>); an installed R5 is not. On an
// installed R5 an account without a password sets one before its first
// desktop (needs_first_password(), set_first_password()).
bool is_safe_mode();
bool account_has_no_password(const struct passwd* pwd);
bool needs_first_password(const char* login);
status_t set_first_password(const char* login, const char* realName,
	const char* password, BString& error);
status_t safe_mode_reset_admin_password(const char* login,
	const char* newPassword, BString& error);
int32 admin_count();

status_t migrate_admin_off_root();
// Home layout (owner, 9 Dec 2026): after migrate_admin_off_root(), true
// while the files of the administrator whose home is still /boot/home have
// to move to /boot/home/users/<name> ("name", "uid", "gid"), also when an
// earlier move was cut off. move_first_home() moves them, safe to repeat
// after a power loss. Not on Login's message loop; "progress" is called on
// the moving thread with the number of entries done.
typedef void (*home_walk_progress)(int64 count, void* cookie);
bool home_layout_move_needed(BString& name, uid_t& uid, gid_t& gid);
status_t move_first_home(const char* name, uid_t uid, gid_t gid,
	home_walk_progress progress, void* cookie);
status_t ensure_shared_folder();
status_t ensure_guest_account(BString& error);
status_t wipe_guest_home();
// True while a team of the guest account runs (a guest session).
bool guest_session_active();
status_t write_desktop_session(const char* login);
status_t clear_desktop_session();
status_t signed_in_name(BString& name);
// Fast user switching: per-person session records (root-owned
// /boot/system/settings/r5-desktop-sessions).
status_t add_signed_in_session(const char* login);
status_t set_active_session(const char* login);
status_t remove_signed_in_session(const char* login);
bool is_user_signed_in(const char* login);
int32 list_signed_in_sessions(class BStringList& names);
int32 count_listed_accounts();
void clear_admin_grants();
void refresh_machine_settings_access();
status_t handle_admin_message(BMessage* request, BMessage& reply);
// True when the sender is an administrator or holds a running grant.
bool admin_sender_may_change(BMessage* request);
// The sender of the request being handled, as the kernel named it
// (libr5admin.so, Login's admin port). Only while it is set do the
// requests that change something pass; a request on Login's normal
// messenger has a reply address its sender chose, which proves nothing.
void set_admin_sender(bool verified, uid_t uid, team_id team);
// The administrator prompt (2 Dec 2026). The administrator check of the
// lock: listed, in group admin, not disabled, the password matches. The
// error text is for the person.
status_t admin_check_password(const char* name, const char* password,
	BString& error);
// A Yes for "team" until it ends; also writes the grant file.
void admin_grant_team(team_id team);
bool admin_team_has_grant(team_id team);
// Drops the grants of teams that ended (Login calls it now and then).
void admin_forget_ended_grants();


#endif
