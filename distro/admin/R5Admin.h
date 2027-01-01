/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5admin.so: requests that change the machine, with a sender the
 * kernel names (docs/LIBR5.md, "Admin requests").
 *
 * A BMessage's ReturnAddress() is the reply messenger the sender chose, so
 * its team proves nothing: any program could name the team of Login or of
 * another uid 0 process there. A service that decides by the sender (an
 * administrator, uid 0, a team with a grant) reads such requests from its
 * own port instead. The kernel gives the uid, group and team of every
 * message on a port, and nobody can change those. The service reads the
 * message and its sender in one step (_kern_r5_read_port_with_info_etc()),
 * and only the team that owns or made a port, or uid 0, may read it
 * (docs/KERNEL.md, "Ports").
 *
 * Service: r5_admin_port_start() once; answer R5_ADMIN_PORT_REQUEST on the
 * normal looper with r5_admin_port_reply(); decide in the handler by the
 * r5_admin_sender it gets. Client: r5_admin_send() instead of
 * BMessenger::SendMessage().
 *
 * A function that shipped does not change. New ones go at the end.
 */
#ifndef R5_ADMIN_H
#define R5_ADMIN_H


#include <Message.h>
#include <Messenger.h>
#include <OS.h>

#include <sys/types.h>


class BAlert;
class BMallocIO;
class BString;
class BStringList;


// Sent to a service's normal messenger: the answer has int32 "port", the
// service's admin port.
const uint32 R5_ADMIN_PORT_REQUEST = 'r5AP';


// Who sent a request, as the kernel saw it.
struct r5_admin_sender {
	uid_t		uid;
	gid_t		gid;
	team_id		team;
};


// Called on the port's own thread, one request at a time. The handler
// locks what it touches (for most services: be_app). "reply" goes back to
// the sender when it waits for one.
typedef void (*r5_admin_handler)(BMessage* request,
	const r5_admin_sender& sender, BMessage* reply, void* cookie);


// Service side. Creates the port and its reading thread.
status_t	r5_admin_port_start(const char* name, r5_admin_handler handler,
				void* cookie, port_id* _port);
// Deletes the port and waits for its thread.
void		r5_admin_port_stop(port_id port);
// In the service's MessageReceived(): true when the message was
// R5_ADMIN_PORT_REQUEST, which it then answered with "port".
bool		r5_admin_port_reply(BMessage* message, port_id port);

// Client side. Asks "service" for its admin port, checks that the port
// belongs to that service's team, sends "request" there and waits up to
// "timeout" for the reply. Since 8 Dec 2026 a caller that is not uid 0 gets
// B_NOT_ALLOWED when the service's team is not uid 0 (installer audit M2):
// every admin service runs as root, so a program that took a service's
// signature cannot receive a request. Root may address any team.
status_t	r5_admin_send(const BMessenger& service, BMessage* request,
				BMessage* reply, bigtime_t timeout = 5000000);

// Service side, added 22 Nov 2026 for the power service: true when the
// sender may change a machine-wide setting: uid 0, a member of group
// "admin", or a team Login gave a grant (the administrator lock opened by a
// standard account, /boot/system/settings/r5-machine-unlock). The same rule
// as bluetooth_server's radio switch and Login's own check.
bool		r5_admin_sender_allowed(const r5_admin_sender& sender);

// Added 24 Nov 2026 for Deskbar: true when "uid" is the guest account that
// R5 made itself: login name "guest", home /boot/home/users/guest, and the
// uid recorded in /boot/system/settings/r5-guest-uid (owned by uid 0, not
// writable by group or others). An older account that is only called
// "guest" is not the guest. The same rule as Login's wipe and lock.
bool		r5_admin_is_system_guest(uid_t uid);

// Added 25 Nov 2026 (issue #4639 and the review after it). Marks a message
// as made in this team: it gets a field with a random token that only this
// team knows (128 bits from /dev/urandom, made once per team). Use it for a
// message that one part of a service posts to another part of the same
// service (a button of its own window, a BMessageRunner it made), where
// !IsSourceRemote() used to be the check: the reply address is whatever the
// sender chose, also this team's own messenger. B_OK, or the error of
// reading /dev/urandom (then r5_admin_is_local() is false for every
// message).
status_t	r5_admin_mark_local(BMessage* message);
// True only when "message" carries this team's token
// (r5_admin_mark_local()). A message from another team never does.
bool		r5_admin_is_local(const BMessage* message);

// Added 25 Nov 2026 (issue #4643), for a uid 0 program that changes files
// in a person's home. Opens "relative" under the directory "base" one part
// at a time, never following a symbolic link (also not the last part of
// "base"): a link fails with B_LINK_LIMIT (ELOOP). With "createMode" not 0,
// missing directories on the way are made with that mode, and so is the
// last part when "flags" has O_DIRECTORY. "flags" is passed to the last
// open (O_DIRECTORY, O_RDONLY, O_WRONLY | O_CREAT | O_EXCL, ...);
// O_NOFOLLOW, O_NONBLOCK and O_CLOEXEC are always added. A NULL or empty
// "relative" opens "base". Returns the file descriptor, or -1 with errno
// set.
int			r5_admin_open_nofollow(const char* base, const char* relative,
				int flags, mode_t createMode = 0, mode_t fileMode = 0600);
// Sets the owner and the mode of the open "fd" (fchown(), fchmod()), so
// the change cannot follow a link. A regular file with more than one hard
// link is refused (B_NOT_ALLOWED), so a link to a system file is never
// handed over. uid (uid_t)-1 keeps the owner; mode (mode_t)-1 keeps the
// mode.
status_t	r5_admin_set_owner(int fd, uid_t uid, gid_t gid, mode_t mode);


// Added 2 Dec 2026 (the administrator prompt): true when the sender may
// change the machine now: uid 0, or a team the person at the screen said
// Yes for (BAdminKit::BAdminRequest), or a team the administrator lock was
// opened for. Being in group "admin" is not enough on its own: an
// administrator's program asks first, as on other systems. Services that
// change the machine use this; r5_admin_sender_allowed() keeps its old
// meaning.
bool		r5_admin_sender_elevated(const r5_admin_sender& sender);


class BInvoker;
class BMessageFilter;


// Added 2 Dec 2026 (#4786): verifies a user's password against /etc/passwd
// and /etc/shadow (Argon2id via Security Kit, or legacy scrypt/DES via
// crypt() with constant-time compare). An empty password is accepted only on
// the live medium (/boot/system/settings/r5-live-medium, root-owned) when no
// password is set. Locked accounts ('!' or '*') are refused. Sleeps one
// second on failure. Never logs the password.
bool		r5_admin_verify_password(const char* userName,
				const char* password);

// Added 2 Dec 2026 (#4786): returns a BMessageFilter that accepts only real
// hardware mouse clicks and Enter/Space key presses on the focused view, and
// refuses scripting messages (HasSpecifiers()). Used by Login's administrator
// prompt and keystore_server's access window. Caller owns the filter.
BMessageFilter*	r5_admin_new_input_filter();


namespace BAdminKit {


// Added 2 Dec 2026. Asks the person at the screen whether this program may
// change the computer. Sign in (Login) shows the question on its own
// screen, over a dimmed picture of the desktop: an administrator answers
// Yes or No, a standard account picks an administrator and types that
// password. A Yes lasts until this program quits, or until the screen is
// locked, the person switches or logs out. "reason" is one short sentence
// in the program's words, shown under "Wants to:".
class BAdminRequest {
public:
								BAdminRequest(const char* reason = NULL);
								~BAdminRequest();

			// Waits for the answer; call it from a thread of its own, never
			// from a window's thread. B_OK for Yes (also at once for uid 0
			// and for a program that already has a Yes), B_CANCELED for No,
			// B_NOT_ALLOWED when this program may not ask (it is not on the
			// screen that is shown, the guest, a locked screen),
			// B_TIMED_OUT when "timeout" ran out (Sign in itself counts two
			// minutes without an answer as No).
			status_t			Go(bigtime_t timeout = B_INFINITE_TIMEOUT);
			// Asks in a thread of its own and returns at once. When the
			// answer is there, "invoker" gets its message with int32
			// "status" (as above) added, and is deleted. B_OK when the
			// thread started.
			status_t			Go(BInvoker* invoker);

			const char*			Reason() const;

private:
								BAdminRequest(const BAdminRequest&);
			BAdminRequest&		operator=(const BAdminRequest&);

			char*				fReason;
			uint32				_reserved[4];
};


}	// namespace BAdminKit


// Added 7 Dec 2026 (reuse audit W49). Who is signed in, as Sign in (Login)
// records it. Both files are read only when they are regular files owned by
// uid 0 that group and others cannot write; they are opened without
// following a link. Neither call asks the registrar (no getpwnam()), so the
// registrar itself may use them.
//
// The login name of the person whose desktop is shown
// (/boot/system/settings/r5-desktop-session). B_OK with "login";
// B_ENTRY_NOT_FOUND when nobody is shown; B_NOT_ALLOWED when the file is
// not safe to trust. "login" is empty on any error.
status_t	r5_admin_active_session(BString& login);
// Everyone who is signed in, shown or hidden
// (/boot/system/settings/r5-desktop-sessions), one login name per string,
// in the order of the file, without empty lines or repeats. Returns the
// count; 0 when nobody is signed in or the file is not safe to trust.
int32		r5_admin_signed_in_sessions(BStringList& logins);

// Added 7 Dec 2026 (reuse audit W49). Replaces the file at the absolute
// "path" with "size" bytes of "data" in one step: a new file "path" +
// ".tmp" is made beside it (a leftover is removed first; it is opened with
// O_CREAT | O_EXCL | O_NOFOLLOW, so a link there is never followed),
// written, given "mode", the owner "uid":"gid" (uid (uid_t)-1 keeps the
// caller's) and, when "mimeType" is not NULL, that BEOS:TYPE; then fsync()
// and rename() onto "path". On any error the temporary file is removed and
// "path" is left as it was. "data" may be NULL only when "size" is 0.
// libr5ui's r5_replace_file() is built on it. A disk that cannot store the
// type (FAT, exFAT, NTFS, ext2) gets the file without it. One that cannot
// store "mode" (NTFS) gets the file only when "uid" is (uid_t)-1 and "mode"
// lets everyone read it; a private file is refused there.
status_t	r5_admin_replace_file(const char* path, const void* data,
				size_t size, mode_t mode, uid_t uid = (uid_t)-1,
				gid_t gid = (gid_t)-1, const char* mimeType = NULL);

// Added 7 Dec 2026 (reuse audit W49). True when "login" is listed as a
// member of group "admin" (getgrnam_r(), safe from any thread). Being in
// the group is not the same as being allowed to change the machine now:
// see r5_admin_sender_elevated().
bool		r5_admin_in_admin_group(const char* login);

// Added 7 Dec 2026 (the R5 installer). The rule for the login name of a
// person, the same in Settings, Sign in, sudo_server and the installer: 1 to
// 31 characters, small letters, digits, "_" and "-", starting with a small
// letter or "_". The system logins root, sshd, ftp and nobody, guest, shared,
// the group name admin and the image's administrator user are refused;
// since 9 Dec 2026 also the image's group names users, wheel and party
// (installer security audit L5). It does not look whether the name is
// taken.
bool		r5_admin_valid_login_name(const char* name);

// Added 7 Dec 2026. A login name made from a real name: the first word,
// small ASCII letters and digits only, at most 24 characters ("Ada Lovelace"
// gives "ada"). It does not look whether the name is taken. B_OK with the
// name in "name"; B_BAD_VALUE when the real name gives no letter or "size"
// is 0, with "name" empty.
status_t	r5_admin_suggest_login_name(const char* realName, char* name,
				size_t size);

// Added 7 Dec 2026. The rule for a real name ("Your name"), the same in
// Settings, Users and Accounts, sudo_server and the installer: at most 80
// bytes, no colon, no new line and no carriage return, because the name
// is a field of the passwd file. An empty name is valid (it is optional in
// Settings; the installer asks for one itself). NULL is not.
bool		r5_admin_valid_real_name(const char* realName);

// Added 7 Dec 2026 (the R5 installer). The same rule as
// r5_admin_valid_login_name(), with the reason: B_OK for a valid name,
// B_NAME_IN_USE for a name kept for the system (root, sshd, ftp, nobody,
// guest, shared, admin, user, and since 9 Dec 2026 users, wheel, party;
// since 10 Dec 2026 "shared" in any capitalisation, the name of the
// shared folder in R5_ACCOUNT_HOMES_PATH), B_BAD_VALUE for a name that
// breaks the format, and for NULL. It does not look whether the name is taken.
// r5_admin_valid_login_name() is true exactly when this gives B_OK.
status_t	r5_admin_check_login_name(const char* name);


// Added 7 Dec 2026 (the installer, docs/design/INSTALLER.md step 3). The
// firmware's start menu on a UEFI computer. Both calls go to sudo_server,
// which carries them out only for uid 0 (the installer); anyone else gets
// B_NOT_ALLOWED, also a program with a Yes from the administrator prompt
// (since 8 Dec 2026, installer audit M1). Only Boot####, BootOrder and BootNext of the global GUID
// are written, never a Secure Boot variable. On any error every variable
// is as it was. B_NOT_SUPPORTED when the firmware's variables cannot be
// written after the start (a BIOS start, safe mode).
//
// Adds the entry "R5 Operating System" that starts "loaderPath" (NULL for
// \EFI\BOOT\BOOTX64.EFI) on the EFI system partition "partitionPath" (its
// device, /dev/disk/.../N, as BPartition::GetPath() gives it) and puts it
// first in BootOrder. Every other entry stays, in its order, Windows'
// included. An entry that already starts that file on that partition is
// used again instead of adding a second one. "_number" gets the entry's
// number, for r5_efi_set_boot_next(). B_BAD_TYPE when the partition is not
// an EFI system partition of a GPT or MBR disk. B_NOT_SUPPORTED also on a
// hybrid ISO (the R5 USB stick): the firmware sees only its CD view there,
// so an entry could not start it.
status_t	r5_efi_add_boot_entry(const char* partitionPath,
				const char* loaderPath, uint16* _number);
// Starts entry "number" once at the next start (BootNext); the firmware
// forgets it after that start. B_ENTRY_NOT_FOUND when there is no such
// entry.
status_t	r5_efi_set_boot_next(uint16 number);

// Added 8 Dec 2026. True when this system runs from the R5 installation
// medium ("Try R5"): /boot/system/settings/r5-live-medium is a regular file
// (not a link) owned by root and not writable by group or others. The image
// writes it; the installer does not copy it, so an installed R5 never has
// it. Used by the administrator check, Sign in, the welcome screen and the
// installer.
bool		r5_is_live_medium();


// Added 8 Dec 2026 (installer security audit C1). Gives the "seat"
// devices to the person whose desktop is shown (r5_admin_active_session()),
// that account's uid and gid, mode 0600; with nobody shown, back to root.
// Like logind's uaccess on Linux. The seat devices are /dev/graphics,
// /dev/joystick and /dev/ports (devfs keeps that owner for one published
// later, through the generic syscall in <r5_devfs_defs.h>), and every CD,
// DVD and Blu-ray drive (/dev/disk/.../raw whose B_GET_GEOMETRY device_type
// is B_CD), so that person's programs can read a disc (a DVD in
// MediaPlayer), use a joystick or a serial port, or take the screen
// (BWindowScreen). Hard disks stay 0600 root. A file already open stays
// open. Root only (B_PERMISSION_DENIED otherwise). Login calls it whenever
// the shown person changes, the mount_server when a disk drive appears.
// Returns the number of CD and DVD drives given, or an error.
int32		r5_admin_assign_seat_devices();

// Added 8 Dec 2026 (recovery partition, docs/design/INSTALLER.md, section
// 16). True when this system is the recovery system:
// /boot/system/settings/r5-recovery is a regular file (not a link) owned by
// root and not writable by group or others. The installer writes it on the
// recovery partition only and leaves it out everywhere else. Used by
// mount_server, Deskbar's pill, launch conditions and the recovery app.
bool		r5_is_recovery_system();

// Added 8 Dec 2026 (recovery). The administrators (members of group
// "admin") of the R5 whose volume is mounted at the absolute path
// "volumeRoot", read from its own system/settings/etc/group and passwd, not
// from the running system's accounts. "logins" gets the login names,
// "realNames" the full names (the login name when there is none), in the
// order of the passwd file. The files are opened without following a link
// and only when they are regular files of at most 1 MiB. Returns the count,
// 0 on any error.
int32		r5_admin_volume_administrators(const char* volumeRoot,
				BStringList& logins, BStringList& realNames);

// Added 8 Dec 2026 (recovery). True when "login" is an administrator of the
// R5 on the volume at "volumeRoot" (as above) and "password" matches its
// entry in that volume's shadow file (Argon2id via the Security Kit, or
// legacy crypt() with a constant-time compare). An empty password and an
// account without a password are refused; locked accounts too. Sleeps one
// second on failure. Never logs the password.
bool		r5_admin_verify_volume_password(const char* volumeRoot,
				const char* login, const char* password);

// Added 8 Dec 2026 (the update service, docs/design/X1-TEST-UPDATER.md step
// 3). Like r5_efi_add_boot_entry(), with the menu line "description"
// (printable ASCII, 1 to 64 characters), and the firmware's first entry
// stays first: an entry that already starts that file on that partition
// keeps its place in BootOrder, a new one goes to the end. For a second
// entry such as "R5 Operating System, previous loader". uid 0 only, through
// sudo_server; the same errors.
status_t	r5_efi_add_extra_boot_entry(const char* partitionPath,
				const char* loaderPath, const char* description,
				uint16* _number);

// Added 9 Dec 2026 (root services audit R10). For a service that runs as
// uid 0 and keeps a file in a person's home. For uid 0, find_directory()
// gives /boot/home, and the person owns /boot/home: a link put there sends
// a plain open() of root anywhere. Writes "size" bytes of "data" to
// "relative" (no "." or ".." part) under the directory "home", without
// following a link anywhere on the way (r5_admin_open_nofollow(), also not
// "home" itself). A NULL "home" is find_directory(B_USER_DIRECTORY).
// Missing directories are made, mode 0755, and given to the owner of
// "home". The file is new each time: "<name>.tmp" with O_CREAT | O_EXCL |
// O_NOFOLLOW in the same directory, written, given "mode", the owner of
// "home" and, with "mimeType", that BEOS:TYPE, synced, then renamed onto
// "<name>" in that directory. On any error the old file stays as it was.
// "data" may be NULL only when "size" is 0.
status_t	r5_admin_replace_home_file(const char* home, const char* relative,
				const void* data, size_t size, mode_t mode = 0644,
				const char* mimeType = NULL);

// Added 9 Dec 2026 (root services audit R10, R19). Reads "relative" under
// "home" (as above) without following a link anywhere and without waiting
// on a FIFO: only a regular file with one hard link, owned by the owner of
// "home" or by uid 0, of at most "maxSize" bytes. "data" is emptied, then
// gets the bytes, positioned at 0. B_ENTRY_NOT_FOUND when there is no such
// file, B_NOT_ALLOWED for a link or another kind of file, B_BAD_DATA when
// it is larger than "maxSize".
status_t	r5_admin_read_home_file(const char* home, const char* relative,
				BMallocIO& data, size_t maxSize);


// Added 9 Dec 2026 (root services audit R11, R18). A uid 0 program gives up
// uid 0 for good, for the account "uid": its primary group from the passwd
// file, its other groups (getgrouplist()), then setgid() and setuid(), and
// afterwards setuid(0) must fail. A program that already runs as "uid" gets
// B_OK, as someone else B_NOT_ALLOWED. uid 0 is refused (B_BAD_VALUE), an
// unknown account is B_NAME_NOT_FOUND. For a helper that reads data from
// the network or a medium on behalf of a person.
status_t	r5_admin_become(uid_t uid);

// Added 9 Dec 2026 (root services audit R11). For an alert that a uid 0
// service shows and whose answer it acts on (BAlert::Go()): call it before
// Go(). The alert then takes only real clicks and keys
// (r5_admin_new_input_filter()), and only button messages that its own
// buttons sent (r5_admin_mark_local()): another program can no longer press
// a button by sending the alert the message. On an error the alert is
// unchanged; do not show it then.
status_t	r5_admin_guard_alert(BAlert* alert);

// Added 9 Dec 2026 (root services audit R2, R9). A port proxy for a service
// that takes ordinary BMessages (BLaunchRoster, BRoster, BMimeType, ...)
// from every program and decides by who sent them. Programs keep writing to
// "publicPort", the port under the service's old name. The proxy's thread
// reads each message there together with its sender, as the kernel names
// it (_kern_r5_read_port_with_info_etc()), stamps the uid, group and team
// in it with a 32-byte secret that only this proxy knows, and forwards it
// to "innerPort", the looper port of the service, made without the old
// name. A message that is not a BMessage is dropped. The reply address,
// the target token and a waiting sender stay as they were; a message that
// cannot be forwarded gets B_NO_REPLY.
//
// Writing to a port is open to every team, so a program can still write
// to "innerPort" directly. Such a message carries no stamp, or one with the
// wrong secret, and r5_admin_proxy_sender() is false for it: the service
// refuses it, unless r5_admin_is_local() says that the service made it
// itself. A BMessageRunner or a BMessenger of the service's own looper
// writes to "innerPort" too: the service marks such a message with
// r5_admin_mark_local() before it sends it, or points a messenger for the
// looper alone, BMessenger(NULL, looper), at "publicPort" (it then arrives
// stamped with the service's own uid). A messenger for a handler never does
// that: BMessage puts a message for a handler of the same team straight
// into its looper's queue, past every port and without a stamp. For a
// message that a kit sends to such a handler, look at what it is about.
//
// The proxy takes over "publicPort": delete it only through
// r5_admin_proxy_stop(). The secret comes from /dev/urandom; when that
// cannot be read for five seconds, B_NOT_INITIALIZED (fail closed: the
// service must then not start).
typedef struct r5_admin_proxy r5_admin_proxy;

status_t	r5_admin_proxy_start(port_id publicPort, port_id innerPort,
				r5_admin_proxy** _proxy);
// Messages for the handler with token "handlerToken" (a BMessenger made
// for that handler, BMessage::Private::GetTarget()) go to "port" instead
// of "innerPort": for a second looper behind the same public port. At most
// eight routes. No program in R5 itself calls this yet (10 Dec 2026); it
// stays, because a call that shipped in libr5admin does not go away.
status_t	r5_admin_proxy_add_route(r5_admin_proxy* proxy,
				int32 handlerToken, port_id port);
// True when "message" came through this proxy; "sender" then gets the uid,
// group and team the kernel named. False for a message without a stamp or
// with a stamp of another proxy, and when "sender" is NULL.
bool		r5_admin_proxy_sender(const r5_admin_proxy* proxy,
				const BMessage* message, r5_admin_sender* sender);
// Deletes the public port, waits for the proxy's thread and frees "proxy".
void		r5_admin_proxy_stop(r5_admin_proxy* proxy);


// Added 9 Dec 2026 (audit R1, R4, R8). True when "path" names code that a
// uid 0 team may load: inside /boot/system/add-ons, /boot/system/lib or
// their non-packaged twins, a regular file (not a symbolic link) owned by
// root that group and others cannot write, and every folder from
// /boot/system down to it the same. The runtime_loader applies the same
// check to every load_add_on() of a uid 0 team; a service calls this first
// to refuse a path early with a clear error. Any caller, any uid.
bool		r5_add_on_path_is_trusted(const char* path);

// Added 9 Dec 2026 (review A), at the end. For a window of a uid 0 program
// (an alert, Team Monitor, r5_admin_new_input_filter()): true when the
// B_KEY_DOWN, B_UNMAPPED_KEY_DOWN or B_MOUSE_DOWN "message" is an event
// input_server sent from a device in the last 3 seconds, with the same
// "key", "modifiers", "raw_char", "byte", "bytes", "buttons" and "when" (the
// first value of each). input_server gives every such event a new random id
// and answers on its admin port; another program, which can write any message
// to the window's port, knows only the ids of the events it was sent itself.
// A key let go before the window reads it still counts. An event an input
// agent gave back has no id. False when input_server cannot be asked (fails
// closed). Any caller, any uid.
bool		r5_admin_event_is_real(const BMessage* message);

// Added 10 Dec 2026 (issue #5196), at the end. Replaces one settings file of
// the computer under /boot/system/settings through Login's admin port
// (kMsgAdminWriteMachineFile), where the kernel names the sender: Login
// writes it for uid 0 or a team with a grant (a Yes in the administrator
// prompt), and only the files it knows. "target" is the path under that
// folder, such as "networktime settings"; "data" and "size" are the whole
// new file. Login's text, when it gives one, goes to "error". B_NAME_NOT_FOUND
// when Sign in does not run. Any caller, any uid.
status_t	r5_admin_write_machine_file(const char* target, const void* data,
				size_t size, BString& error);

// Added 10 Dec 2026 (the shared folder, docs/MULTIUSER.md). Where the
// people live: every account has R5_ACCOUNT_HOMES_PATH/<name>, and the
// folder for everyone, the guest included, is R5_SHARED_FOLDER_PATH (mode
// 01777), next to the homes like /Users/Shared on a Mac. Login moves the
// old /boot/home/Shared there; the old place is no link. "shared" is no
// login name (r5_admin_check_login_name()).
#define R5_ACCOUNT_HOMES_PATH	"/boot/home/users"
#define R5_SHARED_FOLDER_PATH	"/boot/home/users/Shared"

// Added 10 Dec 2026, at the end. True when "home" is where an account
// lives: R5_ACCOUNT_HOMES_PATH/<name>, with <name> one path part that does
// not start with a dot, or /boot/home itself (the administrator of a disk
// from before the home layout of 9 Dec 2026, until its first sign-in moves
// it). False for the shared folder (its name in any capitalisation), for
// R5_ACCOUNT_HOMES_PATH itself, a path with a further folder or a trailing
// slash, and NULL. Only the text is looked at, not the disk or the passwd
// file: code that walks R5_ACCOUNT_HOMES_PATH or reads a passwd line asks
// this before it treats a folder as somebody's home. Any caller, any uid.
bool		r5_admin_is_account_home(const char* home);

// Added 16 Dec 2026, at the end. Forgets who was signed in and who was
// shown: removes both of Login's session files (r5_admin_active_session(),
// r5_admin_signed_in_sessions()). For the start of the system, before any
// program reads them. Login removes them at log out and at its own start,
// but a start that does not go through Sign in (the welcome screen of the
// installation media, the recovery partition) and a start after a power
// cut kept the names of the last start, so uid 0 programs took a person
// for shown who was not even signed in. uid 0 only (B_PERMISSION_DENIED).
// B_OK also when neither file was there.
status_t	r5_admin_forget_sessions();

// Added 1 Jan 2027 (issue #6610), at the end. True when the account exists and
// has no password stored, like the one of Try R5. r5_admin_verify_password()
// refuses it whatever is typed, so a service asks this first and says why. A
// locked account ('!' or '*') has one. Reads /etc/shadow: uid 0 only, false
// for everyone else.
bool		r5_admin_has_no_password(const char* userName);

#endif	// R5_ADMIN_H
