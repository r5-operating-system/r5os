# air/OS features for R5: groups, licences, order and tests

**Since then:** the fix pull requests #5467, #5469, #5471, #5474, #5476, #5478 and #5481 were merged on 14 Dec 2026, and the laptop keys (group 6, `AIROS-G6-KEYS.md`) the same day in #5497. #5470 (the Linux recordings) is open. What else of the groups is in R5 has not been compared line by line.

Design round, 14 Dec 2026. No code, no build, no boot in this round (owner's choice of 14 Dec: the five fix pull requests first, then almost all features, a design section per group first; not the bosch_accel hinge).

Source: air/OS (`github.com/airos-works/haiku`, branch `master`), commits from 1 Nov 2026 on, read in a local read-only copy. The fix rounds are in `generated/AIROS-FIXES-2026-12-14.md` (local) and in the five pull requests "fixes from air/OS" (storage, kernel and VM, network, USB/input/Bluetooth, libroot/sound/hardware).

## Rules that apply to every group

- **Licensing** (`docs/LICENSING.md`). air/OS changes to Haiku files are MIT; they go into R5's copy of the file in SPDX snippets with the author's name (`2026 jmgasper`, or the commit's author), and every commit carries `Ported-from:` and `Ported-from-license:`. New air/OS files keep their header (`Copyright 2026, air/OS` or `Haiku, Inc.`, MIT). FreeBSD code keeps its BSD licence (ixgbe: BSD-3-Clause, Intel). Each group adds a section to `THIRD_PARTY_NOTICES.md`, a `SECTIONS` line in `scripts/check-license-info.py` and a row in `docs/LICENSING.md`.
- **Native source.** Copies in `distro/` (`distro/kernel` with an install line in `scripts/apply-kernel-bugs.py`, or `distro/rest`, which is copied whole). No string patches.
- **Hardware: reference first, whole diff, one round** (AGENTS.md). Sleep, Intel laptops, touchpads and audio need a Linux capture on the same machine first, then the whole R5 path compared and fixed in one change before a stick.
- **Compatibility.** Haiku APIs and ABI stay. A public header change (`Joystick.h`, the USB Kit, POSIX headers) is additive.
- **RenkuOS.** The open RenkuOS pull request #5454 touches TCP, ARP, IPv4/IPv6, xHCI, EHCI, usb_raw and Transfer.cpp. Groups that change those files wait for it.
- **Checks.** `scripts/check-pr-policy.py` and `scripts/check-smap.py` before each push. User-facing text: B_TRANSLATE and catalogs; nothing in What's new that was not tested.
- **Networking claims.** QEMU usernet is not a LAN. TCP behaviour is measured on VirtualBox bridged or real hardware.

## Groups at a glance

| # | Group | Commits | Risk | Test machine | Proposed order |
|---|---|---|---|---|---|
| 1 | Robustness | 5 | low to medium | QEMU, 5625U | 1 |
| 2 | Security hardening | 3 | medium (ABI) | QEMU | 2 |
| 3 | Performance and memory | 27 | high (VM, malloc) | QEMU, 5625U | 4 (in stages) |
| 4 | Network | 34 + 3 net_server + 2 OpenSSL | high | VirtualBox bridged, RTL8125 | 5 (after #5454 and PR 3b) |
| 5 | Sleep, wake and power | 12 | high | 5625U, X1 | 6 |
| 6 | Intel laptops | 7 | medium | X1 Carbon Gen 8 | 7 |
| 7 | Touchpads | 4 | medium | 5625U, X1 | 8 |
| 8 | Audio | 3 | medium | X1 (ALC287) | 9 |
| 9 | USB devices | 5 | low to medium | QEMU, real devices | 3 |
| 10 | Bluetooth LE multi-link | 2 | medium | 5625U, LE devices | 10 |
| 11 | SDIO | 3 | low for R5 (no target) | none | 12 (or not at all) |
| 12 | Small things | 8 | low | QEMU | any time, 3 |

## 1. Robustness

**What it changes.** The kernel notices a CPU that no longer takes inter-CPU interrupts and says so instead of hanging silently. Shutdown hooks run in a kernel thread, so a hook that hangs no longer stops a restart. The kernel debugger can restart the machine without `snooze()`. The EFI loader counts trial starts of a new system itself.

| Commit | What |
|---|---|
| `c6b9a44` | ICI watch for CPUs that stop taking interrupts (`smp.cpp`, `smp.h`, `main.cpp`) |
| `5ff4cd7` | shutdown hooks in a kernel thread; a hung step no longer stops a reboot |
| `48b5d91`, `542e09d` | restart from the kernel debugger without `snooze()`; the CF9 reset was tried and taken out again (it clears RAM) |
| `82a3b1a` | EFI loader counts trial starts (`airos_trial.cpp`, `vfs_boot.cpp`, systemupdater) |

**Licences.** Haiku files, MIT; `airos_trial.cpp` and `airos_boot_control.h` are new air/OS files, MIT.

**R5 contracts.** `5ff4cd7` touches `docs/GRAPHICS.md` "GFX9 stop at shutdown": R5's own hooks (`r5_shutdown.h`, `r5_register_shutdown_hook()`, at most 8, newest first, after `sync()`, interrupts on) must keep their order and conditions. Running them in a thread with a time limit is allowed only if the radeon_hd hook still runs to the end; a change needs a restart and a power off on the 5625U without the caps lock blinking and a start that writes scratch `0xDEADBEEF`. `82a3b1a` touches the install and update design (`docs/design/INSTALL-UPDATE.md`, recovery): R5's updater decides the trial-start rule, not air/OS's systemupdater; take only the loader counter if the design wants it.

**Depends on.** Nothing outside the group.

**Test plan.** QEMU: a test hook that blocks (debug build) must not stop a restart; `reboot` from KDL in QEMU; the ICI watch with one vCPU stopped through the QEMU monitor. 5625U: restart and power off with the GFX9 checks above. EFI trial counter: QEMU with OVMF, three failed trial starts fall back.

## 2. Security hardening

**What it changes.** Stack protector canaries start with a zero byte (a string copy can't leak or forge them). `_FORTIFY_SOURCE` for `string.h`, `stdio.h`, `stdlib.h` and `unistd.h`. `PT_GNU_RELRO` is made read-only after relocation.

| Commit | What |
|---|---|
| `73abe38` | canary with a zero byte (libroot) |
| `def4410` | `_FORTIFY_SOURCE`: new `headers/posix/fortify/*.h`, `fortify.c`, the four POSIX headers |
| `b0afd6c` | RELRO read-only in the runtime loader, kernel ELF and boot loader |

**Licences.** Haiku files, MIT. `fortify.c` and the fortify headers carry `Haiku, Inc.`, MIT.

**R5 contracts.** Compatibility: the fortify headers are only active with `-D_FORTIFY_SOURCE` and add `__*_chk` symbols to libroot (additive, but every port built with them then needs that libroot; check HaikuPorts recipes that set it). RELRO makes data that a buggy program wrote after relocation fault: run R5's own apps and the big ports (Servo, Writan, Mesa) before shipping.

**Depends on.** Nothing. `b0afd6c` touches `elf.cpp` in the kernel and boot loader: check against R5's copies.

**Test plan.** QEMU: whole desktop session, Aomi, Writan, WavePebble 3D, VulkanTeapot under Lavapipe; a small test program for each fortified call (overflow → abort); `readelf -l` of R5 libraries for RELRO segments.

## 3. Performance and memory

**What it changes.** Less memory used and given back sooner (slab, vnodes, packagefs, malloc), smaller `vm_page`, faster `poll()`/`select()` and locks, the VM's fault path and page daemon rewritten, asynchronous I/O and read-ahead, fast time conversion.

| Stage | Commits | What |
|---|---|---|
| A, low risk | `55a050a`, `6fd366d`, `3178e8a`, `beae149`, `3a27032`, `35a4c94` | empty slabs and old vnodes go back over time; packagefs buffers and deactivated packages freed; semaphore table and USB DMA pools grow on demand |
| B, packagefs | `ea8cfba`, `da29308`, `0e9006e`, `d90c0b5` | 8 bytes less per node, indices and private directories built on first use |
| C, malloc | `2637d24`, `f26bcc3`; `a6ba8ec` (mimalloc 3.2.8) | freed heap memory leaves the team; optional switch to mimalloc |
| D, locks and polling | `72d400e`, `bffd3e0`, `ca68707`, `300887e`, `bdaa35b` | kernel mutexes spin while the holder runs; user mutex unlock; `poll()`/`select()` without a semaphore per call or a write lock |
| E, VM | `4138c62`, `36be97f`, `0b0619e`, `246d74b`, `c904dee` | page number from the page array, `vm_page` 64 then 48 bytes, scalable faults, page allocation and page daemon |
| F, I/O | `efe7568` | NVMe, file cache and page writer asynchronous, with read-ahead |
| G, libroot time | `216917c` | `gmtime_r()`/`timegm()` arithmetic, one ICU calendar per zone, time zone generation in the commpage (also a crash fix for zone changes under load) |

**Licences.** Haiku files, MIT. mimalloc: MIT, Copyright Microsoft Corporation and Daan Leijen (`LICENSE` in the import); it needs its own section in `THIRD_PARTY_NOTICES.md`.

**R5 contracts.** Stage E changes structures that the GPU path uses (`vm_page`, page numbers): `docs/GRAPHICS.md` "GFX9 kernel" (GART, page-table base) must be re-checked, and the K2 fence must land on the 5625U. Several air/OS VM fixes after `c904dee` only apply on top of it; they were left out of the kernel fix PR and come with stage E. Haiku's December VM work (`f00aecf4`, `4ad90fcb`, `ff30a78e`, `a116e0ca`, `251b436c`, `f8113cf4`) touches the same paths: merge upstream first or compare. Stage C with mimalloc replaces libroot's allocator: every program is affected; it stays a separate decision. `216917c` adds `timezone_generation` to `real_time_data` (commpage layout: additive at the end only). M13 performance rule: speed is measured before and after.

**Depends on.** A and B stand alone. D before E. E before F. C and G stand alone.

**Test plan.** QEMU per stage: boot, desktop, a package install and removal (packagefs), `fork()`-heavy builds, the libroot tests from air/OS (`time_conversion_test`, `pthread_fork_lock_test`) built for R5. Memory measured with ActivityMonitor and `listarea` after the same session, before and after. 5625U for stage E (GPU fence, Lavapipe and RADV desktop) and F (NVMe).

## 4. Network

**What it changes.** A modern TCP sender (SACK recovery, CUBIC, HyStart++, pacing, tail loss probes, D-SACK, delayed ACK 40 ms, IW10, larger send queue), receive batching and timer heap, drop counters, transmit checksum offload and TSO (RTL8125 first), RTL8125 64-bit DMA and descriptors, IPv6 over tun, the FreeBSD 10 GbE driver ixgbe, a new USB CDC NCM driver, OpenSSL loaded only when needed, and net_server changes.

| Part | Commits |
|---|---|
| TCP | `03e6a6a`, `e683cd2`, `ee8896a`, `4d058ae`, `c75d2e5`, `88ebe71`, `b753149`, `9ed70db`, `b427d7e`, `4bc4644`, `0c95664`, `0557891`, `7137c8a`, `88d3d7a`, `f2199d5`, `aa3cdec` |
| stack | `ba2792e`, `128b0c8`, `e083e55`, `62b03bf`, `fb4dce1`, `cbe800d`, `9caf6a4`, `31d4131` |
| FreeBSD compat | `5aea9ab`, `3840585` |
| RTL8125 | `2a10df6`, `78bef2b`, `5887548` |
| ixgbe | `c75b349` |
| USB NCM | `4b79ae1`, `a126a02`, `d120845` (usb_ecm leaves NCM devices to usb_ncm) |
| net_server | `1b75853`, `8aa6993`, `1a5d14e` (left out of the network fix PR: built on air/OS's net_server work) |
| OpenSSL | `fc7afe0` (lazy load), `00cf6ab` (depends on it) |

**Licences.** Stack and TCP: Haiku files, MIT. RTL8125: OpenBSD `if_rge.c`, ISC-style per file. ixgbe: FreeBSD 15.0, BSD-3-Clause, Copyright Intel Corporation, plus iflib (BSD-2-Clause, per file). usb_ncm: air/OS's new driver carries `Haiku, Inc.` and Michael Lotz (usb_ecm), MIT. R5 already ships Haiku's own usb_ncm (Adrien Destugues, MIT, `distro/kernel/.../usb_ncm`): pick one driver, do not ship two.

**R5 contracts.** Networking claims (no LAN claims without a LAN test). The TCP fixes held back from the network fix PR (PR 3b: `f02f5d1`, `4c7aadb`, `86c715c`, `9fef06f`, `b300981`, `085f54a`, `8534766`, `99b606f`, `be2ec4b`, `6ae22d4`, `d4f4ec1`, `55cccc7`) and RenkuOS #5454 come first. ixgbe has no R5 test hardware: it is only built, not listed as working (README rule).

**Depends on.** #5454 merged, then PR 3b, then TCP. Stack before TSO. `5aea9ab`/`3840585` before ixgbe.

**Test plan.** VirtualBox bridged: throughput and loss recovery against a LAN host (iperf3 both ways, with `tc netem` loss and reordering on the Linux side), before and after. RTL8125 on real hardware for offload and TSO. QEMU: usb-net in NCM mode if QEMU offers it, else a real NCM phone or adapter. `netstat -s` counters.

## 5. Sleep, wake and power

**What it changes.** S3 resume on Intel machines (boot disk, I2C, touch screen, touchpad, xHCI reset-resume, CPU frequency set up again), USB that stays up through suspend to idle with an open disk, the AMD PMC on family 1Ah and an off switch for it, and amd_pstates tuning.

| Commit | What |
|---|---|
| `25abe7f`, `204bdc3`, `dae6c31`, `1db94b0`, `abd359f` | S3 resume: lid and buttons wake, devices back, xHCI reset-resume, cpufreq again, touchpad contacts again |
| `56f4e8d`, `c25db3b` | USB through suspend to idle; no timeouts during sleep |
| `f9c5776`, `170447d` | s2idle: `amd_pmc false` setting; PMC on Strix and Krackan Point |
| `252a1c6`, `9e25029`, `5e303bb` | amd_pstates: balance_performance, Zen 1 P-states, boost in power saving |

**Licences.** Haiku files, MIT, and air/OS's earlier power files (MIT). Linux is read for facts only.

**R5 contracts.** Roadmap "Sleep and resume" (#3568): many laptops have only S0ix; find which state each test machine offers first. The GFX9 contracts: the GPU has no resume path; the stop at shutdown is not a suspend. R5's power service (`distro/power/server`, lid monitor) and the Settings window (a Power page follows the Settings layout). amd_pstates: R5 already has its own copy with CPPC from air/OS (`THIRD_PARTY_NOTICES.md`, "Power service" and "CPU topology"): compare first.

**Depends on.** Robustness (shutdown hook thread) helps. The USB part touches xHCI: after #5454 and PR 4b.

**Test plan.** Reference first: Linux on the 5625U and the X1, `/sys/power/mem_sleep`, the LPS0 `_DSM` calls and PMC messages, an mmiotrace of xHCI resume. Then one stick per machine with sleep, wake by lid and power button, USB disk open, Wi-Fi back.

## 6. Intel laptops

**What it changes.** A driver for Intel's HID event device (tablet mode, volume buttons on 2-in-1s), ACPI video brightness keys, I2C HID touchpads on Intel GPIO interrupts, devices with a plain interrupt, the Jasper Lake LPSS I2C controllers released from reset, the SMBIOS chassis type, and a Haswell GT2 server ID for intel_extreme.

| Commit | What |
|---|---|
| `adb51fe` | `intel_hid` (new driver), tablet server and `tabletmode` |
| `fb3d9aa` | `acpi_video` (new driver) |
| `adc2238`, `87c5595`, `389fc5b`, `d225744` | i2c_hid on Intel GPIO interrupts (generated GPIO tables), firmware tests, the GPIO interrupt fix, plain interrupts |
| `09df19f` | pch_i2c: Jasper Lake LPSS out of reset |
| `9d8c37e` | smbios: chassis type |
| `44549b4` | intel_extreme and intel_gart: Haswell GT2 Server (8086:041a) |

**Licences.** `intel_hid.cpp`: air/OS, MIT. `acpi_video.cpp`: Haiku, Inc., MIT. i2c_hid and pch_i2c: Haiku files, MIT; `generate_intel_gpio_tables.py` reads Linux pinctrl tables, so check that its output is facts only before taking `IntelGpioTables.h`.

**R5 contracts.** R5's i2c_hid has its own interrupt line (`InputReadyLine.cpp`): air/OS's `GpioInterrupt.cpp` must be merged into that design, not added beside it. intel_extreme follows the Intel GPU plan (`docs/design/INTEL-GPU-PLAN.md`; device IDs in one table). Tablet mode belongs with the convertible work (the 5625U is a convertible, the hinge sensor stays out).

**Depends on.** Touchpads (group 7) for the i2c_hid parts.

**Test plan.** X1 Carbon Gen 8: brightness keys, volume keys, touchpad if it is on I2C (Linux capture first). QEMU only builds and loads the drivers.

## 7. Touchpads

**What it changes.** Precision touchpads follow each contact and keep palms rejected; Elantech v4 status packets are no longer read as a lift.

| Commit | What |
|---|---|
| `f1f2b36` | hid_shared `TouchpadProtocolHandler`, i2c_hid `HIDDevice.cpp` |
| `c3d35da` | `ps2_elantech.cpp`/`.h` |
| `abd359f` | contacts again after a sleep (with group 5) |

**Licences.** Haiku files, MIT.

**R5 contracts.** R5 has its own touchpad work from RenkuOS and air/OS (`THIRD_PARTY_NOTICES.md`, "Touchpads and TrackPoint", R5's `distro/kernel/.../i2c_hid/TouchpadProtocolHandler.cpp`): compare per function. Input settings stay on the Settings page.

**Test plan.** 5625U touchpad and touch screen, X1 touchpad and TrackPoint; an Elantech PS/2 machine if one is at hand, else say it was not tested.

## 8. Audio

**What it changes.** An `HDA_SEND_VERB` ioctl for finding out what a codec needs, and the Realtek ALC287's setup with the speaker amplifiers it drives.

| Commit | What |
|---|---|
| `fe4dc94` | `HDA_SEND_VERB` |
| `afbef6d`, `585b5fd` | ALC287 setup, amplifiers set up when playback starts |
| `aec3e47` | late codec responses expire (left out of the fix PR: built on air/OS's late-response count) |

**Licences.** Haiku files, MIT. Verb sequences that come from Linux `patch_realtek.c` (GPL-2.0) are facts only if they are register values; check the commit's source notes before taking them.

**R5 contracts.** The CS35L41 speaker amplifier of the 5625U is R5's own clean-room MIT driver (planned): the ALC287 amplifier code must not collide with it. `HDA_SEND_VERB` is a root-only debugging ioctl (SMAP: user buffers copied).

**Test plan.** X1 Carbon Gen 8 (ALC287 in many ThinkPads: check its codec first in Linux), QEMU hda for no regressions.

## 9. USB devices

**What it changes.** Bulk and interrupt transfers with a timeout in usb_raw and the USB Kit, USB DMA pools that grow on demand, Realtek Wi-Fi dongles switched out of CD mode, Wacom tablets opened once, Xbox One/Series pads with rumble.

| Commit | What |
|---|---|
| `226e5d4` | usb_raw and USB Kit timeouts (additive API) |
| `35a4c94` | DMA pools on demand (also counted in group 3) |
| `518a982` | usb_modeswitch for Realtek dongles |
| `dbdef53` | wacom: each tablet opened once, device number released |
| `38afc26` | Xbox GIP pads in usb_hid, rumble for `BJoystick` (`Joystick.h`, `joystick_driver.h`) |

**Licences.** Haiku files, MIT.

**R5 contracts.** `226e5d4` touches usb_raw (RenkuOS #5454). `38afc26` changes a public header (`Joystick.h`): additive only, Be Book style; R5's game controllers work (`THIRD_PARTY_NOTICES.md`, "Game controllers", Settings › Game controllers) already handles Xbox pads in part: compare and keep one path.

**Test plan.** QEMU usb-tablet and usb passthrough for usb_raw; real Xbox pad, Wacom tablet and Realtek dongle where at hand, else built only.

## 10. Bluetooth LE multi-link

**What it changes.** Several LE links per controller and a negotiated ATT MTU; reception under load with flow control.

| Commit | What |
|---|---|
| `54095cc` | L2CAP endpoints, `bluetoothserver_p.h`, LE attribute client and pairing session |
| `59969a7` | reception under load (left out of the USB fix PR: needs `54095cc`'s flow control and references) |

**Licences.** Haiku files, MIT; air/OS's LE files, MIT.

**R5 contracts.** R5's Bluetooth Kit (`libr5bt.so`, `docs/LIBR5.md`) and its order (BLE before the rest, memory of 16 Nov): the kit's calls stay; multi-link is under them.

**Test plan.** 5625U with two LE devices at once (keyboard and mouse), reconnect after sleep.

## 11. SDIO

**What it changes.** SDIO cards on the MMC bus with an interface for function drivers, and Intel's SDIO slots (Bay Trail, Cherry Trail, Braswell).

| Commit | What |
|---|---|
| `26c6023`, `ba085f6`, `67d3e9f` | `mmc_sdio.cpp`, `sdio_card.cpp`, `sdio.h`, `sdhci_intel.cpp` |

**Licences.** New files air/OS, MIT; sdhci and mmc Haiku files, MIT.

**R5 contracts.** None of R5's test machines has an SDIO slot or card. Recommendation: leave it until there is a function driver R5 needs (an SDIO Wi-Fi chip) and hardware to test.

## 12. Small things

| Commit | What | Licence |
|---|---|---|
| `e665313` | virtio_console: ports of a VirtIO serial device | air/OS, MIT |
| `e966312` | FAT long names stored as UTF-16 and read as UTF-8 | Haiku, MIT |
| `31d4131` | IPv6 over tun (also listed under network) | Haiku, MIT |
| `9d8c37e` | SMBIOS chassis type (also under Intel laptops) | Haiku, MIT |
| `48b5d91`, `542e09d` | restart from KDL (also under robustness) | Haiku, MIT |
| `44549b4` | Haswell GT2 Server ID | Haiku, MIT |
| `58cc471` | unix sockets: one descriptor-carrying send per read, `MSG_CTRUNC` (fix; with group 4) | Haiku, MIT |

**Test plan.** QEMU: virtio-serial port with a host socket, a FAT image with non-ASCII long names written in R5 and read in Linux and back.

## Order and why

1. Robustness and small things: small, testable in QEMU, help every later stick (a hung hook no longer blocks a restart).
2. Security hardening: QEMU only, independent.
3. USB devices: small, after PR 4b.
4. Performance and memory in stages A to G, one pull request per stage, each measured; stage E only with a 5625U GPU check.
5. Network after #5454 and PR 3b, measured on a bridged LAN.
6. Sleep, wake and power: reference first on both machines.
7. Intel laptops, then touchpads, then audio: X1 rounds, Linux capture first.
8. Bluetooth LE multi-link.
9. SDIO only with hardware and a reason.

## Not in this document

- The bosch_accel hinge sensor (owner, 14 Dec).
- `d744c68` "fixes from Beacon-OS" (author and licence unknown).
- `c35475f` (what `system_info.free_memory` means): not for R5. It changes the meaning of a public API; the owner chose Haiku's (14 Dec).
- `517b2b4` (pthread locks across `fork()`) and `b8841ce` (ioctl pointer checks in 14 drivers): fixes, in their own pull request after the libroot fix PR.
