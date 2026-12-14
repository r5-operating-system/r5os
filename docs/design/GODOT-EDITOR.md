<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->

# The Godot editor on R5 Operating System

Design only, 14 Dec 2026. No code, no build. It works out step G8 of `docs/design/GODOT.md` ("The editor") and the steps G9 and G10 that hang off it: what the Godot editor (`target=editor`) needs beyond the game template that G0-G2 built, what R5 and Haiku already have for it, what is missing, and the steps to get there. The owner's four choices of 14 Dec 2026 are at the end.

Sources. "GR:" is the fork `r5-operating-system/godot-r5`, branch `r5-4.8`, commit `98ebb13` (the G2 head; the pin in `distro/godot/godot-r5.ref` was `6ec13d0` when this was written and moves to the G2 commits with PR #5503). Paths under `platform/` other than `platform/r5`, and under `editor/`, `main/`, `core/`, `servers/`, `scene/`, `modules/` are Godot 4.8-stable code, unchanged in the fork. "HK:" is the Haiku tree in this repository (`haiku/`). Repository paths without a prefix are in this repository. Where something was not checked it says **not checked**.

## What the R5 platform has now (after G2)

Read in GR: `platform/r5/README.md` and the sources next to it.

- `OS_R5` on Godot's Unix layer: files, folders (`DirAccessR5`), threads, sockets, processes (`fork()` and `execvp()` in `drivers/unix/os_unix.cpp` lines 915-958), `dlopen`, the person's folders, memory, entropy, the CA bundle, the embedded `.pck` in an ELF section (GR: `os_r5.cpp` line 105).
- `DisplayServerR5`: **one** `BWindow` with one `BView`, drawn with Vulkan through `VK_RFIVE_view_surface`; keyboard, mouse, cursors, clipboard text, input methods; screens from `BScreen`. `has_feature()` answers yes only for mouse, mouse warp, clipboard, cursor shapes, custom cursors and IME (GR: `display_server_r5.cpp` lines 33-55). No `FEATURE_SUBWINDOWS`: Godot draws its sub-windows inside the one window, as on Android.
- Built with `vulkan=yes`, `opengl3=no`, `sdl=no`, `accesskit=no` (GR: `detect.py`, `get_flags()`), and `module_raycast_enabled=no` because Embree does not know Haiku (GR: `README.md`, "Build").
- The signature of a template without its own is `application/x-vnd.Godot-Game` (GR: `r5_window.cpp` line 38).
- Sound (G3) is being written in another session and is not part of this study.

## Inventory: what the editor needs → what R5 or Haiku has → what is missing

| Editor need | Where Godot asks for it | Existing R5 or Haiku class or call | Missing |
|---|---|---|---|
| Build `target=editor` | `SConstruct`; editor-only modules (`modules/*/config.py`: `lightmapper_rd`, `xatlas_unwrap`, `cvtt`, `betsy`; encoders in `astcenc`, `etcpak`, `basis_universal`; `editor/` folders in `fbx`, `gltf`) | GCC 13.3 cross compiler, `scripts/build-godot.sh` (G0) | A `GODOT_TARGET=editor` run of the script; whether every editor-only module compiles for Haiku is **not checked** (the template build needed a few small fixes, CHANGELOG G0) |
| One window with popups, menus and dialogs inside it | `main/main.cpp` line 4536: without `FEATURE_SUBWINDOWS` the root embeds every sub-window | `DisplayServerR5` as it is | Nothing for a first editor: this is how the Android editor works (`platform/android/display_server_android.cpp` lines 72-99 has no `FEATURE_SUBWINDOWS`). The editor's tooltip then says the platform "doesn't support multiple windows" (`editor/editor_node.cpp` line 5578) |
| Several native windows (floating docks, script editor in its own window, popups that leave the main window) | `FEATURE_SUBWINDOWS`, `create_sub_window()`, `show_window()`, `delete_sub_window()`, `window_set_transient()`, `window_set_exclusive()`, `window_set_popup_safe_rect()` (`servers/display/display_server.h` lines 377-413); `FEATURE_SELF_FITTING_WINDOWS` (`scene/main/window.cpp` lines 823, 875, 2310) | `BWindow` per Godot window; `B_NO_BORDER_WINDOW_LOOK` and `B_AVOID_FOCUS` for popups; `B_MODAL_SUBSET_WINDOW_FEEL` and `B_FLOATING_SUBSET_WINDOW_FEEL` with `AddToSubset()` for exclusive and transient windows (HK: `headers/os/interface/Window.h` lines 47-70, 233); one Vulkan surface per `BView` | A window list in `DisplayServerR5` (today one `WindowData main_window`, GR: `display_server_r5.h`); one surface per window. R5's WSI keeps its per-window state in the surface; its only globals are settings (`distro/mesa/wsi/wsi_common_haiku.cpp` lines 289-298). Two swapchains in one program were **not checked** by a test |
| Run the project from the editor | `OS::create_instance()` → `OS_Unix::create_process()`: `fork()`, `setsid()`, `execvp()` (`drivers/unix/os_unix.cpp` lines 915-958); stop with `OS_Unix::kill()`, `SIGKILL` (line 960) | POSIX `fork()`/`exec`/`kill()` in libroot; Haiku's own `load_image()` (HK: `headers/os/kernel/image.h` line 80) | Nothing known. `fork()` from a program with a running `BApplication` and many threads, followed at once by `exec`, is **not checked** on R5 |
| Debugger, remote scene tree, profiler | The game connects to the editor over TCP on localhost (`--remote-debug tcp://127.0.0.1:6007`) | Sockets, proven in G0 (a socket to localhost) | Nothing known |
| Game view (the running game inside the editor) | `FEATURE_WINDOW_EMBEDDING`, `embed_process()` (`editor/run/game_view_plugin.cpp` line 952, `editor/run/embedded_process.cpp` line 197). Only X11, Wayland (with its own embedding compositor, `platform/linuxbsd/wayland/wayland_embedder.cpp`) and Windows say yes; macOS has its own embedded display server (`platform/macos/display_server_macos_embedded.mm`) | Haiku cannot put another program's window inside a window of its own: there is no such call in `BWindow` or `BView` | Everything. Without it the editor says embedding is not supported and runs the game in its own window, as on Android (owner's choice 2) |
| Notice when the editor comes back to the front (rescan changed files, lower the frame rate when in the back) | `NOTIFICATION_APPLICATION_FOCUS_IN` / `_OUT` (`editor/editor_node.cpp` lines 1124-1139); X11 sends them (`platform/linuxbsd/x11/display_server_x11.cpp` line 5320) | `BWindow::WindowActivated()`, already queued as `WINDOW_EVENT_FOCUS_IN` / `_OUT` (GR: `display_server_r5.cpp` lines 803-812) | **Finding:** `DisplayServerR5` sends the window event but never the application notification. A game misses it too (a game that pauses when it loses focus). One fix in `process_events()`, in step E0, for games and editor alike |
| File system watcher | Godot has none: it scans on `NOTIFICATION_APPLICATION_FOCUS_IN` and with a timer while unfocused (`editor/editor_node.cpp` lines 1131, 1178-1181); no inotify, FSEvents or ReadDirectoryChanges anywhere in `editor/`, `core/`, `drivers/`, `platform/` (searched) | Node monitoring (`BPathMonitor`, HK: `headers/private/storage/PathMonitor.h` line 36) exists, but Godot would not use it | Nothing beyond the focus finding above |
| Open a web page, a file, a folder | `OS::shell_open()` (base returns `ERR_UNAVAILABLE`, `core/os/os.cpp` line 385); `OS::shell_show_in_file_manager()` opens the folder as a `file://` URL through `shell_open()` (lines 389-397) | `BUrl::OpenWithPreferredApplication()` (HK: `headers/os/support/Url.h` line 77) for URLs; `BRoster::Launch()` with an `entry_ref` for files and folders (a folder opens in Tracker), what Haiku's `open` command does (HK: `src/bin/open.cpp`) | `OS_R5::shell_open()` (not written; GR: `os_r5.h` has none) |
| Delete to the Trash | `OS::move_to_trash()` (base returns `FAILED`, `core/os/os.h` line 352); the editor then reports "Cannot remove" (`editor/file_system/dependency_editor.cpp` lines 831-834) | Haiku's `trash` command (HK: `src/bin/trash.cpp`, MIT): moves to `B_TRASH_DIRECTORY` of the volume and writes `_trk/original_path`, so Tracker can put it back | `OS_R5::move_to_trash()` that runs `trash` (as the Linux port follows the freedesktop rules itself, `platform/linuxbsd/os_linuxbsd.cpp` line 1044). No new R5 call: the command exists |
| File dialogs | The editor's own `EditorFileDialog`, drawn by Godot; native only when the setting `interface/editor/appearance/use_native_file_dialogs` is on (default off) or the editor is sandboxed (`editor/gui/editor_file_dialog.cpp` line 74, `editor/settings/editor_settings.cpp` line 529) | `BFilePanel` (HK: `headers/os/storage/FilePanel.h` line 41) | Nothing for the editor. `FEATURE_NATIVE_DIALOG_FILE` on `BFilePanel` is optional, also for games (`scene/gui/file_dialog.cpp` lines 88-99) |
| Drag files into the editor (from Tracker into the FileSystem dock) | `window_set_drop_files_callback()` (`servers/display/display_server.h` line 398) | A Tracker drag is `B_SIMPLE_DATA` with `refs` (HK: `headers/os/app/AppDefs.h` line 115) | **Finding:** `DisplayServerR5` stores the callback (GR: `display_server_r5.cpp` line 563) but nothing calls it; `GodotView::MessageReceived()` does not look for `refs`. Games miss it too. Godot has no call to drag out of the editor into another program (no such call in `display_server.h`) |
| Script editor: text, clipboard, input methods | `CodeEdit`, `TextEdit`; clipboard and IME calls | Done in G2 (clipboard `text/plain`, `B_INPUT_METHOD_EVENT`) | Clipboard images (`clipboard_get_image()`) and the primary selection (`FEATURE_CLIPBOARD_PRIMARY`, X11 only) are not there; neither is needed for the editor |
| Fonts | The editor embeds its fonts (`editor/themes/SCsub` lines 9-17: everything in `thirdparty/fonts`); for Chinese, Japanese and Korean it asks for a system "Noto Sans CJK" (`editor/themes/editor_fonts.cpp` lines 191-194) | `BFont` families; Haiku has no public call that gives a font's file (HK: `headers/os/interface/Font.h` has `LoadFont()` but no path getter) | `OS_R5::get_system_fonts()` and `get_system_font_path()`: the families from `get_font_family()`, the file by reading the font folders (`B_SYSTEM_FONTS_DIRECTORY`, `B_USER_FONTS_DIRECTORY`) with Godot's own FreeType. Without them CJK text in the editor falls back to the embedded DroidSans fallback font (`thirdparty/fonts`, COPYRIGHT line 277) |
| Light or dark, accent colour | `DisplayServer::is_dark_mode()`, `get_accent_color()`; the editor setting `interface/theme/follow_system_theme` (`editor/editor_node.cpp` line 1184) | `ui_color(B_PANEL_BACKGROUND_COLOR)` and `B_CONTROL_HIGHLIGHT_COLOR`, `B_COLORS_UPDATED`; R5 themes set those colours (`docs/design/THEMING.md`) | The two calls in `DisplayServerR5`. Small |
| HiDPI | `FEATURE_HIDPI`, `screen_get_scale()`; the editor also asks for it when it starts the game (`editor/run/editor_run.cpp` line 299) | `r5_window_scale()` and `r5_screen_scale()` are SCALING phase 2, not built yet (`docs/design/SCALING.md`, "Developer calls") | Waits for that phase. Until then the editor's own "Display Scale" setting works by hand |
| Colour picker eyedropper | `screen_get_pixel()`, `screen_get_image()` (`display_server.h` lines 352-354) | `BScreen::GetBitmap()`, `ReadBitmap()` (HK: `headers/os/interface/Screen.h` lines 47-50) | Optional; without it the picker works inside Godot's own window only |
| Window icon | `FEATURE_ICON`, `set_icon()` (`main/main.cpp` lines 4036, 4838, 4881) | Haiku shows a program's icon from its file (`BEOS:ICON`, HVIF), not per window | Nothing: say no to `FEATURE_ICON`; the icon comes from the package (E3, E4) |
| Export for R5 | `env.platform_exporters`: a platform with an `export/` folder (`SConstruct` lines 74-97, `editor/SCsub`); model `platform/linuxbsd/export/` (807 lines in `export_plugin.cpp`, with `fixup_embedded_pck()` at line 476) | The template reads an embedded `.pck` from an ELF section (GR: `os_r5.cpp` line 105); Haiku's `package` tool, also built for Linux in the Haiku tree (HK: `src/tools/package`), which `scripts/build-r5servo.sh` uses; `xres`, `setversion`, `mimeset` on R5 (HK: `src/bin`) | `platform/r5/export/` with its own hpkg writer: everything. See E3 and owner's choice 3 |
| Find R5 templates | `find_export_template()` looks only in the person's data folder, `export_templates/<version>` (`editor/export/editor_export_platform.cpp` lines 601-613) | The package can put them in `/boot/system/data/godot/` | The R5 exporter's own lookup tries the package's folder first (in `platform/r5/export`, no change to Godot's core) |
| Templates for other platforms | The template manager downloads Godot's official `.tpz` (4.8: 1,351,038,273 bytes, GitHub release asset) | HTTPS with mbedTLS and R5's CA bundle (G0) | Nothing known; the download itself is **not checked** on R5 |
| Open a project from Tracker | The project manager; `project.godot` files | A MIME type with a sniff rule and the editor's supported types (`BMimeType`); `mimeset` | A `text/x-godot-project` type and the editor as its preferred program, in the package (E4). The type name is a proposal, **not checked** against an existing one |
| GDExtension plug-ins | `OS_Unix::open_dynamic_library()` (`dlopen`, `drivers/unix/os_unix.cpp` line 1004); the `.gdextension` file picks a library by feature tag | `dlopen` in libroot; R5's tags `r5` and `haiku` (GR: `os_r5.cpp` line 102) | Linux `.so` files do not load on R5 (another C library). A plug-in needs an R5 build and an `r5.x86_64` line; nothing to do in the platform |
| Threads | Godot's `Thread` is `std::thread` (`core/os/thread.cpp` line 75); on Apple Godot sets 1 MiB, 2 MiB in debug builds, because 512 KiB "is insufficient" for SPIRV-Cross (`drivers/apple/thread_apple.cpp` lines 109-120) | Haiku's default thread stack is 256 KiB (HK: `headers/private/system/thread_defs.h` line 19); `pthread_attr_setstacksize()` | **Risk, also for games:** R5 threads start with a quarter of what Godot already calls too small on Apple. Fix in E0: R5 thread functions that set the stack size, as `thread_apple.cpp` does. Not seen in G1 or G2 (the 3D scene compiled its shaders), so it is a reading, not a crash we saw |
| Rendering | Forward+ and Mobile through `RenderingDevice`; the lightmapper and Betsy texture compression need `RenderingDevice` too (`modules/lightmapper_rd/config.py`, `modules/betsy/config.py`) | Vulkan everywhere (RADV, ANV after I3c, Lavapipe) | Compatibility (OpenGL) waits for G5. In QEMU the editor runs on Lavapipe; its speed there is **not measured** (risk 5 of `GODOT.md`) |
| Occlusion culling bake | `raycast` module (Embree) | — | Off on R5 (Embree does not know Haiku, GR: `README.md`). The editor cannot bake occluders until Embree learns Haiku (E5) |
| Accessibility, text to speech | AccessKit, speech-dispatcher | Not on Haiku or R5 | Off, as for games (`GODOT.md`) |
| C# (.NET) | `modules/mono`, off by default; the platform must list `mono` in `supported` (`modules/mono/config.py` lines 1-13); R5's `supported` is empty (GR: `detect.py`) | Only community .NET builds for Haiku (`GODOT.md`, inventory) | Out of scope (owner's choice 4) |

No new R5 library call is needed. Everything the editor asks the system for has a Haiku class, a POSIX call or a Haiku command (`trash`, `package`). If one of the helpers turns out to be needed by another program too (the Trash is the likely one), it moves into an R5 library by the LibR5 rule, as its own change.

## Findings that also hit games (fix in E0)

1. `NOTIFICATION_APPLICATION_FOCUS_IN` and `_OUT` are never sent (inventory, "Notice when the editor comes back").
2. Dropped files never reach Godot (inventory, "Drag files into the editor").
3. Threads start with Haiku's 256 KiB stack (inventory, "Threads").

Each is a small change in `platform/r5`. They belong in the fork's next pull request whichever step comes first.

## Architecture

The same shape as the games (`GODOT.md`, "Architecture"), with these additions:

```
editor (Godot's own UI, drawn by Godot)
  -> platform/r5
       OS_R5            + shell_open, move_to_trash, system fonts
       DisplayServerR5  + window list (E1), drop files, focus notifications
       export/          EditorExportPlatformR5 with its own hpkg writer (E3)
  -> the game runs as a second R5 program (fork + exec), talks to the editor over TCP
```

- **One program, many windows (E1, owner's choice 1).** Each Godot window is a `BWindow` with one `BView` and its own Vulkan surface, all owned by the one `BApplication` thread that G1 already starts. A popup (menu, tooltip, completion list) is a borderless window that does not take the focus; an exclusive dialog is a modal window in the editor's subset; a transient window floats over its parent. Those are Haiku's own window feels; no R5 code outside Godot.
- **The editor and the game are two programs.** The editor binary runs itself with the project's arguments. Both have the signature of the editor binary, so its app flags, if the package sets any, must allow several copies (not `B_SINGLE_LAUNCH` or `B_EXCLUSIVE_LAUNCH`). The game shows in its own window, as the Android editor does.

## Steps

Each step is one pull request in the fork plus, where needed, one here (script, test, docs, changelog). Estimates are AI sessions (writing) and QEMU rounds (the lead's builds and runs). Godot's editor build is larger than the template; its build time is **not measured** (G0 recorded none either).

| Step | What the user gets | Done when | Test | Sessions, rounds |
|---|---|---|---|---|
| **E0** Editor build, headless | An editor binary that imports and exports a project without a window | `scripts/build-godot.sh` with `GODOT_TARGET=editor` builds; size and build time recorded. In QEMU: `godot --headless --import` on a test project with a PNG, an SVG, a glTF and a WAV (there is no Vorbis encoder in the build tools to make an OGG) imports them (the `.godot/imported` files exist) and exits 0; `godot --headless --export-pack` writes a `.pck` that the G1 template runs. The three findings above are fixed and the G0-G2 tests still pass; a G2-style check shows `NOTIFICATION_APPLICATION_FOCUS_IN` after a focus change. Test: `distro/godot/BUILD.md`, "Step E0 test" | QEMU | 1 session, 2 rounds |
| **E1** Project manager and editor, with several windows | You can make a game on R5, with docks and the script editor in their own windows | `FEATURE_SUBWINDOWS` and the window list from the start (owner's choice 1): each Godot window its own `BWindow` and Vulkan surface; popups (menus, tooltips, completion) do not take the focus and close when clicked outside; a modal dialog blocks its parent only; a floating dock moves to another workspace and back; closing a floating window docks it again; `--single-window` still works. Project manager opens, makes a project, opens it; a script is typed, copied and pasted, saved; a file changed outside (by the guest script) is picked up when the editor comes to the front; Tracker drops a PNG into the FileSystem dock; "Open in File Manager" opens Tracker, a help link opens the web browser (`shell_open`); delete goes to the Trash; system fonts and light or dark. Screendumps and pixel checks of each window. Test of the first round: `distro/godot/BUILD.md`, "Step E1 test", which lists what it leaves for the next rounds | QEMU, driven through QMP like `scripts/godot-g2-drive.py` | 3-4 sessions, 5 rounds |
| **E2** Run the game from the editor | Press Play and the game runs, with the debugger | F5 starts the project as a second program in its own window; a breakpoint stops it and the editor shows the stack; the remote scene tree and the output log fill; Stop ends it (no program left in `ps`); run twice in a row. The Game view says embedding is not supported (owner's choice 2) | QEMU | 1 session, 2 rounds |
| **E3** R5 export preset | The editor, on any system, exports a game as an R5 package | `platform/r5/export`: template lookup (package folder first) and Godot's own hpkg writer (owner's choice 3, details below): the game's folder with the binary and its `.pck`, the signature, version and icon as file attributes, a Deskbar menu entry, the package info from the export preset. A package exported by the editor on Windows or Linux installs on R5 (`pkgman install`) and the game starts from the Deskbar; the same from the editor on R5; `package list` reads it without errors; "Run" on the local machine | QEMU (package from a Linux host build of the editor, and from the editor on R5) | 2-3 sessions, 3 rounds |
| **E4** Packages | Install the editor and the R5 templates from a package; `project.godot` opens in Godot | Two hpkgs (editor; R5 templates), each with Godot's `LICENSE.txt` and `COPYRIGHT.txt`; Deskbar menu entry with an icon; MIME type for `project.godot`; pin and notices in r5os. This is G10 of `GODOT.md` | QEMU install from the package | 1 session, 1 round |
| **E5** The rest | Smaller pieces | Native file dialog (`BFilePanel`) behind Godot's own setting; the colour picker's eyedropper on the whole screen; Embree for Haiku (occluder bake); clipboard images | QEMU | 1-2 sessions, 2 rounds |
| **E6** On the GPU | The editor on the AMD GPU | The editor with a 3D project on RADV: Forward+ viewport, Play, debugger; frame times next to Lavapipe | Hardware, on the same stick as G7 | 0 extra sessions, 1 boot shared with G7 |
| **Later** | | HiDPI after SCALING phase 2; ANV after I3c; Compatibility in the editor after G5; no Game view inside the editor (owner's choice 2); no C# (owner's choice 4) | | |

Total for E0-E5: about 10-13 sessions and 18 QEMU rounds; one hardware boot that goes with G7. E0 can start once G3 has merged (it probably touches the same `platform/r5` files as G3, such as `os_r5.cpp` and `SCsub`). E1 depends on E0, E2 on E1. E3 touches only `platform/r5/export/` and can run in parallel with E1 and E2 once E0 has merged.

What only hardware shows: the editor's speed on a real GPU, frame pacing with several windows (FIFO on a clock, risk 4 of `GODOT.md`), a real input method add-on in the script editor, a pen tablet. Everything else can be checked in QEMU.

## Exported games on R5 (E3 in more detail)

The Linux exporter is the model: it copies the template, writes the `.pck` beside it or into the ELF file and fixes the section (`platform/linuxbsd/export/export_plugin.cpp`, `fixup_embedded_pck()` line 476). The R5 template already finds an embedded `.pck` (GR: `os_r5.cpp` line 105).

What R5 adds over Linux:

- **Signature and version.** Without its own signature every game is `application/x-vnd.Godot-Game` (GR: `r5_window.cpp` line 38), so Deskbar groups all Godot games as one program. The exporter gives the game `BEOS:APP_SIG` (for example `application/x-vnd.godot-<project>`), `BEOS:APP_VERSION` and `BEOS:TYPE` as **file attributes inside the package**, not as resources in the binary: an hpkg carries file attributes (`B_HPKG_ATTRIBUTE_ID_FILE_ATTRIBUTE`, Haiku `docs/develop/packages/FileFormat.rst` lines 336-362), and `BAppFileInfo` reads attributes and resources both (`B_USE_BOTH_LOCATIONS`, HK: `src/kits/storage/AppFileInfo.cpp` line 79). So the ELF file and its embedded `.pck` stay untouched, and no resource writer is needed. The `.pck` may still go beside the binary.
- **Icon.** Haiku's program icons are HVIF vector icons (`BEOS:ICON`); Haiku's icon code has no PNG path (HK: `src/libs/icon/IconUtils.cpp`, no PNG in it). A Godot project's icon is an SVG or PNG. Turning that into HVIF is **not solved**: the first exporter uses a stock icon (Godot's logo is `CC-BY-4.0`, `GODOT.md`; an R5-drawn icon avoids the attribution); a converter is its own design step. The icon goes in as the `BEOS:ICON` file attribute, like the signature.
- **Package (owner's choice 3: Godot writes it).** The exporter writes the hpkg itself, so the editor on Windows, Linux, macOS and R5 gives the same package. The format is documented in Haiku's `docs/develop/packages/FileFormat.rst` (1062 lines): a header, a heap in chunks compressed with zlib (`B_HPKG_COMPRESSION_ZLIB`, lines 149-167; Godot already bundles zlib), the TOC of entries with their attributes, and the package attributes that `.PackageInfo` would give (name, version, architecture, summary, description, packager, vendor, copyrights, licences, `provides`, `requires`; example at lines 503-531). Haiku's own writer, `PackageWriterImpl` (HK: `src/kits/package/hpkg/`, MIT), is the reference to check against; R5's writer is new code in `platform/r5/export`, MIT, written from the document, with Haiku's code only read, not copied (if code is taken, it keeps Haiku's header and copyright). The test is that Haiku's own `package list` and `pkgman install` accept every package it writes. Layout inside the package: `apps/<Game>/<game>` and `<game>.pck`, `data/deskbar/menu/Applications/<Game>` as a link; `requires` names the R5 version that has the libraries the template links (`libbe`, `libr5storage`, `libr5game`, `libvulkan.so.1`). The template itself is in the package; nothing is installed beside it.

## Licences

Godot and its bundled code: as in `GODOT.md`, "Licence report". The editor build adds these bundled parts that a template does not build (editor-only by `modules/*/config.py` and `SCsub`, licence names from `COPYRIGHT.txt` in GR):

| Part | Used for | COPYRIGHT.txt | SPDX |
|---|---|---|---|
| xatlas (`thirdparty/xatlas`) | UV unwrap for lightmaps | Expat, line 676 | `MIT` |
| Convection Texture Tools (`thirdparty/cvtt`) | BC6H texture compression | Expat, line 236 | `MIT` |
| ufbx (`thirdparty/ufbx`), editor import part | FBX import | Expat, line 617 | `MIT` |
| astcenc encoder (`thirdparty/astcenc`) | ASTC compression (templates build only the decoder, `modules/astcenc/SCsub` line 47) | Apache-2.0, line 211 | `Apache-2.0` |
| etcpak compressor (`thirdparty/etcpak`) | ETC2 compression (`modules/etcpak/SCsub` line 34) | BSD-3-clause, line 272 | `BSD-3-Clause` |
| Basis Universal encoder (`thirdparty/basis_universal`) | Basis compression | Apache-2.0, line 216 | `Apache-2.0` |
| tinyexr (`thirdparty/tinyexr`) | EXR import (also in templates; the encoder dependency comes from Basis, `modules/basis_universal/config.py` line 3) | BSD-3-clause, line 611 | `BSD-3-Clause` |
| Editor fonts (`thirdparty/fonts`: Inter, JetBrains Mono, Noto Sans, Open Sans, Vazirmatn; DroidSans fallback) | The editor's text (a template embeds only Open Sans SemiBold, `scene/theme/SCsub` line 14) | OFL-1.1 lines 282-302; DroidSans Apache-2.0 line 277 | `OFL-1.1`, `Apache-2.0` |
| ICU data, static (`thirdparty/icu4c`) | Built into the editor (`ICU_STATIC_DATA`, `modules/text_server_adv/SCsub` lines 478-515); a template does not embed it | "Unicode" | `Unicode-3.0` (as in `GODOT.md`) |
| Editor translations (`editor/translations`) | Editor UI languages | Part of Godot; their licence entry was **not checked** | **not checked** |
| Embree (`thirdparty/embree`) | Only if E6 turns `raycast` on | Apache-2.0, line 262 | `Apache-2.0` |

No GPL or LGPL part is added (the GPL and LGPL texts in Godot's tree are listed in `GODOT.md`; none of them is editor-only). Apache-2.0 parts need their NOTICE texts passed on, as in `GODOT.md`. OFL-1.1 fonts may be embedded; the licence text ships with `COPYRIGHT.txt`. R5's own export plug-in and platform code: `MIT`, R5 Operating System Contributors.

## Sizes

The official Godot 4.8 editor for Linux x86_64 is a 66,987,858-byte zip (GitHub release asset `Godot_v4.8-stable_linux.x86_64.zip`); the unpacked size and the R5 build's size are **not measured** (E0 records them). The .NET editor zip is 97,603,374 bytes. Memory use of the editor on R5 is **not measured**.

## Risks

1. **Lavapipe speed.** The editor redraws on every input; on Lavapipe in QEMU that may be slow. If so, E1-E3 run with the editor's low-processor mode (its default) and the screenshots wait for each redraw. Compatibility (G5) is the other way out.
2. **`fork()` from a busy program.** Godot forks the editor, with all its threads, to run the game. On Haiku the child has only the calling thread and executes `execvp()` at once; that should be fine, but it is **not checked**. If it is not, `OS_R5::create_process()` uses `load_image()` instead.
3. **Popups and focus.** Haiku gives the focus to the window under a click; Godot expects a popup not to take it and to close when another window gets it. `B_AVOID_FOCUS` covers the first half; the second needs care. With choice 1 this is in E1, the first step with a window, so E1 has the most rounds.
6. **Our own hpkg writer.** A package Haiku's package kit rejects, or reads differently, would only show on install. E3's test runs Haiku's own `package list` and `pkgman install` on every exported package; a Haiku change of the format (a new version field) is a Godot-side update.
4. **Editor-only modules on Haiku.** They have not been compiled for Haiku; G0 needed a few fixes for the template.
5. **Godot updates.** Each 4.x moves the editor too; every update reruns the E-step tests (risk 2 of `GODOT.md`).

## Owner's choices (14 Dec 2026)

1. **Windows:** several native windows from the start (E1), not one window first. The editor's `--single-window` stays as Godot has it.
2. **Game view:** the game runs in its own window; the Game view says embedding is not supported, as on Android. No app_server work for it.
3. **Export:** Godot writes the hpkg itself (E3), so an editor on Windows or Linux exports R5 packages too.
4. **C#:** out of scope; GDScript and GDExtension only.
