<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Godot in R5

R5's Godot is built from the public fork [godot-r5](https://github.com/r5-operating-system/godot-r5), branch `r5-4.8`: Godot 4.8-stable plus the R5 platform in `platform/r5` (its `README.md` lists every change outside that folder). The plan is `docs/design/GODOT.md`. Godot is not in the image.

| File | What |
|---|---|
| `godot-r5.ref` | The godot-r5 URL and the commit R5 builds. |
| `test/g0/` | The step G0 test: a GDScript-only project (`g0_test.gd`) and the guest script `run-g0.sh`. |
| `test/g1/` | The step G1 test: a 2D scene, the Forward+ 3D scene, a pixel check for their frames, the window test, and the guest script `run-g1.sh`. |

## Build

From WSL on R5's build machine, after the Haiku tree and an image have been built (the script needs the cross compiler and `libr5storage.so`):

```sh
scripts/build-godot.sh
```

It checks out godot-r5 at `GODOT_R5_COMMIT` in `$GODOT_SRC/godot-r5` (default `/home/nickr/r5os/godot-build`), makes a Python virtual environment with SCons there, and runs `scons platform=r5 target=template_debug`. It reads the Haiku tree but does not write it and does not run jam. Before SCons it copies R5's `distro/vulkan/include/vulkan/vulkan_r5.h` into the checkout, next to Godot's own Vulkan headers. For OpenGL (step G5) it takes `GLView.h` and `libGL.so` from the image's Mesa package as the jam unpacked it (`generated.x86_64/build_packages/mesa-<version>`, the version from `distro/packages/packages.sha256`). The template, Godot's `LICENSE.txt` and `COPYRIGHT.txt`, and the test folders `test/g0` to `test/g5` land in `$GODOT_SRC/out`. `GODOT_R5_DIR=<checkout>` builds another checkout (to try a change before it is pinned); `GODOT_TARGET`, `GODOT_JOBS` and `HAIKU` can be set too.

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

## Step G7 test (hardware, on the desktop)

Godot on the GPU, on the AMD reference machine, from a stick. No host is attached, so the test needs no keys and no serial log: copy the template and the `g1`, `g3`, `g5` and `g7` folders to `~/godot` and run `~/godot/g7/run-g7.sh` in a Terminal. It takes about 15 minutes. Every line starts with `godot-g7:` and goes to the screen, the syslog and `~/godot-g7/g7.log`; `scripts/read-stick-logs.py` copies `~/godot-g7` from the stick afterwards.

1. G1's scenes and window test on the GPU, with G1's pixel checks: `g1 vulkan ok` (Forward+ on RADV) and `g1 opengl3 ok` (Compatibility on Zink). The last frames are kept as `g7-<renderer>-2d.png` and `-3d.png`.
2. Frame times of G5's scene: Forward+, Mobile and Compatibility at 640x360, 1280x720 and 1920x1080 without v-sync, on the GPU and on the CPU. The CPU runs choose Lavapipe and llvmpipe per program (`VK_ICD_FILENAMES`, `LIBGL_ALWAYS_SOFTWARE=1`, `docs/GPU-ARCHITECTURE.md`), so no extra boot with `gpu false` is needed. Each run checks its adapter: `RADV` on Vulkan and `zink` on OpenGL on the GPU, `llvmpipe` on the CPU. The table goes to `~/godot-g7/g7-table.md` and to the `godot-g7: table` lines.
3. Present modes, Forward+ at 1280x720: `present fifo ok` keeps to the screen's refresh rate; `present mailbox ok` means the driver offered MAILBOX and Godot ran with it (G5's bench prints the mode Godot got: `present fifo|mailbox|immediate`).
4. `device lost none`: no log of the run mentions a lost device.
5. Sound: G3 plays its tone through the speakers, then records from the microphone. Listen for the tone. Its result is printed but not counted, because a microphone depends on the machine's sound driver.

The last line is `godot-g7: done ok`. A controller (step G4) is not part of this script; it needs a person pressing buttons and comes in a test of its own.
