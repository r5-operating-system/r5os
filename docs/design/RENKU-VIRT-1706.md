<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Virtualization: fixes from RenkuOS that R5 can take over (design, 20 Dec 2026)

**Carried out** in #5720 (20 Dec 2026, `docs/changelog/2026-W51.md`); kept for the sources and licences.

Desk research. Every claim names its source; where
something was not checked it says "not yet known".

## 1. What RenkuOS issue #1706 is

[RenkuOS/Source#1706](https://github.com/RenkuOS/Source/issues/1706) (opened 19 Dec 2026 by Lionel
Touati, `ltouati`, no comments yet, open) announces **RSL, the Renku Subsystem for Linux**: a
WSL2-style Linux VM manager (Rust, MIT, separate repository `ltouati/renku-subsystem-for-linux`)
that runs on top of **NVMM**, the NetBSD/DragonFly hypervisor driver that Haiku ported.

The issue is about **CPU virtualization** (Intel VMX, AMD SVM) inside NVMM. It says nothing about
the IOMMU (AMD-Vi, Intel VT-d), device passthrough, or DMA remapping. The R5 IOMMU track stays
where it is: [#4719](https://github.com/r5-operating-system/r5os/issues/4719),
`docs/design/IOMMU-RESEARCH.md`, `docs/ROADMAP.md` step 10. NVMM does not use an IOMMU (no device
is passed to a guest); source: the NVMM file list below has no IOMMU code.

The issue lists nine pieces (its table): PRs #1617, #1684, #1707, #1708, #1709 and five stacked
branches (parts 3 to 7). The issue's own status: "It does not run on an unmodified RenkuOS build
yet"; tested under QEMU/KVM with nested SVM on an AMD host, "not yet run the rebased series on
Intel hardware". #1557 (FaceTime HD webcam) is mentioned but is not virtualization; out of scope.

While comparing, a second set turned up that the issue does not list: **NVMM fixes already merged
into RenkuOS `main`** between 11 and 17 Dec 2026 that R5 does not have. They are the larger win.

## 2. What R5 has today

Source: `git ls-files` and `git show HEAD:` on `main` at `02894e6ef0`, compared file by file with
RenkuOS `main` at `5e6e94a9`.

- R5 ships the NVMM driver: `nvmm@x86_64` in `distro/desktop/build/jam/packages/Haiku` line 243.
  Device `/dev/misc/nvmm` (`nvmm_haiku.cpp` line 712). Sources are Haiku's, from the hrev60600
  merge of 10 Dec (`haiku/src/add-ons/kernel/drivers/nvmm`).
- R5 has its own copy of `nvmm_haiku.cpp` in `distro/rest` for the per-thread preemption count
  (RenkuOS `75322b3ca0`, Akakor, PR #5622, `THIRD_PARTY_NOTICES.md` "Idle, I2C and scheduler").
- Whether `libnvmm.so` ships in the image: not yet known (no `libnvmm` line in the package lists).
  R5 ships no VMM that uses NVMM (no QEMU, no RSL). Whether HaikuPorts' QEMU with `-accel nvmm`
  installs and runs on R5: not yet known.
- Open NVMM bugs on `origin`: [#3884](https://github.com/r5-operating-system/r5os/issues/3884)
  (KDL installing Windows 10), [#3899](https://github.com/r5-operating-system/r5os/issues/3899)
  (KDL installing Debian 13), [#3913](https://github.com/r5-operating-system/r5os/issues/3913)
  (QEMU crashes with UEFI and NVMM), [#4020](https://github.com/r5-operating-system/r5os/issues/4020)
  (Linux 6.18 guest crashes in `fpstate_reset` without `noxsave`). Whether any fix below closes
  one of them: not yet known; each needs a run.
- Identical between R5 and RenkuOS `main`: `nvmm.c`, `nvmm_x86.c`, `nvmm_internal.h`,
  `nvmm_ioctl.h`, `libnvmm`. So "stop the guest when signals are pending" (Haiku, RenkuOS
  `7eddd8a9`) and "dummy SMP call" (Haiku, `592104e3`, also in
  `distro/kernel/src/system/kernel/smp.cpp` line 856) are already in R5.
- Different: `nvmm_os.h`, `nvmm_haiku.cpp`, `x86/nvmm_x86_svm.c`, `x86/nvmm_x86_vmx.c`,
  `VMAddressSpace.cpp`/`.h`. Those differences are exactly the merged fixes A1 to A7.

## 3. The fixes, one table

Licences, from the file headers: `nvmm.c`, `nvmm_os.h` and `x86/*.c` are **BSD-2-Clause**
(Maxime Villard / DragonFly; the R5 snippet in a BSD file is MIT by AGENTS.md); `nvmm_haiku.cpp`
and the kernel VM files are **MIT** (Haiku). New files in the open PRs carry `SPDX-License-Identifier:
MIT`. R5 already records RenkuOS as MIT (`THIRD_PARTY_NOTICES.md`); GitHub's licence detection
for RenkuOS/Source says `NOASSERTION`, so the per-file header is what counts.

Effort is in AI sessions (memory rule), not human weeks. "Lines" is from `git show --stat`.

### A. Merged in RenkuOS `main`, missing in R5

| # | Fix | RenkuOS commit (PR, author) | Files | In R5? | Applies? | Licence | Effort | Risk |
|---|---|---|---|---|---|---|---|---|
| A1 | **User copies go the right way and refuse kernel addresses.** `os_copy_from_user`/`os_copy_to_user` are plain `user_memcpy` with NetBSD's argument order, so every copy goes backwards. In R5, `nvmm.c` line 316 and 441 write an uninitialised kernel buffer to the caller's `args->conf`, and `user_memcpy` accepts a kernel address there. | `2f0a4f36` (#1234, Alan Shearer) | `nvmm_os.h` (+21) | No (`nvmm_os.h` line 381) | Yes, as is | BSD-2-Clause file, MIT snippet | 0.1 session | Low. Security fix: a program that can open `/dev/misc/nvmm` can write kernel memory. Who can open it (devfs mode): not yet known. |
| A2 | **Lock order in `os_vmobj_map()`**: address space before cache, like the rest of the VM; the other order deadlocks with a page fault. | `964f44a4` (#1224, Alan Shearer) | `nvmm_haiku.cpp` | No | Yes, into the R5 copy in `distro/rest` | MIT | 0.1 | Low |
| A3 | **Free the guest address space on machine destroy** (was leaked). | `8830c56a` (#1225, Alan Shearer) | `nvmm_haiku.cpp` | No | Only together with A4 and B2a, see note | MIT | 0.1 | Medium alone (see note) |
| A4 | **`VMAddressSpace::Put()` deletes an address space with no ID** (NVMM's) instead of looking it up in the team table. Haiku commit `8f96442cb9`, cherry-picked. | `5abbb536` (Augustin Cavalier, Haiku) | `VMAddressSpace.h`, `VMAddressSpace.cpp` (+9 -5) | No (`distro/kernel/headers/private/kernel/vm/VMAddressSpace.h` line 172) | Yes; R5 has its own copy of the header | MIT | 0.1 | Medium: kernel VM, every team. Only the `ID < 0` path changes; NVMM's `VMVirtualAddressSpace` is the only user found by grep. |
| A5 | **Guest FPU on CPUs without XSAVE**: report x87+SSE always and save with FXSAVE. | `3fe3625b` (#1226, Alan Shearer) + `cf910e39` (Augustin Cavalier, Haiku `6956f1e7bd`) | `nvmm_haiku.cpp` | No (R5 returns mask 0 without XSAVE) | Yes | MIT | 0.1 | Low. Only CPUs without XSAVE (older than about 2011). Whether it helps #4020: not yet known (that guest runs on an XSAVE CPU). |
| A6 | **Intel: hide the host's crystal clock (CPUID 0x15) from the guest**, or Linux guest timers fire far too early. | `56c9aaef` (Alan Shearer) | `x86/nvmm_x86_vmx.c` (+12) | No | Yes | BSD-2-Clause file, MIT snippet | 0.1 | Low; Intel only |
| A7 | **TLB shootdown kicks only the CPUs that run the guest**, not every CPU (`os_ipi_kick`, `guest_cpus`). | `1ab63904` (Alan Shearer) | `nvmm_os.h`, `nvmm_haiku.cpp`, `nvmm_x86_svm.c`, `nvmm_x86_vmx.c` | No | Yes (needs `592104e3`, already in R5) | BSD-2 + MIT | 0.3 | Medium: an IPI that is missed leaves stale guest mappings. |
| A8 | Kernel VM: do not move busy pages when an area is cut in two. Not NVMM. | `6cddafaf` (#1144, Ian) | `vm.cpp`, `VMCache*`, +500 lines | Not checked | Out of scope here | MIT | – | Separate review if wanted |

**Note on A3 + A4.** RenkuOS `main` has both, and that is a **double free**: `os_vmspace_destroy()`
deletes the address space after `RemoveAndPut()`, which with A4 already deleted it. PR #1684
(`a7f32b9b`) exists to fix exactly that ("immediate KDL ... on every `nvmm_machine_destroy()`"). R5
has neither today, so R5 leaks the address space but does not crash. Since A4 is a Haiku commit,
a later upstream merge would bring it in anyway. The right end state is **A4 + the destroy code
of #1684** (no second delete), not A3 on its own.

### B. Open in RenkuOS (not merged, listed in #1706)

| # | Fix | PR (author, state) | Lines | In R5? | Applies? | Licence | Effort | Risk |
|---|---|---|---|---|---|---|---|---|
| B1 | OOM unwinds in machine/vCPU create and configure; `cpuset` `new`/`delete` pair; ioctl buffer honours `IOC_IN`/`IOC_OUT`, zeroes output buffers, uses the checked copy helpers. | #1617 `6e5837bb` (ltouati, open, not reviewed) | +49 -9 | No (R5 `nvmm_control_hook` copies both ways, line 776/782) | Yes, after A1 | BSD-2 + MIT | 0.2 | Low. Also closes a small kernel-stack leak to user space. |
| B2a | Remove the second delete in `os_vmspace_destroy()`. | #1684 `a7f32b9b` (ltouati, open) | small | – | Only with A3+A4 | MIT | with A3/A4 | Low |
| B2b | Do not write-lock unrelated machines in `nvmm_machine_alloc()`/`nvmm_kill_machines()`. | #1684 `dc691b6c` | small | No | Yes | BSD-2 | 0.1 | Medium (lock-free pre-checks with acquire/release) |
| B3 | Linux SMP guests: CPUID subleaf masks (Linux loops forever enumerating caches otherwise), VMX topology leaf 0x0B, `CR0.PG` clears `EFER.LMA`, SVM decode-assist guard, atomic `hcpu_last`, MXCSR mask reset, opt-in KVM paravirt leaves. Host unit test `h_x86_logic_test.c`. | #1707 (3 commits, ltouati, open) | +447 -63 | No | Yes in shape (based on RenkuOS `main`, where `nvmm.c`/`x86` equal R5) | BSD-2 + new file MIT | 0.5 | Medium-high: both backends; author ran it on nested SVM at an earlier commit only, "Not run: Intel VMX at this commit". The KVM PV part adds a new configure flag (ABI). |
| B4 | vLAPIC/MSI pure logic header + host test (part 1). Nothing uses it alone. | #1708 (ltouati, open) | +409 | No | Yes | MIT | with B5 | Low alone |
| B5 | In-kernel irqchip: vLAPIC, MSI ioctls, libnvmm wrappers, VMX/SVM delivery, vIOAPIC, vPIC, vPIT (parts 2 to 7). | #1709 draft + 5 branches (ltouati) | about 3,500 | No | Not now: new ioctls and libnvmm API, stacked, unreviewed, still changing | MIT (new files) | 3 to 4 | High: new kernel ABI and interrupt paths. `nvmm_do_vcpu_run()` returns `EINTR` where it returned 0. |
| B6 | RSL itself (Rust app). | separate repo, MIT | – | No | Only after B5 and a Rust toolchain on R5 | MIT | – | Product decision, not a fix |

## 4. Proposal

**Take now, one PR, "Virtualization - safer and steadier NVMM" (about 1 session):**
A1, A2, A4 + B2a (instead of A3), A5, A6, A7, B1, B2b.

All are small, all merged in RenkuOS except B1/B2 (small, readable, and B2a is the fix for a bug
that A3+A4 would cause). A1 is a security hole in a driver R5 ships today; it alone justifies the
round. These change only the NVMM driver plus the `ID < 0` branch of `VMAddressSpace::Put()`; no
GFX9, GPU, IOMMU or Settings rule in AGENTS.md is touched. Kernel rule (AGENTS.md "AI"): inspect the
path and fail cases, a compile is not a kernel fix; that is the test plan below.

**Take next, own PR, after the owner says yes: B3 (Linux SMP guests).** Wait until RenkuOS merges
#1707 or its review settles, so R5 does not port a version that still changes. Leave out the KVM
paravirt part unless a VMM on R5 needs it.

**Not now: B4, B5, B6.** Only RSL needs the in-kernel irqchip, R5 ships no VMM, and the series is
unmerged and stacked. Revisit when RenkuOS has merged it and the owner wants Linux apps on R5
(that would be a roadmap item; not offered here, memory rule "roadmap only on request").

Every port carries `Ported-from:` and `Ported-from-license:` trailers, SPDX snippets with the
author's copyright (Alan Shearer, Lionel Touati; Augustin Cavalier's two commits are Haiku's own
and keep Haiku's header), and a `THIRD_PARTY_NOTICES.md` entry under the RenkuOS section.

### Status (20 Dec 2026)

The owner said yes to the first PR. Ported in #5720: A1, A2, A4 (header only; the `ASSERT` in
`VMAddressSpace::Create()` is not taken), A5, A6, A7, B1, B2a (R5's destroy already ends in
`RemoveAndPut()`; only a comment), B2b. A3 is left out on purpose. B3 and later wait.

## 5. How each would be tested

Facts about the test machine (checked 20 Dec): WSL has `/dev/kvm`, the build user is in group
`kvm`, and `kvm_amd` `nested` is `1`. So QEMU in WSL with `-enable-kvm -cpu host` gives an R5 guest
**AMD SVM**. It does not give Intel VMX (the host is AMD).

| Test | Where | Proves | Covers |
|---|---|---|---|
| Driver loads, `/dev/misc/nvmm` opens, `NVMM_IOC_CTL` answers | QEMU `-enable-kvm -cpu host` (nested SVM) | A1, B1 basic path | SVM only |
| Negative test: `NVMM_IOC_VCPU_CONFIGURE` and `NVMM_IOC_CTL` with a kernel address return `B_BAD_ADDRESS`, no KDL | QEMU nested SVM, small test program | A1 | |
| `libnvmm_io_assist`, `libnvmm_mem_assist` (in-tree, R5 has them); `libnvmm_preempt_race` (RenkuOS has `h_preempt_race.c`, R5 does not yet) | QEMU nested SVM | A2, A4, A7, B2 | SVM only |
| 10 × create/destroy a machine while another runs; KDL check in syslog | QEMU nested SVM | A3/A4/B2a (no leak, no double free), B2b | |
| A guest boots (needs a VMM on R5, e.g. HaikuPorts QEMU with `-accel nvmm`: not yet known if available) | QEMU nested SVM | A5, A7, B3 | |
| Everything above on Intel | **Hardware only**: the Intel test laptop | A6, VMX half of A7 and B3 | VMX |
| Everything above on the AMD reference machine, bare metal | **Hardware only** | SVM without a nested hypervisor in between | real SVM |

What only hardware proves: anything VMX (A6, and the VMX halves of A7 and B3), and SVM behaviour
without KVM underneath (nested SVM hides some exits and timing). No stick is needed for this round
alone; it can ride on the next planned stick of each machine (memory rule "stick only what's new").

## 6. Sources

- RenkuOS/Source issue #1706 and PRs #1617, #1684, #1707, #1708, #1709 (`gh issue view`,
  `gh pr view`, 20 Dec 2026).
- RenkuOS/Source `main` at `5e6e94a9`, NVMM history (`git log` of the driver, 11 to 17 Dec 2026).
- R5 `main` at `02894e6ef0`: `haiku/src/add-ons/kernel/drivers/nvmm`, `distro/rest/.../nvmm_haiku.cpp`,
  `distro/kernel/headers/private/kernel/vm/VMAddressSpace.h`, `distro/kernel/src/system/kernel/smp.cpp`,
  `THIRD_PARTY_NOTICES.md`, `tracker/bugfix-queue.tsv`.
