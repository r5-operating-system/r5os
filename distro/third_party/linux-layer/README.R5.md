# The Linux graphics layer in R5: the parts from others

What it is, what R5 changed and how it is tested: `distro/graphics/linux-layer/README.md`. It is part of the driver `intel_gpu`, which is in the image since 29 Dec 2026.

| | |
|---|---|
| `include/lx/`, `src/lock.c`, `sched.c`, `timer.c`, `workqueue.c`, `device.c`, `pci.c`, `haiku/Haiku.cpp`, `haiku/Pci.cpp` | air/OS, https://github.com/airos-works/linux-drm, `haiku/compat`, commit `c3868fd`. MIT, Copyright 2026, air/OS |
| `include/linux/dma-fence*.h`, `src/dma-fence*.c` | FreeBSD, https://github.com/freebsd/drm-kmod, commit `649a5d179fe95a31154ca7390785cb65cd14265a`. BSD-2-Clause, Copyright (c) 2022 and 2026 Beckhoff Automation GmbH & Co. KG |
| `include/linux/scatterlist.h` | FreeBSD, https://github.com/freebsd/freebsd-src, `sys/compat/linuxkpi/common/include/linux/scatterlist.h`, commit `a6b40d746b4b727b308f2437b41f8032b921a8e5`. BSD-2-Clause, copyright in the file |
| `include/linux/dma-buf.h`, `sync_file.h`, `src/dma-buf.c`, `sync_file.c` | FreeBSD, `drm-kmod`, the same commit: `drivers/dma-buf/` and `linuxkpi/bsd/include/linux/`. BSD-2-Clause. `dma-buf.c` is Copyright (c) 2016 Matt Macy, the others Copyright (c) 2022 Beckhoff Automation GmbH & Co. KG |
| R5's changes | In SPDX snippets, MIT |

From `lx/haiku.h`, `Haiku.cpp` and `Pci.cpp` R5 took out what the layer does not call: the log in a file, the console of the kernel debugger, the pool of pages, MSI-X, ACPI, the wiring of a program's memory and the self-tests. Pages, mappings of pages and addresses for a card are R5's own, in `distro/graphics/linux-layer/haiku/`.

From `scatterlist.h` R5 took out what is for FreeBSD's kernel or an older Linux: its includes, `dma_map`, the choice between versions of Linux, the older page iterator and the copies to and from a buffer, which are wrong for a piece of more than one page. The length for the card is always a field of its own.

From `dma-buf.c` and `sync_file.c` R5 took out the calls for programs, because no program has one of these files, and changed what the head of each file says. **Some of FreeBSD's functions are not used, because they stand almost word for word in Linux's files, which are GPL-2.0-only.** A script compared the files on 28 Dec 2026. R5 wrote its own for these:

- `dma-buf.c`: `dma_buf_vmap()`, `dma_buf_vunmap()`
- `dma-fence.c`: `dma_fence_default_wait()`, `dma_fence_wait_any_timeout()` and what they call
- `dma-fence-chain.c`: `dma_fence_chain_release()`
- `dma-fence-unwrap.c`: `dma_fence_unwrap_first()`, `dma_fence_unwrap_next()`

- `scatterlist.h`: `sg_alloc_table()`, `sg_free_table()`

The same for some in air/OS's files: `smp_cond_load_relaxed()`, `tasklet_disable()` with its two variants, `tasklet_setup()`, `tasklet_init()`, `ktime_set()`, `atomic_dec_and_mutex_lock()`, and all wait queues and completions (`wait.c`, now `r5_wait.c` in `distro/graphics/linux-layer/`). Work queues are R5's own too, because they did not work well enough.

All files of the layer were compared with the source of Linux 7.3.11, for six lines in a row: 14,814 files, and later 1,603 more. **The first comparison missed the folders `kernel/`, `lib/` and `mm/`;** the scatter lists, the wait queues, the tasklets and `atomic_dec_and_mutex_lock()` were found in the second. In those three folders nothing is the same any more.

Whoever wrote them had read FreeBSD's or air/OS's version, not Linux's file. What is still the same is the names, fields and numbers that a driver uses, tables of functions, the macros for waiting, and pieces of at most six lines that the names leave little choice in.

`dma_fence_array_create()` and `dma_fence_array_init()` have four and five arguments, as Linux 7.3's MIT files call them; "signals when any of them does" no longer exists.

The MIT text is `LICENSES/MIT.txt`. The text of the FreeBSD files, each with its own copyright line. Matt Macy's asks for the notice "unmodified, this list of conditions, and the following disclaimer" in point 1, and names the author alone where the text below has "author and contributors":

```
Copyright (c) 2022 Beckhoff Automation GmbH & Co. KG

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
SUCH DAMAGE.
```
