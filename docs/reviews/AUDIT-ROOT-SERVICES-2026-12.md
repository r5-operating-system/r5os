<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Deep Security Audit: System Services Running as Root (`uid 0`) Acting for a Person

- **Target:** `origin/main` (`6ad037b049`) of `r5-operating-system/r5os`
- **Date:** 2026-12-09
- **Mode:** Review only. No code was modified, no build was run, no PR was opened, and nothing was posted on GitHub.
- **Threat Model:** A signed-in standard user (or Guest), or an unprivileged program run by that user (or by the non-root administrator `user` without an elevation prompt), interacting with `uid 0` system services, their windows, their IPC ports, their add-ons, and the files they read or write.
- **Severity rubric:**
  - **Critical:** Arbitrary `uid 0` (root) code execution, reading/writing arbitrary system files or another person's private data, or stealing another person's/lock-screen credentials.
  - **High:** Cross-user data leakage, unauthenticated control of another person's session/devices, or root UI/process launch without full direct shell.
  - **Medium:** Local information disclosure of transient data, system-service DoS, or defense-in-depth privilege gaps.
  - **Low:** Minor hardening or non-security-critical edge cases.

---

## Overlap With Prior Audits & Open Work (Not Counted as New)

The following issues were already audited on 9 December 2026 or are already being fixed on open branches, and are **not** counted in the new findings below:

- **Accounts & Privilege Audit (`docs/reviews/AUDIT-ACCOUNTS-PRIVILEGE-2026-12.md`, P1–P23) & PR #5110 (`r5/accounts-privilege-audit`):** `TeamMonitorWindow` (`Ctrl+Alt+Del` root Terminal/kill, P1), kernel port ACL/TOCTOU (P2), `AccountAdmin` profile symlinks (P3/P17), `r5_admin_input_filter` bypass (P4), `r5-vbox-shares.sh` symlink `chown` (P5), `registrar` `BMessageRunner` spoofing (P6), `/tmp/r5-session.log` (P7), `stop_teams_of_uid` (P8), `net_server` unauthenticated commands & world-readable Wi-Fi passwords (P9/P10), `r5-machine-unlock` scope (P11), `PrtScr` root `screenshot-cli` (P12), `keystore_server` (P13/P14/P22), `sudo_server` DoS (P15), `kMsgAdminUnlock` oracle (P16), `bluetooth_server` forget/disconnect (P18), `app_server` `r5_screen_change_allowed` (P19).
- **Kernel User-Boundary Audit (`docs/reviews/AUDIT-KERNEL-USER-BOUNDARY-2026-12.md`, K1–K15):** Kernel syscalls, `devfs`, GPU ioctls, `arp_control`, FAT ioctls. *(Note: that report flagged `BluetoothServer.cpp:1334` reading `/boot/home/config/settings/kernel/drivers/h2generic` as a userspace follow-up; it is noted under R12 below.)*
- **Network & Radio Input Audit (`docs/reviews/AUDIT-NETWORK-RADIO-INPUT-2026-12.md`, N1–N18) & PR #5111 (`claude/network-audit-fixes-fedc90`):** `airplay_server` RTSP/ALAC/UAF (N1–N3, N5, N10), `bluetooth_server` HID/SMP (N4, N8), `smbfs` (N7, N14), `print_server` IPP/UDP 631/TLS (N9, N11, N12, N18), `net_server` mDNS/SLAAC (N13, N17), `update_service` (N18).
- **Installer & Recovery Audit (`docs/reviews/AUDIT-INSTALLER-RECOVERY-2026-12-09.md`, A1–A16):** Recovery partition lock bypass via `mount_server` (`MountArchivedVisitor`, A7) and `Installer`/`Recovery` root paths.
- **PR #5116 (`claude/server-alerts-desktop-24d222`):** Adding `media_server` and `package_daemon` to `r5_is_shared_ui_service()` so their alerts appear on the shown desktop.
- **Sibling print-dialogs / Print To File work:** Moving `Print To File`'s root `BFilePanel` (`haiku/src/add-ons/print/transports/print_to_file/FileSelector.cpp:70`) and print setup dialogs to the person's process. *(New print findings in R4 and R17 cover separate issues: `print_addon_server` arbitrary `load_add_on` via path traversal, `Transport::Scan` user add-on loading, and world-readable queued spool files.)*

---

## Executive Summary

| Severity | Count | Findings |
| --- | ---: | --- |
| **Critical** | 11 | R1, R2, R3, R4, R5, R6, R7, R8, R9, R10, R11 |
| **High** | 5 | R12, R13, R14, R15, R16 |
| **Medium** | 3 | R17, R18, R19 |
| **Low** | 0 | — |
| **Total** | **19** | All 19 **Verified in code** on `origin/main` (`6ad037b049`) |

Six systemic root causes account for nearly all 19 findings:
1. **Unrestricted `load_add_on()` in `uid 0` services (R1, R4, R8):** `app_server` (`AS_SET_DECORATOR`, `AS_PREVIEW_DECORATOR`, `AS_SET_CONTROL_LOOK`), `print_addon_server` (`PrinterDriverAddOn`), `print_server` (`Transport::Scan`), `libprint` (`Transport`), `media_addon_server` (`AddAddOnDirectories`, `vst_host`), `screen_blanker` (`ScreenSaverRunner`), and `BTranslatorRoster::Default()` (called by `Login` and `PDFWriter`) load shared libraries from caller-supplied paths or from `/boot/home/config/{non-packaged/,}add-ons` as `uid 0`.
2. **Legacy Haiku daemons running as `uid 0` without sender verification (R2, R3, R4, R7, R9, R11, R15, R16):** `launch_daemon` trusts a client-supplied `"user"` field; `input_server` (`CommandExecutor`, `IS_ACQUIRE_INPUT`, `IS_GET_KEY_INFO`, `AddOnManager`) has no sender or active-desktop checks; `registrar` `MIMEManager` lets any user hijack global `app_hint`/`preferred_app` entries; `mount_server` exposes `NetworkShares` and volume mount/unmount on its public port.
3. **`uid 0` services spawning interactive applications or scripts as `uid 0` (R2, R3, R5, R6, R8, R14):** `debug_server` spawns `Debugger` as `uid 0`; `package_daemon` runs `post_install_scripts` and `useradd`/`groupadd` as `uid 0` for home packages; `shortcut_catcher` runs arbitrary commands as `uid 0`; `screen_saver` launches `screen_blanker` as `uid 0`; `notification_server` remains an on-demand `uid 0` service that launches `OnClickApp`/`OnClickFile`.
4. **Symlink-following writes by `uid 0` inside user-owned homes (R10):** `bluetooth_audio` (`AudioSettings.cpp`) writes inside the active standard/Guest user's `~/config/settings/Media/` as `uid 0` without `O_NOFOLLOW`; `input_server`, `media_server`, `media_addon_server`, `mount_server`, and `notification_server` do the same in `/boot/home/config/settings/`.
5. **Cross-user data sharing in global `uid 0` services (R11, R13, R16, R17):** `registrar` shares `RecentDocuments`/`RecentFolders`/`RecentApps` globally; `mount_server` mounts SMB shares globally as `uid 0`; `midi_server` and `media_server` share routing globally; `print_server` leaves adopted spool files at user umask (`0644`).
6. **Scriptable `uid 0` UI windows bypassing local-origin guards (R12):** `bluetooth_server`'s `PasskeyWindow` accepts `kMsgPair` from any local team and then stamps `r5_admin_mark_local()` onto its reply to `BluetoothServer`.

---

## Detailed Findings

### Critical Findings

#### R1 — `app_server` Loads Arbitrary Shared Libraries as `uid 0` via `AS_SET_DECORATOR` / `AS_PREVIEW_DECORATOR` and `AS_SET_CONTROL_LOOK`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `haiku/src/servers/app/ServerApp.cpp:653-690` (`AS_SET_DECORATOR`, `AS_SET_CONTROL_LOOK`)
  - `distro/desktop/src/servers/app/Window.cpp:1525-1534` (`Window::SetDecoratorSettings` -> `PreviewDecorator`)
  - `distro/desktop/src/servers/app/decorator/DecorManager.cpp:220-238, 276-282, 312-350` (`PreviewDecorator`, `SetDecorator`, `_LoadDecor`)
  - `distro/desktop/src/servers/app/DesktopSettings.cpp:997-1003` (`DesktopSettingsPrivate::SetControlLook`)
  - `haiku/src/kits/interface/InterfaceDefs.cpp:1544-1560` (`_init_interface_kit_`)
- **Step-by-step path:**
  1. **Decorator path:** Any unprivileged GUI process (standard user or Guest) sends `AS_SET_DECORATOR` (`ServerApp.cpp:653`) or `AS_SET_DECORATOR_SETTINGS` with `"preview"` (`Window.cpp:1531`) containing an attacker-controlled file path (e.g., `/tmp/evil.so` or `~/evil.so`).
  2. `ServerApp` calls `gDecorManager.SetDecorator(path, fDesktop)` (`ServerApp.cpp:661`) or `gDecorManager.PreviewDecorator(path, this)` (`Window.cpp:1531`), both of which call `DecorManager::_LoadDecor(path, error)` (`DecorManager.cpp:312`).
  3. `_LoadDecor()` checks only that the entry exists (`BEntry(_path.String(), true)`, line 319) and immediately calls `load_add_on(path.Path())` at `DecorManager.cpp:326` inside `app_server` (`uid 0`). ELF `.init_array` / C++ static constructors execute as `uid 0` before `R5_DECORATOR_ABI_SYMBOL` is checked at line 338.
  4. **ControlLook path:** Any unprivileged process sends `AS_SET_CONTROL_LOOK` (`ServerApp.cpp:677`) with `path = "/tmp/evil.so"`. `DesktopSettingsPrivate::SetControlLook()` (`DesktopSettings.cpp:997`) stores it with no validation. Whenever any `uid 0` GUI service (`debug_server`, `print_server`, `bluetooth_server`, `mount_server`, `registrar`, `package_daemon`) initializes its Interface Kit context on that desktop, `_init_interface_kit_()` (`InterfaceDefs.cpp:1544-1548`) calls `get_control_look(path)` and executes `load_add_on(path.String())` as `uid 0`.
- **What is wrong & concrete attack:** Neither `AS_SET_DECORATOR`, `PreviewDecorator`, nor `AS_SET_CONTROL_LOOK` restricts paths to root-owned system add-on directories. A signed-in standard user or Guest compiles a small shared library with a `__attribute__((constructor))` function, passes its path via `AS_SET_DECORATOR` (or `AS_SET_CONTROL_LOOK`), and immediately obtains arbitrary code execution inside `app_server` as `uid 0`.
- **Proposed fix:**
  - Keep decorator and ControlLook selection inside `app_server`, but strictly restrict `_LoadDecor()` and `SetControlLook()` to root-owned files directly inside `/boot/system/add-ons/decorators/` and `/boot/system/add-ons/control_look/` (reject `/`, `..`, symlinks, and any file not owned by `uid 0` or writable by group/other, using `openat(..., O_NOFOLLOW)` + `fstat()` before `load_add_on()`).
  - Additionally, in `_init_interface_kit_()` (`InterfaceDefs.cpp:1544`), when `geteuid() == 0`, ignore any ControlLook path outside `/boot/system/add-ons/control_look/`.
  - **Same mistake elsewhere (Rule 5):** R4 (`print_addon_server`, `print_server`, `libprint`), R8 (`media_addon_server`, `vst_host`, `screen_blanker`, `BTranslatorRoster::Default()`).

---

#### R2 — `launch_daemon` Trusts Client-Supplied `"user"` Field and Loads User-Writable Launch Files as `uid 0`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/rest/src/servers/launch/LaunchDaemon.cpp:529-549` (`fUserMode` reading `B_FIND_PATHS_USER_ONLY` while running as `uid 0`)
  - `distro/rest/src/servers/launch/LaunchDaemon.cpp:650-671, 703-727, 952-1004, 1421-1430` (`MessageReceived`, `kMsgEventTriggered`, `_HandleStopLaunchJob`, `_HandleLaunchSession`, `_GetUserID`)
  - `distro/rest/data/launch/user:14-75, 121-150` (`target desktop`, `user-bootscript`, `target recovery`, `target installer`)
- **Step-by-step path:**
  1. **User-writable launch files loaded as `uid 0` at boot:** `autologin` starts the user-mode `launch_daemon` (`fUserMode == true`) as `uid 0` (`root`). Because `uid 0`'s home resolves to `/boot/home` (owned by `user`, not `root`), `LaunchDaemon.cpp:536-549` calls `BPathFinder::FindPaths(..., B_FIND_PATHS_USER_ONLY, paths)` and `_ReadPaths(paths)`, loading every launch definition under `/boot/home/config/data/launch`, `/boot/home/config/non-packaged/data/launch`, and `/boot/home/config/settings/launch` and launching those jobs as `uid 0`.
  2. **Spoofed `"user"` field on IPC:** `LaunchDaemon::_GetUserID(BMessage* message)` (`LaunchDaemon.cpp:1421-1430`) reads `uid_t user = (uid_t)message->GetInt32("user", -1);` directly from the untrusted `BMessage` (and checks `user < 0`, which is always false on unsigned `uid_t`).
  3. **Arbitrary root target/job/session launch:** Any standard user or Guest sends `B_LAUNCH_TARGET` (`650`) with `"user" = 0` and `"name" = "desktop"`, `"installer"`, or `"recovery"` (or `B_LAUNCH_JOB` for `user-bootscript`, `x-vnd.Haiku-Installer`, `x-vnd.R5-Recovery`), causing the `uid 0` `launch_daemon` to launch `Tracker`, `Deskbar`, `/bin/sh /boot/home/config/settings/boot/UserBootscript`, `Installer`, or `Recovery` as `uid 0`. Similarly, `B_LAUNCH_SESSION` (`984-1004`, comment `// TODO: we'd actually need to know the uid of the sender`) lets any standard user spawn a `launch_daemon` session as `root` or as the administrator `user`.
  4. **Service kill & raw pointer dereference:** `B_STOP_LAUNCH_JOB` (`952-980`) lets any user stop any system service (`Login`, `sudo_server`, `package_daemon`, `registrar`), and `kMsgEventTriggered` (`703-727`) reads a raw `Event*` pointer directly from the `BMessage` (`(Event*)message->GetPointer("event")`, line 711), crashing PID 2 (`launch_daemon`) on demand.
- **What is wrong & concrete attack:** Any standard user or Guest can send a single `BMessage` (`B_LAUNCH_TARGET` with `"user"=0, "name"="installer"` or `"recovery"`, or `B_LAUNCH_SESSION` with `"user"=0, "login"="root"`) to `launch_daemon` to launch root GUI tools or a root session. Separately, the non-root `user` account can drop a launch file into `/boot/home/config/settings/launch/` for persistent `uid 0` execution on every boot without any elevation prompt.
- **Proposed fix:**
  - In `LaunchDaemon.cpp:529-549`, when `geteuid() == 0`, never read `B_FIND_PATHS_USER_ONLY` launch directories.
  - Replace `_GetUserID(BMessage*)` with kernel-verified sender identity (`get_port_message_info_etc()` / `libr5admin` admin port) and refuse `B_LAUNCH_TARGET`, `B_STOP_LAUNCH_TARGET`, `B_LAUNCH_JOB`, `B_ENABLE_LAUNCH_JOB`, `B_STOP_LAUNCH_JOB`, `B_LAUNCH_SESSION`, and `B_REGISTER_SESSION_DAEMON` from any non-root sender (except unprivileged read-only queries).
  - Mark internal `kMsgEventTriggered` messages with `r5_admin_mark_local()` and reject external ones.
  - Remove or disarm `user-bootscript` and `target desktop` from the `uid 0` `data/launch/user` file (since `r5-desktop` starts user desktops).
  - **Same mistake elsewhere (Rule 5):** `distro/rest/src/servers/input/InputServer.cpp` (R7, R15), `haiku/src/servers/print_addon/PrintAddOnServerApplication.cpp` (R4), `distro/smb/src/servers/mount/AutoMounter.cpp` (R11).

---

#### R3 — `input_server` `shortcut_catcher` Executes Arbitrary Commands as `uid 0` via Unauthenticated `CommandExecutor` Port and `shortcuts_settings`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `haiku/src/add-ons/input_server/filters/shortcut_catcher/ShortcutsServerFilter.cpp:31-48` (loads `B_USER_SETTINGS_DIRECTORY/shortcuts_settings` as `uid 0`)
  - `haiku/src/add-ons/input_server/filters/shortcut_catcher/CommandExecutor.cpp:69-88` (`CommandExecutor::MessageReceived`)
  - `haiku/src/add-ons/input_server/filters/shortcut_catcher/CommandActuators.cpp:181-199, 316-390` (`LaunchCommandActuator`, `SendMessageCommandActuator`)
  - `haiku/src/add-ons/input_server/filters/shortcut_catcher/ParseCommandLine.cpp:312-343` (`LaunchCommand`)
- **Step-by-step path:**
  1. `input_server` (`uid 0`) loads `/boot/system/add-ons/input_server/filters/shortcut_catcher` at boot.
  2. `ShortcutsServerFilter` starts a `BLooper("Shortcuts commands executor")` (`CommandExecutor`) inside `input_server` (`uid 0`) and reads `/boot/home/config/settings/shortcuts_settings` (owned by `user`, not `root`).
  3. `CommandExecutor::MessageReceived()` (`CommandExecutor.cpp:69-88`) handles `B_KEY_DOWN` / `B_UNMAPPED_KEY_DOWN` from **any team** with zero sender verification. It extracts the archived `BMessage` `"act"` and calls `instantiate_object(&actuatorMessage)` (`78-79`), then calls `actuator->KeyEventAsync(message, asyncData)` (`84`).
  4. When `"act"` archives a `LaunchCommandActuator`, `KeyEventAsync()` calls `LaunchCommand(fArgv, fArgc)` (`CommandActuators.cpp:187` -> `ParseCommandLine.cpp:312-343`), which calls `be_roster->Launch(&ref, argc - 1, &argv[1])` **as `uid 0`**. When `"act"` archives a `SendMessageCommandActuator`, it sends any attacker-chosen `BMessage` to any signature **as `uid 0`**. Furthermore, `instantiate_object()` honors an `"add_on"` field if present, loading arbitrary shared libraries as `uid 0`.
  5. Additionally, configured shortcuts in `shortcuts_settings` fire on any desktop, including the Sign-in and Lock screens.
- **What is wrong & concrete attack:** Any standard user or Guest finds `input_server`'s `"Shortcuts commands executor"` port and sends a `B_KEY_DOWN` message containing an archived `LaunchCommandActuator` with `argv = ["/bin/sh", "-c", "..."]` and `"adata" = NULL`. `input_server` (`uid 0`) immediately executes the command as `uid 0`. Independently, `user` can edit `/boot/home/config/settings/shortcuts_settings` and press the hotkey to run any command as `uid 0`.
- **Proposed fix:**
  - Move shortcut execution out of `input_server` (`uid 0`) into a per-user desktop helper (started by `r5-desktop` as the signed-in user's UID) that receives only key events forwarded to the active user's desktop, or remove `shortcut_catcher` from `uid 0` `input_server` until a per-user shortcut daemon exists.
  - Never call `instantiate_object()` on untrusted messages in a `uid 0` looper, and never call `be_roster->Launch()` from `input_server` (`uid 0`).
  - **Same mistake elsewhere (Rule 5):** `ScreenSaverFilter` (`input_server`, R8), `TeamMonitorWindow` (`input_server`, already P1), `DebugServer` (R5), `NotificationView` (R14).

---

#### R4 — `print_addon_server` (`uid 0`) Loads Arbitrary Shared Libraries via Path Traversal; `print_server` and `libprint` Load User Add-Ons as `uid 0`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `haiku/src/servers/print_addon/PrintAddOnServerApplication.cpp:25-190` (`MessageReceived`, `AddPrinter`, `ConfigPage`, `ConfigJob`, `DefaultSettings`, `TakeJob`)
  - `haiku/src/kits/print/PrinterDriverAddOn.cpp:24-36, 159-179` (`PrinterDriverAddOn`, `FindPathToDriver`)
  - `distro/rest/src/servers/print/PrintServerApp.cpp:117-118` + `haiku/src/servers/print/Transport.cpp:125` (`Transport::Scan`)
  - `haiku/src/libs/print/libprint/Transport.cpp:45-68` (`Transport::Transport`)
- **Step-by-step path:**
  1. `print_server` (`uid 0`, started at boot by `distro/print/launch/print_server`) spawns `print_addon_server` (`application/x-vnd.Haiku-print_addon_server`), which also runs as `uid 0`.
  2. `PrintAddOnServerApplication::MessageReceived()` (`PrintAddOnServerApplication.cpp:25-51`) accepts `kMessageAddPrinter`, `kMessageConfigPage`, `kMessageConfigJob`, `kMessageDefaultSettings`, and `kMessageTakeJob` from **any team** with zero sender check, reading `driver` directly from the `BMessage`.
  3. Each handler constructs `PrinterDriverAddOn addOn(driver)` (`PrinterDriverAddOn.cpp:24`), which calls `FindPathToDriver(driver, &path)` (`159-179`) — searching `B_USER_NONPACKAGED_ADDONS_DIRECTORY/Print`, `B_USER_ADDONS_DIRECTORY/Print`, and `B_SYSTEM_*` via `BPath::Append(driver)` with **no check for `/` or `..`** — and immediately calls `::load_add_on(path.Path())` (`35`) as `uid 0`.
  4. Independently, `print_server` (`PrintServerApp.cpp:117-118`) scans `B_USER_NONPACKAGED_ADDONS_DIRECTORY/Print/transport` and `B_USER_ADDONS_DIRECTORY/Print/transport` (`/boot/home/config/...`, owned by `user`) and calls `::load_add_on()` (`Transport.cpp:125`) as `uid 0`.
  5. Likewise, `libprint`'s `Transport::Transport()` (`haiku/src/libs/print/libprint/Transport.cpp:45-68`), executed inside `print_addon_server` (`uid 0`), searches `B_USER_*ADDONS_DIRECTORY/Print/transport` first with no `..` check and calls `load_add_on()` as `uid 0`.
- **What is wrong & concrete attack:** Any signed-in standard user or Guest compiles a shared library at `/tmp/evil.so` and sends a single `kMessageDefaultSettings` `BMessage` to `application/x-vnd.Haiku-print_addon_server` with `driver = "../../../../../tmp/evil.so"` and `folder = "/tmp"`. `print_addon_server` resolves the path and calls `load_add_on("/tmp/evil.so")` as `uid 0`, executing the attacker's constructor as root. Separately, `user` can drop a transport `.so` into `/boot/home/config/non-packaged/add-ons/Print/transport/` for `uid 0` execution in `print_server`.
- **Proposed fix:**
  - Restrict `PrintAddOnServerApplication` to accept requests only over a `libr5admin` admin port from `uid 0` (`print_server`), or run driver/dialog add-on execution in the user's own process (as planned for print dialogs / Print To File) and drop `print_addon_server` privileges for non-device drivers.
  - In `PrinterDriverAddOn::FindPathToDriver()`, `PrintServerApp.cpp:117-118`, and `libprint/Transport.cpp:45-68`, when running as `uid 0`, search **only** `B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY` and `B_SYSTEM_ADDONS_DIRECTORY`, reject any driver/transport name containing `/` or `..`, and verify root ownership before `load_add_on()`.
  - **Same mistake elsewhere (Rule 5):** R1 (`DecorManager`, `ControlLook`), R8 (`media_addon_server`, `vst_host`, `screen_blanker`, `BTranslatorRoster::Default()`).

---

#### R5 — `debug_server` (`uid 0`) Launches `Debugger` as `uid 0` for Any Crashing User Process and Writes Reports/Cores to `/boot/home/Desktop`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/rest/src/servers/debug/DebugServer.cpp:161-174` (`action_for_team` reads `/boot/home/config/settings/system/debug_server/settings`)
  - `distro/rest/src/servers/debug/DebugServer.cpp:661-780` (`TeamDebugHandler::_EnterDebugger`: `load_image` at line 768, `be_roster->IsRunning(kDebuggerSignature)` handover at lines 697-709)
  - `distro/rest/src/servers/debug/DebugServer.cpp:791-853` (`TeamDebugHandler::_WriteCoreFile`)
  - `distro/rest/src/servers/debug/DebugServer.cpp:934-949` (`DebugWindow` shown on crashing user's desktop)
  - `distro/rest/src/servers/debug/DebugServer.cpp:1189-1221` (`_IsAppServer`, `_IsInputServer`, `_IsRegistrar`, `_IsGUIServer`)
  - `haiku/src/servers/debug/DebugWindow.h:22` (`#define HANDOVER_USE_DEBUGGER 1`)
- **Step-by-step path:**
  1. A signed-in standard user or Guest runs any program that crashes (e.g., dereferencing NULL or `kill -SEGV`).
  2. `debug_server` (`uid 0`) catches the kernel debug event, waits for the crashing user's desktop (`r5_wait_for_owner_desktop`, line 934), and opens `DebugWindow` (`941-945`) offering **Terminate**, **Save report**, **Debug**, and **Write core file**.
  3. Clicking **Debug** calls `_EnterDebugger(false)` (`661-780`), which prepares a debugger handover (`670`) and executes `load_image(argc, argv, (const char**)environ)` (`768`) to launch `/boot/system/apps/Debugger --team <fTeam>` **inheriting `debug_server`'s `uid 0` (root) identity**.
  4. The resulting `Debugger` window opens directly on the standard user's desktop running as `uid 0`. From it, the user can use `Debugger`'s `BFilePanel` (Save report / Save core / Open) to read or overwrite any file on disk as root, or attach to any `uid 0` or other-user team (`Login`, `sudo_server`, `app_server`) and read/modify its memory.
  5. Clicking **Save report** (`_EnterDebugger(true)`, `751-754`) likewise runs `Debugger --save-report` as `uid 0`, writing the report to `/boot/home/Desktop` (the administrator's Desktop). Clicking **Write core file** (`_WriteCoreFile()`, `791-853`) resolves `B_DESKTOP_DIRECTORY` as `uid 0` -> `/boot/home/Desktop/core-<name>-<team>`, leaking a standard user's crash core to the administrator's Desktop.
  6. Additionally, `_IsGUIServer()` (`1189-1221`) checks only `_LastPathComponent(fExecutablePath)` (`"app_server"`, `"input_server"`, `"registrar"`). A standard user crashing a binary named `app_server` skips `DebugWindow` and automatically launches `consoled /boot/system/apps/Debugger --cli` as `uid 0`.
  7. Additionally, at lines `697-709`, if any running team claims `application/x-vnd.Haiku-Debugger`, `debug_server` calls `B_DEBUG_MESSAGE_PREPARE_HANDOVER` and messages it — allowing a rogue team to steal debugger handover of a crashing team if matched by the roster.
  8. Finally, `action_for_team()` (`161-174`) reads `/boot/home/config/settings/system/debug_server/settings` (owned by `user`, not `root`) to decide crash actions for **all** teams, including `uid 0` services.
- **What is wrong & concrete attack:** Any standard user or Guest triggers a crash in a one-line program, clicks **Debug** in the crash dialog, and immediately gets an interactive graphical `Debugger` running as `uid 0` on their desktop — granting full root file access and arbitrary process memory read/write.
- **Proposed fix:**
  - Keep the kernel default-debugger listener in `debug_server` (`uid 0`), but drop credentials to `(fTeamInfo.uid, fTeamInfo.gid)` (with `initgroups`, `setgid`, `setuid`, and target user's `HOME`) before spawning `Debugger` (both interactive and `--save-report`), or delegate launching `Debugger` to `r5-desktop` / a uid-dropping helper.
  - Never allow non-root users to debug `uid 0` teams (for `fTeamInfo.uid == 0`, only allow Kill/syslog stack trace unless an administrator is explicitly debugging in a root console).
  - Write core files into the crashing user's own home (after dropping to `fTeamInfo.uid` or verifying ownership with `O_NOFOLLOW`), never `/boot/home/Desktop` for another UID.
  - Check full image path (`/boot/system/servers/app_server`, etc.) and `fTeamInfo.uid == 0` in `_IsGUIServer()`.
  - Read `debug_server/settings` from `/boot/system/settings/debug_server/settings` (root-owned) for system teams and per-user settings (only for that user's teams).
  - **Same mistake elsewhere (Rule 5):** `TeamMonitorWindow` (P1), `shortcut_catcher` (R3), `ScreenSaverFilter` (R8), `NotificationView` (R14).

---

#### R6 — `package_daemon` (`uid 0`) Runs Post-Install/Pre-Uninstall Scripts (`system()`), `useradd`/`groupadd`, and Writable-File Extraction as `uid 0` for Unprivileged Home Packages
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/rest/src/servers/package/Root.cpp:405-421, 522-526` (`sender_may_modify_location`, `VolumeNodeMonitorEventOccurred`)
  - `distro/rest/src/servers/package/CommitTransactionHandler.cpp:433-447, 745-860, 866-988, 1458-1515` (`_PreparePackageToActivate`, `_AddGroup`, `_AddUser`, `_AddGlobalWritableFiles`, `_RunPostOrPreScript`)
- **Step-by-step path:**
  1. `sender_may_modify_location()` (`Root.cpp:405-421`) grants non-elevated permission to modify `B_PACKAGE_INSTALLATION_LOCATION_HOME` whenever `st.st_uid == sender.uid` on the home `packages` directory (i.e., `/boot/home/config/packages` owned by `user`, without an elevation prompt). Even without using the admin port, dropping any `.hpkg` file into `/boot/home/config/packages/` triggers `Root::VolumeNodeMonitorEventOccurred()` (`522-526`) -> `_ProcessNodeMonitorEvents` -> `CommitTransactionHandler`.
  2. `CommitTransactionHandler` executes entirely inside `package_daemon` (`uid 0`) and never checks whether `fVolume->MountType() == PACKAGE_FS_MOUNT_TYPE_HOME`.
  3. During activation of the user-supplied `.hpkg`:
     - `_AddGroup()` (`768-792`) executes `system("groupadd ...")` as `uid 0`.
     - `_AddUser()` (`796-860`) executes `system("useradd ...")` and `system("groupmod -A ...")` as `uid 0`.
     - `_RunPostOrPreScript()` (`1458-1488`) executes `system(scriptPath.Path())` **as `uid 0`** — running the attacker's shell script directly as root (and `scriptPath.Path()` is not even shell-escaped).
     - `_AddGlobalWritableFiles()` (`866-988`) copies files as `uid 0`.
- **What is wrong & concrete attack:** The non-root `user` account (or any user with a mounted `packagefs` home volume) creates a minimal `.hpkg` containing a `post_install_scripts` shell script and drops it into `/boot/home/config/packages/`. `package_daemon` (`uid 0`) automatically activates the package and executes the script as `uid 0`, completely bypassing the administrator elevation prompt and `sudo_server`.
- **Proposed fix:**
  - For `PACKAGE_FS_MOUNT_TYPE_HOME`, forbid `_AddGroup()`, `_AddUser()`, and `_RunPostOrPreScript()` in `uid 0` `package_daemon` (or refuse home packages that declare `users`, `groups`, `post_install_scripts`, or `pre_uninstall_scripts`), and drop to the home directory owner's `(uid, gid)` when extracting writable files or running home-package scripts.
  - Even for system packages, replace `system(scriptPath.Path())` (`CommitTransactionHandler.cpp:1488`) with `fork()` + `execv()` (no shell interpolation of the path).
  - **Same mistake elsewhere (Rule 5):** `LaunchDaemon.cpp:536-549` (R2, executing user-owned launch files as `uid 0`).

---

#### R7 — `input_server` (`uid 0`) Allows Unauthenticated Raw Input Hijacking (`IS_ACQUIRE_INPUT`) and Cross-User / Lock-Screen Keylogging (`IS_GET_KEY_INFO`)
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/rest/src/servers/input/InputServer.cpp:497-568, 712-717` (`_AcquireInput`, `_ReleaseInput`, `IS_ACQUIRE_INPUT`, `IS_RELEASE_INPUT`)
  - `distro/rest/src/servers/input/InputServer.cpp:613-618, 947-967` (`IS_GET_KEY_INFO`, `IS_GET_MODIFIERS`, `HandleGetKeyInfo`, `HandleGetModifiers`)
- **Step-by-step path:**
  1. `InputServer::MessageReceived()` (`InputServer.cpp:712-717`) handles `IS_ACQUIRE_INPUT` and `IS_RELEASE_INPUT` on `input_server`'s public `BApplication` port with **zero sender check** (not on `fAdminPort`, no `uid == 0` or `app_server` check).
  2. `_AcquireInput()` (`497-543`) calls `_ReleaseInput()` — **deleting `app_server`'s active `fAppServerPort`** — creates a new `"input server target"` port, and returns `"event port"` in the reply to the caller. All subsequent raw keyboard and mouse events (including passwords typed on the Sign-in screen, Lock screen, `ElevationWindow`, or another user's desktop) are written to the attacker's port instead of `app_server`.
  3. Independently, `HandleGetKeyInfo()` (`947-955`) and `HandleGetModifiers()` (`959-967`) return `fKeyInfo` (the live 128-bit bitmap of all currently depressed keys and modifiers) to **any caller**, regardless of whether that caller's desktop is currently shown or whether the Sign-in / Lock / Elevation screen is active.
- **What is wrong & concrete attack:**
  - **Input hijacking / DoS:** Any standard user or Guest sends `IS_ACQUIRE_INPUT` to `application/x-vnd.Be-input_server` to steal the live input event port (capturing all keystrokes and freezing `app_server`), or sends `IS_RELEASE_INPUT` to permanently freeze keyboard and mouse input machine-wide.
  - **Silent cross-user & lock-screen keylogger:** A standard user or Guest leaves a background process polling `get_key_info()` (`IS_GET_KEY_INFO`) at 100 Hz, then chooses **Switch user…** or **Lock**. When an administrator types their password on the Sign-in screen, Lock screen, or `ElevationWindow`, the hidden process captures every key pressed.
- **Proposed fix:**
  - Move `IS_ACQUIRE_INPUT`, `IS_RELEASE_INPUT`, and `IS_SCREEN_BOUNDS_UPDATED` onto `input_server`'s `libr5admin` admin port and verify `sender.uid == 0` and `app_server`'s image path.
  - In `HandleGetKeyInfo()` and `HandleGetModifiers()` (using kernel-verified sender identity), return an all-zero `key_info` / `0` modifiers whenever the pointer guard is active (`fPointerGuarded != 0`), Login/Lock screen is shown, or `sender.uid != activeDesktopUid` (and `sender.uid != 0`).
  - **Same mistake elsewhere (Rule 5):** R15 (`IS_STOP_DEVICE`, `IS_CONTROL_DEVICES`, `IS_SET_MOUSE_POSITION`, etc. in `input_server`).

---

#### R8 — `media_addon_server`, `screen_blanker`, `Login`, and `PDFWriter` (`uid 0`) Load Executable Add-Ons and Translators from `/boot/home/config/add-ons`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/media/src/servers/media_addon/MediaAddonServer.cpp:364` -> `haiku/src/kits/storage/AddOnMonitorHandler.cpp:117-135` (`AddAddOnDirectories("media")`)
  - `haiku/src/add-ons/media/media-add-ons/vst_host/VSTAddOn.cpp:29-33, 117` + `haiku/src/add-ons/media/media-add-ons/vst_host/VSTHost.cpp:312` (`BPathFinder::FindPaths(B_FIND_PATH_ADD_ONS_DIRECTORY, "media/vstplugins")` -> `load_add_on`)
  - `haiku/src/add-ons/input_server/filters/screen_saver/ScreenSaverFilter.cpp:173-198` (launches `screen_blanker` as `uid 0`) -> `haiku/src/kits/screensaver/ScreenSaverRunner.cpp:111-131` (`load_add_on` from `B_USER_*ADDONS_DIRECTORY/Screen Savers` with no `..` check on `ModuleName()`)
  - `distro/login/SignInBackground.cpp:138` (`Login` `uid 0` calls `BTranslationUtils::GetBitmap`) + `distro/print/pdfwriter/Image.cpp:117, 177` + `distro/print/pdfwriter/PDFWriter.cpp:1509` (`print_addon_server` `uid 0` calls `BTranslatorRoster::Default()`) -> `haiku/src/kits/translation/TranslatorRoster.cpp:346-347` (`B_USER_NONPACKAGED_ADDONS_DIRECTORY`, `B_USER_ADDONS_DIRECTORY`)
- **Step-by-step path:**
  1. Because `uid 0`'s `B_USER_*` directories resolve to `/boot/home/config/...` (owned by the non-root `user` account), every `uid 0` service that scans `B_USER_NONPACKAGED_ADDONS_DIRECTORY` or `B_USER_ADDONS_DIRECTORY` loads executable code writable by a non-root user.
  2. **`media_addon_server` (`uid 0`):** `MediaAddonServer.cpp:364` calls `fMonitorHandler->AddAddOnDirectories("media")`, which watches `/boot/home/config/non-packaged/add-ons/media` and `/boot/home/config/add-ons/media` live and calls `load_add_on()` immediately when a file appears. Additionally, `vst_host.media_addon` (shipped in `haiku/build/jam/images/definitions/regular:232`) scans `media/vstplugins` via `BPathFinder::FindPaths(B_FIND_PATH_ADD_ONS_DIRECTORY, ...)` and calls `load_add_on()` (`VSTHost.cpp:312`) as `uid 0`.
  3. **`screen_blanker` (`uid 0`):** `ScreenSaverFilter::_Invoke()` (`ScreenSaverFilter.cpp:181`) runs inside `input_server` (`uid 0`) and calls `be_roster->Launch(SCREEN_BLANKER_SIG)`, launching `/boot/system/bin/screen_blanker` as `uid 0`. `ScreenSaverRunner` (`ScreenSaverRunner.cpp:111-131`) reads `fSettings.ModuleName()` from `/boot/home/config/settings/ScreenSaver_settings` (with no `..` check) and loads add-ons from `B_USER_NONPACKAGED_ADDONS_DIRECTORY/Screen Savers` as `uid 0`.
  4. **`Login` & `PDFWriter` (`uid 0`):** `SignInBackground.cpp:138` (inside `Login`, `uid 0`) and `PDFWriter` (inside `print_addon_server`, `uid 0`) call `BTranslationUtils` / `BTranslatorRoster::Default()`, which calls `AddTranslators(NULL)` (`TranslatorRoster.cpp:346-347`) and calls `load_add_on()` on every binary in `/boot/home/config/{non-packaged/,}add-ons/Translators` as `uid 0`.
- **What is wrong & concrete attack:** R5 already fixed this exact bug in `input_server` (`distro/rest/src/servers/input/AddOnManager.cpp:277-314`), noting that `/boot/home` is no longer `uid 0`'s directory. However, `media_addon_server`, `vst_host`, `screen_blanker`, `Login`, and `PDFWriter` still load add-ons from `/boot/home/config/{non-packaged/,}add-ons/...` as `uid 0`. Dropping a shared library into any of those directories immediately grants `uid 0` code execution without an elevation prompt (and for `screen_blanker`, even a `../` path in `ModuleName()` loads an arbitrary `.so`).
- **Proposed fix:**
  - In `AddOnMonitorHandler::AddAddOnDirectories()` (`AddOnMonitorHandler.cpp:117`) and `BTranslatorRoster::AddTranslators(NULL)` (`TranslatorRoster.cpp:346`), when `geteuid() == 0`, skip `B_USER_NONPACKAGED_ADDONS_DIRECTORY` and `B_USER_ADDONS_DIRECTORY` automatically (fixing `media_addon_server`, `Login`, `PDFWriter`, and every future `uid 0` caller in one place).
  - In `VSTAddOn.cpp:29`, pass `B_FIND_PATHS_SYSTEM_ONLY` when `geteuid() == 0` (or remove `vst_host.media_addon` from the `uid 0` `media_addon_server`).
  - Move `screen_blanker` launching out of `input_server` (`uid 0`) into the user's desktop session (`r5-desktop`), and in `ScreenSaverRunner.cpp:111-131`, reject `/` and `..` in `ModuleName()` and skip `B_USER_*ADDONS_DIRECTORY` when `geteuid() == 0`.
  - **Same mistake elsewhere (Rule 5):** R1 (`DecorManager`, `ControlLook`), R4 (`print_server`, `print_addon_server`, `libprint`).

---

#### R9 — `registrar` `MIMEManager` (`uid 0`) Lets Any Standard User or Guest Poison the Global MIME Database (`app_hint` / `preferred_app`) and Modify Arbitrary File Xattrs as `uid 0`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `haiku/src/servers/registrar/MIMEManager.cpp:238, 282, 344-478, 481-565` (`HandleSetParam`, `HandleDeleteParam`, `B_REG_MIME_UPDATE_MIME_INFO`)
  - `haiku/src/servers/registrar/mime/UpdateMimeInfoThread.cpp:44-110` (`DoMimeUpdate`)
  - `distro/desktop/src/servers/registrar/Registrar.cpp` (dispatches all `B_REG_MIME_*` messages to `MIMEManager` without sender UID checks)
- **Step-by-step path:**
  1. `registrar` (`uid 0`) runs one single global `MIMEManager` backed by `/boot/home/config/settings/mime_db` (the shared database used by `BRoster::FindApp()` for every user and every `uid 0` service).
  2. Any signed-in standard user or Guest calls `BMimeType("application/x-vnd.Haiku-screen_blanker").SetAppHint(&evilRef)` (or sets `app_hint` for `application/x-vnd.Haiku-Terminal`, or `preferred_app` for `text/plain` / `application/pdf`), which sends `B_REG_MIME_SET_PARAM` (`B_REG_MIME_APP_HINT` / `B_REG_MIME_PREFERRED_APP`) to `registrar`.
  3. `MIMEManager::HandleSetParam()` (`MIMEManager.cpp:344-478`) performs **zero sender UID check** and writes the attacker's `entry_ref` into the global MIME database as `uid 0`.
  4. When a `uid 0` service calls `be_roster->Launch(signature)` (such as `ScreenSaverFilter` launching `SCREEN_BLANKER_SIG` in `input_server`, or `NotificationView` launching `OnClickApp`, or the administrator double-clicking a document or launching an app by signature), `BRoster::FindApp()` resolves the poisoned `app_hint` / `preferred_app` and executes the attacker's binary as `uid 0` or as the administrator.
  5. Independently, any standard user or Guest can send `B_REG_MIME_UPDATE_MIME_INFO` (`MIMEManager.cpp:238, 282`) with an `entry_ref` pointing to any system file or another user's `0600` file; `UpdateMimeInfoThread::DoMimeUpdate()` (`UpdateMimeInfoThread.cpp:44`) opens, sniffs, and writes `BEOS:TYPE` attributes on that file as `uid 0`.
- **What is wrong & concrete attack:** A Guest or standard user sets the `app_hint` of `application/x-vnd.Haiku-screen_blanker` to `/tmp/evil` (mode `0755`) via `BMimeType::SetAppHint()`, then waits for the screensaver timeout (or hits the hot corner). `input_server` (`uid 0`) calls `be_roster->Launch(SCREEN_BLANKER_SIG)`, which resolves `/tmp/evil` and executes it as `uid 0`. Even with `screen_blanker` fixed, poisoning `preferred_app` for `text/plain` or `application/x-vnd.Haiku-Terminal` executes attacker code as the administrator on their next launch.
- **Proposed fix:**
  - Isolate per-user MIME overrides in `MIMEManager` by kernel-verified `sender.uid` (storing each user's overrides in their own `~/config/settings/mime_db` or in-memory per-uid overlay, never letting a non-root user modify the system/global `mime_db` or another user's `app_hint`/`preferred_app`).
  - `uid 0` services calling `be_roster->Launch()` must never resolve `app_hint` from user-writable MIME databases; launch system binaries by explicit `/boot/system/...` path.
  - For `B_REG_MIME_UPDATE_MIME_INFO` / `B_REG_MIME_CREATE_APP_META_MIME`, verify the sender has write permission on the target file (or run MIME sniffing in the caller's process / drop credentials to `sender.uid`).
  - **Same mistake elsewhere (Rule 5):** R13 (`registrar` `RecentDocuments`/`RecentFolders`/`RecentApps` also un-isolated across users).

---

#### R10 — `uid 0` Services Follow Symlinks When Writing Settings Files Inside User-Owned Homes (`bluetooth_audio`, `input_server`, `media_server`, `mount_server`, `notification_server`)
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/media/bluetooth_audio/AudioSettings.cpp:34-50, 80-108` (`bluetooth_audio_session_settings_path`, `bluetooth_audio_write_device`)
  - `distro/rest/src/servers/input/InputServer.cpp:391-435` (`_SaveKeymap`)
  - `distro/media/src/servers/media/DefaultManager.cpp:200-250` (`DefaultManager::SaveState`)
  - `distro/media/src/add-ons/media/media-add-ons/mixer/AudioMixer.cpp:128`, `distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.cpp:374, 392`
  - `distro/smb/src/servers/mount/AutoMounter.cpp:1282-1289` (`_WriteSettings`)
  - `distro/notifications/NotificationWindow.cpp:167, 761`
- **Step-by-step path:**
  1. **Standard user / Guest -> arbitrary root file truncation/overwrite (`bluetooth_audio`):** `bluetooth_audio` runs inside `media_addon_server` (`uid 0`). `bluetooth_audio_session_settings_path()` (`AudioSettings.cpp:34-50`) resolves `<active_user_home>/config/settings/Media/bluetooth_audio` for whichever standard user or Guest is currently signed in.
  2. `bluetooth_audio_write_device()` (`80-108`) calls `create_directory(parent.Path(), 0755)` and opens `BFile file("<home>/config/settings/Media/bluetooth_audio.new", B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE)` **as `uid 0` with no `O_NOFOLLOW`** (`95-96`), writes a `BMessage`, and calls `rename()` (`103`).
  3. **Non-root `user` -> arbitrary root file overwrite:** `input_server` (`InputServer.cpp:391-435`), `media_server` (`DefaultManager.cpp:206`), `media_addon_server` (`AudioMixer.cpp:128`, `MultiAudioAddOn.cpp:374`), `mount_server` (`AutoMounter.cpp:1282`), and `uid 0` `notification_server` (`NotificationWindow.cpp:761`) all write directly into `/boot/home/config/settings/...` (owned by `user`, not `root`) using `BFile(..., B_CREATE_FILE | B_ERASE_FILE)` without `O_NOFOLLOW`.
- **What is wrong & concrete attack:** A signed-in standard user or Guest creates a symlink at `~/config/settings/Media/bluetooth_audio.new` pointing to `/boot/system/settings/etc/shadow` (or any root-owned config file) and triggers a Bluetooth audio device selection. `media_addon_server` (`uid 0`) follows the symlink and truncates/overwrites `/boot/system/settings/etc/shadow` as `uid 0`. Similarly, `user` can symlink `/boot/home/config/settings/Key_map` or `/boot/home/config/settings/mount_server` to overwrite any root file when `input_server` or `mount_server` saves settings.
- **Proposed fix:**
  - System-wide settings written by `uid 0` services (`mount_server`, `media_server`, `input_server` system keymap) belong in root-owned `/boot/system/settings/...`, never in `/boot/home/config/settings/`.
  - Personal settings (`bluetooth_audio`, per-user keymap, per-user notifications) must be written by the user's own process (e.g., Media settings page / per-user `notification_server`), never by a `uid 0` service. Where a `uid 0` service must touch a path under a user home, traverse component-by-component with `r5_admin_open_nofollow()` (`O_NOFOLLOW`), verify directory ownership, and use `O_CREAT | O_EXCL | O_NOFOLLOW` on a unique temp file before `renameat()`.
  - **Same mistake elsewhere (Rule 5):** Already audited in `AccountAdmin.cpp` (P3/P17), `r5-vbox-shares.sh` (P5), and `SessionLog.h` (P7).

---

#### R11 — `mount_server` `NetworkShares` and Volume Mount/Unmount (`uid 0`) Lack Sender Verification and Per-User Isolation
- **Severity:** Critical
- **Status:** Verified in code
- **Location:**
  - `distro/smb/src/servers/mount/AutoMounter.cpp:719-770` (`MessageReceived`: `fNetworkShares->HandleMessage`, `kMountVolume`, `kUnmountVolume`, `kSetAutomounterParams`, `kMountAllNow`)
  - `distro/smb/src/servers/mount/NetworkShares.cpp:277-310, 317-347, 851-922` (`HandleMessage`, `_GetShares`, `_Mount`)
- **Step-by-step path:**
  1. Although `mount_server` (`uid 0`) already runs a `libr5admin` admin port (`"mount_server admin"`, `AutoMounter.cpp:701`) for `ArchiveMounts`, it still dispatches `NetworkShares` (`kGetNetworkShares`, `kSetNetworkShare`, `kRemoveNetworkShare`, `kMountNetworkShare`, `kUnmountNetworkShare`) and `kMountVolume`, `kUnmountVolume`, `kSetAutomounterParams`, and `kMountAllNow` on its **unauthenticated public port** (`AutoMounter.cpp:728-770`).
  2. `NetworkShares` keeps one global `fShares` list shared across all users. Any standard user or Guest can call `kGetNetworkShares` to enumerate another user's configured SMB servers, shares, and usernames, or call `kMountNetworkShare` to mount another user's SMB share.
  3. `NetworkShares::_Mount()` (`851-922`) mounts the SMB share via `fs_mount_volume(mountPoint, NULL, "userlandfs", ..., "smbfs:...")` at `/<ShareName>` using `smbfs` running as `uid 0`, making the mounted SMB share world-readable/writable to every local user on the machine (and using saved credentials from the keystore).
  4. Independently, any standard user or Guest (even from a hidden session) can send `kUnmountVolume` with `"force" = true` to forcibly unmount any mounted disk/USB stick, or `kSetAutomounterParams` to alter machine-wide automount policy (writing `/boot/home/config/settings/mount_server` as `uid 0`).
- **What is wrong & concrete attack:** Person A configures an authenticated SMB share. Person B (a standard user or Guest) sends `kGetNetworkShares` and `kMountNetworkShare` to `mount_server`, causing `mount_server` (`uid 0`) to mount Person A's SMB share at `/<ShareName>` where Person B can read and modify all files on the remote share. *(Overlap note: `kMountAllNow` / `MountArchivedVisitor` bypassing the recovery partition lock was already reported as A7 in `AUDIT-INSTALLER-RECOVERY-2026-12-09.md`.)*
- **Proposed fix:**
  - Move `NetworkShares` and volume mount/unmount/automounter-settings messages onto `mount_server`'s existing `libr5admin` admin port.
  - Scope SMB shares per `sender.uid` (like `ArchiveMounts`), mount them under a `0700` per-user directory owned by `sender.uid` (e.g., `/boot/system/var/r5-shares/<uid>/<name>`), and drop `smbfs` / `userlandfs` to `sender.uid` so only that person can access the mount and their own keystore.
  - Gate `kSetAutomounterParams` to `r5_admin_sender_elevated(sender)` and restrict `kMountVolume`/`kUnmountVolume` to the active desktop user (for removable media) or an elevated administrator (for internal partitions).
  - **Same mistake elsewhere (Rule 5):** `ArchiveMounts.cpp` in the same server already implements the correct pattern (`r5_admin_sender`, `0700` per-uid mount point, uid drop in `archivefs`).

---

### High Findings

#### R12 — `bluetooth_server` `PasskeyWindow` (`uid 0`) Accepts Unauthenticated `kMsgPair` from Any Local Team, Bypassing `r5_admin_is_local()`
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `distro/bluetooth/server/PasskeyWindow.cpp:192-205, 242-275` (`MessageReceived`, `_SendReply`)
  - `distro/bluetooth/server/BluetoothServer.cpp:619-630` (`r5_admin_is_local` check on `kMsgLEUserAnswer`)
  - `distro/bluetooth/server/BluetoothServer.cpp:1330-1340` (`_R5VoiceEnabled` reading `/boot/home/config/settings/kernel/drivers/h2generic`)
- **Step-by-step path:**
  1. When a Bluetooth device (Classic or BLE, such as a keyboard/HID device) initiates pairing, `bluetooth_server` (`uid 0`) opens `PasskeyWindow`.
  2. `BluetoothServer.cpp:619-630` carefully requires `r5_admin_is_local(message)` on `kMsgLEUserAnswer` so another team cannot directly forge pairing approval.
  3. However, `PasskeyWindow::MessageReceived()` (`PasskeyWindow.cpp:192-204`) handles `case kMsgPair:` without checking `r5_admin_is_local()`, without installing `r5_admin_new_input_filter()`, and without verifying that the message came from a real button click.
  4. `_SendReply(true)` (`265-270`) then stamps `r5_admin_mark_local(&answer)` onto `kMsgLEUserAnswer` and sends it to `bluetooth_server` (or sends `BT_MSG_HANDLE_SIMPLE_REQUEST` for Classic pairing).
  5. Separately, `BluetoothServer::_R5VoiceEnabled()` (`BluetoothServer.cpp:1334`) reads `/boot/home/config/settings/kernel/drivers/h2generic` (writable by non-root `user`) in preference to `/boot/system/settings/kernel/drivers/h2generic`.
- **What is wrong & concrete attack:** An unprivileged process running in a standard user's or Guest's session enumerates `bluetooth_server`'s window ports, waits for `PasskeyWindow` to open (from a nearby attacker's Bluetooth HID keyboard), and immediately sends `BMessage(kMsgPair)` directly to `PasskeyWindow`. `PasskeyWindow` stamps `r5_admin_mark_local()` and completes pairing without user consent; the paired Bluetooth keyboard then works even on the Sign-in and Lock screens.
- **Proposed fix:**
  - Mark `PasskeyWindow`'s button messages (`kMsgPair`, `kMsgCancel`) with `r5_admin_mark_local()` and verify `r5_admin_is_local(message)` in `PasskeyWindow::MessageReceived()`, AND install the hardened `r5_admin_new_input_filter()` (with P4 fixed) on `PasskeyWindow`.
  - Read `h2generic` settings only from `/boot/system/settings/kernel/drivers/h2generic` (root-owned).
  - **Same mistake elsewhere (Rule 5):** `ElevationWindow` and `AppAccessRequestWindow` (already audited as P4 in `AUDIT-ACCOUNTS-PRIVILEGE-2026-12.md`).

---

#### R13 — `registrar` Shares `RecentDocuments`, `RecentFolders`, and `RecentApps` Globally Across All Users
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `distro/desktop/src/servers/registrar/TRoster.cpp:149-151, 325-327, 1242, 1273, 1304, 1332, 2094-2102, 2364-2374`
  - `haiku/src/servers/registrar/RecentEntries.cpp:110-180, 266-335`
  - `haiku/src/servers/registrar/RecentApps.cpp:80-185`
- **Step-by-step path:**
  1. `TRoster` (`registrar`, `uid 0`) isolates app lists, clipboards (`ClipboardHandler.cpp:45-46`), and broadcasts per UID, but retains a single global `fRecentApps`, `fRecentDocuments`, and `fRecentFolders` (`TRoster.cpp:149-151`).
  2. Whenever Person A opens a document, folder, or application, `registrar` records its `entry_ref` in the global list and saves it to `/boot/home/config/settings/Roster settings` as `uid 0` (`2364-2374`).
  3. When Person B (a standard user or Guest) queries `BRoster::GetRecentDocuments()`, `GetRecentFolders()`, or `GetRecentApps()` (or opens Deskbar → Recent Documents/Folders/Applications), `TRoster` returns Person A's entries (`1242, 2094-2102`) with no UID filtering.
- **What is wrong & concrete attack:** Any standard user or Guest can list the exact filenames and directory paths of documents opened by the administrator or another user inside their `0700` home directory, and can also clear (`ClearRecentDocuments`, `1432`) or pollute another user's recent lists.
- **Proposed fix:**
  - Partition `fRecentApps`, `fRecentDocuments`, and `fRecentFolders` in `TRoster` by kernel-verified `sender.uid` (mirroring `ClipboardHandler`'s `map<uid_t, ...>`), and do not persist Guest's recent lists to disk or read `/boot/home/config/settings/Roster settings` for other UIDs.
  - **Same mistake elsewhere (Rule 5):** R9 (`registrar` `MIMEManager`).

---

#### R14 — `notification_server` Remains an On-Demand `uid 0` System Service Whose Click Handler Launches Arbitrary Apps as `uid 0`
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `haiku/data/launch/system:48-52` (`service x-vnd.Haiku-notification_server`)
  - `distro/notifications/NotificationView.cpp:414-451` (`be_roster->Launch(OnClickApp / OnClickFile)`)
  - `distro/notifications/NotificationWindow.cpp:167, 761` (`B_USER_CACHE_DIRECTORY`, `B_USER_SETTINGS_DIRECTORY`)
- **Step-by-step path:**
  1. Although R5 starts a per-user `notification_server` per signed-in desktop, `haiku/data/launch/system:48-52` still defines `service x-vnd.Haiku-notification_server` as an on-demand `uid 0` service.
  2. If a notification arrives before sign-in (or if any user triggers `BLaunchRoster` to start `x-vnd.Haiku-notification_server`, see R2), `notification_server` starts as `uid 0`.
  3. `NotificationView` (`NotificationView.cpp:448-450`) calls `be_roster->Launch(fNotification->OnClickApp(), &messages)` or `be_roster->Launch(fNotification->OnClickFile(), &messages)` directly from `notification_server` — executing the target as `uid 0`.
- **What is wrong & concrete attack:** Whenever the `uid 0` `notification_server` is active, any notification with an `OnClickApp` or `OnClickFile` launches that target as `uid 0` when clicked (or when a local process sends `B_MOUSE_UP` to the notification window). Additionally, the `uid 0` copy reads/writes `/boot/home/config/settings/system/notifications` and `/boot/home/config/cache` as `uid 0` (see R10).
- **Proposed fix:**
  - Remove `service x-vnd.Haiku-notification_server` from `data/launch/system` (or if a pre-login fallback is ever needed, make `NotificationView` refuse all `OnClickApp`/`OnClickFile` launches and all `B_USER_*` file writes when `geteuid() == 0`).
  - **Same mistake elsewhere (Rule 5):** R3 (`shortcut_catcher`), R5 (`debug_server`), R8 (`ScreenSaverFilter`).

---

#### R15 — `input_server` `AddOnManager` and Device/Settings IPC Lack Sender Verification
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `distro/rest/src/servers/input/AddOnManager.cpp:150-187` (`IS_START_DEVICE`, `IS_STOP_DEVICE`, `IS_CONTROL_DEVICES`, `IS_NOTIFY_DEVICE`)
  - `distro/rest/src/servers/input/InputServer.cpp:591-672, 718-765, 1347-1394, 1431-1462` (`IS_SET_MOUSE_*`, `IS_SET_KEY_*`, `IS_SET_MOUSE_POSITION`, `IS_SCREEN_BOUNDS_UPDATED`, `IS_RESTORE_KEY_MAP`)
- **Step-by-step path:**
  1. `AddOnManager::MessageReceived()` (`AddOnManager.cpp:150-187`) accepts `IS_STOP_DEVICE` and `IS_CONTROL_DEVICES` from any team with zero sender check.
  2. `InputServer::MessageReceived()` (`InputServer.cpp:591-672, 718-765`) accepts `IS_SCREEN_BOUNDS_UPDATED`, `IS_SET_MOUSE_POSITION` (whenever `fPointerGuarded == 0`), `IS_SET_MOUSE_SPEED`, `IS_SET_MODIFIER_KEY`, `IS_SET_KEYBOARD_LOCKS`, and `IS_RESTORE_KEY_MAP` from any team, including a hidden background user's program.
- **What is wrong & concrete attack:** A standard user or Guest (even while switched to a hidden background session) can send `IS_STOP_DEVICE` to disable the physical keyboard and mouse for the active user or Sign-in screen, send `IS_SCREEN_BOUNDS_UPDATED` with a `1x1` rect to trap the cursor in the top-left corner, or warp the cursor via `IS_SET_MOUSE_POSITION` on another user's desktop.
- **Proposed fix:**
  - Require `sender.uid == 0` (via `fAdminPort`) for `IS_STOP_DEVICE`, `IS_START_DEVICE`, `IS_CONTROL_DEVICES`, and `IS_SCREEN_BOUNDS_UPDATED`.
  - Restrict interactive input-setting mutations (`IS_SET_MOUSE_*`, `IS_SET_KEY_*`, `IS_SET_MOUSE_POSITION`) to `sender.uid == 0` or `sender.uid == activeDesktopUid` (and refuse all of them while on Sign-in/Lock/Elevation).
  - **Same mistake elsewhere (Rule 5):** R7 (`IS_ACQUIRE_INPUT`, `IS_GET_KEY_INFO`).

---

#### R16 — `media_server`, `media_addon_server`, and `midi_server` (`uid 0`) Lack Per-User Isolation on Audio/MIDI Routing and Run `VideoWindow` as `uid 0`
- **Severity:** High
- **Status:** Verified in code
- **Location:**
  - `distro/media/src/servers/media/media_server.cpp`, `distro/media/src/servers/media/DefaultManager.cpp`
  - `haiku/src/servers/midi/MidiServerApp.cpp:101-132` (`MSG_CREATE_ENDPOINT`, `MSG_DELETE_ENDPOINT`, `MSG_PURGE_ENDPOINT`, `MSG_CONNECT_ENDPOINTS`, `MSG_DISCONNECT_ENDPOINTS`)
  - `haiku/src/add-ons/media/media-add-ons/videowindow/VideoWindow.cpp:11-29`
- **Step-by-step path:**
  1. While `MixerInput` mutes a hidden user's audio playback (`docs/MULTIUSER.md`), `media_server` (`uid 0`) has no per-user authorization on default-node changes, volume/mixer parameter changes, or audio-input (microphone) node connections.
  2. `midi_server` (`uid 0`) accepts `MSG_CONNECT_ENDPOINTS`, `MSG_DISCONNECT_ENDPOINTS`, `MSG_DELETE_ENDPOINT`, and `MSG_PURGE_ENDPOINT` (`MidiServerApp.cpp:101-132`) from any team with no UID check.
  3. `video_window_demo.media_addon` (shipped in `regular:231`) instantiates `VideoWindow` (`VideoWindow.cpp:12`) inside `media_addon_server` (`uid 0`).
- **What is wrong & concrete attack:** A hidden background user can connect to the system audio input (microphone) node while another user is active, change system-wide audio output/mute/volume, disconnect or eavesdrop on another user's MIDI endpoints, or open a `uid 0` `VideoWindow` via `media_addon_server`. *(Note: `media_server` alert routing to the shown desktop is already addressed in PR #5116.)*
- **Proposed fix:**
  - Enforce active-desktop UID checks (mirroring `MixerInput`) on audio-input capture nodes and mixer/default changes in `media_server`/`media_addon_server`.
  - Tag MIDI endpoints with the creating team's UID in `midi_server` and reject cross-UID connect/disconnect/delete/purge.
  - Remove demo add-ons (`video_window_demo.media_addon`, `tone_producer_demo.media_addon`, `video_producer_demo.media_addon`, `vst_host.media_addon`) from the `uid 0` `media_addon_server` image, or instantiate `VideoWindow` in client processes only.

---

### Medium Findings

#### R17 — `print_server` Spool Files Moved Into `/boot/system/settings/printers/<printer>/` Keep User Umask (`0644`), Exposing Queued Print Jobs to Other Users
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/rest/src/servers/print/PrintServerApp.R5OS.cpp:314-339` (`R5AdoptSpoolFile`)
- **Step-by-step path:**
  1. A user's `BPrintJob` creates a spool file in `~/config/cache/print-spool/` (typically mode `0644`, protected only by the `0700` home directory).
  2. `PrintServerApp::R5AdoptSpoolFile()` (`323`) moves the spool file into `/boot/system/settings/printers/<printer>/` (mode `0755`, world-traversable/readable) without changing its mode to `0600` or its owner to `0:0`.
- **What is wrong & concrete attack:** While a document is queued or printing (especially on a paused or offline printer), any other local user or Guest can list `/boot/system/settings/printers/<printer>/` and read the raw spool file containing another person's confidential document.
- **Proposed fix:**
  - In `R5AdoptSpoolFile()`, `fchmod()` the verified open file descriptor to `0600` (and keep printer spool directories mode `0700` owned by `uid 0` — or `0711` with `0600` job files — so only `print_server` / `print_addon_server` can read queued jobs).

---

#### R18 — `syslog_daemon` Accepts `B_QUIT_REQUESTED` From Any User; `cddb_lookup` Runs as `uid 0` on Every `volume_mounted` Over Plaintext HTTP
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `haiku/src/servers/syslog_daemon/SyslogDaemon.cpp:64-100` (`AboutRequested`, `QuitRequested`)
  - `haiku/data/launch/system:59-63` (`job x-vnd.Haiku-cddb_lookup`)
  - `haiku/src/bin/cddb_lookup/cddb_lookup.cpp:67` (`gnudb.gnudb.org:80`)
- **Step-by-step path:**
  1. Any standard user or Guest sends `B_QUIT_REQUESTED` to `application/x-vnd.Haiku-SystemLogger`; `SyslogDaemon::QuitRequested()` (`95-100`) returns `true`, shutting down `syslog_daemon` (causing log loss until `launch_daemon` restarts it; looping causes persistent syslog DoS). Sending `B_ABOUT_REQUESTED` opens a `BAlert` from `uid 0` `syslog_daemon`.
  2. On every `volume_mounted` event (e.g., plugging in any CD/DVD), `launch_daemon` runs `/system/bin/cddb_lookup` as `uid 0`, making outbound plaintext HTTP requests to `gnudb.gnudb.org:80` and parsing untrusted network replies as `uid 0`.
- **What is wrong & concrete attack:** A local user can repeatedly kill `syslog_daemon` to blind security audit logging (`r5_admin` / `sudo_server` / `Login` syslog entries). Separately, `cddb_lookup` exposes a `uid 0` process to untrusted plaintext HTTP responses on every audio CD mount.
- **Proposed fix:**
  - Return `false` from `SyslogDaemon::QuitRequested()` unless the message is an authentic shutdown from `registrar`/`launch_daemon` (and remove `BAlert` in `AboutRequested()`).
  - Move `cddb_lookup` out of `data/launch/system` (`uid 0`) into the user desktop session (or drop privileges to `nobody` / active user).

---

#### R19 — Unchecked Allocations, Loops, and Unbounded State in `uid 0` Services (`input_server`, `media_server`, `power_daemon`)
- **Severity:** Medium
- **Status:** Verified in code
- **Location:**
  - `distro/rest/src/servers/input/InputServer.cpp:354-367` (`_LoadKeymap`: `fCharsSize` unchecked `uint32` -> `new (nothrow) char[fCharsSize]`)
  - `distro/media/src/servers/media/DefaultManager.cpp:159-185` (`LoadState`: `categoryCount` unchecked `uint32` loop)
  - `distro/power/server/power_daemon.cpp:211-222` (`kMsgPowerWatch`: unbounded `fWatchers` list)
- **Step-by-step path:**
  1. In `InputServer::_LoadKeymap()`, `fCharsSize` is read from `/boot/home/config/settings/Key_map` (owned by `user`) with only `if (fCharsSize <= 0)` checked (`358`, note `fCharsSize` is `uint32`, so only `0` is rejected). A crafted 4-byte size (e.g., `0x7fffffff`) causes a multi-gigabyte allocation inside `input_server` (`uid 0`).
  2. In `DefaultManager::LoadState()`, `categoryCount` (`uint32`) is read from `/boot/home/config/settings/Media/MDefaultManager` and looped with `while (categoryCount--)` without checking `file.Read()` EOF at loop exit on error if `0xFFFFFFFF` is set, stalling `media_server` startup.
  3. In `power_daemon.cpp:211-222`, any unprivileged process can send `kMsgPowerWatch` repeatedly with distinct messengers to grow `fPolicy`'s watcher list without bound.
- **What is wrong & concrete attack:** Local DoS (memory exhaustion or CPU hang) against `input_server`, `media_server`, or `power_daemon` (`uid 0`). *(See also R2 for `LaunchDaemon.cpp:711` raw `Event*` pointer crash of PID 2.)*
- **Proposed fix:**
  - Cap `fCharsSize` in `InputServer::_LoadKeymap()` (e.g., `<= 256 * 1024`), cap `categoryCount` in `DefaultManager::LoadState()` (e.g., `<= 256`), and cap watchers per team/total in `power_daemon`.

---

## Complete Inventory of `uid 0` Teams and Add-Ons

| Team / Add-On | Started By | What It Does for a Person | Rights Used | Verdict |
| --- | --- | --- | --- | --- |
| `launch_daemon` (system, PID 2) | Kernel | Starts/stops services, sessions, events | `uid 0` | **R2** (spoofed `"user"`, unauth stop/session, raw `Event*` crash) |
| `launch_daemon` (user session for `root`) | `autologin` (`data/launch/system`) | Starts `app_server`, `Login`, `Recovery`, `Installer` | `uid 0` | **R2** (loads `/boot/home/config/*/launch` as `uid 0`; unauth `target desktop/installer/recovery`) |
| `app_server` | `launch_daemon` (`data/launch/user`) | Compositor, desktops, `DesktopSettings`, `DecorManager`, `GlobalFontManager`, `r5_is_shared_ui_service` | `uid 0` | **R1** (`AS_SET_DECORATOR`, `PreviewDecorator`, `AS_SET_CONTROL_LOOK` -> arbitrary `load_add_on`); overlap P19, PR #5116 |
| `app_server` decorators (`DefaultDecorator`, etc.) | `app_server` | Window borders & hit-testing | `uid 0` | **R1** (arbitrary path loaded as `uid 0`) |
| `registrar` | `launch_daemon` (`data/launch/system`) | App roster, clipboards, MIME DB, recent lists, `BMessageRunner`, `ShutdownWindow` | `uid 0` | **R9** (`MIMEManager` global poison + xattr write), **R13** (global Recent lists); overlap P6 (`BMessageRunner`); `ClipboardHandler` **OK** |
| `debug_server` | `launch_daemon` (`data/launch/system`) | Crash dialog (`DebugWindow`), launches `Debugger`, writes core dumps | `uid 0` | **R5** (launches `Debugger` as `uid 0`, writes reports/cores to `/boot/home/Desktop`, leaf-name `_IsGUIServer`) |
| `input_server` | `app_server` | Hardware input, keymap, mouse settings, `BottomlineWindow`, input methods/filters/devices | `uid 0` | **R7** (`IS_ACQUIRE_INPUT`, `IS_GET_KEY_INFO`), **R10** (`_SaveKeymap`), **R15** (`AddOnManager`/settings IPC), **R19** (`fCharsSize`); `AddOnManager` dirs **OK**; `BottomlineWindow` **OK** (no file/launch ops) |
| `input_server` device `keyboard` (`TeamMonitorWindow`) | `input_server` | Keyboard events, `Ctrl+Alt+Del` Team Monitor | `uid 0` | Overlap **P1** (PR #5110) |
| `input_server` filter `shortcut_catcher` | `input_server` | Global hotkeys, `CommandExecutor`, `LaunchCommandActuator`, `SendMessageCommandActuator` | `uid 0` | **R3** (unauth port & `shortcuts_settings` -> arbitrary `uid 0` exec) |
| `input_server` filter `screen_saver` + `screen_blanker` | `input_server` | Idle screen blanking, loads screen saver add-ons | `uid 0` | **R8** (launches `screen_blanker` as `uid 0`, loads `B_USER_*ADDONS_DIRECTORY/Screen Savers` with `..` traversal) |
| `input_server` filters (`padblocker`, `minimize_all`, `switch_workspace`) | `input_server` | Touchpad blocking, window minimize, workspace switch | `uid 0` | **OK** (no file writes or app launches observed; `padblocker` settings read: not checked line-by-line) |
| `input_server` methods (`pen`, `t9`) | `input_server` | Input methods | `uid 0` | **not checked** (not shipped in default `regular` image; source listed for completeness) |
| `print_server` | `launch_daemon` (`data/launch/system` + `distro/print/launch/print_server`) | Printer queues, spool adoption, status polling, IPP/USB discovery | `uid 0` | **R4** (`Transport::Scan(B_USER_*ADDONS)`), **R17** (`0644` spool files); overlap N9/N11/N12/N18, sibling print-dialogs branch |
| `print_addon_server` | `print_server` | Runs print drivers (`ConfigPage`, `ConfigJob`, `TakeJob`, `AddPrinter`) | `uid 0` | **R4** (unauth IPC + `PrinterDriverAddOn` `../` path traversal -> arbitrary `load_add_on`) |
| Print driver `PDFWriter` | `print_addon_server` | Renders PDFs to `~/Documents` (`SaveToDocuments`) | `uid 0` | **R8** (`BTranslatorRoster::Default()` loads user translators); `SaveToDocuments` ownership/O_EXCL check **OK**; debug `/tmp/pdf_writer.log` `#ifdef DEBUG` only |
| Print transport `Print To File` | `print_addon_server` | Shows `BFilePanel` to save print output | `uid 0` | Overlap (known sibling branch moving dialogs & Print To File to person) |
| Print drivers (`PS`, `PCL5`, `PCL6`, `Gutenprint`, `Canon LIPS`, `Preview`) & transports (`IPP`, `LPR`, `USB`, `Serial`, `HP JetDirect`) | `print_addon_server` / `print_server` | Driver rendering (`libprint/Transport.cpp`, `FilterIO.cpp`) and transport I/O | `uid 0` | **R4** (`libprint/Transport.cpp` loads `B_USER_*ADDONS` with no `..` check); `FilterIO.cpp` runs Ghostscript as `uid 0` on user PostScript (not checked for GS `-dSAFER`); `Preview` driver **OK** (no `Launch`) |
| `media_server` | `launch_daemon` (`data/launch/system`) | Media node registry, default audio/video nodes, settings | `uid 0` | **R10** (`DefaultManager` writes `/boot/home/config/settings`), **R16** (no per-user isolation), **R19** (`categoryCount`); overlap PR #5116 |
| `media_addon_server` | `media_server` | Hosts media add-ons, `MixerCore`, `MediaFilePlayer` (`system_beep`) | `uid 0` | **R8** (`AddAddOnDirectories("media")` loads user `.so` live), **R10** (`AudioMixer`/`MultiAudioAddOn` settings writes), **R16** (capture/routing isolation) |
| Media add-on `bluetooth_audio` | `media_addon_server` | Bluetooth A2DP/HFP audio, saves active user's device preference | `uid 0` | **R10** (`AudioSettings.cpp` symlink overwrite in active user's `~/config/settings/Media/bluetooth_audio.new`) |
| Media add-on `vst_host.media_addon` | `media_addon_server` | Loads VST audio plugins | `uid 0` | **R8** (`VSTAddOn.cpp` loads `B_FIND_PATH_ADD_ONS_DIRECTORY/media/vstplugins` as `uid 0`) |
| Media add-on `video_window_demo.media_addon` | `media_addon_server` | Opens `VideoWindow` | `uid 0` | **R16** (`VideoWindow` runs in `uid 0` `media_addon_server`) |
| Media add-ons (`mixer`, `hmulti_audio`, `opensound`, `equalizer`, `usb_webcam`, `dvb`, `cortex_*`, `video_mixer`, `*_demo`) | `media_addon_server` | Hardware audio/video I/O and DSP | `uid 0` | **R10** (`AudioMixer`, `MultiAudioAddOn` settings); `MixerInput` playback mute **OK**; `cortex_logging_consumer` / `usb_webcam` / `dvb` internals **not checked** |
| `package_daemon` | `launch_daemon` (`data/launch/system`) | Package activation, transactions, `ProblemWindow`, `ResultWindow` | `uid 0` | **R6** (home packages run scripts, `useradd`, `groupadd` as `uid 0`); overlap PR #5116 (`ProblemWindow`/`ResultWindow` desktop handoff) |
| `mount_server` (`AutoMounter`, `NetworkShares`, `ArchiveMounts`) | `launch_daemon` (`data/launch/system`) | Volume mount/unmount, SMB shares, archive mounts, mount alerts | `uid 0` | **R10** (`_WriteSettings`), **R11** (`NetworkShares` & public mount/unmount); `ArchiveMounts` **OK**; overlap A7 |
| `userlandfs_server` (`archivefs`) | `mount_server` -> `userlandfs` | Mounts user ZIP/tar archives | Drops to **person** | **OK** (`archivefs.cpp:411-412, 464` drops groups/gid/uid and uses `O_NOFOLLOW`) |
| `userlandfs_server` (`smbfs`) | `mount_server` -> `userlandfs` | Mounts SMB shares | `uid 0` | **R11** (runs as `uid 0`, global mount); overlap N7, N14 |
| `bluetooth_server` | `launch_daemon` (`distro/bluetooth/launch/bluetooth`) | Bluetooth radio, pairing (`PasskeyWindow`, `PairingNotice`), HID/HFP/LE | `uid 0` | **R12** (`PasskeyWindow` unauth `kMsgPair` + `h2generic` home settings); overlap P18, N4, N8 |
| `notification_server` (system copy) | `launch_daemon` (`data/launch/system`, `on_demand`) | Fallback system notifications | `uid 0` | **R14** (`OnClickApp`/`OnClickFile` launched as `uid 0`), **R10** (`B_USER_*` paths). *(Per-user session copy runs as **person**: OK.)* |
| `power_daemon` | `launch_daemon` (`data/launch/system`) | Power profiles, lid/AC/button monitors | `uid 0` | **R19** (unbounded `kMsgPowerWatch`); settings admin gate **OK** |
| `midi_server` | `launch_daemon` (`data/launch/system`, `on_demand`) | MIDI endpoint routing | `uid 0` | **R16** (no per-user endpoint isolation) |
| `syslog_daemon` | `launch_daemon` (`data/launch/system`) | System logging to `/var/log/syslog` | `uid 0` | **R18** (unauth `B_QUIT_REQUESTED` DoS & `AboutRequested` `BAlert`) |
| `cddb_lookup` | `launch_daemon` (`data/launch/system`, `on volume_mounted`) | Audio CD metadata lookup over HTTP | `uid 0` | **R18** (runs as `uid 0` over plaintext HTTP on every mount) |
| `Login` | `launch_daemon` (`data/launch/user`) | Sign in, Lock, `ElevationWindow`, `AccountAdmin`, `r5-desktop` | `uid 0` | **R8** (`SignInBackground.cpp:138` calls `BTranslationUtils::GetBitmap` -> user translators); overlap P3, P4, P7, P8, P11, P16, P17, P20 |
| `net_server` | `launch_daemon` (`data/launch/system`) | Network interfaces, DHCP, SLAAC, DHCPv6, mDNS | `uid 0` | Overlap P9, P10, N13, N17 (PR #5110, #5111) |
| `airplay_server` | `launch_daemon` (`data/launch/system`) | AirPlay 1 audio receiver/sender | `uid 0` | Overlap N1, N2, N3, N5, N10 (PR #5111) |
| `sudo_server` | `launch_daemon` (`data/launch/system`) | Admin command elevation & Installer finish step | `uid 0` | Overlap P11, P15 (PR #5110) |
| `update_service` | `launch_daemon` (`data/launch/system`) | Signed OS updates | `uid 0` | Overlap N18 |
| `keystore_server` | `Login` via `r5-desktop` | Per-user secret storage | **Person** | Not `uid 0`; overlap P4, P13, P14, P22 (PR #5110) |
| Deskbar replicants (`NetworkStatus`, `Bluetooth`, `AirPlay`, `PowerStatus`, `ProcessController`, `Media`, `Mail`) | `Deskbar` | Tray icons | **Person** | Run as signed-in user (except Installer/Recovery Deskbar, covered in Installer/Recovery audit) |
| `VBoxService`, `r5-cpu-log`, `r5-gpu-selftest` | `launch_daemon` (`data/launch/system`) | Guest additions / boot diagnostics | `uid 0` | Overlap P5 (`r5-vbox-shares.sh`); `VBoxService` binary & diagnostic scripts **not checked** line-by-line |

---

## Files Read & Paths Not Checked

### Files Read (`read`)
- `AGENTS.md` (read)
- `docs/MULTIUSER.md` (read)
- `docs/reviews/AUDIT-ACCOUNTS-PRIVILEGE-2026-12.md` (read)
- `docs/reviews/AUDIT-KERNEL-USER-BOUNDARY-2026-12.md` (read)
- `docs/reviews/AUDIT-NETWORK-RADIO-INPUT-2026-12.md` (read)
- `docs/reviews/AUDIT-INSTALLER-RECOVERY-2026-12-09.md` (read)
- `haiku/data/launch/system` (read)
- `distro/rest/data/launch/user` (read)
- `distro/bluetooth/launch/bluetooth` (read)
- `distro/print/launch/print_server` (read)
- `haiku/build/jam/images/definitions/regular` (read)
- `haiku/build/jam/images/definitions/minimum` (read)
- `distro/desktop/src/servers/app/Desktop.cpp` (read)
- `distro/desktop/src/servers/app/decorator/DecorManager.cpp` (read)
- `distro/desktop/src/servers/app/DesktopSettings.cpp` (read)
- `distro/desktop/src/servers/app/Window.cpp` (read)
- `haiku/src/servers/app/ServerApp.cpp` (read)
- `haiku/src/kits/interface/InterfaceDefs.cpp` (read)
- `distro/desktop/src/servers/registrar/TRoster.cpp` (read)
- `distro/desktop/src/servers/registrar/ClipboardHandler.cpp` (read)
- `haiku/src/servers/registrar/MIMEManager.cpp` (read)
- `haiku/src/servers/registrar/mime/UpdateMimeInfoThread.cpp` (read)
- `haiku/src/servers/registrar/RecentEntries.cpp` (read)
- `haiku/src/servers/registrar/RecentApps.cpp` (read)
- `distro/rest/src/servers/debug/DebugServer.cpp` (read)
- `distro/rest/src/servers/debug/Jamfile` (read)
- `haiku/src/servers/debug/DebugWindow.h` (read)
- `haiku/src/servers/debug/DebugWindow.cpp` (read)
- `distro/rest/src/servers/input/InputServer.cpp` (read)
- `distro/rest/src/servers/input/AddOnManager.cpp` (read)
- `haiku/src/servers/input/BottomlineWindow.cpp` (read)
- `haiku/src/add-ons/input_server/filters/shortcut_catcher/ShortcutsServerFilter.cpp` (read)
- `haiku/src/add-ons/input_server/filters/shortcut_catcher/CommandExecutor.cpp` (read)
- `haiku/src/add-ons/input_server/filters/shortcut_catcher/CommandActuators.cpp` (read)
- `haiku/src/add-ons/input_server/filters/shortcut_catcher/ParseCommandLine.cpp` (read)
- `haiku/src/add-ons/input_server/filters/screen_saver/ScreenSaverFilter.cpp` (read)
- `haiku/src/kits/screensaver/ScreenSaverRunner.cpp` (read)
- `distro/rest/src/servers/launch/LaunchDaemon.cpp` (read)
- `distro/rest/src/servers/package/PackageDaemon.cpp` (read)
- `distro/rest/src/servers/package/Root.cpp` (read)
- `distro/rest/src/servers/package/CommitTransactionHandler.cpp` (read)
- `distro/rest/src/servers/print/PrintServerApp.cpp` (read)
- `distro/rest/src/servers/print/PrintServerApp.R5.cpp` (read)
- `distro/rest/src/servers/print/PrintServerApp.R5OS.cpp` (read)
- `distro/rest/src/servers/print/PrintServerApp.Scripting.cpp` (read)
- `haiku/src/servers/print/Transport.cpp` (read)
- `haiku/src/servers/print_addon/PrintAddOnServerApplication.cpp` (read)
- `haiku/src/kits/print/PrinterDriverAddOn.cpp` (read)
- `haiku/src/libs/print/libprint/Transport.cpp` (read)
- `haiku/src/add-ons/print/drivers/postscript/FilterIO.cpp` (read)
- `distro/print/pdfwriter/PDFWriter.cpp` (read)
- `distro/print/pdfwriter/SaveToDocuments.cpp` (read)
- `distro/print/pdfwriter/Image.cpp` (read)
- `distro/media/src/servers/media_addon/MediaAddonServer.cpp` (read)
- `distro/media/src/servers/media/DefaultManager.cpp` (read)
- `distro/media/bluetooth_audio/AudioSettings.cpp` (read)
- `haiku/src/kits/storage/AddOnMonitorHandler.cpp` (read)
- `haiku/src/kits/translation/TranslatorRoster.cpp` (read)
- `haiku/src/servers/media_addon/MediaFilePlayer.cpp` (read)
- `haiku/src/add-ons/media/media-add-ons/AbstractFileInterfaceNode.cpp` (read)
- `haiku/src/add-ons/media/media-add-ons/writer/MediaWriter.cpp` (read)
- `haiku/src/add-ons/media/media-add-ons/videowindow/VideoWindow.cpp` (read)
- `haiku/src/add-ons/media/media-add-ons/vst_host/VSTAddOn.cpp` (read)
- `haiku/src/add-ons/media/media-add-ons/vst_host/VSTHost.cpp` (read)
- `distro/smb/src/servers/mount/AutoMounter.cpp` (read)
- `distro/smb/src/servers/mount/ArchiveMounts.cpp` (read)
- `distro/smb/src/servers/mount/NetworkShares.cpp` (read)
- `distro/archive/archivefs/archivefs.cpp` (read)
- `distro/bluetooth/server/BluetoothServer.cpp` (read)
- `distro/bluetooth/server/PasskeyWindow.cpp` (read)
- `distro/power/server/power_daemon.cpp` (read)
- `distro/notifications/NotificationView.cpp` (read)
- `distro/notifications/NotificationWindow.cpp` (read)
- `haiku/src/servers/midi/MidiServerApp.cpp` (read)
- `haiku/src/servers/syslog_daemon/SyslogDaemon.cpp` (read)
- `haiku/src/bin/cddb_lookup/cddb_lookup.cpp` (read)
- `distro/login/SignInBackground.cpp` (read)

### Paths Not Checked (`not checked`)
- **Upstream `app_server` `GlobalFontManager` / FreeType font parsing of user fonts (`B_USER_FONTS_DIRECTORY`):** `not checked` (time-boxed; third-party FreeType parser robustness against crafted font files in `uid 0` `app_server` was not audited line-by-line).
- **Upstream `print` driver rendering parsers (`gutenprint`, `pcl5`, `pcl6`, `canon_lips`, `postscript` Ghostscript invocation flags):** `not checked` (driver binary/PS parsing and Ghostscript `-dSAFER` flags were not traced end-to-end).
- **Upstream `media` add-on internals (`cortex_logging_consumer`, `usb_webcam`, `dvb`, `equalizer`, `opensound`, `ffmpeg` plugin):** `not checked` (add-on loading and settings-write paths were audited; individual codec/DSP parsers were not traced line-by-line).
- **Upstream `input_server` methods (`pen`, `t9`) and `padblocker` settings parser:** `not checked` (`pen`/`t9` are not shipped in the default `regular` image).
- **Individual `BTranslationUtils` / `BTranslator` add-on image parsers (PNG/JPEG/TIFF/WebP/etc.):** `not checked` (third-party image library parsing inside `Login` / `PDFWriter` was not audited; add-on loading path was audited in R8).
- **`VBoxService` binary and boot diagnostic scripts (`r5-cpu-log`, `r5-gpu-selftest`):** `not checked` (outside third-party Guest Additions binary; `r5-vbox-shares.sh` already covered by P5).

---

## Verification Tests (QEMU / VirtualBox with a Standard Account)

Run each test signed in as a **standard user** (`uid >= 1000`, not in `admin`) and also verify the `user` (non-root admin, no elevation prompt) cases:

1. **R1 (`app_server` decorator & ControlLook):** Send `AS_SET_DECORATOR` and `AS_SET_CONTROL_LOOK` with a `.so` in `/tmp`; verify `app_server` refuses both with `B_NOT_ALLOWED` / `B_BAD_VALUE` and the constructor never runs.
2. **R2 (`launch_daemon`):** Send `B_LAUNCH_TARGET` (`"user"=0, "name"="installer"`), `B_LAUNCH_SESSION` (`"user"=0, "login"="root"`), and `B_STOP_LAUNCH_JOB` (`"name"="x-vnd.Haiku-Login"`) as a standard user; verify all return `B_PERMISSION_DENIED`. As `user`, place a test job in `/boot/home/config/settings/launch/` and reboot; verify it is not executed as `uid 0`.
3. **R3 (`shortcut_catcher`):** Send a `B_KEY_DOWN` with an archived `LaunchCommandActuator` to `input_server`'s `"Shortcuts commands executor"` port; verify no process is spawned as `uid 0`.
4. **R4 (`print_addon_server` & `print_server`):** Send `kMessageDefaultSettings` with `driver = "../../../../../tmp/test.so"` to `application/x-vnd.Haiku-print_addon_server`; verify rejection. Place a `.so` in `/boot/home/config/non-packaged/add-ons/Print/transport/` and restart `print_server`; verify it is not loaded.
5. **R5 (`debug_server`):** Crash a standard-user test binary, click **Debug** and **Save report**; verify `Debugger` runs with `uid == <standard user>` (not `0`) and saves the report in the standard user's home, never `/boot/home/Desktop`.
6. **R6 (`package_daemon`):** As `user` (without elevation), drop a test `.hpkg` with a `post_install_scripts` entry into `/boot/home/config/packages/`; verify the script does **not** run as `uid 0`.
7. **R7 & R15 (`input_server`):** As a standard user, send `IS_ACQUIRE_INPUT`, `IS_STOP_DEVICE`, and `IS_SCREEN_BOUNDS_UPDATED` to `input_server`; verify all are rejected. Leave a background poller calling `get_key_info()`, switch to Lock/Sign-in, type a test string, and verify the poller receives all-zero key states.
8. **R8 (`media_addon_server`, `screen_blanker`, `Login`):** Place a `.so` in `/boot/home/config/non-packaged/add-ons/media/` and `/boot/home/config/non-packaged/add-ons/Translators/`; verify neither `media_addon_server` nor `Login` loads it as `uid 0`.
9. **R9 & R13 (`registrar`):** As a standard user, call `BMimeType("application/x-vnd.Haiku-Terminal").SetAppHint(...)` and verify it does not affect the administrator's `BRoster::FindApp()`. Open a file as the administrator, switch to the standard user, and verify `BRoster::GetRecentDocuments()` does not list the administrator's file.
10. **R10 (`bluetooth_audio` symlink):** As a standard user, symlink `~/config/settings/Media/bluetooth_audio.new` to a root-owned test file and trigger a Bluetooth audio preference write; verify the root file is untouched.
11. **R11 (`mount_server` `NetworkShares`):** Configure an SMB share as Person A; switch to Person B (standard user) and send `kGetNetworkShares` / `kMountNetworkShare` / `kUnmountVolume` to `mount_server`; verify Person B cannot see, mount, or unmount Person A's share or volumes.
12. **R12 (`bluetooth_server` `PasskeyWindow`):** While `PasskeyWindow` is open, send `BMessage(kMsgPair)` from a standard-user test program to `PasskeyWindow`'s port; verify the window ignores it and pairing is not approved.
