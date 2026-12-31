# Intel Wi-Fi: R5's code next to Haiku's and OpenBSD's

30 Dec 2026, r5os#6328. This is the comparison that the Haiku merge of 27 Dec (r5os#6376) left for its own round.

**The result in short.** R5's copies now have everything from Haiku's new version, and R5's own work on top. Two repairs that OpenBSD made on 26 Dec, and that Haiku does not have yet, are in too. The image gets newer Intel firmware, and Wi-Fi 6 is on for a card that says it can do it (both decided by the owner on 30 Dec). On 31 Dec 2026 it ran on one Intel card (`hw rev 0x350`, firmware 77), which joined with Wi-Fi 6 at 160 MHz in four starts out of four. Other cards were not tried.

## What was compared

| Name here | Files | Version |
|---|---|---|
| R5 before | `distro/rest/src/libs/compat/openbsd_wlan/net80211/`, `distro/rest/.../wlan/iaxwifi200/dev/pci/` | `main` at `aa195a4997` |
| Old Haiku | the same files, before the merge of 27 Dec | iwx 1.198 |
| New Haiku | the same files under `haiku/` | `fedd18f`, `ba3547a`, `9b8a2c8` and the sync behind them: iwx 1.230, `ieee80211_input.c` 1.266, `ieee80211_node.c` 1.218 |
| OpenBSD | `openbsd/src` on GitHub, 30 Dec 2026 | iwx 1.230, `ieee80211_input.c` 1.267, `ieee80211_node.c` 1.220 |

Old Haiku is the common base, so for every line it is known who changed it. The rule was:

- R5 did not change it: the new version, unless it is wrong.
- R5 changed it: R5's version stays, unless the other one is shown to be better.
- Both have the same: Haiku's text, so the next merge is smaller.

The files of the stack that R5 has no copy of (`ieee80211_crypto*.c`, `ieee80211_pae_*.c`, `ieee80211_ra*.c`) already come from new Haiku.

"Proof" says where a choice comes from: **test** is a run of `scripts/test-wifi-openbsd.sh`, **source** is reading the code of both sides.

## Memory and lengths from the air

These come first. The access point, or somebody who acts like one, decides what is in these frames.

| Part | R5 before | Haiku or OpenBSD | Chosen | Proof |
|---|---|---|---|---|
| `ieee80211_input_ba()`, `ieee80211_input_ba_flush()`, `ieee80211_ba_move_window()`: frames that waited for their turn | Goes on after a frame that ends the connection, and starts the gap timer again. Joining the next network then wipes the memory that timer is in | Takes the frame out first, holds the node, and stops when the agreement is gone | Haiku | test: `disassociation` fails on R5 before. With random frames R5 before jumps to address 0 from that timer; in the kernel that is a crash |
| `ieee80211_ba_del()`: end of a connection | Leaves the reorder buffer and its frames in memory | New Haiku has the same fault. OpenBSD repaired it on 26 Dec (`f7a55a1bdf55`) | OpenBSD | test: `disassociation` loses 3072 bytes with R5 before, and lost the same with new Haiku's code |
| `ieee80211_recv_addba_req()`: no memory for the buffer | The agreement stays "requested", and the access point gets no answer for that kind of traffic until the connection ends | New Haiku the same. OpenBSD repaired it on 26 Dec (`4e8c66288ad4`) | OpenBSD | source |
| `ieee80211_input_hwdecrypt()`: a frame is refused | Forgets to free the frame | Frees it on every way out | Haiku | test: `decryption` loses 2304 bytes per replayed frame on R5 before |
| `ieee80211_amsdu_decap()`: a packet of packets | Loses the rest on an error, and goes on after the connection ended | Frees it, holds the node, drops the rest | Haiku | source; `aggregates` passes on both |
| `ieee80211_add_ess()`: saving a network again with wrong ciphers | Frees an entry that is still in the list | Frees only an entry it made itself | Haiku | source; `networks` passes on both |
| `ieee80211_setup_htop()` | Reads the second half of the HT operation from the wrong bytes | Reads bytes 4 and 5 | Haiku | source |
| `ieee80211_40mhz_valid_secondary_below()` | Signed type for a channel number | `uint8_t` | Haiku | source |
| HE capabilities (Wi-Fi 6), the PPE table | Checks each length before it reads, keeps the raw element | Reads less, does not keep the table | R5 | test: `he`, 352 checks |
| HE capabilities of the last beacon | Cleared before each beacon is read | Not cleared | R5 | source |
| Channel list from the firmware (the MCC answer) | Reads the layout of version 4 only, with the length checked against the number of channels | The same, refuses version 8 and newer, and reads every answer with that one layout | Haiku, corrected | A firmware file that does not name its version counted as 99, so as too new. It counts as old now. All 15 files in the image name version 5 or 6, so none was refused |
| Firmware file: more capability words than the driver has room for | Reads no further and starts anyway | Refuses the file. It has room for 5 words now, it was 4 | Haiku | All 15 firmware files in the image's package have 4 words, so none is refused |
| `wlan_control()`: addresses and lengths from programs | Checked | Address check only | R5 | source |

`ieee80211_pae_input.c` (key messages), the TKIP check and the search in the channel table have repairs too. R5 has no copy of those files, so they are in since the merge.

## The stack: behaviour

| Part | R5 before | Haiku or OpenBSD | Chosen | Why |
|---|---|---|---|---|
| 160 MHz (Wi-Fi 5) | No | Yes, with the rules of table 9-314 of 802.11-2024 | Haiku | test: `width` |
| Wi-Fi 5 | Also asked for on 2.4 GHz | Only on 5 GHz channels that allow it | Haiku | The standard has it on 5 GHz only |
| Channel switch announced by the access point | Ignored | A beacon that announces one is not used to join, and the driver handles the rest | Haiku | source |
| Probe request | Tested the HT capabilities before it added the VHT ones | Tests the right ones | Haiku | source |
| Power save per kind of traffic (uAPSD) | No | Yes | Haiku | source |
| 2.4 GHz protection with a Wi-Fi 6 mode | Not handled | Handled | Haiku | source |
| Element 36 "supported channels", flag `0x40` | Wrong numbers | The numbers of the standard | Haiku | OpenBSD `9760210ebc19` |
| WPA with 802.1X and SHA-256 in the list of networks | Tests the wrong constant | Right one | Haiku | OpenBSD `0b38266f65ea` |
| Join (`SIOCS80211JOIN`) | Whole WPA setting in one call | Adds the network first, then resets | Both | Haiku's order, R5's settings |
| Wi-Fi 6 rates in `ifconfig` | Numbered to fit FreeBSD's media word | `IFM_IEEE80211_HE_MCS0` is 106 | R5 | The field for it is 5 bits, `IFM_TMASK` `0x1f`: 106 does not fit |
| Wi-Fi 6 in the association request | Only when the access point has it | Always | R5 | Nothing to gain for an older access point |
| Roaming, scan without joining, a pause in scanning, a goodbye from another access point, the rate for programs, the watchdog, sleep | Yes | Not there | R5 | |
| WPA3 | No | New Haiku: `ieee80211_sae.c` is there but is not compiled. OpenBSD: complete since 6 Dec | **Not taken** | See below |

## The driver, `iaxwifi200`

| Part | R5 before | New Haiku (the same as OpenBSD) | Chosen | Why |
|---|---|---|---|---|
| Power save | Off | On, level 3 | Haiku | Linux has it on too, unless its power scheme is "always on". **New on this hardware**, so it is on the test card |
| Newer firmware commands: scan 17, station 2, alive 7, statistics | No | Yes | Haiku | Needed by newer firmware. The table under "Firmware" says which file uses what |
| Wi-Fi 7 cards `0x7740`, `0x4d40` (Bz) | No | Yes, only with radio type GF | Haiku, corrected | Haiku has the check on the radio in `iwx_match()`, which only OpenBSD compiles. R5 has it in `iwx_attach()`. The firmware for them is in the package now (`iwx-bz-b0-gf-a0-100`) |
| Name of the firmware for `ma` cards | `iwx-ma-a0-hr-b0-83` | Version 89 | Haiku | R5's own firmware package has 89. Intel never published a file for `ma-a0-fm-a0`, so the driver no longer claims a card with that radio |
| Two antennas (MIMO), STBC, longer packets | Assumed | Only when card and firmware have it | Haiku, also for R5's Wi-Fi 6 rates | source |
| Channel context | Kept | Added when it joins, removed when it leaves | Haiku | source |
| Width of the channel | Changed at once | Rates down before the channel gets narrower, up after it gets wider | Haiku | source |
| Reorder buffer | Own timer, and a way around old numbers | Both gone. The driver still puts the frames in order, and the firmware says how far it may go (NSSN) and which frames are old or double. The stack skips its own reordering for these frames | Haiku | source |
| Errors of newer cards (`SW_ERR_V2`), a failed channel switch | Not seen | Handled | Haiku | source |
| `TOP_FATAL_ERR` | Not there | The code is there, but nothing turns this cause on in `iwx_conf_msix_hw()`, so it cannot run. OpenBSD is the same | Haiku | source |
| 160 MHz on a card that is sold without it | No 160 MHz | Offered on every card. Only the channel flags in the card's own memory limit it; `IWX_SUBDEVICE_NO_160` only helps to choose the firmware | Haiku | OpenBSD does exactly this. Linux 6.12 looks at the same channel flags (`iwl-nvm-parse.c:440-444`, `517`), and offers it only when a channel has the flag |
| Restart after a hardware error (3 in 300 s) and after a stuck queue (3) | Yes | No | R5 | Haiku's new flag had the same value as R5's (`0x800`), so R5's is `0x1000` now |
| Width value for a station on 80 MHz | Exactly 80 | 40 and 80 together, which is the value of 160 | R5 | Linux 6.12 sends what OpenBSD sends (`mvm/sta.c:163-178`). `sta.h` calls it "up to". Nothing shows that either is better, so what ran on the test computer stays |
| Which mode, width and power save were agreed | One line in the log | Not there | R5, longer | It is what the test card reads |
| Setting the antennas (`RLC_CONFIG_CMD`) | Only for version 2 of the command | The same | R5, new | The firmware for Bz has version 3, so nobody would tell it which antennas to use. Linux sends the command from version 2 on (`mvm/phy-ctxt.c`) |
| Wi-Fi 6 association | Off | No Wi-Fi 6 association | R5, on | By what the card reports, see "Wi-Fi 6" |

An independent review of the result found three more things in the driver. All are repaired:

- The width of the last network stayed in the channel context, so a station could start with it, and the log could show it. It starts at 20 MHz again.
- The code for `TOP_FATAL_ERR` restarted the card without R5's limit of 3 in 300 seconds.
- A block ack request that was waiting when the connection ended stopped the next one for the same kind of traffic. OpenBSD has this too.

A second look found four faults in the stack. Haiku and OpenBSD have the same code, and all four are repaired:

- A timer of a block ack agreement that is due, but still waits for the lock, no longer counts as pending. `ieee80211_ba_del()`, `ieee80211_node_tx_ba_clear()` and `ieee80211_input_ba_flush()` stopped only a pending one, so it could run after its buffer was gone. They always stop it now, and the timer looks first whether there is still an agreement.
- `ieee80211_node_copy()` writes over those timers when a network is joined. One that was waiting then had no function to call.
- `ieee80211_addba_req_refuse()` lost the frames that had come in while the driver was busy, and left the timers on.
- When an access point announces 160 MHz in the old way and the channel does not allow it here, the center of the 80 MHz was 4 channel numbers off.

## WPA3

R5 cannot join a network that only takes WPA3 with an Intel card. A network with WPA2 and WPA3 together works, with WPA2.

OpenBSD finished WPA3 on 6 Dec 2026 (`13850e13b5ad`, `f6e45581fe8b`, and `38f7d67bb4aa` after it). It takes 17 files, changes to the calls between programs and driver, and code for an elliptic curve in the kernel. Haiku took one file of it, without the rest. It is new work and not a difference to choose between, so it gets an issue of its own.

## Firmware

HaikuPorts' package `intel_wifi_firmwares` is from February 2025. R5 makes its own under the same name in `distro/wifi-firmware`, so it takes the place of the old one. The files come unchanged from linux-firmware `20261224`; `firmware.tsv` has the commit and the SHA-256 of each. `check-names.py` takes every name in the driver and stops the packing when a file is missing.

- A card that worked keeps the same file, byte for byte.
- `ma` cards go from 83 to 89, the version OpenBSD's driver is written for. Bz gets 100. Both have their `.pnvm` file.

What the files say about their commands, read from the files themselves:

| Command | Qu, QuZ, cc (77) | so, ty (77) | ma (89) | Bz (100) | The driver |
|---|---|---|---|---|---|
| Scan | 15 | 15 | 17 | 17 | all |
| PHY context | 4 | 4 | 4 | 4 | 3 and 4 |
| Antennas (RLC) | 2 | 2 | 2 | 3 | from 2 on, repaired |
| Send a frame | 9 | 10 | 10 | 10 | all |
| Country (group 1, `0xc8`) | 5 | 5 or 6 | 5 or 6 | 6 | one layout for both |
| Alive | 6 | 6 | 6 | 7 | both |
| Station, MAC and link | not used | not used | 1, 2, 2 | 2, 3, 7 | all; the later versions only use bytes that were reserved |
| Wi-Fi 6 station (`STA_HE_CTXT_CMD`) | 2 | 2 | not there | not there | 1 to 3, or the link and station commands |
| Rate control | 4 | 4 | 4 | 4 | 3 and 4 |

## Wi-Fi 6

Haiku and OpenBSD can read the Wi-Fi 6 elements, but have no Wi-Fi 6 association for these cards. What is here is jmgasper's code (air/OS) with R5's changes, compared with Linux 6.12 and 7.0.

**When it is on.** The card's own memory says that it has 802.11ax, and the firmware has a command for it that the driver knows. There is no list of computers or cards. A card without it goes the same way as before.

**What the access point says counts.**

- A request offers Wi-Fi 6 only when the beacon or probe answer had it.
- The association answer decides. Without a whole and valid HE element in it, the network becomes one of Wi-Fi 5 or 4. OpenBSD leaves the element of the beacon in force there; Linux turns HE off, as R5 does now.
- HE that was not asked for is not used.

**160 MHz.** Wi-Fi 6 offers it when the card has a channel for it, which is the same rule as for Wi-Fi 5. The two share one width. When an access point has 160 MHz for Wi-Fi 5 and not for Wi-Fi 6, the frames stop at 80.

**The way back.** Neither Haiku nor OpenBSD has one, so this is new (`ieee80211_he_join_start()`).

1. A join counts as failed until there is a link: with a password that is when the keys are in, without one when the association is.
2. After two failed joins in a row, the third request to that access point has no Wi-Fi 6 in it. The log says so.
3. When that gives a link, Wi-Fi 6 stays off for that access point for an hour, for the last eight access points. When it fails too, Wi-Fi 6 was not the reason (a wrong password, for example), and the next join offers it again.
4. When the card or its firmware stops while it uses Wi-Fi 6, the next join is without it at once.

It does not see a link that is there but slow or loses packets.

**Repaired in the code that was off:**

- The driver looked for `API_MBSSID_HE` in the wrong list, so it sent the short form of the Wi-Fi 6 command to firmware that wants the long one. All the files in the image have that flag.
- `ma` and Bz have no such command. The driver sent it all the same. They get the settings in the link and station commands, as in Linux.
- The rate control was told that packets have length 0, and used the Wi-Fi 5 flag for STBC.
- The card did not tell the access point how much time it needs after a frame (16 µs), and did not pass on what the access point can take: a block ack of 32 bits, control fields, longer aggregates.

**Not offered to the access point:** target wake time, MU-EDCA values, multiple BSSIDs in one beacon. 6 GHz is not there either; the network code has no numbers for those channels.

## Touchpads: Haiku's GPIO drivers and I2C interrupts

**Do not put `pch_gpio`, `glk_gpio`, `chv_gpio` and `amd_gpio` in the image.** No touchpad that R5 cannot use today starts to work with them.

A touchpad on I2C tells that it has something by a wire to a GPIO controller. R5's `i2c_hid` and `i2c_elan` do not use interrupts at all. They look at the wire (`InputReadyLine.cpp`: `INT344B`, `INT34BB`, `AMD0030`, `AMDI0030`), and for any other controller they ask the touchpad itself, again and again. So a touchpad behind an unknown controller works too. Interrupts would save up to 62 wake-ups a second for an idle touchpad, and up to 16 ms at the first touch.

What changed since #5226 (13 Dec): Haiku's I2C bus now follows a `GpioInt` to these drivers (`I2CDevice.cpp:85-165`). Then it only knew interrupts of the APIC.

Reasons not to take them, all from reading the source:

- When a pin is not found, the I2C code says nothing, and Haiku's `i2c_hid` stops asking. The touchpad is dead then.
- The handler on the pin is not removed when the device goes away.
- The semaphore is made after the handler that uses it.
- A pin that stays active is not masked until the touchpad has been read.
- `pch_gpio` frees with `free()` what it made with `new`.
- Some tables differ from Linux 6.12:

| Chipset | Haiku | Linux 6.12 |
|---|---|---|
| Tiger Lake-H, communities 4 and 5 | memory resource 2 and 3 | 3 and 4 |
| Alder Lake-S, `GPP_A` and `GPP_C` | first pin 160 | community starts at 151, so 9 pins off |
| Meteor Lake-P, `GPP_V` and `GPP_C` | base 5 | community starts at 0, so 5 pins off |
| Jasper Lake, `GPP_E` | 195 | 201 |

- `amd_gpio` and R5's own module would write the same registers without a shared lock. It also clears a waiting wake signal (bit 29) when it writes a pin back.

**Instead:** interrupts in R5's own GPIO module (#4549). Haiku's list of Intel IDs is useful there, with every table checked against Linux.

## Tests

`scripts/test-wifi-openbsd.sh`, in WSL, compiles the whole stack with the files of this checkout and sends it made-up frames, with AddressSanitizer and UBSan.

- Thirteen tests: HE elements in a beacon and in an association answer (whole, a byte shorter each time, with a wrong length), an access point that gets or loses Wi-Fi 6, 20, 40, 80 and 160 MHz with it, the way back after a failed join, association, channel width, reordering, a connection that ends during reordering, timers that are due while something else has the lock, packets of packets, decryption, saved networks, rates.
- Random frames from a beacon, an association answer, action, data, key and block ack frames with bytes changed or cut off, in every state, with timers and failing keys.

Not in it: the driver. A made-up card for it does not exist, so the driver was only compiled and read.

## Open

- Real Wi-Fi: everything. The test card is in the pull request.
- Wi-Fi 6 on a card: it has only been compiled, read, and tested in the network code with made-up frames.
- WPA3 for Intel cards.
- Not looked into: access point mode and ad-hoc mode, which R5 does not offer; `iwm` (`idualwifi7260`) and `wpi`, which use the same stack and were only compiled.
