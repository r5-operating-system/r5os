# Floating point in the kernel, for AMD's screen code

For step L5 of `docs/design/GPU-LINUX-CORE.md`. 29 Dec 2026. The design, and what was built of it the same day. AMD's Display Core calculates clocks and timings with floating point. In step L5 that code runs in R5's kernel.

## In short

- **R5's kernel does not have to change.** It already keeps the floating point state wherever it could get lost, except between a program and its own system call. The pair `kernel_fpu_begin()` and `kernel_fpu_end()` in the layer covers that one. It is there since the work for Intel.
- **One file of AMD is replaced by one of ours**: `dc_fpu.c`, two functions and two questions. It counts per processor, and that goes wrong on the layer.
- The calculating itself takes 2 to 3 KiB of the 16 KiB kernel stack. How deep the whole screen code goes is measured before it drives a screen.

## What the kernel does today

There are two kinds of state. The **registers** hold numbers. The **settings** (MXCSR and the x87 control word) say how to round and which errors stop the program.

| When | Registers | Settings | Where |
|---|---|---|---|
| Interrupt or fault while in the kernel | x87 and SSE saved and put back; AVX not, so no kernel code may use it (`scripts/check-kernel-avx.sh`) | The same | `intr_bottom` in `64/interrupts.S` |
| Interrupt or fault while in a program | Saved and put back | The same | `intr_bottom_user` |
| Another thread gets the processor | The compiler keeps none across a function call | **Kept per thread** | `x86_context_switch()` in `headers/private/kernel/arch/x86/64/cpu.h`, Haiku's `4c76039f6f` |
| New thread, also one of the kernel | Start values | Start values | `x86_64_thread_entry` in `64/arch.S` |
| A program calls the kernel | Not saved, and the program does not expect it | **Those of the program stay on** | `x86_64_syscall_entry` |
| Back to the program | Cleared, so nothing of the kernel leaks | Left as they are | `CLEAR_FPU_STATE()` |

So code in the kernel that calculates has one problem: after a system call it runs with the settings of the program. A program that rounds down gets a differently calculated screen. A program that asked for a signal at a division by zero can bring down the kernel, because the fault then happens there, and `arch_int.cpp` answers that with a panic. And what the kernel leaves in the settings, the program finds.

## What the pair does

`distro/graphics/linux-layer/src/r5_machine.c`. Begin: keep the settings of the caller in the thread's own task, empty the x87, set the start values (`0x1f80`, `0x037f`). End: empty the x87, put the settings back. It does not keep the registers, and does not need to: by the rules of the compiler no caller expects them to survive a function call.

**Sleeping inside the pair is allowed on R5.** On Linux it is not. Here the settings travel with the thread, and the place they are kept in is the thread's own. An interrupt halfway keeps everything. So a lock, a wait or an allocation in the middle of a calculation is no fault.

**Not from an interrupt.** The task belongs to the interrupted thread. The layer runs a driver's interrupt handlers in threads of their own (`r5_irq.c`), so AMD's code does not get there.

## Why AMD's `dc_fpu.c` cannot stay

AMD wraps the pair in `DC_FP_START()` and `DC_FP_END()`, in 108 places in 31 files, and lets them nest. Its counter is **per processor**, and it relies on `preempt_disable()` to keep the thread there. In our layer `preempt_disable()` does not stop the scheduler. Then:

- A thread moves to another processor halfway, and its end counts down there. The settings of the program are never put back.
- Another thread comes on the same processor, finds the counter at 1, and calculates with the settings of its own program.

Three ways out:

| | What it takes | Verdict |
|---|---|---|
| **A. Count per thread** | Our own `dc_fpu.c`, some 40 lines, with the counter in the task beside the settings | **Proposed** |
| B. Really stop the scheduler | Interrupts off during a calculation that also allocates memory | No: allocating may wait, and the whole computer stands still meanwhile |
| C. One kernel thread for all calculating | Every way into the screen code goes through one queue | Not now. AMD also calculates from its own work queues, so the pair is needed anyway. It is the way out if the stack turns out too small |

A does not patch AMD's file: it is left out of the build and ours comes in its place, as for the other replaced files. The names and the behaviour towards the caller stay AMD's, and `DC_RUN_WITH_PREEMPTION_ENABLED()` keeps working because it asks the same counter.

## The stack

A kernel thread has 16 KiB, with one guard page. An interrupt uses the same stack, and keeps 512 bytes of x87 and SSE registers there.

Read from the compiled code: for each function the largest frame, added along the deepest chain of direct calls. AMD's calculating files of 7.3.11 were compiled for this with Haiku's compiler and the kernel's settings, 91 of the 92 files.

| | Bytes |
|---|---|
| Calculating for the AMD test computer (DCN 2.1) | 2,176 |
| The deepest found, newer generations (DCN 3.14 and 3.2) | 3,088 |
| Changing the picture, in the Display Core that R5 has today (6.18, as a program) | 4,552, of which 1,520 are R5's own log functions |

**These are lower limits**: calls through a function pointer are not in them, and neither are `amdgpu_dm` and the calls above it. They say that the calculating is not the problem, not that the whole fits. Therefore:

1. The build check gives a warning for a frame above 1,536 bytes today. AMD allows itself 3,072 for these files. The check gets a list of the functions above our limit, so that a new one stands out.
2. The layer has a measuring aid: fill the free part of the stack with a pattern at the way in, and look on the way out how much of it is gone.
3. If less than 4 KiB stays free, the way in goes through a thread of its own (C). If that is still too little, a larger stack for that thread is a change to the kernel, with a design of its own.

The registers fit the kernel's rules: the 91 files contain no AVX and no x87 instruction, only SSE.

## What was built

| File | What |
|---|---|
| `distro/graphics/linux-layer/src/r5_dc_fpu.c` (new, MIT) | The four functions of `dc_fpu.h`, counting per thread |
| `distro/third_party/linux-layer/include/lx/sched.h` | One counter in the task |
| `distro/graphics/linux-layer/haiku/Machine.cpp` | `lx_haiku_stack_fill()` and `lx_haiku_stack_untouched()`, the measuring aid. Only the test calls it today |
| `scripts/linux-layer-test/calculate.c`, `amd_clocks.c` | The tests |

Nothing in `distro/kernel`, nothing in `radeon_hd`, and nothing that is on by default. Linux's header `linux/fpu.h`, which an earlier version of this page had on the list, is not needed: only `dc_fpu.c` used what is in it.

Still to do with the display part: `dc_fpu.c` goes on the list of files that ours replaces, and the build check gets AMD's larger limit for the calculating files.

**Licence.** `dc_fpu.c` and `dc_fpu.h` are MIT and were read. Linux's own files for the pair (`arch/x86/include/asm/fpu`, `linux/fpu.h`) were not opened.

## Tests

One set, on the PC and in R5's kernel (`calculate.c`, part "calculating"):

- Twelve threads, each with its own way of rounding, begin, wait, begin again within that, stop halfway and end. Inside they always find the start values, outside always their own. The log says how often a thread was on another processor halfway.
- An end without a begin gives a warning and changes nothing.
- **The real calculation.** AMD's own code for DCN 2.1, with AMD's tables for that chip, calculates two screens (1920 x 1080 and 2560 x 1440). Twelve threads with different settings do it at the same time, and every bit of the answer has to be the same as in a quiet program. Without the pair, and with another way of rounding, the answer is different, so the test can see it.

Only in R5's kernel:

- The program and the kernel calculate with the same compiled code, and compare.
- A second program rounds down and asks for a signal at a division by zero. The kernel divides by zero in its system call. The program then finds its settings back, and nothing of the kernel in its registers.
- The calculation leaves at least 4 KiB of the stack untouched.

**Passed in R5's kernel on 29 Dec 2026** (QEMU, by the lead): three rounds, with 70, 68 and 98 moves halfway, and 13,096 bytes of the stack left.

On a real computer only together with the first start of `amdgpu`, after the owner's yes.

## Not established

- How deep the whole screen code goes on the stack, measured on a card. The part for the screens measures it at every call and writes the lowest number in the log (`gpu-driver/Screen.cpp`); every call already has a thread of its own (C).

**Counted, not measured (29 Dec 2026):** the frames in the compiled `amd_gpu` added up along the calls. Calls through a pointer were filled in by hand, per generation. From R5's call to the calculation is about 2.6 KiB. The calculation adds 5 KiB on DCN 2.0 and 2.1, 5.5 to 6.5 KiB on DCN 3.0, 3.1, 3.5 and 4.01, and about 7.5 KiB on DCN 3.2, which has the two largest functions (5,056 and 4,368 bytes). So 6 to 8.5 KiB of the 16 should stay free, less what an interrupt takes (512 bytes of registers since 30 Dec 2026; it was up to 2.7 KiB). DCN 3.2 comes closest to the limit of 4 KiB. For DCN 3.1 and 3.2 the count itself gives more, because it puts two functions under each other that run one after the other; that was judged by reading the chain, so only the log of a card proves it.
- AVX-512. None of our test computers has it. The kernel saves those registers only for a program, not when an interrupt comes while in the kernel.
- The one file that did not compile, `dml2_top_legacy.c`: it asks for a header that was not found.
- `dmub_abm_cacp.c`, `dmub_abm_cacp.h` and `mod_power.h` in AMD's screen code carry no licence text. They are not read or built: `AMD-START.md` says who needs them.
