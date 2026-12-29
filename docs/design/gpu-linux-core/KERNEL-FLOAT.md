# Floating point in the kernel, for AMD's screen code

For step L5 of `docs/design/GPU-LINUX-CORE.md`. 29 Dec 2026. **A design: nothing of it is written yet.** AMD's Display Core calculates clocks and timings with floating point. In step L5 that code runs in R5's kernel.

## In short

- **R5's kernel does not have to change.** It already keeps the floating point state wherever it could get lost, except between a program and its own system call. The pair `kernel_fpu_begin()` and `kernel_fpu_end()` in the layer covers that one. It is there since the work for Intel.
- **One file of AMD is replaced by one of ours**: `dc_fpu.c`, two functions and two questions. It counts per processor, and that goes wrong on the layer.
- The calculating itself takes 2 to 3 KiB of the 16 KiB kernel stack. How deep the whole screen code goes is measured before it drives a screen.

## What the kernel does today

There are two kinds of state. The **registers** hold numbers. The **settings** (MXCSR and the x87 control word) say how to round and which errors stop the program.

| When | Registers | Settings | Where |
|---|---|---|---|
| Interrupt or fault while in the kernel | Saved and put back, all of them | The same | `intr_bottom` in `64/interrupts.S` |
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

A kernel thread has 16 KiB, with one guard page. An interrupt uses the same stack, and keeps up to 2,688 bytes of registers there.

Read from the compiled code: for each function the largest frame, added along the deepest chain of direct calls. AMD's calculating files of 7.3.11 were compiled for this with Haiku's compiler and the kernel's settings, 91 of the 92 files.

| | Bytes |
|---|---|
| Calculating for the AMD test computer (DCN 2.1) | 2,176 |
| The deepest found, newer generations (DCN 3.14 and 3.2) | 3,088 |
| Changing the picture, in the Display Core that R5 has today (6.18, as a program) | 4,552, of which 1,520 are R5's own log functions |

**These are lower limits**: calls through a function pointer are not in them, and neither are `amdgpu_dm` and the calls above it. They say that the calculating is not the problem, not that the whole fits. Therefore:

1. The build check gives a warning for a frame above 1,536 bytes today. AMD allows itself 3,072 for these files. The check gets a list of the functions above our limit, so that a new one stands out.
2. The layer gets a measuring aid, off by default: fill the free part of the stack with a pattern at the way in, and look on the way out how much of it is gone.
3. If less than 4 KiB stays free, the way in goes through a thread of its own (C). If that is still too little, a larger stack for that thread is a change to the kernel, with a design of its own.

The registers fit the kernel's rules: the 91 files contain no AVX and no x87 instruction, only SSE.

## What changes

| File | Change |
|---|---|
| `distro/graphics/linux-layer/src/r5_dc_fpu.c` (new, MIT) | The four functions of `dc_fpu.h`, counting per thread |
| `distro/third_party/linux-layer/include/lx/sched.h` | One counter in the task |
| `distro/graphics/linux-layer/include/linux/fpu.h` | The header AMD asks for, naming the pair; `kernel_fpu_available()` is yes |
| `distro/graphics/linux-layer/src/r5_machine.c` | The comment on waiting, and the measuring aid |
| `scripts/linux-core.py` | `dc_fpu.c` goes on the list of replaced files |

Nothing in `distro/kernel`, nothing in `radeon_hd`, and nothing that is on by default.

**Licence.** `dc_fpu.c` and `dc_fpu.h` are MIT and were read. Linux's own files for the pair (`arch/x86/include/asm/fpu`, `linux/fpu.h`) were not opened.

## Tests

On the PC, with the layer's own test:

- Begin, sleep, end on another processor: the settings of the caller are back.
- Two threads with different settings, on one processor, taking turns inside the pair: both calculate with the start values, both get their own back.
- Nesting, and `DC_RUN_WITH_PREEMPTION_ENABLED()` inside it.

On R5 in QEMU, as a program that calls a test driver:

- The same three, from a program that rounds down and asks for a signal at a division by zero.
- The program reads its registers after the call: nothing of the kernel is in them.
- **The real calculation**: the same input for AMD's DCN 2.1 code once in a program and once in the kernel, while other threads calculate. Every bit of the answer has to be the same.

On a real computer only together with the first start of `amdgpu`, after the owner's yes.

## Not established

- How deep the whole screen code goes on the stack.
- AVX-512. The kernel keeps those registers in an interrupt, but none of our test computers has them.
- The one file that did not compile, `dml2_top_legacy.c`: it asks for a header that was not found.
- `dmub_abm_cacp.c`, `dmub_abm_cacp.h` and `mod_power.h` in AMD's screen code carry no licence text. They are not read or built until that is cleared up.
