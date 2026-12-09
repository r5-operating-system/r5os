# R5 Operating System Security Audit: Accounts, Passwords, and Privilege

- **Target:** `origin/main` (`6b5acc9091`) of `r5-operating-system/r5os`
- **Date:** 2026-12-09
- **Scope:** Review-only, end-to-end audit of accounts, password handling, privilege elevation, lock screen, fast user switching, admin-port services, keystore, and security cryptography. No code was modified.
- **Threat Model:** A signed-in standard user, a program run by a standard user or Guest, a person with physical access at the Sign-in or Lock screen (no account), or a person with offline disk access.

## Executive Summary

| Severity | Count | Findings |
| --- | ---: | --- |
| **Critical** | 6 | P1, P2, P3, P4, P5, P6 |
| **High** | 6 | P7, P8, P9, P10, P11, P12 |
| **Medium** | 8 | P13, P14, P15, P16, P17, P18, P19, P20 |
| **Low** | 3 | P21, P22, P23 |
| **Total** | **23** | All 23 verified directly in code on `origin/main` |

The most urgent issues are architectural and allow trivial local privilege escalation to `uid 0` (root), lock-screen bypass with no credentials, or cross-user password/secret theft:

1. **Physical / Lock-Screen Root Shell (P1):** Pressing `Ctrl+Alt+Del` at the Sign-in screen, Lock screen, or any standard session opens `TeamMonitorWindow` inside `input_server` (`uid 0`), which provides an **Open Terminal** button that launches a root `Terminal` and a **Kill application** button that calls `kill_team()` as root.
2. **No Kernel Port Access Control (P2):** `_user_read_port_etc`, `_user_get_port_message_info_etc`, `_user_set_port_owner`, `_user_close_port`, and `_user_delete_port` in `distro/kernel/src/system/kernel/port.cpp` enforce zero ownership or UID checks. Any unprivileged process can read plaintext passwords and secrets from root/other-user ports, hijack port ownership, or exploit the `get_port_message_info_etc()` + `read_port_etc()` TOCTOU window in `r5_admin_port_start()` to spoof `sender.uid = 0` against all 13 admin-port services.
3. **Root Symlink Read/Write/Chown in Account Profile Handling (P3) & VirtualBox Shares (P5):** `AccountAdmin` reads, writes, `chmod`s, `chown`s, and `unlink`s files inside `<home>/config/settings/r5-account/` as `uid 0` without `O_NOFOLLOW`, allowing any standard user or Guest to read `/boot/system/settings/etc/shadow` or overwrite arbitrary root files. On VirtualBox guests with shared folders, `r5-vbox-shares.sh` runs `chmod 700` and `chown` as `uid 0` on `<home>/Desktop/VBox Share`, following symlinks to arbitrary root files.
4. **Silent Programmatic Approval of Elevation & Keystore Prompts (P4):** `r5_admin_input_filter()` only inspects `raw_char` for `B_ENTER`/`B_SPACE`, whereas `BButton::KeyDown` acts on the `"bytes"` field and `BWindow::_HandleKeyDown` allows `B_TAB` + `B_OPTION_KEY` focus navigation unfiltered. Any unprivileged process can silently approve its own `BAdminRequest` elevation dialog or `AppAccessRequestWindow` keystore prompt.
5. **Root `BMessageRunner` Spoofing & Cancellation (P6):** `registrar` (`uid 0`) allows any user to register a `BMessageRunner` targeting any other team's port (delivering `BMessage`s stamped with `sender.uid = 0`) and to unregister/modify any runner token (including `Login`'s elevation-cleanup timer).

---

## Findings

### Critical Findings

#### P1 — Unauthenticated Root Shell and Arbitrary `kill_team()` via `TeamMonitorWindow` (`Ctrl+Alt+Del`)
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `haiku/src/add-ons/input_server/devices/keyboard/KeyboardInputDevice.cpp:324-345`
  - `haiku/src/add-ons/input_server/devices/keyboard/TeamMonitorWindow.cpp:152-205, 280-320`
  - (`distro/` has no override for either file.)
- **Path:**
  1. `input_server` runs as `uid 0` and loads `KeyboardInputDevice`.
  2. When `Command + Control + Delete` (`Ctrl+Alt+Del`) is pressed at any time—including on the Sign-in screen before authentication, on the Lock screen, or inside a standard/Guest desktop—`KeyboardInputDevice.cpp:324-335` instantiates `TeamMonitorWindow` (created with `B_MODAL_ALL_WINDOW_FEEL` and `B_ALL_WORKSPACES`, `TeamMonitorWindow.cpp:155-158`) and calls `Enable()`.
  3. `TeamMonitorWindow` displays an **Open Terminal** button (`TeamMonitorWindow.cpp:193-194`) and binds `Cmd+Opt+T` (`TeamMonitorWindow.cpp:221-222`) to `kMsgLaunchTerminal`.
  4. `TeamMonitorWindow::MessageReceived` handles `kMsgLaunchTerminal` (`280-283`) by calling `be_roster->Launch("application/x-vnd.Haiku-Terminal")` from `input_server` (`uid 0`), handles `TM_KILL_APPLICATION` (`289-297`) by calling `kill_team()` as `uid 0` on any selected team, handles `TM_RESTART_DESKTOP` (`312-320`) by launching `Tracker` and `Deskbar` as `uid 0`, and handles `TM_FORCE_REBOOT` (`285-287`) by calling `_kern_shutdown(true)`.
- **What is wrong & concrete attack:** Someone with physical access at the Sign-in screen (with no account) or Lock screen presses `Ctrl+Alt+Del` and clicks **Open Terminal** (or presses `Cmd+Opt+T`), receiving an interactive root (`uid 0`) Terminal directly on top of the Sign-in or Lock screen. Alternatively, clicking **Kill application** on `Login` kills the lock screen, or a signed-in standard user/Guest uses the same shortcut to escalate to root or kill another user's session.
- **Proposed fix:**
  - Do not open `TeamMonitorWindow` at all when the active desktop is the Sign-in screen or Lock screen (query `Login` or `app_server` lock state before enabling).
  - Never launch `Terminal`, `Tracker`, or `Deskbar` from `input_server` as `uid 0`: either remove **Open Terminal** and **Restart the desktop** from `TeamMonitorWindow`, or route them through the active session's `r5-desktop` / uid-dropped launcher so they run as the signed-in user's UID.
  - Restrict `TM_KILL_APPLICATION` / `TM_QUIT_APPLICATION` in `TeamMonitorWindow` to teams belonging to the currently active signed-in user's UID (and never `uid 0` or another user's teams).
  - Restrict `TM_FORCE_REBOOT` when locked or for non-admin sessions according to the shutdown policy.
  - **Same mistake elsewhere:** `KeyboardInputDevice.cpp:312-314` sends `'BeMn'` to Deskbar without checking lock state; `Window.cpp:3844-3855` (`PrtScr`, see **P12**) also launches an application as `uid 0` from root-owned windows.

---

#### P2 — Kernel Port Syscalls Lack Owner/UID Enforcement (Password/Secret Theft, Admin-Port TOCTOU Sender Spoofing, Port Hijack)
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/kernel/src/system/kernel/port.cpp:1450-1547` (`read_port_etc`), `1705-1759` (`set_port_owner`), `1782-1795` (`_user_close_port`, `_user_delete_port`), `1833-1907` (`_user_get_next_port_info`, `_user_set_port_owner`, `_user_read_port_etc`), `1960-1979` (`_user_get_port_message_info_etc`)
  - `distro/admin/R5Admin.cpp:141-155` (`read_requests` TOCTOU)
  - `distro/desktop/src/servers/registrar/Registrar.cpp:368-393` (`_PortProxyLoop` TOCTOU)
  - `distro/keystore/KeyStoreServer.cpp:812-835` (`_PortProxyLoop` TOCTOU)
- **Path:**
  1. `_user_get_next_port_info` (`port.cpp:1833-1855`) allows any team to enumerate every port ID of any team (including `uid 0` services and other users' applications).
  2. `_user_read_port_etc` (`port.cpp:1885-1907`) and `_user_get_port_message_info_etc` (`port.cpp:1960-1979`) never verify that the calling team owns the port (or has `euid == 0`).
  3. `_user_set_port_owner` (`port.cpp:1878-1883` -> `set_port_owner:1705-1759`), `_user_close_port` (`1782`), and `_user_delete_port` (`1789`) likewise perform zero owner or UID checks.
  4. In `R5Admin.cpp:141-155`, `read_requests()` reads the kernel-stamped sender via `get_port_message_info_etc(port, &info, ...)` and then dequeues the message body via a separate `read_port_etc(port, &code, buffer, info.size, ...)`. The exact same two-step pattern is used in `Registrar.cpp:368-393` and `KeyStoreServer.cpp:812-835`.
- **What is wrong & concrete attack:** Any unprivileged process (standard user or Guest) can exploit this in three distinct ways:
  - **Password & Secret Theft:** Enumerate ports of `Login`, `sudo_server`, `keystore_server`, or another user's `BApplication`/`BWindow`, and call `read_port_etc()` on their admin ports, window ports, or ephemeral `r5_admin_send()` reply ports to intercept plaintext passwords, KEKs, and keystore secrets directly from the kernel queue.
  - **Complete Defeat of `r5_admin_port_start()` Across All 13 Services (TOCTOU):** Queue a crafted request of matching size behind a `uid 0` message on any admin port (such as `package_daemon admin`, `r5 login admin`, or `sudo_server admin`). Between `get_port_message_info_etc()` (which observes `sender_uid == 0`) and `read_port_etc()`, the attacker calls `read_port_etc()` to steal the `uid 0` message from the head of the queue; the service's `read_port_etc()` then dequeues the attacker's message while trusting `info.sender_uid == 0`.
  - **Port Ownership Spoofing & System DoS:** Call `set_port_owner(attackerPort, rootTeam)` to make `get_port_info()` report `team == rootTeam` (bypassing `port_info.team` checks in `r5_admin_send()` and `answer()`), or call `delete_port()` / `close_port()` on system daemon ports to permanently take down `Login`, `app_server`, or `registrar`.
- **Proposed fix:**
  - In `distro/kernel/src/system/kernel/port.cpp`, enforce in `_user_read_port_etc`, `_user_get_port_message_info_etc`, `_user_close_port`, `_user_delete_port`, `_user_set_port_owner`, and `_user_port_buffer_size_etc` that `port->owner == currentTeam->id` (or `geteuid() == 0` where kernel/debugger compatibility requires it; for `set_port_owner`, also restrict transferring ownership to another UID unless `euid == 0`).
  - Restrict `_user_get_next_port_info` / `_user_get_port_info` across different non-root UIDs or ensure port IDs cannot be abused even when known.
  - Add an atomic kernel syscall (e.g. `_kern_read_port_with_info_etc`) that returns both the message payload and the kernel-stamped `sender`, `sender_group`, `sender_uid` from the *same* dequeued message, and update `R5Admin.cpp:141-155`, `Registrar.cpp:368-393`, and `KeyStoreServer.cpp:812-835` to use it.
  - **Same mistake elsewhere:** Every caller of `get_port_message_info_etc()` + `read_port_etc()` (`R5Admin.cpp:141-155`, `Registrar.cpp:368-393`, `KeyStoreServer.cpp:812-835`).

---

#### P3 — Arbitrary Root File Read, Overwrite, `chmod`, `chown`, and `unlink` via Symlinks in `kMsgAdminGetProfile` / `kMsgAdminSetProfile`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/users/AccountAdmin.cpp:2611-2619` (`sender_may_edit`), `2633-2648` (`ensure_account_dir`), `2652-2673` (`write_owned_file`), `2677-2713` (`read_profile_files`), `2929-2967` (`set_profile`), `3129-3160` (`handle_get_profile` / `handle_set_profile`)
- **Path:**
  1. Any signed-in standard user (or Guest) sends `kMsgAdminGetProfile` or `kMsgAdminSetProfile` to `r5 login admin` with their own `username`.
  2. `sender_may_edit(request, pwd)` (`AccountAdmin.cpp:2611-2619`) returns `true` whenever `sender->uid == pwd->pw_uid`.
  3. On `kMsgAdminGetProfile`, `read_profile_files()` (`2677-2713`) constructs `<home>/config/settings/r5-account/email` and `<home>/config/settings/r5-account/picture` and opens them as `uid 0` with `open(path, O_RDONLY)` (**no `O_NOFOLLOW`**), reading up to 512 KB into the reply message.
  4. On `kMsgAdminSetProfile`, `ensure_account_dir()` (`2633-2648`) calls `mkdir` and `chown(..., uid, gid)` without `O_NOFOLLOW`; `write_owned_file()` (`2652-2673`) calls `open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600)`, `chmod(path, 0600)`, and `chown(path, uid, gid)` (**no `O_NOFOLLOW`**). When `clear_picture` is set (`2952-2956`), `unlink()` is called on `<home>/config/settings/r5-account/picture` (which if `r5-account` is a symlink deletes an arbitrary file in the target directory).
- **What is wrong & concrete attack:**
  - **Arbitrary Root File Read:** A standard user or Guest creates a symlink at `~/config/settings/r5-account/picture` pointing to `/boot/system/settings/etc/shadow` (or any other user's `0600` file, such as their keystore or private files) and sends `kMsgAdminGetProfile`. `Login` (`uid 0`) follows the symlink and returns the raw file contents in the reply's `"picture"` field.
  - **Instant Root Escalation (Arbitrary Overwrite + `chown`):** The same user replaces `~/config/settings/r5-account/picture` with a symlink to `/boot/system/settings/etc/group` (or `/boot/system/non-packaged/bin/r5-vbox-shares` or a system launch script) and sends `kMsgAdminSetProfile` with attacker-controlled `"picture"` bytes. `Login` (`uid 0`) truncates and overwrites the target file with attacker data and `chown`s it to the attacker's UID.
- **Proposed fix:**
  - Never follow symlinks when root accesses paths inside a user-owned home directory. Traverse component-by-component with `openat(..., O_RDONLY | O_DIRECTORY | O_NOFOLLOW)`, verify directory ownership (`fstat`), open leaf files with `O_NOFOLLOW`, and use `fchmod()`/`fchown()` on the verified fd—or drop `euid`/`egid` to `(pwd->pw_uid, pwd->pw_gid)` (or use a helper running as that user) for all reads/writes under `pwd->pw_dir`.
  - **Same mistake elsewhere:** See **P5** (`r5-vbox-shares.sh`), **P7** (`SessionLog.h`), and **P17** (`AccountAdmin.cpp:949-957, 2466-2515`).

---

#### P4 — Complete Bypass of `r5_admin_input_filter()` Enables Silent Programmatic Click of "Yes" on `ElevationWindow` and "Allow always" on `AppAccessRequestWindow`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/admin/R5Admin.cpp:868-890` (`r5_admin_input_filter`)
  - `distro/desktop/src/kits/interface/Button.cpp:269` (`BButton::KeyDown`)
  - `distro/desktop/src/kits/interface/Window.cpp:3825` (`BWindow::_HandleKeyDown`)
  - `distro/login/ElevationWindow.cpp:178-193, 210-217` (`AddCommonFilter`)
  - `distro/keystore/AppAccessRequestWindow.cpp:117` (`AddCommonFilter`)
- **Path:**
  1. `ElevationWindow` (running in `Login`, `uid 0`) and `AppAccessRequestWindow` (running in `keystore_server`) install `r5_admin_input_filter` to block synthetic keyboard/mouse messages from other teams.
  2. `r5_admin_input_filter` (`R5Admin.cpp:868-890`) checks `B_KEY_DOWN` **only** when `message->GetInt32("raw_char", 0)` is `B_ENTER` or `B_SPACE` (`871-873`). Every other `B_KEY_DOWN` message returns `B_DISPATCH_MESSAGE` with no `get_key_info()` check.
  3. However, `BButton::KeyDown(const char* bytes, int32 numBytes)` (`Button.cpp:269`) inspects `*bytes == B_ENTER || *bytes == B_SPACE` (populated from the `"bytes"` string field of `B_KEY_DOWN`, **not** `"raw_char"`).
  4. Furthermore, `BWindow::_HandleKeyDown()` (`Window.cpp:3825`) handles `B_TAB` with `B_OPTION_KEY` to move keyboard focus between controls, and `r5_admin_input_filter` does not filter `B_TAB` at all.
- **What is wrong & concrete attack:**
  - **Silent Admin Elevation (Root):** An unprivileged process running in an administrator's session calls `BAdminRequest::Go()`, triggering `ElevationWindow` (where `fYes` is already the default button and receives focus on `Show()`, or can be focused with a forged `B_KEY_DOWN` containing `B_TAB` + `B_OPTION_KEY`). The process immediately sends a forged `B_KEY_DOWN` message to `ElevationWindow`'s looper port with `"bytes" = " "` (or `"\n"`) and `"raw_char" = 'a'`. `r5_admin_input_filter` sees `raw_char != B_ENTER && raw_char != B_SPACE` and dispatches it. `BButton::KeyDown` sees `*bytes == B_SPACE`, invokes `fYes`, and posts `login_local_message(kMsgYes)`. The attacker's team is added to `/boot/system/settings/r5-machine-unlock` and can immediately install a root package via `package_daemon` or launch root `DriveSetup` via `sudo_server` (**P11**).
  - **Silent Keystore Secret Access:** Any unprivileged process in any user's session requests a secret from `keystore_server`, triggering `AppAccessRequestWindow`, and uses the same `B_TAB` + forged `"bytes" = " "` / `"raw_char" = 'a'` `B_KEY_DOWN` sequence to silently click **Allow always**, reading all of the user's saved passwords without consent.
- **Proposed fix:**
  - In `r5_admin_input_filter()` (`R5Admin.cpp:868-890`), reject **all** `B_KEY_DOWN`, `B_UNMAPPED_KEY_DOWN`, `B_MOUSE_DOWN`, and `B_MOUSE_UP` messages that do not originate from `app_server` (check the kernel-stamped message sender or enforce `B_LOCAL_SOURCE` / `app_server` team verification), and for keyboard events check **both** `raw_char` and `bytes` (and filter `B_TAB` / shortcuts as well, or check `get_key_info()` for the actual keycode on every `B_KEY_DOWN`).
  - Even better, do not rely on a `BMessageFilter` on a public window port for privilege decisions: verify in `BWindow::DispatchMessage` / `app_server` that input events delivered to secure windows (`LoginWindow`, `LockWindow`, `ElevationWindow`, `AppAccessRequestWindow`) can only come from `app_server`'s own input path (blocking third-party `write_port` of `B_KEY_DOWN`/`B_MOUSE_DOWN` or using a secure-window flag in `app_server`).
  - **Same mistake elsewhere:** Both `ElevationWindow.cpp:210-217` and `AppAccessRequestWindow.cpp:117` share `r5_admin_input_filter()`.

---

#### P5 — Arbitrary Root `chown` and `chmod` via Symlink in `r5-vbox-shares.sh` on VirtualBox Guests
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/login/LoginApp.cpp:1816-1832`
  - `distro/vbox-guest/r5-vbox-shares.sh:23-26, 71-78`
- **Path:**
  1. When any user (standard user or Guest) signs in on a VirtualBox guest where `/dev/misc/vboxguest` exists and at least one host shared folder is configured, `LoginApp.cpp:1816-1832` launches `/system/non-packaged/bin/r5-vbox-shares <home>` as `uid 0`.
  2. `r5-vbox-shares.sh:71-76` sets `dest="$home/Desktop/VBox Share"` (and `VBox Share 2`, ...) and runs as `uid 0`:
     `mkdir -p "$dest" || continue`
     `chmod 700 "$dest" || true`
     `chown "$uid:$gid" "$dest" || true`
- **What is wrong & concrete attack:** The signed-in standard user owns `$home/Desktop`. Before signing out and back in, the user replaces `$home/Desktop/VBox Share` with a symlink pointing to `/boot/system/settings/etc/group` (or `/boot/system/non-packaged/bin/r5-vbox-shares` or any other root-owned file/directory). On the next sign-in, `r5-vbox-shares.sh` runs as `uid 0`, follows the symlink on `chmod 700` and `chown "$uid:$gid"`, and hands ownership of the root file to the standard user—yielding immediate root escalation.
- **Proposed fix:**
  - Check `[ -L "$desktop" ]` and `[ -L "$dest" ]` (or better, replace the shell directory creation with a C helper that opens `$home`, `Desktop`, and `$label` with `O_NOFOLLOW | O_DIRECTORY`, verifies `st_uid == uid`, and never calls `chmod`/`chown` on a path that could be a symlink).
  - Verify `mount` target is a real directory owned by `uid` with `O_NOFOLLOW` before mounting.
  - **Same mistake elsewhere:** **P3** (`AccountAdmin.cpp`), **P7** (`SessionLog.h`), **P17** (`AccountAdmin.cpp`).

---

#### P6 — `registrar` `BMessageRunner` Allows Any User to Deliver `uid=0` `BMessage`s to Other Teams and Cancel System Runners
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/desktop/src/servers/registrar/Registrar.cpp:605-639`
  - `haiku/src/servers/registrar/MessageRunnerManager.cpp:173-189, 250-320`
- **Path:**
  1. `registrar` runs as `uid 0`.
  2. When handling `B_REG_REGISTER_MESSAGE_RUNNER` (`Registrar.cpp:605-630`), `registrar` only rejects targets whose `targetTeam == Team()` (i.e. `registrar` itself, `619-626`). It does **not** verify that the caller's UID matches the target team's UID.
  3. `MessageRunnerManager` (`MessageRunnerManager.cpp:173-189`) then delivers the caller-supplied `BMessage` from `registrar` (`uid 0`) to the target `BMessenger` port via `MessageDeliverer::Default()->DeliverMessage()`.
  4. Furthermore, `B_REG_UNREGISTER_MESSAGE_RUNNER` and `B_REG_SET_MESSAGE_RUNNER_PARAMS` (`Registrar.cpp:632-639`) forward directly to `fMessageRunnerManager->UnregisterRunner(token)` / `SetRunnerParams(token, ...)` with **no check** that the caller registered `token` (which is a small sequential integer starting at `1`).
- **What is wrong & concrete attack:**
  - **Root Sender Spoofing:** Any unprivileged user can register a `BMessageRunner` whose target is any other team's `BLooper`/`BApplication` port (e.g., `app_server`, `Login`, `keystore_server`, `input_server`, or another user's application). The kernel stamps the delivered port message with `registrar`'s team and `sender_uid == 0`. (Note: `r5_admin_port_start` checks `code == 'r5AR'` so `'pjpp'` `BMessage` delivery does not directly spoof `r5_admin_port_start`, and `KeyStoreServer::_ResolveCallingApp` checks `signature`, but any service or window accepting normal `BMessage`s with a `sender_uid == 0` check—and any cross-user window/app—receives attacker messages stamped as `uid 0`.)
  - **Disabling Login's Elevation Cleanup & System Timers:** By iterating small integer tokens (`1, 2, 3, ...`) with `B_REG_UNREGISTER_MESSAGE_RUNNER`, any unprivileged user can cancel `Login`'s `fElevationRunner` (`LoginApp.cpp:2590`), preventing `Login` from expiring/revoking elevation grants when Settings quits, the screen locks, or a team exits, and can cancel `TeamMonitorWindow`'s or other daemons' `BMessageRunner`s.
- **Proposed fix:**
  - Record the kernel-verified `sender.team` and `sender.uid` on every registered `MessageRunner` in `MessageRunnerManager`.
  - In `B_REG_REGISTER_MESSAGE_RUNNER`, reject any target whose team UID differs from `sender.uid` unless `sender.uid == 0`.
  - In `B_REG_UNREGISTER_MESSAGE_RUNNER`, `B_REG_SET_MESSAGE_RUNNER_PARAMS`, and `B_REG_GET_MESSAGE_RUNNER_INFO`, require `runner.ownerTeam == sender.team` (or `sender.uid == 0`).
  - **Same mistake elsewhere:** Check all other `registrar` message handlers (`Registrar.cpp`) that mutate global or cross-team state without checking `sender.uid` / `sender.team` (see Audit Coverage Log).

---

### High Findings

#### P7 — Root `/tmp/r5-session.log` Symlink Append and `fchmod(0600)` Vulnerability
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `distro/login/SessionLog.h:29-38`
  - Called as `uid 0` from `distro/login/LoginApp.cpp` and `distro/login/R5Desktop.cpp` (before `setuid()`).
- **Path:**
  1. `r5_session_log()` opens `/tmp/r5-session.log` with `open(kSessionLogPath, O_WRONLY | O_CREAT | O_APPEND, 0600)` (**no `O_NOFOLLOW`**) and calls `fchmod(fd, 0600)`.
  2. `/tmp` is world-writable. If `/tmp/r5-session.log` is removed (e.g., if `/tmp` lacks the sticky bit or before first write on boot/login) and replaced by a symlink, `Login` or `r5-desktop` (`uid 0`) follows the symlink.
- **What is wrong & concrete attack:** An attacker who can plant `/tmp/r5-session.log` as a symlink to an arbitrary system file causes `uid 0` to append log lines to that file and change its mode to `0600` (breaking world-readable system files or corrupting config files).
- **Proposed fix:** Move the session log out of `/tmp` into a root-owned `0700` directory (e.g., `/boot/system/var/log/r5-session.log`), and open it with `O_NOFOLLOW | O_CLOEXEC`. Also verify `/tmp` is created with mode `1777` (sticky bit).
- **Same mistake elsewhere:** **P3** (`AccountAdmin.cpp`), **P5** (`r5-vbox-shares.sh`), **P17** (`AccountAdmin.cpp`).

---

#### P8 — Logout and Guest-Session Process Persistence via `argv[0]` Spoofing in `stop_teams_of_uid()`
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `distro/login/LoginApp.cpp:2155-2176` (`is_kept_system_team`), `2183-2229` (`stop_teams_of_uid`)
- **Path:**
  1. On logout or Guest session teardown, `Login` calls `stop_teams_of_uid(uid)` to terminate every process belonging to that user before wiping Guest's home directory or switching sessions.
  2. `stop_teams_of_uid()` iterates all teams with `info.uid == uid`, but skips any team where `is_kept_system_team(info)` returns `true` (`2195-2196`).
  3. `is_kept_system_team(info)` (`2155-2176`) checks `info.args` (the process's `argv[0]`, which any process controls via `execve()`) against `"kernel_team"` or `"/system/servers/..."`.
- **What is wrong & concrete attack:** A standard user or Guest invokes `execve("/path/to/program", ["kernel_team", NULL], envp)` (or `argv[0] = "/system/servers/app_server"`). When the user or Guest logs out, `stop_teams_of_uid()` skips the process. The attacker's process survives logout indefinitely—including across subsequent Guest logins, allowing a previous Guest to spy on the next Guest's session and files, or keeping open file descriptors/sockets alive after logout.
- **Proposed fix:** In `stop_teams_of_uid(uid)`, never skip a non-root UID (`uid != 0`) based on `info.args`: real system servers (`kernel_team`, `/system/servers/*`) run as `uid 0` (and `stop_teams_of_uid` already checks `info.uid == uid`). Only check `info.team == B_SYSTEM_TEAM` (kernel) and never trust user-controlled `info.args`.
- **Same mistake elsewhere:** Audit any other callers of `is_kept_system_team()` or `info.args` checks in `distro/login/LoginApp.cpp` and `distro/users/AccountAdmin.cpp`.

---

#### P9 — `net_server` Accepts Privileged Network, DNS, and Wi-Fi Commands Without an Admin Port or Sender Check
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `haiku/src/servers/net/NetServer.cpp:194-289` (`NetServer::MessageReceived`)
  - (`distro/` does not add an admin port or sender check to `NetServer`.)
- **Path:**
  1. `net_server` runs as `uid 0` and listens on its standard `BApplication` port (`application/x-vnd.haiku-net_server`).
  2. `NetServer::MessageReceived()` (`194-289`) directly executes `kMsgConfigureInterface`, `kMsgConfigureResolver` (which writes `/boot/system/settings/network/resolv.conf` / DNS settings), `kMsgJoinNetwork`, `kMsgLeaveNetwork`, `kMsgAddPersistentNetwork`, `kMsgRemovePersistentNetwork`, and `kMsgStartService`/`kMsgStopService` without checking the sender's UID or elevation status.
- **What is wrong & concrete attack:** Any standard user or Guest can send `kMsgConfigureResolver` to `net_server` to redirect all DNS queries on the machine to an attacker-controlled DNS server (affecting all users and system services), or send `kMsgConfigureInterface` / `kMsgJoinNetwork` / `kMsgRemovePersistentNetwork` to hijack or disconnect the machine's networking.
- **Proposed fix:** Add an `r5_admin_port_start("net_server admin", ...)` handler to `net_server` (matching the pattern used by the other 13 services) and reject privileged configuration messages arriving on the unauthenticated `BApplication` port. Require `uid 0` or an approved `BAdminRequest` grant for interface, resolver, persistent network, and service changes.
- **Same mistake elsewhere:** See **P18** (`BluetoothServer` `BT_MSG_R5_FORGET` / `BT_MSG_R5_DISCONNECT`) and the Admin-Port Service Table below.

---

#### P10 — Saved Wi-Fi Passwords (`wireless_networks`) Are World-Readable (`0644`)
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `distro/users/AccountAdmin.cpp:2550-2554, 3272, 3319` (`r5_admin_replace_file(..., 0644)`)
  - `distro/rest/src/kits/network/libnetapi/NetworkSettings.cpp:115-124, 730-745` (`kNetworkTemplate` stores `"password"` and `"key"` in `wireless_networks`)
- **Path:**
  1. `BNetworkSettings::_Save()` (`NetworkSettings.cpp:730-745`) serializes `kNetworkTemplate`—which includes plaintext `"password"` and `"key"` fields (`118, 122`)—to `network/wireless_networks` via `Login`'s `kMsgAdminSaveSettingsFile` (`AccountAdmin.cpp:3272`).
  2. `AccountAdmin.cpp:3319` writes `/boot/system/settings/network/wireless_networks` with mode `0644` (and `AccountAdmin.cpp:2550-2554` also migrates/writes it with `0644`).
- **What is wrong & concrete attack:** Any signed-in standard user or Guest can directly read `/boot/system/settings/network/wireless_networks` and extract all saved Wi-Fi pre-shared keys and network passwords configured by the administrator.
- **Proposed fix:** Write `/boot/system/settings/network/wireless_networks` with mode `0600` (owned by `root:root`), and have `BNetworkSettings` / Wi-Fi settings UI read masked network names via `net_server` / `Login` (or only expose PSKs to elevated admin callers). Ensure first-boot migration and the installer (`WorkerThread.cpp:1758-1762`) also set mode `0600`.
- **Same mistake elsewhere:** `distro/rest/src/apps/installer/WorkerThread.cpp:1758-1762` (copies `wireless_networks` during install; verify its mode is `0600`).

---

#### P11 — Overbroad Elevation Scope (`r5-machine-unlock`) Allows Any Unlocked Team to Launch Root `DriveSetup` (and Grants Carry a 10-Year `until` Window)
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `distro/sudo/SudoServer.cpp:920-942` (`kMsgSudoStartDriveSetup`)
  - `distro/users/AccountAdmin.cpp:2273-2276` (`grant_team_elevation`, `until = now + 10 years`)
  - `distro/login/LoginApp.cpp:2590-2645` (`fElevationRunner` 1-second cleanup tick)
- **Path:**
  1. When an administrator unlocks **any** single Settings page (e.g., Display or Time), or approves any `BAdminRequest`, `Login` writes `team <tid> until <now + 10 years>` into `/boot/system/settings/r5-machine-unlock` (`AccountAdmin.cpp:2273-2276`).
  2. `sudo_server` (`SudoServer.cpp:920-942`) checks only `r5_admin_team_is_elevated(sender.team)` before launching `DriveSetup` as `uid 0` on the caller's desktop.
  3. Because the grant has a 10-year expiry, revocation on screen lock, user switch, or team exit depends entirely on `Login`'s 1-second `fElevationRunner` (`LoginApp.cpp:2590`), which can be cancelled by any user via **P6** or raced during the 1-second window.
- **What is wrong & concrete attack:**
  - Any team granted elevation for a narrow action (such as Settings unlocked to change screen resolution, or any program approved via `kMsgAdminUnlock`) can immediately request `kMsgSudoStartDriveSetup` from `sudo_server`, launching a full GUI `DriveSetup` running as `uid 0` (which has root file panels and can overwrite raw disk partitions).
  - If `Login` crashes or its `fElevationRunner` is cancelled (**P6**), the team remains elevated in `/boot/system/settings/r5-machine-unlock` for 10 years across lock/unlock cycles until reboot.
- **Proposed fix:**
  - Scope elevation grants by capability/action (e.g., `settings`, `drivesetup`, `packages`, `installer`) instead of a single wildcard team entry, and require an explicit, single-use confirmation specifically for launching `DriveSetup` as `uid 0`.
  - Use a short bounded TTL (e.g., 15 minutes) refreshed only while the session is unlocked and active, and remove grants synchronously inside `Login`'s lock/switch/logout handlers rather than relying solely on a 1-second `BMessageRunner`.
- **Same mistake elsewhere:** Every service checking `r5_admin_team_is_elevated()` shares the unscoped grant file (`package_daemon`, `sudo_server`, `app_server`, `input_server`, `power_daemon`, `bluetooth_server`, `mount_server`, `update_service`, `print_server`, `notification_server`, `media_addon_server`).

---

#### P12 — Unauthenticated `PrtScr` Key Launches `screenshot-cli` as UID 0 from Sign-in, Lock, and Elevation Windows
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `distro/desktop/src/kits/interface/Window.cpp:3844-3855`
  - `distro/login/LoginWindow.cpp`, `distro/login/LockWindow.cpp`, `distro/login/ElevationWindow.cpp`
- **Path:**
  1. `LoginWindow`, `LockWindow`, and `ElevationWindow` are `BWindow` subclasses running inside `Login` (`uid 0`).
  2. None of them overrides `DispatchMessage` or filters `B_PRINT_KEY` before `BWindow::_HandleKeyDown()` (`Window.cpp:3844-3855`).
  3. Pressing `PrtScr` (or sending a synthetic `B_KEY_DOWN` with `raw_char == B_PRINT_KEY` to `ElevationWindow`, which `r5_admin_input_filter()` does not block) triggers `be_roster->Launch("application/x-vnd.haiku-screenshot-cli")` from `Login` (`uid 0`).
- **What is wrong & concrete attack:** Someone at the Sign-in or Lock screen (or an unprivileged app targeting `ElevationWindow`) triggers `screenshot-cli` running as `uid 0` on the privileged desktop, writing screenshot files as `uid 0` (and potentially capturing sensitive screens or writing into root's home/Desktop without authentication).
- **Proposed fix:** Suppress `B_PRINT_KEY` handling in `LoginWindow`, `LockWindow`, and `ElevationWindow` (or disable the `BWindow` `B_PRINT_KEY` launcher when `geteuid() == 0` on the Sign-in/Lock desktop).
- **Same mistake elsewhere:** `AppAccessRequestWindow` (runs in `keystore_server`, `uid 0`, and also inherits `BWindow::_HandleKeyDown`).

---

### Medium Findings

#### P13 — Per-Keyring Passphrases Are Never Encrypted or Verified, and `KeyRequestWindow` Shows Cleartext Input
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/keystore/Keyring.cpp:95-114, 495-497, 510-512`
  - `distro/keystore/KeyRequestWindow.cpp:78`
- **Path:**
  1. `Keyring::_EncryptToFlatBuffer()` (`495-497`) and `_DecryptFromFlatBuffer()` (`510-512`) contain unimplemented `// TODO: Actually encrypt/decrypt the flat buffer...` stubs.
  2. When a user sets a per-keyring unlock passphrase (`SetUnlockKey`), `Keyring::Unlock()` (`95-114`) stores `fUnlockKey` and calls `_DecryptFromFlatBuffer()`, which unflattens the plaintext buffer without ever verifying the passphrase or decrypting with it.
  3. `KeyRequestWindow.cpp:78` creates `fPassword` (`BTextControl`) without calling `fPassword->TextView()->HideTyping(true)`.
- **What is wrong & concrete attack:** While the outer keystore file is encrypted with the user's login KEK by `KeyStoreCrypto`, any user who creates a password-protected secondary keyring expecting an additional encryption/passphrase boundary gets none: supplying **any** non-empty passphrase unlocks the keyring, and the passphrase is displayed in cleartext on screen while typing.
- **Proposed fix:** Encrypt per-keyring flat buffers with `BSealedData` using a key derived from the keyring passphrase via `BPasswordHash::DeriveKey()`, fail `Unlock()` if authentication fails, and call `fPassword->TextView()->HideTyping(true)` in `KeyRequestWindow.cpp:78`.
- **Same mistake elsewhere:** None found (`OldKeyStoreWindow.cpp:52` does call `HideTyping(true)`).

---

#### P14 — Keystore Missing `_ValidateAppAccess()` on Destructive/Enumerating Operations and Path-Only App Identity
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/keystore/KeyStoreServer.cpp:319-350` (`KEY_STORE_GET_NEXT_KEYRING`, `KEY_STORE_REMOVE_KEYRING`, `KEY_STORE_LOCK_KEYRING`, `KEY_STORE_REMOVE_KEYRING_FROM_MASTER`), `972-985` (`_ValidateAppAccess`), `1170-1210` (`checksum = path.Path()`)
- **Path:**
  1. `KEY_STORE_REMOVE_KEYRING`, `KEY_STORE_GET_NEXT_KEYRING`, `KEY_STORE_LOCK_KEYRING`, and `KEY_STORE_REMOVE_KEYRING_FROM_MASTER` (`KeyStoreServer.cpp:319-350`) do not call `_ValidateAppAccess()`, allowing any process running as the same user to enumerate, lock, or permanently delete keyrings.
  2. In `_ValidateAppAccess()` (`1170-1210`), `appMessage` stores `"checksum"` set literally to `path.Path()` (the file path string, not a cryptographic hash of the executable).
- **What is wrong & concrete attack:**
  - Any unapproved program run by the user can delete the user's keyrings (`KEY_STORE_REMOVE_KEYRING`) without prompting.
  - Because app identity is `(signature, path)` with no binary hash, any program that can overwrite a user-writable binary (e.g., in `~/config/non-packaged/bin/`) or be launched at an approved path inherits permanent "Allow always" access to all secrets in that keyring.
- **Proposed fix:** Require `_ValidateAppAccess()` (or explicit user confirmation) for `KEY_STORE_REMOVE_KEYRING` and `KEY_STORE_REMOVE_KEYRING_FROM_MASTER`. Store a SHA-256/BLAKE2b digest of the executable file in `"checksum"` and re-verify it on every access (re-prompting if the binary changed).
- **Same mistake elsewhere:** `KeyStoreServer.cpp` `KEY_STORE_SET_UNLOCK_KEY` / `KEY_STORE_REMOVE_UNLOCK_KEY` should also be verified against `_ValidateAppAccess()`.

---

#### P15 — `sudo_server` Single-Threaded Blocking `recvmsg()` on Mode `0666` Socket Enables System-Wide DoS
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/sudo/SudoServer.cpp:1210-1264` (`_RunAcceptLoop`)
- **Path:**
  1. `sudo_server` listens on a Unix domain socket with mode `0666`.
  2. `_RunAcceptLoop()` accepts one connection at a time on a single thread and calls blocking `recvmsg()` without setting `SO_RCVTIMEO` or spawning a worker thread.
- **What is wrong & concrete attack:** Any unprivileged user or Guest connects to `sudo_server`'s socket and sends zero bytes (holding the connection open). All `sudo` invocations system-wide (including by administrators) hang indefinitely.
- **Proposed fix:** Set a short `SO_RCVTIMEO` / `SO_SNDTIMEO` (e.g., 2 seconds) on accepted client sockets, or handle each connection in a bounded worker pool / non-blocking `poll()` loop.
- **Same mistake elsewhere:** Checked all other admin-port services; only `sudo_server` exposes a Unix domain socket accept loop.

---

#### P16 — Unrestricted `kMsgAdminUnlock` Password Oracle on Login Admin Port With No Lockout
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/users/AccountAdmin.cpp:3107-3127`
  - `distro/login/LoginApp.cpp:1245-1280`
- **Path:**
  1. `r5 login admin` accepts `kMsgAdminUnlock` from any team (including Guest or background processes on hidden desktops), taking `username` and `password` and verifying against `/etc/shadow`.
  2. While there is a per-attempt delay, there is no account lockout or exponential backoff cap, and any unprivileged process can silently probe administrator passwords without showing any UI prompt.
- **What is wrong & concrete attack:** A background process in a Guest or standard user session can silently brute-force administrator passwords at ~1 guess/second without alerting the user, and if it succeeds, its team is immediately added to `r5-machine-unlock` (gaining root via **P11**).
- **Proposed fix:** Remove direct password-based `kMsgAdminUnlock` for non-root callers (all interactive elevation must go through `BAdminRequest` / `ElevationWindow`), or enforce strict exponential backoff + lockout and disallow Guest/non-active-desktop callers.
- **Same mistake elsewhere:** Check `sudo_server` password verification (`SudoServer.cpp:620-690`) for consistent rate-limiting/backoff.

---

#### P17 — Additional Root File-Handling Races and Symlink Risks in `AccountAdmin.cpp` and `AuthenticationManager.cpp`
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/users/AccountAdmin.cpp:949-957` (`ensure_desktop_link`), `2208` (`delete_account`), `2417` (`write_grant_file`), `2466-2515` (`copy_tree_if_empty`, `copy_file_if_missing`)
  - `distro/desktop/src/servers/registrar/AuthenticationManager.cpp:578-587` (`/etc/shadow` write)
- **Path:**
  1. `copy_tree_if_empty()` (`AccountAdmin.cpp:2466-2492`) runs `/bin/cp -R` as `uid 0` from `/boot/home/config/settings/printers`, and `copy_file_if_missing()` (`2495-2515`) opens files under `/boot/home/config/settings/...` as `uid 0` without `O_NOFOLLOW`.
  2. `ensure_desktop_link()` (`949-957`) calls `symlink()` as `uid 0` inside a user-owned `<home>/Desktop` directory without `openat(..., O_NOFOLLOW)`.
  3. `write_grant_file()` (`2417`) uses non-atomic `fopen("/boot/system/settings/r5-machine-unlock", "w")` instead of `r5_admin_replace_file()`, briefly truncating the file to 0 bytes (causing concurrent `r5_admin_team_is_elevated()` reads to race).
  4. `delete_account()` (`2208`) checks `is_signed_in_name()` (active session only) rather than `is_user_signed_in()` (all signed-in sessions during fast user switching), allowing deletion of a user who is signed in on a background desktop.
  5. `AuthenticationManager.cpp:578-587` creates `/etc/shadow` with `fopen(path, "w")` and only then calls `fchmod(fileno(file), 0600)`, leaving a brief race window where `/etc/shadow` is `0644` (world-readable) if recreated.
- **What is wrong & concrete attack:** A local attacker can race `/etc/shadow` creation during a password change to read password hashes, or exploit symlinks in `/boot/home/config/settings/` during migration/new-user creation, or trigger active-session deletion inconsistency during fast user switching.
- **Proposed fix:**
  - Use `open(..., O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600)` + atomic temp-file `rename()` for `/etc/shadow` and `r5-machine-unlock`.
  - Use `O_NOFOLLOW` / `openat` (or drop `euid` to target user) in `ensure_desktop_link`, `copy_file_if_missing`, and `copy_tree_if_empty` (avoiding `/bin/cp -R` as `uid 0` on user-owned trees).
  - Check `is_user_signed_in()` in `delete_account()`.
- **Same mistake elsewhere:** **P3**, **P5**, **P7**.

---

#### P18 — `BluetoothServer` Allows Unprivileged Users/Guest to Forget and Disconnect Machine-Wide Paired Devices
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/bluetooth/server/BluetoothServer.cpp:652-699`
- **Path:**
  1. `BluetoothServer` runs as `uid 0` and has an admin port (`bluetooth admin`, `260`) for pairing/settings.
  2. However, `BT_MSG_R5_FORGET` (`652-674`) and `BT_MSG_R5_DISCONNECT` (`676-699`) are still handled on the normal unauthenticated `BApplication` port without checking the sender's UID or elevation.
- **What is wrong & concrete attack:** Any standard user or Guest can send `BT_MSG_R5_FORGET` or `BT_MSG_R5_DISCONNECT` to `bluetooth_server`, permanently deleting the administrator's paired Bluetooth devices (keyboards, audio, etc.) or disconnecting them.
- **Proposed fix:** Move `BT_MSG_R5_FORGET` (and optionally `BT_MSG_R5_DISCONNECT` for non-active-session callers) to the `bluetooth admin` port and enforce kernel-named sender / elevation checks.
- **Same mistake elsewhere:** **P9** (`net_server`).

---

#### P19 — `app_server` `r5_screen_change_allowed()` Bypasses the Settings Lock Requirement for Administrator Accounts
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/rest/src/servers/app/ServerApp.cpp:44-68, 3489`
- **Path:**
  1. `AGENTS.md` specifies: *"An administrator also starts locked (owner's choice, 2 Dec 2026)"* and *"Display is a page under System. It stays gray until an administrator opens the lock."*
  2. `r5_screen_change_allowed(team)` (`ServerApp.cpp:44-68`) unconditionally returns `true` for any team whose UID is in `admin`/`wheel` or whose home is `/boot/home`, before ever checking `/boot/system/settings/r5-machine-unlock` (`70-92`).
- **What is wrong & concrete attack:** Any unprivileged/untrusted program running in an administrator's session can change display resolution, refresh rate, and color depth immediately without opening the Settings lock or passing `ElevationWindow`.
- **Proposed fix:** Remove the unconditional `admin`/`wheel`/`/boot/home` bypass in `r5_screen_change_allowed()` so that non-root teams (including administrator sessions) must hold an active elevation grant in `r5-machine-unlock` (or be `uid 0`).
- **Same mistake elsewhere:** Check `r5_admin_is_volume_admin()` callers to ensure services enforcing the Settings lock do not bypass it for non-elevated admin-user processes.

---

#### P20 — `ElevationWindow` Labels Packaged Interpreters as "Verified publisher" With "Yes" as Default Button
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/login/LoginApp.cpp:2811-2843` (`program_origin`)
  - `distro/login/ElevationWindow.cpp:146-152`
- **Path:**
  1. `program_origin()` (`LoginApp.cpp:2811-2843`) classifies any executable inside `/boot/system/bin/` or `/boot/system/apps/` as `"Verified publisher"`.
  2. When a user-supplied script is executed via `/boot/system/bin/python3`, `/bin/sh`, or `/bin/bash`, `ElevationWindow` displays the interpreter as `"Verified publisher"` and sets `fYes` as the default button (`ElevationWindow.cpp:146-152`), so an accidental `Enter` approves it.
- **What is wrong & concrete attack:** A malicious script running under `python3` or `sh` triggers `BAdminRequest::Go()`. The administrator sees `"Verified publisher"` and `fYes` pre-selected as the default button, increasing the likelihood of accidental approval.
- **Proposed fix:** Do not label generic interpreters (`sh`, `bash`, `python*`, `perl`, `ruby`, `env`) as `"Verified publisher"`, and make `fNo` (Cancel) the default button in `ElevationWindow` so accidental `Enter` denies elevation.
- **Same mistake elsewhere:** `AppAccessRequestWindow.cpp` (verify default button is Deny, not Allow always).

---

### Low Findings

#### P21 — Unverified Reply Sender & Unwiped Buffers in `R5Admin.cpp`, Non-Thread-Safe `crypt()`, and Non-Constant-Time `strcmp()` in `multiuser_utils.cpp`
- **Severity:** Low
- **Status:** Verified in code
- **Location:**
  - `distro/admin/R5Admin.cpp:125-135` (`answer`), `337-360` (`r5_admin_send`), `808` (`r5_admin_verify_password`)
  - `distro/rest/src/bin/multiuser/multiuser_utils.cpp:107-127`
- **Path:**
  1. `r5_admin_send()` (`R5Admin.cpp:337-360`) reads the reply from its ephemeral `replyPort` via `read_port_etc()` without verifying that the reply came from the target service's team/UID, and neither `r5_admin_send()` nor `answer()` (`125-135`) wipes `replyBuffer`/`requestBuffer` (which may contain passwords or secrets) before freeing.
  2. `r5_admin_verify_password()` (`R5Admin.cpp:808`) calls non-thread-safe `crypt()` (static internal buffer), which is unsafe if called from multiple threads concurrently.
  3. `multiuser_utils.cpp:107-127` compares password hashes with non-constant-time `strcmp()` and permits empty passwords on installed systems for `su`/`login` when `shadow->sp_pwdp` is empty.
- **What is wrong & concrete attack:** Residual plaintext passwords remain in heap buffers after `r5_admin_send()` / `answer()`; concurrent `r5_admin_verify_password()` calls can corrupt each other's static `crypt()` buffer; `multiuser_utils.cpp` leaks hash-comparison timing.
- **Proposed fix:** Verify reply sender team in `r5_admin_send()` (using the atomic read syscall from **P2**), wipe request/reply buffers with `BSecureBuffer::WipeMemory()` before freeing, guard `crypt()` with a mutex or call `BPasswordHash::Verify()` directly for `$argon2id$` hashes, and use constant-time comparison in `multiuser_utils.cpp`.
- **Same mistake elsewhere:** `AuthenticationManager.cpp` (uses `BPasswordHash::Verify` for Argon2id, which is constant-time; verify legacy crypt fallback).

---

#### P22 — Weak `rand()` Fallback for `fProxySecret` in `KeyStoreServer` and `AppServer`
- **Severity:** Low
- **Status:** Verified in code
- **Location:**
  - `distro/keystore/KeyStoreServer.cpp:170-179`
  - `distro/app_server/AppServer.cpp:112-121`
- **Path:**
  1. Both `KeyStoreServer` and `AppServer` generate a 64-bit `fProxySecret` from `/dev/urandom`, but if opening/reading `/dev/urandom` fails, they fall back to `system_time() ^ find_thread(NULL)` / `rand()`.
- **What is wrong & concrete attack:** If `/dev/urandom` is unavailable at early boot, `fProxySecret` becomes predictable, allowing an attacker to forge internal proxy-tagged messages (`_r5_proxy_secret`) directly to the server's looper.
- **Proposed fix:** Use `BSecurityKit::BRandom::Fill()` and fail closed (refuse to start the proxy / abort) if cryptographic randomness is unavailable, rather than falling back to predictable timestamps.
- **Same mistake elsewhere:** `Registrar.cpp` (check proxy secret generation if applicable).

---

#### P23 — Unwiped Secret Copies in `OldKeyStoreWindow` / `Keyring::Lock()`
- **Severity:** Low
- **Status:** Verified in code
- **Location:**
  - `distro/keystore/OldKeyStoreWindow.cpp:80-84, 133-138`
  - `distro/keystore/Keyring.cpp:125-127`
- **Path:**
  1. `OldKeyStoreWindow` clears `fPassword` via `fPassword->SetText("")`, which frees/reallocates `BTextView`'s internal buffer without wiping the old plaintext bytes.
  2. `Keyring::Lock()` calls `fUnlockKey.MakeEmpty()` and `fData.MakeEmpty()`, which deallocate `BMessage` storage without zeroing secret payloads first (unlike `BSecureBuffer::WipeMessageField()`).
- **What is wrong & concrete attack:** Plaintext passwords and decrypted keyring secrets linger in freed heap memory of `keystore_server` even after the keyring is locked or the recovery dialog closes.
- **Proposed fix:** Call `BSecureBuffer::WipeMessageField()` on all secret fields in `fUnlockKey` and `fData` inside `Keyring::Lock()` and `Keyring::~Keyring()`.
- **Same mistake elsewhere:** `LoginView.cpp`, `LockWindow.cpp`, and `ElevationWindow.cpp` also use `BTextControl` (which inherits `BTextView` non-wiping storage).

---

## Admin-Port Service Audit Table

> **Global Caveat (P2):** Every service using `r5_admin_port_start()` relies on `R5Admin.cpp:141-155` (`get_port_message_info_etc()` followed by `read_port_etc()`). Until **P2** is fixed in `distro/kernel/src/system/kernel/port.cpp` and `R5Admin.cpp`, **every** "checked by kernel-named sender" verdict below is bypassable via the kernel port TOCTOU / `set_port_owner` flaw. The verdicts below reflect each service's own handler logic assuming P2 is fixed.

| Service | Admin Port / Entry Point | Privileged Requests | Verdict | Notes |
| --- | --- | --- | --- | --- |
| **Login** | `r5 login admin` (`distro/login/LoginApp.cpp:604`) | `kMsgAdminCreateAccount`, `DeleteAccount`, `SetPassword`, `SetRole`, `SetAutoLogin`, `SaveSettingsFile`, `SaveDriverSettings`, `ElevateTeam`, `RevokeElevation` | **checked by kernel-named sender** | Enforces `uid == 0` or `r5_admin_team_is_elevated`. **Bugs:** `kMsgAdminGetProfile`/`SetProfile` allow self-edit with root symlink R/W (**P3**); `kMsgAdminUnlock` is an unrestricted password oracle (**P16**); `wireless_networks` saved `0644` (**P10**). |
| **sudo_server** | `sudo_server admin` (`distro/sudo/SudoServer.cpp:774`) + Unix socket (`1210`) | `kMsgSudoStartDriveSetup`, `kMsgSudoRun`, `kMsgSudoAuth` | **checked by kernel-named sender** | Socket uses `SO_PEERCRED`; admin port uses `r5_admin_port_start`. **Bugs:** `kMsgSudoStartDriveSetup` accepts any team in `r5-machine-unlock` (**P11**); single-threaded blocking `recvmsg` DoS (**P15**). |
| **app_server** | `app_server admin` (`distro/app_server/AppServer.cpp:132`) + `ServerApp` (`ServerApp.cpp:3489`) | Desktop switch, lock/unlock desktop, `AS_CREATE_APP` (`Desktop.cpp`), display mode change (`ServerApp.cpp:3489`) | **checked by kernel-named sender** (admin port) / **partially checked** (`ServerApp`) | Admin port requires `uid == 0`. `ServerApp.cpp:44-68` checks `ClientTeam()`, but bypasses the Settings lock for `admin`/`wheel` users (**P19**). |
| **package_daemon** | `package_daemon admin` (`distro/rest/src/servers/package/PackageDaemon.cpp:67`, `Root.cpp:370-495`) | `B_MESSAGE_COMMIT_TRANSACTION` (install/uninstall system packages) | **checked by kernel-named sender** | Non-admin port rejects system-location commits; admin port checks `uid == 0` or `r5_admin_team_is_elevated` (subject to **P4** & **P11**). |
| **print_server** | `print admin` (`distro/rest/src/servers/print/PrintServerApp.R5OS.cpp:101`) | Add/remove/configure system printers (`PrintServerApp.cpp:335-395`, `Scripting.cpp:85-150`) | **checked by kernel-named sender** | Admin port checks `uid == 0` or elevated team; normal port rejects privileged printer mutations. |
| **input_server** | `input_server admin` (`distro/rest/src/servers/input/InputServer.cpp:214, 1323`) | System keyboard/mouse/touchpad settings | **checked by kernel-named sender** (admin port) / **not checked** (`TeamMonitorWindow`) | Admin port checks `uid == 0` or elevated team. **Critical:** `TeamMonitorWindow` (`Ctrl+Alt+Del`) runs in `input_server` (`uid 0`) with no auth (**P1**). |
| **notification_server** | `r5 notif admin` (`distro/notifications/NotificationWindow.cpp:200, 506`) | Reload/apply notification settings, clear system notifications | **checked by kernel-named sender** | Admin port checks `uid == 0` or elevated team; normal notification display is **not privileged**. |
| **power_daemon** | `power admin` (`distro/power/server/power_daemon.cpp:143, 238`) | Shutdown, reboot, suspend, power profile changes | **checked by kernel-named sender** | Admin port checks `uid == 0` or elevated team / active session policy. |
| **bluetooth_server** | `bluetooth admin` (`distro/bluetooth/server/BluetoothServer.cpp:260, 1034`) | Pair, trust, adapter power/discoverable (`admin` port); `BT_MSG_R5_FORGET`, `BT_MSG_R5_DISCONNECT` (normal port `652-699`) | **checked by kernel-named sender** (admin port) / **not checked** (`FORGET`, `DISCONNECT`) | `BT_MSG_R5_FORGET` and `BT_MSG_R5_DISCONNECT` on the normal port lack sender/elevation checks (**P18**). |
| **media_addon_server** | `r5 media admin` (`distro/media/src/servers/media_addon/MediaAddonServer.cpp:271, 1111`) | Latency / driver settings writes | **checked by kernel-named sender** | Admin port checks `uid == 0` or elevated team. |
| **mount_server** | `mount_server admin` (`distro/smb/src/servers/mount/AutoMounter.cpp:701, 1053`) | Auto-mount policy, SMB/archive mount config (`ArchiveMounts.cpp:150-378`) | **checked by kernel-named sender** | Admin port checks `uid == 0` or elevated team. |
| **update_service** | `update_service admin` (`distro/update/server/UpdateService.cpp:227, 275-330`) | Check/stage/apply OS updates | **checked by kernel-named sender** | Admin port checks `uid == 0` or elevated team. |
| **keystore_server** | `r5 keystore admin` (`distro/keystore/KeyStoreServer.cpp:153`) + proxy port (`812-835`) | Session KEK unlock/lock/rekey (`admin` port); key CRUD (`proxy` port) | **checked by kernel-named sender** (admin port) / **partially checked** (proxy port) | Admin port requires `uid == 0` (`Login`). Proxy port resolves UID via kernel-stamped `sender.uid`, but misses `_ValidateAppAccess` on `REMOVE_KEYRING` / `LOCK_KEYRING` / `GET_NEXT_KEYRING` (**P14**) and `AppAccessRequestWindow` is bypassable (**P4**). |
| **net_server** *(no admin port)* | `application/x-vnd.haiku-net_server` (`haiku/src/servers/net/NetServer.cpp:194-289`) | `kMsgConfigureInterface`, `kMsgConfigureResolver`, `kMsgJoinNetwork`, `kMsgLeaveNetwork`, `kMsgAddPersistentNetwork`, `kMsgRemovePersistentNetwork`, `kMsgStartService`/`StopService` | **not checked** | No admin port and no sender/UID check at all (**P9**). |
| **registrar** *(proxy port)* | `Registrar.cpp:368-393, 605-639` + `AuthenticationManager.cpp` | `B_REG_REGISTER_MESSAGE_RUNNER`, `B_REG_UNREGISTER_MESSAGE_RUNNER`, `B_REG_SET_MESSAGE_RUNNER_PARAMS`, account/auth operations | **checked by kernel-named sender** (auth) / **not checked** (message runners) | `AuthenticationManager` enforces `sender.uid == 0` on user/group mutations; `MessageRunner` allows cross-team `uid=0` delivery and unauthenticated runner cancellation (**P6**). |

---

## Verification Tests (QEMU / VirtualBox With a Standard Account)

Each test below should be run in QEMU (or VirtualBox for Test 5) with one administrator account and one signed-in **standard account** (plus Guest where noted):

1. **Test P1 (Sign-in / Lock / Standard `Ctrl+Alt+Del`):**
   - On the Sign-in screen (no user logged in), press `Ctrl+Alt+Del`: verify `TeamMonitorWindow` does **not** appear.
   - Lock an active session and press `Ctrl+Alt+Del`: verify `TeamMonitorWindow` does **not** appear.
   - Signed in as a standard user, press `Ctrl+Alt+Del`: verify **Open Terminal** is absent (or launches a Terminal with `id -u` == standard UID, never `0`), and attempting to kill `Login` or a `uid 0` server fails.
2. **Test P2 (Kernel Port Isolation & Atomic Read):**
   - As a standard user, run a small test binary that enumerates ports of `Login` (`r5 login admin`) and `sudo_server` (`sudo_server admin`) via `get_next_port_info()`, then calls `read_port_etc()`, `get_port_message_info_etc()`, `set_port_owner()`, `close_port()`, and `delete_port()` on them. Verify every call returns `B_NOT_ALLOWED` (or `B_PERMISSION_DENIED`) and that `Login` / `sudo_server` remain healthy.
3. **Test P3 & P5 (Symlink Resistance in Profile & VirtualBox Shares):**
   - As a standard user, symlink `~/config/settings/r5-account/picture` to `/boot/system/settings/etc/shadow` and call `kMsgAdminGetProfile` and `kMsgAdminSetProfile`: verify both fail with an error, no shadow contents are returned, and `/boot/system/settings/etc/shadow` retains `root:root` ownership and `0600` mode.
   - In VirtualBox with a shared folder configured, symlink `~/Desktop/VBox Share` to a root-owned test file, sign out and back in: verify the root-owned file is unchanged (`root:root`) and not `chown`ed.
4. **Test P4 (Synthetic Input Rejection on `ElevationWindow` & `AppAccessRequestWindow`):**
   - Signed in as an administrator (lock closed), run a test program that opens `BAdminRequest::Go()` and posts synthetic `B_KEY_DOWN` messages (`bytes=" "`, `raw_char='a'`, and `B_TAB`+`B_OPTION_KEY`) to `ElevationWindow`: verify the dialog ignores them and does not grant elevation. Repeat against `AppAccessRequestWindow`.
5. **Test P6 (`registrar` `BMessageRunner` Isolation):**
   - As a standard user, attempt to register a `BMessageRunner` targeting a `uid 0` service's port and attempt to unregister runner tokens `1..50`: verify `registrar` returns `B_NOT_ALLOWED` and `Login`'s `fElevationRunner` continues revoking grants on lock/quit.
6. **Test P7, P8, P9, P10, P11, P12 (High-Severity Regression Suite):**
   - **P7:** Verify `/tmp` has sticky bit (`1777`) and session log is in a `0700` root directory (or rejects symlinks).
   - **P8:** As Guest, launch a background process with `argv[0] = "kernel_team"`, log out, and verify via `ps` from another session that the process was terminated.
   - **P9 & P10:** As a standard user, send `kMsgConfigureResolver` to `net_server` (must fail with `B_NOT_ALLOWED`) and `cat /boot/system/settings/network/wireless_networks` (must fail with `Permission denied`, mode `0600`).
   - **P11:** Unlock Settings for Display, then from Settings' team send `kMsgSudoStartDriveSetup` to `sudo_server` without a DriveSetup confirmation (must be denied).
   - **P12:** At the Sign-in and Lock screens, press `PrtScr` and verify `screenshot-cli` is not launched.

---

## Audit Coverage Log

### Files Read (`read`)
- `AGENTS.md` (full)
- `docs/MULTIUSER.md` (lines 1–300)
- `docs/LIBR5.md` (lines 1–300, 825–930)
- `distro/kernel/src/system/kernel/port.cpp` (lines 1–400, 665–710, 1050–1979)
- `distro/kernel/src/system/libroot/posix/crypt/crypt.cpp` (lines 1–120)
- `distro/admin/R5Admin.h` (lines 1–250)
- `distro/admin/R5Admin.cpp` (full, lines 1–1513)
- `distro/login/LoginApp.h` (full)
- `distro/login/LoginApp.cpp` (full, lines 1–3174)
- `distro/login/ElevationWindow.cpp` (full, lines 1–679)
- `distro/login/LockWindow.cpp` (full, lines 1–485)
- `distro/login/LoginWindow.cpp` (full, lines 1–92)
- `distro/login/LoginView.cpp` (full, lines 1–1261)
- `distro/login/DesktopWindow.cpp` (full, lines 1–110)
- `distro/login/R5Desktop.cpp` (full, lines 1–343)
- `distro/login/TrayApp.cpp` (full, lines 1–67)
- `distro/login/main.cpp` (full, lines 1–15)
- `distro/login/SessionLog.h` (full, lines 1–51)
- `distro/login/DriverAdmin.cpp` (full, lines 1–158)
- `distro/login/DriverSettingsAdmin.cpp` (lines 1–250)
- `distro/users/HomeLock.cpp` (full, lines 1–140)
- `distro/users/AccountAdmin.h` (full, lines 1–160)
- `distro/users/AccountAdmin.cpp` (full, lines 1–3398)
- `distro/settings/AccountDialogs.cpp` (targeted grep + lines 120–160)
- `distro/settings/AccountsModule.cpp` (targeted grep)
- `distro/rest/src/bin/multiuser/multiuser_utils.cpp` (full, lines 1–211)
- `distro/desktop/src/servers/registrar/AuthenticationManager.cpp` (full, lines 1–1446)
- `distro/desktop/src/servers/registrar/Registrar.cpp` (lines 315–455, 595–826)
- `haiku/src/servers/registrar/MessageRunnerManager.cpp` (lines 100–360, 420–620)
- `distro/desktop/src/kits/interface/Window.cpp` (`_HandleKeyDown`, `B_KEY_DOWN`, `B_PRINT_KEY`)
- `distro/desktop/src/kits/interface/Button.cpp` (`BButton::KeyDown`)
- `distro/sudo/SudoServer.cpp` (full, lines 1–1327)
- `distro/app_server/AppServer.cpp` (admin port + proxy secret)
- `distro/rest/src/servers/app/ServerApp.cpp` (lines 1–110, 3480–3500)
- `distro/rest/src/servers/package/PackageDaemon.cpp` (admin port) and `Root.cpp` (lines 370–495)
- `distro/rest/src/servers/print/PrintServerApp.R5OS.cpp`, `PrintServerApp.cpp` (lines 335–395), `PrintServerApp.R5.cpp`, `PrintServerApp.Scripting.cpp` (lines 85–150)
- `distro/rest/src/servers/input/InputServer.cpp` (lines 214, 1323+)
- `haiku/src/add-ons/input_server/devices/keyboard/KeyboardInputDevice.cpp` (lines 310–360)
- `haiku/src/add-ons/input_server/devices/keyboard/TeamMonitorWindow.cpp` (lines 150–240, 254–394, 465–510)
- `distro/notifications/NotificationWindow.cpp` (lines 200, 506+)
- `distro/power/server/power_daemon.cpp` (lines 143, 238+)
- `distro/bluetooth/server/BluetoothServer.cpp` (lines 260, 635–725, 860–990, 1034+)
- `distro/media/src/servers/media_addon/MediaAddonServer.cpp` (lines 271, 1111+)
- `distro/smb/src/servers/mount/AutoMounter.cpp` (lines 701, 1053+) and `ArchiveMounts.cpp` (lines 150–378)
- `distro/update/server/UpdateService.cpp` (lines 227, 275–330)
- `haiku/src/servers/net/NetServer.cpp` (lines 194–290)
- `distro/rest/src/kits/network/libnetapi/NetworkSettings.cpp` (lines 70–130, 400–460, 710–760)
- `distro/vbox-guest/r5-vbox-shares.sh` (full, lines 1–83)
- `distro/keystore/KeyStoreServer.cpp` (full, lines 1–1749)
- `distro/keystore/AppAccessRequestWindow.cpp` (full, lines 1–221)
- `distro/keystore/KeyStoreCrypto.cpp` (full, lines 1–1009)
- `distro/keystore/Keyring.cpp` (full, lines 1–531)
- `distro/keystore/OldKeyStoreWindow.cpp` (full, lines 1–144)
- `distro/keystore/KeyRequestWindow.cpp` (full, lines 1–231)
- `distro/security/R5Security.h` (full, lines 1–200)
- `distro/security/PasswordHash.cpp` (full, lines 1–445)
- `distro/security/SealedData.cpp` (full, lines 1–380)
- `distro/security/SecureBuffer.cpp` (full, lines 1–240)
- `distro/security/Random.cpp` (full, lines 1–83)
- `distro/security/Ed25519.cpp` (full, lines 1–65)

### Paths Not Followed to Their End (`not checked`)
- **Monocypher 4.0.2 implementation (`distro/security/monocypher/`):** `not checked` — explicitly excluded by the audit brief ("do not audit monocypher itself").
- **Kernel VFS / BFS permission enforcement, `setuid`/`exec` credential transitions, and `/tmp` mount flags:** `not checked` — out of scope for the IPC/service audit; only `port.cpp` and `geteuid()` checks in `user_debugger.cpp`/`team.cpp` were inspected.
- **`launch_daemon` message handlers:** `not checked` — not on the `r5_admin_port_start` list; should be audited in a follow-up for any `BMessage` handlers reachable via **P6** (`registrar` `BMessageRunner`).
- **`DriveSetup` and `Installer` internal UI/disk-write paths:** `not checked` — only the elevation entry point (`sudo_server` `kMsgSudoStartDriveSetup`, **P11**) and `WorkerThread.cpp:1758-1762` (`wireless_networks` copy) were checked.
- **`screenshot-cli` runtime behavior when launched as `uid 0`:** `not checked` — verified that `Window.cpp:3844-3855` launches it from `Login` (`uid 0`, **P12**), did not read `screenshot-cli`'s own file-writing code.
- **`update_service` manifest/Ed25519 verification & package staging:** `not checked` — only the admin-port sender check (`UpdateService.cpp:275-330`) and `Ed25519.cpp` wrapper were read.
- **`registrar` non-auth, non-runner handlers (roster broadcast, MIME, shutdown):** `not checked` — only `AuthenticationManager.cpp` and `MessageRunner` paths in `Registrar.cpp` were audited end-to-end.
- **Other `Settings` add-on UIs (`distro/settings/` beyond `AccountDialogs.cpp` / `AccountsModule.cpp`):** `not checked` — security boundary is enforced on the service/admin-port side rather than client UI.
