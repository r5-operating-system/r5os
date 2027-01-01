<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# GPU submit queue: a submit that does not wait

Design, 15 Dec 2026, for finding K14 of GPU performance round 1 (`docs/design/GPU-PERF-ROUND-1.md`). On 15 Dec the owner chose to change what the submit and fence calls mean, as Linux's `drm_sched` does, and to build it in round 1. The conditions: a version check between the kernel and the R5 DRM library, so that a mismatched pair fails cleanly, and the GFX9 contracts stay exactly as they are (section "What does not change"). The other option, a new call next to the old one with the old path unchanged, was not chosen: R5 has no 1.0 release and nothing outside R5 uses the interface yet, so two paths would be cost without a user.

**Status (16 Dec 2026): built.** K14a to K14e landed in one pull request, #5565 (libdrm `2.4.134-5`), and the review fix for waits on another program's work in #5585 (libdrm `-6`). This note is kept as the design record; where it and the code differ, the code and `CHANGELOG.md` are right, and the differences found so far are corrected below. Not yet proven on hardware: the stick checks at the end of "The work, in parts".

## In plain words

Today a program that hands the GPU work waits inside that call until the GPU can take it. It waits for two things: the work it depends on (another frame, another program's buffer) and room in the ring. Linux doesn't make the program wait. It puts the work in a queue and returns at once, and a scheduler writes the work to the ring later. The program's thread can then prepare the next frame in the meantime.

R5 gets the same queue. The number a submit returns then no longer comes from the ring, because queued work has no ring position yet. It is a scheduler number, handed out when the program submits. Everything a program sees (waits, the fence page, sync objects, sync files) uses scheduler numbers. Ring numbers stay inside the kernel. The ring itself is written exactly as today, by the same code; only the moment and the thread change.

## Who calls these calls today

| Caller | What it uses | Changes with this design |
|---|---|---|
| R5 DRM library (`libdrm-r5`), AMD and Intel front ends | `CS_SUBMIT`, `FENCE_WAIT`, the fence page, syncobjs, sync files, `MARK_SET`/`MARK_GET`, Intel's per-buffer `last_seq` | Yes: struct versions, the version check, and nothing else in its logic (it already treats the number as "rises, and everything up to `retired` is done"). |
| Mesa (RADV, ANV, Zink) | Never directly; always through the R5 DRM library | No. The EGL Zink patch reads only `GET_INFO`'s first 32 bytes. |
| app_server | `GPUCopy.cpp`: `CS_SUBMIT` and `FENCE_WAIT` on its own file. `CompositorShare.cpp`: `FENCE_WAIT` on a program's present mark, from another file | Struct versions only. The cross-file wait is why the numbers are device-wide (below). |
| `r5-gpu-isolation` (tool) | `CS_SUBMIT`, `FENCE_WAIT` | Struct versions. |
| `r5gpuinfo`, `r5-gpu-selftest` | `GET_INFO` (print `api_major`) | No. |
| Tests: `user_boundary_test`, `scripts/test-r5-libdrm.c`, `test-r5-i915.c`, `test-r5-fence-page.c`, `test-r5-gpu.cpp` | Syncobjs, the fence page, fake `GET_INFO` | The fakes report major 2; new queue tests (below). |
| GPU Driver Kit | Its contract is `r5_gpu_backend.h` (the vendor ops). Not released | The ops keep their shape (below). |
| Outside R5 | None known: no 1.0 release, no published SDK that includes `r5_gpu.h` | — |

Every caller is in this repository and is changed in the same pull request.

## The design

### Scheduler numbers

- **One counter per device**, 64 bits, starting at 1. `CS_SUBMIT` takes the next number under the GPU lock and returns it in `sequence` (same field, same place). The numbers are device-wide, not per file: app_server waits on a program's present mark from its own file, and sync files move numbers between processes. Today's ring numbers are device-wide for the same reason.
- **Kernel jobs** (the kernel stage, VM flushes, the flush fence that takes `sequence-1` on AMD) keep ring numbers and get no scheduler number. They never appear in user space.
- **"Done"** for a scheduler number `n`: `n` is not higher than the highest number handed out, and no live job carries `n`. At most 64 jobs are live (`kMaxJob`), so the check is a short scan under the lock. This rule stays true when jobs of different files finish in a different order than their numbers. That can happen, because files have separate queues (below).

### The queue

- *Since 27 Dec 2026 a file has a queue per ring (`docs/GPU-ARCHITECTURE.md`, "More than one ring"). The text below is about one ring, and holds for each of them.*
- **One queue per file**, first in, first out, like a `drm_sched` entity. A file's jobs reach the ring in the order of their numbers. Jobs of different files do not wait for each other, except through sync objects, as in Vulkan.
- **CS_SUBMIT** does what it does today up to the ring write: copy in, check the IBs are mapped, check the sync objects are live, take a free job slot. Then it hands out the number, stores the signal points (a binary signal stores the scheduler number, as it stores the ring number today), marks the slots PENDING, and queues the job. It holds a reference on the buffer ranges of the IBs, as a parked buffer does, so an unmap after the return cannot pull an IB away. Then it returns.
- **Fast path:** when the file's queue was empty, the job's waits are already met and the ring has room, the calling thread writes the ring at once, as today. A program that never fills the ring sees the same latency as now.
- **The retire thread** (K5's thread, `gpu_retire_priority`) writes queued jobs. It wakes on the end-of-pipe interrupt, on a signal of a sync object a queued job waits for, and on a new submit. Each pass goes over the files in turn and writes each file's first job whose waits are met while the ring has room. Without the interrupt, the existing one-second poll drives it: slower, still correct.
- **The ring write** is today's code from `gpu_submit()`, moved unchanged into one function `gpu_ring_write(job)`: the line flushes, the VMID bind (`as_bind`), `set_job_pasid`, `user_submit`, `as_unbind`. The job keeps its ring number next to its scheduler number. The retire pass turns "the ring has passed ring number r" into "these jobs are done", as it does today.
- **Depth:** at most 64 live jobs across the device, as today. When all 64 are taken, CS_SUBMIT waits for one, as it does now for a full ring. Per file at most 16 queued and not written, so one program cannot take every slot.

### What each call returns and compares

| Call or field | Today | With the queue |
|---|---|---|
| `CS_SUBMIT` `sequence` | ring number, after the ring write | scheduler number, before the ring write |
| `CS_SUBMIT` itself | waits for dependencies (up to `kFreeWaitUs`) and ring room (`kRoomWaitUs`) | returns at once, except when all job slots are taken |
| `FENCE_WAIT` `sequence` | waits until the ring passed it | waits until that scheduler number is done (rule above) |
| Fence page `retired` | highest ring number of the file's own retired jobs | highest scheduler number up to which all of the file's jobs are done (in order, because of the file's FIFO) |
| Fence page slot `submitted`, `point` | ring number at submit and at retire | scheduler number at submit and at done |
| Slot flag `PENDING` | submitted, not retired | queued or on the ring, not done |
| `MARK_SET` / `MARK_GET` | the file's last ring number | the file's last scheduler number |
| Sync files | carry a ring number | carry a scheduler number |
| Intel `last_seq` (libdrm-r5) | ring number of the buffer's last submit | scheduler number |

The R5 DRM library's logic stays as it is: it already uses the number only as "rises, and every job up to `retired` is done".

### A job that fails after the return

A queued job can fail when its turn comes. Its dependency may never be met within `kFreeWaitUs`, the ring may stay full past `kRoomWaitUs`, no VMID may be free, or the file may already be lost. Linux puts an error on the job's fence and signals it. R5 does the same:
- the job is done with an error;
- its signal points are set, so no waiter hangs;
- the file is marked lost (`GONE` on the fence page), as after a hang;
- the file's other queued jobs fail the same way.

Mesa then reports `VK_ERROR_DEVICE_LOST`, which it already handles. One syslog line names the reason (`r5 gpu: queued job <n> failed: wait|room|vmid|mapped|flush|ring|lost`).

### Hang and reset

- The hang policy asks the vendor for the guilty ring number (`hang_job`), as today. The job with that ring number gives the file.
- The guilty file is lost, with its queued jobs, as today.
- Other files' jobs that were on the ring are handled as today. Their queued jobs stay queued.
- While `sResetting` is set, the retire thread writes nothing. After the restart and its self-test, it writes the queues again.

### Shutdown

Before the stop hook runs, the queue is frozen and every queued job fails with `lost`. The hook itself does not change.

### The version check

- `R5_GPU_API_MAJOR` goes to 2 and `R5_GPU_API_MINOR` to 0. `r5_gpu_cs` and `r5_gpu_fence` go to struct version 2. The fields keep their places; only the meaning of `sequence` changes.
- **The kernel** refuses `CS_SUBMIT` and `FENCE_WAIT` with struct version 1. It answers `B_MISMATCHED_VALUES` (Haiku has no `B_BAD_VERSION`) and logs one line per file: `r5 gpu: CS_SUBMIT version 1 from an older R5 DRM library refused`. So an older library cannot misread numbers: its first submit fails, Mesa reports the device lost, and the program can start again on the software path.
- **The R5 DRM library** reads `api_major` from `GET_INFO` when the device is opened (it already reads `GET_INFO` there). If the major is not 2, it does not list that driver and fails every call on its file, with one line on standard error, once per program (`r5 libdrm: the GPU driver speaks interface 1, this library 2; the GPU is not used`). Mesa then finds no GPU device and uses Lavapipe and llvmpipe, which always stay installed.
- **app_server** reads `api_major` when it opens the render node for GPU copy and the compositor. If the major is not 2, it uses the software path, with one line in its log.
- **Shipping:** the kernel driver, libdrm-r5 (a new package revision), app_server and the tool come from the same image. A mismatch can only come from a partial update, and the checks above turn that into the software path, not a misread number.

### The vendor ops (GPU Driver Kit)

`user_submit`, `user_room`, `user_seen`, `as_bind`, `as_unbind`, `hang_job` and `commit_dwords` keep their shape and their meaning: they work in ring numbers, as before. Only the core calls them from a different place. A vendor backend needs no change for the queue. The Driver Kit's porting guide gets one paragraph: ring numbers stay in the backend, and the core hands out the numbers user space sees.

## What does not change: the GFX9 contracts

The scheduler sits above the ring write, in the GPU core and its calls. None of these change:

- the start order of the rings (MEC before GFX), the registers, the PSP load, the firmware blobs;
- the ring contents: each user job writes the same packets in the same order, through the same `r5_gfx9_user_submit()`;
- the first fence and scratch `0xDEADBEEF`;
- the workload, compute and kernel stages, and their switches and defaults;
- the interrupt setup and its handler;
- the GART test;
- the reset after a hang: the PSP ring stop, the reset frame, the restart, the hang policy;
- the stop at shutdown and its order.

Places that come close, and how this design stays clear of them:

1. **Which thread writes the ring.** A queued job is written by the retire thread instead of the submitting thread. The write still runs under the GPU lock and through the same function, so ring writes stay serialised as today, and the packets are the same.
2. **Kernel jobs on the same ring.** The kernel stage and VM flushes keep writing the ring directly, with ring numbers. A queued user job may now sit behind a kernel job where it used to go first. That is an ordering on the ring the contracts already allow, because kernel jobs and user jobs share the ring today.
3. **The flush fence that takes `sequence-1`** stays inside the AMD backend, in ring numbers, unchanged.
4. **The hang policy** gets the same guilty ring number. Only its lookup from ring number to file goes through the job's two numbers. The reset sequence is untouched. The queue only pauses while `sResetting` is set.
5. **Shutdown:** freezing the queue happens before the hook and is not part of it.
6. **The interrupt** wakes the retire thread as it does now. The handler does not change. Without the interrupt, the existing poll writes queued jobs.

The round 1 stick checks these anyway, on the release-supported GPU: boot A writes `0xDEADBEEF`, K2 lands its fence, R2 and R3 pass the reset boots, and power off and restart work without the caps lock blinking.

## Linux, for comparison

- `drm_sched`: one entity per context, `drm_sched_job_arm()` at submit hands out a "finished" fence with a sequence number of the entity's fence context, and the ioctl returns that number. `run_job()` writes the ring later, from the scheduler's worker, once the job's dependencies have signalled. A job that times out or fails gets an error on its fence.
- R5 differs in three places, each to keep what R5 already relies on:
  - one device-wide number space, not one fence context per entity, because app_server and sync files compare numbers across files;
  - the retire thread instead of a workqueue;
  - a lost file instead of a per-fence error code. Mesa already turns a lost file into `VK_ERROR_DEVICE_LOST`.

## AGENTS.md: the rule that was decided

This note proposed "additive from R5 1.0 on". The owner later fixed a different point in time, and that is the rule in `AGENTS.md` today: the R5 GPU interface is fixed from the first release candidate on; from then, a call that shipped does not change. Until then a call changes whenever that is the right fix, every caller in this repository changes in the same pull request, and `docs/GPU-ARCHITECTURE.md` says what changed. The version check of this design stays, because it turns a partial update into the software path instead of misread numbers, but the rule itself no longer asks for one. The comment at the top of `r5_gpu.h` follows `AGENTS.md`.

## The work, in parts

| Part | What | Notes |
|---|---|---|
| K14a | Kernel core: scheduler numbers, per-file queues, `gpu_ring_write()` moved out of `gpu_submit()`, retire-thread writes, the done rule, failure after return, hang/reset/shutdown hooks, version 2 refusal, gpu_debug lines | `r5_gpu_core.cpp`, `r5_gpu_internal.h`, `r5_gpu.h`. Overlaps with P3 (#5561) in `r5_gpu_core.cpp`. |
| K14b | libdrm-r5: struct version 2, the `api_major` check at open, new package revision | `r5_translate.c`, `r5_translate_i915.c`, package lists. |
| K14c | Other callers: app_server (`GPUCopy.cpp`, `CompositorShare.cpp`), `r5-gpu-isolation`, `user_boundary_test` | Struct version 2, the `api_major` check. |
| K14d | Host tests: a full ring (submit returns, the job is written later), retire out of number order across files, a failed late write marking the file lost and signalling its points, a version mismatch both ways | `scripts/` next to `test-r5-fence-page`. |
| K14e | Docs: `docs/GPU-ARCHITECTURE.md` (fence page, submit), the Driver Kit paragraph, CHANGELOG | |

K14a, b and c must be merged together. With only one side merged, the version check turns the GPU off: cleanly, but off. One pull request with a commit per part is simplest. Separate draft PRs work too, if they are merged as one round.

**gpu_debug lines** (every 10 s, one line): `submit direct <n> queued <n> failed <n> queue depth max <n> queue to ring us avg <a> max <m>`, and the existing `ring waits` line (now counted where the ring write finds no room). Implemented in #5565.

**Stick:** ring waits fall and submits stop blocking (the lines above), no `lost` file in an ordinary session, `0xDEADBEEF`, the K2 fence, the R2/R3 reset boots, power off and restart.

## Risks

- **A queue that never drains** (a dependency that never signals) now fails later, in the retire thread, instead of in the submit. The failure semantics above make that a lost file, not a hang.
- **Ordering across files** that worked by accident (two programs relying on submit order without a sync object) can change. Vulkan does not promise that order, and Linux breaks it the same way.
- **The retire thread does more work.** K5's priority setting and the 10 s lines show whether it keeps up.
