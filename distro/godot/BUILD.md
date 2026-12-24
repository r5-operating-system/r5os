<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Godot in R5

R5's Godot is built from the public fork [godot-r5](https://github.com/r5-operating-system/godot-r5), branch `r5-4.8`: Godot 4.8-stable plus the R5 platform in `platform/r5` (its `README.md` lists every change outside that folder). The plan is `docs/design/GODOT.md`. Godot is not in the image.

| File | What |
|---|---|
| `godot-r5.ref` | The godot-r5 URL and the commit R5 builds. |
| `test/g0/` | The step G0 test: a GDScript-only project (`g0_test.gd`) and the guest script `run-g0.sh`. |
| `test/g1/` | The step G1 test: a 2D scene, the Forward+ 3D scene, a pixel check for their frames, the window test, and the guest script `run-g1.sh`. |
| `test/e0/` | The step E0 test of the editor (`docs/design/GODOT-EDITOR.md`): a project with a PNG, an SVG, a glTF and a WAV, and the guest script `run-e0.sh`. |
| `test/e1/` | The step E1 test: a game that opens its own windows, a popup and a dialog, and checks the system calls the editor uses; the guest script `run-e1.sh` also starts the project manager and the editor. |
| `pack-godot.sh` | Packs the editor and the R5 export templates as the packages `godot` and `godot_templates` (step E4). |
| `Godot.rdef`, `x-godot-project.rdef` | The editor's resources (signature, version, the type it opens, the icon) and the type of `project.godot`. `scripts/generate-godot-icon.py` writes the icon from Godot's logo, as a board standing on Haiku's floor axes. |
| `test/e4/` | The step E4 test: `check-e4-host.sh` reads both packages back on the host; `run-e4.sh` checks them installed in the guest. |
| `test/e2/` | The step E2 test: a project with an editor plug-in (`addons/e2`) that presses Play, sets a breakpoint, reads the stack, the remote scene tree and the output log, and presses Stop, twice; the guest script `run-e2.sh` opens the editor on it. |
| `test/e3/` | The step E3 test: a small game with an R5 export preset (`export_presets.cfg.in`); `export-e3.sh` exports it as an R5 package with a given editor, `check-e3-host.sh` does that with a Linux editor and reads the package back with Haiku's `package` tool, and the guest script `run-e3.sh` installs, starts and removes the packages. |

## Build

From WSL on R5's build machine, after the Haiku tree and an image have been built (the script needs the cross compiler and `libr5storage.so`):

```sh
scripts/build-godot.sh
```

It checks out godot-r5 at `GODOT_R5_COMMIT` in `$GODOT_SRC/godot-r5` (default `/home/nickr/r5os/godot-build`), makes a Python virtual environment with SCons there, and runs `scons platform=r5 target=template_debug`. It reads the Haiku tree but does not write it and does not run jam. Before SCons it copies R5's `distro/vulkan/include/vulkan/vulkan_r5.h` into the checkout, next to Godot's own Vulkan headers. For OpenGL (step G5) it takes `GLView.h` and `libGL.so` from the image's Mesa package as the jam unpacked it (`generated.x86_64/build_packages/mesa-<version>`, the version from `distro/packages/packages.sha256`). The template, Godot's `LICENSE.txt` and `COPYRIGHT.txt`, and the test folders `test/g0` to `test/g5` land in `$GODOT_SRC/out`. `GODOT_R5_DIR=<checkout>` builds another checkout (to try a change before it is pinned); `GODOT_TARGET`, `GODOT_JOBS` and `HAIKU` can be set too.

## Packages (step E4)

Godot is not in the image (owner, 15 Dec 2026): the person installs it. Build the editor and both templates for the packages from the pinned commit, then pack them:

```sh
GODOT_PACKAGE=yes GODOT_TARGET=editor scripts/build-godot.sh
GODOT_PACKAGE=yes GODOT_TARGET=template_debug scripts/build-godot.sh
GODOT_PACKAGE=yes GODOT_TARGET=template_release scripts/build-godot.sh
distro/godot/pack-godot.sh
```

`GODOT_PACKAGE=yes` builds what the packages ship into `$GODOT_SRC/out/package`: release builds with `production=yes`. That means no debug symbols. Unlike Godot's own release builds there is no link-time optimization: R5 builds nothing with LTO (`docs/64BIT.md`), so `platform/r5/detect.py` turns Godot's `lto=auto` into `none` and refuses `lto=full` and `lto=thin`. No build of this script uses `dev_build`. The templates also get Godot's default `disable_path_overrides=yes`, so a game made with them runs only its own pack and ignores `--path`, `--main-pack` and `--script`. The test builds of the other steps (no `GODOT_PACKAGE`) keep `disable_path_overrides=no` in `$GODOT_SRC/out`. Switching between the two rebuilds everything, because the options change the flags of every file. `build-godot.sh` writes the commit next to each binary (`<binary>.commit`, with `-dirty` when tracked files were changed).

"(DEBUG)" in a window title is Godot's mark for a build with its debug features (`DEBUG_ENABLED`, set by `SConstruct` for `target=editor` and `target=template_debug`, whatever `production` says). Godot adds it to a game's title (`main/main.cpp`, `scene/main/window.cpp`): a game exported with the debug template, and a game started with Play in the editor, which runs the editor's own program, as on every system. The editor's own windows and a game exported with the release template have no "(DEBUG)". The R5 export's default is the release template ("Export With Debug" off).

`pack-godot.sh` stops in any of these cases:
- `$GODOT_SRC/godot-r5` is not at the pinned commit (or give `GODOT_R5_DIR`);
- the checkout has changed files;
- one of the three binaries is missing, or its commit is not the checkout's;
- a binary contains `$GODOT_SRC` or `$HOME`;
- `Godot.rdef`'s `app_version` is not Godot's version.

It writes two packages to `distro/packages/x86_64`. The version comes from Godot's `version.py`: `4.8` now, and a Godot that is not stable would get `~<status>`, as in `4.9~beta1`.

- `godot-4.8-2`: the editor as `apps/Godot/Godot`, stripped, with the resources of `Godot.rdef` (`rc` and `xres`, then `mimeset` for its attributes, as `scripts/build-vkcube.sh` does), a Deskbar entry in Applications, the type `application/x-godot-project` in `data/mime_db` (from `x-godot-project.rdef`, by `resattr`), and Godot's `LICENSE.txt` and `COPYRIGHT.txt` in `documentation/packages/godot`. It requires what an exported game requires (`haiku >= r1~beta6_r5_10103`, the R5 libraries, `libr5power.so` among them; `lib:libGL`; `lib:libvulkan`) and `godot_templates` of the same version, so an R5 export works once Godot is installed. Revision 1 had the older icon.
- `godot_templates-4.8-2`: `r5_debug.x86_64` and `r5_release.x86_64`, stripped, in `data/godot/export_templates/<version>.<status>` (`4.8.stable`), the folder the R5 exporter of step E3 looks in before the person's own templates; the same two texts and the same requirements as the editor's first three. Revision 1 was the templates at the pin of #5591 (`r5-4.8-keep-on`).

`bash distro/godot/test/e4/check-e4-host.sh distro/packages/x86_64` reads both back with Haiku's `package` tool. After the owner's OK, publish both with `scripts/publish-package.sh <file> app` from Windows and commit the two lines it writes in `distro/packages/packages.sha256`. `scripts/check-package-requires.py` lets an `app` package's requirement be met by another `app` package (the editor's `godot_templates`), not by the image.

When the pin moves, the packages are packed again with a new revision (`EDITOR_REVISION`, `TEMPLATES_REVISION` in `pack-godot.sh`) or a new version.

## Step G0 test (QEMU)

Copy `$GODOT_SRC/out` into the guest's home (for example as `~/godot`) and run `~/godot/g0/run-g0.sh`. Every line starting with `godot-g0:` also goes to `/dev/dprintf`, so the host sees it in the serial log. A good run ends with:

```
godot-g0: version 4.8.stable.custom_build.<commit>
godot-g0: name ok R5
...
godot-g0: done ok
godot-g0: exit 0
```

`G0_CRASH=1 ~/godot/g0/run-g0.sh` adds the crash test: Godot stops with `OS.crash()` (an invalid instruction, `SIGILL`), and debug_server must catch it: the syslog shows `debug_server: Thread <n> entered the debugger: Invalid opcode exception` with a stack trace into `CoreBind::OS::crash`, and the program ends. The crash dialog does not appear yet for a person's program; that is R5's debug_server (#5500), not Godot. The line `godot-g0: crash-team <n>` gives Godot's team id, to match the `debug_server:` lines in the syslog. What debug_server does is set by its settings file (`default_action`): `user`, the default, shows the dialog; `report` and `kill` end the team without one, and the shell then says `Kill Thread` (exit 149, the signal `kill_team()` sends). Do not plant such a file for this test.

## Step G1 test (QEMU, on the desktop)

It needs the desktop, Lavapipe (QEMU has no GPU for RADV) and a Terminal. Copy `$GODOT_SRC/out` into the guest's home as before and run `~/godot/g1/run-g1.sh` in a Terminal. The `godot-g1:` lines go to `/dev/dprintf` too. It runs four things:

1. `g1_2d.gd` writes 30 frames (`--write-movie`, `--fixed-fps 30`) of flat colours at known places; `g1_check.gd` compares the last frame with those colours, 3 steps of 255 apart at most.
2. `g1_3d.gd` writes 30 frames of the Forward+ scene: a background colour, an unshaded box, a lit sphere and its shadow from a directional light. On the first frame it writes where those parts land on the screen to `g1_3d.json` (in `_initialize()` the camera is not in the scene yet, so every place would be 0,0); `g1_check.gd` checks the background and box colours, that the sphere is lit, and that the shadow is darker than lit ground.
3. `g1_window.gd` calls the window the way a game does (size, position, maximised, full screen and back, minimised and back), each checked a second later.
4. Then the script moves the same window from outside with `hey`: it reads the title, sets the frame, minimises and restores it, moves it to workspace 2 and back, and quits it like the close button. Every change prints `godot-g1: window state ...`.

A good run has, among the other lines:

```
godot-g1: 2d method forward_plus driver vulkan adapter llvmpipe (...)
godot-g1: check 2d done ok
godot-g1: 3d method forward_plus driver vulkan adapter llvmpipe (...)
godot-g1: 3d points ok viewport 640x360 camera current true {...}
godot-g1: check 3d centre <r>,<g>,<b>
godot-g1: check 3d done ok
godot-g1: window api done ok
godot-g1: hey title Reply BMessage(B_REPLY): ... "R5 Godot G1 test (DEBUG)"
godot-g1: window state mode 1 ... can_draw false ...   (minimised, and on workspace 2)
godot-g1: window close-request
godot-g1: window exit 0
```

The frames stay in `$TMPDIR/godot-g1` (`OUT=` sets another folder); take one of each to look at by eye. Screendumps of the window while it runs show the rest: the title in the tab, the picture filling the window after a resize, and full screen without a border on the screen.

## Step G2 test (QEMU, on the desktop)

Input has to come from outside Godot, so the test has two halves. In the guest, `~/godot/g2/run-g2.sh` runs `g2_input.gd` in a Terminal; on the host, `scripts/godot-g2-drive.py <serial-log> <qmp-socket> <shot-folder>` runs in WSL next to QEMU. QEMU needs `-serial file:<serial-log>`, a QMP socket (`-qmp unix:<socket>,server,nowait`), a `usb-tablet` and the US keyboard (Haiku's default keymap).

The test puts its window at 100,100 and asks for every step with a line `godot-g2: ask ...` (in the serial log through `/dev/dprintf`). The host script does the keys (QMP `send-key`), the pointer and buttons (`input-send-event`), the wheel and the screendumps. `run-g2.sh` does the clipboard (the `clipboard` tool) and the input method (`hey` sends `B_INPUT_METHOD_EVENT` to Godot's view, the way an input method add-on does). Each step ends with `godot-g2: <step> ok|FAIL <what Godot saw>`:

- keys: a, Shift+A, left Ctrl, left and right Alt, the Windows key, Ctrl+S, Alt+C (must reach the game), Left, F5, Esc, Enter, Tab, Backspace, keypad 1, 1, `;`: physical key, keycode, character, location and modifiers; a held key repeats as echoes (only with `-device usb-kbd`: QEMU's PS/2 keyboard does not repeat a key held through QMP, and Haiku's PS/2 path leaves repeating to the keyboard, so with PS/2 the step prints `skip`);
- mouse: moving, leaving and entering the window, left, right and middle button at the right place, a double click, the wheel both ways, `warp_mouse()`, captured (the move arrives as relative motion and the pointer stays at the centre), confined (the pointer stays inside);
- cursors: the I-beam, a custom red square cursor and the hidden pointer as screendumps (`g2-cursor-*.png`, look by eye);
- the clipboard from Godot to R5 (`godot-g2: clipboard out ok`) and back;
- an input method: text not yet confirmed shows in `ime_get_text()`, confirmed text lands in the `LineEdit`;
- `godot-g2: joypads 0 []`: QEMU has no game controller, the Game Kit opens without one;
- Alt+Q asks the game to close and the Q does not reach the game.

The last lines are `godot-g2: done ok` and `godot-g2: exit 0`.

Only by hand, on hardware: a game controller over USB and over Bluetooth (buttons, sticks, triggers, plugging in and out, rumble, motion sensors), a real input method add-on, dead keys with another keymap, a horizontal wheel or touchpad, and a pen.

## Step G3 test (QEMU, on the desktop)

Godot's headless mode has no sound, so this runs on the desktop like G2. QEMU needs a sound card whose output goes to a file: `-audiodev wav,id=snd0,path=<wav> -device intel-hda -device hda-duplex,audiodev=snd0`. Run `~/godot/g3/run-g3.sh`; its `godot-g3:` lines go to `/dev/dprintf`. `g3_sound.gd`:

- prints the driver (`MediaKit`), the mix rate, the latency and the speaker mode, and checks that the only output is `Default` and that the latency is above 0 and below half a second;
- plays a 440 Hz sine for 3 seconds with an `AudioStreamGenerator` and checks that the mixer took about 3 seconds of frames;
- records 2 seconds from the microphone (`AudioStreamMicrophone` into an `AudioEffectCapture` on a muted bus; `audio/driver/enable_input` is on in `project.godot`) and checks that frames came. QEMU's wav audiodev records silence, so the peak is not checked.

The last lines are `godot-g3: done ok` and `godot-g3: exit 0`. Then on the host:

```sh
python3 scripts/godot-g3-check-wav.py <wav>
```

It finds the longest sound in the file and prints `godot-g3: wav ok pitch 440.x Hz, 3.0 s, ...` when the pitch is within 3 % of 440 Hz and it lasts at least 2 seconds.

Only by ear and by hand, on hardware: the sound itself and its delay, another output picked in Settings, Media while a game plays, Bluetooth headphones, a real microphone.

## Step G5 test (QEMU, on the desktop)

The Compatibility renderer draws with OpenGL in a `BGLView` (llvmpipe in QEMU). Put the template and the `g1`, `g2` and `g5` folders in `~/godot` and run `~/godot/g5/run-g5.sh`; its `godot-g5:` lines go to `/dev/dprintf`. It:

- runs G1's 2D and 3D scenes and its window test with `--rendering-method gl_compatibility --rendering-driver opengl3` (`run-g1.sh` with `GODOT_ARGS`): the same `godot-g1:` pixel and window checks as with Vulkan, with `driver opengl3` in the `3d method` and `window start` lines;
- starts a Forward+ project with no Vulkan driver (`VK_ICD_FILENAMES` to a file that is not there) and checks that Godot falls back to OpenGL (`godot-g5: fallback ok`);
- measures one 3D scene (G1's scene plus 64 turning cubes, with a shadow) with Forward+ and Mobile on Vulkan and Compatibility on OpenGL, at 640x360 and 1280x720, without v-sync: 60 frames warm-up, then 300 frames or 30 seconds. The table goes to the log (`godot-g5: table ...`) and to `$OUT/g5-table.md`;
- runs Compatibility with v-sync on and checks that it stays at the screen's refresh rate (`godot-g5: vsync cap ok ...`). The cap only shows when OpenGL is faster than the screen without v-sync; otherwise the line says so.

A run that fails prints the end of Godot's output (`godot-g5: log ...`) and runs once more with `--verbose`; a pass on the second try still counts as a failure. The last OpenGL frames of G1's scenes are copied to `KEEP` (default `shots/` next to the template) as `g5-opengl-2d.png` and `g5-opengl-3d.png`. The last line is `godot-g5: done ok`.

Mouse and keys with OpenGL: G2's test with the same arguments, `GODOT_ARGS="--rendering-method gl_compatibility --rendering-driver opengl3" ~/godot/g2/run-g2.sh`, and `scripts/godot-g2-drive.py` on the host as for G2. Its first line is `godot-g2: renderer gl_compatibility driver opengl3`. The pointer's messages go to the `BGLView` over the Godot view; this checks that the game still gets them.

Not in QEMU: Compatibility on Zink (a GPU's Vulkan driver), which is step G7.

## Step G6 test (QEMU, on the desktop)

Games made elsewhere: two of Godot's own demo games (`godotengine/godot-demo-projects` at a pinned commit). They are only used for this test and are not shipped.

| Game | Folder | Renderer | Licences |
|---|---|---|---|
| Platformer 3D | `3d/platformer` | Forward+ (Vulkan), Jolt Physics | MIT (the repository's licence, Godot Engine contributors); the virtual joystick add-on in `touch_screen_ui/virtual_joystick` is MIT (Marco F). No other licence files in the folder. |
| Dodge the Creeps | `2d/dodge_the_creeps` | Compatibility (OpenGL, step G5) | Code MIT (KidsCanCode, its `LICENSE`); `art/` images CC0 (Kenney, "Abstract Platformer"); `art/House In a Forest Loop.ogg` CC-BY 3.0 (HorrorPen); `fonts/` OFL 1.1 (Xolonium, Severin Meyer, `fonts/LICENSE.txt`) |

After `scripts/build-godot.sh`, run in WSL:

```sh
scripts/godot-g6-export.sh
```

It builds a headless Godot editor for Linux from the same godot-r5 commit, in a checkout of its own (`$GODOT_SRC/godot-r5-linux-editor`, built once per commit; Godot's Linux build loads its system libraries at run time, so it needs no development packages). It fetches only the two demo folders (a sparse checkout), imports each and exports it with `--export-pack "Linux"`, as "Export PCK/ZIP" does in the editor; a pack needs no export template. The results are `platformer.pck` and `dodge_the_creeps.pck` in `$GODOT_SRC/out/g6`, with the licences and readmes.

In the guest, `~/godot/g6/run-g6.sh platformer` or `run-g6.sh dodge` writes an `override.cfg` next to the packs (Godot reads that file for a `--main-pack`, `ProjectSettings::_setup()`), which adds that game's watcher (`g6_platformer.gd`, `g6_dodge.gd`) as an autoload, so the game itself is unchanged. It then runs the template with `--main-pack`. On the host, `scripts/godot-g2-drive.py --prefix godot-g6 <serial-log> <qmp-socket> <shot-folder>` presses the keys and takes the screendumps, with the same QEMU setup as G2; start it once per game. Every line starts with `godot-g6: <game>`.

Platformer 3D, on its own renderer:

- `loaded ok`, then a line with the renderer (`forward_plus`), driver (`vulkan`), window, physics engine (`Jolt Physics`) and frame rate;
- `on floor ok`: the robot lands on the stage;
- `drawn ok`: the window read back has at least 16 colours (not one flat colour), and the square around the robot, where the camera shows it, is not one flat colour; screendump `g6-platformer-title.png`;
- `move ok`: the up arrow held for 1.5 seconds walks the robot; screendump `g6-platformer-playing.png`;
- `jump ok`: space makes it jump; `drawn ok` again after it lands;
- a game controller is not tested: QEMU cannot send one, so that waits for hardware.

Dodge the Creeps, on its own renderer (Compatibility, OpenGL from step G5): `~/godot/g6/run-g6.sh dodge`. `GODOT_ARGS` can put it on another renderer, e.g. `--rendering-method forward_plus --rendering-driver vulkan`.

- `loaded ok` with the renderer line; `title ok` and `drawn ok` (the title screen has at least 4 colours), screendump `g6-dodge-title.png`;
- `start ok`: Enter starts the game; `player drawn ok` right away, before the mobs come: the square around the player (kept inside the window) is not one flat colour;
- `mobs and score ok`;
- `move ok`: the right arrow held for 0.3 seconds moves the player and keeps it inside the window; `player drawn ok` again, screendump `g6-dodge-playing.png`. When a mob ends the game during the move (they are random), the watcher says so, starts the game once more and tries the move again;
- `game over seen` within 60 seconds (screendump `g6-dodge-game-over.png`) is reported but not required, because the mobs are random.

Each run ends with `godot-g6: <game> done ok` and `godot-g6: <game> exit 0`. When Godot ends another way, `run-g6.sh` prints the end of its output as `godot-g6: <game> log ...` lines.

## Step G4 test (hardware, a person with a controller)

The command, in a Terminal on the desktop:

```
sh ~/godot/g4/run-g4.sh
```

Have ready: the PS5 DualSense with its USB cable, paired in Settings (Bluetooth) before the test (hold Create and PS until the light blinks, then pair it), and optionally the 8BitDo M30 for the extra round, also paired before. It takes about 10 minutes: about 3 per controller, plus the waits between the rounds. After 30 minutes the run is stopped (`godot-g4: timeout`).

A game controller over USB and over Bluetooth, on the same stick as step G7. Copy the template and the `g4` folder to `~/godot`. The window says what to do, in large text; A or Enter means yes, B or Escape no, Space skips a step (Start too, in the stick, trigger and motion steps). Each step waits at most 15 seconds and is then `skipped`, not failed. A round with no controller is skipped: USB and the extra round after a minute, Bluetooth after three. Every line starts with `godot-g4:` and goes to the screen, the syslog and `~/godot-g4/run-<n>/g4.log`; each run keeps its own folder, and `scripts/read-stick-logs.py` copies `~/godot-g4`.

Per round (`usb`, `bluetooth`, then `extra` for another controller such as a pad without sticks):

- `connect ok`: name, GUID, bus (the GUID's first byte, `03` USB, `05` Bluetooth; a controller on the wrong bus for the round is `FAIL`), whether R5 maps it to the standard layout (`known`), rumble and motion sensors;
- `button <n> ok` for each button in SDL order (A, B, X, Y, Back, Guide, Start, both stick presses, both shoulders, the D-pad), with the PlayStation name (Cross, Circle, Square, Triangle, Create, PS, Options, L3, R3, L1, R1) and the M30 name (A, B, X, Y, Select, Home, Start, Z, C) on screen; `FAIL` when another button arrives; `<round> buttons <n> of 15`;
- the person says whether the controller has sticks and triggers (the M30's L and R count as triggers); without them those steps are `skipped`, not failed. `axis <n> +|- ok` for both sticks four ways and both triggers: the step ends on the first axis that moves more than 0.7 from where it rested, and the wrong axis or way is `FAIL got axis <n>`. Every axis line logs the rest and end values and any other axis that moved;
- `rumble ok` when the person felt a second of rumble (only when the controller reports rumble);
- `motion ok` when tilting the controller turns gravity by more than 45 degrees, after 1.5 seconds held flat (only with motion sensors); sensors that never send data are `FAIL no motion data`;
- `unplug ok`, then `replug ok` only for a controller that comes after the unplug (with its name and GUID), and `replug button ok` when A arrives from it.

A controller without a standard layout (`known false`) is logged once as unmapped; its SDL-order steps are `skipped (unmapped)` and one "any button" step checks that input arrives. A round with a controller but no button or axis ok is `FAIL controller connected but no button or axis arrived`.

At the end a `summary` line, then `godot-g4: done ok`. A run in which no controller came is `done FAIL 1`.

## Step G7 test (hardware, on the desktop)

The command, in a Terminal on the desktop (no keys after that):

```
sh ~/godot/g7/run-g7.sh
```

It takes about 10 minutes: G1 about 4 on the two renderers, the GPU frame times about 2, the CPU frame times about 4 (each at most 10 warm-up frames and 15 seconds of measuring, plus the start), and the tone a few seconds. A run that hangs is stopped and counts as a FAIL: a bench run after 2 minutes on the GPU and 4 on the CPU, each Godot run of G1 and G3 after 2 minutes, so the worst case stays within about an hour. The script says the time at its start.

Godot on the GPU, on the AMD reference machine, from a stick. No host is attached, so the test needs no keys and no serial log: the template and the `g1`, `g3`, `g5` and `g7` folders go to `~/godot`. Every line starts with `godot-g7:` and goes to the screen, the syslog and `~/godot-g7/g7.log`; `scripts/read-stick-logs.py` copies `~/godot-g7` from the stick afterwards. Variables that pick a software driver (`GALLIUM_DRIVER`, `LIBGL_ALWAYS_SOFTWARE`, `VK_ICD_FILENAMES`, `VK_DRIVER_FILES`, `MESA_LOADER_DRIVER_OVERRIDE`) are cleared at the start; a missing `radeon_icd.json` or `lvp_icd.json` is a FAIL with that cause, and the GPU or CPU half is skipped.

1. G1's scenes and window test on the GPU, with G1's pixel checks: `g1 vulkan ok` needs `3d method forward_plus driver vulkan adapter ...RADV...`, and `g1 opengl3 ok` needs `gl_compatibility driver opengl3 adapter zink ...RADV...` (Zink names its Vulkan driver in the adapter string, `MESA_RADV`), so a fallback to OpenGL or to llvmpipe fails. Both also need `window api done ok` and `window exit 0`. The last frames are kept as `g7-<renderer>-2d.png` and `-3d.png`.
2. Frame times of G5's scene (`--script res://g5_bench.gd`): Forward+, Mobile and Compatibility at 640x360, 1280x720 and 1920x1080 without v-sync, on the GPU and on the CPU. The CPU runs choose Lavapipe and llvmpipe per program (`VK_ICD_FILENAMES`, `LIBGL_ALWAYS_SOFTWARE=1`, `docs/GPU-ARCHITECTURE.md`), so no extra boot with `gpu false` is needed. Each run checks its adapter: `RADV` on Vulkan and Zink on RADV on OpenGL on the GPU, `llvmpipe` on the CPU. The table goes to `~/godot-g7/g7-table.md` and to the `godot-g7: table` lines.
3. Present modes, Forward+ at 1280x720: `present fifo ok` keeps between 90% and 105% of the screen's refresh rate; `present mailbox ok` means the driver offered MAILBOX and Godot ran with it. G5's bench prints the mode the swapchain got (`present fifo|mailbox|immediate`), read after its frames: when the driver does not offer the mode asked for, Godot's Vulkan driver falls back to FIFO and writes that back into the window's mode, so `present mailbox` is never an echo of the request.
4. Sound: G3 plays its tone through the speakers, then records from the microphone. Listen for the tone. Its result is printed but not counted, because a microphone depends on the machine's sound driver; only a hang counts.
5. `device lost none`: no log of the run, in any folder, mentions a lost device.

The last line is `godot-g7: done ok`. A controller (step G4) is not part of this script; it needs a person pressing buttons and comes in a test of its own.

## Step E0 test (QEMU, on the desktop)

Build the editor and the debug template (`GODOT_TARGET=editor scripts/build-godot.sh`, then the script again without `GODOT_TARGET`); `scons took ... s` and the file size at the end go into the changelog. Copy `$GODOT_SRC/out` into the guest's home as before and run `~/godot/e0/run-e0.sh` in a Terminal. Its `godot-e0:` lines go to `/dev/dprintf`. It works on a copy of `e0/project`, a project with a PNG, an SVG, a glTF and a WAV:

1. `godot.r5.editor.x86_64 --headless --import` imports the four files and exits 0; the `.godot/imported` file of each must exist.
2. `--headless --export-pack "Linux"` writes `e0.pck` (a pack needs no export template).
3. The template runs the pack (`--main-pack`): `main.gd` loads the four files and checks the PNG's and SVG's size and colours, the glTF's triangle (3 vertices) and the WAV's length (0.25 s).
4. Thread stacks: a copy of the template named `e0game` starts a Godot `Thread`, and `listarea` shows its stack area while it runs (a new pthread is named "<program file> pthread", and Haiku cuts the area name `<thread>_<id>_stack` at 31 characters, so with the template's long file name the `_stack` falls off); at least one must be 1 MiB or more (Haiku's default is 256 KiB). The main thread is left out.
5. Focus: the game in a window gets the focus, StyledEdit opens a window and takes it, then `hey` gives it back to the game while StyledEdit is still open; Godot must print `focus out` and then `focus in` before StyledEdit quits, so the focus in comes from `hey` (`NOTIFICATION_APPLICATION_FOCUS_OUT` and `_IN`). `E0_FOCUS=0` skips this step.

Steps 4 and 5 wait (up to 60 s) until the game prints its own team id (`getpid()`) and use that one; `hey` finds the game by its file name. It does not matter which window started the script.

A good run has, among the other lines:

```
godot-e0: import exit 0 in <n> s
godot-e0: imported texture.png texture.png-<hash>.ctex ...
godot-e0: export-pack exit 0 size <bytes>
godot-e0: run done ok
godot-e0: stacks 1 MiB or more <n>, smaller <n>
godot-e0: focus out
godot-e0: focus in
godot-e0: done ok
```

The G0 to G3 tests must still pass with the new template (the thread change touches every Godot thread). Not in this test: a file dropped from Tracker; that comes with the editor's windows in step E1 (a PNG dropped on the FileSystem dock). OGG: there is no Vorbis encoder in the build tools to make the test file, so the sound file is a WAV.

## Step E1 test (QEMU, on the desktop)

Build the editor and the debug template as for E0 and copy `$GODOT_SRC/out` into the guest's home. QEMU runs with Vulkan (Lavapipe), `-serial file:<serial-log>`, a QMP socket, a `usb-tablet` and the US keyboard, as for G2. In the guest, run `~/godot/e1/run-e1.sh` in a Terminal; on the host, in WSL next to QEMU, `scripts/godot-g2-drive.py --prefix godot-e1 <serial-log> <qmp-socket> <shot-folder>` does the pointer, the keys and the screendumps for the lines `godot-e1: ask ...`. `run-e1.sh` answers the others with `hey`, `trash` and Tracker.

Part 1, the test game (`e1/project`, `embed_subwindows` off, window at 100,100):

1. `subwindows`: `FEATURE_SUBWINDOWS` is there (Vulkan) and the game does not embed its windows.
2. `windows`: a transient window (screendump `e1-tool`) and an exclusive dialog are windows of their own (three in `get_window_list()`); `window place`: the tool window's frame as `hey` reads it from Haiku (`BWindow::Frame()`) is where the game asked for it; `hey` counts at least three Haiku windows in the game. Screendump `e1-windows`: the dialog. The tool window is not in it: Haiku shows a floating window only while a normal window of its subset is the front one, so it hides while a modal dialog is open (`Desktop::_UpdateFloating()`).
3. `popup window`, `popup no focus`: a `PopupMenu` is a window of its own and the active popup, and the main window keeps the focus. Screendump `e1-popup`.
4. `popup keys`: Down, Down, Enter from the host reach the popup (the main window has the focus) and pick the second item.
5. `popup again`, `popup click outside`: the popup is shown again, and a click on the main window outside it closes it.
6. `windows closed`: after the windows are freed one window is left.
7. `theme` (information, not a check): light or dark, the base and the accent colour Godot reads from the system colours.
8. `fonts`: the system fonts are listed; `sans-serif` and Noto Sans bold are font files that exist, and not the same file.
9. Child processes: `execute popen` (`OS.execute()` from a script always reads the output; upstream that is `popen()` and a shell, on R5 `/bin/sh` only redirects it); `process fork` and `process fork path` (`OS.create_process()` starts `/bin/true` and `true` through `PATH`, as `move_to_trash()`, `shell_open()` and, in step E2, the editor's Play button do; since step E2 every child process on R5 is loaded with `load_image()`, not `fork()`; the step names stayed). `execute no expansion`: `/bin/echo` gets `$HOME *` as it is; `execute missing`: a program that does not exist gives exit 127 (the `/bin/sh` that redirects the output). `pipe cat` and `pipe sh`: `OS.execute_with_pipe()` writes a line to the child's input and reads its output (and, for `sh`, its error), then the child exits 0. `probe trash` and `probe open` run the two commands with their output read (`tracker closed`: the Tracker window `probe open` left is gone again before step 11), `probe fork trash` and `probe fork /bin/trash` through `create_process()`; each prints its exit code and whether the file is still there. `PATH` is printed too.
10. `trash`, `trash list`: a file goes to the Trash and `trash --list` shows it.
11. `shell open`, `tracker window`: `shell_open()` on the game's data folder opens a Tracker window with that folder's name.


The game runs a copy of the test project that the editor imported first (`--headless --import`), so `.godot/global_script_class_cache.cfg` exists as in an exported game. Every `ERROR` and `WARNING` line of the game's log, with the `at:` line after it, is printed as `godot-e1: game log ...`.

Part 2, the editor: the project manager, then the editor on a copy of the test project, each 40 s; the script prints how many windows each has, the host takes a screendump (`e1-manager`, `e1-editor`), `hey` quits it, and the `ERROR` lines of its log are listed. `E1_EDITOR=0` skips part 2.

A good run has, among the other lines:

```
godot-e1: subwindows ok ...
godot-e1: windows ok list [0, 1, 2] ...
godot-e1: popup keys ok picked 2 visible false
godot-e1: popup click outside ok visible false
godot-e1: fonts ok <n> families, sans ... bold ...
godot-e1: trash list ok yes
godot-e1: tracker window ok yes ...
godot-e1: done ok
godot-e1: game exit 0
godot-e1: manager running windows <n>
godot-e1: editor running windows <n>
godot-e1: done ok
```

Part 2 fails when the project manager or the editor exits with a code other than 0 or logs an `ERROR`; the game fails on an exit code other than 0.

Look at the five screendumps by eye: the windows without a border where they should have none, the popup over the main window, the project manager and the editor drawn completely.

Not in this round, left for the next E1 rounds (`docs/design/GODOT-EDITOR.md`, E1): a file dragged from Tracker onto the FileSystem dock (QMP has no drag between two programs; by hand in the guest), typing a script in the editor, a floating dock moved to another workspace, "Open in Terminal" and a help link in the web browser. With OpenGL (`--rendering-driver opengl3`) everything stays in one window; `--single-window` does the same with Vulkan.

## Step E2 test (QEMU, on the desktop)

Build the editor as for E0 and copy `$GODOT_SRC/out` into the guest's home. QEMU runs as for E1. In the guest, run `~/godot/e2/run-e2.sh` in a Terminal; on the host, `scripts/godot-g2-drive.py --prefix godot-e2 <serial-log> <qmp-socket> <shot-folder>` answers the lines `godot-e2: ask ...`. The script opens the editor on a copy of `e2/project`; the plug-in in `addons/e2` drives the editor from inside, through `EditorInterface` and an `EditorDebuggerPlugin`, and the host presses F5 for run 2 and takes the screendumps, and `run-e2.sh` answers how many programs with the editor's name are in `ps`.

Before Play the script lists the editor's memory (`listarea`: the total, the areas of 8 MiB or more, the system line), and during run 1 the game's and the editor's again: `godot-e2: memory editor ...`, `memory game ...`, `memory editor-playing ...`. Godot's own count of device memory (textures, buffers, all; on Lavapipe that memory is the program's heap) comes with it (`memory editor video ...`, `godot-e2-game: memory video ...`). At `teams`, after each Stop and at the end, every program with the editor's file name is listed with its id and whole command line (`godot-e2: ps ...`); Haiku's `ps` prints a team's whole command line, so the count cuts off the four numbers at the end of each line and matches the program file, `/<editor file>` alone or followed by a space (round 2 counted the `grep` that searched for the name). Round 1 ran out of memory in QEMU with 4 GB: `fork()` of a 2 GB editor asked for a second 2 GB. Since round 2 every child process starts with `load_image()`, without a copy.

1. `game view`: the Game view says "Game embedding not available on your OS." (owner's choice 2; app_server cannot put another program's window inside the editor).
2. Run 1: `run 1 started`: Play (`play_main_scene()`) starts the game, its debugger session starts and the game says hello over the debugger; `run 1 own program`: the game is another team than the editor and not embedded; `run 1 teams`: two programs with the editor's name in `ps`.
3. `run 1 remote tree`: the remote scene tree in the Scene dock shows the game's root node `E2Main`; `run 1 output log`: the Output panel has the game's `print()`.
4. `run 1 break`: a breakpoint set from the editor on `tick()` (the line marked `# E2 BREAK HERE` in `main.gd`) stops the game; `run 1 stack`: the debugger's stack shows `res://main.gd:<line> - at function: tick`. Screendump `e2-break`: the editor in front, with the Debugger panel.
5. `run 1 stop`: Stop while the game stands at the breakpoint ends the session; `run 1 gone`: the game's team is gone and one program with the editor's name is left.
6. Run 2, started with F5 from the host (the editor is brought to the front first), the same without a breakpoint: `run 2 no break`, screendump `e2-run2` (the game's moving square in its own window beside the editor), then Stop and `run 2 gone`.

Then `hey` quits the editor. The run fails when the editor exits with a code other than 0, when a program with its name is left in `ps`, or when its log has an `ERROR` (the game's output lands in the same log).

A good run has, among the other lines:

```
godot-e2: game view ok Game embedding not available on your OS.
godot-e2: run 1 started ok hello [<pid>, false, "R5"] ...
godot-e2: run 1 teams ok programs with the editor's name: 2
godot-e2: run 1 remote tree ok E2Main
godot-e2: run 1 break ok breaked true debuggable true
godot-e2: run 1 stack ok 0 - res://main.gd:<line> - at function: tick
godot-e2: run 1 gone ok yes 1
godot-e2: run 2 no break ok breaked false
godot-e2: run 2 gone ok yes 1
godot-e2: done ok
godot-e2: editor exit 0
godot-e2: programs left 0
godot-e2: script done ok
```

Not in this test: the Play button clicked with the pointer (run 1 calls `play_main_scene()`, run 2 uses F5; both go through `EditorRun`), Continue and stepping, and the profilers.

## Step E3 test (host, then QEMU on the desktop)

The editor's R5 export preset writes the package itself (`platform/r5/export` in godot-r5), so a package from the editor on Linux and one from the editor on R5 must both be what Haiku's package kit takes.

On the host (WSL), with a headless Linux editor built from the same godot-r5 commit (`scons platform=linuxbsd target=editor x11=no wayland=no alsa=no pulseaudio=no dbus=no speechd=no fontconfig=no udev=no accesskit=no`, as `scripts/godot-g6-export.sh` does) and the R5 debug template from `$GODOT_SRC/out`:

```sh
bash distro/godot/test/e3/check-e3-host.sh <linux-editor> $GODOT_SRC/out/godot.r5.template_debug.x86_64 $GODOT_SRC/out/e3
```

It exports `e3/project` to `e3-host.hpkg`, and Haiku's own `package` tool (built for Linux in the Haiku tree) reads it: `package list` without errors, the package info (`e3_game`, `1.2.3-1`, x86_64, the vendor, copyright and licence of the preset, `provides e3_game = 1.2.3-1` and `app:e3_game`, `requires haiku>=r1~beta6_r5_10103`), the files (`apps/E3 Game/E3 Game` and its `.pck`, the Deskbar link, `.PackageInfo`) and the program's attributes (`BEOS:APP_SIG`, `BEOS:TYPE`, `BEOS:APP_FLAGS`, `BEOS:APP_VERSION`); `package extract` unpacks it, the program is the template byte for byte and the link points at `../../../../apps/E3 Game/E3 Game`. The last line is `godot-e3: host done ok`.

In the guest (QEMU only), copy `$GODOT_SRC/out` (with `e3/e3-host.hpkg`) into the home. Installing a system package needs uid 0 or a Yes in the administrator prompt; group `admin` alone is not enough (`docs/MULTIUSER.md`, "Packages and Installer"), and in a Terminal the way is `sudo`, which asks a password. So the test first tries `pkgman` as the signed-in account and logs the refusal as `godot-e3: known ...`, and then `e3/e3-root-helper.sh`, running as root, installs or removes the package.

The helper runs only from copies that root owns and nobody else can change. Copy `e3-root-helper.sh` and the debug template `godot.r5.template_debug.x86_64` to, for example, `/boot/system/non-packaged/e3-helper/`, with the files and the folder owned by root and mode 0755. Start the helper as root (a launch_daemon job) with `e3-root-helper.sh /boot/home/users/<account>/godot/e3/queue <uid> <that template> [seconds]`, before `~/godot/e3/run-e3.sh` runs in a Terminal as the signed-in account.

- **Requests:** the helper only reads the queue folder. A request is one line, `<verb> <argument> <nonce>`, in `queue/request`. It reads that line through a time limit into a copy of its own. It takes `hello <pid>`, `install e3-host.hpkg|e3-r5.hpkg|e3-embed.hpkg` (packages the test copies into `queue/`), `uninstall e3_game` and `quit`.
- **Checks before an install:** it copies the package, again through a time limit, into root's own folder `/boot/system/var/e3-helper` and checks the copy:
  - the name is `e3_game`, and the package has no scripts, users, groups or settings files;
  - the only paths are `apps/E3 Game/E3 Game`, its `.pck`, the Deskbar entry and `.PackageInfo`;
  - the modes are the ones the exporter writes, with no setuid or setgid bit (packagefs shows every file as root's);
  - the program is the template byte for byte, or, with the `.pck` embedded, the template with only its section table changed and the `.pck` after it;
  - every package it requires is provided by an installed package.
- **Install and removal:** it does not use `pkgman`, because the image has repositories and `pkgman` could add other packages. It moves the checked copy into `/boot/system/packages`, where the package daemon activates it, and waits up to 90 seconds for the program. That takes about 75 seconds in QEMU, because the daemon first refreshes the remote repositories (#5553). To uninstall, it removes that file and waits until the program is gone.
- **Answers and log:** answers go to `/boot/system/var/e3-helper/<nonce>`. The log is `/boot/system/var/e3-helper/log/helper.log`, which the account can read.
- **Stop:** it stops at `quit`, when the test's process is gone, or after the given seconds (1800 by default).

The test handles three packages: the host one, one exported by the editor in the guest (`export-e3.sh`, headless), and one with the `.pck` in the program ("Embed PCK"). For each one:

1. `package list` reads it.
2. The helper installs it.
3. `/boot/system/apps/E3 Game/E3 Game` is there with the preset's signature `application/x-vnd.e3-test-game`, and so is the Deskbar entry.
4. `open` on the Deskbar entry starts the game through the roster, as a click in the Deskbar menu does, and `roster` lists it under its own signature.
5. The game writes where it runs from and which `.pck` it loaded to `user://godot-e3-game.txt` (`godot/app_userdata/E3 Game` in the account's data folder) and quits after 5 seconds. A game started through the roster does not get the environment of the script that opens it. When the line is missing, the test logs that folder and the end of Godot's log there, and it stops waiting as soon as the syslog shows a `runtime_loader` error (Godot's own optional `dlopen()` of libiconv is only logged).
6. The helper removes it again.

The guest package must list the same files as the host one. Both exports run before the first game. After the games, the embedded export runs again in `/tmp` and once more with `TMPDIR` in the home. `/tmp` is a link to `/boot/system/cache/tmp`, a shine-through folder of packagefs, and the home is plain BFS. Before the exports, after every install and removal, and around the late export, a probe makes a new folder in `/tmp`, `/boot/system/cache/tmp` and the home, and does the round trip the editor makes there: `cd` in, `getcwd()` with `/bin/pwd -P`, then `cd` back to what that gave. Each probe prints `godot-e3: probe <when> <folder>: ok ...` or `BROKEN <step>`.

A good run has, among the other lines:

```
godot-e3: ok host package list
godot-e3: ok host installed
godot-e3: ok host signature
godot-e3: ok host running as application/x-vnd.e3-test-game
godot-e3: host godot-e3-game: hello exe /boot/system/apps/E3 Game/E3 Game pck beside name E3 Game version 1.2.3
godot-e3: ok host removed
godot-e3: export ok .../e3-r5.hpkg ... embed false
godot-e3: ok r5 same files as host
godot-e3: ok r5 game line
godot-e3: export ok .../e3-embed.hpkg ... embed true
godot-e3: embed godot-e3-game: hello exe /boot/system/apps/E3 Game/E3 Game pck embedded name E3 Game version 1.2.3
godot-e3: done ok
```

Not in this test: a click in the Deskbar menu itself (`open` takes the same way through the roster), the export dialog of the editor (the exports are headless, `--export-debug`), "Run on this computer", and the game's icon (not made yet: the package uses the system's program icon).

## Step E4 test (host, then QEMU on the desktop)

On the host, after `pack-godot.sh`: `bash distro/godot/test/e4/check-e4-host.sh distro/packages/x86_64`. It checks:
- the package info of both, with their requirements, that both are the same Godot version, and the files;
- the editor's attributes (`BEOS:APP_SIG`, `BEOS:TYPE`, `BEOS:APP_FLAGS`, `BEOS:APP_VERSION`, `BEOS:ICON`) and those of the type file (`META:TYPE`, `META:PREF_APP`, `META:SNIFF_RULE`, `META:EXTENS`, `META:S:DESC`), the Deskbar link, that the editor is stripped and has its signature resource;
- that the two templates differ, are executable and are stripped, and that both keep their `pck` section.

The last line is `godot-e4: host done ok`.

Then, after `scripts/build-godot.sh` (which copies `test/e4` into `out/e4`) and `scripts/godot-g6-export.sh` (which builds the headless Linux editor), run `distro/godot/test/e4/export-e4.sh`. It exports `e4/project` to `$GODOT_SRC/out/e4/e4.pck`, the way a developer on Linux would.

In the guest, install both packages the way a system package is installed: as uid 0, or with a Yes in the administrator prompt. For example, double-click each in Tracker, or copy both into `/boot/system/packages` as root. Then copy `$GODOT_SRC/out/e4`, with `e4.pck` in it, to `~/godot/e4`, and run `~/godot/e4/run-e4.sh` in a Terminal of the signed-in account, on the desktop. It reports:

1. `file ...`, `folder ...`, `signature ...`: the installed files, and `BEOS:APP_SIG` of `/boot/system/apps/Godot/Godot`.
2. `debug template runs its pack`, `release template runs its pack`: each template, copied as a game with `e4.pck` beside it, runs that pack. The project prints whether it is a debug build: `true` for `r5_debug.x86_64`, `false` for `r5_release.x86_64`. `debug template refuses --path`, `release template refuses --path`: given another project with `--path`, each one stops with Godot's "compiled without support for path overrides" message.
3. `type of project.godot`: `mimeset -f` gives a copy of the test's `project.godot` the type `application/x-godot-project`.
4. `export debug`, `export release`: the installed editor exports the project headless as an R5 package with the packaged templates (the preset `export_presets.cfg` names no template). `game debug`, `game release`: each game, unpacked with `package extract`, says which build it is; `game debug title "E4 Project (DEBUG)"` and `game release title "E4 Project"`: only the debug game has "(DEBUG)".
5. `open project.godot`: `open` launches the editor the way Tracker does (a `B_REFS_RECEIVED` message), and an editor window with "E4 Project" in its title, without "(DEBUG)", appears; `hey` quits it.

A good run ends with `godot-e4: done ok`. By eye: Applications in the Deskbar menu has Godot with Godot's logo, a double click on `project.godot` in Tracker opens the editor on that project, and Help, About Godot shows `4.8.stable.custom_build`.
