# Security Audit: Network and Radio Input Parsing in R5

- **Scope:** Every R5-owned component and R5 modification (`SPDX-Snippet`) under `distro/` that reads, parses, or acts on untrusted data arriving over the LAN, Wi-Fi, Bluetooth, or from remote servers/printers.
- **Target commit:** `origin/main` @ `2c198eaef9` (`r5-operating-system/r5os`)
- **Date:** 2026-12-09
- **Mode:** Review only (no code modified).
- **Summary of findings:** **4 Critical**, **5 High**, **6 Medium**, **3 Low** (18 total, all verified in code).

---

## 1. Entry Points Inventory

| Area / Service | Transport / Port / Radio | Entry Point (`file:line`) | Runs As | What It Parses | Verdict |
|---|---|---|---|---|---|
| AirPlay Receiver (`airplay_server`) | TCP `0.0.0.0:7000`, `[::]:7000` + dynamic UDP RTP/CTL | `distro/airplay/AirPlayServer.cpp:535-620`, `433-531`, `167-183` | `uid 0` (root, via `data/launch/system`, `scripts/apply-airplay.py:151-155`) | RTSP/HTTP headers, `Apple-Challenge`, SDP (`rsaaeskey`, `aesiv`, `fmtp`), volume, RTP/ALAC/PCM audio | **N1, N2, N3, N10** |
| AirPlay Sender (`airplay_server`) | Outbound TCP RTSP + UDP RTP | `distro/airplay/AirPlaySender.cpp:219-253`, `296-335` | `uid 0` (inside `airplay_server`) | RTSP response headers, `Content-Length`, `Transport` `server_port=` | **N5** |
| mDNS Responder (`net_server` / `r5-mdns`) | UDP `0.0.0.0:5353`, `[::]:5353` (`224.0.0.251`, `ff02::fb`) | `distro/zeroconf/MdnsService.cpp:614-665`, `1034-1116` | `uid 0` (inside `net_server`) | mDNS DNS query names (`query_is_ours`, `decode_dns_name`, `skip_dns_name`) | **N13** |
| mDNS Client / `.local` Resolver (`libnetwork`) | UDP ephemeral -> `224.0.0.251:5353` / `[ff02::fb]:5353` | `distro/zeroconf/r5_mdns.c:272-353`, `357-404`, `545-617`, `824-877`; `distro/rest/src/system/libnetwork/netresolv/net/getaddrinfo.c:1248-1255` | Caller's uid (any app, `print_server`, `mount_server`, etc.) | DNS-SD PTR/SRV/TXT/A/AAAA records, compression pointers, `rp`/`pdl` TXT keys | **N6, N16** |
| Settings Discovery & Network pages | Local settings files only | `distro/settings/DiscoveryModule.cpp`, `distro/settings/NetworkPage.cpp` | User uid | Local config (does not parse mDNS replies directly) | **OK** |
| Bluetooth Classic HID Host (`bluetooth_server`) | L2CAP PSM `0x0011` (Control), `0x0013` (Interrupt) | `distro/bluetooth/server/HIDHost.cpp:115-164`, `404-431`, `482-529` | `uid 0` (`distro/bluetooth/launch/bluetooth:9-13`) | Incoming L2CAP connections, SDP HID report descriptor, HID input reports -> `/dev/input/...` | **N4** |
| Bluetooth LE SMP (`bluetooth_server`) | BLE L2CAP CID `0x0006` (SMP) | `distro/bluetooth/server/LEManagerSMP.cpp:117-224`, `228-301`, `533-569`; `distro/bluetooth/server/le_parse.h:188-207` | `uid 0` | SMP Pairing Response, Public Key, Confirm, Random, DHKey Check, Key Distribution PDUs | **N8** |
| Bluetooth LE Advertising & GATT (`bluetooth_server`) | BLE HCI LE Meta events, L2CAP CID `0x0004` (ATT) | `distro/bluetooth/server/le_parse.h:42-179, 227-286`; `distro/bluetooth/server/LEManagerGATT.cpp:87-365` | `uid 0` | LE Adv/Ext Adv reports, AD structures, ATT MTU/discovery/notifications, HID Report Map | **OK** (fuzz-tested bounds) |
| Bluetooth SDP Server (`bluetooth_server`) | L2CAP PSM `0x0001` | `distro/bluetooth/server/SDPServer.cpp:108-234`; `distro/bluetooth/server/SDPRecords.h` | `uid 0` | Incoming SDP Service Search / Attribute requests | **OK** (fuzz-tested, 30 s idle timeout) |
| Bluetooth SDP Client (`bluetooth_server`) | Outbound L2CAP PSM `0x0001` | `distro/bluetooth/server/SDPParse.h:68-292`; `distro/bluetooth/server/SDPClient.cpp:487-530` | `uid 0` | Remote SDP Service Search Attribute responses | **OK** (fuzz-tested bounds) |
| Bluetooth RFCOMM / HFP (`bluetooth_server`) | Outbound L2CAP PSM `0x0003` | `distro/bluetooth/server/RFCOMMMux.cpp:56-168, 389-450`; `distro/bluetooth/server/HFPGateway.cpp:278-357` | `uid 0` | RFCOMM framing/MCC/FCS, HFP AT command lines | **OK** |
| Bluetooth A2DP/AVDTP (`bluetooth_audio`) | L2CAP PSM `0x0019` (AVDTP), `0x0017` (AVCTP) | `distro/media/bluetooth_audio/A2DPSource.cpp:176-247, 404-418, 499-586` | `media_addon_server` uid | AVDTP/AVCTP signalling; checks `paired` and `encrypted` via `_LinkState()` | **OK** (protocol parsers in `a2dp_proto.h`: not checked line-by-line) |
| Bluetooth Kernel HCI Reassembly (`hci`) | USB/UART HCI transport -> kernel | `distro/kernel/src/add-ons/kernel/bluetooth/hci/hci_assemble.h:48-185` | Kernel (Ring 0) | HCI Event, ACL, SCO header lengths and reassembly | **OK** (fuzz-tested) |
| Bluetooth Kernel L2CAP / `btCoreData` | Kernel Bluetooth stack | `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.cpp`, `distro/kernel/src/add-ons/kernel/bluetooth/btCoreData/` | Kernel (Ring 0) | L2CAP signalling / ACL buffers | **not checked** (time-boxed; focused on R5 userland daemons and HCI assembly first) |
| SMB Filesystem (`smbfs` via `userlandfs`) | Outbound TCP `445` (SMB2/SMB3) | `distro/smb/src/add-ons/kernel/file_systems/smbfs/smbfs.cpp:535-558, 787-844, 1036-1080, 1122-1160`; `Connection.cpp:90-179` | `userlandfs` server uid | SMB2 directory entries, symlink reparse targets, stat/read/write replies | **N7, N14** |
| `libsmb2` (bundled third-party) | Outbound TCP `445` | `distro/smb/src/libs/libsmb2/*.c` | `userlandfs` server uid | SMB2/3 wire PDUs, NTLMSSP, ASN.1/SPNEGO, DCERPC | **not checked** (third-party library; only `smb2-cmd-read.c` and `smb2-cmd-query-directory.c` length checks spot-checked) |
| Network Shares (`mount_server`) | Local `BMessage` IPC + `fs_mount_volume` | `distro/smb/src/servers/mount/NetworkShares.cpp:354-517, 851-956` | `mount_server` uid | User-configured share fields, KeyStore lookup | **OK** (password kept out of mount args) |
| Printing: IPP/IPPS Transport & HTTP (`print_server`) | Outbound TCP `631`/`80`/`443` + TLS | `distro/rest/src/add-ons/print/transports/ipp/HttpURLConnection.cpp:275-358`, `IppContent.cpp:148-352`, `IppTls.cpp:25-97` | `uid 0` (`distro/print/launch/print_server:11-14`) | HTTP/1.1 status/headers/redirects, IPP binary attributes, TLS handshake | **N9, N11** |
| Printing: CUPS Browse Listener (`print_server`) | UDP `0.0.0.0:631` | `distro/rest/src/add-ons/print/transports/ipp/Ipp.cpp:64-160` | `uid 0` | Unauthenticated UDP 631 printer announcements | **N12** |
| Printing: Status Poller & AirPrint Cap (`print_server`) | Outbound IPP `Get-Printer-Attributes` | `distro/rest/src/servers/print/R5PrinterStatus.cpp:243-335`; `distro/print/airprint/AirPrintCap.cpp:88-263` | `uid 0` | IPP attributes -> flattened `BMessage` xattr -> paper/DPI/color caps | **N18** |
| Wi-Fi Driver (`mt7922wifi`) | 802.11 radio DMA RX rings -> `net80211` | `distro/network/wlan/mt7922wifi/dev/mtk/mtk_tx.c:458-841`, `mtk_dma.c`, `mtk_mcu.c` | Kernel (Ring 0) | DMA descriptors, MCU events, 802.11 management/data frames, beacon/probe IE bounds | **OK** |
| Wi-Fi Controller (`libr5wifi`) | `SIOCG80211` ioctl scan results | `distro/wifi/lib/WiFiController.cpp:383-414` | User uid | `ieee80211req_scan_result` TLV walk | **OK** |
| `wpa_supplicant` | EAPOL / 802.11 management frames | `distro/wpa_supplicant/` (build & patch scripts only) | `uid 0` | Upstream `wpa_supplicant` | **not checked** (upstream tarball not vendored in repo) |
| IPv6 SLAAC (`net_server`) | Raw ICMPv6 (`ff02::1`, `ff02::2`) | `distro/network/SLAACClient.cpp:959-1091, 1112-1239` | `uid 0` | ICMPv6 Router Advertisements (PIO, RDNSS, router lifetime/flags) | **N17** |
| IPv6 DHCPv6 (`net_server`) | UDP `[fe80::...]:546` (`ff02::1:2`) | `distro/network/DHCPv6Client.cpp:501-808` | `uid 0` | DHCPv6 Advertise/Reply options (Client/Server DUID, IA_NA, IA_ADDR, DNS) | **OK** |
| IPv6 DAD (`net_server`) | Raw ICMPv6 (`ff02::1`, solicited-node) | `distro/network/IPv6Dad.cpp:139-287`, `IPv6DadPacket.h` | `uid 0` | ICMPv6 NS/NA duplicate detection | **OK** |
| IPv4 DHCP Client (`net_server`) | UDP `68` / raw | `distro/rest/src/servers/net/DHCPClient.cpp` | `uid 0` | DHCPv4 options (R5 snippet adds hostname length cap `<= 255`) | **not checked** (full upstream Haiku DHCPv4 option parser not audited line-by-line) |
| Kernel Network Stack R5 Snippets | L2/L3/L4 RX paths | `distro/rest/src/add-ons/kernel/network/` (`arp.cpp`, `ipv4.cpp`, `ipv6.cpp`, `icmp6.cpp`, `tcp/TCPEndpoint.cpp`, `udp.cpp`) | Kernel (Ring 0) | ARP probe/announce, IPv4 header length check, TCP window shift div-by-zero guard | **OK** (R5 snippets are defensive fixes; full upstream Haiku stack not audited) |
| Update Service (`update_service`) | Outbound HTTPS (pinned cert + Ed25519) | `distro/update/server/Channel.cpp:168-583`, `Install.cpp:48-397`, `UpdateService.cpp` | `uid 0` | Pinned TLS cert, Ed25519-signed `channel.json`, `.hpkg` SHA-256 verification | **OK** (minor defense-in-depth note in **N18**) |
| Time / NTP (`Time --update`) | Outbound UDP `123` | `distro/rest/src/preferences/time/ntp.cpp:128-224` | User uid -> `r5_admin_set_clock()` | 48-byte NTPv3 reply -> system clock | **N15** |
| Aomi Browser Downloads | Outbound HTTP/HTTPS via `/bin/curl` | `distro/apps/aomi/AomiDownloads.cpp:183-287, 337-492, 524-550` | User uid | URL scheme check, `Content-Disposition` filename sanitization, curl invocation | **OK** (Servo/WebKit engines: **not checked**, third-party) |
| Mail (`POP3.cpp`, `mail_util.cpp`) | Outbound TCP `110`/`995` | `distro/mail/src/add-ons/mail_daemon/inbound_protocols/pop3/POP3.cpp`, `distro/mail/src/kits/mail/mail_util.cpp` | User uid (`mail_daemon`) | POP3 responses / MIME utilities | **not checked** (only checked for R5 snippets; no R5 network-parsing snippets found) |
| `libnetservices` / `libnetservices2` | HTTP/1.1 responses & cookies | `distro/rest/src/kits/network/libnetservices2/HttpParser.cpp`, `distro/network/src/kits/network/libnetservices/HttpRequest.cpp` | Caller's uid | HTTP status line, chunked/gzip decompression (64 MiB cap in R5 snippet) | **OK** (R5 snippets) |
| Sendan / Weather / Store (HaikuDepot) | N/A on `origin/main` | Not present under `distro/` on `origin/main` @ `2c198eaef9` | N/A | N/A | **not checked** (not merged to `origin/main`) |

### Default Listening Services in the Image

From `distro/rest/data/launch/user`, `distro/bluetooth/launch/bluetooth`, `distro/print/launch/print_server`, `scripts/apply-airplay.py`, and all `listen()`/`bind()` calls under `distro/`:

| Service | Interface / Address | Port / PSM | Protocol | User | Started By Default |
|---|---|---|---|---|---|
| `airplay_server` | `0.0.0.0`, `[::]` | TCP `7000`, dynamic UDP RTP/CTL | RTSP/HTTP + RTP | `uid 0` | Yes (`data/launch/system` via `scripts/apply-airplay.py:151-155`) |
| `net_server` (`r5-mdns`) | `0.0.0.0`, `[::]` (`224.0.0.251`, `ff02::fb`) | UDP `5353` | mDNS | `uid 0` | Yes (`data/launch/system`) |
| `net_server` (`SLAACClient` / `DHCPv6Client`) | Per-interface link-local | Raw ICMPv6, UDP `546` | NDP / DHCPv6 | `uid 0` | Yes (`data/launch/system`) |
| `bluetooth_server` (`SDPServer`) | `BDADDR_ANY` | L2CAP PSM `0x0001` | SDP | `uid 0` | Yes (`distro/bluetooth/launch/bluetooth`) |
| `bluetooth_server` (`HIDHost`) | `BDADDR_ANY` | L2CAP PSM `0x0011`, `0x0013` | HID Control/Interrupt | `uid 0` | Yes (`distro/bluetooth/launch/bluetooth`) |
| `bluetooth_audio` (`A2DPSource`) | `BDADDR_ANY` | L2CAP PSM `0x0019`, `0x0017` | AVDTP / AVCTP | `media_addon_server` | When Bluetooth audio node loads |
| `print_server` (`IPPPrinterRoster`) | `0.0.0.0` | UDP `631` | CUPS Browse | `uid 0` | When IPP transport add-on loads (`distro/print/launch/print_server` starts `print_server` at boot) |
| `sudo_server` | Local Unix socket only | Local path | Local IPC | `uid 0` | Yes (not network-exposed) |

---

## 2. Detailed Findings

### N1 — Stack Buffer Overflow in `airplay_server` (`apple_challenge`)
- **Severity:** **Critical**
- **Status:** Verified in code
- **Location:** `distro/airplay/AirPlayServer.cpp:262-296`, `474`, `486-488`; `scripts/apply-airplay.py:151-155`
- **Path from packet to damage:**
  1. `airplay_server` starts at boot as `uid 0` (`scripts/apply-airplay.py:151-155`) and listens on TCP `0.0.0.0:7000` and `[::]:7000` (`AirPlayServer.cpp:577-578`).
  2. `client_thread()` reads an RTSP/HTTP request into `char req[8192]` (`AirPlayServer.cpp:471, 481`) and extracts the `Apple-Challenge` header into `char challenge[128]` (`AirPlayServer.cpp:474, 486-487`).
  3. `apple_challenge()` (`AirPlayServer.cpp:263`) decodes `challenge` into `uint8_t chal[64]` (`AirPlayServer.cpp:265, 276`). An 88-character base64 header decodes to `nchal = 64` bytes.
  4. `memcpy(payload, chal, (size_t)nchal)` (`AirPlayServer.cpp:279`) fills all 64 bytes of `uint8_t payload[64]` (`poff = 64`).
  5. `getsockname()` appends 4 bytes (IPv4, lines `282-285`) or 16 bytes (IPv6, lines `286-290`) at `payload + poff`, writing past the end of `payload[64]` on the stack.
  6. `memcpy(payload + poff, mac, 6)` (`AirPlayServer.cpp:293`) writes 6 additional bytes past the end of `payload[64]` (10 bytes overflow on IPv4, 22 bytes overflow on IPv6), corrupting adjacent stack locals/saved frame state.
- **Concrete scenario:** An unauthenticated attacker on the same LAN connects to TCP port 7000 (even while the machine is at the Sign-in screen) and sends any RTSP request (e.g., `OPTIONS`) with an 88-character base64 `Apple-Challenge:` header, triggering a stack buffer overflow in the `uid 0` `airplay_server` process.
- **Fix:**
  - Reject any decoded challenge larger than 16 bytes (AirPlay 1 challenges are 16 bytes; enforce `nchal <= 16` or check `poff + addrLen + 6 <= sizeof(payload)` before every `memcpy`).
  - Move `airplay_server` out of `data/launch/system` (`uid 0`) into the signed-in user session (`data/launch/user`) and disable listening unless AirPlay receiving is enabled by the user.
  - **Same-mistake check:** Checked all `r5_b64_decode()` callers (`AirPlayServer.cpp:276, 324, 335`). Lines `324` and `335` decode into fixed buffers without appending additional bytes, so they do not overflow.

---

### N2 — Remote Stack and Heap Buffer Overflows in `airplay_server` ALAC Decoder
- **Severity:** **Critical**
- **Status:** Verified in code
- **Location:** `distro/airplay/AirPlayServer.cpp:337-345`, `distro/airplay/AirPlayPlayer.cpp:44-84, 153-201`, `distro/airplay/third_party/alac.c:79-89, 141-207, 401-423, 574-631, 711-805`
- **Path from packet to damage:**
  1. An unauthenticated LAN client sends `ANNOUNCE` with an SDP `a=fmtp:` line; `handle_announce()` parses 12 integers via `strtol` into `gSession.fmtp[0..11]` with no upper-bound validation (`AirPlayServer.cpp:337-346`).
  2. Client sends `SETUP` (opens UDP RTP socket) and `RECORD`, calling `AirPlayPlayer::Configure()` (`AirPlayServer.cpp:383`).
  3. `Configure()` checks only `frameSize <= 0` (`AirPlayPlayer.cpp:51`) and sets `fAlac->setinfo_max_samples_per_frame = (uint32_t)frameSize` (`AirPlayPlayer.cpp:72`), then calls `alac_allocate_buffers(fAlac)` (`AirPlayPlayer.cpp:83`).
  4. In `alac_allocate_buffers()` (`alac.c:79-89`), `alac->setinfo_max_samples_per_frame * 4` is 32-bit unsigned arithmetic: a `frameSize` of `0x40000001` wraps to `4` bytes, allocating 4-byte heap buffers (and `malloc` NULL returns are unchecked).
  5. When a UDP RTP packet arrives in `rtp_thread()` (`AirPlayServer.cpp:178-180`), `AirPlayPlayer::PushRtpPayload()` (`AirPlayPlayer.cpp:156, 179-181`) passes stack buffer `int16_t pcm[4096]` (8192 bytes) to `alac_decode_frame(fAlac, packet, pcm, &outsize)`.
  6. `alac_decode_frame()` (`alac.c:716, 750-756`) ignores the input `*outputsize` capacity completely. If the packet's `hassize` bit is 1, it reads a 32-bit `outputsamples = readbits(alac, 32)` directly from the packet, overwrites `*outputsize = outputsamples * alac->bytespersample`, and proceeds to write `outputsamples * 4` bytes into `pcm[4096]` on the stack (`deinterlace_16`, `alac.c:574-631`) and into the heap buffers (`alac.c:790, 794`).
  7. In `entropy_rice_decode()` (`alac.c:410-417`), `blockSize` is decoded from the packet and passed to `memset(&outputBuffer[outputCount + 1], 0, blockSize * sizeof(*outputBuffer))` without clamping to `outputSize - outputCount - 1`, causing an attacker-controlled heap overflow.
  8. `readbits_16()` / `readbit()` (`alac.c:141-207`) have no input buffer end check and read arbitrarily past `uint8_t packet[2048]` on the stack.
  9. Back in `AirPlayPlayer::PushRtpPayload()` (`AirPlayPlayer.cpp:181, 186-200`), `outBytes = outsize` is not clamped to `sizeof(pcm)`, causing `memcpy` to read past `pcm[4096]` into `fRing`.
- **Concrete scenario:** Any unauthenticated device on the LAN sends `ANNOUNCE` (with `fmtp[0] = 96` to select ALAC), `SETUP`, and `RECORD` to TCP port 7000, then sends a single crafted UDP packet to the returned `server_port` with `hassize=1` and a large `outputsamples` value (or a Rice zero-run `blockSize`), achieving arbitrary stack/heap memory corruption in `airplay_server` (`uid 0`).
- **Fix:**
  - Clamp `frameSize` in `AirPlayPlayer::Configure()` to a safe maximum (e.g., `<= 4096`, and `<= sizeof(pcm) / 4 = 2048` stereo 16-bit samples).
  - Replace the unmaintained 2005 `alac.c` with a bounds-checked ALAC decoder (e.g., Apple's reference ALAC or FFmpeg `libavcodec`), or audit and add strict input-end pointers to `readbits*()`, check `malloc` returns and overflow in `alac_allocate_buffers()`, verify `outputsamples <= alac->setinfo_max_samples_per_frame` and `outputsamples * bytespersample <= inOutCap`, and clamp `blockSize <= outputSize - outputCount - 1`.
  - Clamp `outBytes` in `AirPlayPlayer::PushRtpPayload()` to `sizeof(pcm)`.
  - **Same-mistake check:** No other copy of `alac.c` exists in `distro/`.

---

### N3 — Remote Use-After-Free and Thread Race on Global `gSession` in `airplay_server`
- **Severity:** **Critical**
- **Status:** Verified in code
- **Location:** `distro/airplay/AirPlayServer.cpp:57-58, 167-183, 353-419`; `distro/airplay/AirPlayPlayer.cpp:121-136, 153-201`
- **Path from packet to damage:**
  1. `listen_thread()` spawns a new `client_thread` per TCP connection (`AirPlayServer.cpp:612`), and all clients mutate a single global `gSession` (`AirPlayServer.cpp:57`).
  2. `handle_record()` (`AirPlayServer.cpp:382-391`) calls `gSession.player.Configure()` and spawns a new `rtp_thread` WITHOUT stopping or joining an already-running `gSession.rtpThread`.
  3. `rtp_thread()` (`AirPlayServer.cpp:178-180`) calls `session->player.PushRtpPayload(buf, (int)n)` WITHOUT holding `gSessionLock`, and `PushRtpPayload()` reads `fAlac` and `fRing` WITHOUT holding `fLock` (`AirPlayPlayer.cpp:161, 179-182`).
  4. When a second client sends `RECORD` (calling `Configure()` -> `Stop()`) or `TEARDOWN` (or `SETUP`, which closes `gSession.rtpSock` while `rtp_thread` polls it), `AirPlayPlayer::Stop()` (`AirPlayPlayer.cpp:128-133`) calls `alac_free(fAlac)` and `free(fRing)` while the first (now orphaned) `rtp_thread` is actively decoding into `fAlac` and writing to `fRing`.
- **Concrete scenario:** An unauthenticated LAN attacker opens two concurrent TCP connections to port 7000, starts RTP streaming on connection 1, and repeatedly sends `RECORD` / `TEARDOWN` on connection 2 while flooding UDP packets to `server_port`, triggering a heap use-after-free in `airplay_server` (`uid 0`).
- **Fix:**
  - Stop and join any existing `rtpThread` under `gSessionLock` before reconfiguring or tearing down `gSession`, or bind `Session` lifetime to a single active connection with a generation/refcount.
  - Hold `fLock` across `fAlac` and `fRing` lifetime in `AirPlayPlayer::PushRtpPayload()` and `Stop()`.
  - **Same-mistake check:** Checked `AirPlaySender.cpp` (`fLock` is held in `Stop()` at line 90, though `Start()` does not hold `fLock` while initializing `fAcc`/`fRecorder`).

---

### N4 — Unauthenticated Classic Bluetooth HID Keystroke/Mouse Injection and Session Exhaustion (`bluetooth_server`)
- **Severity:** **Critical**
- **Status:** Verified in code
- **Location:** `distro/bluetooth/server/HIDHost.cpp:404-431, 603-630, 634-683, 687-707`; `distro/bluetooth/launch/bluetooth:9-13`
- **Path from packet to damage:**
  1. `bluetooth_server` runs as `uid 0` from boot (`distro/bluetooth/launch/bluetooth:9-13`) and `HIDHost::Start()` listens on L2CAP PSM `0x0011` (HID Control) and `0x0013` (HID Interrupt) for `BDADDR_ANY` (`HIDHost.cpp:124-142`).
  2. When a paired Classic Bluetooth keyboard or mouse connects, `SDPClient` fetches its report descriptor after encryption and calls `HIDHost::DeviceReady()`, storing `session->descriptor` in `fSessions` (`HIDHost.cpp:250-256`).
  3. When that paired device later disconnects, `HIDHost::_CloseLocked()` (`HIDHost.cpp:687-707`) destroys the kernel HID device and closes the L2CAP sockets, but **does NOT clear `session->descriptor`**.
  4. Later, `HIDHost::_Listen()` (`HIDHost.cpp:404-431`) accepts incoming L2CAP connections on PSM `0x0011` and `0x0013` and calls `_FindOrAddLocked(peer.l2cap_bdaddr)` followed immediately by `_TryStartLocked(session)` **without verifying that the ACL link is paired and encrypted** (unlike `A2DPSource.cpp:499-586`, which checks `_LinkState(..., &paired, &connected, &encrypted)`).
  5. Because `session->descriptor` is still populated for the paired device's BD_ADDR, `_TryStartLocked()` (`HIDHost.cpp:634-683`) immediately registers the kernel HID device (`R5_BTHID_CREATE`) and spawns `_ReadThread()`, which forwards incoming L2CAP `kDataInput` packets directly to `ioctl(fControlNode, R5_BTHID_INPUT, &input)` (`HIDHost.cpp:504-519`).
  6. Separately, even if no HID device was ever paired, an unauthenticated attacker can connect from 64 spoofed BD_ADDRs to PSM `0x0011`/`0x0013`; `_Listen()` stores each `fd` in `fSessions` with no idle timeout and no reader thread (since `descriptor == NULL`), permanently exhausting all 64 slots (`HIDHost.cpp:603`) and blocking legitimate keyboards/mice until `bluetooth_server` restarts.
- **Concrete scenario:** A user pairs a Bluetooth Classic keyboard or mouse, then turns it off or walks away. An attacker in radio range spoofs that device's BD_ADDR and opens unencrypted L2CAP channels to PSM `0x0011` and `0x0013`. `bluetooth_server` (`uid 0`) accepts the channels, reuses the cached report descriptor, and injects attacker-chosen keystrokes into the active desktop (or Sign-in screen), achieving unauthenticated code execution as the logged-in user.
- **Fix:**
  - In `HIDHost::_Listen()`, before accepting a socket into `session->channel[index]`, query `BluetoothServer` / `LocalDeviceImpl` (just as `A2DPSource::_LinkState()` does) to verify the peer is paired AND `rd->encryption_enabled != 0` (with a short wait for Encryption Change if the link just came up, closing the socket if encryption does not activate).
  - Clear `session->descriptor` in `_CloseLocked()` or require fresh encryption confirmation on every reconnection before `_TryStartLocked()`.
  - Reject incoming L2CAP connections from unpaired BD_ADDRs immediately in `_Listen()` so unpaired devices cannot occupy `fSessions` slots.
  - **Same-mistake check:** Checked `A2DPSource.cpp:499-586` (already verifies `paired` and `encrypted` via `_LinkState()`), `LEManagerGATT.cpp` (only starts GATT after `_SMPFinish` / encrypted link), and `SDPServer.cpp` (SDP is intentionally unauthenticated per Bluetooth spec and serves only read-only fixed records).

---

### N5 — Stack Buffer Overflow in `AirPlaySender` (`rtsp_transact`)
- **Severity:** **High**
- **Status:** Verified in code
- **Location:** `distro/airplay/AirPlaySender.cpp:219-253`, `263`, `299`, `342`
- **Path from packet to damage:**
  1. When the user selects an AirPlay receiver in the tray, `airplay_server` (`uid 0`) calls `AirPlaySender::Start()` -> `_Announce()` (`char resp[2048]`, line `263`), `_Setup()` (`char resp[2048]`, line `299`), and `_Record()` (`char resp[1024]`, line `342`).
  2. Each calls `rtsp_transact(fRtsp, req, resp, sizeof(resp))` (`AirPlaySender.cpp:219`).
  3. `rtsp_transact()` parses `Content-Length` into `int content = atoi(clen)` (`AirPlaySender.cpp:238-239`).
  4. At lines `242-249`:
     ```cpp
     while (content > 0 && n + 1 < (int)cap) {
         ssize_t got = recv(sock, resp + n, content, 0);
     ```
     `recv()` is given `content` directly instead of `min(content, (int)cap - 1 - n)`.
  5. If the remote server (or a LAN attacker spoofing `_raop._tcp.local` via mDNS) sends `Content-Length: 4096` followed by 4096 bytes, `recv()` writes up to 4096 bytes into `resp + n` on the stack, overflowing `resp[2048]` (or `resp[1024]`) and writing `resp[n] = '\0'` out of bounds.
- **Concrete scenario:** A LAN attacker advertises a fake AirPlay speaker over mDNS (or hijacks a `.local` speaker via N6). When the user clicks it in the AirPlay menu, the attacker responds to `ANNOUNCE` with `Content-Length: 4096` and a 4096-byte body, overflowing the stack in `airplay_server` (`uid 0`).
- **Fix:**
  - Clamp the `recv()` length in `rtsp_transact()` to `(size_t)((int)cap - 1 - n)`, reject negative or oversized `Content-Length` values, and set `SO_RCVTIMEO` on `fRtsp`.
  - **Same-mistake check:** Checked `AirPlayServer.cpp:451` (`read_request` checks `if (content > 0 && n + content < cap)` — note integer overflow if `content` is near `INT_MAX`, so also clamp `content <= cap - 1 - n` there).

---

### N6 — mDNS `.local` Resolver Accepts Any A/AAAA Record Without Checking Owner Name or QR Bit
- **Severity:** **High**
- **Status:** Verified in code
- **Location:** `distro/zeroconf/r5_mdns.c:357-404`, `414-428`, `483-497`, `545-617`; `distro/rest/src/system/libnetwork/netresolv/net/getaddrinfo.c:1248-1255`
- **Path from packet to damage:**
  1. Any R5 application or system daemon resolving a `.local` hostname calls `getaddrinfo()` -> `r5_mdns_getaddrinfo()` (`getaddrinfo.c:1248-1249`).
  2. `mdns_query()` (`r5_mdns.c:286-348`) joins the mDNS multicast groups `224.0.0.251` and `ff02::fb` and collects up to 8 UDP packets arriving within `800 ms`.
  3. `foreach_rr()` (`r5_mdns.c:357-404`) does **not** check the DNS Response bit `(msg[2] & 0x80) != 0`.
  4. `parse_a_cb()` (`r5_mdns.c:414-428`) and `parse_aaaa_cb()` (`r5_mdns.c:483-497`) explicitly ignore `nameOff` (`(void)nameOff;`) and accept **every** A or AAAA record in the packet regardless of whether its owner name matches the queried `hostname`.
  5. Consequently, either an active LAN attacker broadcasting unsolicited A/AAAA packets (for any dummy name) or even benign unrelated mDNS traffic on the LAN causes `r5_mdns_getaddrinfo()` to return the wrong IP address.
- **Concrete scenario:** A LAN attacker periodically multicasts an mDNS packet containing an A record pointing to the attacker's IP. Every `.local` lookup on R5 (SMB shares, IPP/IPPS printers, AirPlay receivers, SSH/HTTP `.local` hosts) silently connects to the attacker instead of the intended host. Combined with N11 (blind IPPS cert acceptance) and N14 (optional SMB signing), this enables transparent MITM of print jobs and file shares.
- **Fix:**
  - In `foreach_rr()` (or in `parse_a_cb` / `parse_aaaa_cb`), require `(msg[2] & 0x80) != 0` (QR=1 response) and decode `nameOff` via `decode_dns_name()`, comparing it case-insensitively against the requested `hostname` (with trailing `.` normalized).
  - Verify `from` source port is `5353` (RFC 6762) and ignore packets with non-zero RCODE.
  - **Same-mistake check:** `browse_cb()` (`r5_mdns.c:736-803`) does decode `owner` and compares `strcasecmp(st->out[i].host, owner) == 0` for A records (line `799`), though `foreach_rr()` still lacks the QR=1 check for browse as well.

---

### N7 — SMB Client (`smbfs`) Forwards Unsanitized Server Filenames and Arbitrary Symlink Targets
- **Severity:** **High**
- **Status:** Verified in code
- **Location:** `distro/smb/src/add-ons/kernel/file_systems/smbfs/smbfs.cpp:535-558`, `1143-1155`
- **Path from packet to damage:**
  1. `smbfs_readdir()` (`smbfs.cpp:1143-1155`) iterates `smb2_readdir()` entries returned by a remote SMB server and passes `entry->name` directly to `sStatCache.Insert(...)` and FUSE `filler(buffer, entry->name, &st, 0)` without checking whether `entry->name` is empty or contains `/` or `\`.
  2. `smbfs_readlink()` (`smbfs.cpp:535-558`) copies the remote server's reparse-point symlink target (`request.data`) into `buffer`, converts `\` to `/`, and returns it verbatim — including absolute paths (`/boot/home/...`, `/boot/system/...`) and `../../../../` upward traversals.
- **Concrete scenario:** A user mounts an untrusted or MITM'd SMB share (e.g., via N6 + N14). The malicious server serves a directory containing a symlink pointing to `/boot/home/config/settings/...` or `../../../../boot/home/...`. Any local application, archiver, or backup/sync tool that reads or writes through the share following symlinks is redirected onto arbitrary local files on the R5 host.
- **Fix:**
  - In `smbfs_readdir()`, reject (skip) any `entry->name` that is empty, contains `/` or `\`, or contains control characters (only allow literal `"."` and `".."` as special entries).
  - In `smbfs_readlink()`, either reject absolute targets and relative targets whose normalized depth escapes the mount root (returning `EACCES`/`ENOENT`), or expose a mount option to disable symlinks (`nosymlinks`) by default.
  - **Same-mistake check:** Checked `smbfs.cpp:121-138` (`server_path`), `NetworkShares.cpp:428` (strips `/` from share display name), and `AomiDownloads.cpp:202-217` (`clean_name` properly strips `/` and rejects `.`/`..`).

---

### N8 — BLE SMP Allows 7-Byte Encryption Key Downgrade and Accepts Key Distribution Before Encryption
- **Severity:** **High**
- **Status:** Verified in code
- **Location:** `distro/bluetooth/server/LEManagerSMP.cpp:39`, `199-209`, `234-237`, `512`, `533-569`, `602`
- **Path from packet to damage:**
  1. `LEManagerSMP.cpp:39` sets `static const uint8 kMinimumKeySize = 7;`. In `_SMPPairingResponse()` (`LEManagerSMP.cpp:233-237`), any peer claiming `max_key_size = 7` is accepted, and `_SMPDHKeyCheck()` (`line 512`) / `_SMPFinish()` (`line 602`) zero-truncates the LTK/STK to 7 bytes (56 bits of entropy).
  2. In `_SMPReceived()` (`LEManagerSMP.cpp:199-209`), key distribution PDUs (`kSMPEncryptionInformation`, `kSMPCentralIdentification`, `kSMPIdentityInformation`, `kSMPIdentityAddress`, `kSMPSigningInformation`) are accepted while `link->smpState == Link::kSMPWaitEncryption` — **before** the HCI `Encryption Change` event confirms the link is encrypted.
  3. `_SMPKeyDistribution()` (`LEManagerSMP.cpp:533-569`) stores those keys into `link->bond` immediately; when `Encryption Change` later arrives, `_SMPEncrypted()` (`line 524`) sees `(keysReceived & keysExpected) == keysExpected` and calls `_SMPFinish()`, persisting keys that were received in plaintext.
- **Concrete scenario:** During BLE pairing with a keyboard or mouse, an active attacker in radio range downgrades the negotiated key size to 7 bytes (KNOB-class attack, feasible to brute-force) or injects plaintext key distribution PDUs before encryption is enabled, compromising the BLE link and enabling HID injection/eavesdropping.
- **Fix:**
  - Raise `kMinimumKeySize` to `16` (at least for LE Secure Connections and HID devices, matching BlueZ/Linux and Apple/Windows guidance for CVE-2019-9506).
  - Queue or reject key distribution PDUs received before `link->encrypted == true` (Core 6.0, Vol 3, Part H, 3.6); only process them once the controller has reported `Encryption Change` with encryption enabled.
  - **Same-mistake check:** Checked Classic Bluetooth encryption in `LocalDeviceImpl.cpp` (uses controller default key size; adding `HCI_CMD_READ_ENCRYPTION_KEY_SIZE` verification for Classic HID links is recommended as follow-up).

---

### N9 — IPP HTTP/1.1 Parser Stack Underflow, Unbounded Recursion, and Unchecked IPP Attribute Reads (`print_server`)
- **Severity:** **High**
- **Status:** Verified in code
- **Location:** `distro/rest/src/add-ons/print/transports/ipp/HttpURLConnection.cpp:286-302, 319-339`; `distro/rest/src/add-ons/print/transports/ipp/IppContent.cpp:31-37, 149-162, 337-352`
- **Path from packet to damage:**
  1. `print_server` runs as `uid 0` from boot (`distro/print/launch/print_server:11-14`) and periodically polls configured IPP printers via `R5PrinterStatus::_Poll()` -> `IppURLConnection` -> `HttpURLConnection::getResponse()`.
  2. In `HttpURLConnection::getResponse()` (`HttpURLConnection.cpp:286-290, 296-300`):
     ```cpp
     if (!is.getline(buffer, sizeof(buffer))) ...
     buffer[is.gcount() - 2] = '\0';
     ```
     If a malicious printer sends a bare `"\n"` (1 byte, `is.gcount() == 1`), `buffer[-1] = '\0'` writes 1 byte before `buffer` on the stack.
  3. In `HttpURLConnection::getResponse()` (`HttpURLConnection.cpp:320-336`), `HTTP_MOVED_TEMP` (302) recursively calls `action()` and `HTTP_CONTINUE` (100) recursively calls `getResponse()` with **no recursion limit**. A malicious printer sending repeated `HTTP/1.1 100 Continue\r\n\r\n` or `302` redirects exhausts the stack and crashes `print_server` (`uid 0`). Additionally, `HTTP_MOVED_TEMP` follows redirects to arbitrary hosts/ports/schemes without restriction (SSRF from `uid 0`).
  4. In `IppNamedAttribute::input()` (`IppContent.cpp:151-159`), `is.read(buffer, len)` does not check `is.gcount() == len` or `is.good()` before `buffer[len] = '\0'; name = buffer;`. A truncated response copies uninitialized heap memory from `print_server` into `name`, which `R5PrinterStatus::_Poll()` then flattens and writes to disk (`R5_PSRV_PRINTER_ATTR_IPP`).
  5. In `IppContent.cpp:31-37`, `readLength()` returns signed `short` (`int16`). Any 16-bit IPP length `>= 0x8000` becomes negative; `IppBooleanAttribute::input()` (`line 348`) passes negative `len` to `is.seekg(len, ios::cur)`, corrupting stream position.
- **Concrete scenario:** A malicious or spoofed IPP printer on the LAN responds to `print_server`'s 30-second status poll (or a print job) with either bare `"\n"` lines (stack underflow), repeated `HTTP/1.1 100 Continue` lines (stack-overflow crash of `print_server`), or a truncated IPP attribute (leaking uninitialized `print_server` heap memory into the printer's xattr).
- **Fix:**
  - In `HttpURLConnection.cpp`, strip trailing `\r` safely only when `gcount() >= 2 && buffer[gcount() - 2] == '\r'`; cap `HTTP_CONTINUE` and redirect iterations (e.g., max 5) iteratively instead of recursively, and restrict redirects to `ipp`/`ipps`/`http`/`https` on the same host (or disable redirects for IPP).
  - In `IppContent.cpp`, change `readLength()` to `uint16`, cap attribute name/value lengths (e.g., `<= 4096`), and check `is.gcount() == len` before using `buffer`.
  - **Same-mistake check:** Checked `IppContent.cpp` — `IppStringAttribute::input` and `IppNameWithLanguageAttribute::input` use the same `readLength()` + `new char[len + 1]` + unchecked `is.read()` pattern and must all be fixed together.

---

### N10 — Unauthenticated `airplay_server` (`uid 0`) Allows LAN Audio Hijack and Thread Exhaustion
- **Severity:** **Medium**
- **Status:** Verified in code
- **Location:** `distro/airplay/AirPlayServer.cpp:423-430, 433-464, 535-620`; `scripts/apply-airplay.py:151-155`
- **Path from packet to damage:**
  1. `airplay_server` runs as `uid 0` from boot and binds `0.0.0.0:7000` and `[::]:7000` with no authentication, pairing, or user prompt.
  2. Any host on the LAN can send `ANNOUNCE` + `SETUP` + `RECORD` + `SET_PARAMETER` (`volume: 0`) to play arbitrary audio at full volume through the user's speakers (including unencrypted PCM when `fmtp[0] == 0`), even before anyone signs in.
  3. `listen_thread()` (`AirPlayServer.cpp:609-618`) spawns an unbounded number of `client_thread`s (one per accepted TCP connection), and `read_request()` (`AirPlayServer.cpp:438-462`) has no `SO_RCVTIMEO` timeout, allowing a trivial slowloris / thread-exhaustion DoS against `airplay_server`.
  4. In `read_request()` (`AirPlayServer.cpp:451`), if `content >= cap - n`, the body is silently skipped without draining or closing the socket, desynchronizing the RTSP stream.
- **Concrete scenario:** Anyone on a shared Wi-Fi network (cafe, office, school) opens hundreds of idle TCP connections to port 7000 to exhaust threads/FDs in `airplay_server` (`uid 0`), or streams loud audio directly to the laptop's speakers without consent.
- **Fix:**
  - Run `airplay_server` as the logged-in user (not `uid 0`), make receiving opt-in in Settings, cap concurrent client connections (e.g., 4), set `SO_RCVTIMEO` on accepted sockets, and close the connection when `Content-Length` exceeds the maximum allowed body size.
  - **Same-mistake check:** Checked `SDPServer.cpp` (single client at a time with 30 s idle timeout — OK).

---

### N11 — Blind TLS Certificate Acceptance for `ipps://` / `https://` Printers
- **Severity:** **Medium**
- **Status:** Verified in code
- **Location:** `distro/rest/src/add-ons/print/transports/ipp/IppTls.cpp:25-39`
- **Path from packet to damage:**
  1. `HttpURLConnection::connect()` (`HttpURLConnection.cpp:167-171`) calls `ipp_tls_connect()` for `ipps://` and `https://` URLs.
  2. `PrinterSecureSocket::CertificateVerificationFailed()` (`IppTls.cpp:35-38`) unconditionally returns `true`, accepting any self-signed, expired, wrong-hostname, or attacker-generated certificate without verification or pinning.
- **Concrete scenario:** Combined with N6 (mDNS `.local` spoofing) or ARP spoofing on a LAN, an attacker intercepts `ipps://` connections with any self-signed certificate and silently reads every document the user prints.
- **Fix:**
  - Implement Trust-On-First-Use (TOFU) certificate fingerprint pinning when a printer is added (storing the SHA-256 leaf cert fingerprint in the printer's attributes) and reject certificate changes on subsequent jobs unless the user explicitly approves.
  - **Same-mistake check:** Checked `distro/update/server/Channel.cpp:274-286, 449-455` (`PinnedListener` properly verifies the exact pinned certificate and rejects non-pinned certs — OK).

---

### N12 — Unauthenticated UDP 631 CUPS-Browse Listener in `print_server` (`uid 0`) Has Unbounded Map and Data Race
- **Severity:** **Medium**
- **Status:** Verified in code
- **Location:** `distro/rest/src/add-ons/print/transports/ipp/Ipp.cpp:64-160`
- **Path from packet to damage:**
  1. When `print_server` (`uid 0`) loads the `IPP` transport add-on, `gRoster` binds UDP `INADDR_ANY:631` (`Ipp.cpp:74`) and starts `IPPListener`.
  2. `IPPPrinterRoster::Listen()` (`Ipp.cpp:103-135`) inserts a `new IPPPrinter(uri, type)` into `fPrinters` for every unique URI string received over UDP 631, with **no entry cap**, **no expiry**, and **no mutex**.
  3. `IPPPrinterRoster::ListPorts()` (`Ipp.cpp:142-160`) iterates `fPrinters` from another thread without any lock, racing with `fPrinters.Put()` rehashing in `Listen()`.
- **Concrete scenario:** A LAN attacker floods UDP port 631 with spoofed packets containing unique 1000-byte URIs, exhausting `print_server` (`uid 0`) memory and risking a use-after-free / crash if `ListPorts()` is called concurrently while `HashMap` rehashes.
- **Fix:**
  - Remove legacy CUPS UDP 631 browsing (R5 already uses mDNS/DNS-SD in `list_transport_ports()` at `Ipp.cpp:215-237`), or guard `fPrinters` with a `BLocker`, cap entries (e.g., 64), and validate URI schemes (`ipp://`/`ipps://`).
  - **Same-mistake check:** Checked `r5_mdns.c:718` (`find_or_add` caps services at `st->max = R5_MDNS_MAX_SERVICES = 32` — OK).

---

### N13 — Unthrottled mDNS Multicast Amplification and CPU DoS in `net_server` (`uid 0`)
- **Severity:** **Medium**
- **Status:** Verified in code
- **Location:** `distro/zeroconf/MdnsService.cpp:557-609`, `1100-1115`
- **Path from packet to damage:**
  1. `mdns_thread()` runs inside `net_server` (`uid 0`) listening on UDP 5353 (IPv4 and IPv6).
  2. For every incoming packet matching `query_is_ours()` (`MdnsService.cpp:1109`), it immediately calls `build_response()` (~500–900 bytes of A, AAAA, RAOP, AirPlay, SSH/FTP records) and `send_announce()` to **every** joined IPv4 and IPv6 interface (`MdnsService.cpp:866-909`) with zero rate limiting (violating RFC 6762 §6 per-second multicast response suppression).
  3. Every incoming packet also invokes `first_mac()` (in `query_is_ours()`) and `collect_ipv4()`/`collect_ipv6()` (in `build_response()`), iterating `BNetworkRoster` repeatedly.
- **Concrete scenario:** A LAN attacker sends a stream of tiny ~32-byte mDNS queries for `_airplay._tcp.local` to `224.0.0.251:5353`, causing `net_server` (`uid 0`) to amplify traffic ~20–30x across all interfaces and burn CPU enumerating network interfaces.
- **Fix:**
  - Enforce RFC 6762 §6 minimum 1-second cooldown between multicast responses for the same records, and cache interface addresses/MAC (already watched by `MdnsWatcher`).
  - **Same-mistake check:** Checked `SLAACClient.cpp` (only sends RS on a timer, never replies to incoming packets — OK).

---

### N14 — SMB2 Signing Not Required and Unbounded Extension MIME Cache in `smbfs`
- **Severity:** **Medium**
- **Status:** Verified in code
- **Location:** `distro/smb/src/add-ons/kernel/file_systems/smbfs/Connection.cpp:105`; `distro/smb/src/add-ons/kernel/file_systems/smbfs/smbfs.cpp:1053, 1077`
- **Path from packet to damage:**
  1. `Connection::EnsureConnected()` (`Connection.cpp:105`) sets `SMB2_NEGOTIATE_SIGNING_ENABLED` (opportunistic) rather than `SMB2_NEGOTIATE_SIGNING_REQUIRED`, and `encrypt` defaults to `false` (`NetworkShares.cpp:100`). A LAN MITM can strip signing and tamper with SMB2 payloads in transit.
  2. `mime_type_for()` (`smbfs.cpp:1052-1079`) inserts every unique file extension seen on the share into `static std::map<std::string, std::string> sTypes` with no upper bound. A malicious server returning directories with hundreds of thousands of unique extensions exhausts `userlandfs` memory.
- **Concrete scenario:** A LAN MITM (e.g., via N6) intercepts an SMB mount, disables signing during negotiation, and modifies files read by the user; or serves a directory with unique long extensions to exhaust memory.
- **Fix:**
  - Require SMB2/3 signing (`SMB2_NEGOTIATE_SIGNING_REQUIRED`) for authenticated (non-guest) mounts, and cap `sTypes` (e.g., 1024 entries with eviction) and extension length (e.g., `<= 32` chars).
  - **Same-mistake check:** Checked `StatCache.cpp` (not checked for max entries; verify cap when fixing `sTypes`).

---

### N15 — Unauthenticated NTP Client Does Not Validate Reply Source, Mode, Stratum, or Originate Timestamp
- **Severity:** **Medium**
- **Status:** Verified in code
- **Location:** `distro/rest/src/preferences/time/ntp.cpp:154-223`
- **Path from packet to damage:**
  1. `Time --update` runs automatically on `network_available` if enabled (`distro/rest/data/launch/user:71-75`).
  2. `ntp_update_time()` (`ntp.cpp:156-208`) opens an unconnected UDP socket, sends an NTPv3 request, and calls `recvfrom(connection, ..., &address.SockAddr(), &addressSize)` — overwriting `address` with whatever sender replied.
  3. It does not check that the reply came from the queried IP/port 123, does not check `message.mode == MODE_SERVER` or `message.stratum > 0`, and does not check that `message.originate_timestamp` matches the transmitted timestamp.
  4. It passes the received timestamp straight to `r5_admin_set_clock(now)` (`ntp.cpp:221`).
- **Concrete scenario:** An attacker on the LAN spoofs a single 48-byte UDP packet to the ephemeral port (or MITMs UDP 123) to set R5's system clock to the past or far future, invalidating TLS certificate expiration checks or making expired certificates appear valid.
- **Fix:**
  - `connect()` the UDP socket to the resolved server address before `send()`/`recv()`, record a random 64-bit transmit timestamp nonce and require `originate_timestamp` to match it, verify `mode == MODE_SERVER` and `stratum >= 1 && stratum <= 15`, and reject implausible clock jumps without user confirmation (or support NTS).
  - **Same-mistake check:** No other NTP client exists in `distro/`.

---

### N16 — Unsanitized mDNS `rp` / `host` in Synthesized IPP URI and 16-bit RR Count Wrap
- **Severity:** **Low**
- **Status:** Verified in code
- **Location:** `distro/zeroconf/r5_mdns.c:381`, `750-794`, `808-820`
- **Path from packet to damage:**
  1. `browse_cb()` (`r5_mdns.c:762-764, 784-791`) copies SRV `host` and TXT `rp` into `svc->uri` via `snprintf(svc->uri, sizeof(svc->uri), "%s://%s:%u/%s", ...)`. Neither `host` nor `rp` is validated for URL metacharacters (`@`, `?`, `#`, whitespace, `\r\n`, `..`). A crafted `rp` containing `\r\n` can inject HTTP headers in `HttpURLConnection::setRequest()` (`HttpURLConnection.cpp:252`: `os << __method << ' ' << url.Path() << " HTTP/1.1\r\n"`).
  2. `foreach_rr()` (`r5_mdns.c:381`) computes `total = (uint16_t)(an + ns + ar);`, which wraps modulo 65536 if the sum exceeds 65535.
- **Concrete scenario:** A malicious LAN host advertises a printer over mDNS with an `rp` TXT value containing `\r\n` or `@attacker:631`, smuggling HTTP headers when `print_server` queries the printer.
- **Fix:**
  - Validate `svc->host` (DNS hostname characters only) and `rp` (reject control chars `\r`, `\n`, spaces, `..`, `@`, `?`, `#`), and use `uint32_t total = (uint32_t)an + ns + ar;` in `foreach_rr()`.
  - **Same-mistake check:** `MdnsService.cpp` does not synthesize URLs from incoming packets.

---

### N17 — IPv6 SLAAC RDNSS Ignores Lifetime and Does Not Validate DNS Addresses
- **Severity:** **Low**
- **Status:** Verified in code
- **Location:** `distro/network/SLAACClient.cpp:1061-1074`
- **Path from packet to damage:**
  1. `SLAACClient::_ApplyAdvert()` parses RDNSS option (type 25) by skipping straight to `option + 8`, ignoring the 32-bit lifetime at `option + 4` (RFC 8106 §5.1: `lifetime == 0` means withdraw, not install).
  2. Unlike `DHCPv6Client.cpp:165-174` (`valid_dns_address()`), `SLAACClient` does not reject `::`, `::1`, multicast, or v4-mapped addresses before sending `kMsgConfigureResolver` to `net_server`.
- **Concrete scenario:** A rogue or misconfigured IPv6 router on the LAN sends an RA with RDNSS `lifetime = 0` or `::1` / multicast address, polluting `/etc/resolv.conf` and breaking DNS resolution.
- **Fix:**
  - Read the RDNSS lifetime at `option + 4` (ignore/withdraw when 0) and apply the same `valid_dns_address()` filter used in `DHCPv6Client.cpp:165`.
  - **Same-mistake check:** `DHCPv6Client.cpp:646` already calls `valid_dns_address()` — OK.

---

### N18 — Unbounded IPP Attribute Disk Write in `R5PrinterStatus` and Unvalidated `build_id` Filename Characters in `update_service`
- **Severity:** **Low**
- **Status:** Verified in code
- **Location:** `distro/rest/src/servers/print/R5PrinterStatus.cpp:315-321`; `distro/update/server/Channel.cpp:519, 531-532`; `distro/update/server/Install.cpp:273`
- **Path from packet to damage:**
  1. `R5PrinterStatus::_Poll()` (`R5PrinterStatus.cpp:315-321`) allocates `new char[size]` and writes the entire flattened `BMessage` of IPP attributes to `R5_PSRV_PRINTER_ATTR_IPP` with no upper size limit (whereas `AirPrintCap.cpp:99` only reads up to 1 MiB). A malicious printer returning a multi-megabyte IPP response can exhaust RAM or BFS xattr storage in `print_server` (`uid 0`).
  2. In `update_service`, `Channel.cpp:531-532` checks `list.buildId.Length() <= 128` but does not restrict characters; `Install.cpp:273` uses `plan.buildId` in a filename (`%s-%s.hpkg`). Because `channel.json` is Ed25519-signed before parsing (`Channel.cpp:498`), an untrusted network attacker cannot reach this, but restricting `buildId` to `[A-Za-z0-9._-]` is good defense-in-depth.
- **Concrete scenario:** A malicious IPP printer responds to `Get-Printer-Attributes` with thousands of huge keyword/text attributes, causing `print_server` (`uid 0`) to allocate and write an unbounded xattr.
- **Fix:**
  - Cap `ipp.FlattenedSize()` (e.g., `<= 256 * 1024`) in `R5PrinterStatus::_Poll()` and cap total IPP response body size in `IppURLConnection`.
  - Validate `list.buildId` characters in `Channel.cpp:531` (alphanumeric, `-`, `_`, `.` only, no `/` or `..`).

---

## 3. Recommended Verification Tests for Critical & High Fixes

| Finding(s) | Test Description | Environment Required |
|---|---|---|
| **N1, N2, N3, N5** (`airplay_server`) | Host unit/fuzz harness (ASan + UBSan) feeding: (a) 88-char base64 `Apple-Challenge` to `apple_challenge()`, (b) `fmtp[1] = 0x40000001` and `hassize=1, outputsamples=0x10000` to `AirPlayPlayer::PushRtpPayload()`, (c) concurrent `RECORD`/`TEARDOWN` + RTP packets, (d) RTSP reply with `Content-Length: 4096` to `rtsp_transact()`. Follow with an end-to-end negative test from a second host on the LAN. | Unit/ASan on host + **Real LAN (VirtualBox bridged)** for live `airplay_server` TCP:7000 + UDP RTP test (QEMU usernet cannot accept inbound LAN connections without port-forwarding and does not exercise mDNS multicast). |
| **N4, N8** (`bluetooth_server`) | (a) Unit test for `HIDHost::_Listen()` verifying unpaired or unencrypted peer connections are rejected and `session->descriptor` is cleared on disconnect; (b) unit test for `LEManagerSMP` verifying `keySize < 16` fails with `kSMPEncryptionKeySize` and pre-encryption key distribution PDUs are rejected; (c) live test with a real Bluetooth controller attempting unencrypted L2CAP PSM `0x0011`/`0x0013` reconnect after a paired keyboard disconnects. | Host unit tests + **Real Bluetooth radio** (two physical BT adapters / hardware test setup) for live L2CAP/SMP verification. |
| **N6** (`r5_mdns.c`) | Host unit test feeding `r5_mdns.c` a query packet (`QR=0`) and a response packet with mismatched owner name (`other.local`) to verify `parse_a_cb`/`parse_aaaa_cb` reject both; live LAN test with a second machine multicasting unrelated A records while R5 resolves `target.local`. | Host unit test + **Real LAN (VirtualBox bridged)** (QEMU usernet does not forward LAN multicast `224.0.0.251`). |
| **N7** (`smbfs`) | Unit test / local Samba test server returning filenames containing `/` and symlinks pointing to `/boot/system/settings` and `../../../../etc`, verifying `smbfs_readdir()` skips invalid names and `smbfs_readlink()` rejects escaping targets. | **VirtualBox bridged** or local Samba on host reachable over VirtualBox host-only/bridged network. |
| **N9** (`print_server` IPP) | Host unit test (ASan) feeding `HttpURLConnection` bare `"\n"` lines, 100x `HTTP/1.1 100 Continue`, redirect loops, and feeding `IppContent` truncated strings and `len = 0x8000`; live test against a mock Python IPP server on the LAN. | Host unit/ASan test + **VirtualBox bridged** (or host-only) mock IPP server. |
