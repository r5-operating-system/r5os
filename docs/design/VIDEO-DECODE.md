<!-- SPDX-License-Identifier: MIT -->
# Video decoding on the graphics card

A design, written on 27 Dec 2026. Nothing here is built. AMD comes first ([#6265](https://github.com/r5-operating-system/r5os/issues/6265)), Intel after it ([#5282](https://github.com/r5-operating-system/r5os/issues/5282)).

## In plain words

Today the processor decodes every video in R5. Graphics chips have a separate part for that work, which R5 leaves off. This plan turns it on, first on AMD and then on Intel.

FFmpeg already plays the video files in R5. It can hand the work to the graphics card through Vulkan, and Mesa already has the Vulkan drivers for both chips. What R5 lacks is the part in the kernel drivers that starts the video engine and gives it work, an FFmpeg built with Vulkan, and a way to show the picture without copying it through the processor.

Applications keep working as they are. If the graphics card cannot play a file, the processor does.

"Not known yet" in this document means that no source or measurement was found. Each one says how to find out.

## Decisions of the owner (27 Dec 2026)

1. **Formats.** Mesa is built with H.264 and H.265 as well as the free formats.
2. **Route.** R5 gets its own FFmpeg 8.1 with Vulkan and without the GPL parts. FFmpeg's Vulkan decoder is used; R5 does not write its own.
3. **The fixed AMD sequences.** Steps for the video engine may be added: its firmware is loaded after the existing items, and it is stopped before the existing stop steps. No existing step changes. It stays behind a setting that is off until a stick has proven it.
4. **H.265 on Intel.** The GuC and HuC firmware are part of the Intel work from the start.

## 1. What there is

| Piece | Existing file or class | What is missing |
|---|---|---|
| Media Kit decoder | `haiku/src/add-ons/media/plugins/ffmpeg/AVCodecDecoder.cpp` | It opens a software decoder with one thread per processor. There is no `hw_device_ctx`, no `get_format` and no hardware frame. Each picture is converted on the processor to `B_RGB32` or `B_YCbCr422` and copied into the application's buffer |
| FFmpeg | `ffmpeg6-6.1.5-2` from HaikuPorts (`haiku/build/jam/BuildFeatures`) | Built without Vulkan: `libavcodec` holds no Vulkan or VA-API names. VP9 through Vulkan came in FFmpeg 8.0; H.264, H.265 and AV1 in 6.1 (FFmpeg `Changelog`). The HaikuPorts recipe `ffmpeg8-8.1.4` does not name Vulkan either |
| MediaPlayer | `haiku/src/apps/mediaplayer/VideoView.cpp`, `media_node_framework/video/VideoConsumer.cpp`, `distro/rest/src/apps/mediaplayer/media_node_framework/NodeManager.cpp` | It asks for an overlay first and falls back to `B_RGB32` with `DrawBitmap()`. It has no path for a picture that is already on the graphics card |
| Overlay (BeOS) | `B_BITMAP_WILL_OVERLAY`, `BView::SetViewOverlay()`, app_server `BitmapManager.cpp`, `AccelerantHWInterface.cpp` | Our `radeon_hd` accelerant has no overlay hooks. `intel_extreme` has them (`hooks.cpp`), but not from Skylake on: that hardware has no overlay engine |
| app_server compositor | `distro/app_server/CompositorVulkan.cpp` | It imports linear RGB pictures from Vulkan programs without a copy (`VK_RFIVE_view_surface`). No YCbCr import was found |
| Browsers | `docs/AOMI.md`, `docs/design/LADYBIRD-PORT.md` | Ladybird wants FFmpeg 9 and has its own video process. Neither has a design for hardware decoding. Outside this plan |
| Vulkan, AMD | RADV in Mesa 26.3.2, `distro/mesa/build-radv.sh` | Has the decoder. Since step A4 our build passes `-Dvideo-codecs=all_free,h264dec,h265dec`; before that H.264 and H.265 were left out |
| Vulkan, Intel | ANV in the same build | Has the decoder, only with `ANV_DEBUG=video-decode` |
| Vulkan, no GPU | Lavapipe | No video decoding. FFmpeg's own decoders are used there |
| R5 DRM library | `distro/graphics/libdrm-r5/r5_translate.c`, `r5_translate_i915.c` | `HW_IP_COUNT` is 0 for video, `VIDEO_CAPS` is answered with zeros, and an IB for another engine than GFX is refused |
| R5 GPU interface | `distro/graphics/headers/private/r5gpu/r5_gpu.h` | `CS_SUBMIT` has a `ring` field, and the core refuses every value but 0 (`r5_gpu_core.cpp`). `R5_GPU_ENGINE_VIDEO_DEC` exists, for the activity display only |
| AMD kernel driver | `radeon_hd` | No code for the video engine. It reads and writes some shared registers around it (sleep, doorbell range) |
| Intel kernel driver | `intel_extreme` (`intel_gpu_*.cpp`) | Only the render engine gets work. The register base of the video engine is already in `intel_gpu_regs.h` |
| Firmware | `distro/firmware/amdgpu` | No video firmware (`*_vcn.bin`), and no GuC or HuC for Intel |

Haiku's own answer to fast video was the overlay: the display hardware scaled and converted the picture. Neither driver has it for these chips, and with a compositor the picture also has to go under glass and shadows. So this plan does not bring overlays back. It uses the Vulkan surface that R5 already has.

## 2. Formats per chip

### AMD, video engine VCN 2.2

| Format | Decoder | Largest size | Bits | Source |
|---|---|---|---|---|
| H.264 | yes | 4096x4096, level 5.2 | 8 | Mesa `src/amd/common/ac_video.c` 268-352; Linux `soc15.c` 137-146 |
| H.265 | yes | 8192x4352, level 6.1 in Mesa, 186 (6.2) in Linux | 8 and 10 | same |
| VP9 | yes | 8192x4352, level 6.1 | 8 and 10 | same |
| AV1 | no, needs VCN 3.0 | | | `ac_video.c` 318; not in the list of `soc15.c` |

- Mesa's values are capped by what the kernel answers to `AMDGPU_INFO_VIDEO_CAPS` (`ac_video.c` 672-722). R5 has to fill in that table.
- **No environment variable is needed.** RADV turns decoding on when the firmware is new enough: encoder interface 1.24 or later (`ac_video.c` 103-119, `radv_video.c` 96-113), and for VP9 decoder 8, interface 24, revision 4 (`uncompressed_header_offset_supported()`). The current firmware in linux-firmware reports decoder 8, interface 1.24, revision 18, read from the header of the file. Older firmware only works with `video_decode` in `RADV_EXPERIMENTAL`.
- That the test computer has VCN 2.2.0 follows from the tables in Linux (`amdgpu_discovery.c` 2662-2668) and Mesa. The recording has to confirm it from the chip's own discovery table.
- How many videos it can play at once, and whether it keeps up with 4K at 60 pictures per second in each format: **not known yet**. Step A4 measures it.

### Intel, generation 9 (Comet Lake, GT2)

| Format | Decoder | Largest size in ANV | Bits | Firmware |
|---|---|---|---|---|
| H.264 | yes | 4096x4096, level 5.1 | 8 | none |
| H.265 | yes | 4096x4096, level 6.2 | 8 and 10 | HuC, loaded with the GuC |
| VP9 | yes | 4096x4096 | 8 and 10 | see below |
| AV1 | no, needs generation 12 | | | |

- Sources: Mesa `anv_physical_device.c` 366-369 and 494-499, `anv_video.c` 352-353. The sizes are ANV's own limits. What the chip itself can do is **not known yet**; it does not matter while ANV is the driver. A video wider than 4096 pixels stays on the processor.
- ANV has VP9 without asking for HuC, but its VP9 code uses HuC commands to copy data (`genX_huc.h` 524-568, `genX_cmd_video.c` 2873-2966) and loads no HuC program for that. Whether these commands work without the firmware is **not known yet**. With decision 4 the firmware is always there. If it fails to load, R5 offers H.264 only.
- This GPU has one video engine, seen in the recording of 11 Dec 2026 (`docs/design/INTEL-GPU-PLAN.md`).

## 3. AMD: the video engine

Read in Linux 7.2.11: `vcn_v2_0.c`, `amdgpu_vcn.c`, `soc15.c`, `amdgpu_ucode.c`, `amdgpu_discovery.c`, `amdgpu_psp.c`, `psp_gfx_if.h`, `mmhub_v1_0.c`, `gmc_v9_0.c`, `renoir_ppt.c`, `irqsrcs_vcn_2_0.h`, `vcn_2_0_0_offset.h`. They have AMD's permission notice of the MIT type. R5 takes facts from them, no code.

### Start

Linux can start the engine in two ways:

1. **With dynamic power gating (DPG),** the default on this chip (`soc15.c`, GC 9.3.0). The driver writes a table of registers and values in memory, and the PSP puts them in the engine (firmware type 49, `VCN0_RAM`).
2. **Without it,** `vcn_v2_0_start()`. The driver writes every register itself.

**R5 uses the first way** (owner, 28 Dec 2026). This document first chose the second. On that day Linux could not start the engine of this chip the second way: it stayed in reset, ten times, and the driver gave up. The first way worked at load and after a sleep, and the recording has every value of it (`docs/design/VIDEO-LINUX-CAPTURE.md`).

It needs one PSP command that R5 does not send yet: load firmware (6) with type 49, the address of the table and its size, 264 bytes. It goes over the PSP ring that R5 already has, after the fixed steps, and only when a video starts.

Order, from the recording:

1. `PowerUpVcn` to the SMU, when the engine is off.
2. `UVD_POWER_STATUS`: 0x902 becomes 0x901. `UVD_PGFSM_CONFIG` = 0xaaaaa, then wait until the low 20 bits of `UVD_PGFSM_STATUS` are 0xaaaaa. `UVD_POWER_STATUS` = 0x905, which is DPG on.
3. The table to the PSP. The PSP answers after about 11 to 13 ms.
4. The decode ring: `UVD_RBC_RB_CNTL`, DPG held (bit 31 of `UVD_POWER_STATUS`), the address, the read and write pointers, DPG free again.
5. The ring test (`UVD_SCRATCH9`).

The table is 33 pairs of a register number and a value. The number is the register's own offset less 0x80. The table was the same at load and after the sleep:

| Register | Value | Register | Value |
|---|---|---|---|
| `UVD_CGC_CTRL` | 0x105 | `UVD_CGC_GATE` | 0 |
| `UVD_SUVD_CGC_GATE` | 1 | `UVD_SUVD_CGC_CTRL` | 0 |
| `UVD_VCPU_CNTL` | 0xff20200 | `UVD_MASTINT_EN` | 0 |
| `UVD_LMI_CTRL` | 0x307308 | `UVD_MPC_CNTL` | 0x10 |
| `UVD_MPC_SET_MUXA0` | 0x40c2040 | `UVD_MPC_SET_MUXB0` | 0x40c2040 |
| `UVD_MPC_SET_MUX` | 0x88 | firmware window, five registers with `UVD_VCPU_CACHE_SIZE0` | 0 |
| stack window: address (two), offset | 0 | `UVD_VCPU_CACHE_SIZE1` | 0x20000 |
| context window: address (two) | **R5's own** | its offset, `UVD_VCPU_CACHE_SIZE2` | 0, 0x80000 |
| shared page: address (two) | **R5's own** | its offset, `UVD_VCPU_NONCACHE_SIZE0` | 0, 0x1000 |
| `UVD_GFX10_ADDR_CONFIG` (0xc04a) | 0x26010042 | `UVD_REG_XX_MASK` (0x1ec) | 0x10 |
| `UVD_RBC_XX_IB_REG_CHECK` (0x1eb) | 3 | `UVD_SOFT_RESET` | 0 |
| `UVD_LMI_CTRL2` | 0x3e0000 | `UVD_MASTINT_EN` | 2 |

The windows of the firmware and the stack have address 0, because the PSP has loaded the firmware and knows its place.

**Stop:** `UVD_DPG_PAUSE` = 0, wait until the low two bits of `UVD_POWER_STATUS` are 1, wait until the read pointers have reached the write pointers, `UVD_POWER_STATUS` = 0x901, `PowerDownVcn`. Between videos the engine is off completely, as in Linux.

While DPG is on, many registers of the engine read 0xdeadbeef, because their part is powered off. That is not an error. R5's own check is the ring test, not `UVD_STATUS`.

The engine starts at the first job and stops after a time without work. A computer that plays no video never powers it.

### Firmware

- File: `green_sardine_vcn.bin` or `renoir_vcn.bin`, 407,232 bytes. In linux-firmware both are the same file today (SHA-256 `5b32a9f1…b4d5c98`). The licence is `LICENSE.amdgpu`, the same as the files that R5 already ships.
- The PSP loads it, as `GFX_FW_TYPE_VCN` (13, `psp_gfx_if.h`).
- **Touches the fixed GFX9 sequence.** The file becomes one more item after the last existing one, as was done for the DMCUB. All existing items keep their place, bytes and order. When the PSP refuses the new item, R5 logs it, leaves video off and goes on with the graphics ring.
- Linux loads it after item 8 and before the DMCUB item (51), with a size of 406,976 bytes, which is the file without its header of 256. R5 adds it at the end all the same, so that the existing items stay as they are. To check first: whether it fits in the memory region that R5 gives the PSP.

### Ring and jobs

- One decode ring in GTT memory. Linux uses 512 dwords, with a doorbell.
- A job is a list of register writes (packet type 0) that point at buffers. The fence is 32 bits wide, so R5's driver extends it, as the core works with 64-bit scheduler numbers.
- **Check every job.** The ring accepts any register write, and a job comes from a program. RADV only writes the command register, its data registers and the engine control register, plus padding (`ac_vcn_dec.c` 31-35, 968-972 and 2212). R5 copies the job into kernel memory, accepts only those registers and refuses the rest. The list is made from the recording and from RADV's source. The jobs are short, so the copy costs little.

### Memory

- The engine needs its own kernel memory: 128 KiB stack, 512 KiB context and a small shared page (`amdgpu_vcn.h` 29-30).
- **The video engine goes through the second memory hub (MMHUB),** not the hub of the graphics ring. R5 leaves that hub as the firmware set it up, and only saves and restores it around sleep.
- So a program's address space has to be set in both hubs: the same page tables, but separate context registers and a separate invalidate. An unmap is finished only when both hubs have dropped the old address.
- The display also depends on this hub: the sleep code has to stop all screens before it turns the hub's contexts off. For video R5 therefore writes only the contexts for programs and their invalidate registers. Context 0, the apertures and the caches keep their values.
- If the recording shows that the video engine needs one of those shared values to be different, that is a new question for the owner.
- A page fault on this hub gets its own log line with `mmhub`. Today R5 only reads the fault status of the graphics hub.

### Interrupt

The interrupt ring already exists. New are client `VCN` (the same number as `UVD` in `soc15_ih_clientid.h`) and source 124 (`irqsrcs_vcn_2_0.h`). Without the interrupt the existing one-second poll retires the jobs, which is too slow for video. Hardware decoding is therefore only offered when the interrupt works.

### After a hang

Linux resets this engine alone, with a stop and a start (`vcn_v2_0_reset()`). R5 does the same:

1. A video job that is not done after the watchdog's limit stops the video ring only.
2. The engine is stopped, powered down, powered up and started, and passes its ring test. The program gets "device lost" and goes on with the processor.
3. A second hang turns video off until the next start of the computer. The desktop and the graphics ring go on.

A video hang does not use up the one restart that the graphics ring has per boot. When the graphics ring hangs, the existing mode-2 reset runs. The video ring is stopped before it and started again after it, on both sides of the fixed steps. Whether a mode-2 reset also resets the video engine is not known yet; stopping it first makes the answer unimportant.

### Sleep and shutdown

- **Sleep (S0ix):** wait for the last video job, save the engine's own memory, stop it, `PowerDownVcn`. This comes before the existing steps. After waking nothing happens until the next video job. The notes of the Linux recording of 25 Dec 2026 list the SMU messages for these blocks around a sleep; R5 sends none of them today. A0 records them again.
- **Shutdown and restart:** the video engine is stopped before the CP halt. It is a new first step in the hook. The eight existing steps stay as they are.

### What changes in the fixed contracts

| Contract in `docs/GRAPHICS.md` | Addition | Existing steps |
|---|---|---|
| GFX9 ring, the PSP load | One firmware item at the end | Unchanged |
| GFX9 reset | Video stop before it, video start after it | Unchanged |
| GFX9 stop at shutdown | Video stop as a new first step | Unchanged |
| GFX9 kernel, the invalidate | The same page also dropped in the MMHUB | Word, order and registers of the graphics hub unchanged |

The owner approved additions of this kind (decision 3). `AGENTS.md` and `docs/GRAPHICS.md` are updated in the pull request that builds them, and the proof on the test computer that `AGENTS.md` asks for is part of steps A3 and A6. All of it is behind `gfx9_video true`, off by default.

## 4. Intel: the video engine of generation 9

Read in Linux 6.18, all with an MIT SPDX line: `gt/intel_engine_cs.c`, `gt/uc/intel_huc.c`, `gt/uc/intel_uc.c`, `gt/uc/intel_uc_fw.c`, `gt/uc/intel_guc_fw.c`.

| Part | What it needs |
|---|---|
| Start | The same way as the render engine: its own ring, context image and submit port, at base `0x12000`. Video registers need the media forcewake domain |
| Memory | The program's existing page tables. Each engine needs its own context image that points at them |
| Interrupt | The VCS0 bits next to the render bits that R5 already handles (`GEN8_VCS0_IRQ_SHIFT`) |
| Workarounds and cache table | The engine has its own MOCS registers (`0xc900`, already in the recording of 11 Dec) and its own workaround list |
| Hang | Reset of the media domain alone (`GEN6_GRDOM_MEDIA`), with the same rules as on AMD |
| Sleep and shutdown | Stopped before the render engine. Linux also has a power gate for the media part (`GEN9_MEDIA_PG_ENABLE`); R5 leaves it off until it is tested |
| Second engine (VECS) | Improves pictures, does not decode. Not used |

### GuC and HuC

- The HuC is a small processor that helps with H.265. It is loaded by DMA, and on this generation the GuC checks its signature. So both files are needed: `kbl_huc_4.0.0.bin` (226,048 bytes) and `kbl_guc_70.1.1.bin` (206,976 bytes). The error report in the recording names the `kbl` HuC file for this computer.
- **The GuC does not take over the submission of jobs.** Linux has a mode for exactly this, `enable_guc=2`: load the HuC, keep execlists. R5's render engine keeps working as it does now.
- Order: divide the firmware's protected memory (WOPCM), load the HuC, load the GuC, let the GuC check the HuC. Linux tries up to three times on generation 9.
- A reset of the whole GT clears both, so they are loaded again after it. The same goes for a sleep that takes the power away.
- The firmware is loaded before the engines start work. Its effect on the power saving that already works (RC6) must be measured, because Linux writes a GuC register for that too (`GUC_ARAT_C6DIS`).
- When loading fails, R5 reports `HUC_STATUS` 0. ANV then leaves H.265 out by itself. R5's Media Kit plugin also leaves VP9 out (see section 2). H.264 works.

ANV only offers video with `ANV_DEBUG=video-decode`. R5 needs a small Mesa patch that makes it the default when the kernel reports a video engine. Mesa's own reason for keeping it behind the flag has to be read in its issues before that patch is written.

## 5. The recording on Linux, before any code

One start per computer, with a new step `video` in `scripts/hw-trace/capture-laptop.sh`. The rules of `docs/HARDWARE-BRINGUP.md` hold, also the privacy ones and the clean-room ones.

**Test files.** We make them ourselves with FFmpeg's test pictures, so no licence comes with them. A script makes H.264 8 bit, H.265 8 and 10 bit, and VP9 8 and 10 bit, each 1920x1080 and 3840x2160, 120 pictures. Their SHA-256 and FFmpeg's `framemd5` from the processor go with them. The same files are used later in R5.

**Packages on the stick,** through `fetch-arch-pkgs.py`: `ffmpeg`, `libva-utils`, `vulkan-tools`, `strace`, and the Vulkan driver of the computer. The recording saves their versions and FFmpeg's build options. Before the stick is made, check that Arch's Mesa is built with H.264 and H.265.

**What to save on both computers:**

1. Before the driver loads: PCI data and the first register read, as the `gpu` step does.
2. The driver load under mmiotrace.
3. Under mmiotrace, the first video from idle until the engine is off again: one short H.264 file.
4. Without mmiotrace, every test file once through Vulkan (`ffmpeg -hwaccel vulkan`) with `framemd5`, and `strace` of its ioctls. This also shows how fast Linux is, with the processor load and the power use.
5. The command streams of ten pictures per format: `RADV_DEBUG=dumpibs` on AMD, `INTEL_DEBUG=bat` on Intel.
6. `vulkaninfo`, and `vainfo` for comparison.
7. The interrupt counters and `dmesg` with driver messages on.

**Extra on AMD (did not work, the driver gave up; the recording now uses Linux's own setting):** the kernel line gets `amdgpu.pg_mask=0xffff7fff`. That turns off DPG alone (`AMD_PG_SUPPORT_VCN_DPG`, bit 15), so that all register writes are visible. Also save the discovery table, the firmware versions from debugfs, all SMU messages (the probe exists in the sleep step), and the PSP commands with their type, size and result, by a probe on the PSP submit function.

**Extra on Intel:** the kernel line gets `i915.enable_guc=2`. Save `gt/uc/*` from debugfs, the WOPCM registers, and the workaround and engine lists.

The recording of 25 Dec should already contain a start of the AMD engine, but in DPG mode and without a video. Its raw files were not found, only its notes. So the sleep part is recorded again in A0: the SMU messages and the registers around one sleep, after a video has played.

**Done when** there is a decoded list of register writes from power-up to the first fence and back to power-off, the pictures match the processor's, and the "not known yet" points above that name the recording have an answer.

## 6. R5 GPU interface and R5 DRM library

The changes are the same for both vendors, MIT, and may still change until the first release candidate. All callers change in the same pull request, and so does `docs/GPU-ARCHITECTURE.md`.

| Part | Change |
|---|---|
| `GET_INFO`, after the vendor block | A table of rings: engine (`R5_GPU_ENGINE_*`), number for `CS_SUBMIT`, alignment of a job's address and size, and whether it is usable now |
| `GET_INFO`, after the vendor block | A table of formats: format, bits, largest width and height, level. The AMD front end turns it into `VIDEO_CAPS`. Intel's front end does not need it, because ANV has its own limits |
| `GET_INFO`, Intel block | The state of the HuC, and the video engine in the engine table that is already there |
| `CS_SUBMIT` | `ring` may be any usable ring of the table. All IBs of one job go to that ring |
| `FENCE_WAIT`, sync objects, fence page | **No new field.** Since interface 2 every number in user space is a scheduler number of the device, not a place in a ring |
| `BO_PRESENT_MARK` | No new field in A2. It records the file's last number for each ring, and gives the highest one that is not done. app_server reads it again after each wait. A7 adds the ring (section 7) |
| Activity | Video time is counted under `R5_GPU_ENGINE_VIDEO_DEC`. ActivityMonitor can then show it (decision 14 of `docs/design/GPU-SENSORS.md`) |

The tables stand after the vendor block, not in the common part as this design first said. The R5 DRM library is a prebuilt package, and a longer common part would move the vendor block for a library that is older than the kernel.

In the common core:

- **One queue per file per ring.** Today a file has one queue, first in, first out. With one queue a long video job would hold back the window that shows it. Vulkan already describes the order between queues with semaphores, and the core already waits for sync objects before it writes a job.
- **`retired` in the fence page** stays "all jobs of this file up to this number are done". With two rings a later job can finish first, so the core has to compute it over both.
- **Backend table:** new entries at the end for a submit on a given ring, the job check, its state, and the stop of these engines before a reset of the GPU. The entries of the graphics ring stay. The entry for the reset of one engine comes with step A6, together with the code that calls it.
- **The 64 live jobs** are shared by all rings. A limit per ring keeps a video from taking all places, and the other way round.

**Built in step A4 (27 Dec 2026), without a video engine to try it on:**

- The AMD front end of the DRM library answers `HW_IP_COUNT`, `HW_IP_INFO`, `MAX_IBS` and `VIDEO_CAPS` for the decoder from the driver's tables, and only while the ring takes jobs. The answers are asked from the driver each time, because the engine can stop. An encoder and the JPEG decoder stay absent.
- Two answers come from the AMD vendor block, and step A3 has to fill them in: the version of the engine (`hw_ip[6].ip_discovery_version`, from the chip's own discovery table) and the version of its firmware (`firmware[14]`, from the header of the file that was loaded). RADV reads both when the ring is there. With a firmware version of 0 it finds the engine and offers no video, which is the safe answer.
- `r5-video-test` prints which formats and sizes Vulkan offers. Decoding the test videos and comparing the pictures needs R5's own FFmpeg (step A1), and comes with it.

What the review of step A2 left for the later steps:

- **A3, the wait for a hardware ID.** The core gives a job 100 ms to get one (`kRoomWaitUs`); after that the whole file is lost. A long decode job may need more. The recording gives the numbers.
- **A3, room on the ring.** The video ring must hold the 16 jobs that the core lets it have (`R5_RING_JOBS`).
- **A3, the TLB.** The video engine's TLB is flushed before freed memory is used again. Today only the graphics engine's is.
- **A3, `ring_holds`.** It answers from the driver's own memory, because the core also asks during a reset (`r5_gpu_backend.h`).
- **A3, closing the graphics device.** When the last program closes it, `radeon_hd_uninit()` calls `r5_gpu_amd_detach()`, and `gpu_detach_clients()` marks every job as ended. A second ring may still run one then, and its buffers could be given back too early. The driver has to stop the other engines first, or keep that memory.
- **A3, shutdown.** The other engines have to be stopped at a restart and at power off, before their memory goes. The hook that exists stops only the graphics engine.
- **A6, after a sleep.** `restart` starts the other engines again after a reset. After a sleep nothing calls it, so A6 decides who does.
- **A6 or earlier, sync files.** The export of a sync file can wait up to 5 seconds. Measure that with a real video ring.

In the DRM library, the AMD front end answers `HW_IP_INFO`, `HW_IP_COUNT`, `FW_VCN` and `VIDEO_CAPS` from these tables, and passes the IB's engine on as a ring. The Intel front end reports the video engine in `ENGINE_INFO`, accepts it in a context's engine map, and answers `HUC_STATUS`.

## 7. Media Kit and MediaPlayer

### The route

| Route | For | Against |
|---|---|---|
| **FFmpeg's Vulkan decoder** (chosen) | One route for AMD and Intel. FFmpeg reads the stream, keeps the reference pictures and can go back to its software decoder | R5 has to keep its own FFmpeg recipe up to date |
| FFmpeg with VA-API | Most used on Linux | Needs libva and a second driver interface: Mesa's Gallium driver for AMD, which R5 does not build, and Intel's separate media driver |
| Our own code on Vulkan Video | FFmpeg could stay at 6.1 | We would write the reading of every format ourselves, with all the damaged files that exist |

The FFmpeg recipe lives in the repository, as those of Mesa and PDFium do. It is built with `--enable-vulkan`, without `--enable-gpl` and `--enable-nonfree`, and with the libraries that the HaikuPorts package uses, after a check of each licence. HaikuPorts programs that need `ffmpeg6` can keep that package next to it.

The libraries are not a package of their own on a computer. They are in `haiku_datatranslators`, the package of the plugin, under names that only the plugin asks for (`docs/FFMPEG.md`). The update service replaces packages that a computer has and never brings a new one, so a separate package would not reach a computer that updates. The recipe's own package, `r5_ffmpeg`, is an input of the build, like Skia's and PDFium's.

### The decoder

- The plugin makes one Vulkan device per program, the first time a video could use it. app_server's device is not involved.
- FFmpeg asks which picture format to use (`get_format`). The plugin answers "Vulkan" when the driver has the format, the bits and the size, and the software format otherwise.
- **First version, with a copy.** The graphics card copies the picture into memory that the processor can read quickly (`av_hwframe_transfer_data`). The plugin converts it as it does now, from NV12 or P010. This works for every existing application, because `BMediaTrack::ReadFrames()` does not change.
- **When something goes wrong during a video,** the plugin opens the software decoder and gives it the packets since the last key frame again, which it keeps for this purpose. The video stands still for a moment and goes on. The amount kept is limited; when it is not enough, the picture stays until the next key frame.
- It never tries the graphics card again for that file. After a lost device it does not try again in that program.
- A setting in the Media Kit's own settings file turns hardware decoding on and off. It is for testing and support. There is no switch in Settings.
- A video that changes size halfway keeps the size that the application was told. Later pictures are made to fit in it, with black at two sides when their shape is another one.

**Built in step A5** (`HardwareVideo.cpp` and `AVCodecDecoder.cpp` of the plugin, `docs/FFMPEG.md`, "Video on the graphics card"). It is off by default until it has worked on a computer with a video engine. The packets that are kept are at most 64 MiB and at most 2048. An error from the driver counts as a lost device; an error in the stream does not.

### Without the copy

4K video at 60 pictures per second is 0.75 GB per second as NV12 and 2 GB per second as `B_RGB32`, for each time it is copied. That is worth avoiding.

MediaPlayer gets a second way to show video:

1. It asks the decoder for the picture as a Vulkan image instead of pixels.
2. It converts colours, scales and draws the subtitles in one shader, on the graphics card.
3. It shows the result through `VK_RFIVE_view_surface`. app_server already takes such pictures without a copy, also under glass, shadows and rounded corners.

**A finished picture must not wait for a later decode job.** The present mark records the last job of the file on every ring. MediaPlayer decodes ahead, so the mark of a finished picture would also name a decode job of a later one, and app_server would show the picture too late. In step A7 the window system part of Mesa (WSI) names the ring of its own copy when it sets the mark, ring 0, and the kernel records only that ring. That is enough: the copy waits for its own decode job through a semaphore, so when the copy is done, the decoding of that picture is done too. The program still cannot give a number of its own. `R5_GPU_BO_PRESENT_MARK` gets a field for the ring in that step.

app_server does not change for this. The colours must match those of the software path for BT.601, BT.709 and BT.2020, in full and limited range.

The call for step 1 is new, and applications outside R5 can use it too. The owner chose `BVideoPicture` and `BVideoView` in the Graphics Kit for it (28 Dec 2026, `docs/design/GRAPHICS-KIT.md`, "Video"). MediaPlayer uses them for all videos, also for those that the processor decodes.

In MediaPlayer the frame still goes from the producer to the consumer in a media buffer, so the timing and the dropping of late frames are those of before. The picture itself waits in the node manager under the ID of that buffer, and the buffer stays empty. The view says each moment whether it wants pictures or bitmaps. When that changes, or when there is a new device, the producer reads the current frame again, also while the film is paused.

Written on 28 Dec 2026 and off by default (`docs/FFMPEG.md`, "Showing it without a copy"). The change of the present mark is a pull request of its own.

Showing the video on a plane of its own in the display engine, with the graphics engine asleep, saves the most power in full screen. It depends on Display Core and is not part of this plan.

### What an application sees

Nothing changes in the Haiku API or ABI. An application that reads frames gets the same frames. `GetCodecInfo()` keeps its short name, and its long name says when the graphics card does the work, so that MediaPlayer's file information can show it.

## 8. Licences and patents

These are facts for the owner, not legal advice.

| Part | Licence | Notes |
|---|---|---|
| `green_sardine_vcn.bin`, `renoir_vcn.bin` | `LicenseRef-LICENSE.amdgpu` | Binary redistribution, as the AMD firmware already in R5 |
| `kbl_guc_70.1.1.bin`, `kbl_huc_4.0.0.bin` | `LicenseRef-LICENSE.i915` | Redistribution in binary form without changes, with the notice. No reverse engineering. It contains a limited patent licence for use with an operating system under an OSI-approved licence |
| FFmpeg 8.1, without GPL parts | LGPL-2.1-or-later | Today's package is LGPL-3.0 (`--enable-version3`). Shared library, source offer |
| Mesa (RADV, ANV) | MIT | Already in R5 |
| R5 kernel parts, interface, library | MIT | |

- **Mesa** calls H.264, H.265 and VC-1 its patent codecs. `-Dvideo-codecs` leaves them out by default (`all_free`), and its description says that distributors may want to ask their legal department.
- **R5 already ships** software decoders for H.264 and H.265, in FFmpeg. Decision 1 adds the code that drives the hardware decoders in Mesa.
- Whether a licence for the hardware covers the software that drives it is a legal question. This document does not answer it.
- Decision 1 is one build option: `-Dvideo-codecs=all_free,h264dec,h265dec`. No encoder and no VC-1. Going back means building Mesa without the last two; the applications then use the processor again.
- Before anything is added: the report that `docs/LICENSING.md` asks for, the rows there, `THIRD_PARTY_NOTICES.md`, and the licence texts.

## 9. Steps

AMD is finished before Intel begins. "Compare" always means: the decoded picture before colour conversion, by checksum, against the processor's. These formats prescribe the exact result, so one different bit is an error.

QEMU has no video engine, and Lavapipe has no video decoder. FFmpeg can decode FFV1 with ordinary shaders, though, and Lavapipe runs those. An FFV1 file with the setting `test_any_codec` therefore goes the whole way in QEMU: the Vulkan device, pictures in its memory, the copy back and the switch to the processor. The video engine itself needs hardware.

### AMD

| Step | What it gives | In QEMU | Stick | How a mistake shows |
|---|---|---|---|---|
| **A0** Recording | The reference for everything below | No | Linux stick, one start | A phase is missing, or Linux's own pictures do not match |
| **A1** FFmpeg 8.1 and the plugin on it, processor only | Newer decoders. No graphics card yet | Yes: all test files, sound too, compared with FFmpeg 6 | No | Checksums, files that no longer open |
| **A2** Rings in the interface, the core and the library | One queue per ring. Still only ring 0 on real hardware | Host tests of the queue, the fence page and the job check | With A3 | Graphics self-test and Vulkan tests as before |
| **A3** Firmware, start, ring test, first job, interrupt, stop | A create and a destroy job land their fence. Off by default | No | Stick 1. Includes the proofs that the fixed contracts ask for: `0xDEADBEEF`, restart, power off | A named line per phase, with the table and the registers against the recording |
| **A4** RADV with H.264 and H.265, `r5-video-test` | All test files decoded, compared and timed | Only that it says "no video engine" | Stick 2, with A5 | Number of the first picture that differs, and which plane |
| **A5** The plugin uses it, with the copy | MediaPlayer and every other application | The fallback, with a switch that makes the hardware path fail at picture n | Stick 2 | Compare through `BMediaTrack`, also across the switch to the processor |
| **A6** Hang, sleep, power off when idle | It can be left on | Host test of the hang rules | Stick 3: hang test, sleep during a video, one hour of playing | The desktop has to go on; the log names the engine |
| **A7** MediaPlayer without the copy | Less power, smooth 4K | The software path must look the same | Stick 4 | Test picture with colour bars, screenshot against the software path |
| **A8** On by default | Users have it, on supported hardware | | Same stick, if A6 and A7 passed | Battery and processor load against the processor path and Linux |

**Order.** A7 comes right after A5 (28 Dec 2026). WavePebble 3D and the games move to the Graphics Kit after that. The code of A7 is off by default as well, until a computer with a video engine has shown that it works, and A3, A4 and A6 are still needed for that.

### Intel

| Step | What it gives | In QEMU | Stick | How a mistake shows |
|---|---|---|---|---|
| **I0** Recording with `enable_guc=2` | The reference | No | Linux stick, one start | As A0 |
| **I1** Video engine: ring, context, interrupt, reset, stop | First job lands. Off by default | Host tests | Stick 1 | As A3, and the render self-test unchanged |
| **I2** GuC and HuC | `HUC_STATUS` 1, also after a reset | No | Stick 1 | Status registers in the log; RC6 still works |
| **I3** ANV patch, all formats | All test files compared | No | Stick 2 | As A4 |
| **I4** Hang, sleep, on by default | Users have it | No | Stick 2 | As A6 and A8 |

The Media Kit and MediaPlayer need no Intel work, except for tests. When a step fails on hardware, the whole path is compared with the recording again and all differences are fixed together, as `docs/HARDWARE-BRINGUP.md` says.

## 10. Risks, and what people notice

**What people notice.** The processor has less to do during a video. The battery should last longer and the fan should turn less, and 4K should play smoothly where it does not now. None of this has been measured in R5. A0 and A8 give the numbers, and nothing goes in What's new before that. AV1 does not get better on either computer; YouTube uses AV1 for part of its videos.

**Risks:**

1. **The second memory hub.** The display uses it too. A wrong value can take the picture away. That is why R5 writes only the contexts for programs, and why A3 has its own stick.
2. **The PSP load.** An extra item could disturb a sequence that took many boots to get right. It is last, optional and off by default. The table of the start is a new command on the same ring, sent when a video starts. When the PSP refuses it, video stays off and the desktop goes on.
3. **A job is a list of register writes.** Without the check in section 3 a program could write to any register the ring reaches.
4. **Two queues per file.** The core has assumed one order per file since it was written. Every use of a file's last number has to be read again in A2. The Vulkan tests on real hardware are the proof.
5. **Small jobs under one lock.** Video adds work to the GPU lock of the core. A4 measures desktop latency during a video.
6. **RADV on this generation.** Mesa calls it experimental with older firmware. Fewer people test it than newer chips. The comparison per picture finds errors that nobody sees.
7. **ANV's flag.** Intel's decoder is off by default in Mesa, so expect errors there. A format that fails the comparison stays on the processor.
8. **GuC and HuC.** More firmware, a new load after each reset, and an effect on power saving that is not known yet.
9. **Our own FFmpeg.** Security fixes become our job. The recipe needs an owner and a place in the update steps.
10. **Damaged and hostile files.** The stream now also reaches a firmware and a kernel driver. A5 runs a set of damaged files; the computer must stay up and the processor must take over.

## Not in this plan

- Making videos (encoding), and JPEG pictures on the graphics card.
- The browsers. They have their own FFmpeg and their own video process. The kernel part and Mesa will be ready for them.
- A display plane for full-screen video.
- The blitter engine of Intel, the other half of #5282.
