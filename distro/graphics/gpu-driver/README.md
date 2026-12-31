<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# A driver of R5 with the maker's core

For the proof in `docs/design/GPU-LINUX-CORE.md`, step L2. `intel_gpu` and `amd_gpu` are in the image, and each is on by default for one card (`CHANGELOG.md`).

`Driver.cpp` is the kernel add-on: it reads the settings, starts the layer and the core, puts R5's shell on top, and gives programs the node. It is the same for every maker. `Intel.cpp` is what only Intel's card needs, and that add-on is called `intel_gpu`. `Amd.cpp` is for AMD, and that one is called `amd_gpu`. `Xe.cpp` is for Intel's newest cards, and that one is called `intel_xe`. `amd_gpu` and `intel_xe`, which has not run on a card yet, are at the end of this page; the rest is about `intel_gpu`.

**The screen's driver stays the driver of the card.** `intel_gpu` takes only the drawing side, through `intel_extreme_share.h`. The nodes have the name of the screen's driver (`/dev/gpu/intel_extreme/0`, `/dev/sensors/gpu/intel_extreme/0`), and the settings are in the file of `intel_extreme`. So no program and no page of Settings has to know about it.

| Setting, in `/boot/system/settings/kernel/drivers/intel_extreme` | What |
|---|---|
| `gpu_maker_core true` | Turns it on for a card that is not on by default (below). `false` is the same as no line: it does not turn a card off that is on |
| `gpu_maker_video` | `true` names the engines for video too, and asks `i915` to load the firmware that H.265 needs. With `false` nothing of that is there. Without this line the table below decides |
| `gpu false` | Turns all of the GPU off, also where a maker's core is on by default. The processor draws |
| `gpu_sensors false` | No node for sensors |
| `gpu_debug true` | The core's own messages and every refused call go to the log. Without it there are only R5's own sentences |

## On by default, per card

`r5_gpu_maker.h` (`distro/graphics/headers/private/r5gpu`) lists the cards on which a maker's core was tried. A row has a word that turns the core on there without a setting, and one that turns on the engine for video. The owner decides both for each card after a test stick.

- **On, with video:** Comet Lake GT2, `8086:9b41` (owner, 29 Dec 2026), and Barcelo, `1002:15e7`, there with the screens too (30 Dec 2026, for a test stick; the owner decides after it).
- **A card that is not in the list**, or whose row is not on, works as before: the add-on goes away before it looks at the card. An Intel card then draws in software; `radeon_hd` follows its own rules.
- **On** also sets `R5_GPU_CAP_RELEASE`, so app_server uses the card without settings of its own.
- **No step back.** R5's own drawing driver for Intel is gone (`docs/GRAPHICS.md`). `intel_extreme` keeps the screen.
- **When the core does not start**, the processor draws. The log says why, and so does Settings, Display. The add-on leaves the reason in `/boot/system/var/log/intel_extreme-maker-failed`, and takes that file away at the next good start. When the core stops later, Display says that too.
- **Safe mode** does not start a maker's core.
- **`intel_gpu` and `amd_gpu` are in the image,** in the package with the kernel. The build of the image makes them (`scripts/apply-gpu-maker.py` and `MakerDriver.jam`), against the kernel of that same image. A changed file of R5, a changed header of Haiku or another release of Linux makes jam compile the driver again; a new kernel only links it again. A failure stops the build. `check-pre-stick.py` looks at them in the finished image.

## The checks at each start

R5 looks at each start whether the card works, and turns the maker's driver off when it does not: `docs/design/gpu-linux-core/START-CHECKS.md`. `StartCheck.cpp` decides and keeps two small files next to the settings, `<driver>_start_try` and `<driver>_screen_start`. `StartWatch.cpp` tells it what happens: the first picture, the link to the panel, the test picture of app_server, somebody who signs in, a shutdown. A start that did not pass is tried once more, and after the second one the core stays off. A wrong picture, or a built-in panel without a signal, turns it off at once. A new version of R5 or of the firmware tries again, and so does one start with `gpu_maker_core false`. In the log these lines have `start check`.

## Shutdown, and a hang

At restart and power off the card is brought to rest (`shutdown_hook()`), and the next start says in the log how long that took: `r5 previous shutdown: ... gpu at rest in N ms`. Programs still run then, so the screens and the shell are closed first. When a call does not end within five seconds, that line has `gpu: a call ... does not end` too, and the card goes to rest anyway.

`test/r5-gpu-hang.cpp` is a program that hangs the card on purpose, as a program with a fault does, and looks whether another program goes on. It is not in the image. `check-linux-layer-haiku.sh -d` builds it, and this puts it on a test stick, with the command `gpu-check`:

`INTEL_GPU=FOLDER/intel_gpu GPU_HANG=FOLDER/r5-gpu-hang scripts/plant-m10-stick.sh hang`

On the stick: start, open Terminal, type `gpu-check`, and do what the last line says. It is three starts: one with four hangs, one after a restart, one after a power off. The answers are in `~/m10/gpu`.

## When something is missing

A step that fails takes back all steps before it. The screen stays, and programs draw in software. The log says why, in one line that starts with `intel_extreme:`.

- Without the files for video (`gpu_maker_video`) there is no H.265, and the rest works. A damaged file, or one that is not on R5's list (`distro/gpu-firmware/firmware.tsv`), counts as missing: the card never gets it. **With a file that the card does not start, there is no drawing on the card until the computer starts again**: `i915` does not go on without a firmware that it tried, because the card could hang. The next start is without video, and the card draws (`VideoStart.cpp`).
- `VideoStart` writes `intel_extreme_video_start` next to the settings before a start with video, and removes it when the core is up. `i915` has then waited for a job on every engine. A file that is still there means that the last start did not end well. Then there is no video until R5 or the firmware has a new version, or somebody turns the setting off for one start. When the file cannot be written, there is no video either. A power cut during the start looks the same as a failure.
- A card that the core cannot use here is refused by its number, before the core looks at it.
- When there is no memory for the thread of a program, its call says `B_NO_MEMORY`. Closing a file and deleting a buffer wait instead, because nobody can be told.
- The computer refuses to sleep while this driver runs.

## AMD

`amd_gpu` gives the whole card to AMD's own driver, because `radeon_hd` cannot keep the screen beside it (`docs/design/gpu-linux-core/AMD-START.md`). It has the nodes and the settings file of `radeon_hd`, so programs see no difference.

- **One driver for each card, by one table.** `r5_gpu_maker.h` says for which cards `amd_gpu` is on without a setting. `radeon_hd` reads the same table and never takes such a card.

  | | A card that is on in the table | Any other AMD card |
  |---|---|---|
  | A normal start | `amd_gpu` | `radeon_hd` |
  | `gpu false`, or safe mode | Neither: the firmware's picture, and the processor renders | `radeon_hd` for the screen, by its own rules |
  | The last start showed no picture | Neither, as above, until R5 or the firmware has a new version | `radeon_hd` |
  | `gpu_maker_core true` | `amd_gpu`: nothing changes | `radeon_hd`, and the log says why; with `radeon_hd` turned off in Device Manager, `amd_gpu` |

  `gpu_maker_core false` turns nothing off, and no setting brings `radeon_hd` back on a card of the table. In a computer with one card of each kind, each driver has its own. The nodes for programs are then those of `amd_gpu`, and the other card has a screen but no GPU for programs.
- **Cards:** every card that `amdgpu` knows, from GCN 1 (2012) on. Which engines and formats a card has comes from `amdgpu`, not from a list of ours. `docs/design/gpu-linux-core/AMD-FAMILIES.md` has the families, and which of them started on a PC with a made-up card.
- **A card whose rings that copy do no job** is not used: the start fails, and the processor draws. Linux says that such a card works.
- **One chip has been tried** (`0x15e7`, 30 Dec 2026): the picture on the built-in panel, the desktop with flips, and films. app_server copies pictures with the card only on graphics 9.3, where that was tested; elsewhere the processor does it.
- **Video** follows the table, or `gpu_maker_video true`. Then programs get the engine that decodes video on cards with VCN 2 or newer. R5 checks each job first (`../linux-layer/amdgpu/r5_amdgpu_video.c`). Older engines get no jobs, and the processor decodes there. A start with video that does not get to its end turns video off, as with Intel.
- **The screen** is AMD's own work too, in the kernel (`Screen.cpp`, `../linux-layer/screen`). app_server reaches it through `/dev/graphics/amd_gpu_<bus, slot, function>` and `r5_screen.accelerant`, behind the same `R5Display.h` as the screens of `radeon_hd`. The main screen is the built-in panel, or else the first one that is there, at its best size. Every other connector is a further screen of app_server, also when nothing is plugged in; a cable that comes or goes is seen within half a second. The screens can go off and on (`B_SET_DPMS_MODE`), and the light of the panel follows `B_SET_BRIGHTNESS`. Not there yet: the sleep of the whole computer.
- **The pointer** is drawn by the card. Moving it waits for nobody: only the last place counts. `hardware_cursor false` gives it back to app_server. (`radeon_hd` has the same setting, off by default there.)
- **Flips** need nothing here. app_server uses them by default on a card of the table with graphics 9.3 and one screen; `gpu_page_flip false` turns them off. While another picture than app_server's own is shown, the kernel's debugger draws in one that nobody sees. That memory is still the picture's: it stays in its place for as long as the debugger has the address.
- **`gpu_maker_screen false`** leaves the screen out. Then the picture stays the one of the computer's firmware, through the driver `framebuffer`: one size, one screen.
- **Safe mode** does not start the screen part either.
- **In the start that fails the screen can stay black**, because the core has taken the screen by then. Restart; the next one has a picture.
- **The log of a start without a picture:** with `gpu_debug true` it goes to the disk once a second until there is a picture, a minute at most (`keep_log()` in `Driver.cpp`), because then somebody turns the power off.
- **Back to `radeon_hd`,** on a card that is not on in the table: turn its driver on again in Device Manager and restart. `amd_gpu` then leaves the card alone.
- **At restart and power off** the card is brought to rest first. `radeon_hd` does that too.
- **Firmware** comes from the package `r5_amd_gpu_firmware` (`distro/gpu-firmware`), which has it for all these cards. Without its files a card does not start: the core stops before it uses the card's engines. The minimum image does not have the package, so there the firmware's picture stays and the processor renders.

`CORES=amdgpu` in the line below builds it. How to put it on a test stick, and what the log then says, is in `AMD-START.md`, "The stick".

## Intel's newest cards

`intel_xe` gives a Lunar Lake, an Arc A or an Arc B card to `xe`, one of Intel's own drivers (`docs/design/GPU-LINUX-CORE.md`, section 18). No other driver of R5 knows these cards, so it has names of its own: the settings file is `intel_xe`, and the nodes are `/dev/gpu/intel_xe/0` and `/dev/sensors/gpu/intel_xe/0`.

- **R5 has no computer with such a card.** It has run on made-up cards in a program on a PC only (`scripts/test-linux-xe.sh`).
- **Do not turn it on yet on a real card.** Of eleven repairs for faults in chips it is not known whether Lunar Lake and Arc B need them (`xe_wa_oob.rules`, the part marked OPEN). What each could do is in section 18, "The list of repairs". Arc A has no such open repair, but Linux itself runs that chip with `i915` and does not promise that `xe` works on it ("Arc A on `xe`").
- **`gpu_maker_core true`** in `/boot/system/settings/kernel/drivers/intel_xe` turns it on.
- **The screen** stays with the driver `framebuffer`, which shows the picture that the computer's firmware left. The driver leaves the card alone when it cannot keep that picture.
- **Build libdrm and Mesa again before it is turned on.** R5's library answers what Mesa asks about these cards since 30 Dec 2026 (`r5_translate_xe.c`), but the packages in the image are older and do not know them. Mesa itself has not run on it yet.
- **Video** is not there yet.

`CORES=xe` in the line below builds it.

## Where it must be

In `add-ons/kernel/drivers/bin`, with a link in `add-ons/kernel/drivers/dev/graphics`. Then R5 loads it when app_server looks for the screen, before it opens it. Later is too late for a screen that uses the old ring of `intel_extreme`.

`LINUX_SRC=<Linux 7.3.11> CORES=i915 scripts/check-linux-layer-haiku.sh -d FOLDER` builds it and leaves it in that folder. The kernel of the Haiku tree that it links against must be built from this repository, or R5 cannot load the driver.
