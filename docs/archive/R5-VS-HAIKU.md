# R5 Operating System compared with Haiku

Archived on 30 Dec 2026. This is the state of 7 Dec 2026 and is not kept up to date; scaling and sleep, for example, were built after it.

Scope: every merged pull request on `r5-operating-system/r5os` from #1 (26 Oct 2026) to #4993
(`origin/main` 19e9ee58366, 7 Dec 2026): 764 merged PRs, plus the installer design #4990 merged later that day. Haiku side: `upstream/master`
c8998989a8b (5 Dec 2026).

Sources: `gh pr list --state merged` (titles), `CHANGELOG.md` and `docs/changelog/2026-W44`–`W49`,
`distro/WHATSNEW` (builds 10001–10096), `README.md`, `tracker/STATUS.md`, the `distro/` tree, and
`git ls-tree upstream/master` for what Haiku itself ships.

How to read the columns:

- **Haiku**: what `upstream/master` has for that feature (checked in the Haiku tree; "none" means no
  matching component there).
- **Kind**: new (Haiku has nothing like it), changed (Haiku has it, R5 does it differently),
  fixed (a bug fix; "from Haiku" / "from air/OS" / "from RenkuOS" names where the fix came from),
  removed (R5 dropped it).
- **State**: shipped (on by default), opt-in (present, off until a setting turns it on),
  experimental (on the image, labelled experimental), design only (a merged plan, no code).
  "On Selected Hardware" means the default is on only for the one release-supported GPU / machine.
  Taken from the changelog, What's new and README wording. Shipped means "in the image and on",
  not "tested everywhere".
- **PRs**: main PR numbers; small follow-ups are left out.

PRs that only change docs, reviews, roadmap, plans or tracker status are not rows, except in
"Build and tools" and "Docs". Many early features came in through large overlay PRs (#3–#17)
before the "Area - what the user gets" titles; those rows point at the build in What's new instead.

---

## Summary

R5 keeps Haiku's APIs and apps, and adds a great deal on top. Counted by rows in this document
(one row = one user-visible feature or real behaviour difference):

| Area | Rows | new | changed | fixed | removed | of which design only |
|---|---:|---:|---:|---:|---:|---:|
| Kernel and memory | 12 | 3 | 5 | 4 | 0 | 0 |
| Drivers and hardware | 13 | 8 | 1 | 4 | 0 | 1 |
| GPU and graphics | 17 | 13 | 2 | 2 | 0 | 1 |
| File systems and disks | 7 | 2 | 2 | 3 | 0 | 0 |
| Network and wireless | 13 | 8 | 1 | 4 | 0 | 1 |
| Bluetooth | 7 | 5 | 0 | 2 | 0 | 0 |
| Audio, MIDI and media | 9 | 5 | 1 | 3 | 0 | 0 |
| app_server and look | 11 | 6 | 3 | 2 | 0 | 1 |
| Tracker | 9 | 5 | 2 | 2 | 0 | 0 |
| Deskbar | 6 | 2 | 2 | 2 | 0 | 0 |
| Settings | 18 | 15 | 3 | 0 | 0 | 0 |
| Multi-user and sign-in | 11 | 9 | 1 | 1 | 0 | 0 |
| Apps | 13 | 7 | 1 | 2 | 3 | 1 |
| R5 libraries and kits | 12 | 12 | 0 | 0 | 0 | 0 |
| Security | 5 | 2 | 1 | 2 | 0 | 0 |
| Installer and updates | 4 | 0 | 3 | 0 | 1 | 1 |
| Build and tools | 9 | 7 | 2 | 0 | 0 | 0 |
| Docs | 3 | 3 | 0 | 0 | 0 | 0 |
| **Total** | **179** | **112** | **30** | **33** | **4** | **6** |

Of the 179 rows, 5 are opt-in (fully or in part) and 2 are experimental.

In plain words:

- **112 rows are things Haiku does not have at all.** The largest blocks: GPU drawing and Vulkan on the
  GPU (RADV through R5's own small kernel interface, Zink for OpenGL, a GPU compositor, Skia
  drawing), one Settings window with about 20 pages, real multi-user (accounts, Sign in, lock screen,
  guest, fast user switching, administrator prompt, `sudo`), Bluetooth audio and game controllers,
  Wi-Fi 4/5/6 with WPA3, the R5 libraries (icons, UI, admin, Wi-Fi, Bluetooth, game, security,
  spelling, archive), and new apps (Writan, Aomi, Device Manager, CPU Info, MIDI monitor).
- **30 rows are things Haiku has that R5 does differently**: window frame and themes, Deskbar styles,
  Tracker grid and navigation, About as a Settings page, an encrypted key store, the AMD64
  baseline (x86-64-v2, 2 MB pages), out-of-memory handling, updates from R5's own server.
- **33 rows of fixes**, many folding dozens of PRs. R5 marks 162 open Haiku Trac tickets as
  fixed (`tracker/STATUS.md`). Fixes taken from other Haiku forks are marked (air/OS, RenkuOS);
  one upstream merge (#4119) brought in Haiku's own later changes.
- **Removed**: Quick Tour and User Guide on the desktop, the separate Users & Accounts program,
  Haiku's system package repository in the image, leaf-menu scroll arrows, Aomi's WebKit engine.
- **Opt-in or experimental, not on by default**: the GFX9 workload and compute stages, Display Core
  on other GPUs, Bluetooth headset microphone, the speaker-amplifier firmware path, Aomi
  (experimental), seamless boot picture. Design only (6 rows): sleep and wake, the GPU Driver Kit, VPN, UI scaling/HiDPI, the Neverball demo, the installer redesign (#4990).
- **Hardware limit**: the GPU path is on by default only On Selected Hardware; every other computer
  draws the same desktop in software (Skia on the CPU, Lavapipe for Vulkan, Painter in Safe mode).

---

## Kernel and memory

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| AMD64 baseline | Generic x86_64 | Kernel and user space built for x86-64-v2; AVX2/FMA dispatch in memcpy and math, GNU hash, page-safe string scans | changed | shipped | #4437, #4439, #4443–#4446 |
| 2 MB pages | 4 KB pages only for contiguous/device memory | 2 MB large pages for contiguous and device memory and GPU areas, on by default; safe stop when a split has no spare table | changed | shipped | #4435, #4436, #4459, #4464 |
| CPU topology and scheduler | Zen SMT read as cores; no capacity-aware scheduling | Correct Zen SMT topology, scheduler uses idle and faster cores, ACPI C-states (from air/OS) | fixed (from air/OS) | shipped | #4212 |
| CPU microcode | Intel microcode loader; AMD limited | Microcode for every supported AMD and Intel CPU loaded at boot | changed | shipped | #4085, #4231, #4553 |
| Processor speed control | `amd_pstates`, `intel_pstates` | Read AMD P-states / Intel HWP; Power page chooses how fast the CPU runs; `/dev/misc/r5_pstate` | new | shipped | #95, #4447, #4499 |
| Out of memory | Kernel panics or the whole system stops when memory runs out | One program is closed (OOM killer), faults wait and retry instead of panicking; programs that cannot free memory are not closed | changed | shipped | #4944, #4951 |
| Faster start and idle | – | Faster startup, lower idle power, durable shutdown trace, MWAIT ordering, clocks in order across CPUs | changed | shipped | #4486, #4453, #4710 |
| Read-ahead | – | Read ahead on sequential file reads | new | shipped | #4891 |
| Kernel hardening (AMD64 review) | – | rwlock wake-up, FPU signal validation, safer returns to user space, interrupt affinity that really moves, kernel NT guard | fixed | shipped | #4450, #4454, #4911 |
| Kernel crash fixes (10 Nov batch) | Open Haiku tickets | Partial-lock crash, crash while a team closes, endless-loop program, large fragmented file, shared file after protect change, profiler timer, last pages before power loss, PCI on every segment | fixed | shipped | #4132–#4141, #4146 |
| Thread-local data | Lost when a library unloads | Kept; per-thread value from a library; `runtime_loader` no longer walks every area per TLS access | fixed | shipped | #4131, #4145, #4697, #4706 |
| UEFI variables | – | Drivers can read UEFI variables on every EFI machine | new | shipped | #4483 |

## Drivers and hardware

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| Touchpads and TrackPoint | `i2c_elan`, `i2c_hid`, `ps2_hid` | I2C touchpad with clicks and gestures, TrackPoint; touch screen stays powered (from RenkuOS in part) | changed | shipped | #4189, #4197, #4518 |
| Webcam | Old `usb_webcam` add-on | USB Video Class cameras with USB isochronous transfers on xHCI/EHCI/UHCI/OHCI | new | shipped | #4193, #4195, #4198 |
| SD card readers | SDHCI only | Realtek PCIe card readers (incl. RTS5228); a removed card disappears at once and works when put back | new | shipped | #4496, #4572, #4573 |
| Device Manager | `Devices` app (PCI/ACPI tree) | Device Manager: every device and its driver, like Windows | new | shipped | #4204 |
| Game controllers | Joysticks preference, USB HID | PlayStation (incl. DualSense triggers), Xbox, Switch Pro, 8BitDo over USB and Bluetooth; rumble, motion, button mapping | new | shipped | #4335, #4345, #4356, #4360, #4406 |
| Speaker amplifiers | none | CS35L41 amplifier driver, phase 1 bypass with a hard limit; phase 2 firmware path off by default | new | phase 1 shipped On Selected Hardware; phase 2 opt-in | #4472, #4482 |
| Power and battery | `power` server, PowerStatus | Power profiles and a Power page in Settings; battery in Deskbar | new | shipped | #4491, #4492, #4499 |
| Sleep and wake | none | Planned for every x86-64-v2 CPU | new | design only | #4493 |
| USB stability | Open tickets | Mouse/keyboard survive unplug of another device, disk unplug no stall, no log spam for non-faults, USB 2.0 ARM64 alignment | fixed (part from RenkuOS) | shipped | #4143, #4148, #4201, #4299 |
| input_server | Open tickets | Lock leak, races, touchpad divide-by-zero, mouse lifecycle | fixed | shipped | #4449 |
| QEMU virtio-blk | Partial | virtio-blk on AMD64 with matching guest devices | fixed | shipped | #12 |
| VirtualBox guest | none in Haiku tree | VirtualBox 7.2.22 Guest Additions (display follows the window, `vboxsf`), COM1 text clipboard, clean VM shutdown | new | shipped | #90, #91, #4135, #4767, #4805 |
| EFI warm restart | Hangs in OVMF | Warm restart no longer hangs | fixed | shipped | #4552 |

## GPU and graphics

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| R5 GPU kernel interface | `radeon_hd` mode setting only, no command submission | Vendor-neutral interface in `radeon_hd`: GFX9 ring and fence via PSP firmware, IBs, DMA, compute, interrupts, GART, per-program GPU address spaces | new | ring/kernel/IRQ/GART shipped On Selected Hardware; workload and compute opt-in | #4090, #4092, #4094, #4098, #4108, #4128 |
| Vulkan | Software only (Mesa from HaikuPorts) | RADV through the R5 DRM library on the GPU; Lavapipe without a GPU; R5's own Vulkan loader; Vulkan in a window, resize/move/close | new | shipped On Selected Hardware; Lavapipe elsewhere | #4102, #4170, #4171, #4173, #4178, #4233 |
| OpenGL | Mesa software rendering | Mesa 25 with libglvnd; OpenGL through Zink on RADV; faster start (release build) | changed | shipped | #97, #98, #4225, #4234 |
| GPU by default and recovery | – | GPU used by default on the release-supported GPU, recovers after a hang and after a GPU reset, stops cleanly before restart/power off | new | shipped On Selected Hardware | #4222, #4226, #4233, #4355, #4363, #4490 |
| GPU compositor | app_server draws into one frame buffer | Windows composed on the GPU with Vulkan; full-screen and direct windows; failure falls back to CPU; Vulkan windows without a copy | new | shipped (on by default since build 10064) | #4247, #4255, #4261, #4269, #4271 |
| Skia drawing | Painter (AGG) | Windows drawn with Skia on the GPU (R5's own Skia recipe); Painter stays for Safe mode | new | shipped | #4275, #4280, #4316, #4464 |
| Skia on the CPU | – | Without a GPU, windows draw with Skia raster; Lavapipe only composes; restart once, then Skia CPU, then Painter | new | shipped | #4939, #4963, #4981 |
| GPU memory limits | – | Video memory fallback limits; GPU programs keep running when VRAM is full; Skia waits for the GPU instead of running out of memory | new | shipped | #4305, #4307, #4309, #4324, #4917 |
| Graphics speed (M13) | – | Faster software desktop (about ten times), direct GPU-to-screen, resize keeps up, 2 MB GPU areas, zero-copy Zink and WSI, present modes | changed | shipped | #4330, #4332, #4338, #4339, #4364, #4477, #4481, #4694, #4696 |
| Display Core (HDMI, DP over USB-C) | none | AMD Display Core on R5's own display layer: HDMI and DisplayPort over USB-C | new | shipped On Selected Hardware; opt-in elsewhere | #4718, #4731 |
| Multi-monitor | One screen | One desktop over several screens; main screen holds the start; pointer and touch land right; wallpaper per screen or spanned | new | shipped On Selected Hardware | #4734, #4772, #4773, #4777 |
| Old Radeon registers on Ryzen | Disturb the display | Ignored on DCN parts; Barcelo keeps the firmware scanout | fixed | shipped | #4084, #4714 |
| VulkanTeapot | GLTeapot only | VulkanTeapot demo in the Demos menu | new | shipped | #4105, #4591 |
| vkQuake2 | none | Playable Vulkan demo in Applications | new | shipped | #4762, #4770 |
| SDL3 / sdl2-compat with Vulkan | SDL2 from HaikuPorts, no Vulkan | SDL3 3.4.22 and sdl2-compat 2.32.74 with Vulkan in an R5 window | new | shipped | #4795 |
| GPU Driver Kit | none | Plan for a kit that makes adding a GPU easy | new | design only | #4114 |
| Semi-transparent fills | Painter loses alpha (also in Haiku) | Alpha kept | fixed | shipped | #4287 |

## File systems and disks

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| exFAT | Read-only | Write support, crash-consistency, forced unmount, faster SD/USB | new | shipped | #4662, #4674, #4685 |
| NTFS | NTFS-3G 2021.8.22 | NTFS-3G 2026.11.30 (security fixes), no ghost links on directory removal, `..` keeps its parent | changed | shipped | #4816, #4826, #4858 |
| FAT | Open bugs | Volume labels keep their name, names starting with a dot, renamed file gone in every spelling | fixed | shipped | #4841, #4959 |
| USB sticks for the signed-in person | Root-owned | USB sticks writable for the signed-in person | changed | shipped | #4947 |
| File system crash fixes | Open tickets | Unmountable volume, delete during sync, BFS crash, dirty-list sync, BFS soft cap, packagefs fixes | fixed | shipped | #4142, #4144, #4706, #4696 |
| Fixes from an outside contributor | – | File system and network fixes from Janos, reviewed and tested | fixed | shipped | #4890 |
| Windows reads R5 disks | none | Read-only BeFS reader for Windows; browse and extract files | new | shipped (Windows tool) | #4083, #4177 |

## Network and wireless

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| IPv6 autoconfiguration | Basic IPv6, no SLAAC/DHCPv6 in net_server | SLAAC, DAD, DHCPv6, scoped default route, source selection, several routers, private addresses | new | shipped | #31, #35, #4909 |
| IPv6/DHCP hardening | – | RA hop limits checked, DHCPv6 answers validated, RA lifetime 0 not a router, DHCP keeps the domain line, checksum kept | fixed | shipped | #4375, #4382, #4425, #4869, #4870, #4881, #4922 |
| Link-local address without DHCP | – | A working address when there is no DHCP server | new | shipped | #4895 |
| mDNS / `.local` | none | `hostname.local` over IPv4 and IPv6 mDNS, multicast join, scoped results, missed `.local` not sent to DNS | new | shipped | #24, #33, #4385–#4391 |
| Wi-Fi standards | FreeBSD drivers, WPA/WPA2 | Wi-Fi 4/5/6 on MediaTek, WPA3 (SAE, PMF, OWE), standard and rate shown | new | shipped (Wi-Fi 5/6 on by default since #4766) | #4215, #4342, #4344, #4419, #4766 |
| Wi-Fi window and tray | Network preference, NetworkStatus | One Wi-Fi window, remembered networks, one password window, each network once in Deskbar | changed | shipped | #28, #4219, #4422 |
| Wi-Fi robustness | – | Short beacon, second adapter, broken frames, hung joins, no panic when driver stops | fixed | shipped | #4336, #4407, #4420, #4421 |
| Windows shared folders (SMB) | none | Open Windows shared folders from Tracker; network discovery | new | shipped | #4122, #4240 |
| AirPlay 1 | none | Send music to AirPlay 1 speakers; AirPlay receiver; Deskbar replicant | new | shipped (AirPlay 2 not implemented) | #26, #27, #4395 |
| AirPrint / IPP | Printers with drivers | AirPrint and IPP printing, printing without a driver | new | shipped | build 10001, #4735 |
| Network hardening | – | Kernel protocol input, DHCP parsing, TLS/proxy, HTTP response, cookie parsing, no crash through a network card | fixed | shipped | #4811–#4814, #4908 |
| HTTP timeout | Lost if set before socket | Kept | fixed | shipped | #4076 |
| VPN | none | VPN connections and services as add-ons | new | design only | #4239 |

## Bluetooth

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| Bluetooth service | `bluetooth_server`, HCI and L2CAP basics | Service runs from boot for the whole computer; Bluetooth program and Deskbar item | new | shipped | #4300, #4302, #4311 |
| Classic HID | none | Game controllers, mice and keyboards over Classic Bluetooth, Pair button | new | shipped | #4308 |
| Bluetooth LE input | none | LE mice and keyboards: pairing and input | new | shipped | #4314, #4320 |
| Audio (A2DP, AVRCP, HFP) | none | Headphones and speakers over A2DP with R5's own SBC, play/pause/volume, RFCOMM, HFP battery and buttons | new | shipped | #4317, #4319, #4331, #4333 |
| Headset microphone | none | Headset microphone as a sound input | new | opt-in ("off until tested") | #4334, #4340 |
| Stack robustness | Open bugs | Remote device cannot hang the kernel, server no crash on bad requests, pairing keys not readable, review fixes | fixed | shipped | #4286, #4288, #4291, #4297, #4322 |
| Dongles | – | ASUS USB-BT600 starts | fixed | shipped | #4408 |

## Audio, MIDI and media

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| USB audio | `usb_audio` (UAC 1) | USB Audio Class 2.0, channel layouts, small USB-C adapters, safe unplugging, no EHCI double lock / xHCI halt | new | shipped | #4070, #4072, #4129, #4206, #4208 |
| Latency | Fixed buffers | Normal, Low latency, Pro audio; saved per account | new | shipped | #4064, #4065 |
| Mixer | Linear resampling | Cubic Hermite resampling, hot-plug, packed 24-bit, mixer alive without a device | changed | shipped | #4062, #4063, #4075 |
| HDMI and surround | – | HDMI outputs named, headphone surround mix | new | shipped | #4074 |
| MIDI 2.0 | MIDI kit (MIDI 1.0) | MIDI 2.0 values, SysEx7, MIDI-CI Property Exchange, profiles, per-note controllers | new | shipped | #4064, #4066–#4068, #4110 |
| MIDI monitor | none | See what a MIDI keyboard or controller sends | new | shipped | #4203 |
| Media device switching | Open bugs | Sound keeps playing after unplug, device choice kept; media_server races, port checks, area leaks | fixed | shipped | #4211, #4451 |
| Media fixes | Open bugs | HDA widget lookup bound, UVC errors to syslog, MediaPlayer no divide by zero | fixed | shipped | #4392, #4393, #4417 |
| Analog output and routing | – | Analog default and mixer routing fixed | fixed | shipped | #4465, #4468 |

## app_server and look

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| R5 window frame | Haiku decorator | R5 decorator: thin frame, edge resizing, default; Classic stays | changed | shipped | #4241, #4243 |
| Round windows (R5 Modern) | Square only | Round corners with smooth edge line, soft shadow and soft tab | new | shipped | #4557, #4559, #4560, #4563 |
| Shadows, frosted glass, animations | none | Window shadows and frosted glass (Quiet/Balanced/Glassy), fade in/out, sliding workspaces | new | shipped (GPU) | #4259, #4260, #4273 |
| Themes and dark mode | Colour settings only | Theme Kit: R5 Modern controls, light/dark, accent, live switching, saved themes | new | shipped | #4564, #4569, #4580, #4587, #4658 |
| Text rendering | Haiku defaults | Light hinting, clean grayscale text, even spacing | changed | shipped | #4704, #4711 |
| Boot screen | Haiku logo | White boot screen, R5 logo and icons; picture stays until the first screen is drawn | changed | shipped | #4123, #4127, #4412 |
| Seamless boot picture | none | Display Core keeps the boot picture | new | opt-in | #4731 |
| Icons | Haiku icons | R5 icons (Haiku icons + thin outline), sharper button symbols, shared signal and battery symbols | new | shipped | #4051, #4292, #4779 |
| Font-scale fixes | Labels outside views at large fonts | Box and separator labels stay inside | fixed | shipped | #100 |
| app_server crashes | Open bugs | Wide bitmaps cannot overwrite memory, quit-while-closing crash, shutdown crash, font crash, double free | fixed | shipped | #4473, #4498, #4862, #4871, #4910 |
| UI scaling | Font size only | Windows-style UI scale was tried and reverted (it prevented boot); HiDPI planned | new | design only | #19, #20, #21 |

## Tracker

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| Grid and auto-arrange | Free placement, "Clean up" | Align to grid on; Arrange automatically on by default | changed | shipped | #4934, #4993 |
| Quick Preview | none | Press Space for a quick look at any file | new | shipped | #4921, #4934 |
| Thumbnails | none in Tracker | PDF first page (PDFium), Writan page preview as the icon | new | shipped | #4967, #4989 |
| Zip as folder | Expander only | Zip files open like a folder (Archive Kit) | new | shipped | #4971, #4985 |
| Folder sizes and batch rename | none | Folder sizes, rename many files, one question when a file exists | new | shipped | #4915 |
| Safe file operations | Move may delete after failed copy | Original kept after a failed copy | fixed | shipped | #4648, #4934 |
| Navigation | New window per folder | Open folders in the same window with the navigator | changed | shipped | #4112 |
| Desktop enhancements | – | Desktop icons, Arrange by, list drawing, translated well-known folders | new | shipped | #4, #6, #4041 |
| Stability | Open bugs | About 40 crash and race fixes (stale pose, unmount deadlock, hover crash, big folders faster, directory names in one call) | fixed | shipped | #2243, #4409, #4415, #4893, #4983, #4986 |

## Deskbar

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| Deskbar styles | One style | Default (R5) with pill, bar and glass, or Classic (Haiku); floating | changed | shipped | #4561, #4569 |
| Tray and controls | Basic tray | Mute, colours, clock follows formatting country, auto-hide, battery, controller battery | changed | shipped | #3, #4046, #4354 |
| Settings and lock items | – | Settings item opens Settings, Lock and Log out in the menu | new | shipped | #4632, #4651 |
| Leaf menu | Scroll arrows, Haiku folders | Yellow folders per account; scroll arrows removed | new | shipped | #50, #4040 |
| Deskbar fixes | Open bugs | No hang after closing an app, expander click, watcher races, renamed tray item stays, settings survive power loss | fixed | shipped | #4235, #4416, #4452, #4650 |
| Menu alignment | – | Every label lines up | fixed | shipped | #4660 |

## Settings

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| Settings window | Separate preference apps | One window: Home, category cards, list, search, lock; every page an add-on; changes apply at once | new | shipped | #4049, #4050, #4153, #4649 |
| Information | AboutSystem | System details page | new | shipped | #4154 |
| Display | Screen preference | Resolution with keep-picture, workspaces on one page, screen picture | changed | shipped | #4057, #4157 |
| Wallpaper | Backgrounds | Wallpaper page, a picture per screen or spanned | changed | shipped | #4050, #4777 |
| Desktop and Deskbar | Deskbar preferences | Page that messages Deskbar directly | new | shipped | #4052 |
| Notifications | Notifications preference | Page with screen-picture placement; new R5 notification look, Classic as choice | new | shipped | #4053, #4717 |
| Virtual memory | VirtualMemory preference | Page (writes the kernel file) | new | shipped | #4054, #4758 |
| Appearance and Fonts | Appearance preference | Page with Fonts, Colors, Look and feel, Antialiasing | new | shipped | #4060, #4061 |
| Theme | none | Theme cards, mode, accent, parts | new | shipped | #4564 |
| Wi-Fi | Network preference | Connect to wireless networks | new | shipped | #4215 |
| Network (Connections, Discovery) | Network preference | Set up network, find devices nearby, DNS saved, typing mistakes caught | new | shipped | #4240, #4916 |
| Bluetooth | Bluetooth preference | Page with switch, My devices, device panel, forget | new | shipped | #4296, #4321 |
| Game controllers | Joysticks | See and test controllers, map buttons | new | shipped | #4335, #4345 |
| Power | none | Power profiles | new | shipped | #4499 |
| Printers | Printers preference | Printers, status and ink, jobs, add a printer | new | shipped | #4737 |
| Users and Accounts | none | Manage accounts in Settings | new | shipped | #4595, #4738 |
| About R5 | AboutSystem app | About R5 page with What's new, Credits, License info; old About opens it | changed | shipped | #4723, #4730 |
| Administrator lock | none | Admin-only pages gray until the lock opens | new | shipped | #4054, #4373, #4379 |

## Multi-user and sign-in

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| User accounts | Single user, uid 0 | Administrator plus standard accounts; add, disable, delete | new | shipped | #40 |
| Sign in | `login` app not on the boot path | Native Sign in on the boot path, new look | new | shipped | #42, #49, #4185 |
| Administrator is not root | Everything runs as root | Administrator at uid 1001 from the image; locked root at uid 0 | changed | shipped | #47, #4780 |
| Private homes | Single home | Extra homes mode 0700; per-account settings | new | shipped | #45, #46 |
| Log out and Restart | none | Log out back to Sign in; leftover apps leave with the session | new | shipped | #43, #52, #4377 |
| Lock screen | none | Lock screen with the Sign in look | new | shipped | #73, #4191 |
| Machine settings locked | none | Machine preferences locked for standard accounts | new | shipped | #51, #54 |
| Guest and Shared | none | Guest account (wiped at log out), Shared folder for all | new | shipped | #4601, #4605 |
| Fast user switching | none | Switch between signed-in people; apps stay open | new | shipped | #4613, #4663 |
| First sign-in and session safety | – | Password before the first desktop, Try R5 keeps sign-ins in memory, slow start no longer ends a session, programs start in your home | new | shipped | #4602, #4603, #4952, #4982 |
| Login hardening | – | Session file only from the system, initgroups failure stops, session log not world-readable | fixed | shipped | #4368–#4372, #4383 |

## Apps

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| Writan word processor | none | Own word processor: ODT, DOCX, RTF, PDF; tables, pictures, styles, track changes, spell check, equations | new | shipped | #4804, #4809–#4863, #4899, #4937 |
| Aomi browser | WebPositive | Aomi on Servo (BServoView); WebPositive stays default | new | experimental | #4661, #4671, #4684, #4707 |
| CPU Info | none | CPU Info app | new | shipped | #4447 |
| Save as PDF | none | Save as PDF printer, embeds the screen font | new | shipped | #4736, #4774 |
| Printing per account | Shared printers | Every account prints, its own default printer | changed | shipped | #4735 |
| Welcome page and R5Book | User Guide | R5Book on disk, linked from the welcome page | new | shipped | #4315 |
| Archives | Expander | libarchive for tar, 7z, rar, cab; Archives page | new | shipped | #4985 |
| App fixes | Open bugs | Terminal, CharacterMap, ShowImage, MediaPlayer, Expander, WebPositive, TextSearch, Mail fixes | fixed | shipped | #4077–#4081, #4227, #4228 |
| Fewer display-server waits | – | Less waiting when scrolling and typing | fixed | shipped | #4943 |
| Quick Tour and User Guide | On the desktop | Removed from the desktop | removed | shipped | #4289 |
| Users & Accounts program | – | Old separate program removed (now in Settings) | removed | shipped | #4738 |
| Aomi on WebKit | – | WebKit engine removed from Aomi; Servo only | removed | shipped | #4684 |
| Neverball demo | none | Plan for Neverball as R5 demo game | new | design only | #4361 |

## R5 libraries and kits

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| `libr5icons.so` | none | Icon calls, predefined icons, lock button | new | shipped | #4051 |
| `libr5ui.so` / Appearance Kit | none | Screen picture, BCard, glass | new | shipped | #4124, #4441 |
| Theme Kit | none | `set_theme()` and themes | new | shipped | #4564 |
| `libr5admin.so` / Admin Kit | none | Admin requests, BAdminRequest prompt | new | shipped | #4784 |
| `libr5wifi.so` / Wi-Fi Kit | none | Wi-Fi Kit | new | shipped | #4215, #4480 |
| `libr5bt.so` / Bluetooth Kit | none | Bluetooth Kit | new | shipped | #4302 |
| Game Kit (controllers) | Joystick class | Game controller library | new | shipped | #4335 |
| Security Kit | none | `libr5security.so` with Monocypher 4.0.2 | new | shipped | #4590 |
| Spelling Kit | none | Spell check and hyphenation for every program | new | shipped | #4850 |
| Archive Kit | none | libarchive | new | shipped | #4985 |
| Servo view | none | `BServoView`, `libr5servo.so` | new | experimental | #4673 |
| R5 DRM library | none | Vulkan/OpenGL front end, MIT | new | shipped | #4108 |

## Security

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| Administrator prompt (UAC) | none | R5 asks before a program changes the computer | new | shipped | #4784, #4792 |
| `sudo` | none in Haiku tree | R5 `sudo`; admin-only packages and Installer; Safe mode password reset | new | shipped | #4780, #4798 |
| Encrypted key store | Plaintext keyrings | Per-account master key, XChaCha20-Poly1305, Login handoff | changed | shipped | #4592 |
| Real administrator checks | – | Only a real administrator changes accounts, settings, Bluetooth | fixed | shipped | #4325 |
| Settings files | Truncated on write | Replaced, not erased; damaged file no crash | fixed | shipped | #4232, #4366, #4367, #4384 |

## Installer and updates

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| Updates | Haiku repositories | Updates from R5's own server on GitHub | changed | shipped | #4574 |
| Boot menu name | Haiku | Full R5 name | changed | shipped | #4574 |
| Haiku system repository | In the image | Removed so updates cannot swap R5 for Haiku | removed | shipped | #4570 |
| Installer redesign | Installer | New installer design | changed | design only | #4990 |

## Build and tools

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| `distro/` native source | – | All R5 changes in `distro/`, Haiku sources copied | changed | shipped | #4086, #4087 |
| Locked shared-tree builds | – | One lock, tree owner check, no mixing | new | shipped | #4281, #4283, #4313, #4979 |
| Incremental builds | – | Only rebuild what changed; deleted file no full build | changed | shipped | #4966, #4980 |
| Parallel jam | – | Every core | new | shipped | #4290 |
| Packages as releases | – | R5 packages as release downloads | new | shipped | #4691 |
| Stick tools | – | One stick writer, log reader, boot-next | new | shipped | #4136, #4137, #4555 |
| Translations | Haiku catalogs | R5 catalogs, Weblate | new | shipped | #4600, #4653 |
| PR checks | – | Licence lines, snippets, line endings | new | shipped | #4823 |
| GPU checks | – | Symbol check, DRM test | new | shipped | #4159, #4258 |
| `uname -o` | Haiku | R5 (own coreutils build); `uname -s` stays Haiku | changed | experimental | #5453 |

## Docs

| Feature | Haiku | R5 | Kind | State | PRs |
|---|---|---|---|---|---|
| R5Book | Be Book | Developer guide in Be Book style | new | shipped | #4315 |
| Contracts | – | GPU, graphics, multi-user, LibR5, icons docs | new | shipped | docs/ |
| What's new | – | What's new pages per build (10001–10096) | new | shipped | distro/WHATSNEW |
