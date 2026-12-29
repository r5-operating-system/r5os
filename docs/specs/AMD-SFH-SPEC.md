# AMD Sensor Fusion Hub Hardware Specification (Clean-Room)

- **Reader:** Gemini (clean-room reader)
- **Date:** 2026-12-25
- **Target device:** AMD Sensor Fusion Hub, PCI `1022:15e4` (recorded hardware: PCI `1022:15e4`, class `0x118000`, subsystem `103c:8a31`)
- **Linux reference version:** `7.3.6` (tag `v7.3.6`, commit `1a0388846138eda9f6eb4258ff227a223afc2f52`)
- **Linux files read:**
  - `drivers/hid/amd-sfh-hid/Kconfig`
  - `drivers/hid/amd-sfh-hid/Makefile`
  - `drivers/hid/amd-sfh-hid/amd_sfh_common.h`
  - `drivers/hid/amd-sfh-hid/amd_sfh_pcie.h`
  - `drivers/hid/amd-sfh-hid/amd_sfh_pcie.c`
  - `drivers/hid/amd-sfh-hid/amd_sfh_client.c`
  - `drivers/hid/amd-sfh-hid/amd_sfh_hid.h`
  - `drivers/hid/amd-sfh-hid/amd_sfh_hid.c`
  - `drivers/hid/amd-sfh-hid/hid_descriptor/amd_sfh_hid_desc.h`
  - `drivers/hid/amd-sfh-hid/hid_descriptor/amd_sfh_hid_desc.c`
  - `drivers/hid/amd-sfh-hid/hid_descriptor/amd_sfh_hid_report_desc.h`
  - `drivers/hid/amd-sfh-hid/sfh1_1/amd_sfh_init.h`
  - `drivers/hid/amd-sfh-hid/sfh1_1/amd_sfh_init.c`
  - `drivers/hid/amd-sfh-hid/sfh1_1/amd_sfh_interface.h`
  - `drivers/hid/amd-sfh-hid/sfh1_1/amd_sfh_interface.c`
  - `drivers/hid/amd-sfh-hid/sfh1_1/amd_sfh_desc.c`
  - `drivers/input/misc/amd_sfh_tabletmode.c`
  - `include/linux/amd-pmf-io.h`
- **Hardware recording read:** Capture of 2026-12-25 on kernel `7.3.6.arch1-2` (MMIO trace of 41,014 lines, sensor and switch logs, PCI/ACPI/interrupt inventory, kernel log). Empty trace files in the capture were not used.

**Provenance tags used throughout this document:**
- `[source]` — derived from the Linux 7.3.6 files listed above.
- `[recording]` — observed directly in the 2026-12-25 hardware capture.
- `[both]` — confirmed by both the Linux 7.3.6 source and the 2026-12-25 hardware capture.

This document contains hardware facts only and no Linux code, identifiers, or copied text.

---

## 1. Identification

- **PCI Vendor and Device IDs:**
  - `1022:15e4` — Sensor Fusion Hub (MP2 generation 1.0, supporting protocol V1 and protocol V2). `[both]`
  - `1022:164a` — Sensor Fusion Hub generation 1.1 (newer chips; uses a different command format and a firmware-provided shared-memory region rather than per-sensor host-allocated DMA buffers). `[source]`
- **PCI Class:** `0x118000` (Signal processing controller, PCIe Endpoint, type 0). `[recording]`
- **PCI BARs:**
  - **BAR 2:** 32-bit non-prefetchable MMIO, must be memory-mapped and at least **128 KiB** (`0x20000` bytes) in size to cover all mailbox registers up to `0x10958`. `[source]` On the recorded `1022:15e4` device, BAR 2 is **1 MiB** (`0x100000` bytes). `[recording]`
  - **BAR 5:** On the recorded `1022:15e4` device, BAR 5 is an 8 KiB 32-bit non-prefetchable MMIO region, which is never mapped or accessed by the driver. `[both]`
- **Bus mastering:** Enabled during probe. `[both]`
- **DMA address width:** 64-bit DMA addressing (both streaming and coherent). `[source]` On the recorded machine, the IOMMU assigned 32-bit page-aligned IOVAs (`0xFFFFC000`–`0xFFFFF000`). `[recording]`
- **Interrupt vs. polling:**
  - **Protocol V1** (`1022:15e4` with status nibble != `2`): pure polling; no interrupt is requested. `[source]`
  - **Protocol V2** (`1022:15e4` with status nibble == `2`): legacy PCI INTx is enabled and an interrupt handler is registered (the handler only clears the mailbox interrupt registers). `[both]` However, the driver sets the **interrupt-disable bit (`1`)** in every command by default (except on one quirked laptop model; see Section 8), so the firmware never raises interrupts during normal operation. In the recording, the device's IRQ count stayed at **0** throughout the entire session. `[both]` Sensor data is read purely by a **200 ms** periodic timer. `[both]`
  - **SFH 1.1** (`1022:164a`): legacy PCI INTx is enabled, commands set interrupt-disable = `0`, and sensor data is still read on a 200 ms periodic timer. `[source]`

### 1.1 Interface Generation Selection

| Condition | Interface generation | Provenance |
| :--- | :--- | :--- |
| PCI ID `1022:15e4`, and low 4 bits (`[3:0]`) of `0x1068C` != `0x2` | **MP2 V1** | `[source]` |
| PCI ID `1022:15e4`, and low 4 bits (`[3:0]`) of `0x1068C` == `0x2` | **MP2 V2** | `[both]` |
| PCI ID `1022:164a`, CPU family `< 0x1A` | **SFH 1.1 (standard mailbox offsets)** | `[source]` |
| PCI ID `1022:164a`, CPU family `>= 0x1A` | **SFH 1.1 (shifted mailbox offsets)** | `[source]` |

On the recorded `1022:15e4` machine, `BAR2 + 0x1068C` returned `0x00AAD2B2`, whose low 4 bits are `0x2`, selecting **MP2 V2**. `[recording]`

---

## 2. Registers

All registers are little-endian MMIO registers in **BAR 2**. `[both]`

The controller exposes two banks of 32-bit mailbox registers:
- **Host-to-processor (C2P) bank:** `0x10500 + 4 * n` (for `1022:15e4` V1/V2 and `1022:164a` on CPU family `< 0x1A`). `[both]`
- **Processor-to-host (P2C) bank:** `0x10680 + 4 * n` (for `1022:15e4` V1/V2 and `1022:164a` on CPU family `< 0x1A`). `[both]`
- On `1022:164a` with CPU family `>= 0x1A` only: C2P moves to `0x10900 + 4 * n`, and P2C moves to `0x10500 + 4 * n`. `[source]`

### 2.1 Registers Used on `1022:15e4` (Protocol V2 and Protocol V1)

| BAR 2 Offset | Width | Access | Protocol | Meaning | Provenance |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0x10500` | 32-bit | W | V1, V2 | **Command register** (C2P 0). Writing this register dispatches the command to the MP2 firmware. | `[both]` |
| `0x10504` | 64-bit (or two 32-bit at `0x10504` / `0x10508`) | W | V2 | **64-bit DMA buffer address** (C2P 1 = low 32 bits, C2P 2 = high 32 bits). Written before `0x10500`. Note: `0x10504` is 4-byte aligned, not 8-byte aligned; the recorded x86-64 system performed 64-bit writes directly to `0x10504`. | `[both]` |
| `0x10504` | 32-bit | W | V1 | **Buffer parameter register** (C2P 1): bits `[1:0]` = buffer layout (`1`), bits `[7:2]` = buffer length (`16`), bits `[31:8]` = reserved (`0`). | `[source]` |
| `0x10508` | 64-bit (spans `0x10508` / `0x1050C`) | W | V1 | **64-bit DMA buffer address** (C2P 2 = low 32 bits, C2P 3 = high 32 bits). Written before `0x10504` and `0x10500`. | `[source]` |
| `0x1050C` | 32-bit | R | V2 | **Operating-mode / posture status register** (C2P 3). Read when operating-mode sensor (index 15) is enabled. See Section 6.6 for bit fields. | `[both]` |
| `0x10510` | 32-bit | R | V2 | **Human presence status register** (C2P 4). Read when HPD sensor (index 16) is enabled. See Section 6.5 for bit fields. | `[source]` |
| `0x10514` | 32-bit | R | V2 | **Ambient light status register** (C2P 5). Read when ALS (index 19) or ACS (index 22) is enabled. Bits `[14:0]` hold illuminance. | `[both]` |
| `0x10680` | 32-bit | R | V2 | **Command response register** (P2C 0). Polled after issuing a command on V2. | `[both]` |
| `0x10684` | 32-bit | R | V2 | **Sensor discovery status register** (P2C 1). Bits `[5:3]` hold a 3-bit discovery status; non-zero indicates discovery succeeded. | `[both]` |
| `0x1068C` | 32-bit | R | V1, V2 | **Active control / capabilities register** (P2C 3). Bits `[3:0]` select protocol version (`0x2` = V2, otherwise V1). Bits `[31:4]` are the advertised sensor bitmask (shifted right by 4). | `[both]` |
| `0x10690` | 32-bit | R/W | V2 | **Interrupt status register** (P2C 4). Non-zero means an interrupt is pending; clear by writing `0`. | `[both]` |
| `0x10694` | 32-bit | W | V2 | **Interrupt acknowledge register** (P2C 5). Write `0x0000000F` after clearing `0x10690` (only written when `0x10690` read non-zero). | `[source]` |

### 2.2 Register Bit Layouts (`1022:15e4`)

#### `0x1068C` — Active Control / Capabilities Register (Read-only, V1 and V2) `[both]`

| Bits | Meaning | Provenance |
| :--- | :--- | :--- |
| `[3:0]` | Protocol version indicator. `0x2` = MP2 V2; any other value = MP2 V1. | `[both]` |
| `[31:4]` | Advertised sensor bitmask. Bit `(4 + idx)` corresponds to sensor index `idx` (see Section 4.1). | `[both]` |

#### `0x10500` — Command Register, Protocol V2 (Write-only) `[both]`

| Bits | Width | Field | Values | Provenance |
| :--- | :--- | :--- | :--- | :--- |
| `[3:0]` | 4 | Command ID | `0x0` = no-op, `0x1` = enable sensor, `0x2` = disable sensor, `0x8` = stop all sensors | `[both]` |
| `[4]` | 1 | Interrupt disable | `1` = suppress PCI interrupts (default), `0` = allow interrupts | `[both]` |
| `[7:5]` | 3 | Reserved | `0` | `[both]` |
| `[14:8]` | 7 | Buffer length | `16` (`0x10`) for enable and disable; `0` for stop-all | `[both]` |
| `[15]` | 1 | Memory type | `0` = sensor writes to host DRAM buffer; `1` = sensor writes to C2P mailbox register (set to `1` for ALS index 19 on enable; `0` otherwise) | `[both]` |
| `[23:16]` | 8 | Sensor index | Sensor index (`0`..`22`; `0` for stop-all) | `[both]` |
| `[31:24]` | 8 | Sampling period | Period in milliseconds (`200` = `0xC8` on enable; `0` on disable and stop-all) | `[both]` |

#### `0x10500` — Command Register, Protocol V1 (Write-only) `[source]`

| Bits | Width | Field | Values | Provenance |
| :--- | :--- | :--- | :--- | :--- |
| `[7:0]` | 8 | Command ID | `0x1` = enable sensor, `0x2` = disable sensor, `0x8` = stop all sensors | `[source]` |
| `[15:8]` | 8 | Sensor index | Sensor index (`0`..`22`; `0` for stop-all) | `[source]` |
| `[31:16]` | 16 | Sampling period | Period in milliseconds (`200` = `0x00C8` on enable; `0` on disable and stop-all) | `[source]` |

#### `0x10680` — Command Response Register, Protocol V2 (Read-only) `[both]`

| Bits | Width | Field | Values | Provenance |
| :--- | :--- | :--- | :--- | :--- |
| `[1:0]` | 2 | Command status | `0` = success | `[both]` |
| `[2]` | 1 | Output in C2P | `1` if output is in C2P register (observed `0` in recording even for ALS) | `[source]` |
| `[3]` | 1 | Reserved | `0` | `[both]` |
| `[7:4]` | 4 | Sensor state / response | `0x4` = sensor enabled, `0x5` = sensor disabled | `[both]` |
| `[15:8]` | 8 | Sub-command | Observed `0x03` in all firmware responses in the recording | `[both]` |
| `[21:16]` | 6 | Sensor index | Sensor index to which this response applies | `[both]` |
| `[31:22]` | 10 | Reserved | `0` | `[both]` |

#### `0x10684` — Discovery Status Register, Protocol V2 (Read-only) `[both]`

| Bits | Width | Field | Values | Provenance |
| :--- | :--- | :--- | :--- | :--- |
| `[2:0]` | 3 | Unknown | Observed `0b011` (`3`) in `0x10065D9B` | `[recording]` |
| `[5:3]` | 3 | Discovery status | `0` = no sensors discovered / failure; non-zero = sensors discovered (observed `0b011` = `3` in `0x10065D9B`) | `[both]` |
| `[31:6]` | 26 | Unknown | Observed `0x0401976` in `0x10065D9B` | `[recording]` |

### 2.3 Distinction for Newer Chips (`1022:164a`, SFH 1.1) `[source]`

For identification purposes only (not used on `1022:15e4`):
- C2P register 22 (`0x10558`, or `0x10958` on CPU family `>= 0x1A`) holds a 32-bit value shifted left by 21 bits (`val << 21`) to obtain a 128 KiB physical base address of firmware-managed shared memory (wait 5,000 ms after mapping before reading the header).
- Sensor indices are renumbered (`0` = accel, `1` = gyro, `2` = mag, `3` = SRA/posture, `4` = ALS, `5` = HPD) and discovered from the shared-memory header rather than `0x1068C`.
- Command format in C2P 0 is completely different (`[3:0]` sensor ID, `[7:4]` command ID, `[15:8]` sub-command, `[27:16]` sub-command value, `[31]` interrupt disable), and sensor data in shared memory uses IEEE-754 32-bit floats.

---

## 3. Commands (`1022:15e4`)

### 3.1 Command Summary

| Command | Code | Protocol V2 register writes (in order) | Protocol V1 register writes (in order) | Expected V2 response in `0x10680` | Provenance |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Enable sensor** | `0x1` | 1. `0x10504` (64-bit) = DMA address<br>2. `0x10500` (32-bit): bits `[31:24]` = period, `[23:16]` = sensor index, `[15]` = memory-type bit, `[14:8]` = `16`, `[4]` = interrupt-disable bit, `[3:0]` = `0x1` | 1. `0x10508` (64-bit) = DMA address<br>2. `0x10504` (32-bit) = `0x00000041` (length `16` in `[7:2]`, layout `1` in `[1:0]`)<br>3. `0x10500` (32-bit): bits `[31:16]` = period, `[15:8]` = sensor index, `[7:0]` = `0x1` | status `[1:0]` = `0`, response `[7:4]` = `0x4`, sensor index `[21:16]` = target sensor | `[both]` |
| **Disable sensor** | `0x2` | 1. `0x10504` (64-bit) = `0`<br>2. `0x10500` (32-bit): bits `[23:16]` = sensor index, `[14:8]` = `16`, `[4]` = interrupt-disable bit, `[3:0]` = `0x2` (all other bits `0`) | 1. `0x10508` (64-bit) = `0`<br>2. `0x10500` (32-bit): bits `[15:8]` = sensor index, `[7:0]` = `0x2` (all other bits `0`) | status `[1:0]` = `0`, response `[7:4]` = `0x5`, sensor index `[21:16]` = target sensor | `[both]` |
| **Stop all sensors** | `0x8` | 1. `0x10500` (32-bit): bit `[4]` = interrupt-disable bit, bits `[3:0]` = `0x8`, all other bits `0` (i.e., `0x00000018` when interrupts are suppressed) | 1. `0x10500` (32-bit) = `0x00000008` | None (no response wait performed) | `[both]` |

**Notes:**
- On V2 **Enable sensor**, the memory-type bit (bit 15) is set to `1` **only** for ALS (index `19`). For all other sensors — including ACS (`22`), HPD (`16`), and operating-mode (`15`) — bit 15 is `0`. `[source]`
- On V2 **Disable sensor**, bit 15 is `0` for all sensors (including ALS). `[both]`
- On V2 **Stop all sensors**, the Linux driver does not clear the unused bits `[15:5]` of its local command word before setting the command ID, interrupt-disable bit, period, and sensor index; in the recording those bits happened to be `0` (`0x00000018`). A clean driver should explicitly zero all unused bits. `[both]`

### 3.2 Response Polling, Timeouts, and Retries

- **Protocol V1:** There is no response register wait; commands are fire-and-forget, and the sensor is assumed to reach the requested state immediately. `[source]`
- **Protocol V2:**
  - After writing `0x10500` for Enable or Disable, poll `0x10680` every **500 µs** up to a maximum timeout of **10,000,000 µs (10 seconds)**. `[both]`
  - Match condition: bits `[1:0]` = `0` (status OK), **and** bits `[7:4]` = expected state (`0x4` for enable, `0x5` for disable), **and** bits `[21:16]` = target sensor index (or wildcard `0xFF` if matching any sensor). `[source]`
  - **Important hardware behavior:** The firmware may place responses for *other* internal sensor indices (e.g., `0x0A`, `0x0D`, `0x11`) into `0x10680` before (or instead of) the requested sensor index. The polling loop must therefore keep verifying bits `[21:16]` against the target sensor index and must not stop on the first status-0 response. `[recording]`
  - **On timeout:** Treat the sensor as disabled (`0x5`). There are **no retries**. `[both]`
  - **Normal response latency:** For working sensors on the recorded hardware, responses arrived in **0.5 ms to 7.7 ms** (1 to 15 polls). `[recording]`

---

## 4. Start-up, in Order (`1022:15e4`)

### 4.1 Sensor Index Table (`1022:15e4`)

Sensor presence is advertised in `0x1068C` bits `[31:4]` (shifted right by 4 bits). `[both]`

| Bit in `mask` (= sensor index) | Bit in `0x1068C` | Sensor | Data source on V2 | Data source on V1 | Provenance |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0` (`0x000001`) | Bit 4 | 3D Accelerometer | Host DMA buffer | Host DMA buffer | `[both]` |
| `1` (`0x000002`) | Bit 5 | 3D Gyroscope | Host DMA buffer | Host DMA buffer | `[both]` |
| `2` (`0x000004`) | Bit 6 | 3D Magnetometer | Host DMA buffer | Host DMA buffer | `[source]` |
| `15` (`0x008000`) | Bit 19 | Operating-mode (posture / tablet switch) | Mailbox `0x1050C` | Not used for tablet switch | `[both]` |
| `16` (`0x010000`) | Bit 20 | Human Presence Detection (HPD) | Mailbox `0x10510` | Mailbox `0x10510` | `[source]` |
| `19` (`0x080000`) | Bit 23 | Ambient Light Sensor (ALS) | Mailbox `0x10514` | Host DMA buffer | `[both]` |
| `22` (`0x400000`) | Bit 26 | Ambient Color Sensor (ACS) | Mailbox `0x10514` (lux) + Host DMA buffer (color temp, chromaticity) | Host DMA buffer | `[source]` |

Maximum number of tracked sensors per device is `7`. `[source]`

### 4.2 Step-by-Step Start-up Sequence

1. **Quirk checks:** Reject uninitialized platforms (Google Chromebooks) and apply any platform-specific interrupt-disable quirk (Section 8). `[source]`
2. **PCI enable & BAR mapping:**
   - Enable PCI memory space. `[both]`
   - Verify BAR 2 is an MMIO region of at least 128 KiB (`0x20000`) and map BAR 2. `[both]`
   - Enable PCI bus mastering. `[both]`
   - Configure 64-bit DMA addressing. `[source]`
3. **Protocol detection:**
   - Read 32-bit `0x1068C`. Save the full 32-bit value. `[both]`
   - Extract bits `[3:0]`. If equal to `0x2`, select **V2** operations; otherwise select **V1** operations. `[both]`
4. **Interrupt setup (V2 only):**
   - Enable PCI legacy INTx and attach an interrupt handler that clears any pending interrupt: read `0x10690`, and if the value is non-zero, write `0` to `0x10690` followed by `0x0000000F` to `0x10694`. `[both]`
5. **Sensor enumeration:**
   - Determine the active sensor bitmask: either a platform DMI override (Section 8) or the saved `0x1068C` value shifted right by 4 bits. `[both]`
   - Check bits `0`, `1`, `2`, `15`, `19`, `16`, `22` in that exact order and build the list of sensor indices to initialize. `[both]`
   - If zero sensors are present, abort initialization. `[source]`
6. **Per-sensor DMA allocation and start** (for each sensor index in the list):
   - Allocate a **32-byte** (eight 32-bit words) coherent DMA buffer and record its CPU virtual address and 64-bit DMA address. (Even sensors that read from mailbox registers receive a 32-byte DMA allocation in the Linux driver.) `[both]`
   - Issue the **Enable sensor** command (Section 3.1) with period = **200 ms** (`0xC8`), the target sensor index, and the sensor's DMA address. `[both]`
   - On V2, poll `0x10680` until bits `[7:4]` = `0x4`, bits `[1:0]` = `0`, and bits `[21:16]` = the target sensor index (500 µs interval, 10 s timeout). Mark the sensor enabled (`0x4`) on match or disabled (`0x5`) on timeout. `[both]`
   - Note: A single sensor timing out does **not** abort initialization; the driver continues to the next sensor. `[both]`
7. **Discovery verification:**
   - Check that at least one sensor reached enabled status (`0x4`). `[both]`
   - On V2, also read `0x10684` and verify that bits `[5:3]` are non-zero. `[both]`
   - If either check fails, stop any enabled sensors, clean up, and abort. `[source]`
8. **Expose enabled sensors:**
   - For each sensor with status `0x4` (excluding operating-mode index `15`, which is not a HID sensor), register the sensor interface. `[both]`
   - If V2 and operating-mode (index `15`) has status `0x4`, register the tablet-mode switch consumer (which polls `0x1050C` every 200 ms). `[both]`
9. **Clear any pending interrupt (V2 only):**
   - Read `0x10690`; if non-zero, write `0` to `0x10690` and `0xF` to `0x10694`. `[both]`
10. **Start periodic sensor polling:**
    - Schedule a repeating timer every **200 ms** to read each enabled sensor's DMA buffer or mailbox register and publish updated values. `[both]`

### 4.3 Period Setting

- The sampling period is passed only inside the **Enable sensor** command (`0x10500` bits `[31:24]` on V2, max 255 ms; bits `[31:16]` on V1, max 65,535 ms). `[both]`
- The Linux driver always uses a fixed period of **200 ms** (`0xC8`) at start-up and on resume, and never sends a dynamic period-change command. `[both]`
- Setting a different period at runtime (without stopping and restarting the sensor) is not documented by source or recording. `[source]`

---

## 5. Shared Memory (DMA Buffers)

- **Size:** **32 bytes** (eight 32-bit little-endian words) per sensor. `[source]`
  - Note: The command register tells the firmware a buffer length of `16` (in `0x10500` bits `[14:8]` on V2, or `0x10504` bits `[7:2]` on V1; units not explicitly stated in source, likely bytes for 4 × 32-bit words), while the host allocates 32 bytes. `[both]`
- **Alignment:** Standard coherent DMA allocation (page-aligned, 4 KiB, on the recorded x86-64 system). `[both]`
- **Validity:** Valid after the **Enable sensor** command succeeds (on V2, once `0x10680` reports bits `[7:4]` = `0x4`, bits `[1:0]` = `0`, and bits `[21:16]` = the target sensor index). The firmware updates the DMA buffer periodically at the programmed period; there is no sequence counter, valid bit, or timestamp in the `1022:15e4` DMA buffer. `[source]`

### 5.1 Per-Sensor DMA Buffer Layout (`1022:15e4`)

All words are 32-bit little-endian integers.

| Sensor (index) | Offset `+0x00` (word 0) | Offset `+0x04` (word 1) | Offset `+0x08` (word 2) | Offset `+0x0C` (word 3) | Offsets `+0x10..+0x1F` | Provenance |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Accelerometer (0)** | Signed 32-bit X | Signed 32-bit Y | Signed 32-bit Z | Unused | Unused | `[both]` |
| **Gyroscope (1)** | Signed 32-bit X | Signed 32-bit Y | Signed 32-bit Z | Unused | Unused | `[source]` |
| **Magnetometer (2)** | Signed 32-bit X | Signed 32-bit Y | Signed 32-bit Z | Unsigned 16-bit (in low half) accuracy | Unused | `[source]` |
| **ALS (19) — V1 only** | Signed 32-bit illuminance | Unused | Unused | Unused | Unused | `[source]` |
| **ALS (19) — V2** | *Not used (read `0x10514`)* | Unused | Unused | Unused | Unused | `[both]` |
| **ACS (22) — V1** | Signed 32-bit illuminance | 32-bit color temperature | 32-bit chromaticity X | 32-bit chromaticity Y | Unused | `[source]` |
| **ACS (22) — V2** | *Not used (read `0x10514`)* | 32-bit color temperature | 32-bit chromaticity X | 32-bit chromaticity Y | Unused | `[source]` |
| **Operating-mode (15)** | *Not read by driver (read `0x1050C`)* | *Not read* | *Not read* | *Not read* | *Not read* | `[both]` |
| **HPD (16)** | *Not used (read `0x10510`)* | Unused | Unused | Unused | Unused | `[source]` |

---

## 6. Sensor Values

### 6.1 Accelerometer (Index 0)

- **Raw DMA values:** Three signed 32-bit integers at DMA offsets `+0x00` (X), `+0x04` (Y), `+0x08` (Z). `[both]`
- **Driver scaling:** The Linux driver divides each signed 32-bit DMA integer by **`1000`** (integer truncation toward zero) before emitting the HID report. `[source]`
- **Units and scale discrepancy (important):**
  - The Linux HID report descriptor declares unit exponent `-2` (`10^-2 g`, i.e., `0.0980665 m/s²` per reported unit). `[both]`
  - However, in the hardware recording, a stationary device under `1 g` consistently reports post-`/1000` integer values of magnitude **`9`** along the vertical axis (never `100` and never `10` at rest — e.g., `(0, 0, -9)` flat face-up, `(0, 0, +9)` lid closed face-down, `(0, -9, -3)` normal laptop). `[recording]`
  - This shows the raw 32-bit DMA values written by the `1022:15e4` firmware have magnitude approximately **`9,000`–`9,999`** at `1 g` (consistent with either `10^-3 m/s²`, where `1 g = 9,807` truncates to `9` after `/ 1000`, or `10^-4 g`, where `~0.98 g = 9,800` truncates to `9`). Because MMIO tracing does not capture DMA RAM contents, the exact sub-1000 digits are not directly observable in the recording. `[recording]`
  - **Practical consequence for a native driver:** Reading the raw 32-bit DMA values directly (without dividing by `1000`) gives full resolution (~`9,800`–`10,000` counts per `g`), whereas dividing by `1000` leaves only ~10 discrete steps per `g` (`-9`..`+9`). `[both]`
- **Physical mounting, sign, and axis directions** (verified across all 7 postures in the recording): `[recording]`
  - The accelerometer is mounted in the **lid / display assembly** (moving the lid while the base stays flat on the table rotates the measured gravity vector). `[recording]`
  - Coordinate frame (right-handed, facing the screen in normal upright landscape orientation):
    - **+X** points toward the **right edge** of the screen.
    - **+Y** points toward the **top edge** of the screen.
    - **+Z** points **out of the front of the screen** (toward the viewer).
  - **Sign convention:** The sensor reports the **downward gravity vector** (the direction of gravitational pull, matching Windows / HID Sensor convention; opposite sign to upward proper acceleration):

| Posture (from recording) | Screen orientation | Reported `(X, Y, Z)` after `/1000` | Gravity direction in screen frame | Provenance |
| :--- | :--- | :--- | :--- | :--- |
| **Laptop** (typing, screen tilted back ~20°) | Upright landscape | `(0, -9, -3)` | Down (`-Y`) and slightly into screen back (`-Z`) | `[recording]` |
| **Stand** (keyboard face-down, screen upright) | Upright landscape (tilted) | `(0, -8, -5)` to `(0, -5, -8)` | Down (`-Y`) and into screen back (`-Z`) | `[recording]` |
| **Tent** (inverted V, screen facing out) | Upside-down landscape (tilted) | `(0, +9, -3)` | Toward top edge (`+Y`) and into screen back (`-Z`) | `[recording]` |
| **Tablet / Flat** (lying flat, screen facing up) | Horizontal, face-up | `(0, 0, -9)` | Straight into screen back (`-Z`) | `[recording]` |
| **Turn-left** (90° CCW, left edge down) | Portrait, left edge down | `(-9, 0, -1)` | Toward left edge (`-X`) | `[recording]` |
| **Upside-down** (180°, top edge down) | Inverted landscape | `(0, +9, -1)` | Toward top edge (`+Y`) | `[recording]` |
| **Turn-right** (90° CW, right edge down) | Portrait, right edge down | `(+9, 0, -1)` | Toward right edge (`+X`) | `[recording]` |
| **Lid closed** (screen facing down onto keyboard) | Horizontal, face-down | `(0, 0, +9)` | Straight out of screen front (`+Z`) | `[recording]` |

### 6.2 Gyroscope (Index 1)

- **Raw DMA values:** Three signed 32-bit integers at DMA offsets `+0x00` (X), `+0x04` (Y), `+0x08` (Z). `[source]`
- **Driver scaling:** Divided by `1000` (integer division). The HID report descriptor declares angular velocity with unit exponent `-2` (`0.01 deg/s` per unit in HID Sensor Usage Table). `[source]`
- **Recording status:** Not functional on the recorded computer (start timed out after 10 s; see Section 9). Axis directions and actual raw scaling are therefore unverified on hardware. `[recording]`

### 6.3 Magnetometer (Index 2)

- **Raw DMA values:** Three signed 32-bit integers at `+0x00` (X), `+0x04` (Y), `+0x08` (Z), plus an unsigned 16-bit accuracy field in the low 16 bits of `+0x0C`. `[source]`
- **Driver scaling:** Each field (X, Y, Z, and accuracy) is divided by `1000`. The HID report descriptor declares magnetic flux with unit exponent `-3` (`10^-3` milligauss per unit in HID Sensor Usage Table). `[source]`
- **Recording status:** Not advertised on the recorded computer. `[recording]`

### 6.4 Ambient Light Sensor (Index 19) and Ambient Color Sensor (Index 22)

- **Illuminance source:**
  - **V2:** Read 32-bit mailbox register `0x10514` and take bits `[14:0]` (mask `0x7FFF`). `[both]`
  - **V1:** Read signed 32-bit DMA offset `+0x00` and divide by `1000`. `[source]`
- **Color fields (ACS index 22 only):**
  - DMA `+0x04`: 32-bit color temperature (unscaled). `[source]`
  - DMA `+0x08`: 32-bit chromaticity X (unscaled). `[source]`
  - DMA `+0x0C`: 32-bit chromaticity Y (unscaled). `[source]`
- **Units and recording check:**
  - The HID report descriptor declares illuminance with unit exponent `-1` (`0.1 lux` per count), giving an IIO scale of `0.100000000`. `[both]`
  - In the recording, `0x10514` returned values `0x808D000B` to `0x808D002E` (low 15 bits = `11` to `46`, and `0` when the lid was closed in the first round; `48`–`80` in brighter positions). The upper 17 bits were always `0x808D0000` (meaning unknown). `[recording]`

### 6.5 Human Presence Detection (Index 16)

- **Source:** Read 32-bit mailbox register `0x10510`. `[source]`
- **Bit layout (`1022:15e4`):**

| Bits | Width | Field | Values | Provenance |
| :--- | :--- | :--- | :--- | :--- |
| `[15:0]` | 16 | Object distance | Unsigned 16-bit (units not stated in source) | `[source]` |
| `[23:16]` | 8 | Probability | Unsigned 8-bit | `[source]` |
| `[27:24]` | 4 | Actual human presence | Reported as the HID human presence value (`0` = not detected, `1` = present, `2` = away) | `[source]` |
| `[31:28]` | 4 | Reported human presence | Unused by driver | `[source]` |

- **Recording status:** Not advertised on the recorded computer. `[recording]`

### 6.6 Operating-Mode / Folded State (Index 15, V2)

- **Source:** Read 32-bit mailbox register `0x1050C`. `[both]`
- **Bit layout (per Linux source; shared with SFH 1.1 SRA):**

| Bits | Width | Field | Values in source | Observed in recording (`0x1050C`) | Provenance |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `[2:0]` | 3 | Operating mode | `1` = laptop/clamshell, `3` = tablet (driver tests `== 3` for tablet mode) | Always `0` across all postures | `[both]` |
| `[3]` | 1 | Lid status | 1-bit flag | Always `0` | `[both]` |
| `[13:4]` | 10 | Hinge angle | 10-bit angle | Always `0x3FF` (`1023`, sentinel) | `[both]` |
| `[15:14]` | 2 | In-bag state debug | 2-bit field | Always `0x3` | `[both]` |
| `[17:16]` | 2 | On-table state | `0` = unknown, `1` = on table, `2` = on lap / motion, `3` = undefined | Changed `3` -> `2` (tent) -> `1` (stand, tablet, laptop-again) | `[both]` |
| `[19:18]` | 2 | In-bag state | `0` = unknown, `1` = in bag, `3` = undefined | Changed `2` (probe) -> `1` (all fold steps) | `[both]` |
| `[21:20]` | 2 | Out-of-bag state | `0` = unknown, `1` = out of bag, `3` = undefined | Always `2` | `[both]` |
| `[22]` | 1 | In-bag MLC state | 1-bit flag | Always `0` | `[both]` |
| `[24:23]` | 2 | Power state | 2-bit field | Always `0` | `[both]` |
| `[27:25]` | 3 | Data | 3-bit field | Always `2` (`0x042.....` has bit 26 set) | `[both]` |
| `[31:28]` | 4 | Device mode (platform type) | 4-bit posture code (clamshell, flat, tent, etc.) | Always `0` | `[both]` |

---

## 7. Sleep and Wake, Shutdown, Removal, Errors (`1022:15e4`)

### 7.1 System Suspend

1. Wait for any asynchronous initialization work to finish. `[source]`
2. If initialization did not complete, do nothing. `[source]`
3. For each tracked sensor whose index is **not** HPD (`16`) and whose status is enabled (`0x4`):
   - Issue **Disable sensor** (Section 3.1). `[source]`
   - On V2, wait for response `0x5` (500 µs poll, 10 s timeout). If the returned status is not `0x4`, mark the sensor disabled (`0x5`). `[source]`
4. Stop and synchronize the 200 ms polling timer. `[source]`
5. Clear any pending interrupt (`0x10690` / `0x10694`, V2 only). `[source]`
- *(Note: HPD is deliberately left running across suspend so human presence can stay active.)* `[source]`

### 7.2 System Resume

1. Wait for any asynchronous initialization work to finish. `[source]`
2. If initialization did not complete, do nothing. `[source]`
3. For each tracked sensor whose status is disabled (`0x5`):
   - Issue **Enable sensor** with period = **200 ms**, the sensor's index, and its previously allocated DMA address. `[source]`
   - On V2, wait for response `0x4` (500 µs poll, 10 s timeout). If `0x4`, mark the sensor enabled (`0x4`). `[source]`
4. Restart the 200 ms polling timer. `[source]`
5. Clear any pending interrupt (`0x10690` / `0x10694`, V2 only). `[source]`

### 7.3 System Shutdown

1. Wait for any asynchronous initialization work to finish. `[source]`
2. If initialization completed, issue **Stop all sensors** (`0x10500` = `0x18` on V2 with interrupts suppressed, or `0x08` on V1). No response wait is performed. `[source]`

### 7.4 Driver Removal / Unload

1. Wait for any asynchronous initialization work to finish. `[source]`
2. Unregister the tablet-mode switch consumer (stopping its 200 ms poll of `0x1050C`). `[both]`
3. If initialization completed:
   - Detach the global device pointer used by external consumers. `[source]`
   - For each tracked sensor whose status is enabled (`0x4`):
     - Issue **Disable sensor** (`0x10504` = `0`, then `0x10500`). `[both]`
     - On V2, wait for response `0x5` (500 µs poll, 10 s timeout). `[both]`
   - Cancel and synchronize all pending work / 200 ms polling timers. `[both]`
   - Destroy registered sensor child devices. `[both]`
   - Issue **Stop all sensors** (`0x10500` = `0x18` on V2). `[both]`
   - Disable PCI legacy INTx. `[source]`
   - Clear any pending interrupt (`0x10690` / `0x10694`, V2 only). `[both]`
   - Free DMA buffers, unmap BAR 2, and disable PCI device. `[both]`

### 7.5 Errors

- **BAR 2 missing or `< 128 KiB`:** Abort probe. `[source]`
- **Zero sensors in mask:** Abort initialization. `[source]`
- **Individual sensor Enable timeout (10 s):** Sensor is marked disabled (`0x5`), skipped when registering children, and initialization continues with remaining sensors. `[both]`
- **All sensors fail to enable, OR V2 discovery status (`0x10684` bits `[5:3]`) is `0`:** Stop any enabled sensors, free buffers, clear interrupts, and abort initialization. `[source]`
- **Individual sensor Disable timeout (10 s):** Sensor is still marked disabled (`0x5`) because timeout returns `0x5`, and teardown continues. `[both]`

---

## 8. Exceptions for Specific Computers or Chips, and ACPI

### 8.1 Platform DMI Quirks (from Linux Source)

| DMI Match | Effect | Reason | Provenance |
| :--- | :--- | :--- | :--- |
| System vendor = `"Google"` | Reject device during probe (do not bind) | Chromebooks use the Chrome OS EC sensor hub and leave MP2 uninitialized; even capability registers are unusable. | `[source]` |
| System vendor = `"HP"`, Product name = `"HP ProBook x360 435 G7"` | Clear V2 command bit 4 (interrupt-disable = `0`, allowing interrupts instead of default `1`) | Firmware quirk on this model requires interrupts not to be masked in commands. | `[source]` |
| Product name = `"HP ENVY x360 Convertible 13-ag0xxx"` | Override sensor bitmask to `0x05` (accelerometer + magnetometer) | Firmware capability register `0x1068C` does not accurately report sensors. | `[source]` |
| Product name = `"HP ENVY x360 Convertible 15-cp0xxx"` | Override sensor bitmask to `0x05` (accelerometer + magnetometer) | Firmware capability register `0x1068C` does not accurately report sensors. | `[source]` |

### 8.2 Chip Generation Summary

- **`1022:15e4` (V1):** No response register polling, no interrupt handler, no operating-mode register, ALS comes from DRAM, 16-bit period in `0x10500`, buffer layout/length in `0x10504`, DMA address at `0x10508`. `[source]`
- **`1022:15e4` (V2):** Response register `0x10680`, discovery status `0x10684`, interrupt status/ack `0x10690`/`0x10694`, ALS from `0x10514`, HPD from `0x10510`, operating-mode from `0x1050C`, 8-bit period in `0x10500`, DMA address at `0x10504`. `[both]`
- **`1022:164a` (SFH 1.1):** Completely separate shared-memory architecture (C2P 22 physical base `<< 21`, 5 s boot delay, IEEE-754 float sensor data, renumbered sensor IDs). On CPU family `>= 0x1A`, C2P shifts to `0x10900` and P2C shifts to `0x10500`. `[source]`

### 8.3 ACPI Requirements

- **None.** The driver does not evaluate any ACPI methods, `_DSM` functions, or ACPI device properties, and does not bind via ACPI `_HID`. It enumerates purely as a PCI device. `[source]`
- On the recorded machine, the PCI device (`0000:04:00.7`) sits at ACPI path `\_SB_.PCI0.GP17.MP2C` (with no `_HID`), power state `D0`, D3cold allowed. `[recording]`

---

## 9. The Recording Beside the Source

### 9.1 Decoded Start-up, Steady State, and Unload (`sfh-mmiotrace.txt`)

BAR 2 was mapped at physical address `0xD0300000`, size `0x100000` (1 MiB). `[recording]`

| Trace lines | Timestamp (s) | Access | Offset | Value | Decoded meaning |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 35 | `255.158064` | `MARK` | — | `R5MARK probe` | Linux SFH driver loaded under mmiotrace |
| 36 | `255.166217` | `MAP` | `0x00000` | `0xD0300000` (1 MiB) | BAR 2 mapped |
| 37 | `255.166365` | `R4` | `0x1068C` | `0x00AAD2B2` | Capabilities: bits `[3:0]=2` (V2); sensor mask `0x0AAD2B` (bits `0, 1, 3, 5, 8, 10, 11, 13, 15, 17, 19`). Driver picks `0, 1, 15, 19`. |
| 38 | `255.166539` | `W8` | `0x10504` | `0x00000000FFFFF000` | Accel (0) DMA address |
| 39 | `255.166541` | `W4` | `0x10500` | `0xC8001011` | Enable sensor `0` (accel): period=`200` (`0xC8`), sensor=`0`, memory-type=`0` (DRAM), len=`16`, interrupt-disable=`1`, cmd=`1` |
| 40–43 | `255.166544`–`255.167478` | `R4` (×4) | `0x10680` | `0x00000350` | Stale response from previous unload: sensor=`0`, sub=`3`, resp=`5` (disabled), status=`0` |
| 44 | `255.168234` | `R4` | `0x10680` | `0x00000340` | **Accel enabled** (+1.69 ms): sensor=`0`, sub=`3`, resp=`4` (enabled), status=`0` |
| 45 | `255.168245` | `W8` | `0x10504` | `0x00000000FFFFE000` | Gyro (1) DMA address |
| 46 | `255.168247` | `W4` | `0x10500` | `0xC8011011` | Enable sensor `1` (gyro): period=`200`, sensor=`1`, memory-type=`0`, len=`16`, interrupt-disable=`1`, cmd=`1` |
| 47–49 | `255.168249`–`255.169685` | `R4` (×3) | `0x10680` | `0x00000340` | Previous accel response still in register |
| 50–20049 | `255.170212`–`265.168751` | `R4` (×20000) | `0x10680` | `0x000A0340` | Firmware reports sensor `0x0A` (10) enabled, **never** sensor `1`. **Polls for 9,998.5 ms -> 10 s timeout**; gyro marked disabled (`5`). |
| 20050 | `265.168766` | `W8` | `0x10504` | `0x00000000FFFFD000` | Operating-mode (15) DMA address |
| 20051 | `265.168769` | `W4` | `0x10500` | `0xC80F1011` | Enable sensor `15` (`0x0F`, operating-mode): period=`200`, sensor=`15`, memory-type=`0`, len=`16`, interrupt-disable=`1`, cmd=`1` |
| 20052–20054 | `265.168772`–`265.170233` | `R4` (×3) | `0x10680` | `0x000A0340` | Previous response still in register |
| 20055 | `265.170534` | `R4` | `0x10680` | `0x000F0340` | **Operating-mode enabled** (+1.77 ms): sensor=`15`, sub=`3`, resp=`4`, status=`0` |
| 20056 | `265.170547` | `W8` | `0x10504` | `0x00000000FFFFC000` | ALS (19) DMA address |
| 20057 | `265.170549` | `W4` | `0x10500` | `0xC8139011` | Enable sensor `19` (`0x13`, ALS): period=`200`, sensor=`19`, **memory-type=`1` (C2P)**, len=`16`, interrupt-disable=`1`, cmd=`1` |
| 20058–20062 | `265.170552`–`265.172264` | `R4` (×5) | `0x10680` | `0x000F0340` | Previous response still in register |
| 20063–20069 | `265.172785`–`265.175796` | `R4` (×7) | `0x10680` | `0x000D0340` | Intermediate firmware response: sensor `0x0D` (13) enabled |
| 20070–20072 | `265.176801`–`265.177805` | `R4` (×3) | `0x10680` | `0x00110340` | Intermediate firmware response: sensor `0x11` (17) enabled |
| 20073 | `265.178233` | `R4` | `0x10680` | `0x00130340` | **ALS enabled** (+7.68 ms): sensor=`19`, sub=`3`, resp=`4`, status=`0` |
| 20074 | `265.178257` | `R4` | `0x10684` | `0x10065D9B` | Discovery status check: bits `[5:3]` = `3` (non-zero -> OK) |
| 20075 | `265.182151` | `R4` | `0x10690` | `0x00000000` | Clear-interrupt check: 0 pending, so `0x10694` is not written |
| 20076–20079 | `265.209760`–`265.215998` | `R4` (×4) | `0x1050C` | `0x042BFFF0` | Tablet-mode driver probe & initial polls: mode=`0`, angle=`1023`, on-table=`3`, in-bag=`2` |
| 20080–20952 | `265.386503`–`329.306540` | `R4` (interleaved) | `0x10514`, `0x1050C` | `0x808D000B`..`0x808D002E`, `0x0427FFF0` -> `0x0426FFF0` -> `0x0425FFF0` | Steady-state 200 ms polling of ALS (`0x10514`) and operating-mode (`0x1050C`) across `laptop`, `tent`, `stand`, `tablet`, `laptop-again`. (Accelerometer is read from DMA RAM, so it produces no MMIO traffic.) |
| 20953 | `329.391812` | `MARK` | — | `R5MARK unload` | Driver unload begins; tablet-mode switch unregistered first |
| 20954–20955 | `329.396193`–`329.396198` | `W8`, `W4` | `0x10504`, `0x10500` | `0`, `0x00001012` | Disable sensor `0` (accel) |
| 20956–20957 | `329.396200`–`329.396713` | `R4` (×2) | `0x10680` | `0x00130340` -> `0x00000350` | **Accel disabled** (+0.52 ms) |
| 20958–20959 | `329.396723`–`329.396724` | `W8`, `W4` | `0x10504`, `0x10500` | `0`, `0x000F1012` | Disable sensor `15` (operating-mode) |
| 20960–41007 | `329.396726`–`339.396745` | `R4` (~×20000, interleaved with 200 ms ALS reads) | `0x10680` | `0x00000350` -> `0x000D0350` -> `0x00110350` | Firmware reports sensor `0x0D` and sensor `0x11` disabled, **never** sensor `0x0F`. **Polls for 10,000 ms -> 10 s timeout.** |
| 41008–41009 | `339.396760`–`339.396762` | `W8`, `W4` | `0x10504`, `0x10500` | `0`, `0x00131012` | Disable sensor `19` (ALS) |
| 41010–41011 | `339.396765`–`339.397684` | `R4` (×2) | `0x10680` | `0x00110350` -> `0x00130350` | **ALS disabled** (+0.92 ms) |
| 41012 | `339.731202` | `W4` | `0x10500` | `0x00000018` | Stop all sensors (cmd=`8`, interrupt-disable=`1`) |
| 41013 | `339.731917` | `R4` | `0x10690` | `0x00000000` | Clear-interrupt check: 0 pending |
| 41014 | `339.732247` | `UNMAP` | — | — | BAR 2 unmapped |

### 9.2 Differences Between Source and Recording

1. **Seven extra advertised sensor bits in `0x1068C`:** The hardware returned `0x00AAD2B2` (mask `0x0AAD2B`, 11 bits set: `0, 1, 3, 5, 8, 10, 11, 13, 15, 17, 19`). The Linux source only knows 7 sensor bit positions (`0, 1, 2, 15, 16, 19, 22`) and ignores bits `3, 5, 8, 10, 11, 13, 17`.
2. **Gyroscope (index 1) advertised but fails to start (10 s stall):** Although bit 1 is set in `0x1068C`, enabling sensor `1` causes the firmware to put `0x000A0340` (sensor `10`, enabled) in `0x10680` and never acknowledge sensor `1`, causing a 10-second timeout during every probe.
3. **Intermediate firmware responses for unlisted sensor IDs (`0x0D`, `0x11`):** Enabling ALS (`0x13`) caused `0x10680` to step through `0x000D0340` (sensor 13) and `0x00110340` (sensor 17) before settling on `0x00130340` (sensor 19). Similarly, disabling operating-mode (`0x0F`) stepped through `0x000D0350` and `0x00110350`. The source does not document these sensors or this cascading response behavior.
4. **Operating-mode (index 15) disable never acknowledged (10 s stall on unload):** Disabling sensor `15` never produced `0x000F0350`, causing a 10-second timeout during unload.
5. **Operating-mode register `0x1050C` never populates mode or hinge angle:** The source expects bits `[2:0]` to be `1` (laptop) or `3` (tablet) when sensor `15` is enabled. On the recorded hardware, bits `[2:0]` stayed `0`, bits `[13:4]` stayed `0x3FF` (`1023`), and bits `[31:28]` stayed `0` across all postures, while bits `[19:16]` (on-table and in-bag fields) did change.
6. **ALS `0x10680` bit 2 (output-in-mailbox flag) is `0`:** Even though ALS was enabled with memory-type bit `1` (C2P register), the firmware's response `0x00130340` had bit 2 = `0` (not `1`).
7. **ALS `0x10514` upper bits:** The source masks `0x10514` with `0x7FFF` and does not describe bits `[31:15]`. In the recording, bits `[31:16]` were always `0x808D`.
8. **Accelerometer scale vs. HID descriptor:** The source divides raw DMA values by `1000` and declares unit exponent `-2` (`0.01 g`), which would imply `±100` at `1 g`. The recording shows `±9` at `1 g`, a 10× discrepancy (Section 6.1).
9. **Polling timer runs during unload disable loop:** In the recording, the 200 ms polling timer continued reading `0x10514` (ALS) every ~208 ms throughout the 10-second timeout while disabling sensor `15`, because the driver cancels the polling timer *after* the per-sensor disable loop rather than before.
10. **Unaligned 64-bit MMIO writes:** The source uses a 64-bit write to `0x10504` (which is 4-byte aligned, not 8-byte aligned); the recording confirms x86-64 executed 8-byte MMIO stores (`W8`) at `0x10504`.

---

## 10. Why Linux Gave No Folded Signal on This Computer (and What the Hardware Could Still Offer)

### Why Linux reported no tablet-mode change

1. **SFH tablet-mode switch (`0x1050C`):** Because `0x1068C` advertised sensor index `15` (operating-mode) and the firmware acknowledged `Enable sensor 15` (`0x000F0340`), Linux registered its SFH tablet-mode switch input device and polled `0x1050C` every 200 ms. `[both]`
2. The Linux tablet-mode driver checks **only** `bits[2:0] == 3` in `0x1050C` to assert tablet mode (`1` = laptop, `3` = tablet). `[source]`
3. Throughout the entire recording (probe, laptop, tent, stand, tablet, laptop-again), `0x1050C` bits `[2:0]` remained **`0`** (logged by Linux's debug output as `mode=0`), bits `[31:28]` (device mode) remained **`0`**, and bits `[13:4]` (hinge angle) remained **`0x3FF` (`1023`, invalid/unpopulated sentinel)**. `[recording]`
4. Meanwhile, the platform WMI tablet attribute also remained `0` throughout the entire session, and the ACPI lid switch only changed when the lid was physically closed flat over the keyboard. `[recording]`
5. **Likely root cause:** Computing a hinge angle or laptop-vs-tablet fold state inside SFH firmware requires either a **second accelerometer in the base** (to compare lid gravity vector against base gravity vector) or a **Hall-effect / hinge-angle sensor** wired into MP2. On this computer, the lid accelerometer (index `0`) is present and working, but `0x1050C`'s hinge angle (`0x3FF`) and operating mode (`0`) are never populated by the MP2 firmware — indicating either that no base accelerometer / hinge sensor is connected to MP2, or that the OEM firmware on this board does not run the MP2 posture-fusion algorithm for `0x1050C[2:0]`. *(Note: whether a second sensor exists outside MP2 is not proven by the SFH trace alone.)* `[recording]`

### What the hardware could still offer

1. **Single-accelerometer orientation (available now, proven):** The lid accelerometer (index `0`) reliably distinguishes all four screen rotations (`normal`, `90° left`, `180° / tent`, `90° right`) as well as `flat face-up` and `face-down` (Section 6.1). That is sufficient for **automatic screen rotation** even without a fold switch. `[recording]`
2. **Untested `0x1050C` fields (on-table / in-bag):** In the recording, `0x1050C` was not completely static — it transitioned `0x042BFFF0` (probe) -> `0x0427FFF0` (laptop) -> `0x0426FFF0` (tent) -> `0x0425FFF0` (stand, tablet, laptop-again). However, it did **not** revert from `0x0425FFF0` when folded back to laptop, so it is **not** a reliable fold indicator on its own. `[recording]`
3. **Unexplored advertised SFH sensors:** `0x1068C` advertises seven sensor indices that Linux ignores (`3, 5, 8, 10, 11, 13, 17`), and three of them (`10`, `13`, `17`) actually appeared in `0x10680` responses during probe/unload. None of them were queried or decoded in the recording, so it is unknown whether any of them is a second (base) accelerometer, inclinometer, or custom hinge sensor. `[recording]`

---

## 11. Unknown

The following facts are established by neither the Linux 7.3.6 source nor the 2026-12-25 recording:

1. **Exact sub-1000 scaling of raw `1022:15e4` accelerometer DMA values:** Whether `1 g` in DMA RAM is `9,807` (`10^-3 m/s²`) or `10,000` (`10^-4 g`), because MMIO tracing does not record DMA RAM and Linux divides by `1000` before reporting.
2. **Meaning of the 7 unrecognized sensor bits in `0x1068C` (`3, 5, 8, 10, 11, 13, 17`):** In particular, why starting sensor `1` returned a response for sensor `10` (`0x0A`), and why starting sensor `19` / stopping sensor `15` produced intermediate responses for sensors `13` (`0x0D`) and `17` (`0x11`).
3. **Contents of the operating-mode (index 15) DMA buffer:** A 32-byte DMA buffer (`0xFFFFD000`) was passed to firmware when enabling sensor `15`, but the driver never reads it.
4. **Meaning of `0x10514` upper bits (`0x808D....`)** on ALS reads.
5. **Meaning of `0x10684` bits `[2:0]` and `[31:6]`** (observed value `0x10065D9B`).
6. **Meaning of `0x10680` sub-command field `0x03`** (present in every firmware response).
7. **Purpose of PCI BAR 5 (8 KiB)** on `1022:15e4`.
8. **Exact semantics of `0x1050C` bits `[19:16]` on `1022:15e4` V2** (the transitions `0xB -> 0x7 -> 0x6 -> 0x5` during the fold test).
9. **Interrupt behavior on `1022:15e4` if the interrupt-disable bit is set to `0`:** Not tested in the recording.
10. **Dynamic period changes:** Whether a sensor's period can be changed by re-issuing Enable without first issuing Disable, or what minimum/maximum periods firmware accepts.
11. **Suspend/resume MMIO trace on `1022:15e4`:** The capture's sleep tests ran without the SFH driver under mmiotrace, so suspend/resume register behavior is known from `[source]` only.
12. **Gyroscope, magnetometer, HPD, and ACS hardware behavior:** None of these were active on the recorded computer.
