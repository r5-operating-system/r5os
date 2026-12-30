<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# GPU performance, round 1: verified findings and plan

**This round is finished; the page is kept as history.**

Source: Gemini's answer to the round 1 audit (15 Dec 2026). 44 findings: K1–K13, D1–D7,
M1–M3, A1–A14, I1–I4, C1–C3, plus 6 open hardware items.

Each finding below was checked against `origin/main` at `4ef1ac5b6e` and the open pull
requests #5547 (Intel X1 on Mesa 26), #5552 (frame time, #5548) and #5550 (Bluetooth).
Line numbers are on `4ef1ac5b6e` unless the row says #5547. Gemini read #5547's head for
the GPU core and the compositor, so several of its line numbers are #5547 lines.

The Linux reference is v6.18 (`drivers/gpu/drm/amd/amdgpu`, `drivers/gpu/drm/i915`) and
Mesa 26.3. Where Gemini's Linux claim was wrong, the row says so.

## Verdicts

- **Confirmed**: the code does what Gemini says.
- **Partly**: the problem is real, but part of the claim (the cost, the Linux comparison,
  or a detail) is wrong. The row says which part.
- **#5547 only**: the code is not on `main`; it is new in #5547.
- **Mostly wrong**: I4 (the retrace thread wakes two or three times per frame) and I3
  (the allocation is dead code; app_server already merges moves where it is safe). Claims
  inside other findings that were wrong: K1's SNOOPED, K6's Linux ring size, A8's eviction.

## Overlap with open pull requests

| PR | Files of this round it touches | Effect |
|---|---|---|
| #5547 | `r5gpu/r5_gpu_core.cpp` (39 hunks), `radeon_hd/r5_gpu.cpp` (2 hunks: `gpu_get_info`, the ops table), all of `intel_extreme/intel_gpu_*`, `libdrm-r5/r5_translate*.c`, `mesa/build-libdrm.sh` (new), `mesa/build-radv.sh`, `mesa/wsi/wsi_common_haiku.cpp`, `app_server/Compositor.cpp`, `CompositorVulkan.cpp`, `CompositorAnimations.cpp`, `GPUCopy.cpp`, `skia/SkiaGpu.cpp`, `skia/SkiaOffscreen.cpp` | Every finding in those files waits for #5547 to merge. |
| #5552 | `Compositor.cpp`, `CompositorShare.cpp`, `CompositorPrivate.h`, `haiku-zink-zerocopy.patch`, `wsi_common_haiku.cpp` | I1, C1, C2, M1, M2 wait. #5552 already does M2's "any image" wake. |
| #5550 | Bluetooth only | No overlap. |

Free of open pull requests: `radeon_hd/common/gfx9_check.h`, `gfx9_start.cpp`,
`radeon_hd/gfx9_k12.cpp`, `radeon_hd/r5_display_core.cpp`, `CompositorEffects.cpp`,
`compositor/effects.comp`, `skia/SkiaPainter.cpp`, `AccelerantHWInterface.cpp`,
`desktop/src/servers/app/Desktop.cpp` and `EventDispatcher.cpp`,
`rest/src/servers/input/InputServer.cpp`, `haiku-zink-present.patch`.

`radeon_hd/r5_gpu.cpp` is a special case: #5547 changes two places in it, far from
`amd_as_bind` (K3) and `amd_vram_phys` (K13). The lead decides whether K3 and K13 may go
in now (no hunk overlaps) or wait.

## Settings for the A/B

Every risky change gets a switch in `/boot/system/settings/kernel/drivers/radeon_hd` or
`intel_extreme` (kernel) or the app_server GPU settings file (compositor). The release
rule of AGENTS.md: a switch may default on only on a release-supported GPU (`0x15e7`),
and only after a stick showed it. So the first stick of this round runs with every new
switch **off by default**: boot A has them all off, boot B all of one PR's on, and a
bisect boot only when B regresses (see "Stick plan"). After the
stick passes, a follow-up commit makes the passed ones default on for `0x15e7` only.

## The table

Columns: ID · verdict · proof on `main` · Linux/Mesa reference · planned fix · the line
or counter that proves it on a stick · A/B switch · pull request · fixed contract.

PR names: **P1** AMD kernel · **P2** desktop drawing and input (app_server effects, Skia
painter, input) · **P3** GPU core and Intel kernel (after #5547) · **P4** libdrm-r5
(after #5547) · **P5** Mesa, WSI, Zink (after #5547 and #5552) · **P6** compositor
(after #5547 and #5552).

### Kernel, AMD

| ID | Verdict | Proof on main | Linux reference | Planned fix | Stick proof | A/B switch | PR | Contract |
|---|---|---|---|---|---|---|---|---|
| K1 | **Partly.** VRAM UC is right: `kR5Gfx93Mtype` has `vram_live` 0 (`gfx9_check.h:74-77`), so `r5_gfx9_user_pte` sends every user VRAM page to `r5_gfx9_gart_pte` (MTYPE_UC) (`gfx9_check.h:88-92`). The SNOOPED claim is wrong: `amd_encode_pte` passes `writeCombined` 0 (`r5_gpu.cpp:1754-1757`), but Linux sets SNOOPED on every non-VRAM page in the GC 9.x default branch too. | `gmc_v9_0.c:gmc_v9_0_get_coherence_flags` default branch: MTYPE_NC unless `uncached`/`coherent`; `if (!is_vram) snoop = true` (WC included). | `amd_encode_pte` (user buffers only) passes a copy of `kR5Gfx93Mtype` with `vram_live` from the switch; the header, the self-test stage pages and the K2 page stay as they are. Checked: every user job ends with `RELEASE_MEM` event `0x00238514` (`kR5CsEvent`), which has `EOP_TC_WB_ACTION_EN`, so the L2 is written back before the fence and the display and CPU readers see the data. Limit: R5 has no uncached buffer flag, so RADV's `AMDGPU_GEM_CREATE_UNCACHED` (device-coherent memory) is not honoured either way. | `radeon_hd: perf round 1 vram mtype nc` once, `radeon_hd: k1 vram pte <pte> mtype 0` for the first user VRAM page; FPS of VulkanTeapot and G5 bench, compositor `compose median` off vs on; `r5-draw-compare` clean. | `gfx9_vram_cached` | P1 | No. VMID 1 (draft) says "user VRAM stays MTYPE_UC until its own boot": this is that boot. The K2 GART page stays UC. |
| K3 | **Confirmed.** `amd_as_bind` throws `flush` away and always calls `amd_touch_root()`; `amd_as_unbind` touches again (`r5_gpu.cpp:2145-2170`). `r5_gfx9_vmid1_flush_due` is then always true (`gfx9_start.cpp:2709-2717`), so every user job writes the 26-dword VM switch with its pipeline sync (`gfx9_start.cpp:2894, 2983-2989`). Also `r5_gfx9_vm_map` touches the one global counter for every page of every file (`gfx9_k12.cpp:2309`). On `0x15e7` `gfx9_vmid_per_file` is on (all `gfx9_*` switches default on at the release level, `r5_gpu_checks.h:36-43`). | `amdgpu_ids.c:amdgpu_vmid_grab_used` (same owner, unchanged `tlb_seq` → no flush), `amdgpu_vm.c:amdgpu_vm_flush` (returns before any packet without flush, GDS switch or pipeline sync), `amdgpu_vm.c:amdgpu_vm_need_pipeline_sync`. | Per-VMID root and TLB sequence: `amd_as_bind` touches only when `r5_vmid_reserve` says flush (owner change, `tlbSeq` change, first use, after reset); `amd_as_unbind` no longer touches. A file tree's VA change already bumps its own `tlbSeq` (`r5_gpu_core.cpp:1808`); the global touch in `r5_gfx9_vm_map` stays only for the shared VMID 1 path. `radeon_hd: 10 s user jobs J vm flush F skip S` (gpu_debug). Expected: S ≫ F during VulkanTeapot with the switch on, S = 0 with it off. FPS and `k2 fence`/no `vm fault`/no `gpu lost`. | `gfx9_flush_on_change` | P1 (if the lead allows the `r5_gpu.cpp` edit now) | No. The flush packet itself (J2, 26 dwords) is unchanged; it is only written less often. |
| K4 | **Confirmed.** `r5_gfx9_user_submit` reads the whole ring (4 KiB) and the fence page (4 KiB) through `radeon_gfx9_flush_visible`, 128 uncached reads, then `sfence` (`gfx9_start.cpp:3053-3058`; the function at `1511-1516`). | `amdgpu_ring.c:amdgpu_ring_commit` → `mb()` and `set_wptr`; no read-back. HDP flush is skipped on an APU (`gfx_v9_0_ring_emit_hdp_flush`, see GRAPHICS.md "E2"). | In the user submit only: `sfence`, then one read of the last ring dword written and one of the poll slot, then the doorbell. The K0 `radeon_gfx9_submit()` and the ring start keep their reads. | `radeon_hd: 10 s user jobs … submit us avg A max M lean 1` (gpu_debug): the time from the first ring write to the doorbell. | `gfx9_lean_submit` (off = today's 128 reads) | P1 | No (user submit is draft; K0 untouched). |
| K6 | **Partly.** The ring was 4 KiB (`radeon_gfx9_ring_bytes`) and every job is padded to 256 dwords (`r5_cs.h:173-179`), so 3 jobs fit. Gemini's Linux claim is wrong: the Linux GFX ring is `roundup_pow_of_two(1024 * 4 * amdgpu_sched_hw_submission)` = 8 KiB with 2 jobs on the hardware (`amdgpu_ring.c:345`, `amdgpu_drv.c:177`). The bigger gap is elsewhere: Linux queues the third job in `drm_sched` and returns from the ioctl; R5 blocks the caller in `gpu_wait_room` (K14). `r5_ring_rptr` reads `CP_RB0_RPTR` over MMIO; the GRAPHICS.md text still said "the writeback when not zero", which the code left on 20 Nov 2026 after sticks 61 and 63 showed a writeback stuck at the kernel-stage value (W47 changelog). | `amdgpu_ring.c:amdgpu_ring_init`, `gfx_v9_0.c:gfx_v9_0_ring_get_rptr_gfx` (reads the writeback). | Owner, 15 Dec 2026: "zonder schakelaar. we testen het gewoon. Werkt het dan laten we het aanstaan." The 8 KiB ring is the normal path, no switch, its own commit in P1 (`CP_RB0_CNTL` `0x80a`); the text in GRAPHICS.md now matches the MMIO read pointer. The read pointer from the writeback is not in it: a stale writeback masked into the ring can sit ahead of the real read pointer and overwrite unread dwords; it needs the reference-first comparison of why the CP stops writing it (question to the owner through the lead). | `GFX9 scratch 0xdeadbeef` and `fence landed` on every boot; `k2_ib wb deadbeef`; `ring waits N max M of 2048`; boots R2 and R3 pass `check` as M10 boots 2 and 3. | none (owner) | P1, own commit | **Yes**: "GFX9 ring on GC 9.3 (fixed)" step 6 and "GFX9 kernel" ring size, updated in the same commit. Needs the 5625U boots above, recorded in CHANGELOG.md. If the stick fails, that commit is reverted. |
| K13 | **Confirmed.** `r5_gfx9_user_fence_mc` reads `MC_VM_FB_LOCATION_BASE` on every submit (`gfx9_start.cpp:2449`, also `2460`); `amd_vram_phys` reads `MC_VM_FB_OFFSET` (`0x096b`) for every VRAM page mapped (`r5_gpu.cpp:1733`). `CP_RB0_RPTR` is K6. | Linux reads `fb_start`/`vram_base_offset` once in `gmc_v9_0_vram_gtt_location` / `mmhub/gfxhub get_fb_location`. | Read both once after the ring start (the ring contract already reads `FB_LOCATION` there, step 5) and cache them; the reset path refreshes the cache. | Same FPS lines; `gpu_debug` `va_map us per MiB`. | none (no behaviour change) | P1 (`gfx9_start.cpp` now; `amd_vram_phys` with K3) | No. |
| I4 | **Mostly wrong.** The retrace thread sleeps until about 1 ms before the blank, then sleeps the exact remaining lines (`r5_display_core.cpp:840-861`): two or three wakes per frame, not a 50 µs loop and not 1200 wakes per second. It runs at `B_URGENT_DISPLAY_PRIORITY`. What is left is the lateness of the wake. | `amdgpu_dm/amdgpu_dm_irq.c`, `dm_crtc_high_irq` (OTG vertical interrupt through the IH ring, DCN client). | No behaviour change in P1: only a measurement. If the stick shows a late wake that matters, the DCN vertical interrupt gets its own design; it comes through the same IH ring and needs an IH-contract review. | `display core: retrace: 10 s frames N loops/frame L late us avg A max M by clock C` (gpu_debug in the radeon_hd settings). | none | P1 (logging only) | No. |

### Kernel, GPU core and Intel (all wait for #5547)

| ID | Verdict | Proof | Linux reference | Planned fix | Stick proof | A/B switch | PR | Contract |
|---|---|---|---|---|---|---|---|---|
| K14 | **New (from K6).** A submit that finds the ring full blocks the calling thread in `gpu_wait_room` (`r5_gpu_core.cpp:2193, 2489`) until the GPU has read far enough. Linux returns from the CS ioctl at once: the job waits in the `drm_sched` entity queue and the scheduler pushes it when `amdgpu_ring` has credit (`amdgpu_job.c:amdgpu_job_run`, `drm/scheduler/sched_main.c`). The app's CPU thread then records the next frame meanwhile. | `amdgpu_cs.c:amdgpu_cs_submit` → `drm_sched_entity_push_job`. | A small kernel queue of ready jobs per device: CS_SUBMIT stores the job (its syncobj points marked submitted, as now) and returns; the retire thread (K5's priority) writes queued jobs to the ring as room comes. Order, fences and the hang policy stay as they are. Outside the ring contract: the ring and its contents are unchanged. | `gpu_debug`: `submit queued N waited us max` every 10 s. | `gpu_submit_queue` | P3 | No. |
| K5 | **Confirmed.** "r5 gpu retire" is spawned at `B_NORMAL_PRIORITY` (`r5_gpu_core.cpp:815-816`) and takes the lock twice per loop (`760-779`). The ISRs wake it with `B_DO_NOT_RESCHEDULE` (`r5_gpu_core.cpp:793`). | `amdgpu_fence.c:amdgpu_fence_process` runs in the EOP interrupt; i915 runs execlists in a tasklet. | `B_REAL_TIME_DISPLAY_PRIORITY`; one lock per loop; the interrupt handlers return `B_INVOKE_SCHEDULER` after a wake. | `gpu_debug`: `eop to retire us p50 p99`. | `gpu_retire_priority` (number; default today's 10) | P3 | No. |
| K7 | **Partly.** Read-only calls mark the fence block dirty: everything but the buffer calls sets `fenceDirty` (`r5_gpu_core.cpp:3745-3753`), so `FENCE_WAIT` and `SYNCOBJ_QUERY` republish 3 KiB per unlock. Clone and memory type are under the lock (`r5_gpu_core.cpp:1327, 4574-4587`). `sGttCreateUnlocked` is #5547 only. | Linux GEM create/mmap/free do not take a submission lock. | `fenceDirty` only for calls that change jobs or syncobjs; `vm_set_area_page_memory_type`, `vm_clone_area` and `delete_area` of a detached area outside the lock (as #5547 does for Intel GTT); AMD GTT create unlocked after #5547. | `gpu_debug`: `gpu lock hold us p99 wait us p99` every 10 s. | `gpu_lock_split` | P3 | No. |
| K9 | **Confirmed.** Loops over all `kMaxBo` slots on create, free, release and every retire (`r5_gpu_core.cpp:954, 1072, 1189, 1219, 1263, 1278, 1426`). Intel's 8192 slots are #5547. | XArray / IDR in `drm_gem.c`. | Free lists for `sBo`/`sBacking`, running counters, a list of parked BOs. | `gpu_debug`: `bo_create us p99`, `release_parked us p99`. | none | P3 | No. |
| K10 | **Confirmed.** AMD: per 4 KiB page, `gpu_hw_lookup` walks the tree in VRAM (`r5_gpu_core.cpp:1871-1876`), and `r5_gfx9_vm_map` does `sfence` and a global touch per page (`gfx9_k12.cpp:2301-2311`). Intel: per-page walk in `intel_gpu_ppgtt.cpp` (#5547 changes it). | `amdgpu_vm.c:amdgpu_vm_update_range` (one range, one fence/flush), i915 `gen8_ppgtt_insert`. | One overlap check from the BO's ranges, one `sfence` per call, cached leaf table while mapping a range; Intel: keep the walk key and use `clflushopt` + one `sfence`. | `gpu_debug`: `va_map us per MiB`. | none | P3 | No (PTE format unchanged). |
| K11 | **#5547 only** (the core flushes every primary batch, `r5_gpu_core.cpp:2518` on main; Intel's LLC note is #5547). | i915 skips `clflush` with `HAS_LLC` (`i915_gem_object_set_cache_coherency`). | Backend flag "batches coherent"; Intel sets it, AMD does not. | `gpu_debug`: `cs_submit us p50`. | `intel_batch_flush` | P3 | No. |
| K12 | **Confirmed.** `gpu_sync_wait_list` waits on the one `sEop` condition (`r5_gpu_core.cpp:2858, 2931`), and every EOP does `sEop.NotifyAll()` (`3005, 3029, 3078`). | `drm_syncobj.c` per-waiter callbacks. | Per-waiter entries (as `sFenceWaiters`), woken only when one of their syncobjs reached its point. | `gpu_debug`: `syncwait wakes N spurious M`. | none | P3 | No. |
| K2 | **Confirmed (main and #5547).** Port 0 only, port 1 written 0 (`intel_gpu_execlists.cpp:533-536`); the engine must go idle before the next ELSP. | `i915/gt/intel_execlists_submission.c:execlists_dequeue` (lite restore, `WaIdleLiteRestore`, two ports). | Lite restore for the same context and port 1 for the next one, with the CSB state machine for `LITE_RESTORE`/`ELEMENT_SWITCH`/`PREEMPTED`. Full i915 path diff first (AGENTS hardware rule). | `R5_GPU_GET_ACTIVITY` busy %, `intel: lite restore N` every 10 s. | `intel_lite_restore` | P3 | Intel Gen 9 contract is draft. |
| K8 | **#5547 only** (`intel_gpu_power.cpp` does not exist on main). | i915 `intel_rps.c`. | 1 Hz line under `gpu_debug`; wake only the forcewake domains used; RPS on in the stick plan. | `intel rps cagf MHz` (RPSTAT1) every 10 s under `gpu_debug`. | `intel_power` (exists in #5547) | P3 | No. |

### libdrm-r5 (wait for #5547)

| ID | Verdict | Proof | Reference | Planned fix | Stick proof | A/B | PR | Contract |
|---|---|---|---|---|---|---|---|---|
| D1 | **#5547 only.** `build-libdrm.sh` runs `meson setup` with no `-Dbuildtype`, so Meson's default `debug` (-O0) is used; `haiku-cross.txt` adds only `-march`. | HaikuPorts' libdrm recipe builds `--buildtype=release`. | `-Dbuildtype=release -Db_ndebug=true`. Best folded into #5547 before it merges (one line). | `strings` check unchanged; `gpu-profile` share of libdrm. | none | #5547 (proposed) or P4 | No. |
| D2 | Not checked line by line: `r5_translate_i915.c` is rewritten by #5547 (24 hunks in `r5_translate.c` too). Re-checked on #5547's head when it merges. | — | Per-file lock, slab BO table, atomic `last_seq`. | `gpu-profile` mutex wait. | none | P4 | No. |
| D3 | Same as D2 (Intel `gem_busy` is #5547). The AMD pattern (`r5_wait_cs`) is on main. | — | `r5_drm_fence_seq_status` (1 done, 0 busy, -1 no page); `timeout 0` + busy → `ETIME` without an ioctl. | `gpu_debug` kernel count of `FENCE_WAIT timeout 0`. | none | P4 | No. |
| D4 | **Confirmed.** `AMDGPU_CTX_OP_QUERY_STATE2` calls `r5_info()` (`R5_GPU_GET_INFO`) (`r5_translate.c:1152-1175`). | Linux reads the context's reset counter, no device-wide work. | `r5_drm_fence_gone(fd) == 0` → `NO_RESET` with no ioctl, as Intel does. | `gpu_debug` count of `GET_INFO` per second. | none | P4 | No. |
| D5 | Not checked on main (RADV/ANV map patches; ANV's is new in #5547). | `amdgpu_bo_cpu_map` keeps `cpu_ptr` until free. | Keep the mapped pointer until `GEM_CLOSE`. | `gpu_debug` count of `BO_MAP`. | none | P4/P5 | No. |
| D6 | **Partly.** `r5_gem_close` does `BO_FREE` *before* taking `sShareLock` (Gemini said across); the two table scans under the lock are right (`r5_translate.c:1099-1128`). | — | Count of live entries, skip empty tables. | micro: none needed. | none | P4 | No. |
| D7 | **Partly.** 4 tries, no pause (`r5_translate.c:1457, 1572-1599`). The cost depends on how long the kernel holds `seq` odd (`gpu_fence_publish`, a 3 KiB rewrite, which K7 makes rarer). | Linux seqlock readers spin with `cpu_relax()`. | 32 tries with `pause`. | count of fallbacks to the ioctl. | none | P4 | No. |

### Mesa, WSI, Zink (wait for #5547 and #5552)

| ID | Verdict | Proof | Reference | Planned fix | Stick proof | A/B | PR | Contract |
|---|---|---|---|---|---|---|---|---|
| M1 | **Confirmed.** FIFO waits for the retrace, then presents (`wsi_common_haiku.cpp:757-782, 817-818`); the compositor shows it at the next retrace. | Wayland FIFO: present at once, paced by `wl_surface.frame`/release. | No retrace wait on the shared path; app_server keeps one pending image per retrace for FIFO (after #5552's queue). Copy path keeps the wait. | `R5_WSI_TRACE`: present-to-scanout ms; m13-measure input latency. | `gpu_fifo_wait` (env `R5_FIFO_WAIT=1`) | P5 | No. |
| M2 | **Partly.** #5552 adds the any-image wake. Left: `FlushWithReply` per frame (`haiku-zink-zerocopy.patch:158`), two flushes per swap, zero-copy off for good after one 100 ms timeout. | — | Async present, one flush, retry zero-copy after a timeout. | `R5_GL_TRACE=1` present µs. | `R5_ZINK_ASYNC` | P5 | No. |
| M3 | **Partly (gain unproven).** No `-Db_lto` in `build-radv.sh:191, 202`. | — | Try LTO in a separate Mesa build; keep it only if `check-libdrm-symbols.py` passes and G5 bench CPU time drops. | G5 CPU-bound FPS. | two packages | P5 | Mesa update steps (GPU-ARCHITECTURE.md). |

### app_server

| ID | Verdict | Proof | Reference | Planned fix | Stick proof | A/B switch | PR | Contract |
|---|---|---|---|---|---|---|---|---|
| A4 | **Confirmed.** Software bilinear in the shader (`effects.comp:191-235`), glass cache in a host buffer (`CompositorEffects.cpp:351`, `_AllocateBuffer` → `compositor_allocate_host_buffer`, `CompositorVulkan.cpp:1061`), one barrier per level per rect (`CompositorEffects.cpp:614, 644`). | KWin/Mutter Kawase with sampled images. | Glass cache in a device buffer; levels as images with a linear sampler where the device has it (Lavapipe keeps the buffer path); one barrier per level for all rects. Moved from P2: the new effect mode is in `CompositorPrivate.h` (#5552), the buffer in `CompositorVulkan.cpp` (#5547), and the shader needs `scripts/gen-compositor-shaders.sh`. | `gpu_debug` `compose passes blur/glass us`. | `gpu_glass_images` | P6 | No. |
| A5 | **Partly.** `_Composite` takes `makeImageSnapshot` of the destination (`SkiaPainter.cpp:1861`). A full-coverage copy already skips it on every target (`_ReadsDestination()`). What is left on a glass (non-opaque) window are edges and alpha modes, and no fixed-function blend gives Haiku's result there: `over()` in `SkiaShaders.h:115` writes alpha 255 at an edge, the alpha modes keep the destination alpha, and Skia's blend modes use one factor for colour and alpha. | — | A Graphite destination read (input attachment) through a runtime blender, measured first with a counter of snapshots on non-opaque targets. The counter is in `SkiaGpu.cpp` (#5547). Check with `r5-draw-compare`. | `gpu_debug` `draw composite N direct M`, plus the new glass-snapshot count. | `gpu_draw_direct_alpha` | P6 | No. |
| A7 | **Confirmed.** Six CPU box-blur passes on the compositor thread (`CompositorEffects.cpp:17-129, 137-210`); a new buffer per resize step while a frame is in flight (`:248-262`). | KWin/Mutter shadow textures (nine-slice). | Rounded-rectangle shadows computed in `effects.comp` from the shadow parameters; the CPU mask only for shaped windows; two buffers for the stretch. Moved from P2 with A4 (same files, shader regeneration). | `compose passes shadow us`, m13-measure resize p95. | `gpu_shadow_analytic` | P6 | No. |
| A8 | **Partly.** Full hash of every client bitmap draw (`SkiaPainter.cpp` `FindTexture()`, `KeepTexture()`). The eviction claim is wrong: `KeepTexture()` erases the entry with the same id first, so a streaming bitmap uses one slot. The cost is the hash pass. | — | After 3 changed draws in a row a bitmap is "streaming": uploaded without the hash; every 16th draw (and the one after it) is hashed again, so a bitmap that stopped changing is cached again. | `gpu_debug` upload count. | none | P2 (#5560) | No. |
| A11 | **Confirmed.** A moved origin makes a new VkImage (`SkiaPainter.cpp:575-586`); the scratch surfaces are reset even when reused (`:697-698`). | — | Scratch kept when the VkImage is reused (P2, #5560). The moved origin on the kept VkImage needs to know which images the compositor still reads: P6. | `draw alloc count` during a left-edge resize. | none | P2 (#5560), P6 | No. |
| C3 | **Confirmed.** `RetraceSemaphore()` takes the write lock before it checks the cached semaphore (`AccelerantHWInterface.cpp:1074-1090`). Same in Haiku. | — | Atomic read first; lock only to fill it. | none needed. | none | P2 (#5560) | No. |
| A1 | **#5547 only** (the `IsAmd()` gate in `GPUCopy.cpp` is new there). | — | Vendor-neutral scanout export; `R5_GPU_SCANOUT_BO` in `intel_extreme` after open item 4. | `gpu_debug present median`. | `gpu_compositor_scanout` | P6 | No. |
| A2 | **Confirmed.** One scanout buffer; compose writes it while it is shown. | KMS page flip. | New additive call for a second scanout buffer and a flip at the blank; then direct scanout of one full-screen share. Additive R5 GPU call. | tear test, `flip N late M`. | `gpu_page_flip` | P6 | New call, additive. |
| A3 | **Confirmed.** `R5CountOutputs() > 0` drops the Vulkan scanout and the cursor (`CompositorVulkan.cpp:1360`, `AccelerantHWInterface.cpp:714, 1382`). | — | Scanout buffer per output, clipped copies. | `present median` with two screens. | `gpu_multi_scanout` | P6 | No. |
| A6 | **Confirmed.** One `VkBufferCopy` per row for narrow rects (`Compositor.cpp:3398-3420`). | — | `compose.comp` for narrow rects on hardware; copies for full rows and on Lavapipe. | `compose regions per frame`. | `gpu_rect_compose` | P6 | No. |
| A9 | **Confirmed** (fence wait before the next run, `SkiaGpu.cpp:1605`; semaphores recreated, `:1446`). | — | Two runs in flight on hardware; timeline semaphore where the device has it. | `draw runs/s, draw median`. | `gpu_draw_two_runs` | P6 | No. |
| A10 | **Confirmed** (barriers after every layer). | — | Barrier only when a later read or write overlaps. | `compose median` with 10 windows. | `gpu_lean_barriers` | P6 | No. |
| A12 | **Confirmed.** `asyncScanout` needs `!fFrameAnimating` and no timestamps (`Compositor.cpp:3490-3492`). | — | Hold the animation buffers per slot; query pool per slot. | animation frame p95. | none | P6 | No. |
| A13 | **#5547 only** for the Intel parts; the missing warm-up shaders (LCD, gradients) are on main. | — | Profiling only under `fDebug`; warm-up list extended; i7b hang is open item 5. | `gpu draw warm up ms`. | `gpu_draw_parallel_compile` | P6 | No. |
| A14 | **Confirmed** (`SetUploadPending()` after every finish, `SkiaOffscreen.cpp:574, 675`). | — | Skip the re-upload when the bytes still match. | offscreen Sync benchmark. | none | P6 | No. |
| I1 | **Confirmed.** Fence poll with timeout 0 at compose (`CompositorShare.cpp:348-366`). | — | Wake the compose loop a little before the blank and wait at most a bounded slice for a share that is nearly done. | `share retry N` per 10 s. | `gpu_share_wait_us` | P6 | No. |
| C1 | **Confirmed** (e.g. `Compositor.cpp:342, 387, 1906`); #5552 adds more. | — | No `B_DO_NOT_RESCHEDULE` on the wakes that start a frame. | m13-measure input latency. | none | P6 | No. |
| C2 | **Confirmed.** | — | Scratch vectors and `ShareDraw` in the compositor scratch; pool layer lists. | `gpu-profile` malloc. | none | P6 | No. |

### Input

| ID | Verdict | Proof | Reference | Planned fix | Stick proof | A/B | PR | Contract |
|---|---|---|---|---|---|---|---|---|
| I2 | **Confirmed, larger than stated.** `MouseFilter::Filter` takes `LockAllWindows()` (write) per mouse move (`desktop/src/servers/app/Desktop.cpp:596`). Same in Haiku. Write paths under a plain move: `SetCursor()` and `SetManagementCursor()` take the write lock themselves (`Desktop.cpp:1427, 1452`; a read lock around them deadlocks), `SetLastMouseState()` (which may call `SetFocusWindow()`), `SetViewUnderMouse()`, `NotifyMouseEvent()` listeners, `DefaultWindowBehaviour::MouseMoved()` (state machine, hover cursor, focus follows mouse). | — | Its own lock for the mouse state, the view under the mouse and the cursor; the cursor set outside the window lock; then the read lock for a plain move, the write lock for the rest. Its own pull request (not P2). | m13-measure input p95 while a window draws. | `mouse_read_lock` (app_server setting) | own PR | No. |
| I3 | **Mostly wrong.** The `new BMessage` at `InputServer.cpp:3287` is dead code since review A (the event port only carries wake-ups; `length` is set to 0). Merging moves is already done where it is safe: `EventDispatcher` gives views without pointer history only the latest move and drops moves older than 100 ms (`EventDispatcher.cpp:741, 876-886`). Merging in input_server would take points from views that ask for all of them. | libinput accumulates per frame, but has no per-view history option. | No change. | — | none | — | No. |

## Open hardware items as stick steps

Each step names the boot, the switches, and the line to read from
`generated/boot-5625u-<n>/` or the X1 copy. The logging they need is part of the PR named.

| # | Item | Step | Line to read | Logging added in |
|---|---|---|---|---|
| H1 | SMU clocks on the AMD laptop (GFXCLK under load, throttling) | Boot A, 60 s G5 bench with `gpu_debug true` | `smu gfxclk MHz min/avg/max temp C throttle 0x..` every 10 s (from `R5_GPU_GET_SENSORS`) | P1 |
| H2 | Mesa shader cache on BFS | Any boot: start VulkanTeapot twice | `ls ~/config/cache/mesa_shader_cache` count after run 1 and 2; `MESA_SHADER_CACHE` line from `meson-log.txt` in the build (lead) | none (P5 if missing) |
| H3 | MTYPE_NC coherence (K1) and the one-read submit (K4) | Boot B `gfx9_vram_cached true`; boot C `gfx9_submit_readback false` | no `vm fault`, no `gpu lost`, `r5-draw-compare` 0 diffs, `submit us p50` | P1 |
| H4 | Intel plane tiling | X1 boot | `intel plane 0 ctl 0x.. tiling linear/X/Y stride N` once at mode set | P3 |
| H5 | X1 parallel compile hang (i7b) | X1 boot with `gpu_draw_parallel_compile true` | `pipeline executor stack KiB N`, then either `warm up ms` or the KDL stack | P6 |
| H6 | Per-pass compositor times and ioctl counts | Both machines, `gpu_debug true`, m13-measure + G5 | `compose passes copy/blur/shadow/glass/anim us`, `FENCE_WAIT t0 N/s`, `GET_INFO N/s`, `eop to retire us p99` | P1, P3, P6 |

## Stick plan (P1)

Superseded for the stick by `docs/archive/GPU-ROUND1-STICK1.md` (15 Dec 2026): the same boots plus the P3 switches on B, then a power off and a cold start F, and the Bluetooth steps of #5550 on F. The table below is the P1 part.

One stick, the AMD reference machine, four boots (five with a bisect), with the settings changed only by
`boot-next perf1` (lead's answer, 15 Dec 2026: no boot per switch). Each step saves the
round 1 lines of the boot that is running in `~/perf1/<boot>.txt`, and
`scripts/read-stick-logs.py` copies the syslog as usual.

| Boot | Written by | radeon_hd settings | Run | Read |
|---|---|---|---|---|
| A | `boot-next perf1` | `gpu_debug true` | VulkanTeapot `--window --seconds 10`; G5 bench 60 s; m13-measure (drag, resize, scroll); 60 s idle desktop | `radeon_hd: 10 s user jobs … vm flush F skip 0 submit us avg … lean 0 on_change 0`; `radeon_hd: 10 s smu gfxclk MHz min/avg/max … throttle` (H1); `display core: retrace: 10 s …` (I4); VulkanTeapot FPS, G5 FPS, m13-measure p50/p95 |
| B | plain `boot-next` | A plus `gfx9_vram_cached true`, `gfx9_flush_on_change true`, `gfx9_lean_submit true` | the same | `radeon_hd: perf round 1 vram mtype nc, vm flush on change`; `radeon_hd: k1 vram pte … mtype 0`; `10 s user jobs … skip S` with S ≫ F, `submit us avg` below A's, `lean 1 on_change 1`; FPS and p95 against A; no `vm fault`, no `gpu lost`; `r5-draw-compare` clean (H3) |
| R2 | plain `boot-next` | `gpu_debug true`, `gpu_selftest true`, `gpu_hang_test 1`; `~/m10/next` 2 | M10 boot 2: the hang test and the reset | `check` passes as M10 boot 2; `gpu selftest after reset ok`; `GFX9 scratch 0xdeadbeef` and `fence landed` again after the reset (K6) |
| R3 | plain `boot-next` | `gpu_hang_test 2`; `~/m10/next` 3 | M10 boot 3 | `check` passes as M10 boot 3 (K6) |
| bisect | `boot-next perf1 k1` (or `k3`, `k4`) | A plus that one switch | only when B regressed or showed a fault | the same lines |
| end | plain `boot-next` | file and the M10 note removed | — | — |

K6 (the 8 KiB ring) has no switch and runs on every boot. Its pass is `GFX9 scratch 0xdeadbeef`, `fence landed` and `k2_ib wb deadbeef` on A and B, `ring waits … of 2048`, and boots R2 and R3. If one fails, the K6 commit is reverted.

Pass for each switch: no `vm fault`, no `gpu lost`, no draw differences, and its counter
moved the expected way. A switch that passes becomes default on for `0x15e7` only, in a
follow-up commit; GRAPHICS.md ("VMID 1", "VMID per open file") is updated then.

### Result of stick 1 (15 Dec 2026)

Logs: `generated/boot-5625u-68/perf1` (lead's checkout). Start B against start A:
- submit us avg about 100 to 1-2 (K4); `skip` 0 to most jobs (K3);
- syncwait spurious 49 to 0 (K12, `exact 1`); GPU lock hold avg 28 to 13 us (K7, `split 1`); retire late avg 32 to 26 us (K5, priority 20);
- Godot G5 Vulkan forward_plus 1167 to 1558 fps, mobile 1304 to 1898 fps; the m13-measure drag and resize targets met on both;
- no `queued job … failed`, `vm fault` or `gpu lost` on A or B.

R2: `check` PASS. R3: the second hang gave `gpu off until reboot: second hang`, and the desktop kept running; `check` timed out waiting for it, since the second hang job goes out only with a GPU submit and the desktop draws on the CPU after the first reset. `check` now starts a short GPU program while it waits on M10 boot 3. K6: `GFX9 scratch 0xdeadbeef` and the K2 fence on every start.

All six switches of start B (`gfx9_vram_cached`, `gfx9_flush_on_change`, `gfx9_lean_submit`, `gpu_lock_split`, `gpu_sync_wake_exact`, `gpu_retire_priority 20`) are default on for a release-supported GPU (`0x15e7`) since then; `false`, or another priority, in the radeon_hd settings still wins. Every other GPU, Intel included, keeps them off until its own stick; the X1 A/B for the three core switches is #5578. A later A/B stick must write the six switches as `false` on its start A.

## Outcome of P3 and P4 (15 Dec 2026)

P3 is #5561 (GPU core). P4 is #5562 (libdrm-r5). Both are compiled, neither is built or booted yet.

| ID | Outcome |
|---|---|
| K5 | Done. One lock per retire pass; `gpu_retire_priority` (default 20 on a release-supported GPU since stick 1, normal elsewhere); 10 s line `retire wakes … late us`. The interrupt part (`B_INVOKE_SCHEDULER`) was already on main. |
| K7 | Done; `gpu_lock_split` is default on for a release-supported GPU since stick 1, off elsewhere. Waits, queries and LOG_REGS leave the block clean; areas are deleted after the lock is released; the GTT create runs without the lock on AMD too. 10 s line `gpu lock … hold … wait`. |
| K9 | Done, no switch. Counts, a lowest-free hint and a parked count; the slot chosen is unchanged. A one-time `bo counts differ` line under `gpu_debug` if they ever disagree with a scan. |
| K10 | Done for AMD with the new op `vm_map_batch` (one `sfence` per call, before any flush). Intel already batched (#5547). The per-page "VA is free" lookup stays: it also guards the kernel's CSA mapping. |
| K11 | Done with the new op `batches_coherent`; Intel only, with `intel_batch_flush false`. |
| K12 | Done. Per-waiter condition variable; exact wakes with `gpu_sync_wake_exact`, default on for a release-supported GPU since stick 1, off elsewhere. |
| K14 | Not built. The submit's number comes from the ring write, and fences, the fence page, syncobjs and sync files compare against it. Additive design in #5563 (`docs/design/GPU-SUBMIT-QUEUE.md`), waiting for the owner. Not on the round 1 stick. |
| D1 | Already on main. |
| D2 | No change. The Intel lock covers only a table lookup; reading without it needs rules for a file that closes during the read. |
| D3 | No change. The "done" answer from the block was already on main. "Busy without an ioctl" was dropped: `retired` moves only with the retire pass, up to 1 s late without the interrupt. |
| D4 | Done. QUERY_STATE2 answers NO_RESET from a readable block. |
| D5 | Moved to P5. RADV and ANV map through their own Mesa patches, not `amdgpu_bo_cpu_map`. |
| D6 | Done. No lock and no scan in GEM_CLOSE until the process shares a buffer. |
| D7 | Done. 32 tries with a pause. Host test with a writer that never stops: fallbacks fell from 4.48 to 1.31 million of 6 million reads. |

## Outcome of P5 (15 Dec 2026)

P5 is #5564 (Mesa, WSI, Zink). Compiled, not built or booted.

| ID | Outcome |
|---|---|
| M1 | Done behind `gpu_fifo_queue`. app_server queues a FIFO chain's presents (`AS_R5_SHARE_FIFO`) and shows one per frame; the WSI drops its retrace wait. |
| M2 | Done. Presents without a reply and one flush per swap behind `gpu_zink_async` (`haiku-zink-async.patch`); a stopped share is tried again up to four times (no switch). |
| M3 | Dropped (owner, 15 Dec 2026): Mesa advises against LTO builds. |
| D5 | Done in Mesa, not libdrm (`haiku-radv-map-keep.patch`, `haiku-anv-map-keep.patch`): a buffer keeps its first map. |

## Order

1. P1 (AMD kernel, without K6, #5559) and P2 (desktop drawing, #5560): no open-PR files.
   P2 holds A8, the scratch part of A11, and C3; A4, A5, A7 and the rest of A11 moved
   to P6, I2 to its own pull request, I3 needs no change.
2. K6: the 8 KiB ring, its own commit in P1 (owner, 15 Dec 2026). The writeback read pointer waits for the owner.
3. P3, P4 after #5547 merges; P5, P6 after #5547 and #5552.
4. Every PR builds after the currently open children are done.
