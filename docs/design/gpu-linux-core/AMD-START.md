# What amdgpu needs to start on the AMD test computer

For step L5 of `docs/design/GPU-LINUX-CORE.md`. Read on 29 Dec 2026 in Linux 7.3.11, in files with a free licence only. The first start on a card was on 29 Dec 2026, and its screen stayed black ("The black screen" below). Paths are below `drivers/gpu/drm/amd/amdgpu/` unless they say otherwise. The chip is Renoir's family: graphics 9.3.0, `0x15e7`, `0x1636`, `0x1638` and `0x164c` (`amdgpu_drv.c`).

## State of the build

On 29 Dec 2026 `amdgpu`, with its screen code, compiles with Haiku's compiler: 966 files, 11.6 MB of code, no file refused for its licence, no name missing in R5's kernel. It is connected to R5's shell (`distro/graphics/linux-layer/README.md`), and there is an add-on for it, `amd_gpu` (`distro/graphics/gpu-driver/README.md`).

## Firmware

`amdgpu` takes the names of `green_sardine` for this chip, except for `0x1636` and `0x164c`, which are `renoir` (`amdgpu_device_init_apu_flags()` in `amdgpu_device.c`, `amdgpu_ucode_legacy_naming()` in `amdgpu_ucode.c`).

| File `green_sardine_…` | For | Asked for in | In R5 |
|---|---|---|---|
| `ce`, `pfp`, `me`, `mec`, `rlc` | Drawing and calculating | `gfx_v9_0.c` | Yes |
| `mec2` | Not asked for on 9.3.0 | `gfx_v9_0_load_mec2_fw_bin_support()` | Yes |
| `asd`, `ta` | The security processor | `psp_v12_0_init_microcode()` | In the package |
| `sdma` | The copy engine | `sdma_v4_0.c`, `amdgpu_sdma.c` | In the package |
| `vcn` | Video | `amdgpu_vcn_early_init()` | In the package |
| `dmcub` | The screen, only with the screen code | Display Core | Yes |

A missing file stops the whole start: `amdgpu_ucode_request()` answers `-ENODEV`, and only `-ENOENT` lets the start go on without that part (`amdgpu_device.c`, the loop over `early_init`). So the four are needed. The video part can be left out with `ip_block_mask`, but then its power is not managed either; that has not been looked at.

**The licence of the four** (looked up on 29 Dec 2026 in linux-firmware, branch `main`; nothing was downloaded into R5):

| | |
|---|---|
| Project | linux-firmware, `gitlab.com/kernel-firmware/linux-firmware`, section "Driver: amdgpu - AMD Radeon" of its `WHENCE`, which lists all four by name |
| Licence | `LicenseRef-LICENSE.amdgpu` ("Redistributable. See LICENSE.amdgpu for details"), text in `LICENSES/LICENSE.amdgpu` |
| Copyright | Advanced Micro Devices, Inc., 2024 |
| Allowed | To install, copy and pass on, free of charge, in binary form only |
| Asked | The copyright notice, the permission and the disclaimers go with it, in the documentation or other materials. No reverse engineering, decompiling or disassembling. United States export law applies |
| Source to offer | None |

It is the licence of the twelve files that are in `distro/firmware/amdgpu` already, with its text beside them. The four would need their lines with sha256 in `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`. The owner said yes on 29 Dec 2026, to the files of all cards: `distro/gpu-firmware` has the list and the package `r5_amd_gpu_firmware`. The seven files for this chip that R5 had already are the same in it, byte for byte.

There is no file for the power firmware (SMU): the computer's own firmware loads it, and `renoir_ppt.c` has no `load_microcode`.

## Four files of the screen code without a licence text

They were not opened, and Linux's copies are not used. On 29 Dec 2026 a script looked for the same files elsewhere and read only whether there is a licence: in AMD's `amd-staging-drm-next`, in two of ROCm's repositories, in FreeBSD's `drm-kmod` and in OpenBSD. None has one. Linux's `master` has none for three of them; `mod_power.h` could not be fetched there. AMD was not asked.

| File, below `drivers/gpu/drm/amd/` | What R5 has in its place |
|---|---|
| `display/modules/inc/mod_power.h` | **`distro/graphics/linux-layer/amdgpu/mod_power.h`, R5's own.** AMD's `modules/power` is built as it is |
| `display/dc/dce/dmub_abm_cacp.c`, `.h` | A header of R5's own, and seven answers "not done" in `r5_amdgpu_absent.c` |
| `include/asic_reg/dcn/dcn_4_1_0_sh_mask.h` | The same list from **umr**, AMD's own MIT tool, in `distro/third_party/umr/` |

**The power module.** Its functions are in files with a free licence, so their form is known. The values that `mod_power_create()` reads are set by `amdgpu_dm.c`, by name. Two things are R5's choice, because no free file shows them: the bits of the events, and those of when a panel may show its own copy of the picture. AMD's files keep both in memory and compare them only with themselves; the card never gets such a number. So everything of this module is built. That it does the right thing on a panel has to be seen on one.

**CACP** is only used for a built-in panel that is no LCD, on DCN 3.1.4 and later except 3.1.6 (`amdgpu_dm_update_cacp_caps()`). The AMD test computer has DCN 2.1 and never comes there. Ordinary brightness goes another way. What the letters stand for is not established.

**The registers of DCN 4.1**, for cards of 2025. `scripts/linux-core.py registers` writes the header from umr's list. For DCN 3.2.1 the same script gives exactly the 48,984 names and values of Linux's own MIT header.

## The reset

**Linux 7.3 does not reset this chip at every start.** `GPU-LINUX-CORE.md` said it did.

- `soc15_need_reset_on_init()` (`soc15.c`) asks two things first. `psp_v12_0.c` has no `is_reload_needed`, and the bus part of this chip no `is_nps_switch_requested`. Then it answers no, outside a virtual machine.
- The reset is at the end instead. When the driver is unloaded, every AMD chip inside a processor before graphics 11 is reset. The comment in `amdgpu_device.c` gives the reason: the security processor keeps running and may refuse the firmware the next time, and a reset at the start costs time and makes the screen flicker.
- It is a mode 2 reset (`soc15_asic_reset_method()`), message `GfxDeviceDriverReset` to the SMU (`smu_v12_0_mode2_reset()`). `radeon_hd` sends the same one as step 1 of its own start (`docs/GRAPHICS.md`).
- At shutdown and restart there is no such reset. `amdgpu_pci_shutdown()` puts the parts to sleep one by one.

For R5:

1. **After a crash or a reset button** nobody has done the reset at the end. Whether the next start then works is not established. If it does not, R5 can ask for the reset before the core starts.
2. **From `radeon_hd` to `amdgpu` and back** always goes through a restart of the computer. `radeon_hd` starts with its own reset, so that way back is covered. The other way is the first thing to look at in the log.

## The video BIOS

It comes from the firmware's ACPI table `VFCT` (`amdgpu_get_bios_apu()` in `amdgpu_bios.c`), as in `radeon_hd`. Without it the start stops. The layer has the call, and the build turns `CONFIG_ACPI` on for this one file (`scripts/linux-layer-files.sh`).

## Memory

- **Video memory** is a piece of the computer's own that the firmware has set aside. Its size is in `RCC_CONFIG_MEMSIZE`. `amdgpu` does not use the PCI window for it but the real address (`gmc_v9_0_mc_init()`: `aper_base` from `get_mc_fb_offset()`, all of it visible), and shows it as write-combined (`amdgpu_ttm.c`). `radeon_hd` uses the PCI window. **The layer has to map memory at that address that Haiku's kernel does not manage; it has not done that on a real computer.**
- **The table of the parts of the chip** (IP discovery) is near the end of video memory (`amdgpu_discovery.c`). It is read before anything else, and this chip has no built-in list to fall back on. If it cannot be read, the start stops.
- **The first picture is kept**, also without the screen code: its size is read from the lit screen, and it is at least 9 MB on this chip (`amdgpu_gmc_init_vga_resv_regions()`, `gmc_v9_0_get_vbios_fb_size()`). It counts from the start of video memory. A picture that `radeon_hd` has placed elsewhere is not known to it, so **the two drivers cannot be on one card at the same time**.
- **For the security processor:** 4 MB, on a boundary of 1 MB (`amdgpu_psp.h`).
- **The computer's memory for the card:** 1 GB of addresses (GART), page table in video memory, addresses of at most 44 bits (`gmc_v9_0.c`). The layer refuses an address above the limit that a driver sets; its test on a PC does this with a limit of 32 bits.

## Interrupts

One, preferably MSI (`amdgpu_irq_init()` in `amdgpu_irq.c`). One ring for all messages, shown as ordinary memory; the second and third ring are only for separate cards (`vega10_ih_sw_init()`). The layer can ask Haiku's kernel for one. **On a real card it has not done so yet:** in the start of 29 Dec 2026 the interrupt of the Intel card came from `intel_extreme`.

## The order of a start

`amdgpu_device.c`: the table of parts, the video BIOS, the reset if one is needed, then per part its memory and tables. The common part and the memory controller are switched on during that. Then the interrupts, then the security processor with all firmware, then the SMU, drawing, copying and video.

`docs/GRAPHICS.md` has a fixed order for `radeon_hd` on this chip. That one does not change; `amdgpu` brings its own.

## What R5 still has to write

The connection to the shell, the add-on that takes the card instead of `radeon_hd`, the first picture through `R5Display.h`, flips, the pointer, more screens, hot plug, screens off and on, and brightness are written (29 Dec 2026). Whether it shows a picture on a card is not known yet. Left:

- **The sleep of the whole computer.** `amdgpu` has its own way to sleep and wake (`amdgpu_device_suspend()`), and the layer does not call it. The kernel keeps a computer awake when its graphics driver has no part for sleep (`docs/POWER.md`), so with this driver it does not sleep.

`radeon_hd` cannot keep the screen beside it. With `gpu_maker_screen false` there is only the picture of the firmware (`framebuffer`) and a log.

## What the screen writes in the log

Every line starts with `radeon_hd: screen:`.

| Line | What it says |
|---|---|
| `eDP-1 has a screen, N modes, best WxH, EDID N bytes` | The panel answered. The other sockets have a line each |
| `1 on, the first WxH at N kHz, F frames in 100 ms` | The card sends a picture. At 60 Hz F is about 6. With `IT STANDS STILL` it is not |
| `N bytes of the stack left after …` | Below 4096 it also says `TOO LITTLE`, and the thread needs a larger stack first |
| `the card draws the pointer, 64x64` | The first image of the pointer was taken |
| `the core refused the pointer: …` | At the first image app_server goes on and renders it itself. Later it is a move that was refused |
| `the first flip: No error` | A picture that the card rendered is shown without a copy. Only with `gpu_page_flip true` |
| `the core refused N screens` | No picture; app_server goes on with the next driver |

## What only a start can show

One start answers these, from the log and from looking:

- The four firmware files are taken, and the security processor accepts them.
- Memory at the real address of the video memory can be mapped, and what is written there comes back.
- The first interrupt of the card reaches the layer.
- A first job ends, then Vulkan draws. The addresses of a program (`va_map()`, `va_clear()`) have not run with this core before that.
- A program that hangs loses its own work, and the others go on.
- The computer restarts and goes off normally with the setting on.
- The built-in panel shows a picture at its own size and is lit (step 1). Its brightness changes (step 4).
- The pointer has the right shape and place, and moves without traces (step 2). With flips a moving window does not tear.
- An external screen comes when the cable goes in, and goes when it comes out.
- After a normal shutdown `radeon_hd` starts as before, with the setting off.

## The black screen

On 29 Dec 2026 the driver ran on a card for the first time. R5's boot screen came, then the screen went black and the computer answered to nothing. The log ends before the first line of the driver, so it does not say where it stopped.

**What was wrong, found without a card.** `scripts/test-linux-amdgpu.sh` starts AMD's driver, unchanged and with R5's layer, on a made-up card in a program on a PC. It uses a video BIOS and the firmware of this chip. There every start with the screens failed at the same place:

1. The layer answered "no such device" when `amdgpu` put itself on the list for the sound of a screen (`component_add()`). In Linux that goes well without a sound driver too. `amdgpu` ends the start of its screens after an error there, and by then the picture of the firmware is gone.
2. The way out then turned the screens off through a Display Core that was gone already, and read address 0. In R5's kernel that stops the computer.

That fits what was seen. **A card has not confirmed it yet.**

| Repaired | Where |
|---|---|
| `component_add()` answers as Linux does | `include/r5_absent.h` |
| A start that fails leaves the screens alone when there is no Display Core | `include/r5_amdgpu_device.h` |
| An object that lives inside its parent goes before it, and a set of objects counts for its parent | `distro/third_party/linux-layer/src/device.c` |
| The list of parts is given back after a start that fails | `amdgpu/r5_amdgpu.c` |
| A panel does not show its own copy of the picture: it would not see what app_server draws | `amdgpu/r5_amdgpu.c` |

The other answers "not here" in `r5_absent.h` and `r5_screen.h` were read one by one, at each place where `amdgpu` uses them. In those places it goes on.

**What the made-up card shows:** all parts start, with the screen's own firmware; each engine does the test jobs of `amdgpu`; the driver stops, rests as at a shutdown, and gives up cleanly when a part does not answer. Its thread needed 5.3 KB of the 16 KB of stack. **What it does not show:** a picture. It has no screen, its firmware is not really run, and it only answers what it was taught.

**The steps of a start are on the disk now.** With `gpu_debug true`, `StartTrail.cpp` writes each step to `/boot/system/var/log/r5-gpu/start.txt` before it begins, and the start waits for the disk. The last line is the step that did not end. The start before it is in `start-before.txt`.

## The stick

The first one gave the black screen above. The owner decides when there is another.

**To make it,** after an image from this repository (the regular one, which has the package `r5_amd_gpu_firmware`):

1. `LINUX_SRC=<Linux 7.3.11> CORES=amdgpu scripts/check-linux-layer-haiku.sh -d FOLDER`
2. `AMD_GPU=FOLDER/amd_gpu scripts/plant-m10-stick.sh amd`, then `write-stick.py` as always.

The image must be from the same tree: app_server needs `r5_screen.accelerant`. The mode puts these things on the stick:

- `amd_gpu`, in `non-packaged`;
- in the settings of `radeon_hd`: `gpu_maker_core true` and `gpu_debug true`, and `gpu_present`, `gpu_opengl` and `gpu_compositor` off, so that the desktop is drawn by the processor and only the screen is new;
- the line that hides `radeon_hd`;
- the command `amd-next`;
- an empty `start.txt` at its full length, so that the steps of the first start are safe.

**The first start:**

1. Start the computer from the stick. The panel goes black for a moment and then shows the desktop at its own size.
2. Type `amd-next`. It says which driver runs and keeps the log.
3. When it says that AMD's own driver runs: `r5-gpu-isolation`, then VulkanTeapot for a minute, then `amd-next` again. These are the first jobs for the card.
4. Restart once. The picture has to come again.
5. `amd-next r5`, answer Yes, restart. The desktop has to come up with `radeon_hd` as before. Shut down normally.

**Video, once the steps above went well** (step V3 of `../VIDEO-DECODE.md`). It needs a stick that was made with `FILMS` and `PLAY`, and two restarts:

1. `amd-next video`, answer Yes, restart.
2. `film-test`. It compares ten films with the processor, picture by picture, and names the first one that differs.
3. `play-test`, less than three minutes. It plays films in MediaPlayer, also with two at once and with a card that stops halfway.
4. `amd-next`, which keeps the log. Then `amd-next amd` turns video off again, or `amd-next r5` goes back to `radeon_hd`; restart.

When step 1 gives no desktop, start once more: AMD's driver is off then, as below, and `amd-next` keeps the log.

**When the screen stays black:**

1. Wait a minute. Each step of the start is on the stick already; the rest of the log follows once a second.
2. Press the power button shortly, and wait half a minute. R5 may still run and shut down by itself.
3. When it stays on, hold the power button until the computer is off.
4. Start again. AMD's driver stays off now, and the picture is that of the firmware. Type `amd-next` once: it says the last step, and keeps the steps. Then `amd-next r5`, and restart.

When that start shows nothing either: hold Shift at the start, open the safe mode options, and turn on "Disable user add-ons". That leaves `amd_gpu` out.

**In the log,** in this order. Where it stops says what is wrong.

| Line | Says |
|---|---|
| `detected ip block number` | The table of the parts could be read from video memory |
| `Fetched VBIOS from VFCT` | The video BIOS is there |
| `Detected VRAM RAM=`, `of GTT memory ready` | The memory is set up |
| `for PSP TMR`, `SMU is initialized successfully!` | The security processor and the power firmware answer |
| `uses VM inv eng` | The engines are being set up |
| `radeon_hd: programs may hold` | R5's shell runs on top |
| `radeon_hd: the maker's core draws on` | The core is complete |
| `radeon_hd: the maker's core has the screens` | app_server can take the screen |
| `radeon_hd: screen: …` | The table under "What the first picture writes in the log" |

These must not be there: `Fatal error during GPU init`, `test failed`, `the maker's core does not run`, `IT STANDS STILL`, `TOO LITTLE`, `the card is off until the next start`.

## Not established

- Whether the start works after a crash without the reset.
- What a mode 2 reset does to a lit screen.
- `radeon_hd` has older versions of three files for the other chips of this kind (`renoir_ce`, `_me`, `_pfp`), in the folder that the layer looks in first. The layer sees that they are not the ones of its list and takes those of the package. Whether the older ones matter for `radeon_hd` is not looked up.
- How much of the power management runs without the screen code, which otherwise asks for clocks.
