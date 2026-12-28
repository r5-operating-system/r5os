<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# The layer under a Linux graphics core

For the proof in `docs/design/GPU-LINUX-CORE.md`. It is not in an image and no driver uses it yet. AMD and Intel use the same layer; NVIDIA's driver has its own.

A driver file of Linux asks for headers and functions of Linux's kernel. The layer answers, and does the work with Haiku's kernel. **No file here, and no file it includes, is under the GPL.**

R5's own files are here. What comes from others, with its own notices and style, is in `distro/third_party/linux-layer/`.

| File | What | From |
|---|---|---|
| `include/r5_linux.h` | Types, bits, lists, errors: what the small Linux headers have. Included first, so those header names can be empty files | R5, MIT |
| `include/lx/haiku.h` | The few functions that the rest needs from Haiku | air/OS, MIT |
| `include/lx/`, `src/lock.c`, `sched.c`, `wait.c`, `timer.c`, `workqueue.c` | Locks, threads, waiting, timers, work | air/OS, MIT, with repairs |
| `include/linux/dma-fence*.h`, `src/dma-fence*.c` | Fences | FreeBSD, BSD-2-Clause, with the names Linux 7.3 added |
| `include/linux/scatterlist.h` | Lists of pieces of memory for a card | FreeBSD, BSD-2-Clause |
| `include/r5_memory.h`, `src/r5_memory.c` | Small memory, caches, pages, mappings, giving memory back | R5, MIT |
| `include/r5_xarray.h`, `src/r5_xarray.c` | From a number to a pointer: xarray, IDR, IDA, radix tree | R5, MIT |
| `include/r5_tree.h`, `src/r5_tree.c` | Ordered trees, trees of ranges, hash tables, lists with one link | R5, MIT |
| `include/r5_layer_haiku.h` | What the memory needs from Haiku, on top of `lx/haiku.h` | R5, MIT |
| `src/r5_support.c` | Messages | R5, MIT |

A Linux "spinlock" is a Haiku mutex here, because no code of the core runs inside an interrupt: the interrupt wakes a thread.

## Memory

R5's own, because air/OS's works differently from Linux in three places that a driver leans on:

- **Pages next to each other.** Linux has one table with an entry for every page of RAM, so `page + 1` is the next page, also when that came from another allocation. R5 has that table too. Only the parts in use take memory. air/OS makes the entries per allocation.
- **Giving memory back.** A driver keeps memory it can miss and says how to take it. R5 asks for it when an allocation fails and when Haiku says that memory is low. air/OS never asks. An allocation that waits for memory does not wait for a lock, and one inside such a request does not start another.
- **Tables from numbers to pointers** are a tree with 64 places per node. air/OS has one sorted row and moves all that comes after it at every change.

## What R5 repaired

- **RCU could wait for ever.** air/OS counts all readers together and waits for zero, which never comes while readers overlap. R5 has two counters.
- **A wound/wait lock read the holder's context**, on the stack of another thread that may be gone. R5 keeps the age in the lock. The interruptible form now ends at a signal.
- **Some fields were read without their lock**, in the RCU queue and the timers.
- **Fences.** The error of a fence is now the error of the array it is in. A fence that goes away unsignalled now wakes who waits for it, with an error and a line in the log. FreeBSD's files do neither.
- `time64_to_tm()` used a value of which only half was set. No caller; left out.

## Tests

`scripts/test-linux-layer.sh` builds the files on a PC, twice, and runs them without a card: once with a check of the memory, once with a check for threads that get in each other's way. It also reads which headers the compiler opened and refuses a GPL one. `scripts/linux-layer-test/host.c` stands in for Haiku.

The trees and tables do thousands of random steps next to a plain array that must give the same answers. With `LINUX_SRC=<Linux's source>` the script also builds one unchanged file of Linux 7.3 on the layer, `drm_mm.c` (MIT), which gives out a card's addresses for Intel and AMD, and compares its answers in the same way. That file is not in this repository.

## Still to come

`lx_haiku_*()` on Haiku's kernel, PCI, addresses for a card (through Haiku's `<DMA.h>`, so that it also works with an IOMMU), interrupts, files, sharing buffers, and the rest of the names in `docs/design/gpu-linux-core/i915-7.3.11-names.tsv`.

Known and open:

- RCU's work is not done if its thread cannot start.
- `mutex_lock_interruptible()` does not end at a signal.
- A work queue has at most four threads.
