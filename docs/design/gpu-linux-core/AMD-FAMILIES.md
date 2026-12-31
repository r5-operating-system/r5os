<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->

# Every AMD family: the answers of step L7

This answers the six questions of "What L7 finds out first" in `../GPU-LINUX-CORE.md` ([#6400](https://github.com/r5-operating-system/r5os/issues/6400)). It was read on 30 and 31 Dec 2026 in Linux 7.3.11, Mesa 26.3.2 and linux-firmware 20261224. Only files with a free licence were opened. "Not looked up" means just that.

**Of the cards in this document R5 has started one, `0x15e7` of the Renoir family (30 Dec 2026, `AMD-START.md`). The others only ran on the PC, with a made-up card, or not at all.** A family counts as supported only after a start on a real computer.

Files of `amdgpu` are in `drivers/gpu/drm/amd/amdgpu/`, files of `radeon` in `drivers/gpu/drm/radeon/`.

## In short

1. One driver, `amdgpu`, covers every card from GCN 1 (2012) on. All its families are now in R5's build. Eleven kinds start and stop on the PC, at least one of every generation with a screen up to RDNA 4, and the jobs of a small program come to an end on each.
2. The firmware for all of them is in the image already, in the package `r5_amd_gpu_firmware`. Nothing has to be added, except for four new chips whose files AMD has not published yet.
3. `radeon`, for the cards before GCN, is not taken over (the owner, 30 Dec 2026). Those cards, from before 2012, keep the picture they have now, and the processor draws. Section 2 says why.
4. What is missing now is computers. R5 has one with an AMD card.

## 1. The families

Which card is which comes from two places. Cards before Vega and a few Vega cards are known by their number (`amdgpu_drv.c`, `si.c`, `cik.c`, `vi.c`). Every newer card carries a table of its own parts and their versions, and `amdgpu` picks its files from that (`amdgpu_discovery.c`). So the versions of a chip are on the card and not in the source. A pair of versions below is a group by number, and the table of the card decides.

| Family | Chips | Drawing (GFX) | Screens | Video | Mesa | On the PC | What is missing |
|---|---|---|---|---|---|---|---|
| GCN 1 | Tahiti, Pitcairn, Verde, Oland, Hainan | 6 | DCE 6; Hainan has none | UVD, VCE 1 | `radv` | **Starts** (Verde) | A computer |
| GCN 2 | Bonaire, Hawaii, Kaveri, Kabini, Mullins | 7 | DCE 8 | UVD, VCE 2 | `radv` | **Starts** (Bonaire) | A computer |
| GCN 3 and 4 | Topaz, Tonga, Fiji, Carrizo, Stoney, Polaris 10 to 12, Vega M | 8 | DCE 10, 11, 11.2; Topaz has none | UVD, VCE 3 | `radv` | **Starts** (Polaris 10) | A computer |
| Vega 10, 12, 20 | The same | 9.0, 9.2, 9.4 | DCE 12 | UVD 7, VCE 4 | `radv` | **Starts** (Vega 10) | A computer |
| Raven, Raven 2, Picasso | The same | 9.1, 9.2.2 | DCN 1.0, 1.01 | VCN 1 | `radv` | **Starts** (Raven) | A computer |
| **Renoir and like it** | Renoir, Lucienne, Cezanne, Barcelo | 9.3 | DCN 2.1 | VCN 2.2 | `radv` | **Starts**; `0x15e7` on a real card too | Another card than `0x15e7` |
| RDNA 1 | Navi 10, 12, 14, Cyan Skillfish | 10.1 | DCN 2.0, 2.01 | VCN 2.0 | `radv` | **Starts** (Navi 10) | A computer |
| RDNA 2 | Navi 21 to 24, Van Gogh, Rembrandt, Raphael, Mendocino | 10.3 | DCN 3.0 to 3.03, 3.1, 3.15, 3.16 | VCN 3 | `radv` | **Starts** (Navi 21) | A computer |
| RDNA 3 | Navi 31 to 33, Phoenix | 11.0 | DCN 3.14, 3.2, 3.21 | VCN 4 | `radv` | **Starts** (Navi 31) | A computer |
| RDNA 3.5 | Strix, Strix Halo, Krackan | 11.5 | DCN 3.5, 3.51, 3.6 | VCN 4.0.5, 4.0.6 | `radv` | **Starts** (Strix) | A computer; firmware for 11.5.4 and 11.5.6 |
| Graphics 11.7 | Not named in the source | 11.7 | DCN 4.2 by its number; not looked up on a card | VCN 5.3 by its number | `radv` | Compiled only | A made-up card, a computer. Its firmware is there |
| RDNA 4 | Radeon 9060 and 9070 | 12.0 | DCN 4.01 | VCN 5.0 | `radv` | **Starts** (Navi 48) | A computer |
| Graphics 12.1 | Not named in the source | 12.1 | None expected: its file asks no firmware for drawing (`gfx_v12_1.c`) | Not looked up | `radv` knows it | Compiled only | Left out, as the other compute cards are. Its firmware is not published |

- DCN 6.0 is in `amdgpu_discovery.c` too. Which chip has it is not looked up.
- **MES.** From GFX 11 on a small processor on the card shares out the work (`mes_v11_0.c`, `mes_v12_0.c`). It starts on the PC for Navi 31, Strix and Navi 48.
- **Queues of a program's own** ("user queues") exist from GFX 11 on, and Mesa uses them only when `AMD_USERQ` is set and the driver says version 3.65 or later (`ac_gpu_info.c`). R5 says 3.59, so programs use the ordinary way. Nothing is needed for them now.
- **"Starts" on the PC** means: `amdgpu` starts, tests its rings, and stops or comes to rest. A program gets memory inside and outside the window of the card, puts one buffer at two addresses, reads a register, and its jobs come to an end. The made-up card reads no tables of programs and renders nothing.
- **What the made-up cards leave out.** GCN 1, Vega 10 and Navi 10 start without their part for video. The video BIOS is that of the test computer with other tables, and the power firmware only answers. Strix has places for its registers that R5 chose, because a real one brings its own list. So a passed start says that R5's side is complete for `amdgpu`, and nothing about the picture, the clocks or the fan of a real card.

### What the starts found, and what was repaired

| Fault | Which cards | Repair |
|---|---|---|
| A computer without a battery driver counted as "on battery" | Every separate card: it would run at the limits for a battery | A separate card has mains power (`r5_amdgpu_config.h`) |
| All of the card's memory was said to be visible to the processor | Every separate card with a window of 256 MB | The size of the window goes to programs; a buffer says when a program will look into it |
| Mesa's questions about 32 registers were refused | Every card before Vega: no Vulkan | They go to `amdgpu`, which has its own list of what may be read |
| GCN 1, GCN 2 and the screens of DCE were not in the build | No screen on GCN 1 to 4 and Vega 10 to 20 | They are in it |
| A buffer could have one address only | RADV uses two for each buffer on GCN 1 and 2, and sparse memory does it elsewhere | More than one address is allowed for this driver |
| The counters for streamout (`OA`) were refused | GFX 11 | They are passed on |
| "Do not cache this" was dropped without a word | All; Mesa asks for it from GFX 10 on | Done from GFX 10 on. On GFX 9 nothing changed, because of the test computer; one line in [#6402](https://github.com/r5-operating-system/r5os/issues/6402) |
| A card whose rings that copy answer but do no job counted as started | All. Every job of a program failed; with two such rings the kernel ran into a NULL pointer (seen on the PC, GCN 2) | The start waits for `amdgpu`'s own test and fails, and the processor draws |
| R5's layer waited for ever for a piece of work that `amdgpu` never set up | GCN 1 only: with the power part off (`amdgpu_dpm=0`), stopping the driver hung | Nothing is there to wait for, so the layer goes on, as Linux does, and says it once in the log. A check in the test of the layer (`promises.c`) |

The last one came from the start of GCN 1 on 31 Dec 2026. Vega 10, RDNA 1 and Strix found no fault in R5's own code. On every stop of Strix, `amdgpu` itself forgets a block of 48 bytes (`ih_v6_1.c` never calls `amdgpu_irq_remove_domain()`); Linux's files stay as they are.

## 2. `radeon`

**Licences.** Of its 213 files, 201 have the MIT text or the MIT line, and one may be taken as MIT. Eleven are not usable:

| File | Licence | What it is for |
|---|---|---|
| `radeon_atpx_handler.c` | GPL-2.0-only | Laptops with two graphics chips; can be left out |
| `reg_srcs/`: `r100`, `rn50`, `r200`, `r300`, `r420`, `rs600`, `rv515`, `r600`, `evergreen`, `cayman` | **No licence text**, so Linux's own, GPL-2.0 | The lists of registers that a program's job may write. The build makes a header of each, and `r100.c`, `r200.c`, `r300.c`, `r420.c`, `rs600.c`, `rv515.c`, `r600_cs.c` and `evergreen_cs.c` need those |

The ten lists were not opened. Without them no job of a program can be checked, on any card before GCN. R5 would have to write its own from AMD's published register documents. Which of those documents exist for each chip is not looked up.

**What it asks of the layer that `amdgpu` does not.** The names that `radeon` calls were compared with the layer and with the files of the `amdgpu` build:

- AGP: `agp_find_bridge()`, `agp_backend_acquire()`, `agp_enable()` and `ttm_agp_*()`. A build without AGP leaves them out, and an AGP card then works as a PCI card.
- I2C by hand, with two wires (`i2c_bit_add_bus()`). Linux's own file for it was not opened, and its licence not looked up.
- `hdmi_avi_infoframe_pack()` and the audio one, `drm_fb_helper_*()`, `drm_client_*()`, and `mmu_interval_notifier_*()` for memory of the program itself.
- The old way to set a picture (`drm_crtc_helper.c`), not the one with one complete change at a time that `r5_screen` uses for `amdgpu`. The file is in the build already.
- `set_memory_uc()`, `pci_iomap()`, and the calls for two graphics chips (`vga_switcheroo_*`), which can be empty.

It is no large list. The layer is not what stands in the way.

**What stands in the way is how a program's work gets to the card.** Before Cayman a card has no address space per program (`.vm` in `radeon_asic.c` starts at `cayman_asic`). The kernel reads each job word by word, checks it against the lists above, and writes the real addresses into it (`r100_cs_parse()`, `r300_cs_parse()`, `r600_cs_parse()`, `evergreen_cs_parse()`). R5's calls work with addresses that a program chooses, on every card. These cards need a second kind of job, with a list of places to fill in, and a front end of their own in R5's DRM library.

**Mesa.** R100 and R200: none. R300 to R500: `r300`. R600 to Northern Islands, Aruba too: `r600` (`amd_family.h`, `src/gallium/drivers`). Both give OpenGL only and speak `radeon`'s own calls (`winsys/radeon/drm`). There is no Vulkan, so app_server's Skia, the compositor and Zink cannot use such a card.

**Screens** (the `ASIC_IS_*` lines in `radeon.h`):

| Cards | Screen part |
|---|---|
| R100 to R481, RS400, RS480 | Before DCE (`radeon_legacy_crtc.c`) |
| RV515 to R580 | AVIVO |
| RS600, RS690, RS740, R600, RV610, RV630, RV670 | DCE 2 |
| RV620, RV635, RS780, RS880, RV770 | DCE 3 |
| RV730, RV710, RV740 | DCE 3.2 |
| Cedar, Redwood, Juniper, Cypress, Hemlock | DCE 4 |
| Palm, Sumo, Sumo 2 | DCE 4.1 |
| Barts, Turks, Caicos, Cayman | DCE 5 |
| Aruba | DCE 6.1 |

**Decided: `radeon` is not taken over** (the owner, 30 Dec 2026). The cards are from 2000 to about 2012, the result would be OpenGL only, and three things would have to be made: the lists, a second kind of job, and one more front end. For somebody with such a card nothing changes: `radeon_hd` keeps the picture as it does today, and the processor draws. That is the answer that L7 asks for ("or it says here why not").

## 3. GCN 1 and 2: which driver

**`amdgpu`.** Linux 7.3 takes it for both unless it is told otherwise (`amdgpu_support_enabled()` in `amdgpu_drv.c`; `support_by_default` is true for each of the ten chips). The help text of the CIK option in `amdgpu/Kconfig` still says that the APUs of GCN 2 use `radeon`; the code does not do that. RADV works only on `amdgpu`, so with `radeon` there would be no Vulkan. R5 then has one driver and one library for all cards from 2012 on.

Limits of these two: GCN 1 has other packets for copying and no doorbells. The made-up Verde plays both, and `amdgpu`'s copies and jobs come through. RADV turns its compute queues off on GFX 6 (`radv_physical_device.c`); R5 offers none on any card.

## 4. Firmware

All sizes are of the files as they are, from `distro/gpu-firmware/firmware.tsv`. That list has each file with its licence, size and SHA-256.

**For `amdgpu`:** 742 files, all under `LICENSE.amdgpu`. The names are asked for in `gfx_*.c`, `sdma_*.c`, `psp_*.c`, `mes_*.c`, `amdgpu_vcn.c`, `amdgpu_uvd.c`, `amdgpu_vce.c`, `pm/` and `amdgpu_dm_dmub.c`.

| Family | Files | Size | Which names |
|---|---|---|---|
| GCN 1 | 42 | 2.0 MB | `tahiti`, `pitcairn`, `verde`, `oland`, `hainan`, `banks`, `si58`, `vce` |
| GCN 2 | 52 | 2.6 MB | `bonaire`, `hawaii`, `kaveri`, `kabini`, `mullins` |
| GCN 3 and 4 | 127 | 13.2 MB | `topaz`, `tonga`, `fiji`, `carrizo`, `stoney`, `polaris10` to `12`, `vegam` |
| Vega 10, 12, 20 | 46 | 5.9 MB | `vega10`, `vega12`, `vega20` |
| Raven, Raven 2, Picasso | 39 | 3.8 MB | `raven`, `raven2`, `picasso` |
| Renoir and like it | 23 | 3.0 MB | `renoir`, `green_sardine` |
| RDNA 1 | 56 | 10.4 MB | `navi10`, `navi12`, `navi14`, `cyan_skillfish2` |
| RDNA 2 | 94 | 21.9 MB | `sienna_cichlid`, `navy_flounder`, `dimgrey_cavefish`, `beige_goby`, `vangogh`, `yellow_carp`, and by number `gc_10_3`, `sdma_5_2`, `psp_13_0_5` and `_8`, `vcn_3_1_2`, `dcn_3_1_5` and `_6` |
| RDNA 3 | 68 | 15.2 MB | `gc_11_0`, `sdma_6_0`, `psp_13_0_0`, `_4`, `_7`, `_10`, `_11`, `smu_13_0_0`, `_7`, `_10`, `vcn_4_0_0`, `_2`, `_4`, `dcn_3_1_4`, `dcn_3_2` |
| RDNA 3.5 | 50 | 10.8 MB | `gc_11_5`, `sdma_6_1_0` to `_3`, `psp_14_0_0`, `_1`, `_4`, `_5`, `vcn_4_0_5`, `_6`, `dcn_3_5`, `dcn_3_6`, `vpe_6_1`, `umsch_mm` |
| Graphics 11.7 | 66 | 13.8 MB | `gc_11_7`, `sdma_6_1_4`, `psp_15_0`, `vcn_5_3`, `dcn_4_2`, `vpe_2_0` |
| RDNA 4 | 33 | 9.4 MB | `gc_12_0`, `sdma_7_0`, `psp_14_0_2`, `_3`, `smu_14_0`, `vcn_5_0_0`, `dcn_4_0_1` |
| Compute cards without a screen | 46 | 9.0 MB | `arcturus`, `aldebaran`, `gc_9_4`, `gc_9_5` and what goes with them |

The files with a number are divided by that number. The table on the card decides which it takes.

**For `radeon`:** 247 files, of which 83 are for cards before GCN.

| Cards | Files | Size | Licence |
|---|---|---|---|
| R100, R200 | 2 | 4 KB | MIT |
| R300 to R500 | 5 | 10 KB | MIT |
| R600 and R700 | 30 | 0.6 MB | 20 MIT, 10 `LICENSE.radeon` |
| Evergreen, Northern Islands | 46 | 0.8 MB | `LICENSE.radeon` |
| GCN 1 and 2, for `radeon` only | 164 | 5.7 MB | `LICENSE.radeon` |

**Asked for and not there.** `amdgpu` names 678 files directly in its sources, and 36 of them are not in the package. Some of them are only for virtual machines (the names with `cap`). These are needed for a start: every file of `gc_11_5_4`, `gc_11_5_6` and `gc_12_1_0`, `sdma_6_4_0`, `sdma_7_1_0`, `vpe_2_2_0`, and a part of `psp_15_0_5` and `psp_15_0_8`. linux-firmware of 24 Dec 2026 does not have them, so those chips cannot start with any system that uses it. `isp_4_1_1` is there, but the owner left it out.

**Proposal: keep it as it is.** The regular image has `r5_amd_gpu_firmware` 20261224-2: 985 files and 4 links for both drivers, 128.0 MB, packed 43.6 MB. A card without its files does not start, and a person cannot fetch them without a network. One package for every card is also what makes "take the disk to another computer" work. Two ways to make it smaller, if the size of the image matters later:

- Without the 247 files for `radeon` and the 46 for compute cards: about 16 MB less, before packing. That fits the decision in section 2.
- One package per generation, with the installer choosing. It saves more, but a new card in an old computer then has no firmware. Not advised.

A new chip needs a newer linux-firmware, so the package follows each update of Linux (`../GPU-LINUX-CORE.md`, section 16).

## 5. What `r5_gpu.h` and Mesa need

The AMD block of `r5_gpu.h` has the same contents as Linux's own answer about a card (`drm_amdgpu_info_device`), filled in by `amdgpu`. So it needs no field per generation. What it did need is outside that block, and is there now (`docs/GPU-ARCHITECTURE.md`, 30 Dec 2026):

| Need | For which cards |
|---|---|
| `visible_vram_bytes`, and `R5_GPU_BO_CPU_ACCESS` on a buffer | Memory of its own behind a window |
| `READ_REG` with `instance`, up to 32 registers in one question | GFX 6 to 8: how pictures lie in memory |
| More than one address for a buffer | GFX 6 and 7 always; sparse memory on others |
| `R5_GPU_DOMAIN_OA` | GFX 11, streamout |
| `R5_GPU_VA_UNCACHED` | GFX 10 and newer |

RADV in the image is already built for all of them (`amd_family.h`, GFX 6 to 12). Not done yet, for every family:

- **app_server copies with the card on GFX 9.3 only.** Elsewhere the processor copies, which is slower and shows a right picture. The section below has the commands of the others.
- **Compute rings** are not offered. RADV uses the ring for drawing instead.
- **Video** is step V in `../VIDEO-DECODE.md`: VCN 2.2 decoded ten of ten test films right on the test computer (30 Dec 2026). The other VCN from 2 on are prepared, all of it is off by default, and UVD and VCN 1 get no jobs.
- **Laptops with two graphics chips.** The BIOS of a second chip is looked for in the ACPI table `VFCT`, in the card's memory and in its ROM. The ACPI method `ATRM` is not asked for. Switching a chip off is not there.

### The copy commands of GFX 10, 11 and 12

Read on 31 Dec 2026 in files with the MIT text: Mesa 26.3.2 (`radv_cp_dma.c`, `si_cp_dma.c`, `ac_gpu_info.c`, and the tables of packets for GFX 11 and 12) and Linux (`sdma_v4_0.c` to `sdma_v7_0.c`).

app_server copies with one packet on the ring for drawing, `DMA_DATA` (0x50): `0xc0055000`, a word of choices, the source, the target, and the length (`r5_copy_bands_pm4()` in `GPUCopyBands.h`). **From GFX 7 to 12 it is the same packet with the words in the same order.** The choices and the limits differ:

| | GFX 9 (R5 today) | GFX 10 | GFX 11 | GFX 12 |
|---|---|---|---|---|
| Source and target in the word of choices | 0, straight to memory | 0 exists; Mesa takes 3, through the L2 cache | The same as 10 | 3 only. It then means the large cache (MALL), and Mesa's note says it must always be set |
| Longest piece | 26 bits in the packet; R5 takes at most 0x1fffff bytes | 26 bits | **32,736 bytes in Mesa** (32,767 rounded down to 32): longer ones go wrong on some chips | The same limit as 11 |
| How long something stays in a cache | Two bits, 0 in R5 | The same place | The same place | The bits have another meaning |

What that means for R5:

- **GFX 10** needs no other packet. With choice 3 the L2 cache has to be written back before the screen or the processor reads, with the longer `ACQUIRE_MEM` of GFX 10.
- **GFX 11 and 12** need shorter pieces. A row of more than 8,184 pixels (of four bytes) does not fit in one, so the function that divides a copy has to cut a row too. It does not do that now.
- **GFX 12** also needs choice 3.
- GFX 6 has another packet, `CP_DMA` (0x41).
- The rings that only copy (SDMA) have a linear copy of 7 words that is the same from 4.0 to 6.0. On 7.0 (GFX 12) it has an eighth word, for compressed memory. R5 offers those rings to no program, so that would be a new call.

**Not written, on purpose.** The made-up card would carry out the packet by the same reading that wrote it. It has no caches, and whether a copy is seen by the screen is the question here: on the test computer the wrong choice wrote nothing at all, without an error. So a pass on the PC would prove nothing. It belongs with the first start of such a card (L7.4). Until then `is_graphics_9_3()` in `GPUCopy.cpp` keeps it off, and the processor copies.

## 6. Computers

R5 has one computer with an AMD card, of the Renoir kind. There is none for any other family. For a real answer these are needed, the most useful first. Each covers code that the ones above it do not.

| | Card | Why |
|---|---|---|
| 1 | RDNA 2, separate (Radeon 6600 or 6700) | The first card with memory of its own; many people have one |
| 2 | RDNA 3 (Radeon 7600, or a computer with Phoenix) | MES |
| 3 | GCN 4 (Radeon 470 to 580) | Everything before Vega: DCE screens, the older BIOS tables, the older power firmware. Cheap second-hand |
| 4 | RDNA 4 (Radeon 9060 or 9070) | The newest |
| 5 | Raven or Picasso, a laptop | DCN 1; most like the computer that R5 has |
| 6 | RDNA 3.5 (Strix) | New laptops |
| 7 | GCN 1 or 2 | The oldest that `amdgpu` knows |

A tester with such a card can do it with the same stick as the one for step L5.

## The steps, in order

| | What | Needs |
|---|---|---|
| L7.1 | The repairs above, and seven kinds on the PC | Done, 30 Dec 2026 |
| L7.2 | The start of step L5 on the test computer | Done, 30 Dec 2026 (`AMD-START.md`) |
| L7.3 | A made-up GCN 1, Vega 10 (DCE 12), RDNA 1 and Strix | Done, 31 Dec 2026 |
| L7.4 | A first start of RDNA 2 on a real card, then RDNA 3 | A card or a tester |
| L7.5 | app_server's copies on GFX 10 to 12, tested on those cards. The commands are worked out (section 5), the code is not written | The same cards |
| L7.6 | GCN 4, RDNA 4, Raven, Strix, GCN 2 and 1, as computers come | The same |
| L7.7 | On by default for every family, guarded by the checks at each start (`START-CHECKS.md`). Built on 31 Dec 2026; section 16 of `../GPU-LINUX-CORE.md` has the cards that are not on | A real computer of each family. Only Barcelo has run |
| L7.8 | `radeon`: not taken over, see section 2 | Decided by the owner, 30 Dec 2026 |
