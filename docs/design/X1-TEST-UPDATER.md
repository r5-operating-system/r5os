<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# X1 Carbon: test builds without USB sticks

Plan, 8 Dec 2026; steps 1 to 3 are on `main` and in every whole build since 8 Dec 2026, but the whole round trip has not yet passed in one run ("Built", at the end; the QEMU test is "QEMU test of the round trip"). The X1 Carbon has started R5 from a stick (11 Dec 2026); the updater has not run on it. Every fact carries a file of `origin/main` at `c1e3aef83b`. "Not found" means a search of that tree found nothing. The owner's choices of 8 Dec 2026 are at the end ("Owner's answers") and are worked into every section.

## Goal

A new test build reaches the Lenovo X1 Carbon Gen 8, the X1 restarts into it, and its logs come back into `generated/boot-x1-<n>/` on the development machine (Windows with WSL, where the R5 build runs). No USB stick in the normal cycle.

The owner wants this to grow into **the R5 updater** (8 Dec 2026). So the X1 does not get a test tool. It gets the first version of the **R5 update service**, set to a test channel that our development machine serves:

| | Test (X1) | Product (later, `docs/design/INSTALL-UPDATE.md`) |
|---|---|---|
| Who fetches | The update service on the X1, over HTTPS | The same service |
| From where | A test channel on our development machine | R5's package repository on GitHub Pages |
| What | One signed list of R5's own packages for one build | The same kind of list, per release |
| When | Every 30 seconds while the test channel is on | Once a day, in the background (on by default) |
| Install | At once, then restart | After a click on "Install and restart" |
| Back to the previous state | By itself, with the boot counter | The same, plus "Go back to before <date>…" |
| Logs | Sent to our machine after each start | Nothing is sent |

Only the channel address, the timing and the log upload differ. Everything else is written once and used by both.

## Decided before (6 Nov 2026)

- The X1's internal disk may be entirely R5: a fixed R5 install.
- Only the changed packages travel, never a whole image.
- Haiku's older package states are the rollback.
- PXE is out: Haiku's PXE loader is BIOS-only, and the X1 boots UEFI.

Replaced on 8 Dec 2026: the push over SSH. The X1 now fetches the build itself (see "Owner's answers").

## What exists and what is missing

| Piece | Exists in R5 today | Missing |
|---|---|---|
| Installer that erases a whole disk (GPT, EFI, BFS) and writes `EFI/BOOT/BOOTX64.EFI` | `WorkerThread::_PrepareWholeDisk()`, `_WriteFallbackLoader()` (`distro/rest/src/apps/installer/WorkerThread.cpp:1577`); QEMU-tested, not on hardware | A first run on real hardware (the X1 on Friday) |
| Wi-Fi driver for the AX201 | `iaxwifi200` (OpenBSD `iwx`) lists `0x02f0`, `0xa0f0`, `0x34f0`, `0x06f0`, `0x43f0`, `0x3df0`, `0x4df0` (`haiku/src/add-ons/kernel/drivers/network/wlan/iaxwifi200/dev/pci/if_iwx.c:11052`); in the regular image (`haiku/build/jam/images/definitions/regular:323`); firmware from `intel_wifi_firmwares` (`haiku/build/jam/repositories/HaikuPorts/x86_64:38`) | Never run on R5 hardware. Which PCI ID the X1 has is known only after `listdev` |
| USB ethernet as a spare | `asix88xxx` (AX88179 through FreeBSD `axge`, `.../ether/asix88xxx/dev/usb/net/if_axge.c:75`), `usb_ecm` (RTL8153 in its CDC-ECM configuration, `.../ether/usb_ecm/ECMDevice.cpp:391`), `usb_ncm`, `usb_rndis` | Not tested on R5 hardware; not the chosen path (Wi-Fi is) |
| HTTPS download | Haiku's package kit fetches with `BUrlRequest` and OpenSSL (`haiku/src/kits/package/FetchFileJob.cpp:105`); OpenSSL 3.5.9 in the image (`docs/changelog/2026-W49.md:661`) | — |
| Signature check of the package list | OpenSSL 3 (Ed25519) in the image | No R5 or Haiku call found that checks a signed file. New, in an R5 library (MIT), after a search of `docs/LIBR5.md` and the kits |
| Package transaction with old states | package_daemon moves the replaced packages into `administrative/state_<date>` (`haiku/src/servers/package/CommitTransactionHandler.cpp:453`); package_daemon accepts a new file with the same file name when the same transaction deactivates the old one (`:372-384`), but packagefs then refuses it ("Name in use", QEMU 8 Dec 2026), so a new file always gets a name of its own; client API `BActivationTransaction` (`haiku/headers/private/package/ActivationTransaction.h:48`) and `BDaemonClient` | The update service that commits it. `pkgman` goes through the solver and does not install "same version, new build" |
| A root service that acts on behalf of a sender | `r5_admin_send()` and the admin port, where the kernel names the sender (`docs/LIBR5.md`, "Admin requests"; `distro/admin`) | The update service itself (a launch_daemon service, uid 0) |
| Boot into an older state | "R5 Operating System, previous state…" under Advanced options (`distro/kernel/src/system/boot/loader/menu.cpp:948`, `:1733`); the loader reads `state_*` folders (`haiku/src/system/boot/loader/package_support.cpp:246`) | Choosing a state without a person: no boot counter found in the loader or the kernel |
| Kernel update | The kernel and boot modules are inside `haiku.hpkg`, so they follow the package states | — |
| EFI loader update | The installer copies `/boot/system/haiku_loader.efi` to the EFI partition; firmware boot entries through `r5_efi_add_boot_entry()` (root only, CHANGELOG 8 Dec 2026, M1) | Nothing copies the loader again after a package update |
| Logs of a failed start | `/var/log/syslog` on disk; Haiku's "previous session" syslog after a warm restart (`distro/kernel/src/system/kernel/debug/debug.cpp:1434`, `/var/log/previous_syslog`); loader menu "Display syslog from previous session" (`menu.cpp:1577`) | Nothing for a cold restart after a hard hang before syslog_daemon writes. No serial port on the X1 |
| Log list | `WANTED` in `scripts/read-stick-logs.py:31` | X1 entries (`intel_extreme` and Wi-Fi settings); one shared list for the stick reader and the update service |
| Build output under the lock | `scripts/build-locked.sh`, `scripts/build-lock.sh` | Copying the packages out of the shared tree while the lock is held |

## 1. Network path

**Chosen: Wi-Fi (AX201), no adapter to buy.** R5 has the driver on paper (table above); it has never run on R5 hardware. Friday's first check on the live stick is whether it joins.

What follows from that choice:

- A Wi-Fi change can cut off the delivery path. That is what the recovery partition is for (below).
- The Wi-Fi password is stored in R5's key store, which is still plain text (`docs/VPN-KIT.md`). That is the same as any Wi-Fi password today.
- If the AX201 does not join on Friday, the plan needs a cable. The adapter to buy then: a USB-C gigabit adapter with an **ASIX AX88179 / AX88179A** (USB ID `0b95:1790`, native driver). Second best: **RTL8153** (`0bda:8153`), only when the seller states CDC-ECM. Avoid RTL8156: no driver found.

**When the network driver itself is under test:** the **recovery partition** (owner, 8 Dec 2026). It began here as a 20 GB rescue volume for the X1; the owner then made it a 14 GB recovery partition that the installer makes on every computer (6 GB since 10 Dec 2026) (`docs/design/INSTALLER.md`, section 16). That partition holds a known-good R5 build that the test channel never changes. When the main volume has no network, start "R5 Operating System, recovery…" under Advanced options. Its update service fetches the next build from the test channel and writes it to the main volume as a mounted disk ("offline": copy the packages, write `activated-packages` and the old state folder the way package_daemon would, with no package_daemon running on that volume). Whether recovery itself is ever updated is still open (`INSTALLER.md`, section 16). A broken loader is the one case left for the USB stick.

## 2. Transport and trust

**Chosen: the X1 fetches over HTTPS; nothing on the X1 listens** (owner, 8 Dec 2026).

- **Channel address.** One settings file on the X1, `/boot/system/settings/r5-update/channel`, holds the channel URL, the pinned certificate of our server and the public key that signs the list. No file: the service uses the product channel (later), and today does nothing. The Software update page (Settings, About R5, 13 Dec 2026) shows the channel; only an administrator switches it on or off (`channel` ↔ `channel.off`, `r5_update_set_channel()`).
- **How the X1 finds our machine.** The channel URL names our machine. A `.local` name of the Windows machine or its address both work, because the X1 resolves names, not WSL. The server runs on Windows (below), so WSL's NAT network does not matter. Chosen (owner, 11 Dec 2026): the `.local` name (`<computer name>.local`, `x1-channel.py`'s default since then), so a new address from the router changes nothing on the X1. R5 resolves `.local` names through mDNS in `getaddrinfo()` (`distro/rest/src/system/libnetwork/netresolv/net/getaddrinfo.c`), which `BUrlRequest` uses; Windows answers mDNS on the private and the public profile. Not yet tried from the X1. If it does not resolve: `serve --host <address>` and copy the channel file again. The certificate is pinned whole, so its name never has to match.
- **Trust.** Two separate checks, so neither alone is enough:
  1. TLS to our server with a pinned self-signed certificate (no public CA for a LAN machine).
  2. The package list is signed with an Ed25519 key that stays on our machine (`%USERPROFILE%\.r5-x1\`, never in git). The X1 has only the public key. Every package is checked against its sha256 in the signed list before it is used.
  The product uses the same two checks: HTTPS to GitHub Pages, and R5's release key, kept offline.
- **No SSH needed.** The SSH service can stay off on the X1. See "Found on the way" for SSH on every image today.
- **Accounts.** The update service runs as uid 0 under launch_daemon. Nobody logs in from outside. The Software update page and a "check now" command talk to it through `r5_admin_send()`; the kernel names the sender, and only an administrator's request changes anything (`docs/LIBR5.md`). The deploy account of the first round of questions is not needed any more.

## 3. What travels and how it is applied

**The list** (`channel.json` plus `channel.sig`): build number, a build id (unique per test build, because test builds share a version string), and for each R5 package its file name, size and sha256, plus whether the EFI loader changed. For the product the same list also names the What's new lines of the release (`docs/design/INSTALL-UPDATE.md`, "Shown per change"). The Haiku repository files (`repo`, `repo.info`) can be published next to it later; the service installs the set in the list, with the packages it requires (28 Dec 2026, `docs/LIBR5.md`), and does not ask the solver, because every change in an update is installed together (`INSTALL-UPDATE.md`, "Choosing changes") and test builds keep the same version (`haiku-r1~beta6_r5_2026.1_dev-1`).

**On the X1, every 30 seconds while the test channel is on:**

1. Fetch the list. Same build id as the active one: nothing to do.
2. Check the signature. Compare each sha256 with the active packages; download only the ones that differ into `/boot/system/packages/administrative/r5-update/` (root only), and check each hash.
3. Commit one `BActivationTransaction`: activate the new files, deactivate the active packages with the same package name. Each new file gets a file name of its own: the list's, or `<name>-<build id>.hpkg` when the list's is the installed one. package_daemon moves the old ones into `state_<date>` (Haiku's own code). Any error: stop, log it, restart nothing.
4. **Kernel and drivers** are inside `haiku.hpkg`, so they follow the transaction and the old state.
5. **EFI loader**, only when it changed: copy `/boot/system/haiku_loader.efi` to the EFI partition, keep the old one as `EFI/BOOT/BOOTX64_prev.EFI`, and (once) add a firmware boot entry "R5 Operating System, previous loader" with `r5_efi_add_boot_entry()`. A broken loader is then one F12 press away from the old one. Package states cannot fix a broken loader, because the loader is what reads them.
6. Arm the boot counter (below) and restart.

**How many earlier states are kept** (owner, 8 Dec 2026): 3 on a normal computer, 10 in the test channel, so a fault can be searched further back on the X1. Facts behind it: package_daemon already keeps a state as a difference, only the packages that transaction replaced (`haiku/src/servers/package/CommitTransactionHandler.cpp:418-471`), usually `haiku.hpkg` of about 47 MB; the loader builds an old state by looking from that state's folder through the newer ones (`haiku/src/system/boot/loader/package_support.cpp`). So only the oldest states may be removed; removing one in the middle breaks the older ones. Haiku never removes states; the update service removes the oldest after each confirmed start. The recovery partition is separate and not counted.

**Boot counter** (chosen for the first round, owner, 8 Dec 2026). It serves the product's "Install and restart" too.

- Before the restart, the service writes an EFI variable under R5's own vendor GUID: "trying state <new>, 1 try left, fall back to <old>".
- The loader reads it at every start. Tries left: count one down (the loader can write EFI variables through the firmware; it cannot write BFS or FAT), start the new state. No tries left: start the old state by itself and note "fell back" in the variable.
- After a good start the service clears the variable ("start confirmed"). A good start means: Sign in is on screen, in the test channel too (owner, 8 Dec 2026: a start with our server off is not a failed start). The logs are sent after that, and tried again until they arrive.
- A hard hang still needs a person: hold the power button and switch on again. The loader then falls back without a choice in the menu. The X1 cannot be switched off from a distance.
- The by-hand path stays: "R5 Operating System, previous state…".

This is loader code on the path that every start takes. It gets the same care as the GFX9 contracts: written down in a doc of its own, tested in QEMU with a forced failure (OVMF has EFI variables), then once on the X1.

## 4. Collecting results

**Chosen: the X1 sends its logs to our machine** (owner, 8 Dec 2026). Only in the test channel; the product sends nothing without the person's consent.

- After a confirmed start, and also after a fall-back start, the service collects the files of `read-stick-logs.py`'s `WANTED` list (made into one shared list), the X1 entries (`intel_extreme` and the Wi-Fi driver settings), and the output of `listdev`, `ifconfig`, `uname -a` and `sysinfo`. It notes which state started and whether the loader fell back.
- It sends one archive per start with an HTTPS `POST` to the channel server, signed with a key of the X1 itself (made on Friday; our server knows only its public key). The server refuses anything else and anything above a size limit.
- Our side puts it in `generated/boot-x1-<n>/`, the same numbering as `boot-5625u-<n>`.

**A hang before the network is up:**

1. Hold the power button and switch on: the boot counter starts the old state, which sends the logs of the failed start too (the syslog on disk holds what syslog_daemon wrote before the hang). That only works when the old state has a network; otherwise recovery.
2. When the X1 still reacts to the keyboard (kernel debugger visible): restart warm from the debugger, so the loader can keep the lost part (`/var/log/previous_syslog`). A photo of the debugger screen goes into the folder.
3. Before userland: start with on-screen debug output (Advanced options, debug options) and take a photo. With no serial port, that is the only way for the earliest crashes.

Not found: a syslog that survives a cold restart. How often syslog_daemon writes to disk is to check before it is relied on.

## 5. Our side: the channel server

One program, Windows Python like the stick scripts, standard library only (`http.server`, `ssl`):

```
py scripts\x1-channel.py publish     # take the last build into a new channel version
py scripts\x1-channel.py serve       # serve the channel, receive the logs
py scripts\x1-channel.py pause       # the X1 keeps its build
py scripts\x1-channel.py offer ID    # offer an earlier published build again
py scripts\x1-channel.py plant IMG   # QEMU only: the channel and a log key in an image copy
```

- **offer** (11 Dec 2026): makes an earlier published build the current one again. The X1 installs it as a new build when its packages differ from what runs. For a forced failed start in QEMU, and for finding the build that broke something. The product channel never goes back (`UpdateService::_Check()`); the test channel does not check the build number.

- **plant** (QEMU only, 11 Dec 2026): writes the test channel file and a log key into a QEMU test's own copy of the raw image with `bfs_shell` in WSL (the way `scripts/r5_try_image.py` plants its marker), mode 644 and 600, owner 0, and trusts that key. The key is one for every QEMU guest (`%USERPROFILE%\.r5-x1\qemu-log-key.pem`), so a QEMU round trip needs no typing in the guest. The URL names this machine by its address, because QEMU usernet has no mDNS. It refuses the shared `r5-os.image`.

- **publish:** in WSL, under the build lock (`scripts/build-lock.sh`), copies the built packages out of the shared tree into its own folder (`~/r5os/x1-channel/<build id>/`), then releases the lock. The shared tree's output is overwritten by the next build of any session; the stick is written under one held lock for the same reason. Then it writes and signs `channel.json`. A package's name is the part of the file name before the first `-` (Haiku package names hold none): the jam build leaves most packages without a version (`haiku.hpkg`, `archive_formats.hpkg`). Two files for one package name, or one file name in two folders, stop `publish`.
- **Recipe packages** (`mesa`, `r5servo`, `wpa_supplicant`, …) are not in the channel by default: the jam build does not make them, they change only when their recipe changes, and the X1 has them from its image. When a recipe changed, give its folder too: `publish --packages <jam folder> --packages <recipe folder>` (WSL paths; the first `--packages` replaces the default, so name the jam folder again). The X1 updates only packages it already has, matched by name.
- **serve:** HTTPS on one port of the Windows machine, answering only `GET /channel.json`, `GET /channel.sig`, `GET /packages/<file>` and the signed `POST /logs`. Windows asks once to allow it in the firewall (private network only). It prints each step the X1 reports: fetched, applied, restarting, started (new or fell back), logs saved in `generated/boot-x1-<n>/`.
- The build stays the lead's own step (`scripts/build-locked.sh`). The channel server never jams.

Reuse: `scripts/build-lock.sh`, the `WANTED` list and the numbering of `scripts/read-stick-logs.py`. New on our side: `scripts/x1-channel.py` only. New on the R5 side: the update service, the signature check in an R5 library, the boot counter in the loader. Those three are the R5 updater's core; the Software update page later only adds the screens.

### Suggested order of the work (each one PR, QEMU first)

1. The update service with the test channel: fetch, check, transaction, restart, log upload. `x1-channel.py`. QEMU against a channel on the host.
2. The boot counter in the loader, with its own contract doc. QEMU with OVMF and a forced failed start.
3. The EFI loader copy and the "previous loader" entry. QEMU with OVMF.
4. The offline mode for the recovery partition. QEMU with two volumes.
5. Friday's setup (below), then the first real round trip on the X1.

Step 5 can start with steps 1 to 3 only; until step 4 lands, a network failure on the main volume means the stick.

## 6. Friday, first-time setup

**Before erasing Windows** (owner, 8 Dec 2026: BIOS first):

1. Start Windows once. Update the BIOS and the Thunderbolt firmware with Lenovo's own updater.
2. Write down the hardware IDs of the display adapter, the Wi-Fi card, audio and the NVMe disk from Device Manager. That is part of step I0 (`docs/GPU-ARCHITECTURE.md`, Intel).
3. Nothing to back up on a new test laptop. The Windows licence is stored in the firmware, so a later Windows install activates by itself. A Linux reference trace (`docs/HARDWARE-BRINGUP.md`) is taken from a Linux live stick, so erasing Windows does not block it.

**BIOS (F1 at the Lenovo logo):**

- Security → Secure Boot → Off.
- Thunderbolt BIOS Assist Mode → Disabled. With it on, the Thunderbolt USB-C ports do not see the stick (#5274, CHANGELOG 11 Dec 2026).
- Boot order: leave it; use F12 for a one-time start from the stick.
- Leave Kernel DMA Protection on at first. If a USB device is not seen at all, turn it off as a test and write down the result.

**Install (the stick of 11 Dec 2026 already showed the desktop and Wi-Fi on the second try):**

1. Write one stick from the current `main` with `scripts/write-stick.py` (the normal anyboot ISO).
2. F12, start the stick, Try R5. Check that the internal NVMe disk shows in DriveSetup and that Wi-Fi joins the home network and gets an address.
3. Installer, "Erase this disk". **This erases the whole internal disk**: Windows, Lenovo's recovery partition and every file on it. The installer then makes R5 plus its 6 GB recovery partition (`INSTALLER.md`, section 16; recovery holds the installed build; in the test channel the update service copies a build there only on `sudo r5update recovery`, step 4 of 13 Dec 2026). Installing next to Windows is not finished (the partition shrink is open), so it is not the path here. Windows' licence stays in the firmware.
4. Start from the internal disk, sign in, set the administrator password, join Wi-Fi.

**Turn on the test channel (main volume):**

1. On our machine: `py scripts\x1-channel.py serve --host <computer name>.local` once (the keys of 8 Dec 2026 stay; this rewrites the channel file with the `.local` name) and leave it running.
2. Copy `%USERPROFILE%\.r5-x1\channel` to a small FAT USB drive (not a boot stick). On the X1, in Terminal: `sudo cp /<drive>/channel /boot/system/settings/r5-update/channel` and `sudo chmod 644 /boot/system/settings/r5-update/channel`. This replaces the product channel file the image brings (`distro/update/product-channel.json`).
3. Within 30 seconds after the next Sign in the X1 sends its logs; the server refuses them once and prints `py scripts\x1-channel.py trust <key>`. Run that line; the logs arrive at the next interval in `generated/boot-x1-<n>/`. `r5update status` on the X1 shows the same key.
4. Check that nothing listens on the X1: from Windows, `Test-NetConnection <x1> -Port 22` fails, and Discovery shows SSH off.

**First round trip:** publish the same build (the X1 must report "nothing to do"), then one real change: fetched, applied, restarted, logs in `generated/boot-x1-1/`. Then one forced failed start (a test build that stops before Sign in): the loader must fall back by itself, and the fall-back start must send the logs.

## QEMU test of the round trip (11 Dec 2026)

The lead's test before step 5. One run covers steps 1 to 3: publish, fetch, install, the loader copy, the boot counter, restart, confirm, logs, then a forced failed start. It needs two whole builds, A and B; B is the next whole build of any round. QEMU starts an installed disk through OVMF, made from A's raw image the way `scripts/qemu-stability-tests.py` does with `STAB_GPT` (that harness plants the Try R5 marker, which turns updates off, so it is not used itself). `scripts/run-qemu-r5.sh` is not used: it stops every QEMU.

**Build A** (this change, whole build), at once after it, in WSL:

```
mkdir -p ~/x1-qemu && cp ~/r5os/haiku/generated.x86_64/r5-os.image ~/x1-qemu/a.img
cp ~/r5os/haiku/generated.x86_64/objects/haiku/x86_64/release/system/boot/efi/haiku_loader.efi ~/x1-qemu/a-loader.efi
cp /usr/share/OVMF/OVMF_VARS_4M.fd ~/x1-qemu/vars.fd
```

On Windows, from the worktree, while the tree still holds A:

```
py scripts\x1-channel.py publish
py scripts\x1-channel.py plant /home/nickr/x1-qemu/a.img
py scripts\x1-channel.py serve
```

`serve` stays open in its own terminal. In WSL, from the worktree's `scripts` folder, the installed disk and the start:

```
python3 -c "import importlib.util as u; s=u.spec_from_file_location('st','qemu-stability-tests.py'); m=u.module_from_spec(s); s.loader.exec_module(m); m.make_gpt_disk('$HOME/x1-qemu/a.img','$HOME/x1-qemu/a-loader.efi','$HOME/x1-qemu/gpt.img')"
qemu-system-x86_64 -name R5-x1-update -machine q35,accel=kvm -cpu host -m 4096 -smp 4 -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd -drive if=pflash,format=raw,file=$HOME/x1-qemu/vars.fd -drive file=$HOME/x1-qemu/gpt.img,format=raw,if=ide,index=0,media=disk -vga std -usb -device usb-tablet -netdev user,id=n0 -device virtio-net-pci,netdev=n0 -monitor unix:$HOME/x1-qemu/mon.sock,server,nowait
```

| Step | Do | Look for (syslog lines arrive in `generated/boot-x1-<n>/syslog`) |
|---|---|---|
| 1. Same build | Language screen, Sign in, first password for `user` | `serve`: "fetched the list of <A>", then "started (build none, same start); logs in generated/boot-x1-<n>". Syslog: "start reached Sign in: same, package state newest, boot counter none", "logs sent (same start)", "build <A>: nothing to do" (A now counts as the build that runs) |
| 2. New build | Build B (any later whole build). `py scripts\x1-channel.py publish` | `serve`: "downloads …hpkg" per changed package. Syslog: "installed build <B>: n package(s), old state state_…" (no "transaction-… not removed" line), then "EFI loader replaced on …, the old one kept" after "firmware entry … previous loader" when B's `haiku_loader.efi` differs from A's (to make sure it does, append one zero byte to `~/x1-qemu/a-loader.efi` before `make_gpt_disk()`, as the lead did on 11 Dec 2026), otherwise no loader line at all (the loader on the EFI partition is compared read-only at every install; "the EFI partition cannot be mounted" is a fault), "boot counter armed, fall back to state_…", "restarting". During the restart at most one "not started, the system is shutting down; waiting", no "cannot start" lines. After the restart: "R5BootTry: trying the newest state, 0 start(s) left", "ready (build id <A>, installed last <B>, waiting for Sign in)", "start reached Sign in: new, package state newest", "new start confirmed", "boot counter after the confirmation: none", "logs sent (new start)"; `serve` "started (build <B>, new start)" |
| 3. Leftovers | Terminal in the guest: `ls /boot/system/packages/administrative`, `r5update status`, `sudo r5update counter` | One new `state_<date>`, no `transaction-*` folder, no `r5-update` downloads left; status "running: … (<B>)", "installed: … (<B>)", "this start: new, … confirmed"; counter "No boot counter" |
| 4. Failed start | `py scripts\x1-channel.py offer <A's build id>` (the id `publish` printed in step 1): the guest installs A's packages as a new build and restarts. As soon as the boot screen shows, before Sign in: `echo system_reset \| socat - UNIX-CONNECT:$HOME/x1-qemu/mon.sock` (only one) | Syslog of the start after the reset: "R5BootTry: falling back to \"state_…\"" (the state that holds B), "start reached Sign in: fallback, … 2 failed start(s)" (the trial and this start), "fallback start confirmed", "boot counter after the confirmation: fell back to state_…, 0 failed start(s)"; `serve` "started (build <B>, fallback start)"; `r5update status` "running: … (<B>)", "installed: … (<A>), not running". A is not installed again (no "downloaded" lines while the channel offers A). The upload of this start has `syslog`, and `serve` prints no "not collected" line. Every later start logs "R5BootTry: falling back" again, with 1 failed start before its confirmation and 0 after: the old state keeps starting until a newer build is installed (`docs/BOOT-TRY.md`, "Confirm") |
| 5. Server off | Stop `serve`, restart the guest, start `serve` again after Sign in | "logs not sent, trying again", then the logs arrive at the next interval; the start was confirmed before that |

Fails to watch for: "The channel file is not owned by the system" (plant), "logs not sent" with a 403 (the planted key is not trusted: run `plant` again), "EFI loader not updated" (the GPT disk has no or a broken EFI system partition; `make_gpt_disk()` before 11 Dec 2026 made a FAT that claimed the whole disk, which Haiku's FAT refuses with "sectors past end of vol"), "no boot counter on this computer" (the start was not through OVMF). When the run is done: delete `~/x1-qemu` and keep only `generated/boot-x1-<n>/`.

## QEMU test of step 4 and the Software update page (13 Dec 2026)

Not run yet. The lead's test after the round trip above, on the same `~/x1-qemu` set-up, with one more partition: a recovery partition made from a second copy of A.

In WSL, after build A (before `make_gpt_disk()`):

```
cp ~/x1-qemu/a.img ~/x1-qemu/rec.img
```

On Windows: `py scripts\x1-channel.py plant /home/nickr/x1-qemu/a.img` (as before) and `py scripts\x1-channel.py plant-recovery /home/nickr/x1-qemu/rec.img`. Then in WSL the disk with three partitions (the same line as above, with `recovery=`):

```
python3 -c "import importlib.util as u; s=u.spec_from_file_location('st','qemu-stability-tests.py'); m=u.module_from_spec(s); s.loader.exec_module(m); m.make_gpt_disk('$HOME/x1-qemu/a.img','$HOME/x1-qemu/a-loader.efi','$HOME/x1-qemu/gpt.img',recovery='$HOME/x1-qemu/rec.img')"
```

and the same QEMU line. Then:

| Step | Do | Look for |
|---|---|---|
| R1. The page | Sign in, set the first password. Settings, About R5 | Five rows under About R5 with Software update last, its SoftwareUpdater icon without a wrench and a lock badge; search "update" finds it. The page is gray. Installed "R5 … • Build …", Channel "Test channel, https://…" with "Test channel" ticked, Last check moves every 30 s. Nothing scrolls at 1030 by 610 except the two lists |
| R2. Lock | Open the lock | "Check now" and "Test channel" turn on; "Install and restart" stays off (test channel); "Go back…" stays off until a state is chosen |
| R3. Install | Build B, `publish` | Available shows "Build …: n changed packages, … MB" with each package and size while it downloads, then the computer restarts (test channel, as before) |
| R4. Recovery | After the restart, Terminal: `sudo r5update recovery`, then `r5update status` after a minute | Syslog "copying build <B> to the recovery partition", "recovery: build <B>, n package(s) copied"; status "recovery: build <B>, n package(s) copied". `ls /` shows no `/r5-update-recovery` afterwards. A second `sudo r5update recovery`: "build <B>, already there" |
| R5. Recovery holds B | Restart, Advanced options, "R5 Operating System, recovery…" | Recovery starts (its own screens); in its Terminal `pkgman list -i haiku` or `ls -l /boot/system/packages` shows B's file names (`haiku-<B>.hpkg` or the list's), and no `state_*` folder in `administrative`. Restart into R5 |
| R6. Installed tab | Settings, Software update, Installed | One row per `state_…` with date, "haiku, …" and size; choose the newest; the button reads "Go back to before <date>…" |
| R7. Go back | Click it; the alert has Cancel as the default; choose "Go back and restart" | Syslog "went back to state_…: n package(s), old state state_…", "boot counter armed", "restarting"; after the restart "start reached Sign in: new", "new start confirmed"; `r5update status` running "none" (an earlier set), installed <B>; the channel does not install B again (no "downloaded" lines) |
| R8. Channel switch | Untick "Test channel" | `ls /boot/system/settings/r5-update` shows `channel.off` and no `channel`; Channel reads "Test channel, off", Last check stops; tick it again and the checks resume |
| R9. Standard account | Lock closed (or a standard account): `r5update install`, `r5update channel off`, `r5update back state_…` without sudo | Each says "only an administrator can do that"; nothing changes |

Fails to watch for: "The recovery partition is mounted" (something mounted it by hand), "has no recovery system" (`plant-recovery` was not run on `rec.img`), "No space left on device" (the copy of A is nearly full: make `rec.img` from a larger image or note it), "recovery not changed: … not installed by the update service" (R4 before an install by the service, which is right). Not covered by QEMU: a product channel (state `ready` and "Install and restart" need a channel that is not the test channel; the product site has no build yet).

## Found on the way

- **Every R5 image starts the SSH server.** `network/services` from Haiku has `service ssh` on (`haiku/data/settings/network/services:9`, put in the image by `haiku/build/jam/images/definitions/minimum:429`), while the Discovery page's Defaults turn SSH off (`distro/settings/DiscoveryModule.cpp:1046`). Once the first-boot step has made host keys (`docs/changelog/2026-W49.md:682`), port 22 is open on every install and on the live stick, whose account has an empty password. Whether password login is accepted depends on the package's `sshd_config`, which was not read here. This is a product question apart from the X1 plan.
- `read-stick-logs.py` names its folders `boot-5625u-<n>` in code (`:314`), so its log list should become a shared module before a second machine uses it.

## Owner's answers (8 Dec 2026, question dialog)

1. **Network:** Wi-Fi only (AX201). No adapter now. (Recommended was a USB-C AX88179 adapter.)
2. **Account:** a separate deploy account instead of root. Superseded by answer 5: with the X1 fetching, nobody logs in from outside, and the update service does the root work.
3. **Rescue:** a 20 GB rescue volume on the internal disk. Later the same day it became the installer's recovery partition of 14 GB, on every computer (6 GB since 10 Dec 2026) (`INSTALLER.md`, section 16).
4. **Fall back:** the boot counter in the first round, not by hand first.
5. **Address and direction:** the owner asked for another way that fits a general R5 update service ("https or something"). Chosen after that: the X1 fetches the build over HTTPS from a test channel on our machine; nothing on the X1 listens.
6. **Windows:** start it once to update the BIOS and the firmware and note the hardware IDs, then erase.
7. **Root work:** an R5 update service with an admin port; the Software update page will use the same service.
6b. **Signal:** the X1 checks every 30 seconds while the test channel is on.
7b. **Logs:** the X1 sends them to our machine after each start (test channel only).
12. **Earlier states:** keep 3, and 10 in the test channel; the oldest are removed after a confirmed start.

## Owner's answers (8 Dec 2026, second round, before the build)

13. **OpenSSL in WSL** on our side: `x1-channel.py` makes the certificate, signs the list and checks the logs' signature with `openssl` in WSL. Python's standard library has no Ed25519 and cannot make a certificate.
14. **`libr5update.so`** (`<R5Update.h>`, MIT) holds the calls other programs use: the update service, the boot counter (step 2) and the offline install (step 4). The signature check is in `libr5security.so` (`r5_security_ed25519_verify()`, Monocypher's optional Ed25519 file, downloaded unchanged with the owner's OK); the EFI writes go through `libr5admin.so` and sudo_server.
15. **A good start:** Login tells the service when Sign in is on screen (`r5_update_report_started()`).
16. **The boot counter's variable:** one variable, `R5BootTry` under R5's own vendor GUID, uid 0 only, through sudo_server. The kernel's list of writable variables (`docs/EFI-RUNTIME.md`) gets that one name and nothing else.
17. **Restart in the test channel:** at once, also when someone is signed in (Windows waits for the active hours; the test machine does not). The product keeps "after a click".
18. **Leaving the test channel:** the computer keeps the test build until a product release is newer, as macOS does with its beta. Nothing is rolled back.
19. **Checking the system at every start** (macOS's sealed system volume): not in this round; issue [#5058](https://github.com/r5-operating-system/r5os/issues/5058).
20. **Tries:** one try, then the old state starts by itself (Windows tries a few times). Recovery after two failed starts stays (`INSTALLER.md`, section 16).
21. **Where the settings go:** a page **Updates** under System in Settings, built after steps 1 to 3, with an inventory table for the owner first.

## Compared with Windows and macOS (8 Dec 2026)

| Piece | Windows Update | macOS Software Update | R5 |
|---|---|---|---|
| Channels | Insider channels (Canary, Dev, Beta, Release Preview), chosen in Settings | Beta updates, chosen in Settings; turned off, the Mac stays on the beta until the release passes it | One channel file that only an administrator sets; no file means the product channel |
| Trust | Signed packages over HTTPS, Secure Boot | Signed update; the system volume is sealed and checked at every start | Pinned certificate and an Ed25519-signed list; sha256 checked at download (every start: #5058) |
| Install | Prepared in the background, "Restart to finish", no restart in the active hours | Prepared in the background, restart on a click or at night | Product: on a click. Test channel: at once |
| Failed start | Back by itself after failed starts; recovery environment after two | The previous snapshot starts | Boot counter: one try, then the old state; recovery after two failed starts |
| Going back by hand | "Go back" for 10 days | No downgrade, Time Machine only | "R5 Operating System, previous state…"; 3 states kept (10 in the test channel) |

## Owner's answers (11 Dec 2026)

22. **How the X1 finds our machine:** by its `.local` name, not a fixed address in the router (recommended was the fixed address; the `.local` path is untested from the X1).

## Owner's answers (13 Dec 2026, PR #5364)

23. **Recovery in the test channel:** copied only on request (`sudo r5update recovery`), never by itself; outside the test channel after every confirmed new start. A test build can reach Sign in with its network broken, and recovery is the way back then.
24. **About R5 overview:** no card for Software update; the page is only in the list under About R5.
25. **Product channel switch:** not on the Software update page yet.

## Built

**Where it stands (11 Dec 2026).** Steps 1 to 3 are on `main` and compiled in every whole build since 8 Dec 2026 (the lead's QEMU builds w19 and w20, the Alpha 1 builds). What ran: the lead's w19 QEMU run (the transaction failed with "Name in use", fixed) and w20 (a real update of 7 packages, the old ones in `state_<date>`, the restart and "new start confirmed"; then `update_service` crashed while sending the logs, and the EFI loader step failed with "the disk of /boot is not known"; both fixed on 8 Dec 2026, CHANGELOG "fixes from the w20 QEMU run"). The lead's QEMU run of 11 Dec 2026 (below) passed the log upload, the boot counter in OVMF and a forced failed start; the loader copy has still not run. Nothing of the updater has run on the X1. The test that closes this is "QEMU test of the round trip" above; then step 5.

**The lead's second QEMU run of 11 Dec 2026** (head `71ed12761f`, logs `boot-x1-10` to `boot-x1-13`, the ESP's loader made different with one zero byte): steps 1, 2, 4 and 5 passed, including the loader copy ("firmware entry 0008 … previous loader", "EFI loader replaced on /EFI, the old one is BOOTX64_prev.EFI"), no "shutting down" lines, the running build B after the fall-back with A "installed last", 2 failed starts before the confirmation and 0 after. Not done: step 3 in the guest and a cancelled shutdown. One fault: the upload of the fall-back start had no `syslog`. Cause: the zip writer of the Archive Kit handed miniz more bytes than the size the entry was added with when the file grew while it was read, and miniz refuses the whole entry then (`MZ_ZIP_FILE_READ_FAILED`); `LogUpload.cpp` left a file that failed out without a word. Fixed: `ZipWriter::_ReadData()` reads no further than that size; the service tries a listed file three times and names what it could not add in `r5-update.txt` ("not collected: …"), which `serve` prints. Not run again yet.

**The lead's QEMU run of 11 Dec 2026** (OVMF, the card above, head `b185b6a7c4`, logs `boot-x1-5` to `boot-x1-9` in the lead's tree): steps 1, 2, 4 and 5 passed: "nothing to do", 8 packages installed with the old state kept, the counter armed, the restart, "new start confirmed", the forced failed start fell back to the state that holds B and was confirmed, the logs came back every time, also after the server was off. Step 3 (the checks in the guest) was not done. Four faults, fixed the same day and not yet run again: (1) the loader copy never ran: "the EFI partition cannot be mounted: Invalid Argument", because `make_gpt_disk()` formatted the FAT with `mformat -i disk@@offset`, which takes the rest of the disk as its size ("sectors past end of vol: 4327424 sectors on a 67108864-byte volume"); the FAT is now made in a file of the partition's size. The service now compares the loader with the partition mounted read-only and mounts it read-write only when it differs (it still compares at every install, because `loader_changed` only describes the previous publish). (2) 139 lines "cannot start: System shutting down" in one restart: the service quit for its own restart and was launched again while the registrar took no new applications; it now waits while the shutdown runs (a real shutdown ends it), and exits when the shutdown is cancelled, so launch_daemon starts it again. (3) After the fall-back, the service, the logs and `serve` named build A, whose packages did not run; the state file now keeps the running build and the one to fall back to, `"build id"` in `r5-update.txt` is the running build, and `r5update status` shows both (A is still never installed again). (4) The fall-back start showed "2 failed start(s)" and the next "1": those are the counts before the confirmation (the loader counts each start in fell-back mode; the confirmation sets 0). The service now also logs the counter after the confirmation. Fell-back mode stays on purpose until a newer build is armed (`docs/BOOT-TRY.md`). Also: "transaction-… not removed: No such file or directory" after every install is no longer logged (package_daemon had removed the folder).

**11 Dec 2026:** `x1-channel.py plant` and `offer`, the `.local` default, the setup steps above brought up to date (Thunderbolt Assist Mode off, the product channel file replaced, the 6 GB recovery partition), and an error text when signing the logs fails (`LogUpload.cpp`). `plant` was tried against a small BFS image of its own in WSL (both files there, modes 644 and 600, owner 0, the key's public half equal to the trusted key) and `offer` against a test folder.

**Step 1, the update service and the channel server (8 Dec 2026).** `distro/update/lib` (`libr5update.so`), `distro/update/server` (`update_service`, `r5update`, the shared log list `log-files.inc`), `scripts/apply-update.py`, `scripts/x1-channel.py`, the Ed25519 calls in `distro/security`, one call in Login. The contract is `docs/LIBR5.md`, "Update service". `x1-channel.py` was tried on Windows against a test folder in WSL (publish, the signature, the list, the packages, a refused unlisted file, the log POST with an unknown key, a wrong signature and a right one); the R5 side has not been compiled.

**Step 2, the boot counter (8 Dec 2026; compiled since, not run in OVMF yet).** Contract: `docs/BOOT-TRY.md`. The variable `R5BootTry` (80 bytes, R5's own vendor GUID `83004fc5-24e6-4807-a24b-1f64ea99fee0`, header `r5_boot_try.h`); the loader's `main.cpp` copied into `distro/kernel` with the count, the EFI read and write in `r5_efi_runtime.cpp`; `R5BootTry` added to `/dev/misc/efi_vars`; sudo_server's `BootTry.cpp`; the calls `r5_update_get_boot_try()`, `r5_update_arm_boot_try()`, `r5_update_confirm_boot_try()` in `<R5Update.h>`; the update service arms before the restart and confirms after Sign in (also in the test channel, owner 8 Dec 2026; the logs follow); `sudo r5update counter`; the test program `distro/tests/kernel/boot_try_test.cpp`. The rules (`boot_try_test logic`) passed on a Linux host; the rest has not been compiled.

**Step 3, the loader copy (8 Dec 2026; compiled since, never run with a changed loader).** `distro/update/server/Loader.cpp`; `r5_efi_add_extra_boot_entry()` in libr5admin with `kMsgSudoEfiAddExtraBootEntry` in sudo_server; the list gets `loader_sha256`. Contract: `docs/LIBR5.md`, "Update service", point 7, and "Firmware boot entry". Two step 1 faults were found and fixed on the way: `loader_changed` compared the `haiku_loader` package, which on x86_64 holds the BIOS loader (the EFI loader is in `haiku.hpkg`); and `publish` sourced `build-lock.sh` from `~/r5os/scripts`, which does not exist. `publish` was run again against a test folder: the list carries the hash of the built `haiku_loader.efi`, and a second publish reports no loader change. Limit: after a fall-back the new build's loader is not active, so it is not copied; it is copied at the next install while the newest state runs. Order (lead's review, 8 Dec 2026): `BOOTX64_prev.EFI` and its firmware entry first, and `BOOTX64.EFI` is not touched if either fails; then `BOOTX64.EFI`; if its rename fails after FAT made us remove the old name, `BOOTX64_prev.EFI` is copied back. Limit: a power loss between that removal and the rename leaves no `BOOTX64.EFI`; the "previous loader" entry then starts the computer (F12 / the firmware's boot menu). Test: in the syslog, "firmware entry … previous loader" comes before "EFI loader replaced"; making the rename fail is not tried in QEMU.

**Step 1 faults found by the lead's first QEMU run (8 Dec 2026, fixed; in every build since, rerun in w20).** (1) `publish` took the package name from the file name up to the first `-`, which gave `archive_formats.hpkg` for the jam build's unversioned files, and the service required `<name>-` at the start of every file name: the list was refused. `publish` now strips `.hpkg` first and checks the name; the service accepts `<name>.hpkg` and `<name>-….hpkg`; the new file gets a name of its own (`docs/LIBR5.md`, "Update service", point 5; the first try, the installed file name, was refused by packagefs with "Name in use" in the lead's w19 QEMU run). A build whose transaction failed was downloaded again every 30 seconds; it is now skipped until the channel has another build id. (2) The build-lock path (fixed in step 3). (3) `publish` signed `~/r5os/x1-channel/…` inside single quotes, so `~` was not expanded; it now passes the full WSL path. Also: the server Jamfile linked `libshared.a` with grist (it is the `shared` target), and the security host test had no `Message.h` since `BSecureBuffer::WipeMessageField()`.

**Step 4 and the Software update page (13 Dec 2026; compiled nowhere, not run).** `r5_update_install_offline()` in libr5update (`distro/update/lib/OfflineInstall.cpp`), the recovery copy in the service (`distro/update/server/Recovery.cpp`; the partition search shared with the loader copy as `find_boot_disk_partitions()`), the signed list of the installed build kept as `installed-list`, the requests `R5_UPDATE_INSTALL`, `R5_UPDATE_GET_HISTORY`, `R5_UPDATE_GO_BACK`, `R5_UPDATE_SET_CHANNEL` and `R5_UPDATE_REFRESH_RECOVERY` with their C calls and `r5update` commands, the state `ready` (outside the test channel a build waits for "Install and restart"), and the Settings page `settings_softwareupdate` under About R5 (`docs/SETTINGS.md`). For QEMU: `make_gpt_disk(recovery=...)` and `x1-channel.py plant-recovery`. The test is "QEMU test of step 4 and the Software update page" above.

## For the recovery partition (`INSTALLER.md`, section 16)

Three small interfaces, so the recovery child does not reach into the update service:

| Need | Interface | Step |
|---|---|---|
| Start recovery after two failed starts | The boot counter's EFI variable `R5BootTry` (`docs/BOOT-TRY.md`): `r5_boot_try_next()` in `r5_boot_try.h` answers `R5_BOOT_TRY_START_RECOVERY` after two failed starts; the loader's `r5_apply_boot_try()` (`distro/kernel/src/system/boot/loader/main.cpp`) starts the fall-back state there today and is the one place to start recovery instead. C calls in `<R5Update.h>`: `r5_update_get_boot_try()`, `r5_update_arm_boot_try()`, `r5_update_confirm_boot_try()` | 2 (built) |
| Refresh the recovery build after a confirmed start | `R5_UPDATE_REFRESH_RECOVERY` on the update service's admin port (`r5_admin_send()`), C call `r5_update_refresh_recovery()` in `<R5Update.h>`; outside the test channel the service does it by itself after every confirmed new start, in the test channel only on request (owner, 13 Dec 2026, answer 23) | 4 (built 13 Dec 2026) |
| Write a build to another volume | `r5_update_install_offline()` in `<R5Update.h>` | 4 (built 13 Dec 2026) |

The service answers `R5_UPDATE_GET_STATUS` and `R5_UPDATE_STARTED`, and since 13 Dec 2026 also `R5_UPDATE_INSTALL`, `R5_UPDATE_GET_HISTORY`, `R5_UPDATE_GO_BACK`, `R5_UPDATE_SET_CHANNEL` and `R5_UPDATE_REFRESH_RECOVERY` (`docs/LIBR5.md`, "Update service"). Recovery's own Restore (`RecoveryActions.cpp`, still a stub) is the next user of `r5_update_install_offline()`; it needs the R5 volume mounted read-write, which the Recovery app does not do yet.

Decided by the owner (8 Dec 2026): a start counts when Sign in appears, in the test channel too, so a fall-back start with our server off is confirmed and does not lead to recovery (`docs/BOOT-TRY.md`, "Limits").
