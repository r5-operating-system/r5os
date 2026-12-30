<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# A driver of R5 with the maker's core

For the proof in `docs/design/GPU-LINUX-CORE.md`, step L2. `intel_gpu` is in the image and on by default for one card, Comet Lake, since 29 Dec 2026 (`CHANGELOG.md`).

`Driver.cpp` is the kernel add-on: it reads the settings, starts the layer and the core, puts R5's shell on top, and gives programs the node. It is the same for every maker. `Intel.cpp` is what only Intel's card needs, and that add-on is called `intel_gpu`. `IntelScreen.cpp` is for the same card with its screens. `Amd.cpp` is for AMD, and that one is called `amd_gpu`. `Xe.cpp` is for Intel's newest cards, and that one is called `intel_xe`. **`amd_gpu` and `intel_xe` have not run on a card yet;** they are at the end of this page, and the rest is about `intel_gpu`.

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

- **On, with video:** Comet Lake GT2, `8086:9b41` (owner, 29 Dec 2026).
- **A card that is not in the list**, or whose row is not on, works as before: the add-on goes away before it looks at the card. An Intel card then draws in software; `radeon_hd` follows its own rules.
- **On** also sets `R5_GPU_CAP_RELEASE`, so app_server uses the card without settings of its own.
- **No step back.** R5's own drawing driver for Intel is gone (`docs/GRAPHICS.md`). `intel_extreme` keeps the screen.
- **When the core does not start**, the processor draws. The log says why, and so does Settings, Display. The add-on leaves the reason in `/boot/system/var/log/intel_extreme-maker-failed`, and takes that file away at the next good start. When the core stops later, Display says that too.
- **Safe mode** does not start a maker's core.
- **`intel_gpu` is in the image,** in the package with the kernel. The build of the image makes it (`scripts/apply-gpu-maker.py` and the Jamfile of `intel_gpu`), against the kernel of that same image. A new kernel, a changed file of R5 or another release of Linux makes jam build it again; a failure stops the build. `check-pre-stick.py` looks at both in the finished image. `amd_gpu` and `intel_gpu_screen` are not in the image.

## Shutdown, and a hang

At restart and power off the card is brought to rest (`shutdown_hook()`), and the next start says in the log how long that took: `r5 previous shutdown: ... gpu at rest in N ms`.

`test/r5-gpu-hang.cpp` is a program that hangs the card on purpose, as a program with a fault does, and looks whether another program goes on. It is not in the image. `check-linux-layer-haiku.sh -d` builds it, and this puts it on a test stick, with the command `gpu-check`:

`GPU_HANG=FOLDER/r5-gpu-hang scripts/plant-m10-stick.sh hang`

The stick uses the `intel_gpu` of the image. A second one in `non-packaged` would start the driver twice: R5 loads the first, and 0.2 s later stops it and starts the other. To test a driver that the image does not have, `OWN_COPY=intel_gpu INTEL_GPU=FOLDER/intel_gpu` in front of the line puts it on the stick and blocks the one of the image. `check-pre-stick.py` refuses an image with two that can both start.

On the stick: start, open Terminal, type `gpu-check`, and do what the last line says. It is three starts: one with four hangs, one after a restart, one after a power off. The answers are in `~/m10/gpu`.

## When something is missing

A step that fails takes back all steps before it. The screen stays, and programs draw in software. The log says why, in one line that starts with `intel_extreme:`.

- Without the files for video (`gpu_maker_video`) there is no H.265, and the rest works. A damaged file, or one that is not on R5's list (`distro/gpu-firmware/firmware.tsv`), counts as missing: the card never gets it. **With a file that the card does not start, there is no drawing on the card until the computer starts again**: `i915` does not go on without a firmware that it tried, because the card could hang. The next start is without video, and the card draws (`VideoStart.cpp`).
- `VideoStart` writes `intel_extreme_video_start` next to the settings before a start with video, and removes it when the core is up. `i915` has then waited for a job on every engine. A file that is still there means that the last start did not end well. Then there is no video until R5 or the firmware has a new version, or somebody turns the setting off for one start. When the file cannot be written, there is no video either. A power cut during the start looks the same as a failure.
- A card that the core cannot use here is refused by its number, before the core looks at it.
- When there is no memory for the thread of a program, its call says `B_NO_MEMORY`. Closing a file and deleting a buffer wait instead, because nobody can be told.
- The computer refuses to sleep while this driver runs.

## Intel, with the screen

`intel_gpu_screen` is a second add-on for Intel. It gives the whole card to Intel's own driver, with the screens (`IntelScreen.cpp`, step L4b). **It has not run on a card yet.** `intel_gpu` above stays for who leaves the screen with `intel_extreme`.

- **On:** `gpu_maker_core true` and `gpu_maker_screen true` in the settings of `intel_extreme`, and the add-on in its place. `intel_extreme` then steps aside by itself. All three drivers ask the same question (`intel_maker_screen.h`), so two of them never have the card. The change works from the next start.
- **How app_server reaches the screen** is the same as with AMD below: `Screen.cpp`, `r5_screen.accelerant`, one screen, the built-in panel first. The node is `/dev/graphics/intel_gpu_<bus, slot, function>`.
- **A start that ends without a picture** happens once. `intel_extreme_screen_start` is written before it, and removed when a screen shows a picture. When it is still there, `intel_extreme` has the card at the next start, and `intel_gpu` draws beside it when that is installed. **In the start that fails the screen can stay black.** Restart. The file has the versions of R5 and of the firmware, as the one for video: with a new one of either it is tried again, once. To try sooner, start once without `gpu_maker_screen true`, or delete that file.
- **For one start:** `gpu_maker_screen_once true` next to it. Then that file stays, so `intel_extreme` has the card at the next start whatever happened. Use this for the first try on a computer: a panel can stay dark while the card counts pictures. The log goes to the disk for a whole minute (with `gpu_debug true`).
- **The card draws too** with `gpu_present true`, `gpu_opengl true` and `gpu_compositor true`. With `gpu_compositor_scanout true` the compositor's Vulkan copy goes straight into what the screen shows, and with `gpu_page_flip true` into a second picture that comes on the screen at the next blank. Both are off without these lines. `i915` keeps the memory of such a picture out of the caches, because the screen does not look in them. On `intel_extreme` the two lines do nothing (#5649).
- **The pointer** is drawn by the card; `hardware_cursor false` lets app_server draw it.
- **On a test stick:** `INTEL_GPU_SCREEN=FOLDER/intel_gpu_screen` in front of the line of `plant-m10-stick.sh hang` above puts it beside `intel_gpu`, off. The command `intel-next screen` turns it on for one start in which the card draws, and `intel-next screen cpu` for one in which the processor draws. `intel-next` then says who has the screen, keeps the log in `~/m10/intel`, and puts the usual settings back: `intel_extreme` has the screen, and the card draws. None of the three changes the engine for video.
- **Safe mode**, and the boot menu's fail-safe video mode, always give the card to `intel_extreme` or to the firmware's picture.
- **Not for** panels on DSI, which some tablets have: the files for them stand on GPL headers. The start ends before the screen is touched. `intel_extreme` has no part for such a panel either, so R5 does not support them; they are too rare (owner, 29 Dec 2026).
- **Costs some battery:** the card and the panel never keep a copy of a picture that stands still (FBC and PSR), because i915 does not hear when the processor draws in it.
- **Not there yet:** what is missing for AMD, and sound over HDMI and DisplayPort (#6461).

`CORES="i915 i915_screen"` in the line at the end builds it, with `intel_gpu` and `r5-gpu-hang`, which the test stick needs too.

## AMD

`amd_gpu` gives the whole card to AMD's own driver, because `radeon_hd` cannot keep the screen beside it (`docs/design/gpu-linux-core/AMD-START.md`). It has the nodes and the settings file of `radeon_hd`, so programs see no difference.

- **Two things turn it on:** `gpu_maker_core true` in `/boot/system/settings/kernel/drivers/radeon_hd`, and a system where `radeon_hd` is turned off (Device Manager, "Turn off driver"). While `radeon_hd` is there, `amd_gpu` leaves the card alone and says so in the log. `radeon_hd` itself is not changed for this.
- **Cards:** every card that `amdgpu` knows, from Vega on. Which engines and formats a card has comes from `amdgpu`, not from a list of ours. Older cards (step L7) start in `amdgpu` too, but R5's library for programs does not answer what Mesa asks about them.
- **No card has been tried.** app_server copies pictures with the card only on graphics 9.3, where that was tested; elsewhere the processor does it.
- **Video** is off until the settings also say `gpu_maker_video true`. Then programs get the engine that decodes video on cards with VCN 2 or newer. R5 checks each job first (`../linux-layer/amdgpu/r5_amdgpu_video.c`). Older engines get no jobs, and the processor decodes there. A start with video that does not get to its end turns video off, as with Intel.
- **The screen** is AMD's own work too, in the kernel (`Screen.cpp`, `../linux-layer/screen`). app_server reaches it through `/dev/graphics/amd_gpu_<bus, slot, function>` and `r5_screen.accelerant`, behind the same `R5Display.h` as the screens of `radeon_hd`. The main screen is the built-in panel, or else the first one that is there, at its best size. Every other connector is a further screen of app_server, also when nothing is plugged in; a cable that comes or goes is seen within half a second. The screens can go off and on (`B_SET_DPMS_MODE`), and the light of the panel follows `B_SET_BRIGHTNESS`. Not there yet: the sleep of the whole computer.
- **The pointer** is drawn by the card. Moving it waits for nobody: only the last place counts. `hardware_cursor false` gives it back to app_server. (`radeon_hd` has the same setting, off by default there.)
- **Flips** need nothing here. app_server uses them with `gpu_page_flip true` and the compositor, both off by default. While another picture than app_server's own is shown, the kernel's debugger draws in one that nobody sees.
- **`gpu_maker_screen false`** leaves the screen out. Then the picture stays the one of the computer's firmware, through the driver `framebuffer`: one size, one screen.
- **A start that ends without a picture** happens once. `Driver.cpp` writes `radeon_hd_screen_start` next to the settings before the start, and removes it when a screen shows a picture and the card counts frames. A file that is still there means that the last start did not get that far. Then AMD's core does not start at all, and the firmware's picture stays. A new version of R5 or of the firmware tries again, and so does one start with `gpu_maker_screen false`. Safe mode does not start the screen part either.
- **In the start that fails the screen can stay black**, because the core has taken the screen by then. Restart; the next one has a picture.
- **The log of a start without a picture:** with `gpu_debug true` it goes to the disk once a second until there is a picture, a minute at most (`keep_log()` in `Driver.cpp`), because then somebody turns the power off.
- **Back to `radeon_hd`:** turn its driver on again in Device Manager and restart. `amd_gpu` then leaves the card alone.
- **At restart and power off** the card is brought to rest first. `radeon_hd` does that too.
- **Firmware** comes from the package `r5_amd_gpu_firmware` (`distro/gpu-firmware`), which has it for all these cards. Without its files a card does not start.

`CORES=amdgpu` in the line below builds it. How to put it on a test stick, and what the log then says, is in `AMD-START.md`, "The stick".

## Intel's newest cards

`intel_xe` gives a Lunar Lake or an Arc B card to `xe`, Intel's own driver for those (`docs/design/GPU-LINUX-CORE.md`, section 18). No other driver of R5 knows these cards, so it has names of its own: the settings file is `intel_xe`, and the nodes are `/dev/gpu/intel_xe/0` and `/dev/sensors/gpu/intel_xe/0`.

- **R5 has no computer with such a card.** It has run on made-up cards in a program on a PC only (`scripts/test-linux-xe.sh`).
- **Do not turn it on yet on a real card.** Of twelve repairs for faults in chips it is not known whether these need them (`xe_wa_oob.rules`, the part marked OPEN). What each could do is in section 18, "The list of repairs".
- **`gpu_maker_core true`** in `/boot/system/settings/kernel/drivers/intel_xe` turns it on.
- **The screen** stays with the driver `framebuffer`, which shows the picture that the computer's firmware left. The driver leaves the card alone when it cannot keep that picture.
- **Build libdrm and Mesa again before it is turned on.** R5's library answers what Mesa asks about these cards since 30 Dec 2026 (`r5_translate_xe.c`), but the packages in the image are older and do not know them. Mesa itself has not run on it yet.
- **Video** is not there yet.

`CORES=xe` in the line below builds it.

## Where it must be

In `add-ons/kernel/drivers/bin`, with a link in `add-ons/kernel/drivers/dev/graphics`. Then R5 loads it when app_server looks for the screen, before it opens it. Later is too late for a screen that uses the old ring of `intel_extreme`.

`LINUX_SRC=<Linux 7.3.11> CORES=i915 scripts/check-linux-layer-haiku.sh -d FOLDER` builds it and leaves it in that folder. The kernel of the Haiku tree that it links against must be built from this repository, or R5 cannot load the driver.
