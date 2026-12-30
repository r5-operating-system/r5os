<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->

# Godot 4 on R5 Operating System

Design, 14 Dec 2026. **Built since:** the engine, the export templates and the editor, which is in Appsolutely (build 10123; `distro/godot`). The goal: the Godot 4 editor, and games made with it, run on R5.

Every claim names its source. "G:" means the Godot source at tag `4.8-stable` (`https://github.com/godotengine/godot/blob/4.8-stable/<path>`). "OLD:" means `https://github.com/godotengine/godot-platform-haiku/blob/master/<file>`. "HK:" means the Haiku headers at `https://github.com/haiku/haiku/blob/master/headers/<path>`. Repository paths without a prefix are in this repository.

## Inventory (what Godot needs → what R5 or Haiku has → what is missing)

Godot 4 splits a platform into an `OS` class (files, threads, processes, paths) and a `DisplayServer` class (windows, input, cursor, clipboard, IME, screens, dialogs) (G: `servers/display/display_server.h`, 675 lines; G: `platform/linuxbsd/os_linuxbsd.h`). Rendering goes through a `RenderingContextDriver` per graphics API (G: `drivers/vulkan/rendering_context_driver_vulkan.h`).

| Piece Godot needs | Existing R5 or Haiku class or call | Missing |
|---|---|---|
| POSIX base: files, folders, threads, sockets, `dlopen`, processes, syslog | Godot's own `drivers/unix` (`os_unix`, `thread_posix`, `file_access_unix`, `dir_access_unix`, `net_socket_unix`, `ip_unix`, `syslog_logger`; G: `drivers/unix/`). Haiku is POSIX; the old port derived `OS_Haiku` from `OS_Unix` (OLD: `os_haiku.h`) | Nothing known; checked by building in step G0 |
| Window | `BWindow` + a `BView` that fills it (HK: `os/interface/Window.h`). Not `BDirectWindow`: on R5 composing pauses while a program has direct screen access (`docs/GPU-ARCHITECTURE.md` line 262). The old port used `BDirectWindow` (OLD: `haiku_direct_window.cpp` line 39) | The Godot 4 `DisplayServer` subclass itself (new code) |
| Vulkan to a window | `VK_RFIVE_view_surface`: `vkCreateViewSurfaceRFIVE` with a `BView*` (`distro/vulkan/include/vulkan/vulkan_r5.h` lines 35-55; Khronos extension 732, author ID `RFIVE`). Implemented in R5's WSI (`distro/mesa/wsi/wsi_common_haiku.cpp`, `wsi_CreateViewSurfaceRFIVE` line 1452) | A `RenderingContextDriverVulkanR5` of about 60 lines, like Wayland's (G: `platform/linuxbsd/wayland/rendering_context_driver_vulkan_wayland.cpp`, 66 lines). Godot's bundled Vulkan headers (version 335, G: `thirdparty/vulkan/include/vulkan/vulkan_core.h` line 69) have no `RFIVE`, so the platform includes `vulkan_r5.h` and fetches the call with `vkGetInstanceProcAddr` |
| Vulkan loader | `libvulkan.so.1` (`distro/vulkan/build-loader.sh` line 103). Godot's volk opens `libvulkan.so.1` on every non-Windows, non-Apple system (G: `thirdparty/volk/volk.c` line 114) | Nothing |
| OpenGL (Compatibility renderer) | EGL and `BGLView` through libglvnd and Mesa's Haiku EGL driver, Zink on the GPU, llvmpipe otherwise (`docs/GPU-OPENGL.md`, "The route"). The old port used `BGLView` (OLD: `context_gl_haiku.cpp` line 38, `haiku_gl_view.cpp` line 35) | A GL context for Godot's `drivers/gles3`. Checked in G5: Mesa's Haiku EGL takes a window only as a `BitmapHook`, a private class of libglvnd's GL Kit whose header is not installed (libglvnd `src/HGL/BitmapHook.h`, used in `GLView.cpp`), so Godot uses the public `BGLView`. Swap interval is not in M9 (`docs/GPU-OPENGL.md` line 77), and `BGLView::SwapBuffers(bool vSync)` ignores its argument (#5509) |
| Keyboard, mouse, wheel | `B_KEY_DOWN`, `B_MOUSE_MOVED`, `B_MOUSE_WHEEL_CHANGED`, `B_MODIFIERS_CHANGED` in `DispatchMessage` (OLD: `haiku_direct_window.cpp` lines 100-137); key table (OLD: `key_mapping_haiku.cpp`, 249 lines) | Mapping to Godot 4's `Key` enum (renamed since 3.x). Mouse capture and confine are not done in the old port (OLD: `haiku_direct_window.cpp` line 152, "TODO: implement the mouse_mode checks") |
| Cursor shapes | `BCursor` with `B_CURSOR_ID_*` (HK: `os/app/Cursor.h`, 29 ids) | Mapping Godot's cursor shapes; custom cursors from an image. The old port left both empty (OLD: `os_haiku.cpp` lines 201-210) |
| Clipboard | `BClipboard` (HK: `os/app/Clipboard.h`) | The calls; the old port had none (OLD: `os_haiku.h`, no clipboard function) |
| IME (text input) | `B_INPUT_METHOD_EVENT` with `B_INPUT_METHOD_STARTED`, `_STOPPED`, `_CHANGED`, `_LOCATION_REQUEST` (HK: `os/app/AppDefs.h` line 128, `os/interface/Input.h` lines 14-17) | The handling; the old port had none |
| Screens | `BScreen`, `SetToNext()` (HK: `os/interface/Screen.h` line 30); R5 multi-monitor (`docs/LIBR5.md`, "Screen arrangement") | Screen count and position were TODO in the old port (OLD: `os_haiku.cpp` lines 214-236) |
| HiDPI scale | R5's scaling is a design; `r5_window_scale()` and `r5_screen_scale()` come in its phase 2 (`docs/design/SCALING.md`, "Developer calls", "Phase 2"). They are not in `distro/ui` yet (no match for `r5_window_scale` in `distro/`) | Waits for that phase; until then the scale is 1 |
| Audio out | `BSoundPlayer` (HK: `os/media/SoundPlayer.h`). The old port's driver (OLD: `audio_driver_media_kit.cpp`, 135 lines, `BSoundPlayer` at line 58) | Port to Godot 4's `AudioDriver` interface. Microphone input (Godot's audio capture): not in the old port; `BMediaRecorder` (HK: `os/media/MediaRecorder.h`), connected as Haiku's SoundRecorder does (step G3) |
| Game controllers | `BGameController` in `libr5game.so` (`docs/LIBR5.md`, "Game Kit"; SDL's order of buttons and axes). Godot's own joypad code is SDL (G: `drivers/sdl`), but its bundled SDL has no Haiku joystick backend (G: `thirdparty/sdl/joystick/` has apple, darwin, hidapi, linux, windows); upstream SDL has one (`https://github.com/libsdl-org/SDL/tree/main/src/joystick/haiku`) | A small joypad driver on `BGameController` (recommended: R5's own kit, plug and unplug messages, rumble) |
| File dialogs (native) | `BFilePanel` (HK: `os/storage/FilePanel.h`). Godot also has its own file dialog, drawn inside the window | Optional; the native one is a later step |
| Paths (config, data, cache) | `find_directory()` (HK: `os/storage/FindDirectory.h`); `r5_find_user_folder()` for Documents and the other folders (`docs/LIBR5.md` line 26). The old port had `get_config_path`, `get_data_path`, `get_cache_path` (OLD: `os_haiku.h` lines 118-120) | Port to Godot 4 |
| Open a file or URL (`shell_open`) | `BRoster::Launch` and the MIME database (HK: `os/app/Roster.h`) | The call |
| System fonts | `BFont` families; Linux uses fontconfig (G: `platform/linuxbsd/fontconfig-so_wrap.c`) | The call; Godot's bundled fonts work without it |
| Crash handler | Haiku has no `execinfo.h` (not in HK: `posix/` or `bsd/`), which Godot's Linux handler uses (G: `platform/linuxbsd/crash_handler_linuxbsd.cpp` line 49). Haiku's own debugger already offers a crash report | Recommended: no signal handler of our own; let Haiku's debug server report. Checked in step G0 |
| Text to speech, accessibility | Linux uses speech-dispatcher and AT-SPI (G: `platform/linuxbsd/tts_linux.cpp`, `freedesktop_at_spi_monitor.cpp`) | Not on Haiku or R5. Reported as unsupported (Godot asks the platform which features it has) |
| Export templates | The R5 build of Godot with `target=template_release` / `template_debug` (G: `SConstruct` line 164). A game's `.pck` runs with `--main-pack` (G: `main/main.cpp` line 1830) | An R5 export preset in the editor (G: `platform/linuxbsd/export/` is the model). Until then a stock editor exports the `.pck` only |
| C# (.NET) | Community .NET builds for Haiku exist (`https://github.com/trungnt2910/dotnet-builds`, "binary builds for x86_64 Haiku", no licence set on GitHub) | Out of scope; GDScript and GDExtension only |

What the old port gives today: it is for Godot 3.x, where `OS` still held the window (OLD: `os_haiku.h` lines 64-114: `set_video_mode`, `get_window_size`, …). Godot 4 moved all of that into `DisplayServer`, so the old classes do not fit. Usable are the key table, the message dispatch shape, the `BSoundPlayer` driver and the three path calls. The repository says itself that it is "UNMAINTAINED, for reference / forks" (its GitHub description), last push 23 Jul 2020, and that neither its `3.2` nor its `master` branch worked "out-of-the-box on Haiku" (OLD: `README.md`).

## Background, checked

- HaikuPorts has recipes for Godot 2.1.6 (`ARCHITECTURES="all !x86_gcc2"`) and 3.0.6 (`ARCHITECTURES="!all ?x86"`: only 32-bit x86, untested) (`https://github.com/haikuports/haikuports/tree/master/dev-games/godot`). There is no 4.x recipe.
- HaikuPorts issue #10452, "Godot: maintainer support for Godot v4.x" (`https://github.com/haikuports/haikuports/issues/10452`), opened 17 May 2024, has an empty body and no comments, and was **closed** on 4 Aug 2024. It is not open.
- Godot 4.x has no Haiku platform: `platform/` holds android, ios, linuxbsd, macos, visionos, web and windows (G: `platform/`).
- The newest Godot release is `4.8-stable`, 10 Dec 2026 (GitHub releases API, `godotengine/godot`).
- Forum reports that Godot 3 did not run on Haiku were not checked here; the recipe's `?x86` and the old README say the same in other words.

## Architecture

```
game or editor (GDScript, GDExtension)
  -> Godot core, servers, scene
  -> platform/r5
       OS_R5            : OS_Unix (drivers/unix) + paths, shell_open, fonts
       DisplayServerR5  : one BApplication, a BWindow + BView per Godot window
       RenderingContextDriverVulkanR5 : VK_RFIVE_view_surface on that BView
       BGLView          : OpenGL for the Compatibility renderer (r5_window.cpp)
       AudioDriverMediaKit : BSoundPlayer
       JoypadR5         : BGameController (libr5game)
  -> libbe, libmedia, libr5game, libr5power, libvulkan.so.1 -> RADV / ANV / Lavapipe
```

- **The BeOS way.** `BApplication` runs on its own thread; each Godot window is a `BWindow` with one `BView`. The view's `DispatchMessage` turns Be messages into Godot input events and queues them; Godot's main loop takes them in `process_events()`, as X11 and Wayland do with their own event threads (G: `platform/linuxbsd/wayland/wayland_thread.cpp`). Godot never locks a `BWindow` from its render thread, except through the WSI, which locks it itself with a timeout (`wsi_common_haiku.cpp`, `r5_lock_window`).
- **Platform name.** Folder `platform/r5`, SCons `platform=r5`, `OS.get_name()` returns `"R5"`, and the feature tags `r5` and `haiku`. Games that ask for `"Linux"` will not match; that is the same for every new platform. Approved by the owner on 14 Dec 2026 (choice 5).
- **No new R5 library call** is needed for the first steps: everything in the table exists. If a helper turns up that more than one program needs, it goes into an R5 library by the LibR5 rule, not into Godot.

### What R5's Vulkan WSI gives Godot

Godot needs only `VK_KHR_surface`, the platform's surface extension and `VK_KHR_swapchain`; everything else is optional (G: `drivers/vulkan/rendering_context_driver_vulkan.cpp` lines 431-433; G: `drivers/vulkan/rendering_device_driver_vulkan.cpp` line 575).

| Godot asks | R5's WSI answers | Fits? |
|---|---|---|
| `B8G8R8A8_UNORM`, sRGB non-linear (G: `rendering_device_driver_vulkan.cpp` line 3655) | `B8G8R8A8_UNORM` and `_SRGB`, sRGB non-linear (`wsi_common_haiku.cpp` line 424) | Yes |
| Image count `MAX(desired, minImageCount)`, capped by `maxImageCount` (line 3847) | min 2, max 3 (`wsi_common_haiku.cpp` lines 273-274) | Yes |
| Extent from `currentExtent` (line 3796) | the view's bounds, re-read (`r5_read_extent`) | Yes; resize gives a new extent and Godot recreates the swapchain |
| Opaque composite alpha, other modes only for a transparent window (lines 3856-3868) | Opaque only (`wsi_common_haiku.cpp` line 283) | Yes for normal windows. **Gap:** a per-pixel transparent Godot window (`is_layered_allowed`) gets no transparency |
| FIFO, MAILBOX, FIFO_RELAXED, IMMEDIATE (lines 3817-3843) | FIFO, MAILBOX, IMMEDIATE (`wsi_common_haiku.cpp` line 468). FIFO_RELAXED falls back to FIFO in Godot | Yes. **Limit:** FIFO waits on `BScreen::WaitForRetrace()` and falls back to a clock at the mode's refresh rate when the driver has no retrace (`r5_fifo_wait`, line 757; `r5_refresh_period`, line 217) |
| Identity transform (line 3421 comment) | Identity only | Yes |
| HDR colour spaces (`VK_EXT_swapchain_colorspace`, optional) | Not offered | Gap; HDR stays off |
| Window scale (HiDPI) | Not part of the WSI; comes from `r5_window_scale()` (not built yet) | Gap until SCALING phase 2 |

On RADV the swapchain images are shared with app_server without a copy; on Lavapipe, or when app_server refuses, the frame is copied into a `BBitmap` (`wsi_common_haiku.cpp`, header comment lines 23-39). Godot does not see the difference.

## Rendering paths

Vulkan is the main path: Forward+ and Mobile, Godot's two modern renderers, draw only through Vulkan. Compatibility is Godot's OpenGL renderer for projects that choose it; on R5 that OpenGL itself runs on Vulkan through Zink.

Godot picks the highest-scoring Vulkan device: discrete, integrated, virtual, then CPU (G: `servers/rendering/rendering_device.cpp` lines 103-117). So on a machine with a working GPU it takes RADV or ANV, and Lavapipe only when nothing else is there. It falls back to OpenGL only when Vulkan cannot start at all (G: `platform/linuxbsd/x11/display_server_x11.cpp` lines 7179-7190), which on R5 does not happen, because Lavapipe is always there (`docs/GPU-ARCHITECTURE.md`, decision 2).

| | RADV (AMD) | ANV (Intel) | Lavapipe (no supported GPU, QEMU) |
|---|---|---|---|
| Forward+ | Expected to work: RADV is the Linux driver Godot already runs on; R5's GPU path is release-supported on one AMD family (`docs/GPU-ARCHITECTURE.md`, M10). Proven only by step G7 | Waits for Intel step I3c (`docs/design/INTEL-GPU-PLAN.md`, "Phase 1"): not yet on hardware | Runs, but on the CPU; speed unknown until measured (step G5) |
| Mobile | As Forward+ | As Forward+ | As Forward+; probably faster than Forward+ (an expectation, measured in G5) |
| Compatibility (OpenGL 3.3) | Zink on RADV (`docs/GPU-OPENGL.md`; GLTeapot about 2200 FPS on the reference machine, `docs/GPU-ARCHITECTURE.md` M9 row) | Zink on ANV, after I3c | llvmpipe |

Owner's choice 3 (below): R5 does not override the project's choice. Step G5 measures Forward+ on Lavapipe against Compatibility on llvmpipe in QEMU; the owner then decides whether R5 should pick Compatibility on a machine without a supported GPU.

## Licence report

- **Godot:** `MIT` (the DEP-5 name "Expat" in G: `COPYRIGHT.txt` line 46). Copyright: "Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md)." and "Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur." (G: `LICENSE.txt` lines 1-2). The Godot logo is `CC-BY-4.0` (G: `COPYRIGHT.txt`).
- **The old Haiku platform:** `MIT`, "the same copyright as the main Godot source repository" (OLD: `README.md`, "License"; file headers such as OLD: `key_mapping_haiku.cpp` lines 8-9). Files we take keep their header; R5 changes in them get SPDX snippets (`MIT`, R5 Operating System Contributors), per `AGENTS.md`, "Licensing".
- **R5's new platform code:** `MIT`, "R5 Operating System Contributors", SPDX header in each new file.
- **Bundled third-party code** (G: `COPYRIGHT.txt`, licence names as written there): mostly MIT ("Expat"), BSD-2/3-Clause, Zlib, Apache-2.0 (Basis Universal, Embree, KTX, Manifold, Mbed TLS, SPIRV-Reflect, Vulkan Headers, Zstandard parts, RVO2, astcenc), BSL-1.0 (Clipper2), FTL (FreeType), "HarfBuzz", "Unicode" (ICU), "glslang", OFL-1.1 (the bundled fonts), CC0-1.0, Unlicense, and **MPL-2.0 for the CA certificate bundle** (`thirdparty/certs`). That list names no GPL or LGPL licence.
- **SPDX identifiers, checked in step G0** against the texts in G: `COPYRIGHT.txt` and the SPDX licence list: "HarfBuzz" is `MIT-Modern-Variant` (G: `COPYRIGHT.txt` line 1729, the "Old MIT" text); "Unicode" is `Unicode-3.0` (line 2279, "UNICODE LICENSE V3"); "FTL" is `FTL` (line 1561; FreeType also offers GPL-2.0, R5 takes it under FTL); "glslang" is `BSD-3-Clause AND BSD-2-Clause AND MIT AND Apache-2.0` (G: `thirdparty/glslang/LICENSE.txt`).
- **GPL and LGPL texts in the tree** (a search of all sources for "GNU General Public" and "GNU Lesser General", step G0). None binds R5 to the GPL: glslang's `glslang_tab.cpp` and `glslang_tab.cpp.h` are Bison output, `GPL-3.0-or-later WITH Bison-exception-2.2`, and that exception allows any licence for a program that contains them (glslang is built only with Vulkan, step G1); Graphite is `MIT OR MPL-2.0 OR LGPL-2.1-or-later OR GPL-2.0-or-later` (SPDX lines in G: `thirdparty/graphite/src`), R5 takes MIT; the ODE cylinder code in G: `modules/godot_physics_3d/godot_collision_solver_3d_sat.cpp` lines 47-66 is LGPL-2.1-or-later or BSD, R5 takes BSD; HIDAPI (G: `thirdparty/sdl/hidapi/LICENSE.txt`) is GPL-3.0, BSD or its own licence, and is built only with SDL (off on R5); `thirdparty/linuxbsd_headers` (ALSA, PulseAudio, D-Bus, speech-dispatcher) are not built for R5.
- **Libraries that do not matter for R5:** `angle`, `d3d12ma`, `directx_headers`, `metal-cpp`, `mingw-std-threads`, `swappy-frame-pacing`, `wayland`, `wayland-protocols`, `linuxbsd_headers` are for other platforms and are not built for R5.
- **R5 libraries Godot links:** `libbe` and `libmedia` (Haiku, MIT), `libr5game.so` and `libr5power.so` (R5, MIT; the Power Kit keeps the screen on, #5542); `libvulkan.so.1` (the Khronos loader, Apache-2.0) and, through it, Mesa (MIT). Loaded at run time, separate works.
- **Duties when shipping:** ship Godot's `LICENSE.txt` and `COPYRIGHT.txt` in the package (they name every bundled licence); pass on Apache-2.0 NOTICE texts; credit FreeType (FTL asks for it in the documentation); add a `THIRD_PARTY_NOTICES.md` entry and a `docs/LICENSING.md` row. **Source offer:** no GPL, so no written offer; MPL-2.0 needs the covered files available in source form, which the certificate bundle already is; we publish our fork anyway.
- **How it ships** (owner's choices 1 and 4): an own public fork with the R5 platform; a build script and pin in this repository, like r5servo (`scripts/build-r5servo.sh`, `distro/servo/servo-haiku.ref`); the package as an hpkg on a GitHub Release with a pin in `distro/packages/packages.sha256` (`distro/packages/README.md`). Not in the image.
- **Not checked:** the Godot trademark policy for a package named "Godot" built by a third party; Godot's policy on AI-written contributions (matters only if we ever offer the platform upstream).

## Build

- **Start from `4.8-stable`**, pinned by tag and tarball sha256 (newest stable, 10 Dec 2026). A later 4.x is a separate update step.
- **Compiler:** Godot asks for GCC 11 or newer, or Clang 9 or newer (G: `SConstruct` lines 755-775), C++17 (`-std=gnu++17`, line 923), SCons 4.4 and Python 3.10 (lines 4-5). R5's cross compiler is GCC 13.3.0 (`docs/64BIT.md` line 79). That fits.
- **Cross-compile from WSL**, with the Haiku tree's cross compiler and package tool, the way `scripts/build-r5servo.sh` does for Servo: a `scripts/build-godot.sh` that checks out the pinned fork, runs `scons platform=r5 target=template_release` (and later `target=editor`), and packs the hpkg. No HaikuPorter recipe in the first steps; a recipe can follow when the package should go to HaikuPorts.
- The platform's `detect.py` follows Godot's platform shape (`get_name`, `can_build`, `get_opts`, `get_flags`, `configure`; G: `platform/linuxbsd/detect.py` lines 14-96) with the R5 cross tools.
- **Builds are done by the lead** (`AGENTS.md`, "Development loop"; the build lock covers the shared WSL tree).

## Steps

Owner's choice 2: games first. Each step is one pull request in the fork plus, where needed, one in r5os (script, pin, docs, changelog).

| Step | What the user gets | Done when | Test |
|---|---|---|---|
| **G0** Fork, pin, build script, headless | A Godot that starts on R5 without a window | `scripts/build-godot.sh` builds `template_debug` for `platform=r5`; in QEMU `godot --headless --version` prints `4.8.stable…`; a test project with only GDScript (files, threads, `OS.get_name()`, a socket to localhost) prints its checks and quits with exit 0; licence texts checked (SPDX ids filled in); a forced crash (`OS.crash()`) is caught by debug_server: the syslog has "entered the debugger" with a stack trace into Godot, and the program ends. That the crash dialog does not appear for a person's program is R5's debug_server, not Godot ([#5500](https://github.com/r5-operating-system/r5os/issues/5500)) | QEMU |
| **G1** A window with Vulkan | A 2D and a 3D demo draw in a window | `DisplayServerR5` with one `BWindow`; `RenderingContextDriverVulkanR5`; on Lavapipe the 2D and the Forward+ test scene draw; `--write-movie` frames match reference pixels; resize, minimise, restore, workspace switch and close work; the window title follows the project | QEMU (Lavapipe), screen pixels checked |
| **G2** Input, cursor, clipboard, text, game controllers | You can play a game with keyboard, mouse or a controller | All keys of the old table plus Godot 4's new ones; mouse buttons, wheel, capture and confine; cursor shapes; clipboard text both ways; IME events reach a `LineEdit`; a joypad driver on `BGameController` (owner's choice 6: written in G2, not G4) | QEMU (QMP keys and pointer, `distro/godot/test/g2`), clipboard checked through the `clipboard` tool; controllers only on hardware |
| **G3** Sound and microphone | A game plays sound and can record | `AudioDriverMediaKit` on `BSoundPlayer`; a test tone plays; latency printed; the microphone through `BMediaRecorder` (owner's choice 9: in G3, not later) | QEMU with an audio device whose output goes to a wav file, the tone's pitch checked on the host (`distro/godot/test/g3`); by ear on hardware in G7 |
| **G4** Game controllers, checked | A controller works in a game | The G2 joypad driver on hardware: plug and unplug, buttons and axes in SDL order, rumble, motion sensors, over USB and Bluetooth | Hardware with a USB and a Bluetooth controller (QEMU has none); bundled with the G7 boot |
| **G5** Compatibility renderer, measured | Games that use Compatibility draw; numbers for choice 3 | A GL context for `drivers/gles3` (EGL window surface if R5's EGL takes one, else `BGLView`); the same test scenes on llvmpipe; frame times of Forward+, Mobile (Lavapipe) and Compatibility (llvmpipe) in a table | QEMU |
| **G6** Run a game made elsewhere | A game exported from Godot on Windows or Linux runs on R5 | The R5 template runs a `.pck` with `--main-pack`; one sample game from Godot's demo projects plays | QEMU |
| **G7** On the GPU | Games use the AMD GPU | Forward+, Mobile and Compatibility (Zink) on RADV; FIFO and MAILBOX; frame times; no `device lost`; with `gpu false` the same scenes on Lavapipe; G3 sound and G4 controller checked | Hardware (the AMD reference machine), one stick |
| **G8** The editor | You can make games on R5 | Worked out as steps E0-E6 in `docs/design/GODOT-EDITOR.md`. `target=editor` builds; project manager, editor, running a project from the editor (a second process); several windows or single-window mode; clipboard and IME in the script editor; `shell_open` | QEMU |
| **G9** R5 export preset | The editor exports for R5 | An export plugin for R5 (model: G: `platform/linuxbsd/export/`) that writes the template plus the `.pck` | QEMU |
| **G10** Package | Install Godot from a package | hpkg for the editor and one for the templates, with `LICENSE.txt` and `COPYRIGHT.txt`; pin and notices in r5os; later Appsolutely | QEMU install from the package |
| **Later** | | Native file dialog (`BFilePanel`); system fonts; HiDPI after SCALING phase 2; ANV after I3c; transparent windows; C# only if the owner asks | |

## Risks and open questions

1. **Platform name:** decided (choice 5).
2. **Godot's platform interface moves.** Godot 4 has changed `DisplayServer` between minor releases (it lives in `servers/display/` in 4.8). An own fork must follow each 4.x; that is the price of choice 1. Each update is its own step with the G1 and G2 checks again.
3. **EGL windows.** Checked in G5: R5's EGL takes a window only through the GL Kit's private `BitmapHook`, so Compatibility uses `BGLView`, as the old port did (choice 11).
4. **FIFO pacing.** Without a retrace from the display driver, FIFO runs on a clock (`r5_fifo_wait`); that can stutter or tear. Found earlier for the AMD display driver (lead's note "VulkanTeapot at about 315 fps", 13 Dec 2026). Godot's frame pacing will show it; not a blocker.
5. **Lavapipe speed.** Forward+ on the CPU may be too slow for the editor in QEMU. G5 measures it; if so, the editor in QEMU runs with `--rendering-method gl_compatibility`.
6. **Intel.** ANV is not proven on hardware (`docs/design/INTEL-GPU-PLAN.md`, I3c open). Until then Intel machines draw Godot on Lavapipe.
7. **Size and build time** of Godot are not measured; G0 records both.
8. **Upstream later.** The Godot trademark policy and Godot's position on AI-written code are not checked. Both matter only if R5 offers the platform to Godot.
9. **Godot's bundled SDL** has no Haiku backend, so controller support is R5 code (`JoypadR5`, written in G2, checked in G4); an SDL update in Godot does not bring it.

## Owner's choices (14 Dec 2026)

1. **Where the code lives:** an own public fork with the R5 platform (like servo-haiku for Aomi), with the build script and pin in r5os. Offering it upstream to Godot can come later; R5 does not depend on it.
2. **Order:** games (export templates) first, the editor after.
3. **Default renderer:** as Godot does it: the project chooses Forward+, Mobile or Compatibility, and Godot chooses the device (GPU first, Lavapipe without one). Step G5 measures whether Compatibility is faster without a GPU; the owner decides then.
4. **Delivery:** a separate package (hpkg on GitHub Releases, later Appsolutely), not in the image.
5. **Platform name:** folder `platform/r5`, `OS.get_name()` returns `"R5"`.
6. **Game controllers (G2 dialog):** written in G2 together with keyboard and mouse, not in a later step. They stay untested until a controller is used on hardware (G4).
7. **Modifiers:** the physical keys. Ctrl is Ctrl, Alt (Haiku's Command) is Alt, the Windows key (Haiku's Option) is Meta, whatever the Keymap setting makes the shortcut key.
8. **Alt+Q:** stays, as in every Haiku program: it asks the game to close. Alt+W too. Every other key pressed with Alt goes to the game (the Godot window takes the keys before BWindow, which would eat them).
9. **Microphone (G3 dialog):** Godot's audio capture comes in G3 with the sound, through `BMediaRecorder`, not later.
10. **Sound output:** one output, "Default", through the system mixer, as every Haiku program; the person picks the speakers or headphones in Settings, Media. Godot does not connect to a sound card itself.
11. **OpenGL (G5 dialog):** the Compatibility renderer draws in a `BGLView`, the public GL Kit class, not through EGL with Mesa's private window class.
12. **V-sync for OpenGL (G5 dialog):** `BGLView` cannot wait for the screen yet, so Godot limits the frames to the screen's refresh rate itself, and #5509 tracks v-sync in `BGLView`. It waits the way R5's Vulkan swapchain does for FIFO: for the screen's retrace when the graphics driver has one, otherwise on a clock.
