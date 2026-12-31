<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# The checks at each start

31 Dec 2026, for `docs/design/GPU-LINUX-CORE.md`. The maker's driver can be on for a card that nobody at R5 owns only if R5 notices by itself that the card does not work, and goes back to the processor. A person sees none of this: no window, no message, no setting.

**The worst fault here is a good card that is turned off by mistake.** So R5 makes a difference between proof and suspicion:

- **Proof** turns the maker's driver off at once: the card rendered a wrong picture three times in a row, or the built-in panel says that it does not receive the signal.
- **Suspicion** counts as one: the start never got to its end, the card did not finish the test picture, or the computer was switched off right after the start. Only two in a row turn the driver off. One good start in between clears the count.
- **A check that could not be done** counts as nothing (no memory, no Vulkan driver, a setting).

Off means: the processor renders, and the reason is in the syslog. The card is tried again after a new version of R5 or of the card's firmware, and after somebody set `gpu_maker_core false` for one start.

## What there is, and what is missing

| Piece | What exists | What is missing |
|---|---|---|
| 1. The card is recognised, its rings pass | The core waits for a job on each engine and says so (`kMaker.start()`) | Nothing. A core that fails is a suspicion, because the engines for video may be the cause and the next start is without them (`VideoStart`) |
| 2. The card renders right | `r5_pixels_compare()` from VulkanTeapot, with its own test. `DrawCompare` and `gpu_copy_debug` in app_server, only with `gpu_debug`. `r5-gpu-selftest`, a program for a stick | A small picture at each start: `StartPicture.h` (what is in it, and the judgement) and `SkiaStartCheck.cpp` (the card renders it) |
| 3. The desktop is rendered by the card | `Compositor::OnGraphicsCard()`. Settings asks it through `r5_is_gpu_accelerated()` | Only a line in the log of the driver. Settings stays as it is |
| 4a. The screen shows pictures | The frame counter (`r5_drm_screen_frames()`) | Nothing |
| 4b. The link to the panel | DRM's property for a bad link, which `i915` sets. `amdgpu` does not set it | `r5_drm_screen_link()`, and for AMD the panel's own answer (`r5_amdgpu_link.c`) |
| 4c. The checksum of the pipe | `amdgpu_dm_crc.c` and `intel_pipe_crc.c`, not built | Left out, see below |
| 5. The way back | `radeon_hd_screen_start` for AMD's screens, gone at the first picture, off after one failure. `VideoStart` for video | One mark for every maker that stays until the checks passed (`StartCheck`), and a count. The video mark stays: it has another job |
| 6. A panel that stays dark | Nothing | The same mark stays for three minutes, or until somebody signs in |

## The marks

`StartCheck` keeps two small files next to the settings of the driver. Both have the versions of R5 and of the firmware, and the number of the card (`r5_start_mark.h`). A mark of another card counts for nothing: a stick goes from one computer to the next, and a bad card can be replaced.

- `<driver>_start_try` is written before the core starts. It is still there at the next start only when this one did not pass.
- `<driver>_screen_start` is written as well when that file was there already. It says "do not try again". It is the file that AMD's driver had, so everything that reads or removes it keeps working.

A start that passes removes both.

Two add-ons are for one Intel card: `intel_gpu_screen` with the screens, the usual one, and `intel_gpu` beside `intel_extreme`. Each has files of its own, or a bad start of one would turn off the other. Those of `intel_gpu_screen` begin with `intel_extreme_screen`. `intel_extreme` reads its second file too, and takes the card back when it is there.

Both have the same core, so a fault in the engines goes along from one to the other. The second start of `intel_gpu_screen` without a good end therefore counts for `intel_gpu` as well: that one then has one try, not two. A start that froze does not say how far it came, so it counts. It does not count when the built-in panel received no signal, because then only the screen was wrong. A good start of either takes it back (`StartCheck::_CountForNext()`).

Somebody who turned `intel_gpu` off in Device Manager, or in the boot menu, does not get the same core back through `intel_gpu_screen`: `intel_extreme` then has the card, and the processor renders. Turning `intel_gpu` on again brings both back.

With `gpu_maker_screen_once true` a start is the only one. The second file is then written before the core starts, and nothing in that start removes it. `intel_gpu_screen` also writes it at once when `i915` refuses the card by its number, because a second try has no use.

**A disk that is full or cannot be written.** A core that has the screens does not start then. The picture of the computer's firmware stays, the processor renders, and the log says why. Without a mark nothing would stop a card that leaves the screen dark: it would do that at every start, and nobody could reach the disk to repair it. Losing the card for one start is the smaller harm. It counts as nothing: once there is room again, the next start is an ordinary one, and what was counted before stays. A core that only renders starts without a mark, because the screen does not depend on it.

When does a start pass? Never after a wrong picture, a hang or a bad link, or while the test picture is still being made. Otherwise after one of these:

- somebody signed in, and the desktop of that person is on the screen. Nobody types a name and a password on a dark panel. This also overrules a bad link and a screen that counted no frames;
- three minutes went by, and the screen counts its frames;
- the computer restarted or went off in order;
- the core runs, app_server found no connector with a screen, and the card rendered the test picture, or a desktop is there that the processor or another card renders. Nobody can see anything then, so such a computer is switched off with the button, and that must not count. Without a screen app_server gives the screens back before the test picture. The mark stays until that picture is done, so a card that freezes the computer in it is not tried at every start. This rule does not hold for a card with a built-in panel that was not found.

## What a person loses when a card does not pass

There is one way for every card that AMD's driver is on for (owner, 31 Dec 2026): AMD's driver, and when it does not pass, the processor renders on the picture of the computer's firmware, from the third start on. `radeon_hd` never takes such a card, also not for the screen alone. It stays for the cards from before GCN.

- **GCN 1 and 2** (2012 to 2015): the choice of resolution, which `radeon_hd` did give there. The picture has the one size that the firmware chose, until a new version of R5 or of the firmware tries again.
- **Newer AMD cards:** nothing of that kind. `radeon_hd` gave them the firmware's picture too, except on `0x15e7`, where it had modes of its own.
- **Intel:** nothing of that kind. `intel_extreme` has the screen from the third start on, with its own sizes, and `intel_gpu` lets the card render beside it when that passes its own checks.

### What a person sees in a bad start

This is about a core that has the screens too: AMD's, and since 31 Dec 2026 Intel's `intel_gpu_screen`.

| Start | What happens | The screen |
|---|---|---|
| 1 | The core starts and fails | It depends on how far it came. Before `amdgpu` takes the screens, for example when a firmware file is missing: the firmware's picture stays, and the processor renders. After that: **dark, until the computer is switched off** |
| 2 | The last try. Video is off now when start 1 failed with it. When the fault was in there, this start is good | As start 1 |
| 3 and later | The core does not start with the screens. On Intel `intel_gpu` starts it in start 3 without them, as its last try | AMD: the firmware's picture; the processor renders. Intel: `intel_extreme` has the screen. When the fault is in the engines, start 3 can freeze too; from start 4 on the processor renders |

A start in which the core runs and the card renders a wrong picture is not dark: the core keeps the screens and the processor renders.

**Why the picture does not come back in the same start** (read in Linux 7.3.11 on 31 Dec 2026, not tried on a card):

- **Testing the engines before the screens** would need another order in `amdgpu`, which R5 does not change. The cards that it finds by reading them (Vega and newer) start their screens before the engines (`amdgpu_discovery_set_ip_blocks()`). The older ones test the engines first (`si.c`, `cik.c`, `vi.c`). There a dead engine can leave the firmware's picture on; nobody has seen that.
- **Keeping the screens without the engines,** as `i915` can, is not possible for most faults: when an engine does not answer its first test, `amdgpu` ends its whole start (`amdgpu_device_ip_hw_init_phase2()`). What is left is the later test with a job. When no engine that copies passes that one, `amdgpu` still fills and moves the pictures for the screen with that engine, and on a card with more than one of them opening the card runs into a NULL pointer. So R5 stops the core there as well.

## Two cards

Which cards get a driver at all is in section 16 of `../GPU-LINUX-CORE.md`: an AMD card is left alone when a card of another maker shows the firmware's picture. This is about two that both run.

app_server renders with one card and shows its pictures on one card. The other gets no picture, and nothing says that it is bad: it passes after three minutes or at a restart. What app_server says about the test picture has the number of the card that Vulkan rendered with, and every driver gets it, so a wrong picture never turns off the other card. Two cards with the same number cannot be told apart. Which card app_server takes first for the screens was not looked into, and the rules above do not depend on it.

## How a dark panel is told apart from other ways to go off

| What happened within three minutes, before anybody signed in | Counts |
|---|---|
| The power button was held until the computer went off | Yes: the mark is still there |
| The power button was pressed, and is set to shut down without asking | Yes: `power_daemon` tells the driver |
| The power button was pressed, and somebody answered the question on the screen | No: that person saw the screen |
| A restart, an update, "Power off" in a menu | No: the shutdown hook removes the mark |
| A battery that ran empty and shut the computer down | No, for the same reason |
| A plug that was pulled, or a battery that died at once | Yes. The driver cannot see the difference with a held button. That is why it takes two in a row, without a sign-in between |

Closing the mark at shutdown needs one more `sync()`, because the hooks run after the first one. The hook of the check comes before the one that brings the card to rest.

**Sleep** does not end a start and does not count as one. The question whether the card can sleep (`sleep_check()`) does not ask the start check, so a computer can also sleep in the first three minutes. The files stay as they are then. After a wake without a picture the kernel restarts the computer (`r5_sleep_restart()`). That is a restart in order, with the shutdown hooks, so it does not count against the card: the kernel itself remembers that the wake failed, and does not let the computer sleep any more. Only a computer that freezes in the sleep, or that somebody switches off, in the first three minutes and before a sign-in, counts as one bad start.

## The test picture

It has 64 by 64 pixels: a background, four rectangles, one half see-through, and an image in which every pixel has another colour. That covers a clear, a fill, a blend, an upload, a texture and the copy back to memory. All edges are on whole pixels and nothing is scaled, so the processor knows each pixel exactly, and a difference in how a card smooths an edge cannot fail a good card. The processor's picture is calculated; it does not come from a second renderer. A channel may be 4 off, and 1 % of the pixels may be wrong, as in VulkanTeapot.

app_server asks only a card that has the maker's driver. R5's own `radeon_hd` does not know these questions, so nothing would be remembered, and that driver stays as it is.

The card renders it with the Skia and the Vulkan device of the compositor, into an image that is never shown, before the first frame of the desktop. After a wrong picture it is done again, three times in all. When it fails, this same start already goes on with the processor, by the step that app_server takes after a lost card. The driver then answers every program that the card is lost, so they use the processor too, and Display says "Stopped until the next start" as it does today.

## The link

After each new mode the driver asks the built-in panel over its control line whether it has every lane of the signal. A panel gets two seconds to say yes. When a later mode works, the verdict is taken back. On AMD the panel is asked also when `amdgpu` calls the link not active: that is how a failed training looks, and the picture is sent all the same. A panel that does not answer the question at all counts as nothing. An external screen is not asked: a cable or a dock can be the cause. R5 has the panel's self refresh off on AMD, so a panel that sleeps cannot look like one without a signal.

## The checksum says too little

AMD's hardware can give a checksum of what goes out of the pipe. Read in `amdgpu_dm_crc.c`:

- it is a checksum of pixels after the colour and dither steps. R5 cannot calculate what it should be, so there is nothing to compare it with, only that it changes between two pictures;
- that the pipe runs is what the frame counter says already, and the picture is what check 2 looks at. The checksum says nothing about the panel behind it;
- the panel's own checksum ("dprx") has the same problem;
- turning it on changes the dithering of the picture that is shown.

So it is left out. `intel_pipe_crc.c` was not read for this. The same first two points hold for every checksum of a pipe.

## What it costs

- Per start: two small writes with `fsync()`, and one removal. As today for AMD, new for Intel.
- The test picture: one upload, one render job and one copy back of 16 KB. The first start of a new version also compiles its few shaders. app_server writes the time in the log. **It is not measured on a card yet.**
- A good link: one read over the control line for each new mode. A bad one: two seconds, once per mode.
- A card that hangs in the test picture: up to 20 seconds with the start picture on the screen, once or twice in the life of that version.

## What changes for a person

- Before this, a start with AMD's screens that froze was not tried again. Now it is tried once more, so such a computer freezes twice, not once. That is the price for not turning off a good card after one power cut.
- On Intel nothing kept a card off that froze in the start. Now two bad starts do, and three when the fault is in the engines (`intel_gpu` has one try after `intel_gpu_screen`).
- On Intel a bad start can leave the screen dark, as on AMD, because Intel's own driver has the screens since 31 Dec 2026. Before, `intel_extreme` kept the picture in every start.
- A computer that is held off with the button twice in a row at the sign-in screen loses the card until the next version of R5. The syslog says so.

## An update while the computer runs

An update puts the new files of the drivers in place at once, and the computer restarts later. Haiku's kernel loads a driver again as soon as its file changed and nothing uses it, so after a crash of app_server in between. `intel_gpu_screen` would then stop, and not take the card a second time: no driver, and a dark screen until the restart. The new file is also for the kernel that comes with it, not for the one that runs. So these drivers ask the kernel to stay (`r5_driver_stays` in `Driver.cpp`, read by `legacy_drivers.cpp`), and the new file is for the next start.

## Not covered

- A dark panel of which the card and the panel say all is well, on a computer that is left on for more than three minutes.
- A picture that is right in memory and wrong on the screen.
- A card that breaks after the start. The reset after a hang is for that.
