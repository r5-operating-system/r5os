# The Linux graphics layer in R5: the parts from others

What it is, what R5 changed and how it is tested: `distro/graphics/linux-layer/README.md`. No image has it yet.

| | |
|---|---|
| `include/lx/`, `src/lock.c`, `sched.c`, `wait.c`, `timer.c`, `workqueue.c` | air/OS, https://github.com/airos-works/linux-drm, `haiku/compat`, commit `c3868fd`. MIT, Copyright 2026, air/OS |
| `include/linux/dma-fence*.h`, `src/dma-fence*.c` | FreeBSD, https://github.com/freebsd/drm-kmod, commit `649a5d179fe95a31154ca7390785cb65cd14265a`. BSD-2-Clause, Copyright (c) 2022 and 2026 Beckhoff Automation GmbH & Co. KG |
| `include/linux/scatterlist.h` | FreeBSD, https://github.com/freebsd/freebsd-src, `sys/compat/linuxkpi/common/include/linux/scatterlist.h`, commit `a6b40d746b4b727b308f2437b41f8032b921a8e5`. BSD-2-Clause, copyright in the file |
| R5's changes | In SPDX snippets, MIT |

From `scatterlist.h` R5 took out what is for FreeBSD's kernel or an older Linux: its includes, `dma_map`, the choice between versions of Linux, the older page iterator and the copies to and from a buffer, which are wrong for a piece of more than one page. The length for the card is always a field of its own.

The MIT text is `LICENSES/MIT.txt`. The text of the FreeBSD files:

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
