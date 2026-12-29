# What amdgpu needs to start on the AMD test computer

For step L5 of `docs/design/GPU-LINUX-CORE.md`. Read on 29 Dec 2026 in Linux 7.3.11, in files with a free licence only. **Nothing here has run.** Paths are below `drivers/gpu/drm/amd/amdgpu/` unless they say otherwise. The chip is Renoir's family: graphics 9.3.0, `0x15e7`, `0x1636`, `0x1638` and `0x164c` (`amdgpu_drv.c`).

## State of the build

On 29 Dec 2026 `amdgpu`, without its screen code, compiled with Haiku's compiler on the layer of that day: 370 files, 4.7 MB of code, no file refused for its licence, no name missing in R5's kernel. There is no add-on for AMD yet, and nothing that connects `amdgpu` to R5's shell.

## Firmware

`amdgpu` takes the names of `green_sardine` for this chip, except for `0x1636` and `0x164c`, which are `renoir` (`amdgpu_device_init_apu_flags()` in `amdgpu_device.c`, `amdgpu_ucode_legacy_naming()` in `amdgpu_ucode.c`).

| File `green_sardine_…` | For | Asked for in | In R5 |
|---|---|---|---|
| `ce`, `pfp`, `me`, `mec`, `rlc` | Drawing and calculating | `gfx_v9_0.c` | Yes |
| `mec2` | Not asked for on 9.3.0 | `gfx_v9_0_load_mec2_fw_bin_support()` | Yes |
| `asd`, `ta` | The security processor | `psp_v12_0_init_microcode()` | **No** |
| `sdma` | The copy engine | `sdma_v4_0.c`, `amdgpu_sdma.c` | **No** |
| `vcn` | Video | `amdgpu_vcn_early_init()` | **No** |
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

It is the licence of the twelve files that are in `distro/firmware/amdgpu` already, with its text beside them. The four would need their lines with sha256 in `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`. Taking them in waits for the owner's yes.

There is no file for the power firmware (SMU): the computer's own firmware loads it, and `renoir_ppt.c` has no `load_microcode`.

## Three files of the screen code without a licence text

They were not opened. What follows is from the files that use them and that have a free licence. They stay out of the build.

| File, below `display/` | Who needs it | Without it |
|---|---|---|
| `modules/inc/mod_power.h` | `amdgpu_dm.c`, `amdgpu_dm_crtc.c`, `amdgpu_dm_connector.c`, `amdgpu_dm_backlight.c`, `amdgpu_dm_psr.h`, `amdgpu_dm_replay.h`, and all of `modules/power` | **`amdgpu_dm` does not compile.** A header of our own is needed, from what those callers use |
| `dc/dce/dmub_abm_cacp.c`, `.h` | `dmub_abm.c` (`dmub_cacp_init()`, `_set_level()`, `_set_pause()`, `_set_pipe()`, `_set_event()`, `_set_backlight_level()`, `_enable_fractional_pwm()`) and `dcn31_hwseq.c` | Those two do not compile. The functions are only called for a panel with `cacp_supported`, or a mini LED one. Answers of our own that say no are enough for others |

The first is the one that matters. Two ways, both without opening it:

1. **Our own header, and `modules/power` of AMD as it is.** Its functions are in files with a free licence (`power.c`, `power_abm.c`, `power_psr.c`, `power_replay.c`), so their form is known. Everything then works. Whether the callers and those files show every field and every value is not established.
2. **Our own header, and "there is no power module".** The start must then not be told that the memory ran out (`amdgpu_dm_init_power_module()` stops there), and three things are missing on a built-in panel: its brightness (`amdgpu_dm_backlight_set_level()` only goes through this module), and the two ways to save power while the picture stands still (PSR and Replay). External screens skip the module: without a built-in panel AMD does not start it either.

Way 1 is the better one; 2 is what is left if it does not work out.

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

1. The connection of `amdgpu` to the shell, as `linux-layer/i915/r5_i915*.c` is for Intel. `amdgpu` has real address spaces, so the shell can use `va_map()` and `va_clear()`, which `i915` did not need. The tests must cover them with this core.
2. An add-on that takes the card instead of `radeon_hd`, off unless a setting asks for it.
3. The four firmware files, after the owner's yes.
4. The pair for floating point in the kernel, then the screen part behind `R5Display.h`.

**A first start without the screen code gives nothing to look at:** `radeon_hd` cannot keep the screen beside it. It can still be a cheap test, with the picture of the firmware (`framebuffer`) and the log. Whether that is worth a start is a choice for later, and the owner's.

## Not established

- Whether the start works after a crash without the reset.
- What a mode 2 reset does to a lit screen.
- Whether the four files are needed at the same version as the ones R5 has.
- How much of the power management runs without the screen code, which otherwise asks for clocks.
