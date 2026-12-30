# R5 multi-user and overlay migration

Architecture and order of work. R5 is a multi-user system: every account, the administrator too, signs in to a desktop of its own, has a private home in `/boot/home/users/<name>` and runs at its own uid; root runs only the system services. Where a section says something is not tested yet, that still holds. The older sections further down keep the paths of their time and are marked as history.

What this means for a program, and how to fix an older Haiku or BeOS program: R5Book, "Porting to multi-user R5" (`docs/r5book/porting-multi-user.html`).

## Startup programs (issue #5196, 10 Dec 2026)

Owner's decision (10 Dec 2026): the startup programs run as the person who signs in, with that person's own settings, like startup programs on Windows and macOS. What really belongs to the computer stays a system job.

Haiku started them as jobs of the launch target `desktop` (`data/launch/user`). In R5 that target lives in launch_daemon's uid 0 session, and Sign in never starts it (Login starts Tracker, Deskbar and the rest through `r5-desktop`), so these jobs never ran, and their `~` was root's home. Login now starts them in `_LaunchSessionHooks()`, after Tracker and Deskbar, for every person who signs in:

| Job | Before | After |
|---|---|---|
| LaunchBox autostart | job `x-vnd.Haiku-LaunchBox` of target `desktop`, `if setting ~/config/settings/LaunchBox/main_settings autostart`; never started | Login: `r5-desktop --user <name> --if-setting LaunchBox/main_settings autostart /system/apps/LaunchBox`, as the person, the person's setting; not in Safe mode |
| Mail check at start | service `x-vnd.Be-POST` of target `desktop`, `if setting ~/config/settings/Mail/new_mail_daemon DaemonAutoStarts`; never started at sign-in (a person's Mail still started it on demand, as that person) | Login: `r5-desktop ... --if-setting Mail/new_mail_daemon DaemonAutoStarts /system/servers/mail_daemon`, as the person; not in Safe mode |
| `UserBootscript` (and the `boot/launch` folder it runs) | job `user-bootscript` of target `desktop`; never started. Login already ran the person's own script | Login, as before: `/bin/sh ~/config/settings/boot/UserBootscript` as the person; the job is gone |
| Daylight saving check | job `check-daylight-saving-time`; never started. Login already ran `dstcheck` | Login, as before; the job is gone |
| First login script | job `first-login`; never started. Login already ran it | Login, as before; the job is gone |
| Time sync at boot | job `update-time` of target `desktop`, `if setting ~/config/settings/networktime settings "synchronize at boot"`; never started | System job `update-time` in `data/launch/r5-time` (system launch_daemon, uid 0), `on network_available`, when `/boot/system/settings/networktime settings` says "synchronize at boot" or does not exist (Time's default is on). Since 23 Dec 2026 (#5668) it also runs every four hours (`interval 14400`), and each time the network comes back. It sets the clock itself (`set_real_time_clock_usecs()`), because setting the clock needs root and Sign in may not run yet |

`r5-desktop --if-setting <file> <field>` tests the setting after it became the person, so root never reads a file in a person's home; the test is the one of launch_daemon's `if setting` without a value (a `BMessage` bool or non-empty string, or a driver settings line). A setting that is off ends r5-desktop without starting anything.

The network time settings (the servers, "Try all servers", "Synchronize at boot") are the computer's now: Time's Network time tab reads `/boot/system/settings/networktime settings` and writes it through Sign in (`r5_admin_write_machine_file()`, libr5admin), so a change needs the window's lock open. An older per-person `~/config/settings/networktime settings` is no longer read.

Fast user switching and Log out: a second person who signs in goes through the same first sign-in and gets their own LaunchBox, mail_daemon and `UserBootscript`, with their own settings. Switching back to a person who is still signed in starts nothing again. At log out they stop with the person's other teams (`stop_teams_of_uid()`); the time sync is not a person's and is not touched.

A person's own launch files (owner, 23 Dec 2026, issue #5214): `~/config/settings/launch` and `~/config/non-packaged/data/launch`, in the format of the system's (jobs, services, targets, `on` and `if`). Login starts a launch_daemon session (`BLaunchRoster::StartSession()`) for a person who has any, after their desktop started and not in Safe mode. That session becomes the person, with their groups and home and without the files the system launch_daemon has open, before it reads anything, and it reads only these two folders: the system's own user files (`data/launch/user`) hold the desktop and Sign in, which uid 0's session and Login start. The files are read at sign-in, so a new one runs from the next sign-in. A job gets the environment of the launch_daemon with `HOME`, `USER`, `LOGNAME` and `SHELL`; `env /system/boot/SetupEnvironment` in the job adds the rest, as in Haiku. `launch_roster` shows and changes the person's own jobs. The system launch_daemon tells the session about its events (`on network_available`), and never waits longer than a second for it: a session that does not answer, or that keeps answering slowly (5 seconds in all), is dropped until the next sign-in. At log out the session stops before the person's programs, so it starts no service again. The session of uid 0 still reads no home (root services audit R2).

## Fast user switching (build 10074, 25 Nov 2026)

More than one account can now be signed in at the same time, each on its own `app_server` desktop with its own workspaces, apps, Deskbar, Tracker, clipboard, key store, and notification server.

- **Switching.** Choose **Switch user…** in the Deskbar menu (when more than one account exists; not in the Guest menu) or **Other account** on the lock screen. Login switches `app_server` to Login's own desktop (uid 0) and shows Sign in, marking signed-in accounts with a green dot and "Signed in". Choosing a signed-in account asks for its password ("Unlock") and returns to its desktop with its workspaces and apps intact.
- **Locking.** Locking switches `app_server` to Login's own desktop (uid 0) and shows the lock window there; the locked account's desktop is hidden and receives no input.
- **Logging out.** Logging out asks that account's apps to quit while its desktop is still visible, then stops only that account's teams (`stop_teams_of_uid()`) and destroys only its desktop; other signed-in accounts keep running on the shared Vulkan/Skia device (implemented; per-account log out with a second session running is not yet verified end-to-end in VirtualBox).
- **Shutdown and restart.** When other accounts are signed in, `r5_show_shutdown_warning()` (`libr5ui`) lists the signed-in accounts and how many apps each has open; only an administrator (or an unlocked grant via `r5_admin_prompt_unlock()`) may proceed, and the registrar enforces this for `uid != 0`. From the Lock screen or Sign in, nobody at the keyboard is authenticated yet, so shutting down while any session is signed in requires an administrator unlock. On a one-account shutdown from Deskbar, the shown desktop stays on screen so apps can show "Save changes?" and Cancel still works (implemented; not yet verified end-to-end in VirtualBox).
- **Shared and Guest.** The shared folder `/boot/home/users/Shared` is handed to the administrator whose desktop is currently shown (at sign-in and on every switch). Guest may be one of several signed-in sessions and is still wiped at its log out and after guest teams stop at shut down.
- **Sound and notifications.** Sound from a hidden account's apps is muted in the audio mixer (`MixerInput` checks the in-process active desktop uid set by Login via `r5_admin_send()` to `media_addon_server`) until it returns (live playback muting not yet verified in VirtualBox; `system_beep()` plays as uid 0). Notifications arriving for a hidden account are queued in that account's `notification_server` and shown when it returns (implemented; replay not yet verified in VirtualBox). System-service (uid 0) notification lookups are routed to the active account's `notification_server`. An account's `notification_server` has its own message port: `BApplication` takes the port the launch_daemon keeps for the system job only when its own team or a team of the same uid owns it (29 Nov 2026; before, both copies read the uid 0 job's port and each notification went to one of them by chance). `BMessenger(signature)` also prefers the caller's own copy over the launch data of a job that runs as another uid, so an account's `notify` reaches its own server. For the notification server the registrar always decides, not the launch data (30 Nov 2026): a system service (uid 0) reaches the shown account's copy (`TRoster::HandleGetAppInfo`), and the uid 0 copy only when nobody is signed in; an account whose own copy is not registered yet (sign in, a restart after a crash) gets `B_BAD_VALUE`, never the hidden uid 0 copy.
- **AirPlay.** `airplay_server` runs once for each signed-in person, as that person (30 Dec 2026, #6510; it was a root service before). Login starts it after the Deskbar, not in Safe mode. There is one port, TCP 7000: the server listens only while its person's desktop is on the screen. Login says so with `r5_admin_send()` (`_NotifySessionVisible()`, the same message as for `notification_server`), and only uid 0 may. When the desktop leaves the screen, the port and all connections close, and sending stops. Not started in R5 yet.
- **Play on a TV.** `cast_server` runs as the person who plays something on a TV, started by the program that asks for it (30 Dec 2026). Its port for requests refuses every other uid, also uid 0. While the TV plays, it listens on one port for the TV alone. It plays on while the screen is locked or another person is on the screen, and Log out ends it with the person's other programs. Not started in R5 yet.
- **Key store and desktop isolation.** Tested in QEMU on 25 Nov 2026: one account got no key from the key store of another (`B_BAD_TEAM_ID`) and no program on its desktop (`B_PERMISSION_DENIED`; `docs/changelog/2026-W48.md`). `keystore_server` uses a kernel-verified port proxy (`get_port_message_info_etc()` + per-process secret). `app_server` has no proxy: launch_daemon pre-registers it, so its looper always owns the launch port. Its `AS_GET_DESKTOP` only returns a desktop port and grants nothing. The intent is that non-root teams cannot get another account's key store or desktop. `Desktop` `AS_CREATE_APP` also checks the kernel sender uid/team of the port message it came from, and refuses an `AS_CREATE_APP` that is not the first link message of its port message. Shared uid 0 UI system services (`print_server`, `debug_server`, `bluetooth_server`, `registrar`) attach to whichever desktop is shown when they first connect, and when `AppServer::_ActivateDesktop()` switches to a user desktop (`uid >= 1000`), they are handed from any hidden desktop to the newly shown desktop via `Desktop::HandoffSystemApps()` and `Desktop::_AdoptApp()`. Every other uid 0 program — including `Login`, `input_server`, the uid 0 `notification_server`, headless daemons, and any user-launched root program — stays bound to the desktop it attached to and never moves to another person's screen. When a person's desktop is destroyed at log out, any remaining uid 0 `ServerApp` on it is closed and handed to the shown desktop (the server keeps running, without its windows there). (The hand-over at log out was tested in QEMU on 26 Nov 2026, with the registrar.)
- **Per-uid registrar behavior.** Lookups by signature, `B_EXCLUSIVE_LAUNCH` / `B_SINGLE_LAUNCH`, `GetAppList`, `Broadcast`, active app, watchers, and clipboards are isolated per uid (uid 0 system services remain visible; uid 0 still sees all). Haiku apps keep their `libbe` ABI unchanged.

## Devices (installer security audit C1, 8 Dec 2026)

Haiku is single-user: every device node was published `0644`, devfs never enforced the mode, anyone could `chmod` a node, and the disk device manager let every account initialize or delete partitions. So any account could read another account's `0700` home or the password hashes straight from the raw disk, write them, or repartition the boot disk. The owner chose the fix on 8 Dec 2026; the reference was Linux (devtmpfs `0600 root`, udev modes, udisks2 and polkit for partitioning).

- **Node modes** are set by a fixed table in devfs (`kR5DeviceModes`, `devfs.cpp`): every device is `0600`, owner root, except:

  | Path under `/dev` | Mode | Why |
  |---|---|---|
  | `null`, `zero`, `random`, `urandom`, `dprintf`, `tty`, `ptmx`, `pt/*` | `0666` | everyone; a pty master belongs to whoever opens it |
  | `tt/*` | `0600` root, `0600` the account after `grantpt()` | the pty driver gives the slave (`devfs_set_device_owner()`), and takes it back when a new master opens. POSIX lets the group write too (`0620`), for `write` and `wall`; R5 has neither, and accounts share a group (30 Dec 2026, #6512) |
  | `gpu/*` (the R5 GPU interface render node) | `0666` | every Vulkan and OpenGL program; the driver keeps them apart |
  | `sensors/gpu/*` | `0644` | the temperature, the use and the driver of a graphics card, for ActivityMonitor and Settings; the driver opens it for reading only, and answers the same questions on the render node |
  | `power/*` (not `power/button/*`), `misc/r5_pstate` | `0644` | battery, lid, thermal and CPU speed for the account's programs; the self-test ioctl of `r5_pstate` needs root |
  | `graphics/*`, `joystick/*`, `ports/*`, `sensor/accelerometer/*` | `0600`, the shown account (seat) | `BWindowScreen` clones the accelerant, `BJoystick` and `BSerialPort` open them in the program, and so do programs that read the accelerometer; app_server runs as root |
  | `bus/usb/*` | `0666` | Devices and listusb read descriptors; `usb_raw` allows a configuration change and every transfer only to root |

  All nodes belong to root, also when an account's lookup made a driver publish them. `open()`, `access()`, `chmod()`, `chown()` and `mkdir` in `/dev` follow the BFS rules (`check_access_permissions()`, `check_write_stat_permissions()`). Root may still change a node at run time.
- **The account's own devices.** Input, sound, MIDI, cameras, Bluetooth and network devices are opened by servers that run as uid 0 (input_server, media_addon_server, midi_server, bluetooth_server, net_server), so they stay `0600` root. The render node stays open to every account (the GPU driver keeps programs apart, and a hidden account's programs keep running). The seat devices (owner's choice, 8 Dec 2026, like logind's uaccess) belong to the account whose desktop is shown, mode `0600`: `/dev/graphics/*` (so `BWindowScreen` keeps working), `/dev/joystick/*`, `/dev/ports/*`, and every CD, DVD and Blu-ray drive (`B_GET_GEOMETRY` type `B_CD`, so a DVD plays in MediaPlayer). libr5admin's `r5_admin_assign_seat_devices()` sets them: Login calls it at every sign-in, switch, lock and log out (in `write_desktop_session()`, `set_active_session()`, `clear_desktop_session()`), the mount_server at start and when a disk drive appears. With nobody shown (Sign in, the lock screen) they go back to root. devfs keeps the seat owner (generic syscall `r5_devfs`, `<r5_devfs_defs.h>`), so a joystick or serial adapter plugged in later belongs to the shown account at once. A file already open stays open after a switch.
- **Disks and partitions.** Disk and partition nodes are `0600` root. Every changing disk device manager call needs uid 0 (`ddm_userland_interface.cpp`): initialize, uninitialize, create and delete a partition, resize, move, defragment, repair (also a check only), name, content name, type, parameters, content parameters, and registering or unregistering a file as a disk. Reading the device list, partition data and disk systems, and watching, stay open. Renaming a volume (`_user_write_fs_info()`, Tracker's volume rename) needs uid 0 or the owner of the volume's root folder: the account the mount_server gave a stick to (uid= for FAT and exFAT, a chown otherwise) may rename it; the boot volume needs root. Registering a file as a disk is used by DriveSetup, `diskimage`, `mkfs` on an image file and `mountvolume` on an image; only DriveSetup has the prompt, the command-line tools need `sudo`. `checkfs` does not come through these calls: BFS itself does a check, a repair and a change of the boot block for uid 0 only (`bfs_ioctl()`, 27 Dec 2026, #6254), so it needs `sudo`. archivefs mounts through the mount_server and needs no file device. `mount` and `unmount` already did.
- **DriveSetup.** Started by an account it shows the disks. Any change (mount, unmount, create, initialize, change, delete, eject, register, write or save an image) asks the administrator prompt (`BAdminKit::BAdminRequest`); with a Yes it sends `kMsgSudoStartDriveSetup` to sudo_server, which checks `r5_admin_sender_elevated()` and starts `/boot/system/apps/DriveSetup` (root-owned, not writable by others) as uid 0 on the shown desktop, and the account's copy quits. DriveSetup is `B_SINGLE_LAUNCH`, but R5's registrar looks a single launch up per launching uid (`TRoster::HandleAddApplication()`, `InfoFor(&ref, appUid)`), so the account's copy, still running, does not block the uid 0 launch; `B_ALREADY_RUNNING` counts as success only when `GetAppList()` shows a uid 0 DriveSetup, which is then activated. The installer and Try R5 run as root and are unchanged.
- **Limits.** A root DriveSetup has root's file panels and starts DiskProbe as root: what the administrator allowed. USB sticks and CDs mounted by the mount_server work for everyone as before. Nobody but root can read a hard disk below the file system (DiskProbe), run `checkfs` or use a USB device through `libusb`; a CD or DVD drive only the shown account. A pty slave that is still open keeps its earlier owner until the next `grantpt()`. Not tested yet.

## Root and the homes (installer security audit I1, issue #5049, 8 Dec 2026)

**The rule.** A program that runs as uid 0, and the kernel, never load code from an account's home. Haiku is single-user, so every server found its add-ons, translators, libraries and boot scripts in `/boot/home/config` as well, and `/boot/home` belongs to the administrator `user` (uid 1000 or above since build 10007): anything that account's programs can write ran as root, or in the kernel. A program that drops to the account's uid (`r5-desktop`, sudo's commands for that account) uses the account's folders; a program that stays uid 0 uses only `B_SYSTEM_*` folders for code.

**Where it is enforced.** At the shared places, not per program:

- `find_directory()` (libroot and the kernel, `find_directory.cpp`): for uid 0 these resolve to the same folder in root's own home, `/boot/system/var/root` (mode `0700`, only root writes there), and still return `B_OK`: `B_USER_ADDONS_DIRECTORY`, `B_USER_NONPACKAGED_ADDONS_DIRECTORY`, `B_USER_TRANSLATORS_DIRECTORY`, `B_USER_NONPACKAGED_TRANSLATORS_DIRECTORY`, `B_USER_MEDIA_NODES_DIRECTORY`, `B_USER_NONPACKAGED_MEDIA_NODES_DIRECTORY`, `B_USER_LIB_DIRECTORY`, `B_USER_NONPACKAGED_LIB_DIRECTORY`, `B_USER_BIN_DIRECTORY`, `B_USER_NONPACKAGED_BIN_DIRECTORY`, `B_USER_APPS_DIRECTORY`, `B_USER_PREFERENCES_DIRECTORY`, `B_USER_SERVERS_DIRECTORY`, `B_USER_BOOT_DIRECTORY` and `B_USER_DESKBAR_DIRECTORY`. Many Haiku callers treat an error from `find_directory()` as fatal (`DiskSystemAddOnManager::LoadDiskSystems()` stopped and unloaded every disk system, so the installer could not partition in build w24), so the call does not fail: the callers see what they see on a home without add-ons, a folder that usually does not exist. In the kernel the same constants give `B_ENTRY_NOT_FOUND`; its module and driver paths skip a folder they cannot find.
- `find_paths()` and `BPathFinder::FindPaths()` (`find_paths.cpp`): for uid 0, the home installation locations (`~/config/non-packaged` and `~/config`) are left out for `B_FIND_PATH_ADD_ONS_DIRECTORY`, `_APPS_`, `_BIN_`, `_BOOT_`, `_DEVELOP_LIB_`, `_LIB_`, `_MEDIA_NODES_`, `_PREFERENCES_`, `_SERVERS_` and `_TRANSLATORS_`. That covers the accelerants, the media codecs and the locale catalog add-ons.
- runtime_loader (`runtime_loader.cpp`): a uid 0 program ignores `PATH`, `LIBRARY_PATH` and `ADDON_PATH` and uses the system defaults (the program's own `lib` and `add-ons`, `/boot/system/non-packaged`, `/boot/system`).
- runtime_loader (`elf_load_image.cpp`, `elf.cpp`, since 9 Dec 2026, root services audit R1, R4, R8): a uid 0 team loads an add-on, or `dlopen()`s a path, only from the system add-on, library and program folders (`add-ons`, `lib`, `apps`, `preferences`, `servers`, `bin` under `/boot/system` and `/boot/system/non-packaged`), root-owned, not writable by group or others, and an add-on not through a symbolic link (`docs/LIBR5.md`, "Trusted add-ons"). This also covers a path that comes from a message or a settings file, which the folder rules above do not: a decorator or control look set through app_server, a media add-on registered with media_server, a print driver or transport name, a screen saver name. The check is made on the file the loader opened, after it opened it, so the file cannot be swapped in between; for a `dlopen()` path since 9 Dec 2026 (review C), before that only for an add-on.
- `SetupEnvironment`: uid 0 does not run `~/config/settings/boot/UserSetupEnvironment`. The launch_daemon reads that file as root for app_server and the desktop jobs.

Haiku's boot option "Disable user add-ons" still works as before, for every account; for uid 0 the home folders are already off without it.

**What is not changed (lead to confirm).** Root servers still read settings and data from `/boot/home` (until 9 Dec 2026; since then from root's own home, `/boot/system/var/root`): input_server (keymap, mouse, keyboard, shortcuts), app_server (fonts in `B_USER_FONTS_DIRECTORY` and `B_USER_NONPACKAGED_FONTS_DIRECTORY`, its settings), media_server, notification_server, the welcome screen and the installer. Those are parsed, not run, and moving them would change what every account sees; a later change should give each of them the shown account's settings or the system's. `package_daemon` still manages the packages in `~/config/packages`: what they install is code in the home, and root does not load it. An account that wants a kernel driver of its own must put it in `/boot/system/non-packaged/add-ons/kernel` (with `sudo`); `~/config/non-packaged/add-ons/kernel` is no longer read.

## Folders by reference (9 Dec 2026)

**The problem.** Haiku opens a file or folder by `entry_ref` (device, directory inode, name) or by `node_ref` as well as by path. `entry_ref_to_vnode()` took the directory by inode and checked search permission on that one directory only, never on the folders above it. BFS queries return (device, directory, name) for every match on the volume, whoever owns it, and live queries send the same as notices. So a standard account could run a query such as `MAIL:read==0`, get another account's mail file names, and open them with `BFile(entry_ref)`; the `0700` home above did not stop it. Directory inodes on BFS can also be guessed.

**The rule.** For a caller that is not the kernel and whose effective uid is not 0, a node reached by reference is allowed only when a path walk would allow it: search (`X`) permission on its directory and on every directory above it, up to the root of its volume and on through the mount points above, to the global root. A volume's root folder is checked, the mount point it hides is not, as in a path walk. uid 0 and the kernel skip the walk; nothing changes for them.

**How.** `vfs.cpp` walks up with the `..` lookup that `dir_vnode_to_path()` uses and checks each folder with the file system's `access()` hook, the check a path walk makes (`r5_check_dir_reachable()`). For someone else (the account that opened a live query or started a watch) the same `check_access_permissions()` rules are applied to the folder's stat, for the uid recorded when the query or watch was opened and the groups of that team (no groups once the team is gone). Where it applies:

| Route | What happens for an account that may not reach the folder |
|---|---|
| `_kern_open_entry_ref()` (`BFile`, `BNode`, `BEntry` by `entry_ref`), creating a file by `entry_ref` | `B_PERMISSION_DENIED` |
| `_kern_open_dir_entry_ref()` with a name or with none (`BDirectory(node_ref)`), `_kern_create_dir_entry_ref()` | `B_PERMISSION_DENIED` |
| `_kern_entry_ref_to_path()` (`BPath(entry_ref)`) | `B_PERMISSION_DENIED` |
| Query results (`_kern_read_query()`) | the result is left out |
| Live query notices | not sent; a move out of sight arrives as a removal, a move into sight as a creation |
| Opening a live query on a port the account may not read (`_kern_open_query()`) | `B_NOT_ALLOWED` |
| `watch_node()` on a folder, or on a BFS file through its folder | `B_PERMISSION_DENIED` |
| A move to another folder, sent to an existing watch | a move to a folder the watcher may not reach arrives as `B_ENTRY_REMOVED`, a move from such a folder as `B_ENTRY_CREATED` |
| `watch_volume()` (all nodes of a volume) | `B_PERMISSION_DENIED` (uid 0 only) |

Everything else that names a node by (device, inode) works on a file descriptor that was already opened through one of these routes or by path: stat, attributes, rename, unlink and link take a descriptor and a path, so they follow the path walk. `_kern_get_next_fd_info()` was already uid 0 only.

**Live queries and moves (round 2, 9 Dec 2026).** The file system sends live query notices and moves with its own locks held, so the walk cannot run there. The notice is queued and the kernel thread "r5 checked notices" (`node_monitor.cpp`) checks and sends it.

- *Who is checked.* A live query is checked against the account that opened it: `query_open()` in `vfs.cpp` registers the opener's team and uid (by port, token and device) before the file system can send anything, and removes the registration after the file system freed the query. The owner of the port does not matter any more: an account could make a port, give it to a uid 0 team with `set_port_owner()` and still read it as its maker. An account may only open a live query on a port it may read (the owner, the maker, or uid 0, as `read_port()` checks), otherwise `B_NOT_ALLOWED`. Two live queries of different accounts with the same port, token and volume are refused (`B_BUSY`), because their notices cannot be told apart. A watch is checked against the team and uid that started it. A live query or a watch that the kernel or uid 0 opened is sent at once, as before, whatever port it names.
- *Moves for a watch.* A move to another folder names both folders. An account's watch on one of them learns the other only when it may reach it: otherwise the move arrives as `B_ENTRY_REMOVED` (moved out of sight) or `B_ENTRY_CREATED` (moved into sight); when neither may be reached nothing is sent. A rename inside one folder is sent at once.
- *Order and fairness.* Each subject (one live query opener by port, token and volume, or one watch by port and token) has its own queue, in order. The thread takes one notice per subject in turn, so one slow subject does not hold up the others.
- *Busy folders.* The thread does not wait for a busy folder: that subject is tried again after 20 ms, at most 50 times (one second); then the notice is decided as for a folder that is gone. Each try may print Haiku's "vnode ... is busy!" line in the syslog.
- *Folders that are gone.* Every "may reach" answer is remembered per subject (the last 64 folders), from the thread's own checks and from the results the opener read with `query_read()`. A removal, or the source of a move, whose folder can no longer be found (it was removed, as with `rm -rf` or emptying the Trash) is sent when that folder is in this list: the account could reach it before. A "may not reach" answer takes the folder out of the list. A new mode or owner of any node (`notify_stat_changed()` with `B_STAT_MODE`, `B_STAT_UID` or `B_STAT_GID`) empties the list of every subject and the thread's answers, because it may close the folder or one above it (11 Dec 2026, #5197); an answer that was found while a mode changed is found again. Any other notice that cannot be decided is not sent.
- *Dropped notices.* At most 2048 notices wait per team and 16384 in all. Above that a notice is dropped. Haiku has no way to tell a live query or a watch that it missed notices (there is no such opcode in `NodeMonitor.h`), so a Find window keeps what it showed until it is opened again. The drops are counted per subject and written to the syslog at most once per 10 seconds, and when the query closes: "node_monitor: N live query notices dropped for team T (port P, token K), too many waiting".

**Cost.** Per call, one `access()` hook call and one `..` lookup per folder level, from the entry cache and the vnode cache, without allocation and without reading the disk when the folders are cached. For `/boot/home/users/<name>/mail/in` that is seven levels. Query results of one folder share one walk. uid 0 (the registrar, Login, the servers) does not walk. A checked notice costs one allocation (without waiting for memory; when there is none, the notice is dropped and counted), one scan of the open subjects under one mutex, and later one walk; the thread reuses its answers for 100 ms while it has work, so a burst in one folder walks once. Each account's live query keeps about 1 KiB for the 64 folders.

**Limits.**

- The administrator, when not uid 0, is treated like any account: it cannot open another account's folders by reference either. `sudo` and root still can.
- A file on a file system other than BFS cannot be followed to its folder. `watch_node()` on such a file checks the root folder of its volume and the folders above that volume's mount point (11 Dec 2026, #5197), but not the folders between that root and the file. Homes are on BFS. Accepted as a limit (owner, 12 Dec 2026, #5197).
- A watch is checked again when a mode or an owner changes (12 Dec 2026, #5197): the kernel thread "r5 checked notices" checks every watch of an account that is not uid 0, at most once per 200 ms, and stops a watch whose node that account can no longer reach, without a notice (the owner's choice: Haiku has no opcode for it, and a Tracker window of that folder simply stops updating). The syslog says "node_monitor: watch of team T on D:N stopped, it can no longer be reached". Notices sent between the change and that check still arrive. The watch does not come back when the folder is opened again. A live query checks every notice, and forgets the folders it could reach when a mode or owner changes.
- A checked move reaches a watch later than the notices sent at once (creations, removals and stat changes in the same folder), so it can arrive after a notice that happened later.
- A removal from a folder that is gone is only sent when that folder was among the last 64 the subject was found to reach.
- A walk above the folder itself (the `..` lookups) still waits when one of those folders is busy; only the folder named in the notice is not waited for.
- A query result whose folder (`d_pino`) cannot be found is left out for an account that is not uid 0.
- `index_server` watches whole volumes with `watch_volume()`; run as an account it would get `B_PERMISSION_DENIED`. R5 does not ship or start it.
- Test: `secret-test` (`distro/tests/kernel/secret_test.cpp`, built by `scripts/build-stability-tests.sh`):
  1. Account A runs `secret-test setup`. It makes `~/private` (0755, inside the 0700 home) with the file `secret` and the folder `drop` (0777), and `/boot/home/users/Shared/secret-test` with `visible`, `moving`, `gone/doomed`, `closing/before`, the folder `watched` and `marker`, and prints the probe line.
  2. Account B (a standard account) runs that line: `secret-test probe <device> <home> <private> <drop> <secret node>`. Without waiting it checks `BFile(entry_ref)`, `BDirectory(node_ref)`, `BDirectory(entry_ref)` with a name, `BPath(entry_ref)`, creating a file and a folder by `entry_ref` in `drop`, queries by name and by attribute, `watch_node()` on the folder and on the file and `watch_volume()` (all refused or empty), and as controls a query that finds `visible` in Shared and a watch on the Shared folder and on `Shared/secret-test/watched` (all must work). It opens a live query on a port of a uid 0 team (must be refused), and one on its own port after giving that port to a uid 0 team with `set_port_owner()` (opened, but checked for B).
  3. While B waits (up to 60 s), account A runs `secret-test touch`. It changes `secret`, makes and removes `drop/created`, changes `visible`, moves `moving` into `drop` and back, removes `gone/doomed` and the folder `gone` (and makes them again for the next run), changes `closing/before`, closes the folder `closing` (0700), makes and removes `closing/after`, removes `before` and `closing` (and makes them again), closes `watched` (0700) and a second later makes and removes `watched/late` (and opens it again), and counts up the attribute of `marker` last.
  4. B checks that the marker changed (otherwise none of the notice checks count, and the probe fails), then: notices for `visible` arrived on the live query and on the given port (the controls); nothing on either names A's folders, `secret`, `created` or `after` (made after `closing` closed); the move out arrived as a removal and the move back as a creation, on the live query, the watch and the given port; the removal of `doomed` arrived although its folder was gone; the watch on `watched` got nothing about `late` (root: it did).
  5. Root runs the same probe line: every check must succeed, every notice about A's folder must arrive, and the watch must get the moves as moves.
  Every check prints PASS or FAIL.

**What a uid 0 service reads from an account (9 Dec 2026, review C).** Since the home layout, `find_directory()` gives uid 0 root's own home for every `B_USER_*` folder, and that stays. A service that runs as uid 0 and uses a file that an account's preference writes in the account's own home therefore reads that account's home itself, through `r5_admin_read_home_file()` (no link from the home down, only a small regular file of the owner of the home or of root):

- input_server: the keymap (`Key_map`, the Keymap preference) and the touchpad settings (`Touchpad_settings`, the Input preference) are those of the account on screen. Login already sends input_server the uid on screen (`IS_R5_SET_INPUT_METHOD_UID`, at the same moments as the sound); input_server then loads that account's keymap, tells the keyboards and every program (`B_KEY_MAP_LOADED`), and hands the touchpad settings to the touchpads (`B_SET_TOUCHPAD_SETTINGS`). On the lock Login names the locked account (`keymap_uid`), so the password is typed with that account's own keyboard layout; on Sign in and while switching accounts root's own `Key_map` (the welcome screen's choice) applies, so one account's layout never stays for the next (review C follow-up). Before the first Sign in, and for an account that has not chosen a keymap yet, root's own applies too. A `Key_map` whose header or character offsets do not fit is refused, and the system keymap applies. `IS_RESTORE_KEY_MAP` reads the same file, and a modifier key change is saved in that account's `Key_map` with `r5_admin_replace_home_file()`, keeping the keymap's name. input_server keeps the touchpad settings it gave the touchpads last, also those the Input preference sends (11 Dec 2026, #5195): a touchpad that starts later gets them from input_server, and the pad blocker filter (`padblocker`, copied into `distro/rest`) asks input_server for the threshold at every touchpad click, so both follow the account on screen and a change in the Input preference without a restart.
- app_server: the pointer size (`r5_cursor_scale`, the Input preference) comes from the home of each desktop's account, like the desktop settings and the decorator; a desktop of uid 0 reads root's.
- The clock: Login, which sets the time zone and whether the hardware clock keeps GMT for the Time preference, also writes root's `Time settings` (`timezone`) and `RTC_time_settings`, which launch_daemon's `InitRealTimeClockJob` reads at start. The clock belongs to the computer.
- input_server, the key repeat and the mouse (11 Dec 2026, #5153): `Keyboard_settings` (repeat rate and delay, the Keyboard preference) and `Mouse_settings` (speed, acceleration, buttons, double-click speed and type of each mouse, the Mouse preference) follow the same account as the keymap. An account without its own file gets root's. A change is saved in that account's file with `r5_admin_replace_home_file()`. The keyboards and mice read the new values at once.

Not affected: the notification server of an account runs as that account (Login starts one per session through `r5-desktop`), so it reads `~/config/settings/system/notifications` of that account; the uid 0 copy only serves Sign in. Printers belong to the computer: `B_USER_PRINTERS_DIRECTORY` is `/boot/system/settings/printers` for every account, also uid 0 (`docs/PRINTERS.md`), the spool file is taken from its owner's `~/config/cache/print-spool` by the owner's passwd entry, and each account's own printer choice is put in the request by `BPrintJob` in the account's program. media_server, media_addon_server, mount_server, bluetooth_server and print_server keep their own settings in root's home: only they write them (the preferences send them messages), and they are the same for everyone. keystore_server runs per account. The startup programs (`LaunchBox` autostart, `mail_daemon` autostart, `UserBootscript`) run as the account that signs in, and the time sync at boot is a system job with the computer's setting: see "Startup programs" below (issue #5196).

## Standard folders (10 Dec 2026)

Every home has the standard folders Desktop, Documents, Pictures, Videos, Downloads and Music, mode 0700. The owner's wish (10 Dec 2026): they are fixed folders, and each has its own icon (`docs/ICONS.md`, "Standard folder icons").

- One list: `r5_user_folder_name()` in `libr5storage.so` (`docs/LIBR5.md`) names Documents to Music; the Desktop is Haiku's `B_DESKTOP_DIRECTORY`.
- Made at every sign-in: `create_home()` in `distro/users/AccountAdmin.cpp` makes a missing folder, owned by the person. A folder removed in Terminal (`rm -r ~/Music`) comes back, empty, at the next sign-in (owner's choice). Its files are gone; Terminal is not stopped.
- Tracker keeps them where they are, as it keeps the Desktop (owner's choice: always no, no Shift override): "Move to Trash" and the rename are not offered, and a drag to another folder or to the Trash, or Shift+Delete, shows "… is one of the standard folders of your account. It cannot be moved, renamed or deleted." Copying the folder and making a link to it still work. The check is `FSIsStandardUserFolder()` in Tracker's `FSUtils.cpp`, next to `FSIsDeskDir()`, at the places that check the Desktop (`ConfirmChangeIfWellKnownDirectory()`, `MoveTask()`, `BPoseView::CanEditName()`, `CanMoveToTrashOrDuplicate()`) and in the delete task. Since then Shift+Delete does not delete the Desktop folder either; before, that path had no check.
- Only Tracker and the file panel (both `libtracker.so`) keep them. The file system does not: BFS has no flag for that, and the person owns the folder. Making them undeletable on disk would be kernel work.

## Current system (audit of 2026-10-29, with later changes)

Written in October 2026 and extended since. A date in a line says when it was added; the parts without one are of October and may be history. What holds today for homes, sign-in and switching is in the sections above and in "Chosen home layout".

### Accounts and desktop

- Image user is `HAIKU_ROOT_USER_NAME = user` (`distro/UserBuildConfig`), real name `R5 user` (`R5OS` before 8 Dec 2026), host `r5os`.
- Home is **`/boot/home/users/<name>`** for every account since 9 Dec 2026 ("Chosen home layout"); before that the first administrator had `/boot/home`. Tracker Desktop, `~/config`, mail, and `find_directory(B_USER_* )` all point there for the live session.
- `/etc/passwd` and `/etc/shadow` exist. Tools: `src/bin/multiuser` (`useradd`, `userdel`, `passwd`, `su`, `login`) and `verify_password()`.
- Graphical **Login** is on the boot path (build 10004): `data/launch/user` `run { login }` starts `/system/apps/Login` instead of `desktop`. Password check uses `verify_password`. Success starts `target desktop` in the same session (`BLaunchRoster().Target("desktop")`). Login stays running (hidden). **Log out** (build 10005) is Deskbar → Login: quit session apps, `StopTarget("desktop")`, show Sign in. `StartSession` for a different account is not wired (would start a second app_server). **Home modes** (build 10006): extra homes `0700`; `/boot/home` is `0711` with private children. **Build 10007:** After a valid password, Login asks the registrar to move `user` to a free uid ≥ 1000 (since 25 Nov 2026 one registrar request, `new uid` in `B_REG_UPDATE_USER`, so the account is never deleted on the way; before that delete + add, issue #4640; the account is put in group `admin` first and the sign-in fails if that fails, issue #4641; the walk that gives it `/boot/home` runs once, on its own thread, with progress on Sign in and a marker `/boot/system/settings/r5-home-owner`, and leaves `/boot/home/users` with uid 0, issue #4644; Log out stops every team of that uid, issue #4642) and keeps a locked `root` at uid 0. Tracker/Deskbar start via `r5-desktop` (`load_image` then exit so Deskbar shows Tracker/Deskbar, not four helper names). Login stops `x-vnd.Be-TRAK` / `x-vnd.Be-TSKB` by name before that; `GetJobs("desktop")` fails without a session daemon. launch_daemon jobs are not prefixed with `r5-desktop`. app_server keeps those apps on the existing screen (uid 0 Login desktop) until `StartSession`; otherwise they open a second, invisible desktop. Do not rewrite `/etc/passwd` behind the registrar. Extra homes then apply to the account at the desktop. **Build 10008:** Sign in writes that account into the session file. Tracker and Deskbar run as that uid and home (`/boot/home` or `/boot/home/users/<name>`). Still one screen. Not `BLaunchRoster::StartSession`. Log out does not message the launch daemon (a `launch_daemon user` stopped in the debugger never replies). Sign in does not call `Target("desktop")`. `target desktop` jobs are not tied to `initial_volumes_mounted`.
- **Image identity (#68, 2 Dec 2026).** New images ship `root` at uid 0 (home `/boot/system/var/root`, locked `!` in `/etc/shadow` mode `0600`) and `user` at uid 1001, gid 100 (`users`), home `/boot/home/users/user` (since 9 Dec 2026; `/boot/home` before), member of group `admin` (`gid 103`). `autologin` explicitly starts `"root"` (falling back to `getpwuid(0)` only on unmigrated disks where `root` does not exist yet). Since 9 Dec 2026 `/boot/home` stays root's; on the first Sign in `create_home()` hands `/boot/home/users/user` to `user` and copies FirstBootPrompt's `Locale settings` and `Key_map` from root's settings (the walk `first_home_walk_needed()` / `own_first_home()` is gone). Existing disks where `user` is still uid 0 keep `migrate_admin_off_root()` unchanged.
- **`sudo` (#4755, 2 Dec 2026).** Unprivileged `/boot/system/bin/sudo` sends requests over `libr5admin` (`r5_admin_send()`) to the headless uid 0 `sudo_server` (`data/launch/system`, without `no_safemode`, so it works in Safe mode and over SSH). Only members of group `admin` (not standard accounts, not guest, and not a Settings unlock grant) are allowed, with their own password. I/O descriptors are passed over `/boot/system/var/run/r5-sudo.sock` via `SCM_RIGHTS` with a single-use 128-bit token. Started from a DVD, where `/boot` cannot hold a socket, the socket is `/run/r5-sudo.sock` on the in-memory root file system; the reply to the run request names the path (8 Dec 2026). When the caller's standard input is a terminal, the command gets a pseudo terminal of its own, in a session of its own, set up as Terminal sets up its shell; `sudo_server` passes the keys and the output between the two terminals and keeps the caller's terminal raw meanwhile, so a root shell (`sudo -s`, `sudo -i`) has job control and `^C`/`^Z` reach it. `sudo` passes a window-size change on (11 Dec 2026, #5200).
- **Packages and Installer (#68, 2 Dec 2026).** `package_daemon` exposes a `libr5admin` admin port and refuses `B_MESSAGE_COMMIT_TRANSACTION` on its normal port. `BDaemonClient::CreateTransaction()` and `CommitTransaction()` go through `r5_admin_send()`: `package_daemon` checks `r5_admin_sender_allowed()`, creates `transaction-N` owned by the caller (mode `0700`), normalizes system `.hpkg` ownership to `0:0`, and removes the empty transaction directory after commit. Non-administrators receive `"Only an administrator can install or update system packages."` in `pkgman`, `HaikuDepot`, and `SoftwareUpdater`. `Installer` preserves existing `passwd`, `group`, and `shadow` on reinstall and refuses non-administrators. Since 7 Dec 2026 it installs only as root, from the welcome screen; `sudo_server`'s `kMsgSudoFinishInstall` (ownership and `shadow` for a start from a live desktop) is retired.
- **Printing as the account (9 Dec 2026).** The Page setup and Print setup windows, the driver dialogs, the preview, the "set up a printer?" question and a "Print To File" printer's save panel and file run in a `print_addon_server` that the account's own `BPrintJob` starts, so they run with the account's uid, home and desktop. print_server (uid 0) keeps the spool, the queue and the device and network transports, and refuses `PSRV_SHOW_PAGE_SETUP`/`PSRV_SHOW_PRINT_SETUP` and every Print To File job. Before, all of these ran as root: the save panel could overwrite any file and browse every home, and the question opened Settings as root. `docs/PRINTERS.md`, "Who runs what".
- **Shared uid 0 UI services & crash dialogs (#4774 follow-up, 2 Dec 2026).** `r5_is_shared_ui_service()` in `Desktop.cpp` requires both the exact `/boot/system/servers/<service>` `B_APP_IMAGE` and parent = system `launch_daemon` (`uid 0`, `parent == B_SYSTEM_TEAM`), so a `sudo`-launched program claiming one of those signatures never moves to another account's desktop. `registrar` stays on the allowlist because `ShutdownProcess::Do()` calls `InitGUIContext()` for `ShutdownWindow`. `debug_server` waits until `/boot/system/settings/r5-desktop-session` names the crashing team's uid before opening `DebugWindow`, so a hidden account's crash dialog never appears on another account's screen. Since 9 Dec 2026 the `package_daemon` is on that list too (ProblemWindow and ResultWindow need an answer). A uid 0 system message that needs no answer is a notification, which the registrar sends to the account on screen: the media_server's "Launching media_addon_server failed" and the package_daemon's "Package error" were alerts that stayed on the Sign in desktop or on a hidden one. The Video Window media node is a local flavor (`B_FLAVOR_IS_LOCAL`): it runs in the program of the account that started the video, so its window opens on that account's desktop and stays there after a switch; media_addon_server refuses a global one. Input methods: `input_server` stays uid 0 on its own desktop. Its bottom line (the text an input method composes for a view that cannot show it) is shown by `input_agent` (until 9 Dec 2026 `input_method_line`), which Login starts for each account as that account, next to the per-session notification_server; it quits with the rest of the session at log out. The agent registers over input_server's admin port, which keeps one agent per kernel-named uid and takes it only from a team that runs `/boot/system/servers/input_agent`. Login sends input_server the uid on screen at the same moments as the sound (`_SetActiveAudioUid()`: 0 for Sign in and the lock), and input_server sends the events only to that account's line and types the confirmed text itself, so composed text never reaches another account. Without a line there is no bottom line; the confirmed text is still typed. Since 9 Dec 2026 (root services audit R3, R7, R8, R15) the agent also runs the account's keyboard shortcuts and starts the screen saver. Haiku's `shortcut_catcher` filter ran a shortcut inside input_server, as uid 0, and is no longer installed. The agent reads the account's own `shortcuts_settings` and runs the shortcut's actions in its own team, as that account. To input_server it hands only data: per shortcut a key and a table of the modifier states that match (at most 96). input_server matches the key after its filters and tells the agent of the account on screen; never on Sign in, the lock or the administrator prompt. Keys the shortcut types go back through the admin port (`IS_R5_INJECT_INPUT_EVENTS`), only from the agent of the account on screen, marked so they are not matched again. While a program of the account on screen records a key combination (`IS_R5_RECORD_KEYS`, sent by the Keyboard shortcuts page), that account's shortcuts wait, for at most a minute, so the page can also record one that is in use. The screen saver filter reads the timing the shown account's agent sent, and when it is time asks that agent to start `screen_blanker` as that account; it no longer starts it as uid 0 or by signature. Libbe's input calls (`get_key_info()`, `modifiers()`, `get_key_map()`, the `set_*()` calls) go to input_server's admin port, where the kernel names the sender (`docs/LIBR5.md`, "Admin requests"): the keys and the modifiers go only to uid 0 and to the account on screen, never behind the lock, and only they change the keyboard and mouse settings. Only uid 0 may quit input_server (`B_QUIT_REQUESTED`, `input_server -q`). After a restart a program may not move the pointer until Login has sent the guard again; Login sends the guard and the uid on screen whenever input_server starts. input_server opens the keymap, the keyboard and the mouse settings without following a symbolic link (R10), and refuses a keymap larger than 16 KiB (R19).
- **The Debugger runs as the account whose program crashed (9 Dec 2026).** For a crashed team that is not uid 0, debug_server starts the Debugger (also Save report and the command-line `consoled` case) through `/system/apps/r5-desktop --user <owner>`, so it has that account's uid, home and Desktop; r5-desktop reports the started team through `R5_REPORT_TEAM_FD`. No owner account, no debugger: the team is killed. A Debugger that already runs gets the team only if it belongs to the same uid. The core file goes into the owner's own `Desktop`. A uid 0 team keeps the root Debugger. (Not compiled or tested yet.)
- `app_server` still has multi-user gaps (Haiku #17357, #10642).
- Personal vs system: `B_USER_SETTINGS_DIRECTORY` (`~/config/settings`) vs `B_SYSTEM_SETTINGS_DIRECTORY`. Appearance, Backgrounds, Deskbar, Tracker, and app_server `DesktopSettings` already use `find_directory`. For uid 0 that maps to root's own home, `/boot/system/var/root` (`get_user_home_path` skips `getpwuid`; `kUserDirectory`, `/boot/home`, before 9 Dec 2026). The desktop uid is ≥ 1000, so `find_directory` follows that account's home, `/boot/home/users/<name>`. Sign in writes that account into the session file. Tracker and Deskbar then run as that uid and home. This is not `BLaunchRoster::StartSession` (that would start a second app_server); each account gets a desktop of its own in the one app_server ("Fast user switching").
- Packages: system-wide in `/boot/system`. Per-user config in `~/config`. Do not invent a second package format. Since the home layout of 9 Dec 2026 there are no packages in a home: `/boot/home/config` is no longer a packagefs mount, a commit for the home location gets `B_TRANSACTION_BAD_REQUEST` (`Root.cpp`), and every package is installed for the whole computer, by an administrator.

### Chosen home layout

The owner's decision of 9 Dec 2026, which replaces the earlier rule that the first account kept `/boot/home`:

> `/boot/home` becomes a root-owned system folder. Every account, the administrator too, lives in `/boot/home/users/<name>`, mode 0700. Root's home is `/boot/system/var/root`, mode 0700. For uid 0, every `B_USER_*` and `B_FIND_PATH` user location resolves to root's own folder.

The answers to the questions of the same day:

1. All administrators are equal. There is no "first administrator" any more; the last-administrator rule (no disabling, deleting or demoting the last enabled administrator) protects the computer.
2. No compatibility links in `/boot/home`.
3. Kernel driver settings belong to the computer: `/boot/system/settings/kernel/drivers`. The kernel, the boot loader and libroot's `driver_settings.cpp` read only that folder; the old `/boot/home/config/settings/kernel/drivers` is not read, and the first Sign in after the move does not copy it (#5165: R5 was not released with the old layout). Only root writes the new folder, so Media, Display, Screen and Virtual memory write through the lock and Login (`r5_admin_set_driver_setting()`, `docs/LIBR5.md`).
4. No home packagefs: `vfs_boot.cpp` no longer mounts `/boot/home/config`. Packages that were in `/boot/home/config/packages` move to `/boot/system/packages`.

What a home holds: Desktop, Documents, Pictures, Videos, Downloads, Music, mail and `config` (`create_home()` in `distro/users/AccountAdmin.cpp`). `/boot/home` itself holds only `users`, owned by root, mode 0755; the shared folder is `users/Shared` (below). A new home gets the language and keyboard of the Sign in screen from root's settings.

Session home must come from `passwd` + `find_directory`, not copied path strings. For uid 0, `find_directory()` gives `/boot/system/var/root` for every user folder (`get_user_home_path()` in `find_directory.cpp`), and `SetupEnvironment` sets `HOME` to it.

**Image and Installer.** The image puts Haiku's home skeleton in `/boot/home/users/user`, the home of the image account (`distro/image/r5_late_image`), and writes the marker `/boot/system/settings/r5-home-layout` with `done`. The Desktop "Home" link points one folder up (`..`), so it stays right when the Installer renames `users/user` to the login name chosen at install (`sudo_server`, `rename_image_home()`). The Installer copies the language and keyboard to the new home and to root's settings. The minimum image has only root, so its skeleton becomes `/boot/system/var/root`, next to `/boot/home/users` with only the empty shared folder `users/Shared` in it (`distro/image/r5_late_minimum`).

**An older disk.** On the first Sign in after the update, Login moves the old layout (`move_first_home()` in `AccountAdmin.cpp`), with the Sign in screen's progress:

1. The marker says `moving <name> <uid> <gid>`.
2. The Sign in settings (language, keymap, keyboard, mouse) and the clock's `Time settings` (time zone) and `RTC_time_settings` (hardware clock in GMT or local time), which launch_daemon reads from root's settings at start, are copied to root's settings, each only when root has none. The old home's driver settings are not copied (#5165); they move with the home and are not read.
3. Valid `.hpkg` files in `/boot/home/config/packages` are copied to `/boot/system/packages` and removed from the home; each is named in the syslog. A package of the same name in the system stays, and the home copy stays too.
4. Everything in `/boot/home` except `users` and `Shared` moves into a new folder that becomes `users/<name>`. Every entry is checked first (same volume, not a mount point); when one fails, or a later rename fails, everything moved so far goes back to `/boot/home`, so the old layout stays whole and the next Sign in tries again. A name that is in both places (a cut off move, then the name made again in `/boot/home`) never stops the move: the newer one, in `/boot/home`, is set aside as `<name>.old-<n>`, when moving and when putting back. Links that pointed into the old home are pointed at the new one. A folder `users/<name>` that was already there is set aside as `.<name>.old-<n>`.
5. Before the files get their owner, what uid 0 wrote in the old `config/settings` (also inside the account's own folders there) moves to the same place in `/boot/system/var/root/config/settings`: root services kept their settings in the old home, mount_server its `network_shares` with everyone's shares. A name root already has is kept and the old one becomes `<name>.old-<n>`. The Sign in settings stay with the account (root got its copy in step 2). This is decided by owner only when the old first walk gave `/boot/home` to the administrator; otherwise every file has uid 0 and only `network_shares` moves (owner root, mode 0600). mount_server, which found no `network_shares` at startup, reads it again before its first request.
6. The marker says `moved`; the account's home in `passwd` changes through the registrar; the home gets its owner and mode 0700; `/boot/home` becomes root's, mode 0755; the marker says `done`.

Each step can be repeated, so a power cut in the middle continues at the next Sign in. Only that administrator's Sign in waits for the move (and shows "Could not prepare your files" when it failed); an account whose home is already in `/boot/home/users` signs in, also while the move runs or after it failed.

**The shared folder (owner, 10 Dec 2026).** The folder for every account and the guest is `/boot/home/users/Shared`, next to the homes, like `/Users/Shared` on a Mac and `C:\Users\Public` on Windows. It was `/boot/home/Shared` from Nov 2026. Mode 01777, owner root or the administrator on screen, as before. `R5_SHARED_FOLDER_PATH` in `R5Admin.h` names it.

- **No link at the old place.** The rule "no compatibility links in `/boot/home`" (answer 2 above) holds for Shared too (owner, 10 Dec 2026). A path someone typed or stored as `/boot/home/Shared` no longer works; the links R5 made are moved along (below).
- **Moving an older disk.** At every start, before Sign in, Login (`ensure_shared_folder()` → `move_old_shared_folder()` in `AccountAdmin.cpp`) moves a real folder `/boot/home/Shared` to `users/Shared` with one `renameat()`: contents, mode, owner, attributes and every node reference (Tracker's recent folders, queries) stay. A power cut leaves it in one place or the other. When `users/Shared` is already a folder (the installer put an empty one on a disk from before), the old entries move into it one by one; a name that is in both stays, and the old entry comes next to it as `<name>.old-<n>`; the empty old folder is then removed. A `users/Shared` that is not a folder is set aside as `users/.Shared.old-<n>`. Nothing is followed or deleted.
- **Links.** At every sign-in a `Shared` link on the Desktop or in the home that points into `/boot/home/Shared` is pointed at the same place in `users/Shared` (`update_old_shared_link()`). When an administrator's home moves out of `/boot/home` (step 4 above), every link in it into the old folder is changed too (`relink_old_home_links()`). Other links a person made elsewhere keep the old path and do not work. A path a program stored and reads through `r5_update_old_home_path()` (libr5storage; Mail, WebPositive, PackageInstaller, Sendan) is mapped to the same place in `users/Shared` (extended 10 Dec 2026, before the first release, owner's choice).
- **Not an account.** Code that reads `/boot/home/users` or a passwd home asks `r5_admin_is_account_home()` (libr5admin, `docs/LIBR5.md`): the account list, Deskbar's account count, deleting an account's files, `lock_private_homes()` (which makes every home 0700 and keeps Shared 01777), Recovery's list of homes, and the installer's walk of the new disk's homes. `shared` in any capitalisation is no login name (`r5_admin_check_login_name()`, and `useradd`, which also refuses the shared folder as a home with `-d`).
- **The kernel.** The rules for folders reached by reference (#5188, "Folders by reference" above) check the permission bits of every folder on the way, not names, so they need nothing for Shared: `users` is 0755 and Shared 01777.

### Login and sessions (later)

History (October 2026): the plan then was one graphical session at a time; fast user switching (build 10074, above) replaced it. Reuse `src/apps/login`. Logout must tear down Tracker/Deskbar/user jobs (`data/launch/user`) so the next login does not inherit processes or `~/`. Remaining product work is GitHub [#63](https://github.com/r5-operating-system/r5os/issues/63): lock screen [#64](https://github.com/r5-operating-system/r5os/issues/64) is the leaf menu (build 10013), then guest/Public [#65](https://github.com/r5-operating-system/r5os/issues/65).

Layout target for that screen: Windows 11-like arrangement (centered person, name, password under it, power at the bottom). Haiku widgets, not a Windows chrome clone.

Admin vs standard: POSIX groups (not only a checkbox). Privileged work through a checked helper, not “run Deskbar as root”. Never delete or demote the last administrator without a recovery path.

### Migration of existing disks

Detect actual layout. Typical live disk: one `user` and `/boot/home` already full of files. Map that identity to the first administrator. Back up before chown/move. Fresh install: first-boot create-admin is a later step. If the layout is unknown, refuse destructive changes. Since 9 Dec 2026 that administrator's files move to `/boot/home/users/<name>` ("Chosen home layout").

## Password hashes (accounts step 5, 24 Nov 2026)

- A password set through Login (Add account, Change password, an administrator reset) is stored in `/etc/shadow` as an Argon2id PHC string, `$argon2id$v=19$m=65536,t=3,p=1$<salt>$<hash>`, made by the Security Kit (`BPasswordHash::Hash()`, `make_password_hash()` in `distro/users/AccountAdmin.cpp`).
- `account_password_matches()` checks such a hash with `BPasswordHash::Verify()`. An older hash, scrypt (`$s$`) or DES, still goes through `crypt()` and keeps working. A sign-in does not rewrite an older hash.
- libroot's `crypt()` (`distro/kernel/src/system/libroot/posix/crypt/crypt.cpp`, an R5 snippet) hands a `$argon2id$` setting to the Kit's `r5_security_crypt()`, so `su`, `login` and `sshd` accept the new hashes too. `crypt(key, NULL)`, which `passwd` uses, still makes scrypt.
- `/etc/shadow` holds no colon in either format, and `!` in front of either one still means a disabled account.

## Try R5 and an installed R5 (accounts step 5, 24 Nov 2026)

The R5 stick image is the live medium. `distro/image/r5_late_live_medium` puts `/boot/system/settings/r5-live-medium` (root-owned) in the image; `distro/UserBuildConfig` runs that script only for `@r5-anyboot` (since 8 Dec 2026, installer audit H1). The Installer leaves that file out (`distro/rest/src/apps/installer/WorkerThread.cpp`), so an installed R5 does not have it. `r5_is_live_medium()` in `libr5admin.so` (`<R5Admin.h>`) checks for it; Sign in, `AccountAdmin`, the password check and the welcome screen use that one call.

**Try R5 (the live medium).**
- The account keeps no password. Sign in shows no password field, and shows the note "You're trying R5. Passwords for mail and online accounts are forgotten when you shut down." (since 25 Nov 2026; Wi-Fi passwords are kept)
- Login starts `keystore_server` for the session and asks for a key store in memory only (`kR5KSFieldMemoryOnly`). The master key is random, nothing is read from or written to disk, and everything in it is gone at log out or shut down.
- "Keep my things on this stick" waits until it is proven that the stick keeps changes after a restart (`generated/GUEST-SHARED-DESIGN.md`, "The live USB session").

**An installed R5.**
- An account without a password (not the guest) gets the first-start screen on Sign in, once, before its first desktop: "Your name", a password twice with the eye, and the strength hint (`BPasswordStrengthBar`).
- Login checks again that the account still has no password, then writes an Argon2id hash and the name (`set_first_password()`). It signs in with the new password, so the key store gets its password protector at that sign-in.
- Without a new password Login refuses the sign-in ("Choose a password first."). An existing install whose account has no password gets the same screen at its next Sign in.

Since 8 Dec 2026 (installer audit H1) the raw image (`@r5-raw`, QEMU and VirtualBox) and the VMware image are not the live medium: they start like an installed R5, with the language screen once and then Sign in's first-start screen for `user`. A QEMU test that signs in the Try R5 way plants the marker in its own copy of the image (`scripts/r5_try_image.py`).

**What the installer takes to the new disk** (since 8 Dec 2026, installer audit H2). The system and the image's settings, the account's language and keyboard, Wi-Fi networks, and the account typed in the installer. Not: the live home's files (only its folders, the Desktop links into `/boot/system` and the kernel driver settings), `/boot/home/users` and the accounts with a home there (their `passwd`, `shadow` and group lines, left out by sudo_server), the administrator-prompt grants, the session, guest and home-owner files, and the contents of `system/var/log`, `system/var/run`, `system/var/root`, `system/var/r5-archives` and `system/cache/tmp`. The list is `WorkerThread::EntryFilter`.

## Limits found in the review of steps 1 to 4 (24 Nov 2026)

- **Key store values.** An account owns its own protector file (mode 0600), and Login runs the Argon2id values in it as uid 0. Only the fixed choice is accepted: at most 64 MiB, 3 passes, 1 lane (`R5KeyStoreCrypto::IsAllowedPasswordParams()`). A file with other values is refused like a wrong password, and Login moves that key store aside as `.old`.
- **Who is the guest.** Login, the wipe and Deskbar all use the same rule: login name `guest`, home `/boot/home/users/guest`, and the uid in `/boot/system/settings/r5-guest-uid`. Deskbar asks `r5_admin_is_system_guest()` in `libr5admin.so`. An older account called `guest` keeps its lock and its files. The switch file `r5-guest-enabled` only counts when uid 0 owns it and others cannot write it.
- **Deleting in Shared.** `/boot/home/users/Shared` (until 10 Dec 2026 `/boot/home/Shared`) is mode 01777. The sticky bit lets only uid 0, the owner of a file and the owner of Shared delete there; group `admin` does not count. When an administrator signs in or switches to their desktop, Login makes that administrator the owner of Shared (the folder itself, never what is in it; `write_desktop_session()` / `set_active_session()`). A standard account or the guest leaves the owner as it is.
- **USB sticks (#4946, 7 Dec 2026).** FAT and exFAT keep no owners: the whole volume belongs to one uid and gid, given at mount time as `uid <n> gid <n>` (only a uid 0 mounter may name them; anyone else gets their own). The mount_server (uid 0) mounts a removable FAT or exFAT volume for the account in `/boot/system/settings/r5-desktop-session` (USB, memory card or removable media; never on the disk R5 started from; internal disks stay root's, as on Linux without polkit). It watches Login's two session files: at Sign in, a switch and a log out, a stick that belongs to root (plugged in at Sign in) or to someone no longer in `r5-desktop-sessions` goes to the account on screen, by a uid 0 `chown` of its root directory. A stick of an account that is still signed in stays with that account after a switch. FAT files are `rwxr-xr-x` for that owner; exFAT and NTFS stay writable for everyone, as before. BFS sticks keep their own owners. The mount_server's alerts follow the shown desktop (`r5_is_shared_ui_service()`).
- **Discs (#5433, 13 Dec 2026).** A CD, DVD or Blu-ray in a drive (ISO 9660 or UDF on removable media, never the disc R5 started from) is mounted like a stick, with `uid <n> gid <n>`: every file belongs to the account on screen, nobody else may open it, and setuid and setgid bits on the disc are dropped (`r5_fs_owner.h`, as for an `.iso` since #4977). At Sign in it goes to root. A disc cannot be chowned, so where a stick gets a `chown`, the mount_server unmounts the disc and mounts it again for the account on screen; a disc that is in use stays as it is.
- **`/boot/home` is 0755 (25 Nov 2026).** It was 0711. Haiku's `BEntry` opens the parent folder for reading, and BFS refuses that without the read bit, so Tracker showed Shared (then `/boot/home/Shared`) as a broken link for every account except the owner of `/boot/home`. Other accounts can now list the names directly under `/boot/home`, not what is in them: those names stay 0700/0600 (`lock_private_homes()`).
- **Folders inside Shared.** The sticky bit protects only Shared itself, as with `/tmp`. A folder made in Shared belongs to its maker and has no sticky bit, so its maker can delete what others put in it.
- **Copies of a password.** The keys of the key store and the derived key are wiped, and since this review the Security Kit keeps its secret buffers out of swap (`mlock()`, best effort). The password itself still passes through the admin message to Login, which is not wiped. `crypt()`'s static buffer holds the hash, not the password.

## Who the accounts are

The image has **one administrator**: login name `user`, gecos "R5 user" (R5OS before 8 Dec 2026), home `/boot/home/users/user` (since 9 Dec 2026). That is who should work at the desktop after Sign in.

A **standard user** is optional: created in Users & Accounts, uid ≥ 1000, home `/boot/home/users/<name>`, group `users`, not `admin`. Sign in as that account (build 10008) starts Tracker and Deskbar as that uid and home, on a desktop of its own (build 10074). Preferences stay visible. Network, Screen, Time, and Users & Accounts are locked until an administrator password is entered (build 10009). Users & Accounts (build 10011) shows that account its own card only, and it can change its own name, email, picture, and password while the lock is on. The picture is stored as a raw bitmap in `config/settings/r5-account/picture` (256 by 256 since 19 Dec 2026), never as PNG or JPEG, because Sign in reads it as uid 0 and must not run an image decoder on a file the person made; why, and the limits: `docs/LIBR5.md`, "Account pictures". The accounts list, Add, Disable, and Delete appear after Unlock. Sign in still lists every account that can sign in.

`nicky` / `nicky2` / `nicky3` were accounts added on VBox disks while testing Add/Delete. They are not in the jammed image and not a product role. Tests may create a standard user with any valid name.

`sshd` (uid 1000), `ftp`, `nobody` stay hidden. Do not reuse uid 1000 for `user`.

No new overlays for this work. Changes live in `distro/users` and `distro/login` (copy-in). No `replace_once` on libroot unless the uid-0 `get_user_home_path` skip can stay as-is (it must: launch_daemon and registrar).

## First administrator off uid 0 (plan)

History: done in build 10007. The plan and the test records below this point keep the paths of their time; since 9 Dec 2026 the administrator's home is `/boot/home/users/<name>`, not `/boot/home` ("Chosen home layout").

**Goal:** Tracker/Deskbar run as the administrator, not root. Home stays `/boot/home`. Mode `0700` on extra homes then applies to the account at the desktop.

**Not this step:** `StartSession`, second `app_server`, hiding Network/Screen/Time, renaming `user`, moving home to `/boot/home/users/user`.

### What stays uid 0

Kernel, `launch_daemon`, registrar, net_server, package_daemon, and Login **until** the desktop starts. `get_user_home_path` still short-circuits uid 0 to `kUserDirectory` so those daemons do not call `getpwuid_r`.

### Identity after migration

| | Now | After this step |
|---|---|---|
| Login name | `user` | `user` |
| Role | administrator | administrator (`admin` / `wheel`) |
| Home | `/boot/home` | `/boot/home` (do not move) |
| uid | 0 | first **unused** uid ≥ 1000 (not `sshd`’s 1000, not an existing account) |
| gid | 0 | real group (`users` plus `admin`) |

On a disk that already has a standard user at 1001, `user` becomes e.g. 1002. Collision is worse than a gap in the number space.

Do not `chown` `/boot/home/users/<other>`.

### Both halves

**A. `passwd` + `chown` of `/boot/home` (except other accounts’s folders).** Alone this does nothing: Tracker stays euid 0.

**B. Desktop jobs run as `user`’s new uid** after a valid password, around `Target("desktop")`. Login may stay uid 0 so Log out and Sign in still work.

Sign in as a standard user (build 10008) starts Tracker as that account, not as `user`. Isolation test: `user` cannot `ls` the standard user’s folder, and that account cannot `ls /boot/home/Desktop`.

### Users & Accounts

Add/Delete/Disable currently spawn `useradd` only if `geteuid()==0`. After the drop that fails. Use registrar / `user_group` (shadow already does) or a small helper that only `admin` may call. Preflet: member of `admin`, not euid 0. Last-admin check stays. The old “uid 0 cannot be deleted” rule becomes “last administrator cannot be deleted”.

### Fresh image vs existing disk

1. Jam image: `user` is already uid ≥ 1000 in image `passwd`.
2. Existing disk: once, if `user` is still uid 0, pick a free uid, update `passwd`/`group`, `chown`, stop. Unknown layout: refuse. If uid is already ≥ 1000, do nothing.

### Tests (call it isolation only if 1–2 pass on VBox)

1. Sign in as `user`: `id` is not uid 0; `$HOME` is `/boot/home`.
2. If a standard user exists: `ls /boot/home/users/<name>` as that session is permission denied; `su <name>` can list that home; `su <name> -c 'ls /boot/home/Desktop'` is denied.
3. Sign in as the standard user (build 10008): `id` is that name and `$HOME` is `/boot/home/users/<name>`. See “Testing a second account”.
4. Administrator can still add a standard user (helper).
5. Log out, Sign in again. launch_daemon still running.
6. Fresh image and a disk that still had uid 0 `user`.

## Overlay inventory

Made in October 2026, with 18 scripts. There are 69 `apply-*.py` scripts now; most only copy files from `distro/`. This table is not kept up to date.

`scripts/apply-*.py` plus `scripts/apply-overlay.sh`. Python here is a **checkout installer**, not the OS feature.

| Script | Purpose | Native home | Keep as tool? |
|---|---|---|---|
| `apply-branding.py` | Deskbar leaf, unofficial branding | `distro/artwork` + branding patches | Yes, until `haiku/` is in this git tree |
| `apply-darkmode.py` | Appearance / system colors | stay in appearance until absorbed | Yes |
| `apply-ui-bugs.py` | UI kit bugs | absorb per fix | Yes |
| `apply-kernel-bugs.py` | e.g. TSC #20400 | kernel source | Yes |
| `apply-deskbar-bugs.py` | Deskbar | Deskbar source | Yes |
| `apply-tracker-desktop.py` | Tracker desktop | Tracker source | Yes |
| `apply-ui-shell.py` | lists, alerts, scroll | Interface Kit | Yes |
| `apply-high-bugs.py` | high-priority tickets | per ticket | Yes |
| `apply-qemu-drivers.py` | virtio on AMD64 | drivers | Yes |
| `apply-desktop-enh.py` | desktop polish | mixed | Yes |
| `apply-zeroconf.py` | mDNS / #1042 | `distro/zeroconf` | Yes (copy-in) |
| `apply-airplay.py` | AirPlay 1 | `distro/airplay` | Yes (copy-in) |
| `apply-cast.py` | "Play on" a TV | `distro/cast` | Yes (copy-in) |
| `apply-wifi.py` | Wi-Fi autoconfig and launch hooks | Haiku `AutoconfigLooper.cpp`, launch data | Yes |
| `apply-vboxclip.py` | COM1 clipboard | `distro/vboxclip` | Yes (copy-in) |
| `apply-ipv6.py` | SLAAC/DAD/DHCPv6 + kernel IPv6 | `distro/network` + kernel patches | Yes; kernel hunks are the riskiest to absorb |
| `apply-users.py` | Users & Accounts preflet | `distro/users` | Yes (copy-in) |
| `apply-login.py` | Login app + launch `run { login }` + Deskbar Log out; Installer must not reopen FirstBootPrompt on Log out | `distro/login` | Yes (copy-in) |
| `apply-about.py` | About version, What’s new | `distro/WHATSNEW` | Yes |

Jam/image/tracker scripts (`jam-r5-raw.sh`, `r5-version.sh`, `tracker-report.py`, QEMU/VBox runners) stay. They are not OS patches.

Do not remove an overlay until the native copy is jammed, booted, and compared.

Longer term: vendor or submodule the Haiku tree under `haiku/` in `origin` so copy-in is a no-op. That is a separate git migration, not this build.

## Version and What’s new (audit)

| Role | Source |
|---|---|
| Marketing version | `distro/VERSION` |
| Build number | `distro/BUILD` |
| Jam revision | `r5-<BUILD>-<VERSION>` via `scripts/r5-version.sh --revision` → `UserBuildConfig` `HAIKU_REVISION` |
| About / generated header | `headers/private/system/r5_os_version.h` (`R5_OS_VERSION`, `R5_OS_BUILD`) written by `apply-overlay.sh` / `jam-r5-raw.sh` |
| What’s new text | `distro/WHATSNEW` copied to About `r5_whatsnew.txt` |
| Stale copy | `scripts/wsl-install-branding.sh` used to hardcode `10001` — must follow `r5-version.sh` |

Do not treat Haiku `hrev` as the product version.

## Implementation order

1. **Build 10002:** document the model; Users & Accounts lists `passwd`; What’s new rebuilds with the notes file.
2. **Build 10003:** add/disable/delete; new UIDs ≥ 1000 via `useradd`; group `admin`; UID 0 `user` kept; last-admin checks.
3. **Build 10004:** Login on the boot path; `target desktop` after password. Same session. Layout: centered person, password, power at the bottom.
4. **Build 10005:** Logout: Deskbar Log out, stop desktop launch jobs, then Sign in. Same session.
5. **Build 10006:** home modes. `/boot/home` is `0711`; private names under it are `0700`/`0600`; `/boot/home/users/<name>` is `0700`. Uid 0 `user` still reads everything. Same desktop session.
6. **Settings audit:** desktop prefs plus bundled apps. MidiPlayer, Joysticks, and PoorMan use `find_directory` via native copies in `distro/user-paths` (apply copies files). Preflet split accepted 2026-10-29: personal vs machine (Network/Screen/Time).
7. **First administrator off uid 0** (build 10007). Runtime `passwd` + `chown`; Tracker/Deskbar via `/system/apps/r5-desktop` (`load_image`, then the helper exits). Not launch wraps. Not `StartSession`.
8. **Session follows Sign in** (build 10008). The password that worked is the desktop uid and home. Not `BLaunchRoster::StartSession`. One screen.
9. Lock screen ([#64](https://github.com/r5-operating-system/r5os/issues/64), build 10013): leaf menu. Same session, no `StartSession`. Unlock is that account's password. Log out on the lock screen returns to Sign in. VBox 2026-10-30 09:45 Europe/Amsterdam: title tab confirmed. A keyboard shortcut is [#72](https://github.com/r5-operating-system/r5os/issues/72). Then guest/Public ([#65](https://github.com/r5-operating-system/r5os/issues/65)). Tracker: [#63](https://github.com/r5-operating-system/r5os/issues/63).
10. Absorb leftover kernel/UI string overlays into native source ([#70](https://github.com/r5-operating-system/r5os/issues/70)); do not add new ones.

## Tests for this step

VBox 2026-10-29, Europe/Amsterdam (bridged, first-boot VDI, build 10003):

1. Open Users & Accounts — listed `user` uid 0 `/boot/home` administrator (R5OS). `sshd` was not listed.
2. Add a standard user — `nicky` uid 1001, home `/boot/home/users/nicky`. Also added `nicky2`/`nicky3` uid 1002/1003 as administrators. Tracker showed those three folders.
3. Disable a non-admin — not captured in the screenshots.
4. Delete a non-admin — after delete, the list was `user` and `nicky3` only.
5. Original `user` (UID 0) refuse delete/disable — Disable and Delete stay inactive unless a removable account is selected; `user` was not removed.

Add-account label alignment is later polish. The preflet icon is the Haiku Login/Tracker people vector.

## Tests for sign-in (build 10004)

1. Boot to the sign-in screen (no Tracker/Deskbar yet). One account: `user` / R5OS.
2. Empty password + Sign in starts the desktop.
3. Wrong password stays on the sign-in screen with an error.
4. Restart and Shut down at the bottom still work.
5. Extra accounts from Users & Accounts appear in the list; signing in as them still opens the same `user` session until isolation exists.

VBox 2026-10-29 Europe/Amsterdam (live Try): one account showed `user`; with `nicky` the list showed both. Restart worked. Empty password signed in.

## Tests for log out (build 10005)

1. Sign in, then Deskbar leaf **Log out** → confirm → Sign in is back (no Tracker/Deskbar).
2. Sign in again reaches the desktop.
3. An open app (StyledEdit or Terminal) is gone after log out.
4. Restart / Shut down on Sign in still work.

VBox 2026-10-29 14:01 Europe/Amsterdam: Log out returned to Sign in; Login is not in the Deskbar list. StyledEdit/Terminal leftover was not rechecked on this pass.

## Tests for home modes (build 10006)

After Sign in, in Terminal:

1. `ls -ld /boot/home /boot/home/Desktop /boot/home/users` — `drwx--x--x`, `drwx------`, `drwxr-xr-x`.
2. Add `nicky`, then `su nicky -c 'ls /boot/home/Desktop'` — permission denied.
3. `su nicky -c 'ls /boot/home/users/nicky'` — that home is readable by `nicky`.
4. As `user` (uid 0), `ls /boot/home/users/nicky` still works.

VBox 2026-10-29 14:30 Europe/Amsterdam: 1–4 confirmed (`nicky`; uid 0 `user` still listed that home).

## Tests for administrator off uid 0 (build 10007)

Call it isolation only if `ls` of another home is denied.

1. Sign in as `user`: `id` is not uid 0; `$HOME` is `/boot/home`. VBox 17:14: `uid=1001(user)`.
2. If a standard user exists: `ls /boot/home/users/<name>` is permission denied. VBox: `ls /boot/home/users/nick` denied. `su <name>` listing that home and `su <name> -c 'ls /boot/home/Desktop'` denied were not captured.
3. Sign in as the standard user (build 10008): `id` is that name and `$HOME` is `/boot/home/users/<name>`. See “Testing a second account”.
4. Administrator can still add a standard user (Users talks to Login).
5. Log out, Sign in again. VBox 18:14: Log out and Restart worked. `launch_daemon root` was still present until autologin was removed from the image.
6. Fresh image (migrate from uid 0) and a disk that already had a standard user (new uid must not collide).

## Testing a second account

Sign in as that account (build 10008). Tracker runs as its uid. Not a second app_server.

1. Preferences → Users & Accounts (as `user`): add `nick` (standard) if missing. Home must be `/boot/home/users/nick`.
2. Deskbar → Log out → Sign in, choose `nick`, password, Sign in.
3. Terminal:

```
id
echo $HOME
ls
ls /boot/home/Desktop
```

`id` is `nick`, not `user`. `$HOME` is `/boot/home/users/nick`. `ls` shows that home (Desktop, Documents, …). `ls /boot/home/Desktop` is permission denied.

4. Log out, Sign in as `user`. Terminal `id` is `user` and `$HOME` is `/boot/home`. `ls /boot/home/users/nick` is permission denied.

VBox 2026-10-29 20:16 Europe/Amsterdam (guest 7:16 PM, UTC), account `nicky`: `$HOME` was `/boot/home/users/nicky`, no profile error, `ls /boot/home/Desktop` permission denied, desktop icons Home, Quick Tour, User Guide, and Trash. Tracker window title `nicky`. At 20:17, Sign in as `user`: `uid=1001(user)` and `ls /boot/home/users/nicky` permission denied.

One desktop is shown at a time ("Fast user switching"). Preferences are not filtered. Trash is `$h/trash` for the signed-in account (the image’s `/boot/trash` moves to `/boot/home/trash` once). `autologin` starts the launch_daemon of `root`, which starts Login. Shell `HOME` comes from `finddir B_USER_DIRECTORY`, not a hardcoded `/boot/home`. Each account has `~/config/settings/mime_db_changes`, with only what was changed on that account about a file type; everything else is read from the system each time (`docs/design/MIME-OWN-CHANGES.md`, 23 Dec 2026). Until then an account had whole copies of types in `~/config/settings/mime_db`; the first sign-in takes the changes out of those (`distro/users/MimeDatabaseConversion.cpp`) and leaves that folder as it is, for an older R5. Ordinary folders use the yellow directory icon. The leaf menu’s Applications, Demos, Desktop applets, and Preferences are merged folders (`application/x-vnd.haiku-virtual-directory`); that type uses the same yellow icon. VBox 20:47 Europe/Amsterdam: `nicky` was yellow and had `mime_db`; `user` was still blue. VBox 21:16 Europe/Amsterdam (guest 8:16 PM, UTC), fresh disk: those four leaf-menu folders were yellow for the first account (`user`).

Earlier check, still as `user`:

```
echo $HOME
id
su nicky -c 'echo HOME=$HOME; id; ls /boot/home/users/nicky'
su nicky -c 'ls /boot/home/Desktop'
```

That `su` check is older than Sign in as `nick`. `$HOME` as `user` is `/boot/home`. As `nicky` it is `/boot/home/users/nicky`. Listing `/boot/home/Desktop` as `nicky` should be permission denied. After build 10007, `user` is not uid 0; `ls /boot/home/users/nick` as `user` is permission denied (VBox).

Do not run MidiPlayer/Joysticks via `su nicky` and expect a separate GUI: `app_server` is still the first session.

Joysticks is on the image (Deskbar → Preferences → Joysticks). Without a stick the window should still open. After that:

```
ls -ld /boot/home/config/settings/joysticks
```

VBox 2026-10-29 15:26 Europe/Amsterdam: steps 4 confirmed (`nicky` uid 1001, own home listed, Desktop of `user` permission denied). Joysticks appeared in Preferences.

## Settings audit (Appearance, Deskbar, Tracker, background)

Haiku `find_directory(B_USER_* )` resolves `$h` via `get_user_home_path`:

- **uid ≠ 0:** `getpwuid_r` → `pw_dir` (e.g. `/boot/home/users/nicky/config/settings`).
- **uid 0:** always root's own home, `/boot/system/var/root` (since 9 Dec 2026; `kUserDirectory`, `/boot/home`, before). Launch_daemon/registrar must not call `getpwuid_r`.

Checked in the jammed AMD64 tree (2026-10-29):

| Surface | Path API | Hardcoded `/boot/home`? |
|---|---|---|
| Appearance | `B_USER_SETTINGS_DIRECTORY` | no |
| Backgrounds | `B_USER_SETTINGS_DIRECTORY`, `B_DESKTOP_DIRECTORY` | no |
| Deskbar | `B_USER_SETTINGS_DIRECTORY`, `B_USER_DESKBAR_DIRECTORY` | no |
| Tracker | `B_USER_SETTINGS_DIRECTORY`, `B_USER_DIRECTORY` (cwd) | comments/examples only |
| app_server colours/fonts | `DesktopSettings` / `DecorManager` `B_USER_SETTINGS_DIRECTORY` | unused `#define DECORATORS_DIR` still hardcodes a home add-on path |
| R5 AirPlay log | now `B_USER_LOG_DIRECTORY` | was `/boot/home/airplay_deskbar.log` |
| Joysticks preflet | `B_USER_SETTINGS_DIRECTORY` / `joysticks` | native copy `distro/user-paths` |
| Users / HomeLock | first-home layout | `/boot/home` on purpose (parent of `users/`) |
| Extra-home create | `passwd` home + `config/settings` | layout only, not the live session |

Appearance follows the signed-in uid (build 10008): every account writes `/boot/home/users/<name>/config/settings` (before 9 Dec 2026 `user` wrote `/boot/home/config/settings`). After build 10007 the administrator’s uid is not 0. Jam AMD64 2026-10-29 14:42 Europe/Amsterdam compiled the AirPlay log change (`jam_exit=0`). A second desktop’s own Appearance file is not VBox-confirmed yet.

### Bundled applications

First audit pass was desktop prefs only. 2026-10-29 14:47 Europe/Amsterdam: `src/apps` and `src/preferences` in the jammed AMD64 tree, plus R5 `distro/` apps.

Most image apps already call `find_directory` for settings or folders (Mail, Terminal, Screenshot, ShowImage, Clock, DeskCalc, HaikuDepot, People, ProcessController, Workspaces, …). Same uid-0 limit as the desktop prefs.

Hardcoded `/boot/home` in app code, grouped:

| App | What | Role |
|---|---|---|
| CodyCam, Icon-O-Matic, TextSearch, MediaConverter | `find_directory(B_USER_DIRECTORY)` then `/boot/home` | fallback / default folder, not the settings file |
| WebPositive | image `webpositive.hpkg` | not this tree; defaults still hardcoded in that package |
| MidiPlayer | `B_USER_SETTINGS_DIRECTORY` / `MidiPlayerSettings` | `distro/user-paths` |
| PoorMan | `B_USER_DIRECTORY` / `public_html` | `distro/user-paths` |
| Joysticks | `B_USER_SETTINGS_DIRECTORY` / `joysticks` | `distro/user-paths` |
| PackageInstaller | `/boot/home/config` rewrite | BeOS path migration |
| MediaPlayer, Tracker `PROFILE` | Desktop dump paths | debug leftovers |
| Login, Users, HomeLock | `/boot/home` and `users/` | layout on purpose |
| AirPlay log | `B_USER_LOG_DIRECTORY` | R5 overlay, already switched |

Not in this git: **Pe** and **Vision** (optional image packages). Demos without settings (GLTeapot, Mandelbrot, …) have no home path.

Native copies in `distro/user-paths` (MidiPlayer, Joysticks, PoorMan). Apply only copies files. No string patch. PackageInstaller BeOS rewrite and MediaPlayer/Tracker debug dumps stay. WebPositive stays the haikuports package.

### Preference apps (accepted 2026-10-29)

Since 10 Dec 2026 most of these programs only open their page in Settings (`docs/design/SETTINGS-LAUNCHERS.md`). Which values belong to a person and which to the computer still holds. The lock is the one at the bottom left of Settings, and it stays open until Settings quits, the screen is locked, or the person switches or logs out (`docs/SETTINGS.md`), not for 5 minutes.

Deskbar shows the same Preferences list to everyone (build 10009). Nothing is hidden. A second user gets their own `~/config/settings` when they sign in (build 10008). Personal preflets write that account's settings. Network, Screen, Time, and Users & Accounts stay in the list and are locked for a standard account.

**Personal (already `B_USER_*`).** A normal account should keep their own:

| Preflet | In Deskbar Preferences | Notes |
|---|---|---|
| Appearance | yes | colours, fonts, antialiasing |
| Backgrounds | yes | desktop picture |
| Deskbar | yes | settings live in the Deskbar app |
| Tracker | yes | settings live in Tracker |
| Keymap | yes | |
| Input | yes | mouse, touchpad, keyboard repeat |
| ScreenSaver | yes | which saver + delay |
| Shortcuts | yes | |
| Sounds | yes | |
| Notifications | yes | |
| E-mail | yes | accounts in `~/config/settings` |
| Media | yes | The USB layout, Latency and Virtual surround menus are machine settings: the drivers read them in the kernel and the mixer in media_addon_server (system service), both from `/boot/system/settings/kernel/drivers`, which only root writes. For a standard account those three menus are gray behind a lock next to them; after an administrator password, Login writes them (`r5_admin_set_driver_setting()`, only those keys and values). The other Media settings stay personal. |
| Locale | yes | Locale Kit catalogs, not this preflet’s own `find_directory` |
| FileTypes | yes | user overrides; system types stay in the system |
| Joysticks | yes (on the image) | `find_directory`; keep personal |
| DataTranslations | power user | window/settings file is user; add-ons mixed |
| Bluetooth | if hardware | settings file is user; the radio is the machine |

**Machine-wide. Do not make these per-user.** Visible in Preferences. Build 10009: a standard account can look, and unlocks changes with an administrator name and password for 5 minutes. The lock sits at the bottom right. While it is locked, the controls in that window are disabled; the lists still scroll. Login checks the password and performs the privileged part. The preference app stays the signed-in uid. An administrator opens them unlocked. Log out drops the grant. Since 2 Dec 2026 (the administrator prompt) the lock asks Sign in instead: Login shows the question on its own desktop over a dimmed picture of the screen, an administrator answers Yes or No, a standard account picks an administrator and types that password. An administrator also starts locked. A Yes is a grant for that program until it quits (also ended by lock, switch user, log out and relock). Group `admin` alone no longer changes the machine: package_daemon, sudo_server's installer step, bluetooth_server's switch, the power service, print_server and Login's own changes use `r5_admin_sender_elevated()` (uid 0 or a grant). Since 2 Dec 2026 (#4786), the machine settings folders (`network`, `printers`, `virtual_memory`, `Repositories_settings`, `package-repositories`) stay root-owned (`0755`/`0644`) even while a grant is open; only the elevated team writes them through Login (`kMsgAdminWriteMachineFile` / `kMsgAdminSetDriverSetting`), `print_server`, or `package_daemon`. While the administrator prompt is open, `input_server` guards the pointer (`IS_R5_SET_POINTER_GUARD`) and refuses `IS_SET_MOUSE_POSITION` and screen-bounds warps; real hardware input still moves it. Login and `keystore_server`'s `AppAccessRequestWindow` share `r5_admin_new_input_filter()` in `libr5admin.so`, and Login and `sudo_server` share `r5_admin_verify_password()` (with the same 1-second wrong-password delay). For recovery (#4778), Users & Accounts suggests adding a second administrator when only one exists, and Safe mode offers "Forgot password…" on Sign in to reset an administrator's password while moving their old key store aside as `.old` (`root` stays locked).

| Preflet | Visible today | Why stay shared | Path today |
|---|---|---|---|
| Network | yes | interfaces, DHCP, IPv6 — `net_server` | not `find_directory` in the preflet |
| Screen | yes | resolution / workspace of the display | window frame in `B_USER_SETTINGS`; mode is app_server |
| Time | yes | clock and timezone for the machine | also writes some `B_USER_SETTINGS` (NTP UI) |
| Printers | yes | queues on this host | build 10012: `B_USER_PRINTERS_DIRECTORY` is `/boot/system/settings/printers` for every account. Window position stays personal |
| Repositories | yes | pkgman sources | build 10012: list file and `package-repositories` are under `B_SYSTEM_SETTINGS`. Lock on the window |
| VirtualMemory | power user | swap is the machine | build 10012: `virtual_memory` is `/boot/system/settings/kernel/drivers/virtual_memory`. The old user file is not read (#5165). Window position stays personal |

**Admin only:**

| Preflet | Visible today | Decision |
|---|---|---|
| Users & Accounts | a page of Settings | own card until the lock is open; Add, Disable, and Delete need the lock |

**Not this pass:** one combined Preferences window; rebuild `webpositive.hpkg`. Printers, Repositories, and VirtualMemory are locked and machine-wide as of build 10012.

VBox 2026-10-29 22:04 Europe/Amsterdam (guest 9:04 PM, UTC): as `nick` (uid 1002), Network stayed locked with the gray buttons at the bottom right. Users unlocked for a few minutes in the same session. The grant is per preference window. Screen and Time at 22:06: Locked, Revert/Apply gray.

CodyCam / Icon-O-Matic / TextSearch / MediaConverter only fall back to `/boot/home` after `find_directory`. Leave them.

**Own folders and group (9 Dec 2026, #5084, #5085).** `~/config` was the home's packagefs mount until 9 Dec 2026, so Login's walk that gave the first administrator `/boot/home` did not reach its shine-through folders; since the home layout it is a plain folder in `/boot/home/users/<name>`. `r5-desktop` gives the session user `config/settings`, `config/cache`, and, since 9 Dec 2026, every folder under `config/non-packaged` and `config/var` that root still owns (mode kept, no links, no other volume, at most 8 deep), at every sign-in. BFS, ext2 and btrfs give a new file the effective group of the program that makes it (the Linux rule); only a folder with the set-group-ID bit hands its group on. Before, a file took its folder's group, so a file in `/tmp` was group root.
