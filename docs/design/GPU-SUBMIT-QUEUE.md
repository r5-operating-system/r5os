<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# GPU submit queue: a submit that does not wait for ring room

Design note, 15 Dec 2026, for finding K14 of GPU performance round 1 (`docs/design/GPU-PERF-ROUND-1.md`). No code. This needs an owner decision before anyone builds it.

## In plain words

When a program hands the GPU more work than the ring can hold, the R5 kernel makes the program wait until the GPU has read far enough. Linux doesn't make it wait: it puts the job in a queue and returns, and a scheduler writes the job to the ring later. The program's thread can then prepare the next frame in the meantime.

R5 can't simply add that queue. A submit returns a number for its job, and today that number comes from the ring. A job that is still in the queue has no ring number yet.

## What compares the number today

`R5_GPU_CS_SUBMIT` returns `sequence`. The vendor assigns it when it writes the job to the ring: `r5_gfx9_user_submit()` on AMD, `intel_queue()` on Intel. On AMD a VM flush can also take a number from the same counter (`gfx9_flush_fence`). These things compare against that number:

| Who | What it compares |
|-----|------------------|
| `R5_GPU_FENCE_WAIT` | `sequence` against the ring's fence (`gpu_wait_value`, `gpu_hw_seen()`). |
| Fence page | `retired`, the highest sequence of the file's own retired jobs; libdrm-r5 compares it in `r5_fence_sequence_done()` (AMD `WAIT_CS`, Intel GEM_WAIT and GEM_BUSY). |
| Binary syncobjs | A binary signal, or a timeline signal with point 0 (RADV's queue syncobj), stores the job's sequence as its point (`gpu_submit`). `submitted` rises at submit and `point` rises at retire. |
| Sync files | `r5_drm_sync_file_fill()` carries the sequence, and another process waits on it with FENCE_WAIT on its own file. |
| Intel BO busy | libdrm-r5 keeps `last_seq` per buffer from the submit's sequence. |
| Kernel | The lost-file park (`parkSequence`), `sHighestSequence`, the hang policy's guilty job and the retire pass all work with ring numbers. |

So the number is shared between processes (through sync files) and is part of what the shipped calls mean. AGENTS.md says the R5 GPU interface is additive: a call that shipped does not change.

## Additive design

1. **Capability first.** `R5_GPU_GET_INFO` gets a new bit, `R5_GPU_CAP_QUEUE`. A library that doesn't know the bit behaves as today. The bit is set only when the vendor's settings say `gpu_submit_queue true`. It is off by default and turned on for the whole device, never per file, because sync files cross files and processes.
2. **Scheduler numbers.** With the queue on, every user submit gets a number from a new device counter, in submit order. `CS_SUBMIT` returns that number in the same `sequence` field. Kernel jobs keep using ring numbers and never show up in user space. Each job in `sJobs` keeps both its scheduler number and, once written, its ring number.
3. **One space for everything a program sees.** FENCE_WAIT, the fence block's `retired`, syncobj points, sync files and Intel's `last_seq` all use scheduler numbers. The retire pass turns the ring's fence into "the highest scheduler number that is done". The queue writes jobs in order and kernel jobs have no scheduler number, so that value only rises. A program that only uses these calls sees the same rules as today: the number rises, and every job up to `retired` is done. That is why the calls themselves need no new fields. What changes is that the numbers no longer equal the ring's, and only kernel code and the debug lines look at the ring.
4. **The old path stays unchanged.** With the setting off, `gpu_submit` works as today, word for word. Both paths share the checks (copy-in, syncobj waits, IB mapped); only the ring write moves to the retire thread (K5's priority) when the queue is on.
5. **Failures after the return.** A queued job can still fail when it is written: the ring stays full past `kRoomWaitUs`, no VMID is free, or its IB was unmapped. Linux sets an error on the job's fence. R5 would mark the file lost (GONE), and Mesa reports `VK_ERROR_DEVICE_LOST`, as after a hang. The queue holds a reference on the IB's ranges, as a parked buffer does, until the job is written, so an unmap after the submit can't pull the IB away.
6. **Limits.** The queue has a fixed depth. When it is full, CS_SUBMIT waits as it does today. The hang policy, the reset frame, the ring contents and the stop order don't change. The queue empties into the ring before a reset, or is dropped with the lost file.
7. **Counters.** Under `gpu_debug`, every 10 s: `submit queued N waited us max` (the K14 row), the queue depth, and the time from queue to ring.

## Before building it

K6 doubled the AMD ring to 8 KiB on 15 Dec. The round 1 stick shows the `ring waits` line (boot-next's saved grep). If the ring hardly ever fills on the boots with the 8 KiB ring, K14 gains little, and this note can stay a note. If it does fill, this is a change across the core, both vendors' submit paths and libdrm-r5 (Intel's `last_seq`). That makes it its own PR with its own stick boot: the M10 boots 2 and 3, because the hang policy then works with a translated number.

## Open questions for the owner

1. Build K14 at all, or decide after the round 1 stick shows how often the ring fills (recommended: decide after the stick)?
2. A device-wide switch (`gpu_submit_queue`), as above, or a new call next to CS_SUBMIT (`R5_GPU_CS_SUBMIT_QUEUED`) that only some programs use? A new call keeps the shipped call bit for bit the same, but it puts two number spaces on one device, and sync files would then need to say which space they carry. Recommended: the device-wide switch.
