<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# A driver of R5 with the maker's core

For the proof in `docs/design/GPU-LINUX-CORE.md`, step L2. `intel_gpu_screen`, `intel_gpu` and `amd_gpu` are in the image, and on by default for the cards that they know (below). Each has run on one real card.

`Driver.cpp` is the kernel add-on: it reads the settings, starts the layer and the core, puts R5's shell on top, and gives programs the node. It is the same for every maker. `IntelScreen.cpp` is for Intel's cards with their screens, and that add-on is called `intel_gpu_screen`: **the usual one for an Intel card.** `Intel.cpp` is for the same cards beside `intel_extreme`, which then has the screen; that one is called `intel_gpu`. `Amd.cpp` is for AMD, and that one is called `amd_gpu`. `Xe.cpp` is for Intel's newest cards, and that one is called `intel_xe`. `amd_gpu` and `intel_xe`, which has not run on a card yet, are at the end of this page; the rest is about Intel's two.

**Programs see one driver.** The nodes have the name of `intel_extreme` (`/dev/gpu/intel_extreme/0`, `/dev/sensors/gpu/intel_extreme/0`), and the settings are in its file, whichever of the three has the card. So no program and no page of Settings has to know about it. `intel_gpu` takes only the rendering side, through `intel_extreme_share.h`.

| Setting, in `/boot/system/settings/kernel/drivers/intel_extreme` | What |
|---|---|
| `gpu_maker_core true` | Turns it on for a card that is not on by default (below). `false` is the same as no line: it does not turn a card off that is on |
| `gpu_maker_video` | `true` names the engines for video too, and asks `i915` to load the firmware that H.265 needs. With `false` nothing of that is there. Without this line `r5_gpu_maker.h` decides |
| `gpu_maker_screen false` | `intel_extreme` has the screen, and `intel_gpu` renders beside it. To compare, on a test stick; no page of Settings has it |
| `gpu false` | Turns all of the GPU off, also where a maker's core is on by default. `intel_extreme` has the screen, and the processor renders |
| `gpu_sensors false` | No node for sensors |
| `gpu_debug true` | The core's own messages and every refused call go to the log. Without it there are only R5's own sentences |

## On by default, per card

A maker's core is on for every card that it knows, except the families that `r5_gpu_maker.h` (`distro/graphics/headers/private/r5gpu`) turns off, each with its reason (owner, 31 Dec 2026). `docs/design/GPU-LINUX-CORE.md`, section 16, has the list.

- **Only two cards have run on a real computer:** Comet Lake GT2, `8086:9b41`, and Barcelo, `1002:15e7`, there with the screens too. Whether another card works, the checks at each start have to show.
- **What a core knows** is in `r5_gpu_cards.h`, by PCI number. `scripts/gpu-cards.py write` makes it from the maker's own tables, and `apply-gpu-maker.py` stops the build when another release of Linux, or a new row in `intel_extreme` or `intel_gart`, gives something else. A new family is on until somebody puts it in `r5_gpu_maker.h`; `scripts/test-gpu-maker.cpp` fails until it is looked at.
- **A card that is off** works as before: the add-on goes away before it looks at the card. An Intel card then renders in software; `radeon_hd` follows its own rules.
- **Video** is on for every Intel card that is on, and on AMD from VCN 2 on.
- **On** also sets `R5_GPU_CAP_RELEASE`, so app_server uses the card without settings of its own.
- **No step back.** R5's own rendering driver for Intel is gone (`docs/GRAPHICS.md`). `intel_extreme` is still there for the screen: of the cards that are off, and of a card on which Intel's own driver did not pass its start.
- **When the core does not start**, the processor renders. The log says why, and so does Settings, Display. The add-on leaves the reason in `/boot/system/var/log/intel_extreme-maker-failed`, and takes that file away at the next good start. When the core stops later, Display says that too.
- **Safe mode** does not start a maker's core.
- **`intel_gpu`, `intel_gpu_screen` and `amd_gpu` are in the image,** in the package with the kernel. The build of the image makes them (`scripts/apply-gpu-maker.py` and `MakerDriver.jam`), against the kernel of that same image. A changed file of R5, a changed header of Haiku or another release of Linux makes jam compile the driver again; a new kernel only links it again. A failure stops the build. `check-pre-stick.py` looks at them in the finished image.

## The checks at each start

R5 looks at each start whether the card works, and turns the maker's driver off when it does not: `docs/design/gpu-linux-core/START-CHECKS.md`. `StartCheck.cpp` decides and keeps two small files next to the settings, `<driver>_start_try` and `<driver>_screen_start`. `StartWatch.cpp` tells it what happens: the first picture, the link to the panel, the test picture of app_server, somebody who signs in, a shutdown. A start that did not pass is tried once more, and after the second one the core stays off. A wrong picture, or a built-in panel without a signal, turns it off at once. A new version of R5 or of the firmware tries again, and so does one start with `gpu_maker_core false`. In the log these lines have `start check`.

## Shutdown, and a hang

At restart and power off the card is brought to rest (`shutdown_hook()`), and the next start says in the log how long that took: `r5 previous shutdown: ... gpu at rest in N ms`. Programs still run then, so the screens and the shell are closed first. The start check has a hook of its own (`StartWatch.cpp`). It is registered after that of the card, and the kernel calls the newest first, so the mark of a good start is gone from the disk before the card stops. The check needs nothing of the card there. When a call does not end within five seconds, that line has `gpu: a call ... does not end` too, and the card goes to rest anyway.

`test/r5-gpu-hang.cpp` is a program that hangs the card on purpose, as a program with a fault does, and looks whether another program goes on. It is not in the image. `check-linux-layer-haiku.sh -d` builds it, and this puts it on a test stick, with the command `gpu-check`:

`GPU_HANG=FOLDER/r5-gpu-hang scripts/plant-m10-stick.sh hang`

The stick uses the drivers of the image, and no setting turns them on: it tests what every R5 does. With a second one in `non-packaged` nobody knows which one runs: R5 keeps the first that it loads until the computer starts again. To test a driver that the image does not have, `OWN_COPY=intel_gpu_screen INTEL_GPU_SCREEN=FOLDER/intel_gpu_screen` in front of the line puts it on the stick and blocks the one of the image (`intel_gpu` with `INTEL_GPU` in the same way). `check-pre-stick.py` refuses an image with two that can both start.

On the stick: start, open Terminal, type `gpu-check`, and do what the last line says. It is three starts: one with four hangs, one after a restart, one after a power off. The answers are in `~/m10/gpu`.

## When something is missing

A step that fails takes back all steps before it. The screen stays, and programs render in software. The log says why, in one line that starts with `intel_extreme:`.

- Without the files for video (`gpu_maker_video`) there is no H.265, and the rest works. A damaged file, or one that is not on R5's list (`distro/gpu-firmware/firmware.tsv`), counts as missing: the card never gets it. **With a file that the card does not start, there is no rendering on the card until the computer starts again**: `i915` does not go on without a firmware that it tried, because the card could hang. The next start is without video, and the card renders (`VideoStart.cpp`).
- `VideoStart` writes `intel_extreme_video_start` next to the settings before a start with video (`intel_gpu_screen` has its own, `intel_extreme_screen_video_start`), and removes it when the core is up. `i915` has then waited for a job on every engine. A file that is still there means that the last start did not end well. Then there is no video until R5 or the firmware has a new version, or somebody turns the setting off for one start. When the file cannot be written, there is no video either. A power cut during the start looks the same as a failure.
- A card that the core cannot use here is refused by its number, before the core looks at it.
- When there is no memory for the thread of a program, its call says `B_NO_MEMORY`. Closing a file and deleting a buffer wait instead, because nobody can be told.
- The computer refuses to sleep while `intel_gpu` runs. `intel_gpu_screen` can sleep (next section), and so can `amd_gpu` with most cards.

## Intel, with the screen

`intel_gpu_screen` gives the whole card to Intel's own driver, with the screens (`IntelScreen.cpp`, step L4b). It ran on one real card, `8086:9b41`, on 30 and 31 Dec 2026: the built-in panel and an HDMI screen together, other sizes and back, and the card's sleep four times. The computer itself did not sleep yet.

- **On** without a setting, for every Intel card that `r5_gpu_maker.h` has on (owner, 31 Dec 2026). `gpu_maker_core true` turns it on for another card.
- **One driver has the card.** All three ask the same question (`intel_maker_screen.h`), so the order in which the kernel loads them makes no difference; `scripts/test-intel-one-driver.cpp` tries all orders. When a card of another maker shows the firmware's picture, `intel_extreme` has the screens of the Intel card, with `intel_gpu` beside it (`r5_gpu_picture.h`). A change of a setting works from the next start.
- **How app_server reaches the screen** is the same as with AMD below: `Screen.cpp`, `r5_screen.accelerant`. The node is `/dev/graphics/intel_gpu_<bus, slot, function>`.
- **A bad start** is found by the checks above, and gets one more try. `intel_gpu_screen` has files of its own for that, `intel_extreme_screen_start_try` and `intel_extreme_screen_screen_start`. With the second one there, `intel_extreme` has the card from the next start on, and `intel_gpu` renders beside it. **In a start that fails the screen can stay black.** Restart. Neither of the other two drivers takes the card in that start, because Intel's core may have left it half set up. A card that the core refused by its number is free at once, and there is no second try. With a new version of R5 or of the firmware it is tried again. To try sooner, start once with `gpu_maker_screen false`, or delete both files. Nothing on the screen tells about it; the log does. When the engines do not start and the screens do, the driver has no node for programs. Then it does not hear that somebody signed in, and such a start passes after three minutes or at a restart.
- **For one start:** `gpu_maker_screen_once true`. Then the second file is there before the core starts and stays, so `intel_extreme` has the card at the next start whatever happened. Use this for the first try on a computer: a panel can stay dark while the card counts pictures. The log goes to the disk for a whole minute (with `gpu_debug true`).
- **The card renders the desktop,** films and 3D. The compositor's Vulkan copy goes straight into what the screen shows (`gpu_compositor_scanout`), with one screen into a second picture that comes on the screen at the next blank (`gpu_page_flip`). Both are on by default here, and `false` turns one off. `i915` keeps the memory of such a picture out of the caches, because the screen does not look in them. On `intel_extreme` they are off (#5649).
- **The pointer** is shown by the card; `hardware_cursor false` lets app_server render it.
- **Sizes:** the list of a screen has every size and rate that it says itself. A built-in panel says only one size, and `i915` lists only that one, but it accepts a smaller picture and makes it as large as the panel. So `r5_drm_screen.c` adds the usual smaller sizes to a built-in panel, for every maker (`amdgpu` lists some itself). A size of another shape has black bars.
- **On a test stick** (`plant-m10-stick.sh hang`): `intel-next extreme` gives one start to `intel_extreme`, to compare, and `intel-next cpu` is one in which the processor renders. `intel-next` then says who has the screen, keeps the log in `~/m10/intel`, and puts the usual settings back. After a start that did not pass, `intel-next again` lets Intel's driver try once more.
- **Streaks (#5649):** `intel-next streaks` is one start in which `test/r5-screen-test.cpp` finds out by itself where old picture stays. It needs the driver for a test (`OWN_COPY` and `INTEL_GPU_SCREEN` above). See "The test for streaks" below.
- **The card's sleep on a test stick:** `intel-next sleep`, with the driver for a test too, is one start in which only the card goes to sleep and wakes up, four times: with the steps for S0ix, for S3, and both once more. The computer stays on, because R5 on a USB disk does not sleep (#5941). It keeps the card's power in both, so what S3 does to a card without power is not seen. After it `intel-next` gives the answer.
- **Sleep**, when the computer has it turned on (`docs/POWER.md`, section 6). The card slept and woke four times in a test; a whole computer did not yet. The driver waits for the last job, 5 seconds at most, and holds back every call of app_server. Then `i915` does its own steps: it turns the screens off, and after the wake it shows the same picture in the same mode with the same light. The log says `to sleep after`, `awake after` and whether a screen shows pictures then.
  - The computer stays awake, and says why, when a job does not end or when the card was given up after a hang.
  - When a picture was on the screen before and none moves after the wake, the computer restarts. When only the engines do not come back, the picture does, and programs render in software.
  - In S0ix the card stays in D0, where Linux uses D3hot: the PCI bus manager leaves every graphics card on. What that costs is not measured.
  - When the screen was already off before the sleep, nobody can say whether it works until app_server turns it on. The log says `it was off before`.
- **Safe mode**, and the boot menu's fail-safe video mode, always give the card to `intel_extreme` or to the firmware's picture.
- **Not for** panels on DSI, which some tablets have: the files for them stand on GPL headers. The start ends before the screen is touched. `intel_extreme` has no part for such a panel either, so R5 does not support them; they are too rare (owner, 29 Dec 2026).
- **Costs some battery:** the card and the panel never keep a copy of a picture that stands still (FBC and PSR), because i915 does not hear when the processor renders in it.
- **Not there yet:** what is missing for AMD, and sound over HDMI and DisplayPort (#6461).

`CORES="i915 i915_screen"` in the line at the end builds it for a test, with `intel_gpu` and `r5-gpu-hang`, which the test stick needs too.

### The test picture for HDR

`gpu_hdr_test true` shows a test picture in HDR (`HDRTest.cpp`, step H2 of `docs/design/HDR.md`). The line goes in the settings `radeon_hd` for `amd_gpu`, and `intel_extreme` for `intel_gpu_screen`, in `/boot/system/settings/kernel/drivers`. It is off without that line. **It has not run on a card yet.**

It comes once for each time that the settings are written. The file `radeon_hd_hdr_test` or `intel_extreme_screen_hdr_test` next to them says that it was tried, and is there before the screen changes, so a dark picture does not come back at the next start. To see the test again, save the settings again or remove that file, and restart.

It comes half a minute after the last change of the screens or after sleep, and not before the start has passed its checks (somebody signed in, or three minutes), so it never counts against the driver. It lasts ten seconds, on the first screen that can show HDR. The desktop stands still meanwhile and then comes back by itself; the screen can go black for a moment at both changes. When that fails, the main screen comes back alone with app_server's own picture. The pointer is much too bright during the ten seconds. That is expected: its picture is not made for HDR yet. In safe mode this driver is not loaded, so there is no test either. A driver that is built with `R5_SCREEN_TEST` does not show it.

From the top the picture has:

- five greys, of 100, 203, 400, 600 and 1000 cd/m2. On a panel that cannot do the last ones they look the same;
- a grey that rises evenly. With 8 bits it has steps;
- red, green and blue, each as an ordinary screen has it and next to it the strongest of BT.2020.

In the middle part of the ten seconds the light of a built-in panel goes to half and back. The lines in the log start with `radeon_hd: HDR test:` or `intel_extreme: HDR test:`. They say how long each change took, how many bits for each colour go to the screen (0: the driver does not say it), how many frames the card counted, and whether the light could be set.

### The test for streaks

A driver for a test stick has one more node, `/dev/misc/r5_screen_test`, with `gpu_screen_test true` (`ScreenTest.cpp`, `../linux-layer/i915_screen/r5_i915_measure.c`). It is compiled in with `R5_SCREEN_TEST`, which the build of the image never sets. `r5-screen-test` holds the screen with it, for at most 95 seconds. The driver gives the screen back when the program ends in whatever way, when a new mode is set, or after twenty seconds without a call.

The program lets the card compose a picture into a back buffer, copies that to a picture for the screen, shows it, and reads the CRC of the pipe: what the screen really gets. The right CRC comes from the same picture written by the processor. First it checks that one wrong pixel gives another CRC. Then it copies in several ways.

Three ways get 100 pictures each, in turns of 20, so that all three are measured on the same warm or cold card. For these it reads only the first frame and the frame that stays:

- **"compute, as app_server now":** the Mesa of this start. The log says at the top whether that has the repair, which is in `mesa_anv-26.3.2-17` and newer.
- **"compute, before the repair":** the same copy, while entry 0 of the MOCS table has the values of entry 1. The repaired Mesa writes by entry 0, so it then writes as the old one did.
- **"before, entry 63 without a cache":** the same, and what the L3 writes out does not go to the last cache.

The lines that start with ANSWER say what that means. When the old way is wrong fewer than five times, that can be chance, and the test says nothing about the repair.

The other ways were settled on 30 December 2026 and get four rounds. For these it reads the CRC after five steps. The number behind each step is how often it was right:

| The first step that is right every time | Where the new picture was |
|---|---|
| copied | nowhere else: this way is good |
| waited | somewhere for less than a second; it came by itself |
| card emptied | in the caches of the card itself |
| written back | in the last cache, that card and processor share |
| copied again | still in the back buffer: the card had read old data there |
| none | no cache: the copy does not write it, or the plane does not read it |

"Wrong for a moment" counts the times that the first frame was wrong and the ones after it right. "Not steady" counts the CRCs that kept changing for 20 frames; those count as not right. Between two rounds all caches are written back, so that one copy cannot spoil the next.

And between the ways:

- **"The processor, from the back" is right and "compute, as app_server now" is not:** the back buffer and Intel's screen code are good, and the copy by the card is the fault. Both wrong: it is in the screen code or in the pictures for the screen.
- **3D, a shader, the blitter:** which part of the card can copy well.
- **"Before, without L3" is right and "before the repair" is not:** the write goes wrong in the card's L3. **"Before, entry 63 without a cache" is right too:** what the L3 writes out goes to the last cache by entry 63 of the MOCS table, whatever the page table says.
- **STOPPED:** the card did not get the MOCS table that was asked for, or not its own one back. The card reads its table after each change, in every program that renders. The test ends then, because the rest would say nothing.
- **All right:** the fault did not show in this test. That is no proof that it is gone.

The blitter reads from uncached memory and not from the back buffer, because only pictures for a screen have a number in the driver. "THE BACK BUFFER IS WRONG" means that the processor found something else there than what was composed. The log also has the MOCS table of every program that renders, the private PAT, the entries in the page tables, and the registers of the plane, the pointer, FBC, PSR and underruns.

## AMD

`amd_gpu` gives the whole card to AMD's own driver, because `radeon_hd` cannot keep the screen beside it (`docs/design/gpu-linux-core/AMD-START.md`). It has the nodes and the settings file of `radeon_hd`, so programs see no difference.

- **One driver for each card, by one table.** `r5_gpu_maker.h` says for which cards `amd_gpu` is on without a setting. `radeon_hd` reads the same table and never takes such a card.

  | | A card that is on in the table | Any other AMD card |
  |---|---|---|
  | A normal start | `amd_gpu` | `radeon_hd` |
  | `gpu false`, or safe mode | Neither: the firmware's picture, and the processor renders | `radeon_hd` for the screen, by its own rules |
  | The last start showed no picture | Neither, as above, until R5 or the firmware has a new version | `radeon_hd` |
  | `gpu_maker_core true` | `amd_gpu`: nothing changes | `radeon_hd`, and the log says why; with `radeon_hd` turned off in Device Manager, `amd_gpu` |

  `gpu_maker_core false` turns nothing off, and no setting brings `radeon_hd` back on a card of the table. In a computer with two cards of AMD, `amd_gpu` takes the one that shows the firmware's picture, or else the first. With one card of each kind, each driver has its own. When a card of another maker shows the firmware's picture, as in a laptop with an Intel processor and a small AMD chip, the AMD card is not used by default; `gpu_maker_core true` turns it on (`Tested.cpp`). With both drivers on, the nodes for programs are then those of `amd_gpu`, and the other card has a screen but no GPU for programs.
- **What a person loses when a card does not pass:** on GCN 1 and 2 the choice of resolution, which `radeon_hd` gave there, until the next version of R5 or of the firmware tries again. On newer cards `radeon_hd` showed the firmware's picture too, except on `0x15e7`. `radeon_hd` stays for the cards from before GCN, which `amdgpu` does not take.
- **Cards:** every card that `amdgpu` knows, from GCN 1 (2012) on. Which engines and formats a card has comes from `amdgpu`, not from a list of ours. `docs/design/gpu-linux-core/AMD-FAMILIES.md` has the families, and which of them started on a PC with a made-up card.
- **A card whose rings that copy do no job** is not used: the start fails, and the processor renders. Linux says that such a card works.
- **One chip has been tried** (`0x15e7`, 30 Dec 2026), and all the others are on without that: the picture on the built-in panel, the desktop with flips, and films. app_server copies pictures with the card only on graphics 9.3, where that was tested; elsewhere the processor does it.
- **Video** follows the table, or `gpu_maker_video true`. Then programs get the engine that decodes video on cards with VCN 2 or newer. R5 checks each job first (`../linux-layer/amdgpu/r5_amdgpu_video.c`). Older engines get no jobs, and the processor decodes there. A start with video that does not get to its end turns video off, as with Intel.
- **The screen** is AMD's own work too, in the kernel (`Screen.cpp`, `../linux-layer/screen`). app_server reaches it through `/dev/graphics/amd_gpu_<bus, slot, function>` and `r5_screen.accelerant`, behind the same `R5Display.h` as the screens of `radeon_hd`. The main screen is the built-in panel, or else the first one that is there, at its best size. Every other connector is a further screen of app_server, also when nothing is plugged in; a cable that comes or goes is seen within half a second. The screens can go off and on (`B_SET_DPMS_MODE`), and the light of the panel follows `B_SET_BRIGHTNESS`.
- **Sleep**, when the computer has it turned on (`docs/POWER.md`, section 6), works as for Intel above, with `amdgpu`'s own steps. Not tested on a computer yet. Some cards refuse, and the reason says "from S3" or "from S0ix": Vega in S3, and a processor whose power controller the kernel does not know in S0ix. The table and the reasons are in `docs/design/gpu-linux-core/AMD-START.md`.
- **The pace:** with one screen app_server waits for the card's own interrupt at each blank (`R5_SCREEN_WAIT_BLANK`), and Intel's screens do the same. The log says `r5_screen: retrace: from the card's interrupt`. With more screens it goes by the clock. `display_retrace false` turns this off; app_server then goes by the clock.
- **The pointer** is shown by the card. Moving it waits for nobody: only the last place counts. `hardware_cursor false` gives it back to app_server. (`radeon_hd` has the same setting, off by default there.)
- **Flips** need nothing here. app_server uses them by default on a card of the table with graphics 9.3 and one screen; `gpu_page_flip false` turns them off. While another picture than app_server's own is shown, the kernel's debugger renders in one that nobody sees. That memory is still the picture's: it stays in its place for as long as the debugger has the address.
- **`gpu_maker_screen false`** leaves the screen out. Then the picture stays the one of the computer's firmware, through the driver `framebuffer`: one size, one screen.
- **Safe mode** does not start the screen part either.
- **In a start that fails the screen can stay black**, because the core has taken the screen by then. That can happen twice. In the third start an AMD card has the firmware's picture, and on an Intel card `intel_extreme` has the screen. `intel_gpu` beside it, with the same engines, then has one try and not two. `docs/design/gpu-linux-core/START-CHECKS.md` has what happens in each start.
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
