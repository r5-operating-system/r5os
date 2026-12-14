<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Godot in R5

R5's Godot is built from the public fork [godot-r5](https://github.com/r5-operating-system/godot-r5), branch `r5-4.8`: Godot 4.8-stable plus the R5 platform in `platform/r5` (its `README.md` lists every change outside that folder). The plan is `docs/design/GODOT.md`. Godot is not in the image.

| File | What |
|---|---|
| `godot-r5.ref` | The godot-r5 URL and the commit R5 builds. |
| `test/g0/` | The step G0 test: a GDScript-only project (`g0_test.gd`) and the guest script `run-g0.sh`. |

## Build

From WSL on R5's build machine, after the Haiku tree and an image have been built (the script needs the cross compiler and `libr5storage.so`):

```sh
scripts/build-godot.sh
```

It checks out godot-r5 at `GODOT_R5_COMMIT` in `$GODOT_SRC/godot-r5` (default `/home/nickr/r5os/godot-build`), makes a Python virtual environment with SCons there, and runs `scons platform=r5 target=template_debug`. It reads the Haiku tree but does not write it and does not run jam. The template, Godot's `LICENSE.txt` and `COPYRIGHT.txt`, and `test/g0` land in `$GODOT_SRC/out`. `GODOT_R5_DIR=<checkout>` builds another checkout (to try a change before it is pinned); `GODOT_TARGET`, `GODOT_JOBS` and `HAIKU` can be set too.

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
