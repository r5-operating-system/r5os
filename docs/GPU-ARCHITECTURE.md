# GPU architecture

This is how R5 Operating System (R5) moves 2D and 3D rendering onto the GPU, without breaking Haiku compatibility, and while keeping the software path. It builds on [`GRAPHICS.md`](GRAPHICS.md). That document has the measured state of the hardware and the fixed GFX9 sequences.

## Decisions

These are settled. Change them only when the user asks.

1. **Haiku applications keep working, unchanged.** Applications use `BView`, `BBitmap`, `BGLView`/OpenGL and Vulkan. They never talk to the GPU directly. The GPU is an extra backend behind those APIs. `libbe` and its ABI do not change.
2. **Software always stays.** app_server's Painter (AGG), Mesa llvmpipe and Lavapipe stay installed and working. They are the path on every machine without a supported GPU: virtual machines, ARM64, RISC-V, and untested GPUs.
3. **When a supported GPU is present, rendering uses the GPU by default.** The software path is the fallback, not the default. The rules are under [Default and fallback](#default-and-fallback).
4. **The kernel side is a small R5 interface** in the GPU's Haiku driver (`radeon_hd` first), written by R5 itself. Linux `amdgpu` and `i915` are not ported. Most of their files carry an MIT-style notice. The reason is not the license: they are built on the Linux DRM core and kernel APIs, which Haiku does not have. Where a single file or table is MIT, it may be taken over with its notice (see [Licensing](#licensing)). **Temporary exception** (owner, 28 Dec 2026): the proof in `docs/design/GPU-LINUX-CORE.md` may build the MIT files of Linux 7.3's `i915` and `amdgpu` inside an R5 driver, within the limits written in `AGENTS.md`, section GPU. The owner chose on 29 Dec 2026 to go on this way, for AMD too; the limits stay.
5. **Vulkan is RADV** from Mesa. RADV talks to the R5 interface through the R5 DRM library, which has one front end per vendor. The AMD front end provides the part of `libdrm_amdgpu` RADV uses.
6. **Mesa updates have to be easy to take.** That is why there is a version contract between the kernel interface, that library and Mesa. See [Release mechanism](#release-mechanism).
7. **The R5 GPU interface header and the R5 DRM library are MIT** (decided by the user on 5 Nov 2026). See [Licensing](#licensing).
8. **Mesa with RADV is built from a recipe of R5's own,** in this repository (decided by the user on 5 Nov 2026).
9. **VulkanTeapot is the proof of concept for M4.** It is a fork of GLTeapot that draws through Vulkan: RADV when the GPU is available, Lavapipe otherwise.
10. **The render node is `/dev/gpu/radeon_hd/<n>`** (decided by the user on 5 Nov 2026). Other GPU drivers later get their own directory under `/dev/gpu/`.
11. **OpenGL is Zink on RADV.** radeonsi is not built (decided by the user on 5 Nov 2026). This is revisited only when measurements with Zink fall short, and then only on the user's request.
12. **The R5 GPU interface is vendor-neutral.** Buffers, address spaces, submission, fences and sync objects are the same calls for every vendor. Only the device information and the command-stream details are per vendor. Intel is the second vendor (see [Intel](#intel-second-vendor)).

## Layers

```
Applications (unchanged)
  BView / BBitmap        BGLView / OpenGL           Vulkan
        |                      |                       |
   app_server             libglvnd                Vulkan loader
   |        |                  |                    |        |
 Painter   GPU backend     Mesa: Zink -> RADV     RADV    Lavapipe
 (CPU)     (GPU)           or llvmpipe (CPU)      (GPU)    (CPU)
               \               |                   /
                \              |                  /
          R5 DRM library: libdrm.so.2 + one front end per vendor
          (AMD: libdrm_amdgpu.so.1 subset; Intel: i915 ioctls)
                               |
          R5 GPU interface: ioctls on /dev/gpu/<driver>/<n>
                               |
          kernel driver: radeon_hd (AMD, R5's own), or a maker's own
          driver in an R5 add-on (Intel i915, AMD amdgpu; off except
          on a card tested by R5): rings, interrupts, GART, VM, reset
                               |
                GPU (AMD GC 9.3 first, Intel Gen 9.5 second)
```

- **OpenGL goes through Zink** (OpenGL on Vulkan) on top of RADV, so there is only one GPU driver to maintain. radeonsi, Mesa's native OpenGL driver, is not built. It is only reconsidered if Zink falls short in measurements, and only when the user asks.
- **Display stays a separate track.** That is modes, more than one screen, vsync, and putting a frame on the panel. See `GRAPHICS.md`, "Two problems".
  - Since 30 Nov 2026, AMD Display Core drives the panel and HDMI on the 5625U. Since 1 Dec 2026 it is on by default on a release-supported GPU (`display_core false` turns it off); elsewhere it is opt-in, and without it the firmware scanout stays. On a card that is on in `r5_gpu_maker.h` (since 31 Dec 2026 every AMD card from GCN 1 on, except the few listed there as off; only `0x15e7` has run on a real computer) `amd_gpu` sets the screens instead.
  - Since 1 Dec 2026 there is an extended desktop (`multi_screen`, on by default; it needs Display Core for a second screen).
    - Interface: the accelerant's further screens reach app_server through the private hooks of `r5_display_outputs.h`.
    - Memory: each one gets its own buffer from the VRAM pool.
    - Drawing: app_server draws one desktop and copies each screen's part into its buffer, by CPU. GPU composition per screen is a later step.
  - The panel is still set up from scratch at start (a short black flash). The seamless-boot try froze the machine and was removed (`DISPLAY-CORE.md`, issue #4732).
- **Display uses AMD Display Core** (decided 30 Nov 2026). AMD's Display Core (MIT, unmodified, fetched at a pinned Linux release) runs in user space, beside the accelerant, as the AMD engine of `libr5display`. `libr5display` is R5's vendor-neutral display interface. The kernel side stays the small R5 interface above; Display Core is not a kernel port and brings no DRM core. See `DISPLAY-CORE.md`.

## Default and fallback

### Which path is used

At boot, `radeon_hd` decides per GPU:

1. The PCI ID is in the table **and** the family has reached the level `release-supported` for GPU rendering (the levels from `AGENTS.md`).
2. The firmware blobs match their hashes.
3. A **boot self-test** passes: the fixed GFX9 sequences (ring, fence, IB, DMA, and later compute) within a time limit.
4. No opt-out is set.

If all four hold, the GPU is **available**:

- app_server uses its GPU backend;
- Vulkan lists RADV first;
- OpenGL uses Zink.

If one fails, that GPU is **not available**. Everything then goes through software, and the log says why, in one line.

How M10 builds it (PR C):

- The checks are pure functions in `r5_gpu_checks.h` (host test `scripts/test-r5-gpu-checks.cpp`, `ok gpu checks <n> cases`). The line is `radeon_hd: gpu available` or `radeon_hd: gpu not available: <opt-out|not release-supported|switched off|firmware|selftest>`, once per boot, for a GC 9.3 device.
- Check 1 reads `r5Level` of the row in the radeon_hd device table. Only `0x15e7` (the 5625U, the one GC 9.3 machine tested) is `release-supported`. `0x1636` and `0x1638` stay opt-in until one is tested.
- Check 2 hashes the five blobs the start loads (`rlc`, `pfp`, `ce`, `me`, `mec`) with SHA-256 against `r5_gfx9_firmware.h`, the table `scripts/apply-amdgpu-fw.py` also checks at build time. Before M10 only the build checked the hashes.
- Check 3 is the fixed GFX9 start itself: the K0 fence with its readback, K1 and K2, each within its existing limit. It is the same test as after a reset. No new GPU work is added at boot.
- The result is `R5_GPU_CAP_AVAILABLE` (8) in `GET_INFO`, cleared again when the GPU is turned off after a hang. A failed check on a release-supported GPU refuses contexts and submits for that boot, as after a second hang. OpenGL (Zink) and RADV presenting read the bit, not the settings file. A named `gpu_present true` or `gpu_opengl true` in the settings of the render node's driver is the development override: presenting and Zink then use a GPU that renders without the bit, for a GPU that is not release-supported (`gpu_opengl` since I3c and #5335, 13 Dec 2026). A named `gpu_compositor true` does the same for the compositor and Skia (Intel I7, 13 Dec 2026). app_server's GPU copy stayed opt-in in M10 (decision 1). Since M13 (stick 65, owner 20 Nov 2026) `GET_INFO` also has `R5_GPU_CAP_RELEASE` (16), set only with `R5_GPU_CAP_AVAILABLE` on a release-supported GPU without `gpu false`. app_server turns on its GPU copy (`gpu_app_server`) and the compositor's direct scanout (`gpu_compositor_scanout`) by default when both bits are set.
- On a release-supported GPU these switches default to on: `gfx9_ring`, `gfx9_kernel`, `gfx9_irq`, `gfx9_gart`, `gfx9_vmids`, `gfx9_vmid_per_file`, `gfx9_pasid_map`, `gpu_render`, and in userland `gpu_present` and `gpu_opengl` (while the bit is set), and `gpu_app_server` and `gpu_compositor_scanout` (while `R5_GPU_CAP_RELEASE` is set, M13), and `gfx9_wc_gtt` (the CPU mapping only; the GPU page stays snooped, and the AMD64 direct map follows, `docs/KERNEL.md`). `false` in the settings turns one off, for development. `gpu false` turns all of them off. `gfx9_workload`, `gfx9_compute`, `gpu_selftest`, `gpu_copy_debug` and the isolation test stay opt-in. `gpu_debug` (default off) counts submits, virtual-address maps, buffer creates and CU reads, keeps the first 20 of each in full, and prints one line every 10 seconds. `gpu_trace` (default off) prints every one of those lines. `gpu_debug` does not. Errors are logged either way.
- `gpu_compositor_scanout` stays on AMD as before; on `intel_extreme` it is ignored and P6 is off since 17 Dec 2026, A1 removed, see #5649. Since 29 Dec 2026 it works where the maker's own driver renders (`driver` in `GET_ACTIVITY` is not empty), where the settings name it `true`, and by default (31 Dec 2026) where that driver has the screens too (`intel_gpu_screen`): that driver takes the screen's memory out of the caches. The PM4 copy of `GPUCopy` stays on graphics 9.3; there the compositor's Vulkan copy or the processor does it.

### Opt-out and choice

- System-wide: `gpu false` in the `radeon_hd` driver settings turns off all GPU use. Login and the desktop then run in software.
- Per application: the usual variables, `VK_ICD_FILENAMES` or a device choice in Vulkan for Lavapipe, and `LIBGL_ALWAYS_SOFTWARE=1` for llvmpipe.
- The test switches from the bring-up (`gfx9_ring`, `gfx9_workload`, `gfx9_compute`) stay until the boot self-test replaces them. After that they are only for development.

### When things go wrong

- **GPU hang:** the driver detects a timeout, sends a mode-2 reset (already present for Renoir), and repeats the self-test.
- **Hang twice in one session:** the GPU stays off until the next boot. app_server falls back to Painter. Running Vulkan applications get `VK_ERROR_DEVICE_LOST`. The log says so.
- A failure in the GPU path must never take down Login or the desktop (already a rule in `GRAPHICS.md`, "Fallback").

### From opt-in to default

Today the GFX9 ring is **opt-in** on every GPU that is not release-supported. The GPU becomes the default per GPU family, as soon as that family reaches `release-supported` for GPU rendering. Until then the opt-in stays. The first family is GC 9.3 (Renoir, Barcelo, Cezanne) on the reference machine. On a release-supported GPU the ring is already the default (`AGENTS.md`).

**How a family becomes the default, for every vendor (13 Dec 2026).** `radeon_hd` has one device table, in `radeon_hd_devices.h`. Each row has a support level (`R5_GPU_LEVEL_*`, `r5_gpu_checks.h`). Only a row at `R5_GPU_LEVEL_RELEASE` gets the GPU by default: the driver gives the level to the core (`r5_gpu_set_level()`), and every GPU switch follows one rule (`r5_gpu_switch()`): "gpu false" turns it off, a named value wins, otherwise it is on only for a release row. The four checks at boot (`r5_gpu_check_reason()`) and the release bit in `GET_INFO` (`R5_GPU_CAP_RELEASE`, which app_server's GPUCopy and the compositor's scanout read) come from the same level. So a family moves to the default by raising its row, in one change, after it has met the steps above on its hardware; nothing else changes. Today only AMD's `0x15e7` row is release-supported. Cards that a maker's own driver renders on have a table of their own, `r5_gpu_maker.h`. Those drivers are to be on for every card they know, with a check at each start (owner, 31 Dec 2026; `docs/design/GPU-LINUX-CORE.md`, section 16). R5's own drawing driver for Intel left R5 after 29 Dec 2026.

Skia drawing is the default as of 19 Nov 2026 (M13 step 5): on RADV when the GPU passed its checks. Without a supported GPU (since 7 Dec 2026, #4939, owner 6 Dec 2026) Skia draws with its CPU raster backend straight into each window's memory, and Lavapipe only composes (shadow, glass); `gpu_draw_raster false` keeps the older Lavapipe drawing as a test switch, not a user setting. `gpu_draw false` turns it off. Painter draws only in Safe mode.

## R5 GPU interface (kernel)

### Device node

`/dev/gpu/<driver>/<n>`: `/dev/gpu/radeon_hd/<n>` for AMD (decided), and `/dev/gpu/intel_extreme/<n>` for Intel (Intel's own driver, `intel_gpu`). Deliberately **not** under `/dev/graphics/`. app_server opens every device in `/dev/graphics/` as a screen. The render node is for applications and libraries; the existing `/dev/graphics/radeon_hd_*` stays for app_server and the accelerant.

### Finding the render node

One rule for every vendor, in one MIT header, `r5_gpu_node.h` (`distro/graphics/headers/private/r5gpu`; 13 Dec 2026, owner: "one shared platform for every vendor"): **`radeon_hd` first when `/dev/gpu/radeon_hd/0` exists, then every other driver under `/dev/gpu` that has a node 0, in directory order.** The first one is the render node programs use, and its driver's name is the name of its settings file (`/boot/system/settings/kernel/drivers/<driver>`, the old place in `/boot/home/config/settings/kernel/drivers` until R5 2027.1). With no render node the settings are `radeon_hd`'s, as before the second vendor. On AMD nothing changes: the same node, the same settings file, the same log lines.

| Call | What it does |
|---|---|
| `r5_gpu_driver_at(index, driver, size)` | The `index`-th GPU driver in that order |
| `r5_gpu_render_node(path, pathSize, driver, driverSize)` | `"/dev/gpu/<driver>/0"` and the driver's name (`driver` may be `NULL`) |
| `r5_gpu_settings_driver(driver, size)` | The driver whose settings hold the GPU switches: the render node's, else `radeon_hd` |
| `r5_drm_render_node(path, pathSize, driver, driverSize)` | The same as `r5_gpu_render_node`, exported by the R5 DRM library (`r5_translate.h`) for applications |

They return 0, `ENOENT` (no such GPU), `ERANGE` (a buffer too small; 64 bytes for a driver name and `B_PATH_NAME_LENGTH` for a path always fit) or `EINVAL`. The header is plain C and header-only, because the Vulkan WSI is also built into Lavapipe, which does not load the R5 DRM library; the R5 DRM library installs it for Mesa as `<r5/r5_gpu_node.h>`. Users: the R5 DRM library (device list, `drmOpen`, its log switches), the Vulkan WSI, EGL (`haiku-egl-render-node.patch`), app_server (`GPUNode`, so the compositor, GPUCopy and Skia), Login (`gpu_selftest`), the Information page, `r5-gpu-selftest`, `r5-gpu-isolation`, `r5-share-check`, `r5gpuinfo`, `r5-gl-test` and `user_boundary_test`. Additive: a call that shipped does not change.

What stays with `radeon_hd` on purpose: the `multi_screen` keys (where the Display page puts the screens) are read and written in `radeon_hd`'s file, because the extra screens are the `radeon_hd` accelerant's (Display Core), the only R5 display outputs so far. When a second vendor drives screens, the place and main screen, which belong to the computer and not to a GPU, move to a file of their own that first reads the old place. The accelerant device (`/dev/graphics/radeon_hd_*`), the AMD boot tools and the AMD steps of the boot checks stay AMD.

### Versioning

- `R5_GPU_API_MAJOR` and `R5_GPU_API_MINOR`, plus a capability bit field.
- `R5_GPU_GET_INFO` is call 0 and never changes.
- Until the first release candidate (alpha, beta, then RC; the owner's choice, 15 Dec 2026) a call changes whenever that is the right fix. Every caller in this repository changes in the same pull request, and this document says what changed. The kernel, app_server and the R5 DRM library ship together, so a change carries no compatibility code for an older kernel or library.
- From the first release candidate on, additive only, as with LibR5 in `AGENTS.md`:
  - a new call or field is added at the end;
  - a call that has shipped does not change;
  - a new struct size goes along in a `size` field, so old callers keep working.
- A breaking change raises `MAJOR`. The library refuses a `MAJOR` it does not know. RADV then reports no device, and Vulkan falls back to Lavapipe.
- **Interface 2.0** (15 Dec 2026, the owner's choice before R5 1.0; design `docs/design/GPU-SUBMIT-QUEUE.md`): every sequence number a program sees is a **scheduler number** instead of a ring number (below, "Work queue"). That changes what `CS_SUBMIT`, `FENCE_WAIT`, syncobj points, sync files, `BO_PRESENT_MARK` and the fence page's `retired` mean, so `MAJOR` went to 2. `r5_gpu_cs` and `r5_gpu_fence` carry struct version 2 (`R5_GPU_SEQUENCE_VERSION`); the kernel refuses version 1 with `B_MISMATCHED_VALUES` and one log line per file (`r5 gpu: CS_SUBMIT version 1 from an older R5 DRM library refused`). The R5 DRM library (`2.4.134-5`) reads `api_major` in `GET_INFO`: a driver of another major is not listed as a device and every call on its file fails with `ENODEV` (`r5 libdrm: the GPU driver speaks interface <n>, this library 2; the GPU is not used`). app_server's GPU copy and compositor check it too and stay on the CPU path. Every caller in this repository changed in the same pull request.
- **`SCANOUT_BO`, one struct** (15 Dec 2026): the struct has `which` and `display_offset`, for page flip and a scanout buffer per screen (below, "Scanout buffers and page flip"). The old struct is gone, the call has no version field, and the interface numbers stay 2.0.
- **`BO_FENCE`, a new call** (23 Dec 2026, #5586): added at the end (`+ 39`). No other call or struct changed, so the interface numbers stay 2.0. Limits: reads and writes count the same, and a job that names more than 32 shared buffers counts as using every shared buffer.
- **What AMD's cards of other kinds need** (30 Dec 2026, step L7): `READ_REG` has `instance`, the part of the card that is meant, in Linux's numbers (all bits: every part). `GET_INFO` has `visible_vram_bytes`, how much of the card's memory a program can look into; 0 is all of it. `BO_CREATE` knows the domain `R5_GPU_DOMAIN_OA`, a counter of a GFX 11 card and not memory, and the flag `R5_GPU_BO_CPU_ACCESS`, a buffer that a program will look into. `VA_MAP` knows `R5_GPU_VA_UNCACHED`. A driver may let one part of a buffer have more than one address in a file. `r5_gpu_info` and `r5_gpu_read_reg` each grew by 8 bytes; no reserved field was used. That goes for every driver, `radeon_hd` and `intel_extreme` too, although their answers did not change. A libdrm package from before this looks for the vendor block 8 bytes too early, or does not get it, and its `READ_REG` is refused. Programs then have no use of the card, on AMD or Intel, and are drawn in software. **So an image with this needs a libdrm package from the same source: 2.4.134-14 or newer.** Mesa's own calls (EGL, Zink and the window code) read only the first 32 bytes, which did not move, so Mesa itself can stay. The interface numbers stay 2.0, and there is no path for the older library.
- **For the cards of Intel's driver `xe`** (30 Dec 2026, #6398, step L6d of `docs/design/GPU-LINUX-CORE.md`), additions only, so the interface numbers stay 2.0. `visible_vram_bytes` of the first block says the same as the one in Intel's own block:
  - `VA_MAP` and `VA_REPLACE` take `R5_GPU_VA_MEMORY_TYPE` with `memory_type`, the place of the old padding: how the card keeps this memory in its caches (Intel's PAT index). A driver that has no such types refuses the flag in R5's shell; without the flag the driver chooses, as before.
  - `BO_CREATE` takes `R5_GPU_BO_NO_CPU`: no program looks into this VRAM, so it may be where the processor cannot see it, and `BO_MAP` of it may fail. A driver that does not know the flag makes an ordinary buffer.
  - `VA_UNMAP` with address, offset and size 0 takes the buffer away from every address it has. Only R5's shell knows this.
  - `GET_INFO` has a second block for Intel, `r5_gpu_intel_xe_info`, with `vendor_block_version` 2. Arc A has it too, with platform number 18 (31 Dec 2026). It begins with the first one, and ends with a table whose size differs per card, so a program asks for the common part first. A buffer that is too small for the whole block gets nothing of it, as before. So a library that does not know these cards finds an empty block and refuses the card, and programs draw in software.

### Calls in version 1

The three sensor calls (`+ 35` to `+ 37`, API minor 1, 13 Dec 2026) are answered on the render node and on the read-only **sensor node** `/dev/sensors/gpu/<driver>/<n>`. The sensor node accepts only `O_RDONLY`, makes no GPU address space and counts against no open limit, so ActivityMonitor, ProcessController and Settings read it as often as they like. radeon_hd publishes it always (unless `gpu_sensors false`), intel_extreme together with its render node. The busy time is counted where a job retires (`r5_gpu_eop()`), so the submit path does not change. Programs read through `libr5power.so` (`<SensorRoster.h>`, `docs/LIBR5.md`), not through these numbers.

| Call | Purpose | Corresponds to (libdrm_amdgpu) |
|---|---|---|
| `GET_INFO` | Common part: version, capabilities, vendor, PCI ID, VRAM and GART sizes, the GPU address-space layout, clock frequency of the timestamps. Then a **vendor block** with its own size and version: for AMD the fields RADV needs (family, GC version, shader engines and CUs, `GB_ADDR_CONFIG`, firmware versions); for Intel `r5_gpu_intel_info` (I3a, 11 Dec 2026): PCI device and revision, graphics version, platform, LLC, the MOCS table the kernel programmed, the slice, subslice and EU fuse masks with their maxima, the PPGTT and global GTT sizes, and the engines with the `CS_SUBMIT` ring of each. Since 29 Dec 2026 it has a number for every platform from Broadwell to Alder Lake and for their MOCS tables (31 Dec 2026: Meteor Lake and Arrow Lake too, platform 17 and table 6, with 127 as the version for 12.70), and `huc` in the place of its padding: whether the small processor that H.265 needs is off, runs or did not start. The size of the block and the place of every other field did not change. The timestamp clock and the memory stay in the common part. After the vendor block comes the **table of rings** (`r5_gpu_engine_table`, 27 Dec 2026, "More than one ring" below) | `amdgpu_query_info`, `amdgpu_query_gpu_info`, `amdgpu_query_firmware_version` |
| `READ_REG` | Read a register from a fixed allow-list (for example `GB_ADDR_CONFIG`). Anything outside the list is refused. For AMD's cards of before Vega the list is `amdgpu`'s own | `amdgpu_read_mm_registers` |
| `CTX_CREATE` / `CTX_DESTROY` | Context with its own GPU address space (VMID) | `amdgpu_cs_ctx_create`, `amdgpu_device_initialize` |
| `BO_CREATE` / `BO_FREE` | Buffer in VRAM or GTT, flags for CPU access. Returns a handle and, for CPU access, an area | `amdgpu_bo_alloc`, `amdgpu_bo_free` |
| `BO_MAP` | Area for the CPU mapping | `amdgpu_bo_cpu_map` |
| `VA_MAP` / `VA_UNMAP` | Buffer at a GPU address in the context. A driver may allow only whole buffers, each at one address per file (Intel's `i915` in the proof); anything else is then `B_NOT_SUPPORTED`, and nothing has changed | `amdgpu_bo_va_op` |
| `CS_SUBMIT` | IB list, buffer list, dependencies in and out, and the ring (0, or another usable ring of the table in `GET_INFO`). Returns a scheduler number at once; the job may still wait in its file's queue (interface 2, "Work queue"). A driver may take fewer IBs in one job than the interface; more is `B_NOT_SUPPORTED` | `amdgpu_cs_submit_raw2` |
| `FENCE_WAIT` | Wait for a scheduler number, with a timeout: done when that job retired or ended | `amdgpu_cs_query_fence_status` |
| `SYNCOBJ_*` | Create, wait, signal, export and import of sync objects | `drmSyncobj*` |
| `BO_EXPORT` / `BO_IMPORT` | Share a buffer with app_server for presentation | `amdgpu_bo_export` / `import` (dma-buf) |
| `FENCE_PAGE` (`+ 34`) | Read-only block of the file's syncobj states and retired sequence, so a decided wait needs no call ("Fence page" below) | — (Linux reads its fences through `dma_fence` in the kernel) |
| `GET_SENSORS` (`+ 35`, 13 Dec 2026) | Temperatures (edge, hot spot, memory, in milli-°C), the graphics and memory clock (kHz), the firmware's load (per mille), and the throttle reasons (thermal, power, current, other). A backend fills only what its card has; a count of 0 is "no sensor". `docs/design/GPU-SENSORS.md` | `amdgpu_query_sensor_info` (`AMDGPU_INFO_SENSOR`) |
| `GET_ACTIVITY` (`+ 36`) | The capabilities (available, lost), vendor, device, name, the maker's driver that draws (`driver`: "i915" or "amdgpu", empty for R5's own; since 29 Dec 2026, from reserved bytes), dedicated and shared memory in use, and per engine the busy time R5's core measures itself (`MEASURED`) or the firmware's percent (`FIRMWARE`) | — (Linux: `gpu_busy_percent` in sysfs, fdinfo) |
| `GET_CLIENTS` (`+ 37`) | One team with the GPU open per call: its files, its busy time per engine, the memory of the buffers it made. The cookie is the team to search from | — (Linux: `/proc/<pid>/fdinfo`, `drm-engine-*`) |
| `SYNCOBJ_FENCE` (`+ 38`, 13 Dec 2026; moved from `+ 35`, which the sensor calls took first) | `GET`: the ring sequence after which a syncobj point is signalled (0: now). `SET`: a syncobj point that is signalled when the ring retires a sequence. The library's sync files are ring sequences (`docs/design/INTEL-GPU-PLAN.md`, step I3d); an older kernel answers `B_UNSUPPORTED` and the library waits on the CPU | `drmSyncobjExportSyncFile` / `ImportSyncFile` (`sync_file`) |
| `BO_FENCE` (`+ 39`, 23 Dec 2026, #5586) | `SET`: this job of the caller uses these shared buffers. `GET`: the highest scheduler number, of any file, of a job that still uses this buffer. The Intel front end uses it for buffers more than one program has, so `GEM_WAIT`, `GEM_BUSY` and `SET_DOMAIN` also wait for the other program's work. The AMD front end never sends it | the fences in a buffer's `dma_resv` |

### What the kernel driver does

These tasks move from the accelerant into the kernel driver:

- **Owning the GPU.** With `gfx9_kernel true`, the kernel driver programs the rings and the memory controller. The accelerant logs `GFX9 owned by the kernel` and does not start the command processor. The fixed sequences from `GRAPHICS.md` stay unchanged and keep their readback check. Without that key, the accelerant still starts the GPU inside app_server.
- **Interrupts** through the IH ring: with `gfx9_irq true`, the end-of-pipe fence reports itself. The 5625U boot used MSI irq 61.
- **GART:** with `gfx9_gart true`, the GPU reads and writes a 1 MiB buffer in system memory. The 5625U boot matched all 262144 dwords and then ran an indirect buffer from that window.
- **Address space per context** (VMID 1–15, page tables). VMID 0 stays for the kernel.
- **Simple scheduling** per ring: FIFO with time limits, plus hang detection and reset.

### Work queue (interface 2, 15 Dec 2026)

Design and the reasons: `docs/design/GPU-SUBMIT-QUEUE.md` (K14 of GPU performance round 1). Linux has the same split in `drm_sched`: the submit call queues, a scheduler writes the ring.

- **`CS_SUBMIT` does not wait.** It checks the call, gives the job the next **scheduler number** (one 64-bit counter for the device, from 1) and puts it in its file's queue. When the queue is empty, its waits are met and the ring has room, the same thread writes it to the ring at once, as before. Otherwise the retire thread writes it later, each file's oldest job first, the files in turn. The only wait left in `CS_SUBMIT` is for a free job slot (64 live jobs, at most 16 queued per file).
- **The ring write is the old code.** `gpu_job_write()` runs what `CS_SUBMIT` ran before, in the same order: the IB checks, the cache-line flushes, the debug and PASID, the VMID, the vendor's `user_submit`. Nothing in the vendor ops or below changes, so the GFX9 contracts in `GRAPHICS.md` (ring order, registers, PSP, firmware, ring contents, the reset and the stop at shutdown) do not change. Ring numbers stay inside the kernel and the vendor drivers.
- **Done.** A scheduler number is done when it was handed out and no live job carries it: the job retired from the ring, or it ended without running. A file has one queue per ring, and each ring retires in order. On one ring a file's own numbers finish in order; on two rings a later one can finish first. The fence page's `retired` therefore stops before the oldest job of the file that still runs or waits. Numbers of different files can finish out of order.
- **Waits** of a queued job look only at jobs submitted before it, and a binary wait compares with the point the syncobj had at `CS_SUBMIT`. A job that waits for and signals the same syncobj (RADV's queue syncobj) does not wait for itself.
- **A job that fails after `CS_SUBMIT` returned** (its waits not met in 15 s, no ring room or no VMID for 100 ms, an indirect buffer no longer mapped): it ends, its signal points are set so no waiter hangs, its file is lost as after a hang (`ECANCELED`, Vulkan reports device lost), and the rest of that file's queue ends with it. Log: `r5 gpu: queued job <n> failed: wait|room|vmid|mapped|flush|ring|lost`. Before the queue, the same cases refused the `CS_SUBMIT` itself.
- **Hang, reset, close, stop.** A loss or a reset ends every job, queued ones too; every file that had a context is lost by the hang policy anyway. During a reset nothing is written. Closing a file ends its queued jobs. At driver stop the queues end before the vendor's stop hook.
- **gpu_debug**, every 10 s while jobs went through: `10 s submit direct <n> queued <n> failed <n> queue depth max <n> queue to ring us avg <n> max <n>`.
- **Host test:** `scripts/test-r5-sched.cpp` runs the decisions of `r5_sched.h` (done, next job, binary wait point, write, wait or fail) on a model ring.
- **Memory accounting** per team, released when a team ends.

### More than one ring (27 Dec 2026)

The first step of video decoding in the code (step A2 of `docs/design/VIDEO-DECODE.md`). The interface, the core and the R5 DRM library can use rings next to ring 0, the graphics ring. R5's own drivers have only ring 0, and there `CS_SUBMIT` refuses every other number. The makers' own drivers (`docs/design/GPU-LINUX-CORE.md`) offer more, for video among others (`linux-layer/i915/r5_i915.c`, `linux-layer/amdgpu/r5_amdgpu.c`).

- **The table.** `GET_INFO` ends with `r5_gpu_engine_table`: one row per ring (engine, the number for `CS_SUBMIT`, the alignment of a job's address and size, whether it takes jobs now) and one row per video format. It stands after the vendor block, at `sizeof(r5_gpu_info) + vendor_block_size`, so nothing in front of it moves. The R5 DRM library is a prebuilt package; with the table inside the common part, a kernel that is newer than that package would give it a vendor block in the wrong place. A caller with a buffer that ends before the table does not get it. `size` 0 means that the driver has no table; Intel's `i915` fills it.
- **A queue per file per ring.** A file's jobs for one ring go to it in order. Between two rings, also in one file, only sync objects give an order, as Vulkan describes it.
- **Places.** Of the 64 live jobs, each usable ring next to ring 0 has 16 of its own and ring 0 has the rest. Without such a ring, ring 0 has all 64. At most 16 jobs per file wait in the queue of each ring.
- **Numbers.** `sequence` stays a scheduler number of the device. With two rings a file's later job can finish first. The fence page's `retired` then stops before the oldest job that still runs, so "every job of this file up to `retired` is done" stays true. `BO_FENCE` remembers the last job for each ring, and answers with the highest one that is not done; a reader that waits asks again. `BO_PRESENT_MARK` remembers only the last job on ring 0 (since 28 Dec 2026, video decoding step A7). Everything that is shown is drawn there, and a job on ring 0 starts after the jobs that it waits for. The last job on the video ring can be for a later picture, and app_server would wait for it without need. The layout of the call did not change, so no package has to be built again. app_server reads the mark through `r5_mark_wait()` (`r5_share.h`), with one budget for all waits on an image.
- **Who may use another ring.** Only a file with an address space of its own. The driver looks at the job once (`ring_check`), and the core checks at `CS_SUBMIT` and again before the ring write that its buffers are mapped.
- **Hang.** The watchdog looks at each job on its own ring. A hang on another ring resets the whole GPU, like one on ring 0. Before that reset, and before the GPU goes off, the driver must stop the other engines (`rings_stop`), because the core gives memory back afterwards. If one does not stop, the reset is not tried, the GPU stays off, and the core keeps every buffer and page table that a job may use until the computer restarts, also when ring 0's driver says that its own engine stopped. The same holds when the chip does not answer after a sleep. A fatal error of ring 0's engine is blamed on a job of ring 0, however old a job on another ring is. A reset of one engine alone is a later step (A6).
- **Closing.** A file's page table stays until no other ring can use it any more (`ring_holds`). While such a table waits, the retire thread looks once a second, because no job or interrupt says when the wait ends.
- **During a reset and a sleep** no other ring takes jobs, and the core does not ask `ring_usable`. `engine_info`, `ring_seen` and `ring_holds` can still be called then, so they only read the driver's memory.
- **The driver's side** is eight entries at the end of `r5_gpu_backend.h`. A driver fills all of them or none. The entries of ring 0 did not change, nor did the GFX9 contracts in `GRAPHICS.md`.
- **The R5 DRM library** sends `AMDGPU_HW_IP_VCN_DEC` to the ring that the table gives for video decoding, and refuses it when there is none. All buffers of one job go to one ring. While that ring takes jobs, the library also answers RADV's questions about the decoder from the table (`HW_IP_COUNT`, `HW_IP_INFO`, `MAX_IBS`, `VIDEO_CAPS`); otherwise it says there is none. The driver puts the engine's version and its firmware version in the AMD vendor block.
- **What a driver with a video ring still has to do:** drop the video engine's TLB after an unmap and before freed video memory is used again, and start its engines in `restart`.
- **Host tests:** `scripts/test-r5-rings.cpp` runs the real core with a driver that offers a second ring. `scripts/test-r5-sched.cpp` tests the decisions, `scripts/test-r5-libdrm.c` the library.

### GPU address space in M4 and M5

- **VMID 0 stays the kernel's.** It holds the rings, the fence page, the system aperture and the kernel GART from M3. Applications never submit with VMID 0.
- **M4: one shared user address space.** VMID 1 gets real multi-level page tables, as `gmc_v9_0` builds them. Every client of the render node shares it. That is enough for `vulkaninfo` and VulkanTeapot, but it is **not isolation**. The layout follows what RADV expects from `amdgpu`: the low range (`virtual_address_offset` up to `virtual_address_max`) and the high range (`high_va_offset` up to `high_va_max`). The high range matters because RADV places 32-bit allocations at `address32_hi` (`0xffff8000` on GFX9). The VA manager lives in the DRM library, as in libdrm. A binary syncobj follows the latest submit. It is signalled when `submitted` is greater than 0 and `point` has caught up. A job signals it with that job's sequence. `submitted` rises at submit and `point` rises at retire. Reset sets both to 0. `DRM_SYNCOBJ_CREATE_SIGNALED` sets both to 1.
- **M5: one address space per open render node.** After that, two programs cannot see each other's buffers. The decisions:
  - **The unit is one open file of the render node**, as with an `amdgpu` file on Linux. Every context in that file shares that address space. RADV expects exactly that.
  - **VMIDs 1–15 are assigned per submission**, as `amdgpu_vmid_grab` does. A VMID is not a fixed seat, so there is no limit of 14 programs. Reusing a VMID for a different address space first invalidates that VMID's TLB. The fixed sequences in `GRAPHICS.md`, including the K2 invalidate word for VMID 0, do not change. Programming VMIDs 1–15 is a new, separate sequence.
  - **A GPU page fault** (an address outside its own space) stops only that address space. Its contexts report "lost", and RADV returns `VK_ERROR_DEVICE_LOST`. Other programs keep running. The faulting address goes to the syslog. Stick 32 faulted the caller's own address space and then lost the GPU. The driver wrote no fault line, and other programs did not keep running. The M5 row records that.
  - **A job that runs past its time limit** marks its address space "lost" in the same way. M5 does not reset the GPU. If the ring stays blocked, the GPU stays off until the next boot (see "When things go wrong"). The reset with a ring restart belongs to M10.
  - **Clean-up:** when a file closes, or its team ends or crashes, its jobs are retired or cancelled, and its buffers, page tables and VMID are released.
  - **Memory limits per address space**, as starting values in the radeon_hd settings: VRAM at most half of the carveout (256 MiB on the 5625U, whose carveout is 512 MiB; Windows reports 495 MB), and GTT (the computer's memory) as in the next point. A limit that is hit returns `ENOMEM`, so RADV can fall back or report it. RADV does not fall back itself (on Linux the kernel does, `amdgpu_gem_create_ioctl()`); since `libdrm-2.4.124-3` the R5 DRM library does, as that call: a VRAM request refused with `ENOMEM` is made in GTT, unless it is `DISCARDABLE` and does not name GTT itself (16 Nov 2026, the 5625U's Skia drawing stopped on a full VRAM). The largest single buffer goes up from the 64 MiB of M4 to the same limits. Page tables come from the same VRAM pool as the buffers, so the kernel keeps 8 MiB of it for them (`R5_VM_RESERVED_VRAM`, as Linux `AMDGPU_VM_RESERVED_VRAM`, v6.18 `amdgpu_vm.h`): a new VRAM buffer that would take that part is refused with `ENOMEM` and goes to GTT. A file's address space holds up to 1024 table pages (256 before 16 Nov 2026); only pages in use take VRAM. 16 Nov 2026, 5625U stick 2: on a full VRAM a new table page could not be made, a `VA_MAP` was refused and Skia drawing turned off. The log line `page table pool full` now says `used <n> of <capacity>`.
  - **How much of the computer's memory a program may hold** (29 Dec 2026 with a maker's own driver, `distro/graphics/gpu-shell/README.md`; 30 Dec 2026 in `radeon_hd`, #6444): all programs together have half of system memory, as Linux keeps TTM (`ttm_global_init()`). The last 1 GB of that half is only for app_server; with less than 4 GB in the computer that is a quarter of all. There is no limit of a quarter per file and no small number of buffers: a buffer counts 8 KB for what it costs the kernel, and all buffers together may cost 1/32 of the memory (8 GB: 32768 buffers, a quarter of them only for app_server). `gtt_bytes` of `GET_INFO` is what the file that asks may hold, so it differs per file; `shared_total` of `GET_ACTIVITY` is the half. The rule is `r5_share_limits_for()` and `gpu_memory_room()` in R5's own core and `Card::_CheckRoom()` in the shell. In `radeon_hd` one file can use about 2 GB at the same time: its page tables have 1024 pages (`kFileVmPages`).
  - **Pipeline sync.** Linux writes `COND_EXEC` and `WAIT_REG_MEM` when the VMID changes or the page tables are flushed. R5 has one VMID 1, so a user job does not write those packets. Two address spaces in M5 need them.
  - **Renoir page tables.** The 6 Nov 2026 capture `capture-20261106-194121` logs `vm size is 262144 GB, 4 levels, block size is 9-bit, fragment size is 9-bit`, and its indirect buffers sit at `0xffff8001…`. M4 programs that four-level, 48-bit table (`VM_CTX1_PT_END` `0x0000000fffffffff`). M5 keeps that table. `GET_INFO` reports `high_va_offset` `0xffff800000000000` and `high_va_max` `0xffffffffffbfe000`, the range v6.18 `amdgpu_kms.c` reports for this VM (`AMDGPU_VA_RESERVED_TRAP_SIZE` is `(2ULL << 12)`). `VM_CONTEXT1_CNTL` bit 7 (retry) stays off: R5 does not handle a retry fault.
- **Security.** The render node is published only when `gfx9_kernel`, `gfx9_irq` and `gfx9_gart` are on. Without those three the node does not exist, so RADV and the Vulkan loader stay quiet, as on Linux without amdgpu. A published node only accepts submissions when `gpu_render true` is in the driver settings. That is a development switch. With the node published and that switch off, the node only answers `GET_INFO`, so `vulkaninfo` shows the GPU and RADV reports that it cannot create a device; Vulkan then uses Lavapipe. Whether user IBs can reach VMID 0 addresses through the system aperture is checked in M4 and recorded in `GRAPHICS.md`. Stick 32 still booted with `gpu_render true`. Turning that switch off, and a standard account, were not part of that boot, so the switch stays. Isolation comes from M5, not from who is signed in. M10: on a release-supported GPU the node is published and accepts submissions by default (`gpu_render` defaults to on). Isolation then comes from M5's address space per open node (`gfx9_vmids` and `gfx9_vmid_per_file`, also on by default), not from the development switch.

### Sharing a buffer between teams (M11 step 3)

Built (`r5_gpu.h`: `BO_EXPORT`, `BO_IMPORT`, `BO_PRESENT_MARK`; the compositor uses it for zero-copy windows). The design is `docs/APP-SERVER-COMPOSITOR.md`, "Zero-copy design (step 3a)", with its open questions. In short:

- `BO_EXPORT` (`+ 17`) and `BO_IMPORT` (`+ 18`) kept their numbers. Export returns an export number in an opaque 128-bit field: unique and never reused, like an `area_id` (a 64-bit counter mixed with `secure_random_value()`), not a secret. The safety boundary is the kernel's check at import: only `/system/servers/app_server` (the check of `R5_GPU_SCANOUT_BO`), only for the team pinned at export (app_server passes `ClientTeam()`), once, within 5 s. At most 32 pending exports per file.
- One additive, vendor-neutral call at the first free number: `BO_PRESENT_MARK` (`+ 32`). The exporter records on its buffer the number of its file's last submit on ring 0 (since interface 2 a scheduler number); the kernel takes the number itself. app_server reads it and asks `FENCE_WAIT` with timeout 0. No sync objects are shared between teams; "free again" is a Haiku semaphore per image, made by the program and released by app_server.
- A buffer gets a reference count: each file's handle, each pending export, and a parked handle for GPU work in flight. The memory goes with the last reference.
- Haiku has no dma-buf, and no area is used for sharing (the kernel area of a buffer is not cloneable).
- Buffer slots: memory is the limit now, with a part that only app_server can use ("How much of the computer's memory a program may hold").

### Fence page (`FENCE_PAGE`, `+ 34`, 27 Nov 2026)

A wait that is already decided needs no call. `R5_GPU_FENCE_PAGE` (`+ 34`, additive; an older kernel answers `B_UNSUPPORTED`) gives the calling team a read-only area and the file's block in it (`r5_gpu_fence_page` in `r5_gpu.h`). The R5 DRM library reads that block and answers without an ioctl and without the kernel's GPU lock:

- `DRM_IOCTL_SYNCOBJ_WAIT` and `SYNCOBJ_TIMELINE_WAIT` when every handle is decided: signalled (`0`), or not signalled with a timeout of 0 (`ETIME`). The rule is the kernel's (`gpu_list_ready`, `gpu_list_submitted`), as an inline function in `r5_gpu.h` (`r5_gpu_fence_wait_list`).
- `DRM_IOCTL_SYNCOBJ_QUERY` (the point).
- `AMDGPU_WAIT_CS` and a dependency chunk of `CS` when the sequence is at or below the file's `retired`, the highest sequence of its own jobs that the kernel retired. A file's jobs reach a ring in order and the ring retires in order, and with jobs on two rings `retired` stops before the oldest one that still runs, so that sequence is done (interface 2: scheduler numbers of this file).

Everything else goes to the kernel as before: a wait that would block, an error case (a handle that does not exist; without `FOR_SUBMIT` a point never submitted), a binary syncobj whose point caught up while a job that lists it is still live (the kernel decides that with the ring's fence), a WAIT_CS whose sequence is above `retired`, every number that can be another file's job (a sync file's wait: another file's queue can still hold a job below this file's `retired`), and every answer while the block says `GONE`.

What the block holds, and who writes it:

- **Only this file.** One area per team, four blocks of 4 KiB, one per open file of that team (a fifth file gets `B_BUSY` and uses the ioctls). A block has the file's 128 syncobj slots (`point`, `submitted`, `LIVE`, `PENDING`: a job not yet retired lists it), the file's `retired`, `GONE` and `CLOSED`. No other team's file, no kernel address and no global ring number are in it. `retired` is only this file's own jobs.
- **Read-only.** The team's mapping is a clone with `B_READ_AREA` and `B_KERNEL_AREA`, the bits of the commpage: the program can neither write nor reprotect, unmap or delete it. Another team cannot clone it. A fork child shares the file and sees the same block through its copy of the mapping; that copy is the parent's whole area, so the child also sees the blocks of files the parent opens after the fork (never another team's data: the child started as a copy of the parent). `FENCE_PAGE` from the child is `B_NOT_ALLOWED`. After `exec()` the next call maps the area again.
- **Written at the release of the GPU lock.** `gpu_unlock()` writes every block whose file changed (each call except the buffer and address calls), the blocks of the files whose jobs a retire finished, and every block after a loss or a reset step. The block is then the state every call of that moment would see. A seqlock (`seq` odd while writing, release fences) keeps a reader from mixing two states; the library tries four times, then asks the kernel.
- **Reset and loss.** `GONE` is set while the device or the file's context is lost, while a reset runs and when the GPU is off, so every answer then comes from the kernel and its rules for a lost context (`ECANCELED`).
- **Close.** The block says `CLOSED`, gets a new `generation` and loses its slots. The area is not unmapped while the team lives, so a reader that still holds the pointer reads `CLOSED`, never a fault. The next file of the team that gets the block has a new generation; the library compares it with the one `FENCE_PAGE` returned. When the last file of a team closes, the kernel keeps the table entry and the pages while the team lives, and a later file of that team gets a block in the same area (since 29 Dec 2026, #6396; before, each such open left one more mapping in the program). The entry goes when the team has ended, or when its account is at its limit ("How many") and another team of that account needs one; then a team that still lives keeps its mapping, which holds the CLOSED pages, and its next file gets a new area.
- **How many** (31 Dec 2026, both in R5's own core and in `distro/graphics/gpu-shell`). There is no fixed table for all teams. Each account other than root has at most 64 entries, as many as open files. At that limit an entry of the same account without an open file goes, and its team gets another area with its next file. When all 64 are in use, the call gives `B_NO_MEMORY` and the program uses the ioctls. The areas without contents (`R5_GPU_VA_PRT`) are counted per file: 32 for each.
- **The library's binding** is per fd number (below 256). `DRM_IOCTL_VERSION`, the first call of every libdrm device, makes the next use ask the kernel which block the fd has now; a binding whose block says `CLOSED` or has another generation asks too. Nothing else re-asks, so creating a syncobj or a context costs no extra call (libdrm 2.4.124-7). Limit: a program that keeps a file open through a second fd, closes the first fd, gets that number back for another file of the same team without `DRM_IOCTL_VERSION`, and waits there on handles it never created, gets the answer of its earlier file. That is the program's own data, never another team's.

The library also no longer prints a syncobj wait that timed out (`ETIME`) unless `gpu_trace` is set: a poll is an answer, not a failure, and the print was a write to stderr per poll.

### Scanout buffers and page flip (`SCANOUT_BO`, 15 Dec 2026)

GPU performance round 1, findings A2 and A3. Before this, app_server had one scanout buffer per screen. The compositor copied each frame into the buffer the display was reading, so a frame could show half old and half new (A2). With a second screen the Vulkan copy went off entirely, and the CPU copied the desktop to every screen (A3).

**What changed in the interface.** `R5_GPU_SCANOUT_BO` (`+ 31`) keeps its number and gets one new struct, `r5_gpu_scanout`, with the new fields `which`, `display_offset` and `flags` and no `version` field. The old struct is gone, and the interface numbers stay 2.0 (Versioning, above). The caller check is unchanged: only app_server.

- `which = R5_GPU_SCANOUT_MAIN` is the buffer the call always returned, the boot frame buffer on screen, now also with its `display_offset`.
- `which = R5_GPU_SCANOUT_NEW` makes a new VRAM buffer of the caller's width, height and pitch. It is made the way `BO_CREATE` makes VRAM: cleared, owned by the calling file, counted in the file's VRAM and freed with `BO_FREE`. The pitch is at least `width * 4` and a multiple of 256 bytes (64 pixels of linear rows). The buffer is at most 64 MiB. Out: the handle, a GPU address in context 1 (as for `MAIN`), the size, and `display_offset`, the VRAM offset the display engine reads. Since 31 Dec 2026 `format` may be `R5_GPU_SCANOUT_RGB10` (10 bits a colour, red lowest) in place of `B_RGB32`, for a screen in HDR; a driver that cannot show it refuses.

The kernel only hands out the buffer. Putting it on screen is the accelerant's job, because Display Core runs in the accelerant (`docs/DISPLAY-CORE.md`). On a GPU without VRAM (Intel today) `NEW` is refused, and app_server keeps one buffer.

With AMD's own driver (`amd_gpu`, on by default only for the cards in `r5_gpu_maker.h`) the screen is in the kernel. `display_offset` is then a number that only its accelerant `r5_screen` knows, and `MAIN` is the picture that this accelerant made. The struct and the rules for app_server are the same.

**No version field.** The kernel and app_server ship in the same image, so the call has no version field and no path for an older kernel (Versioning, above). The kernel answers `B_BAD_VALUE` when the call's length is shorter than the struct, which keeps the copy-in inside the caller's memory, and when `size` is not `sizeof(r5_gpu_scanout)`, the layout check every call shares in `gpu_copy_in()`. The R5 DRM library never calls `SCANOUT_BO`. One buffer stays where it is real: with the switches off, on the software path, or when the kernel refuses a new buffer for its size, its pitch or a full VRAM (`scanout buffer … refused`, once).

**The accelerant hooks** (`r5_display_outputs.h`): `R5_DISPLAY_FLIP` shows a buffer, given by its `display_offset`, on a screen from its next vertical blank on. `R5_DISPLAY_FLIP_OWN` puts the screen's own buffer back. `R5_DISPLAY_FLIP_PENDING` says whether the display still reads the old buffer. Screen `R5_DISPLAY_MAIN_SCREEN` is the main screen; any other number is a further output. A flip changes only the address: the buffer has the width, height and pitch of the screen's own buffer, or the hook answers `B_BAD_VALUE`. A mode change of the screen puts its own buffer back. A commit for another screen (hot plug) keeps the flipped one. libr5display gets `r5_display_flip_pending()` with an engine entry at the end of `r5_display_engine` (private, `docs/DISPLAY-CORE.md`).

**Linux reference (v7.2.11).** `amdgpu_dm_commit_planes()` (`amdgpu_dm.c`) flips with `dc_update_planes_and_stream()` and only `flip_addr` set, a fast update. `flip_immediate` is false unless the flip is async, so DCN writes `DCSURF_FLIP_CONTROL.SURFACE_FLIP_TYPE` 0 (`hubp21_program_surface_flip_and_addr`, `dcn21_hubp.c`), and the new address latches at the next blank. R5's `r5_amd_flip()` makes the same call. Linux learns that the flip happened from the flip interrupt (`dm_pflip_high_irq`). R5 has no display interrupt, so the caller polls `dc_plane_get_status()` (`dc_surface.c`). On DCN 2.1 that is `dcn10_update_pending_status()` → `hubp2_is_flip_pending()`, which reads `DCSURF_FLIP_CONTROL.SURFACE_FLIP_PENDING` and compares `DCSURF_SURFACE_EARLIEST_INUSE` with the address asked for. Linux also waits out the blank before its target vblank, because a flip carries a target count. R5 flips only after the frame's fence, so the first blank that latches it is the right one. Linux pins a scanout BO linear and page-aligned (`amdgpu_display_get_fb`, `amdgpu_bo_pin`). R5's VRAM blocks are whole 4 KiB pages, and DCN reads a linear surface from any 256-byte address.

**app_server** (switches in the settings of the render node's driver; `gpu_page_flip` is on by default on a release-supported AMD card since 30 Dec 2026, and on an Intel card whose screens Intel's own driver has since 31 Dec 2026, `gpu_multi_scanout` is off):

- `gpu_page_flip` (A2): with one screen, a hardware cursor and the compositor's Vulkan scanout, the compositor makes a second buffer. Each frame writes the buffer that is not shown. That buffer is two frames old, so the frame copies its own damage and the frame before's. After the frame's fence the buffer is shown with `R5_DISPLAY_FLIP`. Before the next frame writes the other buffer, it waits until `R5_DISPLAY_FLIP_PENDING` says 0, at most two refreshes. A flip still pending then counts as late, and the frame goes on. A frame with a flip waits for its fence, so the asynchronous scanout (two frames in flight) is off while the flip is on. A software cursor, a refusal or a mode change ends the flip: the boot frame buffer is written and shown again, then the second buffer goes. Its kernel handle goes only once the display reads the boot frame buffer again; a flip back that fails or is still pending after 100 ms parks it until then; the next start, the end of the scanout and the compositor's end free a parked buffer once the display reads the boot frame buffer. The accelerant refuses the flip while another screen mirrors the main screen (it reads the boot frame buffer too). When the compositor falls back to the CPU (`_TurnOff()`), the boot frame buffer is shown at once and no frame that still ends shows the second buffer. When it leaves a busy or abandoned device in place, the boot frame buffer is shown and the Vulkan imports of both features are forgotten with that device, not destroyed. `gpu_debug` prints `page flip: 10 s flips N waited W (max M us) late L`.
- `gpu_multi_scanout` (A3): with more than one screen the desktop back buffer is a GPU buffer (at most 64 MiB). Each further screen shows a GPU buffer of its own (`NEW`, flipped once at the mode change). Its CPU mapping is that screen's front buffer, so the software cursor and a CPU copy land on what is shown. The compositor copies each screen's part of the damage into that screen's buffer. The cursor stays software with more than one screen, as before. The page flip is for one screen only in this round.

The direct scanout of one full-screen shared window, the other half of A2, is not in this change (#5582).

## R5 DRM library (userland)

- Provides **`libdrm.so.2`** (the common part: device enumeration, versions, sync objects, `drmIoctl`) and **one front end per vendor**, with the same names and function signatures as the **upstream libdrm headers**. That way Mesa builds against the ordinary headers and runs unchanged.
  - **AMD:** `libdrm_amdgpu.so.1`, the functions RADV and Zink call. Includes the VA manager.
  - **Intel (I3a, host-tested 11 Dec 2026):** ANV and iris do not use a libdrm library for Intel. They send the i915 ioctls directly, which the R5 Mesa patch routes through `drmIoctl`. The front end, `r5_translate_i915.c`, translates those ioctls (GEM create and mmap, execbuffer2, context and VM create, query, reset stats, register read) into R5 GPU interface calls. Which front end answers is decided per open file from `GET_INFO`'s vendor, because AMDGPU's and i915's private numbers overlap; the driver range is `0x40` to `0x9f`, and the core numbers above it (`SYNCOBJ_*`) stay with the common part. The mapping, row by row, and what the kernel (I2b) and Mesa (I3b) must match: `docs/design/INTEL-GPU-PLAN.md`, "What ANV needs from the kernel, and how R5 answers". Host test: `scripts/test-r5-i915.sh`.
  - **Intel, the cards of its driver `xe` (L6d, 30 Dec 2026):** `r5_translate_xe.c`, for a file whose Intel block has version 2. ANV then speaks the calls of `xe`. The mapping and the limits: `docs/design/GPU-LINUX-CORE.md`, section 18, "The road for Mesa". Tested with ANV's calls on a made-up card (`scripts/test-linux-xe.sh`, "library"), not with ANV and not on a real card.
- All front ends sit on the same R5 GPU interface. A new vendor adds a front end and a vendor block in `GET_INFO`. It does not change the common calls.
- Only implements what Mesa (RADV, Zink and the winsys) actually calls. Everything else returns `-ENOSYS` and logs once.
- **Symbol check.** A script lists which libdrm symbols the Mesa build imports (`nm -D` / `readelf --dyn-syms` on the RADV ICD, the ANV ICD and Lavapipe; `scripts/check-libdrm-symbols.py`). It checks that the library exports them all, that every R5 call of the library (`R5_EXPORTS`: the sharing calls, `r5_bo_cpu_map`, `r5_bo_cpu_unmap` and, since libdrm-r5 -2, `r5_drm_render_node`) is still exported, and that no ICD calls `ioctl` directly except the allowed sync-file merge. For ANV it also checks that `drmIoctl` and `r5_bo_cpu_map` are imported, which proves that the two ANV patches reached the build. That runs at every Mesa update.
- Talks only to the R5 GPU interface. It does not touch the hardware.
- **Sharing (M11 step 3a, design):** `PRIME_HANDLE_TO_FD` / `PRIME_FD_TO_HANDLE` map to the export and import calls through a local fd that stands for an export number, so RADV keeps its ordinary `VK_KHR_external_memory_fd` path without a patch. Two new library calls, `r5_drm_fd_to_token` and `r5_drm_token_to_fd`, give the WSI and app_server the number. A fifth R5 libdrm patch makes `amdgpu_bo_import` take the size from the library instead of `lseek`. `GEM_OP` (real size and domain) and `GEM_METADATA` (neutral values for a linear image) are added, because RADV fails an import when they return `ENOSYS`.
- **Sharing as built (M11 step 3b):** the calls are, all additive and MIT (`r5_translate.h`): `r5_drm_fd_to_token(fd, token, &export_id)` (the program: the number behind an fd of `PRIME_HANDLE_TO_FD`, and an id of that export), `r5_drm_mark_set(export_id)` (`BO_PRESENT_MARK` `SET` on RADV's fd and handle), `r5_drm_token_to_fd(device_fd, token, client_team, &fd, &import_id)` (app_server: a local fd for `VkImportMemoryFdInfoKHR`; `device_fd` is unused in version 1, pass -1), `r5_drm_mark_get(import_id, &sequence)`, `r5_drm_import_size(import_id, &bytes)` (the size from `BO_IMPORT`, for app_server's check), and `r5_drm_import_bytes(fd)` (libdrm's fifth patch). An id is kept by the library with RADV's device fd and handle, not by the fd number, and `GEM_CLOSE` of that handle ends it. The patch is `distro/graphics/libdrm-r5/patches/haiku-import-size.patch`.

## Release mechanism

The goal: a new Mesa is a small change and not a project, and a mismatch shows up as a clear error, never as a broken GPU.

### Components and versions

| Component | Version kept in | Rule |
|---|---|---|
| R5 GPU interface | `R5_GPU_API_MAJOR.MINOR` in the kernel header (2.0 since 15 Dec 2026) | Additive. A breaking change raises `MAJOR` |
| R5 DRM library | Its own version, plus the lowest supported `R5_GPU_API` | Supports at least the current and the previous `MINOR` |
| Mesa (RADV, Zink, llvmpipe, Lavapipe) | Pin with version and sha256 of the source tarball | One pin per R5 release |
| Vulkan loader, libglvnd, LLVM | Pins in `distro/packages/packages.sha256`, packages as GitHub Release assets (now Mesa 26.3.2, libdrm 2.4.134, loader 1.4.367, libglvnd 1.7.0, LLVM 23.1.6 from HaikuPorts via `distro/mesa/setup-llvm.sh`) | Update together with Mesa when Mesa asks for it |
| Skia | Commit hash and date in `distro/skia/pins.sh` (now `chrome/m158`, `707e33875f`, 13 Nov 2026) | One pin per R5 release; static, only in app_server; update with the steps below |

A **compatibility table** in this document (or a separate `distro/gpu/COMPAT` file) records per R5 release which Mesa pin, which library version and which `R5_GPU_API` belong together, and on which machine that was tested.

### Mesa source and patches

- The target is **Mesa without R5 patches**. The R5 support sits in the library, not in Mesa.
- Patches that turn out to be needed anyway go in a directory of their own. Each has a reason, the upstream status, and the Mesa version it applies to. Each patch is removed as soon as upstream no longer needs it.
- The Haiku WSI (presenting to a window) is checked first against what the HaikuPorts Mesa recipe carries for Lavapipe on Haiku. Reuse it before writing something new.
- Building Mesa with RADV and ANV (`-Dvulkan-drivers=amd,intel,swrast` and Zink; ANV since step I3b, 11 Dec 2026) uses **a recipe of R5's own, in this repository** (decided by the user, 5 Nov 2026), next to the current HaikuPorts packages. The recipe pins the Mesa version and sha256, lists the meson options, and builds the hpkg that `distro/packages` ships.

### Updating Mesa, step by step

1. Move the pin to the new version and sha256.
2. Build it. Any patches must still apply. ANV's shaders need `mesa_clc` and `vtn_bindgen2` for Linux from the same tarball: run `distro/mesa/build-mesa-clc.sh` first (its pins move with Mesa).
3. Run the symbol check against the R5 DRM library. A missing symbol means: add it to the library first.
4. Tests on the reference machine:
   - `vulkaninfo` names the GPU as RADV;
   - a fixed set of Vulkan tests: `vkcube` offscreen with a known image, and a small dEQP-VK subset;
   - the GPU self-test passes;
   - Zink: a GLTeapot frame matches;
   - fallback: with `gpu false`, everything runs on Lavapipe and llvmpipe.
5. Record the result in `CHANGELOG.md` and in the compatibility table.
6. Keep the previous Mesa package available. A rollback is one pin back.

### Skia, the recipe

`distro/skia` builds Skia for x86_64 (M12 step 1). `pins.sh` holds the Skia commit, the Vulkan Memory Allocator commit from Skia's `DEPS`, and the `gn` revision from Skia's `bin/fetch-gn`. `fetch-skia.sh` fetches those three by hash into `~/r5os/skia-build` (outside the Haiku tree) and builds `gn` from source; none of the other 44 `DEPS` entries is fetched. `build-skia.sh` runs `gn` with the arguments of `docs/APP-SERVER-GPU-DRAWING.md` part 1 plus the ones for the cross build, which the script lists with their reason, and builds `libskia.a` with `x86_64-unknown-haiku-gcc` 13.3.0. `pack-skia.sh` makes the build-only package `skia_devel-<milestone>.0-<n>` in `distro/packages/x86_64` (local output); it is published as a GitHub Release asset and pinned in `distro/packages/packages.sha256`, and the build unpacks it when the staging tree is missing; no image list names it. Patches are in `distro/skia/patches`, each with its reason, and are listed in `THIRD_PARTY_NOTICES.md`. arm64 and riscv64 are not built. `distro/skia/COMPAT.md` records each build error and its fix.

### Updating Skia, step by step

1. Move the pin in `distro/skia/pins.sh` to the newest `chrome/mNNN` branch below beta (check Chrome's release schedule), with its commit, and the VMA and `gn` commits that branch names.
2. Build it with the recipe. Every `gn` argument of `build-skia.sh` must still exist in `gn/skia.gni` or the `BUILD.gn` that declares it, every patch must still apply or be dropped, and the list of built third-party parts is checked against `DEPS` again. `pack-skia.sh` ships one private Skia header, `src/gpu/vk/vulkanmemoryallocator/VulkanMemoryAllocatorPriv.h` (the only way to make the allocator Graphite needs); Skia may change it without notice, so check that app_server still builds against it.
3. Read the release notes of every milestone in between for changes to Graphite, `VulkanBackendContext` and runtime effects.
4. The step 1 host test (`distro/skia/test`), then `r5-draw-compare` on Lavapipe in QEMU and on RADV on the 5625U, every line `ok`.
5. The `draw-time` list against the previous pin, recorded in `CHANGELOG.md`.
6. The previous pin stays in the recipe history and its package stays a GitHub Release asset (`distro/packages/README.md`); a rollback is one pin back.

## 2D in app_server

Haiku applications draw through app_server. The steps:

1. **Last copy through the GPU.** app_server's back buffer goes to the screen through a DMA copy (the `DMA_DATA` path from `GRAPHICS.md` has already been shown to work). Painter keeps drawing on the CPU. The risk is small and the result is easy to measure. The scanout call is `R5_GPU_SCANOUT_BO` (`R5_GPU_OP_BASE + 31`). It returns the framebuffer the driver is already scanning out, mapped into the caller's GPU address space. Only app_server may call it. The kernel reads the calling team's info and allows the call when that team's executable is `/system/servers/app_server` or `/boot/system/servers/app_server`. The caller does not pass the path. Anyone else gets `B_NOT_ALLOWED`. The design of the copy is `docs/APP-SERVER-GPU.md`.
2. **Compositing on the GPU (M11).** Every window gets its own GPU buffer, and app_server composes the screen with Vulkan: RADV, or Lavapipe when there is no supported GPU. The compositor is a layer inside app_server, not a separate process. Vulkan and OpenGL windows are shown without a copy through the CPU (`BO_EXPORT` / `BO_IMPORT`); where that is not possible, the M7 copy stays. Painter still draws each window's content into that window's buffer. This brings the R5 window frame (user decision, 12 Nov 2026): Haiku's tab and buttons, a 1-pixel frame line, resizing by the edge without a drawn knob, a small shadow, and frosted glass on the tab, the frame line, and behind the content of a program that asks for it through the Appearance Kit in `libr5ui` (never through `libbe` or `B_TRANSPARENT_COLOR`). The shadow and the frosted glass are two separate settings, "Shadow" and "Frosted glass" in a "Window effects" box in Appearance, Look and feel; each turns its effect off and on at once. Round corners are not part of M11; they can come later with a second R5 decorator. While a program has direct access to the screen (`BDirectWindow`, `BWindowScreen`), composing pauses. Existing decorators keep working; the R5 decorator interface adds hooks for the shadow extent and the glass region at the end. The design is `docs/APP-SERVER-COMPOSITOR.md`.
3. **The GPU draws everything (M12).** A Skia drawing engine (BSD-3-Clause, Vulkan backend) behind the same `DrawingEngine` interface draws every operation into the window buffers of step 2, text, bitmaps and offscreen `BBitmap` views included, on RADV, and without a supported GPU with Skia's CPU raster backend while Lavapipe composes (since 7 Dec 2026; Skia's glyph cache on FreeType, with `ServerFont` metrics so layout is identical). Skia is built from R5's own recipe at a pinned version, like Mesa, and is linked only by app_server: it never appears in a public header, `libbe` or a `libr5*` library. A missing operation blocks this step; it is never drawn on the CPU instead. All or nothing: in the GPU mode the GPU draws every operation and Painter none. `gpu_draw` defaults to true (19 Nov 2026, M13 step 5). `gpu_draw false` turns the drawing off and Painter draws that session. Safe mode does not start the compositor. The design is `docs/APP-SERVER-GPU-DRAWING.md`.

**Two modes, never mixed.** The whole desktop runs in one mode per session:

- **GPU mode:** steps 2 and 3, on RADV where the GPU is available and the family has passed "From opt-in to default", and otherwise in software: Skia's CPU raster backend draws and Lavapipe composes (since 7 Dec 2026). It is the default on every machine and the reference for what R5 can do. The desktop is always composed, also without a GPU, the way Windows 8 does it with WARP (user decision, 11 Nov 2026: hardware is fast enough today). Compose and draw times on Lavapipe are measured and recorded, not used as a gate.
- **CPU mode:** app_server as Haiku has it, with Painter (AGG) and the step 1 copy when that is on. The same decorator, shapes and colours, an opaque body, and no shadow or blur. It is the emergency fallback, not a normal mode.

The mode is chosen at session start: RADV, then Lavapipe, then the CPU mode. If the GPU fails during a session (lost device, failed submit, fence timeout), the desktop switches to the CPU mode for the rest of that session, redraws every window, and logs one line. It does not switch back in that session. `gpu_compositor false` in the `radeon_hd` settings is the opt-out to the CPU mode. Painter stays in every release and keeps working exactly as it does today.

## Milestones

| # | Milestone | Proof | Status |
|---|---|---|---|
| M0 | GFX9 ring and fence | Scratch `0xDEADBEEF` on the 5625U | done (#4090) |
| M1 | IB and DMA fill | Pattern correct, time grows with the work | done (#4092) |
| M2 | Compute shader | Waves compute and write; time scales | done on the 5625U: every checked dword correct, 16 MiB took 3.9× as long as 4 MiB (#4094) |
| M3 | Kernel driver owns the GPU, plus interrupts and GART | The fixed sequences run from the kernel; a fence arrives by interrupt; the GPU writes into system memory | done on the 5625U: kernel runs the sequences, MSI irq 61 client 20 source 181, GART DMA 262144 dwords of `0xA5A5A5A5`, GART IB sequence 10, Shutdown without a panic (`docs/GRAPHICS.md`, `GFX9 kernel on GC 9.3 (fixed)`) |
| M4 | R5 GPU interface v1, the R5 DRM library, the Mesa build with RADV, and VulkanTeapot | `vulkaninfo` names the 5625U GPU as RADV, next to Lavapipe. **VulkanTeapot** (a fork of GLTeapot) draws the teapot through RADV, offscreen with a copy into a `BBitmap`, and shows the device name; on a machine without a supported GPU it draws through Lavapipe | done, experimental, opt-in. Stick 29 on the 5625U: `vulkaninfo` names RADV RENOIR next to llvmpipe, and the teapot runs, including SAM, draw. The second program failed because the invalidation range covered no addresses. With the range on, the old page kept `11111111` and the new page received `22222222`. The GPU stays opt-in per machine until M10. With no radeon_hd settings the 5625U reaches the desktop on Lavapipe |
| M5 | Address space per open render node | Stick 32 on the 5625U, logs in `generated/boot-5625u-32`. Two programs, each with its own page tables. Fault status `00900c10` is VMID 9, the same field as stick 30's `00800880`, at byte address `0x80000000` (page `0x80000`). The read/write bit in that word is 0. The owner's page stayed unchanged. After the killed program, the counts matched (`counters back`). Six teapot self-tests had correct pixels, one after another. The syslog has no driver fault line. The test program prints `vm fault addr` on every run, so that line is not this evidence. The GPU was lost afterwards. A reset was not run. Not run: two teapots at the same time, and a standard account with the render switch off | done on the 5625U, stick 32: two programs each in their own address space; an intruder that writes the other's address faults in its own VMID (9) at 0x80000000 and the owner's page stays unchanged; a killed program returns its GPU memory (counters back). Not yet: the driver's fault message in the syslog, and surviving a guilty job (the GPU is lost; that needs a reset, see the hang policy) |
| M6 | RADV workload | VulkanTeapot draws a teapot, or a cube with `--cube`. `vkcube` from Vulkan-Tools 1.4.367 draws into a window and has no offscreen path, so it is not this check. `--selftest` draws the same frame once on RADV (driver id 3) and once on Lavapipe (driver id 13) and compares those two pictures. With only one of those devices, that device is rendered twice by the same selection. It prints both driver ids and names. The GFX ring stays 1024 dwords. Linux pads a job to 256 dwords, so about three jobs fit and every frame waits for room. A larger ring needs the ring-contract procedure and a stick. Shutdown compared with Linux v6.18 is written in `docs/archive/GPU-M6.md` and is not code. | done on the 5625U, stick 33 (10 Nov 2026), logs in `generated/boot-5625u-33`: VulkanTeapot, the cube, the SAM teapot, and teapots A and B at the same time each printed `compared driverID 3 AMD Radeon Graphics (RADV RENOIR) and driverID 13 llvmpipe` and `pixels ok max 2 share 0.0% limit 1%`. GPU time 0.18–0.31 ms per frame on RADV against 0.81–1.27 ms on Lavapipe. `ring waits 0 max 256 of 1024`: the 1024-dword ring was enough. The syslog has `0xdeadbeef ... fence landed`, `k2 ok gart`, and `passport counter_freq 100000` without `passport mismatch`. Not yet: a RADV frame takes about 1 s of wall time (gpu span about 98 s for 100 frames while the GPU works 0.3 ms per frame); the GPU was lost afterwards in the older R1c, selftest and ib stages (no reset, as in M5); boot 2 with `gfx9_wc_gtt true` did not run, so write-combining stays off; shutdown is still a long press |
| M7 | Presentation | `vkcube` in a window; falls back to software if that fails. Stick 40 on the 5625U, 11 Nov 2026, image 10:23 Europe/Amsterdam, stick sha256 `87df047a…`, logs in `generated/boot-5625u-40`. Boot 1, kept as `r5-gpu-selftest.old.txt`: `stage wsi`, `stage window VulkanTeapot`, `stage window vkcube`, each `exit 0`, no `gpu lost`, `eop 2586`, then `fence ok` and `gpu read deadbeef`. The user saw `check.sh` print every line PASS. That transcript was not captured. Boot 2 overwrote `wsi.txt`, `win-teapot.txt` and `win-vkcube.txt`. Those files are the software path: `wsi clear ok llvmpipe`, both window files `window driver llvmpipe` with resize, workspace, minimise, restore and close `ok`, `device lost no`. The syslog has `RADV view surface: no, window through Lavapipe` once per program, and boot 2's selftest ends `eop 956`. | done on the 5625U, stick 40 |
| M8 | app_server uses the GPU for the last copy | Behind `gpu_app_server true`, app_server copies its back buffer to the scanout with one `DMA_DATA` per dirty band (control word `0x80000000`, `docs/APP-SERVER-GPU.md`) and waits for the fence. With `gpu_copy_debug true` it compares the copied rectangles on frame 1 and every 100th frame, and logs both copy times every 10 s. A failed submit, fence or compare turns the GPU copy off for the session, and the CPU repaints the whole screen once. Measured gain; Painter fallback works. Stick 43 wrote nothing (destination select 2); stick 45 compared rows that other windows were drawing (reviews in `docs/reviews/`) | done on the 5625U, stick 46 (11 Nov 2026), working, opt-in at that time (on by default since M13, 20 Nov 2026). Boot 1 (`gpu_app_server true`): `gpu copy on scanout 1920x1080 pitch 7680`, `copy compare ok`, no `copy compare MISMATCH`, no `gpu copy off`, eleven `copy gpu median` lines, plus `0xdeadbeef`, `fence landed`, `k2 ok gart`, `b5 ok`. Boot 2 (CPU copy): eleven `copy cpu median` lines. Speed rule: GPU median 112 µs and 217 ms CPU per 10 s, against the CPU's 0 µs and 8 ms, so no gain. Every copy waits for its fence, and most copies are small. Under decision 7 of the M8 brief the path counts as working, and the setting stays opt-in. Not yet: the forced-failure boot (`gpu_app_server_fail true`) did not run; boot 2 was the CPU path. In boot 1 the marker self-test timed out after 5 s and logged `skipped, gpu lost` while app_server's copies kept landing; in boot 2 it passed in 1 ms. The pointer and the window tests were not recorded for this stick |
| M9 | Zink for OpenGL | GLTeapot on the GPU; llvmpipe as fallback | done (13 Nov 2026). 5625U, M10 stick round 5 boot 1: `egl: opengl zink: zink Vulkan 1.4(AMD Radeon Graphics (RADV RENOIR))`, r5-gl-test and the GLTeapot window on Zink/RADV `pixels ok max 2`, every window action ok; GLTeapot about 2200 FPS against about 1000 on llvmpipe (boots 3 and 4). `docs/GPU-OPENGL.md` |
| M10 | GC 9.3 `release-supported` | GPU is the default on that family; opt-out works; hang policy tested | done for `0x15e7` (13 Nov 2026, round 5): boot 1 with only `gpu_selftest true` `radeon_hd: gpu available` and every check PASS; boot 2 one hang, `reset psp ring stop ok`, `gpu reset mode2 ok`, `gpu selftest after reset ok`, Zink and RADV again; boot 3 two hangs, `gpu off until reboot: second hang`, software after; boot 4 `gpu false`: software (`egl: opengl llvmpipe: gpu off`). Confirmed by the combined stick (13 Nov, image `d0856ac3bf`): as standard account Zink and RADV `pixels ok max 2`, a reset in the middle of a session (`reset psp ring stop ok`, `gpu selftest after reset ok` 0.15 s after the hang line), boot 4 `check` PASS. Open: a few self-test stages are still slower than in round 1 (vulkaninfo 5.5 s against 1.6 s); `0x1636`/`0x1638` stay opt-in until tested |
| M11 | app_server composes on the GPU | Every window has its own GPU buffer; the composed screen equals the CPU mode with effects off (read-back compare); Vulkan windows without a CPU copy; the R5 frame with its small shadow and frosted glass, each turned off and on by its own setting ("Shadow", "Frosted glass"); a `BDirectWindow` program still works; switch to the CPU mode without a freeze; on Lavapipe the same look, with the compose time measured | done, opt-in (15 Nov 2026, stick 50): boot 1 on RADV `compose compare ok`, zero-copy on for VulkanTeapot and `vkcube`, effects and the Chart pause, every `r5-share-check` case pass; boot 2 one `gpu compositor off: forced failure`; boot 3 the same look on Lavapipe. Boot 4 (a hang while composed) failed on a self-test bug, fixed in `fe67acc094`, not booted again. On by default since build 10064 (user, 15 Nov 2026), on RADV and on Lavapipe; `gpu_compositor false`, safe mode and the fail-safe video mode keep the CPU mode |
| M12 | The GPU draws everything | Every drawing operation passes the compare set against Painter within the tolerance from its step 0; text layout identical; drawing and CPU time measured in both modes and on Lavapipe; switch to the CPU mode without a freeze, as in M11 | done on the 5625U (owner, 22 Nov 2026). Skia drawing is on by default since build 10066 (M13 follow-up, part 4). Stick 73 (`generated/boot-5625u-73` in the stick worktree): `app_server: gpu draw on AMD Radeon Graphics (RADV RENOIR) skia m158`, no panic. The compare-set and timing evidence is in the M12 and M13 entries of `CHANGELOG.md` |

M4 in more detail, in the order of the work: the vendor-neutral R5 GPU interface v1 with the render node; VMID 1 with multi-level page tables; `CS_SUBMIT` with an interrupt-driven fence; the R5 DRM library with the AMD front end; the Mesa recipe with RADV and Zink; VulkanTeapot. The proof is a self-test after Sign in that writes one result file: the interface, `vulkaninfo`, and VulkanTeapot with checked pixels.

## Intel (second vendor)

The second reference machine is a **Lenovo X1 Carbon Gen 8** (10th-generation Core, Comet Lake). The first boot (11 Dec 2026) recorded the GPU as `8086:9b41`, Comet Lake-U GT2, Intel UHD Graphics (graphics version 9), and the Wi-Fi as an Intel AX201 (`02f0`).

The work plan, with the Linux reference, the mapping of ANV's i915 calls onto the R5 GPU interface, the steps and their tests, is `docs/design/INTEL-GPU-PLAN.md` (11 Dec 2026). The route is R5's own interface layer, as on AMD: no port of Linux's i915 (owner, 11 Dec 2026).

Why it fits the plan:

- Intel publishes the hardware manuals (the PRMs). There is no PSP and no signed firmware load for rendering; Gen 9.5 submits through execlists, and GuC and HuC are optional.
- Haiku's `intel_extreme` can already set modes on many Intel chips, which `radeon_hd` cannot yet do on DCN.
- Mesa has ANV (Vulkan) and iris (OpenGL). OpenGL follows the AMD decision: Zink on ANV first.

The work, after M4 on AMD:

**The driver of steps I1 to I8 left R5 after 29 Dec 2026,** when Intel's own driver took its place (`docs/GRAPHICS.md`, "R5's own drawing driver for Intel"). Step I3, the Intel front end of the R5 DRM library and ANV, is in use. The table says how far it was.

| # | Step | Proof | Status |
|---|---|---|---|
| I0 | Boot R5 on the X1 Carbon | The PCI IDs of GPU, Wi-Fi and audio are recorded; what `intel_extreme` and the Wi-Fi driver do is recorded | done (11 Dec 2026, stick 1) |
| T, K | The Linux reference trace on the X1; Mesa 26 checked and ANV's calls mapped | The trace folder; the mapping table in the plan | K done on paper (Mesa 26.3.2 still takes `9b41` in ANV). T recorded on 11 Dec 2026 (`generated/trace-x1-gpu-1`: mmiotrace of i915, `enable_guc=0`, ANV `CML GT2` with `vkcube` on the display), decoded into the plan's step T |
| I1 | Intel ring and fence in `intel_extreme` (I1a: the driver copied into `distro/`, the legacy ring off, #5280) | A batch buffer writes a known value and a fence lands, opt-in like `gfx9_ring` | done on the X1 (12 Dec 2026, I1b, `generated/boot-x1-i1b-2`): forcewake, reset, workarounds, MOCS and L3CC PASS, `scratch 0xDEADBEEF`, the seqno landed after 191 us by MSI |
| I2 | The R5 GPU interface on Intel (I2a: the common core made vendor-neutral, proven unchanged on the 5625U) | The common calls work unchanged; an Intel vendor block in `GET_INFO` | done on the X1: the render node `/dev/gpu/intel_extreme/0` since I2b, opt-in (see "The common core and the vendor" below) |
| I3 | The i915 front end in the R5 DRM library, and ANV (I3a: the front end, host-tested 11 Dec 2026) | done on the X1, opt-in: since I3c ANV draws in a window; X1 boot 54 (14 Dec 2026) ran the whole desktop on ANV (Skia and the compositor, WavePebble 3D at 59 fps); X1 stick 68 ran VulkanTeapot on "Intel(R) UHD Graphics" |
| I4–I8 | Reset, stop at shutdown, power, the desktop on ANV, default | "From opt-in to default" for `9b41` | stopped. Since 29 Dec 2026 Intel's own driver, `intel_gpu`, draws on `9b41` by default (`docs/design/GPU-LINUX-CORE.md`), and this driver is off there. What was reached, opt-in: Reset: X1 stick 12 (17 Dec 2026) `GT reset ok` and `gpu selftest after reset ok` after one hang, the GPU off until reboot after a second. Power: `intel_power` with RC6, parks and unparks, and a clean power off on the same stick. The desktop on ANV: see I3. Default: no Intel row is release-supported yet |

Do not add Intel code before I0, and do not change shipped interface calls for Intel. A new need is a new call or a new field at the end.

## Video decoding (design, 27 Dec 2026)

Playing videos with the graphics card is designed in `docs/design/VIDEO-DECODE.md`. The rings in the interface, the core, the shell and the R5 DRM library are built ("More than one ring" above). Since 29 Dec 2026 the plan is that the makers' own drivers (`docs/design/GPU-LINUX-CORE.md`) start the video engine, Intel first and then AMD, and that `radeon_hd` gets none. Intel's driver offers it, and it is on for Comet Lake GT2 (`r5_gpu_maker.h`, 29 Dec 2026). AMD's is built and off.

## GPU Driver Kit

Decided on 7 Nov 2026: it must be easy for anyone to add a GPU to R5. Someone who knows a chip should only have to write the hardware part, and find the rest ready. That is the BeOS idea of a driver model that draws hardware support to the platform.

A driver author does three things:
1. describe the chip (a table row);
2. fill in the backend (the vendor ops);
3. run the conformance tests until they pass.

R5 provides everything around that.

| # | Part | What it does |
|---|---|---|
| 1 | **The backend interface** | The table of vendor ops (`r5_gpu_backend.h`). Each op has a written contract: what it must do, what it may do, its error codes, and whether it is required or optional. Required ops are checked once at attach. The interface is additive, like the R5 GPU interface. |
| 2 | **The common core** | Everything that is not hardware: clients, buffers, sync objects, jobs and their queues, which file owns which address space, limits, user-memory copies under SMAP, faults, the watchdog. A backend never touches user memory itself. Since interface 2 the core queues jobs and numbers them itself ("Work queue" above); a backend still gets one ring write at a time under the GPU lock and hands back its own ring number, so the vendor ops did not change. |
| 3 | **The device passport from data** | Values come from the hardware or a handover (IP discovery, firmware headers, ATOM), not from code. A new chip of a known generation is one row in the device table. |
| 4 | **A template backend** | A backend that emulates a GPU on the CPU and implements every op. It is the starting point for a new driver, and it lets the core and the conformance tests run without hardware, also in QEMU. |
| 5 | **Conformance tests** | The self-test stages (buffers, the packet stage, the memory stage, isolation, the kill test, two programs at once), made vendor-neutral so that they run on any backend. Later a subset of the Vulkan conformance tests. A backend is "conformant" when these pass. |
| 6 | **The Linux reference kit** | The Linux capture stick (scripts, register lists, ring and IB capture), made into a tool. An author records what Linux does on their own machine, and compares R5 against it. This was the most useful tool in M4. |
| 7 | **One diagnostic standard** | The same log keys, error budget, and dumps (ring, IB, fault) for every driver. |
| 8 | **One front end per vendor in the R5 DRM library** | The translation from a Mesa driver's Linux calls (RADV, ANV, NVK, Turnip, Panfrost and others) to the R5 GPU interface, with a table that documents each mapping. Mesa stays unchanged. |
| 9 | **The porting guide** | The steps R5 took on the 5625U, as a checklist with the test that proves each step: start the GPU, first fence, interrupt, GART, address space, user submit, the Mesa driver, presentation. |
| 10 | **Clear licences** | The interface header, the R5 DRM library, the common core and the backend interface are MIT. A backend is MIT (see "Licensing"). |

**The common core and the vendor** (Intel plan step I2a, 11 Dec 2026). The core (`r5gpu/`) includes no header of a vendor driver; `scripts/check-pr-policy.py` check `gpu-core-neutral` fails a pull request that adds one. What is vendor-neutral and used by the core lives in `headers/private/r5gpu` (`r5_gpu_book.h`: the per-file memory limits, the file-tree count and the fence-context counter; `r5_log.h`, `r5_pasid.h`, `r5_defer.h`). The vendor decides, through entries at the end of `r5_gpu_backend_ops`:

- the log prefix (`log_prefix`; `radeon_hd` on AMD, so the AMD log is unchanged);
- the VA layout (`va_fits`) and the job-buffer rules (`ib_span`, and `ib_children` for the chained buffers the CPU cache flush follows: PM4 `INDIRECT_BUFFER` on AMD);
- a file's own page table and where its pages come from (`file_vm_create`, `file_vm_destroy`, `vm_pages`; on AMD 1024 pages from the VRAM reserve);
- the hardware IDs of address spaces (`as_shared_id`, `as_bind`, `as_unbind`, `as_release`, `as_busy_until`, `as_after_reset`; VMID 1 and the VMID 2–15 allocator on AMD);
- what is logged when the ring has no room (`room_debug`), the interrupt counters (`ih_counts`), and how many page-table pages an address space can hold (`vm_capacity`, for the "page table pool full" line).

The core holds a page table only as an opaque pointer. The vendor driver also supplies `gpu_cache_log_settings()`, which reads its own settings file, publishes the render node (`gpu/radeon_hd/0`), and fills the table. The GPU lock is Haiku's graphics benaphore (`headers/private/graphics/common/benaphore.h`), the same lock as the `lock.h` of each driver.

**Phases:**
1. **Within M5 and M6** (partly done): write the op contracts (required and optional), make the self-test stages vendor-neutral, and finish the diagnostic standard.
2. **Before Intel step I0:** the template backend, the porting guide, and the Linux reference kit as a tool. Not done before I0. The Intel plan (11 Dec 2026, its decision 2, the lead's recommendation until the owner chooses): the reference kit is made fit for Intel as its step T, the porting guide is written during I1 to I3, and the template backend follows after Intel phase 1 (#4597).
3. **Intel is built with the kit.** Intel is the proof that the kit works. Whatever is hard there is fixed in the kit, not only in the Intel driver.

The same path serves a new AMD generation (for example GC 11 in the Ryzen 7640U, which needs its own backend with MES), and the ARM GPUs that other Haiku forks support (V3D, Mali, Adreno). Their drivers are a reference, not code to copy, as described in `docs/ROADMAP.md`. A new backend starts only when there is hardware to test it on.

## Licensing

- The R5 GPU interface (the kernel header) and the R5 DRM library are R5's own code, and they are **MIT** (decided by the user, 5 Nov 2026). Mesa, RADV and every Vulkan or OpenGL application load that library. With GPL-3.0, those applications would become part of a GPL-3.0 combination. Haiku's own driver interfaces are MIT for the same reason. This is a deliberate exception to the GPL-3.0 default in `AGENTS.md`.
- The **common GPU core and the backend interface** are **MIT** (decided by the user, 7 Nov 2026). These are the files in `src/add-ons/kernel/drivers/graphics/r5gpu/` (`r5_gpu_core.cpp`, `r5_gpu_backend.h`, `r5_gpu_internal.h`). The reason is the GPU Driver Kit: the contract between hardware and software is MIT throughout, like Haiku's own driver interfaces, so that Haiku and other Haiku forks (several accept only MIT) can take the core and write drivers for it. That code is R5's own, moved out of `r5_gpu.cpp`, so R5 may relicense it. This is a deliberate exception to the GPL-3.0 default in `AGENTS.md`, per file, not a bulk header change.
- **A GPU backend** is MIT, like all R5 code since 12 Nov 2026. GPL-2.0-only code is never part of a backend.
- The GFX9 start code in the kernel add-on (`gfx9_start.cpp`) was GPL-3.0-or-later (decided by the user, 5 Nov 2026) and is MIT since 12 Nov 2026. Applications do not link it.
- The kernel driver `radeon_hd` stays as it is: the Haiku parts MIT, the R5 snippets MIT too since 12 Nov 2026.
- Mesa and libdrm headers are MIT. Most files of Linux `amdgpu` carry an MIT-style notice from AMD, and most of `i915` is `SPDX-License-Identifier: MIT`. The Linux kernel as a whole is GPL-2.0, and some DRM core files are GPL-2.0-only. So: register offsets, values and their order are taken as facts. A single file or table may be taken over only when that file itself is MIT, with its notice kept, a row in `THIRD_PARTY_NOTICES.md`, and never from a GPL-2.0-only file. For the proof of decision 4's exception this holds for whole MIT drivers too; the ban on GPL files does not change.
- VulkanTeapot is forked from GLTeapot. The files it takes over keep their notices: the Be Sample Code License (Be Incorporated, 1991–1999) and MIT (Haiku, 2008). The new Vulkan code is MIT. The teapot geometry comes from a source with a known license, recorded in `THIRD_PARTY_NOTICES.md`; GLTeapot itself does not carry it (it calls `auxSolidTeapot`).
- Skia (BSD-3-Clause, Google and the other authors in its `AUTHORS` file) with skcms (BSD-3-Clause) and the Vulkan Memory Allocator (MIT, AMD) is built as a static library for app_server (M12). No GPL code. Its notices are in `THIRD_PARTY_NOTICES.md` and on the Licenses tab of About.
- New components get a row in `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`.

## Open decisions

None at the moment. New ones are added here.
