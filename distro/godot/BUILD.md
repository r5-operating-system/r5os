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

It checks out godot-r5 at `GODOT_R5_COMMIT` in `$GODOT_SRC/godot-r5` (default `/home/nickr/r5os/godot-build`), makes a Python virtual environment with SCons there, and runs `scons platform=r5 target=template_debug`. It reads the Haiku tree but does not write it and does not run jam. Before SCons it copies R5's `distro/vulkan/include/vulkan/vulkan_r5.h` into the checkout, next to Godot's own Vulkan headers. The template, Godot's `LICENSE.txt` and `COPYRIGHT.txt`, `test/g0` and `test/g1` land in `$GODOT_SRC/out`. `GODOT_R5_DIR=<checkout>` builds another checkout (to try a change before it is pinned); `GODOT_TARGET`, `GODOT_JOBS` and `HAIKU` can be set too.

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
