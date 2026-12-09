# R5 Kernel User-Boundary Security Audit (December 2026)

- **Target:** `origin/main` (`2c198eaef9`) of `r5-operating-system/r5os`
- **Scope:** Every R5-added or R5-modified kernel entry point reachable from user space (syscalls, generic syscalls, `device_hooks`, `driver_module_info`, `file_system_module_info`, `net_protocol_module_info`, and driver settings).
- **Method:** Direct source code inspection only. No code was modified. Every claim is backed by `file:line`; paths not traced to completion are explicitly marked `not checked` with the reason.
- **Severity scale:**
  - **Critical:** An ordinary (non-root) program can become root, read or write kernel or another program's memory, or panic the machine.
  - **High:** Cross-user boundary bypass, kernel state corruption affecting other processes, unprivileged system-wide network/hardware tampering, or system-wide subsystem DoS.
  - **Medium:** Conditional privilege/isolation weakness or non-root access to debug/diagnostic controls.
  - **Low:** Architecture portability hazard (ARM64/RISC-V), defense-in-depth gap, or non-security-critical edge case.

## Summary of Findings

| Severity | Count | IDs |
| --- | ---: | --- |
| Critical | 6 | K1, K2, K3, K4, K5, K6 |
| High | 4 | K7, K8, K9, K10 |
| Medium | 2 | K11, K12 |
| Low | 3 | K13, K14, K15 |
| **Total** | **15** | K1–K15 |

---

## 1. Complete Entry-Point Inventory

| Subsystem / Entry Point | Location (`file:line`) | User Inputs Taken | Access / Gate | Verdict |
| --- | --- | --- | --- | --- |
| `_user_r5_set_power_profile` | `distro/kernel/src/system/kernel/cpu.cpp:469` | `int32 profile` | `geteuid() == 0` | OK |
| `_user_r5_get_power_info` | `distro/kernel/src/system/kernel/cpu.cpp:481` | `r5_power_info* userInfo`, `size_t size` | Any user | K13 |
| `_user_writev_port_etc` / `writev_port_etc` | `distro/kernel/src/system/kernel/port.cpp:1657, 1931` (overwrites `distro/rest/src/system/kernel/port.cpp:1666`) | `port_id`, `iovec* userVecs`, `vecCount`, `bufferSize` | Any user | K3 |
| `put_port_message` (password wipe) | `distro/kernel/src/system/kernel/port.cpp:673` | Internal message free path | Any user (indirect) | OK |
| `r5_devfs_control` (`R5_DEVFS_SYSCALLS`) | `distro/kernel/src/system/kernel/device_manager/devfs.cpp:1072, 1168` | `function`, `r5_devfs_seat_owner* buffer`, `bufferSize` | `SET`: `geteuid() == 0`; `GET`: any user | K13 |
| `devfs_open`, `devfs_write_stat`, `r5_set_seat_owner` | `distro/kernel/src/system/kernel/device_manager/devfs.cpp:1050, 1346, 2086` | `openMode`, `stat*`, `statMask` | Mode table `kR5DeviceModes[]` + seat owner | K7 |
| Disk device manager mutating syscalls (`_user_register_file_device`, `_user_initialize_partition`, etc.) | `distro/kernel/src/system/kernel/disk_device_manager/ddm_userland_interface.cpp:54, 434-1463` | Partition IDs, strings, parameters | `r5_may_change_disks()` (`geteuid() == 0`) | OK |
| `_user_close_range` / `common_close_range` | `distro/rest/src/system/kernel/fs/fd.cpp:873, 1062` | `u_int minFd`, `maxFd`, `int flags` | Any user | OK |
| `_user_recvmsg` / `_user_getsockopt` (R5/wainohito bounds fixes) | `distro/rest/src/system/kernel/fs/socket.cpp:1018, 1170` | `msghdr*`, `userValue`, `length` | Any user | OK |
| `r5_oom` team-closed notification fields | `distro/kernel/src/system/kernel/system_info.cpp:345-373` | Kernel-generated `KMessage` | Kernel -> user | OK |
| `/dev/gpu/radeon_hd/<n>` `gpu_open` / `gpu_close` / `gpu_free` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3105, 3145, 4468` | Device open/close | `0666` (`devfs.cpp:264`) | K10 |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_GET_INFO` | `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/r5_gpu.cpp:197` | `r5_gpu_info* buffer`, `length` | `0666` | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_GET_COUNTERS`, `R5_GPU_RING_FILL`, `R5_GPU_IH_COUNTS` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3199, 3253, 3280, 3633-3654` | Output struct pointer, `length` | `0666` | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_READ_REG` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3683`; `radeon_hd/r5_gpu.cpp:1700` | `r5_gpu_read_reg` (`offset`) | `0666` (whitelist: `kGbAddrConfig` only) | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_CTX_CREATE` / `R5_GPU_CTX_DESTROY` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3695-3736` | `r5_gpu_ctx` | `0666` | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_BO_CREATE` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:1032, 1126` | `r5_gpu_bo` (`bytes`, `domain`, `flags`) | `0666` | K2 |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_BO_FREE`, `R5_GPU_BO_MAP`, `R5_GPU_BO_PRESENT_MARK` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:1537, 3602, 4382` | `handle`, `op` | `0666` (per-client owner check) | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_SCANOUT_BO` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3301, 3343` | `r5_gpu_scanout` | `geteuid() == 0` + `app_server` path | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_BO_EXPORT` / `R5_GPU_BO_IMPORT` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3477, 3533` | `handle`, `token`, `client_team` | `EXPORT`: owner; `IMPORT`: `app_server` (`uid 0`) | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_VA_MAP` / `UNMAP` / `REPLACE` / `CLEAR` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:1759, 1957, 1968, 2021` | `r5_gpu_va` (`gpu_va`, `bo_offset`, `map_bytes`, `flags`) | `0666` (per-file VM tree) | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_CS_SUBMIT` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:2328` | `r5_gpu_cs`, `ibs[]`, `waits[]`, `signals[]` | `0666` | K9 |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_FENCE_WAIT`, `R5_GPU_SYNCOBJ_WAIT`, `R5_GPU_SYNCOBJ_WAIT_LIST` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:2577, 2656, 2792, 4275` | `sequence`, `handles[]`, `points[]`, `timeout_us` | `0666` | K15 |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_SYNCOBJ_CREATE` / `DESTROY` / `SIGNAL` / `TRANSFER` / `RESET` / `QUERY` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:2603, 2632, 2969, 3018, 3857` | `r5_gpu_syncobj`, `r5_gpu_syncobj_transfer` | `0666` (per-client sync array) | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_SYNCOBJ_BATCH` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:2877` | `r5_gpu_syncobj_batch` (`handles`, `points`, `count`, `op`) | `0666` | K1 |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_FENCE_PAGE` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:4159` | `r5_gpu_fence_page_map` | `0666` (read-only `kKernelAreaBit` clone) | OK |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_DEBUG_SWITCH`, `R5_GPU_LOG_REGS` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3769, 3775`; `radeon_hd/r5_gpu.cpp:1643` | `r5_gpu_debug_switch`, `r5_gpu_log_regs` | `0666` (no `geteuid() == 0` check) | K11 |
| `/dev/gpu/radeon_hd/<n>` `R5_GPU_STAGE_P`, `R5_GPU_STAGE_R1`, `R5_GPU_SELFTEST` | `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3757, 3791, 3822`; `radeon_hd/r5_gpu.cpp:1241` | `r5_gpu_stage_p`, `r5_gpu_stage_r1` | Gated by `gpu_selftest_enabled()` (root settings) | OK |
| `/dev/graphics/radeon_hd_*` `device_ioctl` | `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/device.cpp:181` | `B_GET_ACCELERANT_SIGNATURE`, `RADEON_GET_PRIVATE_DATA`, `RADEON_GET_DEVICE_NAME` | Seat `0600` (`devfs.cpp:276`) | K6 |
| DMA / AMD-Vi IOMMU (`dma.cpp`, `amd_vi.cpp`) | `distro/kernel/src/add-ons/kernel/generic/dma/dma.cpp`; `distro/kernel/src/add-ons/kernel/iommu/amd_vi/amd_vi.cpp` | None directly (kernel-internal modules; settings via root-only driver settings) | Kernel-only | OK |
| `/dev/misc/r5_pstate` `open`/`read`/`write`/`control` | `distro/kernel/x86/r5_pstate.cpp:269, 324, 393, 417` | `R5_PSTATE_WC_DIRECT_MAP`, `R5_PSTATE_GET_KERNEL_INFO`, read buffer | `0644`; `WC_DIRECT_MAP` requires `geteuid() == 0` | K13 |
| `/dev/misc/efi_vars` `open`/`control`/`read`/`write` | `distro/kernel/src/add-ons/kernel/generic/efi/efi_vars.cpp:279, 303` | `r5_efi_vars_request` (`name`, `vendor`, `data`, `data_size`) | `0600` + `geteuid() == 0` in `open` & `control` | OK |
| `/dev/power/acpi_ac/*` `acpi_ac_read` | `distro/kernel/src/add-ons/kernel/drivers/power/acpi_ac/acpi_ac.cpp:129` | `void* buf`, `size_t* num_bytes` | `0644` (`_user_read` checks `IS_USER_ADDRESS`) | OK |
| `/dev/ptmx`, `/dev/pt/*`, `/dev/tt/*` `master_open` / `grantpt` | `distro/kernel/src/add-ons/kernel/drivers/pty/driver.cpp:265, 446` | `ioctl` `TIOCGPTN` / `grantpt` | `0666` (`ptmx`/`pt/`) | K12 |
| `/dev/bus/usb/*` `usb_raw_control` | `distro/kernel/src/add-ons/kernel/drivers/bus/usb/usb_raw.cpp:708, 724, 1055, 1334` | `usb_raw_command` | `0666`; transfers & config changes require `geteuid() == 0`; descriptors open to all | K13 |
| `/dev/bluetooth/h2/voice/*` `voice_read`/`write`/`control` | `distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2voice.cpp:717, 757, 826` | SCO packet buffer, `r5_btvoice_link` | `0600 root` (`devfs.cpp`) | K13 |
| Bluetooth L2CAP LE sockets (`_BindLE`, `_ConnectLE`, `_SendFixed`) | `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointLE.cpp:61, 96, 207` | `sockaddr_l2cap_le`, `net_buffer` | Fixed CIDs & PSM `< 0x80` require `geteuid() == 0`; dynamic PSMs open to all | OK |
| Bluetooth L2CAP classic & HCI `h2generic` / `btCoreData` | `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.cpp`; `h2generic.cpp` | Socket options, ACL/SCO frames | `h2generic` `0600 root`; L2CAP sockets open | not checked (classic L2CAP `SetOption`/`GetOption` not traced to end; LE paths audited above) |
| Wi-Fi `ieee80211_ioctl_set80211` (`SIOCS80211`, `IEEE80211_IOC_HAIKU_SAE_AUTH`, `PREFER_SSID`) | `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.c:3035, 3064, 3299`; `ieee80211_haiku.cpp:93` | `struct ieee80211req`, `ieee80211_haiku_sae_auth` | `ieee80211_r5_root()` (`effective_uid == 0`) for all except `SCAN_REQ` and `COMPAT_WLAN_UP` | OK |
| Wi-Fi `SIOCG80211` / `freebsd_network` `compat_control` | `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.c:108, 921`; `freebsd_network/device_hooks.c:208` | `ieee80211req`, `ifreq` | Key reads require `ieee80211_r5_root()`; `/dev/net/*` is `0600 root` | OK |
| `arp_control` (`ARP_SYSCALLS`) | `distro/rest/src/add-ons/kernel/network/datalink_protocols/arp/arp.cpp:937, 998, 1124` | `struct arp_control` (`address`, `ethernet_address`, `flags`, `cookie`) | `ARP_PROBE_ADDRESS`: `geteuid() == 0`; others: **none** | K4, K8 |
| Network stack (`ipv4`, `ipv6`, `icmp6`, `tcp`, `udp`, `routes`, `interfaces`, `datalink`) | `distro/rest/src/add-ons/kernel/network/*` | Socket options / packet I/O | Standard socket layer | not checked (only `arp.cpp` generic syscall and `socket.cpp` syscalls were audited in full; protocol-level `setsockopt`/`ioctl` paths in `ipv4`/`ipv6`/`tcp`/`udp` not traced to end) |
| Ethernet drivers (`etherpci.c`, `wb840/device.c`, `virtio_net.cpp`, USB ether) | `distro/kernel/src/add-ons/kernel/drivers/network/ether/*` | `ETHER_*` ioctls | `0600 root` (`devfs.cpp`) | OK (for non-root; `etherpci`/`wb840` omit `IS_USER_ADDRESS` because kernel net stack also calls them directly) |
| `/dev/input/bluetooth_hid/*` & control node | `distro/kernel/src/add-ons/kernel/drivers/input/bluetooth_hid/Driver.cpp:134-355, 370, 437` | `r5_bthid_create`, `input`, `info`, `battery`, `output` | `0600 root` + `geteuid() == 0` in `open` | K13, K14 |
| `/dev/joystick/*` `JoystickProtocolHandler` (`_GetInfo`, `_SendReport`, `_GetReport`, `_GetDescriptor`) | `distro/kernel/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.cpp:495, 581, 633, 687` | `r5_joystick_info`, `r5_joystick_report`, `r5_joystick_descriptor` | Seat `0600` (`devfs.cpp:274`) | K13 |
| `/dev/input/touchpad/*` `i2c_elan` & `i2c_hid` | `distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.cpp:194`; `i2c_hid/ProtocolHandler.cpp:234` | `B_GET_DEVICE_NAME`, `MS_IS_TOUCHPAD`, `MS_READ_TOUCHPAD` | `0600 root` (`devfs.cpp`) | OK |
| Media drivers (`cs35l41`, `hda`, `usb` audio, `usb_midi`, `audio_amp`) | `distro/media/src/add-ons/kernel/drivers/*` | Audio/MIDI ioctls, read/write | `0600 root` (`devfs.cpp`; `media_server`/`midi_server` run as root) | not checked (audio/MIDI ioctl bodies not traced line-by-line; unreachable by non-root due to `0600 root` in `devfs.cpp`) |
| Card reader & disk drivers (`rtsx`, `mmc_disk`, `nvme_disk`, `usb_disk`) | `distro/kernel/src/add-ons/kernel/busses/mmc/rtsx/*`; `drivers/disk/*` | Block I/O, disk ioctls | `0600 root` (`devfs.cpp`) | OK (unreachable by non-root; `ddm_userland_interface.cpp` gates disk mutations to `uid 0`) |
| FAT filesystem `dosfs_ioctl` (`FAT_IOCTL_DUMP_DIR`, `FAT_IOCTL_GET_UTF16_LONGNAME`) | `distro/kernel/src/add-ons/kernel/file_systems/fat/kernel_interface.cpp:1301-1389` | `void* buffer`, `size_t length` | Any user with `R_OK \| X_OK` on a mounted FAT volume | K5 |
| BFS filesystem (sticky bit rename check, notifier `vfs_put_vnode`) | `distro/kernel/src/add-ons/kernel/file_systems/bfs/kernel_interface.cpp:129, 1236` | VFS rename path | Standard VFS | OK |
| exFAT, ISO9660, NTFS, UDF, ext2, btrfs, xfs | `distro/kernel/src/add-ons/kernel/file_systems/exfat/*`; `distro/rest/src/add-ons/kernel/file_systems/*` | VFS file/dir operations (`exfat_ioctl` returns `B_DEV_INVALID_IOCTL`) | Standard VFS (mount requires root) | not checked (on-disk parser robustness against crafted images not audited; VFS ioctl surface checked) |
| `archivefs` & `smbfs` / `userlandfs` | `distro/archive/archivefs/archivefs.cpp`; `distro/smb/src/add-ons/kernel/file_systems/*` | Runs in userland via `userlandfs`; kernel add-on relays VFS ops | Mount requires root | not checked (`userlandfs` kernel-to-server IPC marshalling not traced to end) |

### Note on Kernel Driver Settings Files (`/boot/system/settings/kernel/drivers/*`)
- The kernel's `load_driver_settings()` reads `/boot/system/settings/kernel/drivers/*`, which is owned by `root` and not writable by ordinary users.
- `distro/image/r5_late_image:32-36` and `r5-desktop` create `/boot/home/config/settings/kernel/drivers/` owned by the session user (containing `radeon_hd_display_core_marker`). Code search confirms this user-writable directory is read by userland components (`radeon_hd` accelerant, `libdrm-r5`, `BluetoothServer`), **not** by the kernel's `load_driver_settings()`. However, note that `BluetoothServer` (which runs as `root`) reads `/boot/home/config/settings/kernel/drivers/h2generic` (`distro/bluetooth/server/BluetoothServer.cpp:1334`), which is outside the kernel boundary but worth flagging to the userspace team.

---

## 2. Detailed Findings

### K1 — Arbitrary kernel memory write via missing `is_user_address_range()` in `R5_GPU_SYNCOBJ_BATCH`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:** `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:2877-2948` (specifically lines 2894 and 2942–2947)
- **Path from program to damage:**
  1. An unprivileged program opens `/dev/gpu/radeon_hd/0` — permitted because `distro/kernel/src/system/kernel/device_manager/devfs.cpp:264` publishes `gpu/` with mode `0666`.
  2. The program calls `ioctl(fd, R5_GPU_SYNCOBJ_CREATE, ...)` to create 1 to `kMaxSync` (128) syncobjs (`r5_gpu_core.cpp:2603`), then calls `ioctl(fd, R5_GPU_SYNCOBJ_SIGNAL, ...)` (`r5_gpu_core.cpp:2969`) to set each `sync->point` to any attacker-chosen 64-bit value.
  3. The program calls `ioctl(fd, R5_GPU_SYNCOBJ_BATCH, &req, sizeof(req))` with `req.op = R5_GPU_SYNCOBJ_OP_QUERY`, `req.count = N`, `req.handles = <valid user array>`, and `req.points = <arbitrary kernel virtual address>`.
  4. `_user_ioctl` (`distro/rest/src/system/kernel/fs/fd.cpp:961`) dispatches to `gpu_control()` (`r5_gpu_core.cpp:3623`) -> `gpu_sync_batch()` (`r5_gpu_core.cpp:2877`).
  5. At `r5_gpu_core.cpp:2893-2895`, `gpu_sync_batch()` only checks `if (in.points == 0) return B_BAD_VALUE;`. Unlike the `OP_SIGNAL` branch (which uses `gpu_copy_user()` at line 2897 and checks `is_user_address_range()`), the `OP_QUERY` branch at lines 2942–2947 copies `syncs[i]->point` into `points[]` and executes:
     ```cpp
     return user_memcpy((void*)(addr_t)in.points, points,
         sizeof(uint64) * in.count);
     ```
  6. `_arch_cpu_user_memcpy` (`distro/kernel/headers/private/kernel/arch/user_memory.h:33`) does not validate `IS_USER_ADDRESS`; it enables SMAP bypass (`stac`) and writes directly to `(void*)(addr_t)in.points`.
- **Concrete scenario:** Any unprivileged process on the system writes arbitrary attacker-controlled 8-byte words (up to 1024 bytes per ioctl) to any writable kernel virtual address — for example overwriting its own `Team::effective_uid` to `0` for immediate privilege escalation to root, or overwriting kernel function pointers / code.
- **Fix:** Validate `is_user_address_range((void*)(addr_t)in.points, sizeof(uint64) * in.count)` before calling `user_memcpy` (or introduce a symmetric `gpu_copy_to_user()` helper mirroring `gpu_copy_user()` at `r5_gpu_core.cpp:650`).
- **Same mistake elsewhere (Rule 5):** K4 (`arp_control`), K5 (`dosfs_ioctl`), K6 (`radeon_hd/device.cpp:device_ioctl`), and the partial-range checks in K13.

---

### K2 — Kernel heap out-of-bounds write in `gpu_bo_create()` across `gpu_lock()` drop
- **Severity:** Critical
- **Status:** Verified in code
- **Location:** `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:1032-1075, 1148-1161` and `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_internal.h:25, 148-152`
- **Path from program to damage:**
  1. An unprivileged program opens `/dev/gpu/radeon_hd/0` (`0666`) and creates `kMaxClientBo - 1` buffer objects via `R5_GPU_BO_CREATE`.
  2. Two (or more) threads of the same program concurrently invoke `ioctl(fd, R5_GPU_BO_CREATE, ...)` requesting `R5_GPU_DOMAIN_VRAM`.
  3. Thread 1 acquires `gpu_lock()`, calls `gpu_slot_take(client, &reason)` (`r5_gpu_core.cpp:1046`), which succeeds because `client->handleCount == kMaxClientBo - 1`. Thread 1 does **not** increment `client->handleCount` yet.
  4. Thread 1 calls `gpu_bo_fill()` (`r5_gpu_core.cpp:1061`). When `gR5GpuOps.vram_alloc_raw != NULL` and `cpu != NULL`, lines 1155–1158 drop `gpu_lock()` to zero VRAM:
     ```cpp
     bo->live = true;
     gpu_unlock();
     memset(cpu, 0, (size_t)bytes);
     gpu_lock();
     ```
  5. While Thread 1 is zeroing VRAM without the lock, Thread 2 acquires `gpu_lock()`, enters `gpu_bo_create()`, and also passes `gpu_slot_take()` because `client->handleCount` is still `kMaxClientBo - 1`.
  6. Both Thread 1 and Thread 2 complete `gpu_bo_fill()` and reach `r5_gpu_core.cpp:1075` without re-checking `client->handleCount < kMaxClientBo`:
     ```cpp
     client->handles[client->handleCount++] = (uint32)slot + 1u;
     ```
  7. In `struct gpu_client` (`r5_gpu_internal.h:148-152`), `uint32 handles[kMaxClientBo]` is immediately followed by `uint32 handleCount`, `int32 contexts`, `uint64 lastSequence`, `r5_file_tree* tree`, `gpu_client* next`.
  8. Thread 1 writes `client->handles[kMaxClientBo - 1]` and sets `handleCount = kMaxClientBo`. Thread 2 writes `client->handles[kMaxClientBo]`, overwriting `client->handleCount` itself with `(uint32)slot + 1u`, and any additional racing threads overwrite `contexts`, `lastSequence`, and pointers in `gpu_client` (kernel heap corruption).
- **Concrete scenario:** A multithreaded unprivileged process creates `kMaxClientBo - 1` BOs and races multiple `R5_GPU_BO_CREATE` calls in VRAM, overflowing `client->handles[]` and corrupting `gpu_client` metadata and kernel pointers, crashing the kernel or corrupting client isolation state.
- **Fix:** Either reserve the slot in `client->handles[]` (incrementing `client->handleCount` or tracking a `pendingHandles` count) **before** `gpu_bo_fill()` can drop `gpu_lock()` (and roll it back on failure), and assert/check `client->handleCount < kMaxClientBo` immediately before writing `client->handles[client->handleCount++]`.
- **Same mistake elsewhere (Rule 5):** K9 (`gpu_submit()` selecting `jobSlot` before dropping `gpu_lock()` in `gpu_wait_room()`).

---

### K3 — Uninitialized kernel heap memory disclosure in `_user_writev_port_etc()` due to overlay overwrite
- **Severity:** Critical
- **Status:** Verified in code
- **Location:** `distro/kernel/src/system/kernel/port.cpp:1657-1680` vs `distro/rest/src/system/kernel/port.cpp:1666-1673`; `scripts/apply-overlay.sh:97, 101`; `scripts/apply-kernel-bugs.py:38`
- **Path from program to damage:**
  1. During image build, `scripts/apply-overlay.sh:97` runs `apply-rest-native.py`, copying `distro/rest/src/system/kernel/port.cpp` (which contains the security fix `if (bufferSize > 0) memset(message->buffer + offset, 0, bufferSize);` at lines 1671–1672).
  2. At `scripts/apply-overlay.sh:101`, `apply-kernel-bugs.py` (`scripts/apply-kernel-bugs.py:38`) overwrites `haiku/src/system/kernel/port.cpp` with `distro/kernel/src/system/kernel/port.cpp`.
  3. `distro/kernel/src/system/kernel/port.cpp:1657-1680` **lacks** the trailing `memset(message->buffer + offset, 0, bufferSize)`.
  4. An unprivileged program creates a port and calls `_kern_writev_port_etc(port, code, &vec, 1, bufferSize, ...)` where `vec.iov_len < bufferSize` (e.g., `vec.iov_len = 0`, `bufferSize = 4096`).
  5. `writev_port_etc()` calls `get_port_message()` which allocates `sizeof(port_message) + bufferSize` from the kernel heap via `malloc()` (uninitialized), copies only `vec.iov_len` bytes, and enqueues the message.
  6. The program calls `read_port_etc()`, receiving up to `bufferSize` bytes of uninitialized kernel heap memory (pointers, previously freed kernel structures, or secrets).
- **Concrete scenario:** Any ordinary user program repeatedly allocates and reads port messages with `iov_len = 0` and large `bufferSize` via `_kern_writev_port_etc()`, harvesting uninitialized kernel heap memory to defeat KASLR or leak kernel/other-process data.
- **Fix:** Merge the `if (bufferSize > 0) memset(message->buffer + offset, 0, bufferSize);` fix from `distro/rest/src/system/kernel/port.cpp:1671-1672` into `distro/kernel/src/system/kernel/port.cpp`, and remove the duplicate `distro/rest/src/system/kernel/port.cpp` so only one authoritative `port.cpp` exists in `distro/`.
- **Same mistake elsewhere (Rule 5):** Audit `apply-overlay.sh` for any other files present in both `distro/rest/` and `distro/kernel/` so security fixes cannot be silently overwritten by apply order.

---

### K4 — Arbitrary kernel memory read/write via missing `IS_USER_ADDRESS()` in `arp_control()`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:** `distro/rest/src/add-ons/kernel/network/datalink_protocols/arp/arp.cpp:998-1005, 1050, 1073, 1124`
- **Path from program to damage:**
  1. `arp_init()` registers `arp_control` as generic syscall `ARP_SYSCALLS` (`arp.cpp:1124`).
  2. An unprivileged program calls `_kern_generic_syscall(ARP_SYSCALLS, ARP_GET_ENTRIES, kernelAddr, sizeof(struct arp_control))` (or `ARP_GET_ENTRY`).
  3. `arp_control()` (`arp.cpp:1002-1005`) checks only `bufferSize != sizeof(struct arp_control)` and immediately calls `user_memcpy(&control, buffer, sizeof(struct arp_control))` without checking `IS_USER_ADDRESS(buffer)` / `is_user_address_range()`.
  4. On `ARP_GET_ENTRIES` (`arp.cpp:1073`) or `ARP_GET_ENTRY` (`arp.cpp:1050`), `arp_control()` writes the `arp_control` struct (`cookie`, `address`, `ethernet_address`, `flags`) directly to `buffer` via `user_memcpy(buffer, &control, sizeof(struct arp_control))`.
- **Concrete scenario:** Any unprivileged program passes a kernel virtual address as `buffer` to `_kern_generic_syscall(ARP_SYSCALLS, ARP_GET_ENTRIES, ...)` (having first populated an entry with chosen bytes via K8 `ARP_SET_ENTRY`), overwriting arbitrary kernel memory with attacker-controlled bytes (`address`, `ethernet_address`, `flags`), or crashing the kernel.
- **Fix:** Check `if (buffer == NULL || !is_user_address_range(buffer, sizeof(struct arp_control))) return B_BAD_ADDRESS;` at the start of `arp_control()`.
- **Same mistake elsewhere (Rule 5):** K1 (`gpu_sync_batch`), K5 (`dosfs_ioctl`), K6 (`radeon_hd/device.cpp:device_ioctl`).

---

### K5 — Arbitrary kernel memory write and SMAP kernel panic in `dosfs_ioctl()` (`FAT_IOCTL_DUMP_DIR` and `FAT_IOCTL_GET_UTF16_LONGNAME`)
- **Severity:** Critical
- **Status:** Verified in code
- **Location:** `distro/kernel/src/add-ons/kernel/file_systems/fat/kernel_interface.cpp:1301-1389` (lines 1323–1324, 1358, 1380–1381)
- **Path from program to damage:**
  1. An unprivileged user opens any file or directory on a mounted FAT filesystem (e.g. a mounted USB flash drive or FAT volume) for which `_dosfs_access(..., R_OK | X_OK)` succeeds.
  2. Calling `ioctl(fd, FAT_IOCTL_DUMP_DIR, buffer, length)` executes `memcpy(buffer, &count, sizeof(count))` (`fat/kernel_interface.cpp:1324`) with no `IS_USER_ADDRESS` check and no `user_memcpy`.
  3. Calling `ioctl(fd, FAT_IOCTL_GET_UTF16_LONGNAME, buffer, length)` passes raw `buffer` into `ComponentName` (`fat/kernel_interface.cpp:1358`) and `read_longname(..., reinterpret_cast<uint16*>(buffer), length / 2)` (`fat/kernel_interface.cpp:1380`), which writes the file's UTF-16 long filename directly to `buffer` with no `IS_USER_ADDRESS` check and no `user_memcpy`.
- **Concrete scenario:**
  - Passing a normal user-space buffer immediately triggers an SMAP fault and panics the kernel on SMAP-capable hardware.
  - Passing a kernel virtual address writes either `count` (number of entries in the directory) or up to 510 bytes of attacker-chosen UTF-16 filename bytes (created by the user on a FAT volume) directly into arbitrary kernel memory, enabling root privilege escalation.
- **Fix:** Validate `is_user_address_range(buffer, length)` at entry; copy any input name into a kernel stack buffer using `user_strlcpy()`; write results into a kernel buffer and copy out with `user_memcpy()`. Also restrict `FAT_IOCTL_DUMP_DIR` (which dumps to kernel `dprintf`) to `geteuid() == 0`.
- **Same mistake elsewhere (Rule 5):** K1, K4, K6.

---

### K6 — Arbitrary kernel memory write via missing `IS_USER_ADDRESS()` in `radeon_hd` `device_ioctl()`
- **Severity:** Critical
- **Status:** Verified in code
- **Location:** `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/device.cpp:181-214`; `distro/kernel/src/system/kernel/device_manager/devfs.cpp:276`
- **Path from program to damage:**
  1. `devfs.cpp:276` grants `/dev/graphics/` to the logged-in seat user (`0600`, `seat = true`), so any unprivileged program run by the active desktop user can open `/dev/graphics/radeon_hd_*`.
  2. `device_ioctl()` (`radeon_hd/device.cpp:181`) handles:
     - `B_GET_ACCELERANT_SIGNATURE` (line 188): calls `user_strlcpy((char*)buffer, RADEON_ACCELERANT_NAME, bufferLength)` with no `IS_USER_ADDRESS(buffer)` check.
     - `RADEON_GET_PRIVATE_DATA` (lines 197, 202): calls `user_memcpy(&data, buffer, sizeof(radeon_get_private_data))` and `user_memcpy(buffer, &data, sizeof(radeon_get_private_data))` with no `IS_USER_ADDRESS(buffer)` check and no `bufferLength >= sizeof(radeon_get_private_data)` check.
     - `RADEON_GET_DEVICE_NAME` (line 210): calls `user_strlcpy((char*)buffer, gDeviceNames[info->id], bufferLength)` with no `IS_USER_ADDRESS(buffer)` check.
- **Concrete scenario:** Any program running under the signed-in user's account opens `/dev/graphics/radeon_hd_0` and calls `ioctl(fd, B_GET_ACCELERANT_SIGNATURE, kernelAddr, 21)`, overwriting 21 bytes at an arbitrary kernel virtual address (crashing the kernel or corrupting security-sensitive kernel state). Combined with K7, even a non-seat user can reach this after a previous session.
- **Fix:** Add `if (buffer == NULL || !is_user_address_range(buffer, ...)) return B_BAD_ADDRESS;` to all three ioctls in `radeon_hd/device.cpp:device_ioctl()` and check `bufferLength >= sizeof(radeon_get_private_data)` in `RADEON_GET_PRIVATE_DATA`.
- **Same mistake elsewhere (Rule 5):** K1, K4, K5.

---

### K7 — Multi-user seat device permission bypass: `r5_set_seat_owner()` does not reset mode bits
- **Severity:** High
- **Status:** Verified in code
- **Location:** `distro/kernel/src/system/kernel/device_manager/devfs.cpp:274-276, 1050-1065, 2106-2115`
- **Path from program to damage:**
  1. While User A is signed in, `r5_set_seat_owner(uidA, gidA)` sets `vnode->uid = uidA` on all seat devices (`/dev/graphics/*`, `/dev/joystick/*`, `/dev/ports/*`).
  2. User A calls `chmod("/dev/graphics/radeon_hd_0", 0666)` (or `/dev/ports/*`, `/dev/joystick/*`). `devfs_write_stat()` (`devfs.cpp:2106-2115`) calls `check_write_stat_permissions()`, which succeeds because User A is the owner of the vnode, and updates `vnode->stream.type` to mode `0666`.
  3. User A logs out and User B logs in. Sign in invokes `R5_DEVFS_SET_SEAT_OWNER` -> `r5_set_seat_owner(uidB, gidB)` (`devfs.cpp:1053-1064`).
  4. `r5_set_seat_owner()` updates `vnode->uid` and `vnode->gid` (lines 1060–1061) but **never resets `vnode->stream.type`** back to `0600` (nor sends `B_STAT_MODE`).
- **Concrete scenario:** A background process left by User A retains full read/write open access to `/dev/graphics/*`, `/dev/joystick/*`, and `/dev/ports/*` after User A logs out and while User B is logged in, breaking multi-user seat isolation (and exposing K6 across users).
- **Fix:** In `r5_set_seat_owner()` (`devfs.cpp:1060-1064`), unconditionally reset the permission bits of every seat vnode to `0600` (`vnode->stream.type = (vnode->stream.type & ~S_IUMSK) | 0600;`) and include `B_STAT_MODE` in `notify_stat_changed()`, even if `uid`/`gid` did not change. Also consider disallowing non-root `chmod` on `r5_seat` vnodes in `devfs_write_stat()`.
- **Same mistake elsewhere (Rule 5):** `pty/driver.cpp:268` correctly resets the slave mode to `0600` on `master_open()`; `devfs.cpp` should do the same on seat transfer.

---

### K8 — Unprivileged ARP cache poisoning, flushing, and global ARP-reply disabling in `arp_control()`
- **Severity:** High
- **Status:** Verified in code
- **Location:** `distro/rest/src/add-ons/kernel/network/datalink_protocols/arp/arp.cpp:939, 1017-1107`
- **Path from program to damage:**
  1. `arp_control()` is reachable by any unprivileged user via `_kern_generic_syscall(ARP_SYSCALLS, ...)`.
  2. Only `ARP_PROBE_ADDRESS` checks `if (geteuid() != 0) return B_NOT_ALLOWED;` (`arp.cpp:939`).
  3. `ARP_SET_ENTRY` (line 1018), `ARP_DELETE_ENTRY` (line 1076), `ARP_FLUSH_ENTRIES` (line 1088), and `ARP_IGNORE_REPLIES` (line 1104) perform no privilege check.
- **Concrete scenario:** Any ordinary user can inject permanent fake MAC mappings for the default gateway or local hosts (`ARP_SET_ENTRY` with `ARP_FLAG_PERMANENT`), flush the system ARP table (`ARP_FLUSH_ENTRIES`), or globally disable ARP reply processing (`ARP_IGNORE_REPLIES`), hijacking or blackholing all IPv4 traffic on the machine.
- **Fix:** Require `if (geteuid() != 0) return B_NOT_ALLOWED;` for `ARP_SET_ENTRY`, `ARP_DELETE_ENTRY`, `ARP_FLUSH_ENTRIES`, and `ARP_IGNORE_REPLIES` (leaving only `ARP_GET_ENTRY` and `ARP_GET_ENTRIES` readable by non-root).
- **Same mistake elsewhere (Rule 5):** K11 (`R5_GPU_DEBUG_SWITCH`, `R5_GPU_LOG_REGS`).

---

### K9 — Race condition across lock drop in `gpu_submit()` overwrites another client's live `sJobs[jobSlot]`
- **Severity:** High
- **Status:** Verified in code
- **Location:** `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:2411-2420, 2429, 2469-2470, 2562`
- **Path from program to damage:**
  1. In `gpu_submit()`, lines 2411–2420 search `sJobs[]` for the first entry with `!sJobs[i].live` and save its index in `jobSlot`, without setting `sJobs[jobSlot].live = true`.
  2. Line 2429 calls `gpu_wait_room(client->info, dwords, &roomDroppedLock)`, which drops `gpu_lock()` at line 2154 when the ring is momentarily full.
  3. While `gpu_lock()` is dropped, another thread or another unprivileged client enters `gpu_submit()`, finds the **exact same** `jobSlot`, submits its command buffer, and sets `sJobs[jobSlot].live = true` at line 2562.
  4. The first thread wakes up from `gpu_wait_room()`, re-acquires `gpu_lock()`, does **not** re-check `sJobs[jobSlot].live` or find a new slot, and executes `gpu_job* job = &sJobs[jobSlot]; memset(job, 0, sizeof(*job));` at lines 2469–2470.
- **Concrete scenario:** Under ring pressure, an unprivileged client's `R5_GPU_CS_SUBMIT` overwrites another client's (or `app_server`'s) live `sJobs[]` entry, dropping its `syncs[]` signal list and hanging its fence/syncobj waiters until timeout, as well as losing watchdog tracking for that job.
- **Fix:** Move the `jobSlot` search to **after** `gpu_wait_room()` (and after the `gpu_gone`/`sResetting`/`gpu_ibs_mapped` re-checks), right before populating `sJobs[jobSlot]` (or reserve the slot before waiting and release it on error). Note: this does not alter any GFX9 ring sequence, registers, or firmware contract.
- **Same mistake elsewhere (Rule 5):** K2 (`gpu_bo_create()` across `gpu_unlock()` in `gpu_bo_fill()`).

---

### K10 — System-wide GPU denial of service via unprivileged exhaustion of the 16 global PASIDs
- **Severity:** High
- **Status:** Verified in code
- **Location:** `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3105-3141`; `distro/kernel/src/system/kernel/device_manager/devfs.cpp:264`
- **Path from program to damage:**
  1. `/dev/gpu/radeon_hd/0` is published `0666`.
  2. Every `open()` invokes `gpu_open()` (`r5_gpu_core.cpp:3105`), which calls `r5_pasid_alloc(&sPasids, 16)` (`r5_gpu_core.cpp:3120`).
  3. There is no per-uid or per-team limit on open render-node file descriptors, and no PASID reservation for `app_server` / root.
- **Concrete scenario:** A single unprivileged process calls `open("/dev/gpu/radeon_hd/0", O_RDWR)` 16 times and keeps the descriptors open. Every subsequent GPU client on the system — including `app_server` (if restarted) and all other users' Vulkan/OpenGL apps — fails with `B_NO_MEMORY`.
- **Fix:** Enforce a per-team / per-uid open-file cap (e.g., 4 per non-root team, matching `kFenceBlocks = 4`) and/or reserve PASID slots for `uid 0` (`app_server`), mirroring the `R5_SHARE_RESERVE` design already used for BO slots.
- **Same mistake elsewhere (Rule 5):** `sFenceTeams[32]` (`r5_gpu_core.cpp:3903`) and `sPrt[32]` (`r5_gpu_internal.h:30`) are similarly global fixed-size tables without per-user quotas.

---

### K11 — Unprivileged access to `R5_GPU_DEBUG_SWITCH` and `R5_GPU_LOG_REGS`
- **Severity:** Medium
- **Status:** Verified in code
- **Location:** `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3769-3790`; `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/r5_gpu.cpp:1643-1688`
- **Path from program to damage:**
  1. `R5_GPU_LOG_REGS` (`r5_gpu_core.cpp:3775-3790`) has neither a `geteuid() == 0` check nor a `gpu_selftest_enabled()` check. Any unprivileged user can call it in a tight loop to inspect hardware register state and flood kernel syslog (`dprintf`).
  2. `R5_GPU_DEBUG_SWITCH` (`r5_gpu_core.cpp:3769-3774` -> `radeon_hd/r5_gpu.cpp:1643-1688`) checks only `gpu_debug_enabled()`, not `geteuid() == 0`. Whenever `gpu_debug` is enabled in driver settings, any unprivileged user can toggle live VMID/HUB/TLB/deferred-reclaim switches and hold `sGpuLock` while polling with `snooze(1000)` for up to 5 seconds (`r5_gpu.cpp:1658-1663`), stalling all GPU clients.
- **Concrete scenario:** An unprivileged process spams `R5_GPU_LOG_REGS` to flood syslog, or (when `gpu_debug` is enabled) toggles live GPU memory-management switches and stalls `app_server` for 5 seconds per call via `R5_GPU_DEBUG_SWITCH`.
- **Fix:** Require `geteuid() == 0` in both `R5_GPU_DEBUG_SWITCH` and `R5_GPU_LOG_REGS`.
- **Same mistake elsewhere (Rule 5):** K8 (`arp_control()`).

---

### K12 — PTY slave granted `0620` with caller's primary group (`getgid()`)
- **Severity:** Medium
- **Status:** Verified in code
- **Location:** `distro/kernel/src/add-ons/kernel/drivers/pty/driver.cpp:446-447`
- **Path from program to damage:**
  1. When a terminal emulator calls `grantpt()`, `pty/driver.cpp:446-447` executes:
     ```cpp
     status_t status = devfs_set_device_owner(path, getuid(), getgid(),
         S_IRUSR | S_IWUSR | S_IWGRP);
     ```
  2. On systems where standard users share a primary group (e.g. `users`), `getgid()` is that shared group rather than a dedicated `tty` group.
- **Concrete scenario:** Any other standard user in the same primary group can open `/dev/tt/pX` with `O_WRONLY` and inject arbitrary escape sequences or output into the victim's active terminal session.
- **Fix:** Use mode `S_IRUSR | S_IWUSR` (`0600`) when setting ownership to `getuid():getgid()`, or assign the slave to a dedicated `tty` group if `0620` (`write`/`wall`) is desired.
- **Same mistake elsewhere (Rule 5):** Checked `devfs.cpp:kR5DeviceModes[]` — all seat devices already use `0600`.

---

### K13 — Start-address-only `IS_USER_ADDRESS()` checks instead of `is_user_address_range()` (ARM64 / RISC-V boundary hazard)
- **Severity:** Low (on AMD64 today due to the non-canonical hole; **Critical** on ARM64/RISC-V)
- **Status:** Verified in code
- **Location:**
  - `distro/kernel/src/system/kernel/cpu.cpp:485` (`_user_r5_get_power_info`)
  - `distro/kernel/src/system/kernel/device_manager/devfs.cpp:1082, 1098` (`r5_devfs_control`)
  - `distro/kernel/x86/r5_pstate.cpp:337` (`r5_pstate_control`)
  - `distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2voice.cpp:722, 763, 831`
  - `distro/kernel/src/add-ons/kernel/drivers/input/bluetooth_hid/Driver.cpp:136, 146, 235, 256, 262, 282, 301, 324, 327`
  - `distro/kernel/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.cpp:500, 568, 692`
  - `distro/kernel/src/add-ons/kernel/drivers/bus/usb/usb_raw.cpp:708, 749, 782, 858, 904, 958, 1022, 1076, 1159, 1257-1258, 1273, 1399`
- **Path from program to damage:** Each of these entry points checks only `IS_USER_ADDRESS(ptr)` for the start pointer and then calls `user_memcpy(ptr, ..., len)` (or vice versa). As `efi_vars.cpp:136` explicitly documents, ARM64 and RISC-V lack x86_64's non-canonical hole between user and kernel virtual address spaces, so a buffer starting near `USER_TOP` can cross into kernel space.
- **Concrete scenario:** On ARM64 or RISC-V, a caller passes `ptr = USER_TOP - 4` with `len = 64` to `_user_r5_get_power_info()` or `usb_raw`, passing `IS_USER_ADDRESS(ptr)` and reading/writing across the user/kernel boundary.
- **Fix:** Replace `IS_USER_ADDRESS(ptr)` with `is_user_address_range(ptr, len)` at all listed sites, matching `efi_vars.cpp` and `r5_gpu_core.cpp`.
- **Same mistake elsewhere (Rule 5):** All 7 files listed above.

---

### K14 — Defense-in-depth gaps in `bluetooth_hid/Driver.cpp`
- **Severity:** Low
- **Status:** Verified in code
- **Location:** `distro/kernel/src/add-ons/kernel/drivers/input/bluetooth_hid/Driver.cpp:167-169, 437-458`
- **Path from program to damage:**
  1. `bluetooth_hid_open()` checks `geteuid() != 0` when opening `R5_BTHID_CONTROL_NAME` (line 382), but `bluetooth_hid_control()` (line 437) does not re-check `geteuid() != 0`. If a root-opened fd is ever leaked/inherited by a non-root child, the child can inject synthetic HID input events.
  2. In `create_device()` (lines 159–169), if the final `user_memcpy(userBuffer, &request, sizeof(request))` fails at line 167, the newly created virtual HID device is left registered in `sDevices[id]` and published in devfs until the control fd closes.
- **Concrete scenario:** A leaked control fd allows non-root HID injection; a fault on the output copy-out leaks a virtual HID slot until close.
- **Fix:** Re-check `if (geteuid() != 0) return B_PERMISSION_DENIED;` in `bluetooth_hid_control()` when `cookie->handler == NULL` (as `efi_vars_control()` does), and roll back `remove_device_locked(request.id)` if the final `user_memcpy` fails in `create_device()`.
- **Same mistake elsewhere (Rule 5):** `efi_vars.cpp:307` already follows the correct pattern.

---

### K15 — Signed `bigtime_t` deadline overflow in GPU wait ioctls
- **Severity:** Low
- **Status:** Verified in code
- **Location:** `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:2828, 4296`
- **Path from program to damage:** `gpu_sync_wait_list()` (line 2828) and `gpu_wait_value()` (line 4296) compute `bigtime_t deadline = system_time() + (bigtime_t)timeoutUs;`. When `timeoutUs` is a large `uint64` (e.g., `UINT64_MAX`, commonly passed by Vulkan/RADV for infinite waits), `(bigtime_t)timeoutUs` is negative, so `deadline < now` immediately and the wait fails prematurely with `B_TIMED_OUT`.
- **Concrete scenario:** A Vulkan program waiting on a fence or timeline syncobj with `UINT64_MAX` timeout receives an immediate spurious `B_TIMED_OUT`.
- **Fix:** Clamp `timeoutUs` to `B_INFINITE_TIMEOUT - now` (or treat `timeoutUs >= (uint64)B_INFINITE_TIMEOUT` as `B_INFINITE_TIMEOUT`) before adding to `system_time()`.
- **Same mistake elsewhere (Rule 5):** Both `gpu_sync_wait_list()` (`r5_gpu_core.cpp:2828`) and `gpu_wait_value()` (`r5_gpu_core.cpp:4296`).

---

## 3. Verification Tests (Standard Account in QEMU)

After fixes are applied, run a small C/C++ regression test suite as an **unprivileged standard user** in QEMU to verify every Critical and High fix returns the expected error without crashing or corrupting state:

1. **K1 (`R5_GPU_SYNCOBJ_BATCH` query address check):** Open `/dev/gpu/radeon_hd/0`, create and signal 1 syncobj, call `R5_GPU_SYNCOBJ_BATCH` (`R5_GPU_SYNCOBJ_OP_QUERY`) with `in.points = 0xffffffff80000000ULL`. Expect `B_BAD_ADDRESS` (and no kernel crash/write).
2. **K2 (`R5_GPU_BO_CREATE` concurrent limit race):** Open `/dev/gpu/radeon_hd/0`, allocate `kMaxClientBo - 2` small BOs, spawn 8 threads racing `R5_GPU_BO_CREATE` in VRAM. Verify total succeeded handles never exceeds `kMaxClientBo` and closing the fd exits cleanly without heap corruption.
3. **K3 (`_kern_writev_port_etc` zero-fill check):** Create a port, send a message with one `iovec` of `iov_len = 0` and `bufferSize = 4096`, read it back with `read_port_etc()`, and assert all 4096 bytes are `0x00`.
4. **K4 & K8 (`ARP_SYSCALLS` address and privilege checks):**
   - Call `_kern_generic_syscall(ARP_SYSCALLS, ARP_GET_ENTRIES, (void*)0xffffffff80000000ULL, sizeof(arp_control))`. Expect `B_BAD_ADDRESS`.
   - Call `ARP_SET_ENTRY`, `ARP_DELETE_ENTRY`, `ARP_FLUSH_ENTRIES`, and `ARP_IGNORE_REPLIES` with a valid user buffer as non-root. Expect `B_NOT_ALLOWED` for all four.
5. **K5 (`dosfs_ioctl` user-buffer safety):** On a mounted FAT volume, open a directory and a file with a long filename. Call `ioctl(fd, FAT_IOCTL_DUMP_DIR, userBuf, sizeof(size_t))` (expect `B_NOT_ALLOWED` as non-root) and `ioctl(fd, FAT_IOCTL_GET_UTF16_LONGNAME, (void*)0xffffffff80000000ULL, 64)` (expect `B_BAD_ADDRESS`, no SMAP panic on valid `userBuf`).
6. **K6 (`radeon_hd` `device_ioctl` address check):** As the active seat user, open `/dev/graphics/radeon_hd_*` and call `B_GET_ACCELERANT_SIGNATURE`, `RADEON_GET_PRIVATE_DATA`, and `RADEON_GET_DEVICE_NAME` with `buffer = (void*)0xffffffff80000000ULL`. Expect `B_BAD_ADDRESS` for all three.
7. **K7 (Seat device mode reset on switch/logout):** As seat User A, `chmod 0666` a seat device (e.g. `/dev/graphics/*` or `/dev/joystick/*`). Switch seat owner via `R5_DEVFS_SET_SEAT_OWNER` to `0:0` or User B, then `stat()` the device and verify mode is `0600` and User A's `open()` fails with `B_PERMISSION_DENIED`.
8. **K9 (`gpu_submit` job-slot race):** Spawn multiple threads submitting valid no-op IBs with distinct syncobjs under ring saturation; verify every submitted syncobj signals cleanly and no waiter times out.
9. **K10 (PASID exhaustion cap):** As a non-root user, attempt to open `/dev/gpu/radeon_hd/0` 16 times in a loop. Verify the per-user cap rejects excess opens before all 16 global PASIDs are consumed, and a second user / `uid 0` can still open the device.
