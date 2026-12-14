<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->

# More hardware from FreeBSD: a study

Study only, 14 Dec 2026. No code, no build, no boot. The question: R5 keeps Haiku's kernel, but how much more hardware could it support by widening Haiku's FreeBSD driver compatibility layer, and what would that cost?

**[code]** means read in this repository (`haiku/` is the Haiku tree at hrev60600, `distro/` is R5). **[web]** means a web page; the URL is under Sources. **Nog niet uitgezocht** marks what this study did not check.

The two test machines are called the **reference AMD laptop** and the **reference Intel laptop** here.

## 1. Summary

| Hardware class | R5 now | Via the existing layer | Via a widened layer | Effort | Licence of what would come in |
|---|---|---|---|---|---|
| **Wi-Fi** | 15 BSD drivers through `freebsd_wlan`/`openbsd_wlan`, plus R5's own MediaTek driver; Wi-Fi 6 (HE) added by R5 to net80211 | More native BSD drivers: yes, this is what the layer is for | Linux drivers (iwlwifi, rtw89, mt76, ath11k/12k) need LinuxKPI 802.11 (option C) | Small per native driver; 15–25 sessions for LinuxKPI | BSD-2/BSD-3/ISC; Linux Wi-Fi drivers are dual GPL-2.0 OR BSD-3-Clause, ISC or BSD-3-Clause-Clear |
| **Ethernet** | 33 drivers, most from FreeBSD (PCI and USB) | Yes. Real gap: Realtek USB 1G/2.5G dongles (FreeBSD `ure`) | Not needed | 1 session per driver | BSD-2/BSD-3 |
| **USB host (xHCI)** | Haiku's own xHCI/EHCI/OHCI/UHCI | No: the layer only lends a USB *device* API to network drivers | No: FreeBSD's USB stack is a different design | — | — |
| **USB class drivers** | Haiku's own (disk, HID, audio, MIDI, ECM/NCM/RNDIS) | Only USB network adapters | No | — | — |
| **Storage (NVMe, AHCI, UFS, SD)** | Haiku NVMe (SPDK libnvme), AHCI, UFS, SDHCI; R5 added Realtek card readers (OpenBSD `rtsx`) | No: FreeBSD storage sits on CAM, which the layer does not have | A CAM layer would be large and replace working drivers | Not worth it | — |
| **Audio: HDA, USB audio** | Haiku HDA and USB audio, R5 changes; R5's own speaker-amplifier driver | No: FreeBSD audio sits on `sound(4)`, not on the network layer | A `sound(4)` layer: possible, little to gain | Not worth it | — |
| **Audio: DSP microphones (SOF, AMD ACP)** | None | No | No: FreeBSD has no SOF or ACP microphone driver either | Must be written natively | — |
| **Input: I2C HID, touchpads, touchscreens** | Haiku `i2c_hid`, `usb_hid`, `i2c_elan`, PS/2; air/OS precision-touchpad work planned for R5 | No | A `hid(4)` layer could bring FreeBSD `iichid`, `hmt` (multitouch) and friends | 3–5 sessions, hardware needed | BSD-2 (to be checked per file) |
| **Sensors, ACPI** | Haiku ACPICA plus thermal, battery, lid, light-sensor drivers | No | Not needed: both use ACPICA; small drivers can be copied natively | Per driver | BSD-2 |
| **Bluetooth** | Haiku stack, R5 firmware loaders for MediaTek and Realtek | No: FreeBSD Bluetooth is built on netgraph | No | Native (air/OS has an MIT Intel loader) | — |
| **GPU** | R5's own interface in `radeon_hd` and the Intel backend, RADV/ANV on top | No | Only through LinuxKPI + drm-kmod (option D): a choice against the current GPU decision | 25–40+ sessions, many sticks | MIT mostly, some GPL-2.0 |

**In one line:** the FreeBSD layer is a *network* layer. It already brings almost all of the Ethernet and older Wi-Fi drivers. For the classes that cost R5 the most work (GPU, laptop audio, touch, Bluetooth firmware, sensor hub), FreeBSD either has nothing better, or has it only through LinuxKPI.

## 2. Recommendation

**Route A first: keep the network layer current and fill the network gaps. Do not widen the layer to other classes now.**

- It costs little, all of it permissive licences, and it fits how Haiku already works.
- The one widening that might pay off later is input (`hid(4)`, route B), and only if R5's own touchpad and touchscreen work hits a wall.
- LinuxKPI (routes C and D) stays an option, not a plan. For Wi-Fi it waits until FreeBSD runs Wi-Fi 6 through it (see `docs/WIFI-DRIVERS.md`). For the GPU it would reverse the owner's decision in `AGENTS.md` and `docs/GPU-ARCHITECTURE.md`; that is the owner's call.

## 3. Decisions for the owner

Decided by the owner on 14 Dec 2026, all four as recommended:

1. **Route A first:** keep the network layer current and fill the network gaps. Routes B, C and D are not started.
2. **GPU:** R5 keeps its own small GPU interface (`AGENTS.md`, GPU). drm-kmod is not studied further now.
3. **Keeping up:** FreeBSD driver updates come in through Haiku's syncs when R5 merges `upstream`; R5 writes the procedure for re-merging its own compat copies (A3).
4. **Test hardware:** one or two Realtek USB Ethernet adapters (RTL8153/RTL8156) are bought; first check whether VirtualBox USB pass-through works with R5, otherwise the test rides on a stick that is made anyway.

The questions as they were asked:

1. **Which route first?** A (network only, recommended), B (A plus a FreeBSD input layer), C (start LinuxKPI for Wi-Fi), or nothing now.
2. **GPU:** keep R5's own small interface (recommended, current decision), or study drm-kmod through LinuxKPI as a later replacement or fallback.
3. **Keeping up with FreeBSD:** take FreeBSD driver updates only through Haiku's syncs when R5 merges `upstream` (recommended), or sync drivers from FreeBSD ourselves between Haiku syncs.
4. **Test hardware for route A:** buy one or two cheap USB Ethernet adapters (Realtek RTL8153/RTL8156) so a new driver can be tested without a stick, through VirtualBox USB pass-through (not checked whether that works with R5, nog niet uitgezocht).

## 4. What R5 has now

### 4.1 The compatibility layers [code]

`haiku/src/libs/compat/` has five layers:

| Layer | What it gives a driver |
|---|---|
| `freebsd_network` | The FreeBSD kernel subset a network driver needs: `bus.cpp`/`bus_dma.cpp` (bus space and busdma), interrupts and MSI/MSI-X (`bus.cpp`, `pci.cpp`), `callout.cpp`, `taskqueue.c` and `fbsd_subr_taskqueue.c`, `mutex.c`/`condvar.cpp`/`synch.cpp`, mbufs (`mbuf.c`, `fbsd_uipc_mbuf*.c`, `fbsd_kern_mbuf.c`), `if.c`/`fbsd_if.c`/`fbsd_ether.c` (the `ifnet` side), `miibus.c` (PHYs), `firmware.c` (`firmware_get()`), `usb.cpp`/`usb_util.c` (FreeBSD's USB *device* API on Haiku's USB stack), `sysinit.c`, `eventhandler.c`, `sbuf`, `bufring` |
| `freebsd_iflib` | FreeBSD `iflib` for the newer Intel Ethernet drivers (`iflib.c`, `kobj.c`, `mp_ring.c`, `nvlist`) |
| `freebsd_wlan` | FreeBSD `net80211` (79 files) plus crypto |
| `openbsd_network`, `openbsd_wlan` | OpenBSD's `net80211` (36 files) on top of the FreeBSD layer, used by `iaxwifi200` (OpenBSD `iwx`) |

A driver is plain FreeBSD source under `dev/` plus a short `glue.c` with macros such as `HAIKU_FBSD_WLAN_DRIVER_GLUE(iaxwifi200, iwx, pci)` and `HAIKU_DRIVER_REQUIREMENTS(OBSD_WLAN)` (`haiku/src/add-ons/kernel/drivers/network/wlan/iaxwifi200/glue.c`). 38 driver directories use these macros.

What the layer does *not* have: CAM (storage), `sound(4)`, `hid(4)`/`hidbus`, `evdev`, netgraph (Bluetooth), DRM, LinuxKPI. Attach covers PCI and USB only (`device.c`, `pci.cpp`, `usb.cpp`). Haiku's September 2025 activity report mentions a refactor of the attach code that "potentially" opens other buses [web].

### 4.2 Drivers [code]

- **Ethernet** (`haiku/src/add-ons/kernel/drivers/network/ether`, 33 directories): FreeBSD `em`/`igb` (`ipro1000`), `igc` (`intel22x`), `re` (`rtl81xx`), `bge`, `msk`, `alc`, `ale`, `age`, `jme`, `vr`, `axge`/`axe` (`asix88xxx`, USB), `vmx`, `virtio` and more. Haiku-native: `usb_ecm`, `usb_ncm`, `usb_rndis`, `usb_davicom`, `etherpci`, `wb840`.
- **Wi-Fi** (`.../network/wlan`, 15): `iaxwifi200` (OpenBSD `iwx`, Intel AX200/201/210/211, 17 PCI IDs in `if_iwx.c`), `idualwifi7260` (`iwm`), `iprowifi2100/2200/3945/4965`, `atheroswifi` (`ath`), `broadcom43xx` (`bwi`), `realtekwifi` (`rtwn`), `realtekwifi8187`, `ralinkwifi`, `marvell88w8335/8363`, `zydwifi1211`, `aironetwifi`.
- **Not present:** FreeBSD `ure` (Realtek RTL8152/8153/8156 USB Ethernet, the most common USB-C dongles). `grep if_ure` finds nothing.

### 4.3 R5's own additions [code]

- `distro/kernel/src/libs/compat/freebsd_network/`: R5 copies of `bus.cpp`, `bus_dma.cpp`, `condvar.cpp`, `device.c`, `if.c`, `fbsd_if_media.c`, `usb.cpp`, `compat/net/if_media.h`, with 42 SPDX snippets (for example IOMMU mapping in busdma).
- `distro/kernel/src/libs/compat/freebsd_wlan/net80211/`: R5's Wi-Fi 6 layer (`ieee80211_he.c`, `ieee80211_he.h`) and changes to `input`, `output`, `node`, `sta`, `ht`, `vht`, `ioctl`, `scan_sw`, `hostap`, BIP crypto.
- `distro/rest/src/libs/compat/openbsd_wlan/net80211/`: changes to `ieee80211_input.c` and `ieee80211_haiku.cpp`.
- `distro/network/wlan/mt7922wifi/`: R5's MediaTek MT7921/7922 driver on `freebsd_wlan`, MIT (`if_mtk.c`).
- `distro/rest/src/add-ons/kernel/drivers/network/ether/rtl8125/`: OpenBSD `rge` (`if_rge.c`) for Realtek 2.5G.
- `distro/kernel/src/add-ons/kernel/busses/mmc/rtsx/`: OpenBSD `rtsx` card reader, adapted to Haiku's MMC bus directly, not through the layer (`docs/RTSX.md`).

### 4.4 Which FreeBSD version, and how it is updated

- Haiku synced all FreeBSD network and Wi-Fi drivers, `iflib` and `net80211` with **FreeBSD 15.0** in December 2025 – January 2026 (commit titles quoted by Phoronix and the Haiku log) [web]. In February 2026 Haiku also synced its OpenBSD Wi-Fi code [web]. R5 has this through the `upstream` merge at hrev60600 (`git log -- haiku/src/libs/compat`: `4f5c603ab9`).
- `haiku/src/libs/compat/freebsd_network/compat/sys/param.h` still says `#define __FreeBSD_version 1200086` (FreeBSD 12). The drivers are newer than that number says; a driver that tests the number may take an old code path. Nog niet uitgezocht which drivers do.
- **Tooling:** there is no sync script in the tree. `freebsd_network/tools/` has only `miidevs2h.awk` and `usbdevs2h.awk` (device tables). The Haiku docs (`haiku/docs/develop/drivers/network.rst`) describe Haiku's own network-driver interface, not the FreeBSD sync. A sync is done by hand by a Haiku developer: copy the new FreeBSD files over `dev/`, then fix the layer until everything builds. Haiku's wiki page on porting FreeBSD drivers: nog niet uitgezocht.
- **R5 cost of a sync:** every R5 copy in `distro/kernel/src/libs/compat/` must be re-merged by hand when Haiku syncs again. The `net80211` copies (Wi-Fi 6) are the largest part.

## 5. Per class

### 5.1 Wi-Fi

`docs/WIFI-DRIVERS.md` (17 Nov 2026) already studied this. Short version: native BSD drivers fit the existing layer; the Linux drivers on FreeBSD (iwlwifi, rtw88/89, mt76, ath10k/11k/12k) run only through LinuxKPI 802.11, which Haiku and R5 do not have. On FreeBSD, Wi-Fi 6 through LinuxKPI was still a to-do at that time.

- **Reference AMD laptop:** MediaTek; R5's `mt7922wifi`.
- **Reference Intel laptop:** Intel AX201; `iaxwifi200` (OpenBSD `iwx`) lists it (`0x02f0`, `0x06f0`, `0xa0f0` and more in `if_iwx.c`).

### 5.2 Ethernet

Almost everything FreeBSD has for PCI Ethernet is already here. Neither reference laptop has a built-in Ethernet port (nog niet uitgezocht for the AMD laptop; the Intel laptop has none). For laptops, USB adapters matter most:

- ASIX: present (`asix88xxx` = FreeBSD `axge`/`axe`).
- Realtek RTL8152/8153/8156: **missing**. FreeBSD `ure` uses the same USB device API that `asix88xxx` already uses through the layer, so it should fit the existing layer. 1 session. Test: a real dongle.
- CDC ECM/NCM: present (Haiku native).

### 5.3 USB

Haiku has its own xHCI, EHCI, OHCI, UHCI (`haiku/src/add-ons/kernel/busses/usb`) and class drivers. FreeBSD's USB stack (`usb_bus`, `usb_xfer`, `usb_request`) is only emulated inside the layer for network drivers (`usb.cpp`). Taking FreeBSD's xHCI would mean replacing Haiku's USB stack; no gain. A known xHCI issue on the reference Intel laptop (an "Evaluate Context" error) is a native bug, not a missing driver.

### 5.4 Storage

FreeBSD's `nvme(4)`, `ahci(4)` and `sdhci(4)` all hand disks to CAM, FreeBSD's SCSI layer. The layer has no CAM, and Haiku already has working NVMe (SPDK `libnvme`, BSD-3), AHCI, UFS and SDHCI drivers. R5 brought the OpenBSD `rtsx` card reader over by adapting it to Haiku's MMC bus directly (`docs/RTSX.md`). That is the model for single drivers: copy the chip logic, write a Haiku glue, no layer.

### 5.5 Audio

- **HDA and USB audio:** Haiku has its own; FreeBSD's `snd_hda`/`snd_uaudio` sit on `sound(4)`. A `sound(4)` layer would be new work for drivers Haiku already has. Codec quirk tables can be read from FreeBSD (BSD-2) when one is missing.
- **Laptop microphones and DSPs (SOF on Intel, ACP on AMD):** FreeBSD has no support. A FreeBSD developer said in 2025 that SOF is not supported but planned; a June 2026 FreeBSD bug report still has no digital-microphone path [web]. Only Linux has these (GPL-2.0, reference only). FreeBSD cannot help here.
- **Speaker amplifiers:** R5 already writes its own (`distro/media/.../cs35l41`, `docs/AUDIO-AMP.md`). FreeBSD has none for this chip (nog niet uitgezocht in detail).

### 5.6 Input

FreeBSD 13+ has a `hid(4)` bus with `iichid` (I2C transport), `usbhid`, `hms` (mouse), `hmt` (multitouch: precision touchpads and touchscreens), `hkbd`, `hpen` [web]. Haiku has `i2c_hid`, `usb_hid`, `i2c_elan`, `wacom`, and R5 plans to take air/OS precision-touchpad work (`docs/design/AIROS-FEATURES.md`).

A `freebsd_hid` layer would need `hidbus`, the HID report parser, `evdev` or a bridge into Haiku's input server, and I2C/ACPI attach. That is route B: 3–5 sessions, and it only pays off if Haiku's own HID code cannot do a device. Licence: the out-of-tree `iichid` port is BSD-2-Clause; the in-tree header of `iichid.c` and `hmt.c` was not checked (nog niet uitgezocht).

### 5.7 Sensors and ACPI

FreeBSD and Haiku both use ACPICA. Small FreeBSD drivers (`amdtemp`, `coretemp`, `amdsmn`, `acpi_als`) are BSD-2 and can be copied as native Haiku drivers without a layer. The AMD Sensor Fusion Hub (tablet mode, rotation on the reference AMD laptop): FreeBSD support nog niet uitgezocht.

### 5.8 Bluetooth

FreeBSD Bluetooth is built on netgraph (`ng_ubt`, `ng_hci`, `ng_l2cap`); Haiku has its own stack. Only the firmware knowledge is useful: FreeBSD's `iwmbtfw` loads Intel firmware and added AX411/BE200 IDs in March 2026 [web]. R5 already has an MIT reference for the Intel loader from air/OS (`bt_firmware`), and its own loaders for MediaTek and Realtek (`distro/kernel/.../h2generic/h2mediatek.cpp`, `h2realtek.cpp`). No layer.

### 5.9 GPU

See section 6, option D.

## 6. LinuxKPI and drm-kmod (options, not the plan)

### 6.1 What it is

FreeBSD's **LinuxKPI** (`sys/compat/linuxkpi`) implements part of the Linux kernel API on FreeBSD, so Linux drivers build with few changes. `docs/WIFI-DRIVERS.md` counted 51 source files and 251 `include/linux` headers in the core, plus `linux_80211.c` (10,309 lines) for Wi-Fi [code, FreeBSD `main`, Nov 2026]. Licence: BSD-2-Clause (FreeBSD Foundation and others).

**drm-kmod** (github.com/freebsd/drm-kmod) is Linux's DRM with `amdgpu`, `i915` and `radeon`, built as FreeBSD modules on LinuxKPI. FreshPorts lists the ports as BSD-2-Clause, MIT and GPL-2.0 together [web]. The Linux DRM core, `amdgpu` and `i915` are mostly MIT-style; a FreeBSD review says "most of the code is dual BSD/GPLv2-licensed, but some of it is just GPLv2" [web]. drm-kmod used to ship a separate `linuxkpi_gplv2` module (dma-buf and related); it was dropped around the 5.15 port [web]. Which files in today's drm-kmod are GPL-2.0-only: nog niet uitgezocht.

### 6.2 What Haiku would need

A Haiku-side LinuxKPI would sit next to `freebsd_network`, or on top of it (FreeBSD's LinuxKPI itself uses FreeBSD's busdma, taskqueues and mbufs, which the layer already has). Needed on top: `struct page` and page-level mappings, workqueues, RCU, `kref`/`idr`/`xarray`, `wait_queue`, `completion`, `ww_mutex`, `dma-fence`/`dma-resv`/`dma-buf`, `seq_file`/`sysfs`/`debugfs` stubs, MMU notifiers (for user pointers), PCI and ACPI glue. For drm-kmod also TTM (GPU memory manager), GEM, the DRM file interface and the scheduler. All user copies through `user_memcpy()` (SMAP).

**Proof it can be done on a Haiku kernel:** air/OS builds Linux 6.18 `i915` as the Haiku add-on `i915_drm` with its own Linux compat layer, GPL-2.0 as a whole (`docs/design/INTEL-GPU-PLAN.md`). R5 reads it as a reference only.

### 6.3 Option C: LinuxKPI for Wi-Fi

Pros: one layer, many Wi-Fi chips (Intel, Realtek, MediaTek, Qualcomm). Cons: 15–25 sessions before the first card works; on FreeBSD several of these drivers were still half-working and without Wi-Fi 6 (`docs/WIFI-DRIVERS.md`, section 2); R5 has since written its own Wi-Fi 6 layer for net80211, which LinuxKPI 802.11 would not use. Licence: permissive (BSD-2 layer, drivers dual or permissive).

### 6.4 Option D: drm-kmod for the GPU

The current decision (`AGENTS.md`, GPU; `docs/GPU-ARCHITECTURE.md`, point 4; `docs/design/INTEL-GPU-PLAN.md`, decision 1 of 11 Dec 2026) is R5's own small interface, not a port of `amdgpu` or `i915`.

| | R5 interface (current) | drm-kmod through LinuxKPI |
|---|---|---|
| New GPUs | Each family needs its own bring-up work in R5 | Follows Linux: many AMD and Intel generations at once |
| Power, display, reset | R5 writes each piece (rings, reset, stop at shutdown done for one AMD family) | Comes with the driver |
| Size in the kernel | Small, readable, MIT | Hundreds of thousands of lines, hard to review |
| Licence | MIT | Mostly MIT, some GPL-2.0; the built module may be GPL-2.0 as a whole, which `docs/LICENSING.md` allows only as a separate work |
| Fit with Mesa | RADV/ANV through the R5 DRM library (already working) | RADV/ANV/radeonsi against the Linux DRM interface (more of Mesa unchanged) |
| Cost | Continuing work per family | 25–40+ sessions for LinuxKPI + TTM + one driver, then sticks per GPU; keeping up with each Linux release |
| What is lost | — | Most of the M-milestone work in `radeon_hd` (rings, reset contracts) would be replaced |

This is a real choice for the owner, not a recommendation to switch. The study's view: keep the current route; reconsider only if a third GPU vendor or many generations are needed.

## 7. Licences per route

| Route | What enters the image | Licence |
|---|---|---|
| A: more network drivers | FreeBSD/OpenBSD driver files, Haiku glue, firmware | BSD-2/BSD-3/ISC drivers, MIT glue and R5 snippets; vendor firmware licences (redistributable, unmodified) |
| B: input layer | FreeBSD `hid(4)`, `iichid`, `hmt` and a new MIT layer | BSD-2 expected (headers to be checked file by file) |
| C: LinuxKPI 802.11 | FreeBSD LinuxKPI, Linux Wi-Fi drivers | LinuxKPI BSD-2; iwlwifi and rtw88/89 `GPL-2.0 OR BSD-3-Clause` (R5 takes BSD-3), ath10k ISC, ath11k/12k and mt76 BSD-3-Clause-Clear; firmware under linux-firmware licences |
| D: drm-kmod | LinuxKPI plus DRM, TTM, `amdgpu`/`i915` | MIT mostly; any GPL-2.0-only file makes that module GPL-2.0-only. Rules from `docs/LICENSING.md`: stays GPL-2.0-only, never combined with GPL-3.0 code, and a separate kernel module is not independent of the kernel by itself. A per-file SPDX scan is needed first |

The MIT default for R5's own code stays on every route: new glue and layers are MIT with SPDX headers.

## 8. Cost

Estimated in AI sessions and test sticks. One "session" is one focused coding session (draft PR), built and booted by the lead.

| Work | Sessions | QEMU | Hardware |
|---|---|---|---|
| A1: FreeBSD `ure` (Realtek USB Ethernet) | 1 | Builds and loads; QEMU has no Realtek USB NIC | A USB dongle; maybe VirtualBox USB pass-through (nog niet uitgezocht), else 1 stick shared with other work |
| A2: set `__FreeBSD_version` to match the 15.0 sync, check drivers that test it | 1 | Yes (virtio, e1000 in QEMU) | No |
| A3: a written R5 procedure for re-merging R5's compat copies after a Haiku sync | 1 | Yes | Wi-Fi on both reference laptops at the next stick |
| B: FreeBSD `hid(4)` layer + `iichid` + `hmt` | 3–5 | Partly (QEMU USB tablet through `usbhid`) | Touchpad and touchscreen: 1–2 sticks |
| C: LinuxKPI core + 802.11 + one driver | 15–25 | Little (no Wi-Fi in QEMU) | One stick per chip family |
| D: LinuxKPI + drm-kmod + one GPU | 25–40+ | Lavapipe only, the driver cannot be tested | Many sticks per GPU |

## 9. Not checked (nog niet uitgezocht)

- The current FreeBSD LinuxKPI file count and drm-kmod per-file licences (numbers above are from Nov 2026 and from FreshPorts).
- Whether FreeBSD has a native `iwx` port on its own net80211 that could replace OpenBSD `iwx` (choice 4c in `docs/WIFI.md`).
- AMD Sensor Fusion Hub support on FreeBSD.
- Whether VirtualBox USB pass-through works for an R5 USB network driver.
- Whether the reference AMD laptop has an Ethernet port.
- Haiku's own wiki or docs on porting a FreeBSD driver.
- Which drivers test `__FreeBSD_version`.

## Sources

Code in this repository: `haiku/src/libs/compat/`, `haiku/src/add-ons/kernel/drivers/network/`, `haiku/src/add-ons/kernel/busses/`, `haiku/src/add-ons/kernel/drivers/{audio,input,disk,power,sensor,bluetooth}`, `distro/kernel/src/libs/compat/`, `distro/network/wlan/mt7922wifi/`, `distro/rest/src/add-ons/kernel/drivers/network/ether/rtl8125/`, `docs/WIFI-DRIVERS.md`, `docs/RTSX.md`, `docs/AUDIO-AMP.md`, `docs/GPU-ARCHITECTURE.md`, `docs/LICENSING.md`, `docs/design/INTEL-GPU-PLAN.md`.

Web:
- [Phoronix: Haiku pulls in drivers from FreeBSD 15](https://phoronix.com/news/haiku-december-2025)
- [Phoronix: Haiku Wi-Fi updates from OpenBSD, Feb 2026](https://phoronix.com/news/haiku-os-february-2026)
- [Haiku activity report, Sept 2025](https://www.haiku-os.org/blog/waddlesplash/2025-10-13-haiku_activity_contract_report_september_2025)
- [Haiku git log](https://cgit.haiku-os.org/haiku.git/log)
- [FreshPorts drm-kmod](https://freshports.org/graphics/drm-kmod) and [drm-current-kmod](https://www.freshports.org/graphics/drm-current-kmod)
- [FreeBSD review D10021 (drm licences)](https://reviews.freebsd.org/D10021)
- [FreeBSD bug 274910 (linuxkpi_gplv2 removed)](https://lists.freebsd.org/archives/freebsd-ports-bugs/2023-November/044903.html)
- [drm-kmod repository](https://github.com/freebsd/drm-kmod)
- [FreeBSD LinuxKPI wiki](https://wiki.freebsd.org/LinuxKPI)
- [iichid(4)](https://man.freebsd.org/iichid(4)), [iichid port](https://freshports.org/sysutils/iichid), [iichid import commit](https://lists.freebsd.org/pipermail/dev-commits-src-all/2021-January/000794.html)
- [FreeBSD forum: SOF on FreeBSD](https://forums.freebsd.org/posts/783199/)
- [FreeBSD bug 296398: DMIC not captured](https://lists.freebsd.org/archives/freebsd-bugs/2026-June/035384.html)
- [FreeBSD commit: Intel AX411/BE200 Bluetooth IDs](https://lists.freebsd.org/archives/dev-commits-src-all/2026-March/070475.html)
