<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# GPU sensors: one way to read GPU temperatures on every card

Design, 13 Dec 2026. Nothing in it is built yet. GitHub: #4716. The owner answered every design question on 13 Dec 2026 (table below); the implementation follows those answers.

## In plain words

Today R5 cannot tell how warm the graphics chip is. On newer AMD chips the log says "GPU thermal status: unknown". ActivityMonitor shows one temperature, from the first ACPI zone of the board; nothing shows the processor's or the graphics chip's own.

The design gives every GPU driver the same small "sensor" call. AMD, Intel and later NVIDIA each fill it in their own way, with a few lines of their own. Every program reads the same thing, whichever card is in the computer: ActivityMonitor, the Information page in Settings, and later Deskbar.

A program asks with one quiet call, in the style of Haiku's `get_next_team_info()`: "give me the next sensor". It gets a name, a kind (for example "GPU" or "GPU hot spot") and a value in thousandths of a degree. When a card has no sensor, the program simply gets none, and shows nothing or "unknown".

What a card can report differs:

- **AMD** (newer chips): the chip's own power manager keeps a table with the temperatures. R5 asks for that table, as Linux does.
- **Intel** (built-in graphics, such as the X1's): the graphics part has no thermometer of its own. Its heat is the processor's heat. Linux shows no GPU temperature here either.
- **NVIDIA RTX**: R5 has no driver for these cards yet. When one comes, an RTX 20 card reads its temperature from one register. RTX 30, 40 and 50 cards only tell it through their own firmware, which needs a much larger driver first.

## Decisions

| # | Question | Decision | By |
|---|---|---|---|
| 1 | Where the sensor node lives | `/dev/sensors/gpu/<driver>/<n>`, outside `/dev/gpu`; room for `/dev/sensors/cpu/...` later | Owner, 13 Dec 2026 |
| 2 | GPU only, or CPU too | **One call for every temperature:** GPU from the new node, CPU and ACPI zones from Haiku's existing thermal drivers, all in milli-°C | Owner, 13 Dec 2026 |
| 3 | Which library | `libr5power.so`, next to `BPowerRoster` | Owner, 13 Dec 2026 |
| 4 | With `gpu false` or in Safe mode | Sensors stay readable where reading is only a table request after a finished start; their own switch `gpu_sensors false` turns them off | Owner, 13 Dec 2026 |
| 5 | How fresh a reading is | 250 ms: the backend asks the hardware at most once per 250 ms, however many programs read | Owner, 13 Dec 2026 |
| 6 | Where it shows | Information: in the graphics line's detail, no new row. ActivityMonitor: a GPU line only when the card has a sensor | Owner, 13 Dec 2026 |
| 7 | The X1 (Intel built-in graphics) | No GPU temperature, as Linux. The CPU line shows the chip's heat | Owner, 13 Dec 2026 |
| 8 | A class now? | **Yes, in the first round:** `BSensorRoster` with watch messages, built on the C call | Owner, 13 Dec 2026 |
| 8b | Who watches | The power service: it reads the sensors (it already does the thermal trips) and sends a `BMessage` to every watcher, as `BPowerRoster` does. One reader for the whole system | Owner, 13 Dec 2026 |
| 9 | Names the user sees | "GPU" (edge), "GPU hot spot" (junction), "GPU memory" (memory), by meaning, the same on every card | Owner, 13 Dec 2026 |
| 10 | Clocks and load | **In the first round too:** the AMD GFX clock, memory clock and GPU load from the same SMU table, next to the temperatures and the throttle field | Owner, 13 Dec 2026 |

Mockups of what the owner chose for question 6 and 9 are under "Where it shows" below.

## What exists (inventory, 13 Dec 2026)

| Piece | What exists (file, call) | New in this design |
|---|---|---|
| R5 GPU interface | `r5_gpu.h` (`distro/graphics/headers/private/r5gpu`), version 1.0, calls `+ 0` (`GET_INFO`) to `+ 34` (`FENCE_PAGE`). `GET_INFO` = common part + vendor block with its own size and version | One call at the end: `R5_GPU_GET_SENSORS` (`+ 35`, the next free number when it lands), structs `r5_gpu_sensors` and `r5_gpu_sensor` |
| Shared core and backends | `r5gpu/r5_gpu_core.cpp`, `r5_gpu_backend_ops` in `r5_gpu_backend.h` (a null entry answers `B_NOT_SUPPORTED`). AMD in `radeon_hd/r5_gpu.cpp`; Intel in `intel_extreme` (PR #5328, I2b, draft) | One entry at the end of `r5_gpu_backend_ops`: `read_sensors(info, buffer, length)`. The core answers the call; the backend fills it |
| Render node | `/dev/gpu/<driver>/<n>`. Published only when `gfx9_kernel`, `gfx9_irq` and `gfx9_gart` are on (default only on a release-supported GPU); on Intel only with `gpu_render true`. Every `open()` takes a PASID, a page-table root in VRAM and a place in the open limit (`gpu_open()`, `gpu_file_root()`) | A small read-only **sensor node** per GPU, published by the vendor driver whatever the render switches say. No PASID, no address space, no open limit. Answers only `GET_INFO` (common part) and `GET_SENSORS` |
| AMD temperature | `radeon_thermal_query()` in `radeon_hd/sensors.cpp` (Haiku, R5 snippet): registers for Evergreen to Southern Islands, `-1` on DCN. Logged once at start (`GPU thermal status`), read by nothing else | On SMU v12 (Renoir, Cezanne, Barcelo): the SMU metrics table, `GfxTemperature` and `SocTemperature`, through `r5_smu12.cpp` and its lock. The older register path is kept and becomes that chip family's `read_sensors` |
| Intel GPU | `intel_extreme/power.h` has `INTEL6_RPSTAT1` (`0xA01C`) and the `CAGF` field, used by nothing yet. No temperature register | None for the temperature (see "Intel"). The current GPU clock is one register, for later |
| NVIDIA | Haiku's `nvidia` driver: cards up to the GeForce 7 era (device IDs up to `0x07e1`), display only, no R5 GPU interface. Nothing for RTX | Nothing now. The interface leaves room (see "NVIDIA") |
| CPU and board temperatures | Haiku drivers in `drivers/power/`: `amd_thermal` (Zen, `power/amd_thermal/<n>`, tenths of °C), `pch_thermal` (Intel PCH, includes `0x02f9`, the X1's Comet Lake PCH), `acpi_thermal` (ACPI zones, tenths of kelvin). Each answers `drvOpGetThermalType` (`B_DEVICE_OP_CODES_END + 10001`) with its own struct, and `read()` with a text. Only ActivityMonitor reads one of them (below) | The user call reads them too, so CPU and GPU come out in the same form (question 2) |
| User library | `libr5power.so` (`BPowerRoster`, `<PowerRoster.h>`): batteries, AC, profile, sleep. POWER.md lists "Temperatures and trips" as step 3 | One C call at the end of a LibR5 library (question 3), described in `docs/LIBR5.md` and R5Book |
| ActivityMonitor | Haiku `src/apps/activitymonitor`: one `DataSource` subclass per line. It already has `ThermalDataSource` ("Temperature", value in micro-°C, label = the zone's device name). `SystemInfoHandler` opens only `/dev/power/acpi_thermal/0` and parses the `read()` text for "Current Temperature:". A TODO there says the ioctl gives raw values without the kelvin fix-up and a different format per `*_thermal` driver, so other drivers were left out. R5 has only `ActivityView.cpp` in `distro/rest` | `ThermalDataSource` grows into one line per sensor through the new call (as `CPUUsageDataSource` has one line per CPU); `DataSource.cpp`/`.h`, `SystemInfo*.cpp` copied into `distro/rest` under the overlay rules |
| Settings › Information | `InformationModule.cpp` `graphics_detail()`: opens `/dev/gpu/radeon_hd/0` read-write for `GET_INFO` and shows "Hardware accelerated" or "Drawn by the processor (software)" | The temperature on the graphics line (question 6). It reads through the user call, not the render node |

## What the inventory shows

1. **Polling the render node is wrong.** Opening it creates a GPU address space and counts against the per-team and per-user open limit. ActivityMonitor reads once a second; Deskbar would read all the time. A sensor reading must not cost a page table.
2. **The render node is often absent.** On every AMD chip that is not release-supported, on Intel without `gpu_render true`, with `gpu false`, and in Safe mode there is no render node. The temperature can still be read in all of those cases. So the sensor node is published by the vendor driver on its own.
3. **The sensor node cannot live under `/dev/gpu/`.** Mesa's WSI (`distro/mesa/wsi/wsi_common_haiku.cpp`) and the R5 DRM library treat every directory in `/dev/gpu` as a GPU driver and open `/dev/gpu/<dir>/0`. A `sensors` directory there would look like a driver.
4. **Haiku has a pattern, but not a common one.** Haiku's thermal drivers publish under `/dev/power/<driver>/<n>` and answer `drvOpGetThermalType`, but every driver has its own struct and unit (tenths of kelvin for ACPI, tenths of °C for `amd_thermal`). Haiku's own ActivityMonitor runs into this: it reads only the first ACPI zone, as text, and its TODO names the per-driver formats as the reason it reads no other driver. A common call fixes that TODO as well. There is nothing to copy for the reader; the nearest shape for the call is `get_next_team_info()` / `get_next_area_info()`: a cookie, an info struct, `status_t`.
5. **Linux names the AMD APU values by meaning.** `renoir_ppt.c` (v6.18, `renoir_read_sensor()` and `renoir_get_smu_metrics_data()`): `AMDGPU_PP_SENSOR_EDGE_TEMP` is `GfxTemperature`, `AMDGPU_PP_SENSOR_HOTSPOT_TEMP` is `SocTemperature`, both in 1/100 °C. The same table has `ThrottlerStatus`, the GFX and memory clocks, the GPU load and the power. Discrete cards have edge, junction and memory as separate sensors; an APU has only these two.

## Kernel side

### The call

`R5_GPU_GET_SENSORS = R5_GPU_OP_BASE + 35`, added at the end of the enum in `r5_gpu.h`. `R5_GPU_API_MINOR` goes to 1. Nothing that shipped changes. An older kernel answers `B_UNSUPPORTED`, which the reader treats as "no sensors".

It is answered on the sensor node and on the render node (the render node only because it costs nothing there; no program has to use it).

```c
/* Kinds. A number never changes; a new kind is added at the end.
 * The unit follows from the kind. */
#define R5_GPU_SENSOR_TEMP_EDGE       1u  /* milli-°C; APU: the GFX value */
#define R5_GPU_SENSOR_TEMP_JUNCTION   2u  /* milli-°C; hottest point; APU: SoC */
#define R5_GPU_SENSOR_TEMP_MEMORY     3u  /* milli-°C; discrete cards */
/* Filled on AMD SMU v12 in the first round (decision 10): */
#define R5_GPU_SENSOR_CLOCK_GFX       4u  /* kHz, current */
#define R5_GPU_SENSOR_CLOCK_MEMORY    5u  /* kHz, current */
#define R5_GPU_SENSOR_LOAD_GFX        6u  /* per mille, 0..1000 */
/* Room, not filled in the first round: */
#define R5_GPU_SENSOR_POWER           7u  /* milliwatt */
#define R5_GPU_SENSOR_FAN             8u  /* rpm */

/* Why the card is slower than it could be. Vendor-neutral groups, as
 * Linux's smu_cmn_get_indep_throttler_status() groups them. */
#define R5_GPU_THROTTLE_THERMAL  1u
#define R5_GPU_THROTTLE_POWER    2u   /* package or PPT limit */
#define R5_GPU_THROTTLE_CURRENT  4u   /* TDC, EDC */
#define R5_GPU_THROTTLE_OTHER    8u

#define R5_GPU_SENSOR_MAX 16u

typedef struct {
	uint32_t	kind;		/* R5_GPU_SENSOR_* */
	uint32_t	flags;		/* 0 now */
	int64_t		value;		/* the kind's unit */
} r5_gpu_sensor;

typedef struct {
	uint32_t	size;
	uint32_t	version;	/* 1 */
	uint32_t	count;		/* out: sensors filled */
	uint32_t	throttle;	/* out: R5_GPU_THROTTLE_*; 0 = none or unknown */
	uint64_t	time;		/* out: system_time() of the reading */
	uint8_t		_reserved[32];
	r5_gpu_sensor	sensor[R5_GPU_SENSOR_MAX];
} r5_gpu_sensors;
```

A sensor the card does not have is left out, not reported as 0. `count` 0 is a valid answer.

### Core and backends

- `r5_gpu_backend_ops` gets `int (*read_sensors)(void* info, void* buffer, size_t length)` at the end. A null entry (NVIDIA, a chip without sensors) gives `count` 0.
- The core checks `size` and `version`, copies to and from user memory (SMAP rules, `user_memcpy`), and calls the backend. It holds no GPU lock for this; the backend takes the lock its hardware needs (on AMD the SMU lock in `r5_smu12.cpp`).
- **One reading for everybody.** As Linux does in `smu_cmn_get_metrics_table()`, the backend keeps the last table and its time, and asks the hardware again only when it is older than 250 ms (decision 5; Linux uses 1 ms). Ten programs that read at once cost one SMU message.
- **Throttle line.** When `throttle` changes from 0 to non-zero, the backend writes one syslog line (`radeon_hd: gpu throttled: thermal`), and one when it returns to 0. That is step 2 of #4716.

### The sensor node

- Path (decision 1): `/dev/sensors/gpu/<driver>/<n>`, for example `/dev/sensors/gpu/radeon_hd/0`. Outside `/dev/gpu`, so Mesa and the DRM library never see it; room for `/dev/sensors/cpu/...` later.
- Published by the vendor driver at the same point as its display device, also when the render node is not. Opened read-only. Mode 0444: reading a temperature needs no rights.
- Hooks in the core (`r5_gpu_sensor_hooks`): `open` (no allocation), `ioctl` (`GET_INFO` common part with `vendor_block_size` 0, `GET_SENSORS`), `close`, `free`.
- `gpu false`, Safe mode (decision 4): the node stays, as long as reading is only a table request after a start that finished (on AMD: the SMU was up before R5 started, as on every APU). `gpu_sensors false` in the vendor's driver settings turns the node off. Where reading would need the GPU start itself, the node is not published while the GPU is off.

## Per vendor

### AMD (`radeon_hd`)

- **SMU v12 (Renoir, Cezanne, Barcelo):** the metrics table through the SMU mailbox and `TransferTableSmu2Dram`, into a buffer the SMU can reach (existing VRAM/GART helpers), with `r5_smu12.cpp`'s lock, so nothing races the GPU start. Edge = `GfxTemperature`, junction = `SocTemperature`, both × 10 for milli-°C; `ThrottlerStatus` mapped to the four groups as Linux maps it. From the same table (decision 10), as `renoir_read_sensor()` reads them: the GFX clock (`AMDGPU_PP_SENSOR_GFX_SCLK`), the memory clock (`AMDGPU_PP_SENSOR_GFX_MCLK`) and the GPU load (`AMDGPU_PP_SENSOR_GPU_LOAD`), each converted to the kind's unit; the exact fields and scale come from `renoir_get_smu_metrics_data()` in the implementation round. **Reference first:** every SMU message and the table transfer compared against the Linux trace of the test hardware (`generated/linux-live/out/trace.txt`, `docs/HARDWARE-BRINGUP.md`) before the first boot, as #4716 says. The PSP and SMU order of the GFX9 contracts does not change: the reading happens only after the start finished, never inside it.
- **Older chips (Evergreen to Southern Islands):** the existing `radeon_thermal_query()` registers, as edge.
- **Other DCN chips:** `count` 0 until each family gets its own table, chosen through the existing device table. They never touch the legacy register.
- **Discrete cards later:** edge, junction and memory from their own SMU table. The kinds are already there.

### Intel (`intel_extreme`)

Checked against Linux v6.18 i915 on 13 Dec 2026:

- **No GPU temperature on built-in graphics.** `i915_hwmon.c` returns early with `if (!IS_DGFX(i915))`: the hwmon temperature (`PCU_PACKAGE_TEMPERATURE`) exists only for discrete Intel cards. Built-in graphics share the processor's package, and Linux shows that heat only as the CPU's (`coretemp`, MSR `IA32_PACKAGE_THERM_STATUS`), not as the GPU's.
- **No throttle reasons on the X1's generation.** `intel_gt_perf_limit_reasons_reg()` returns an invalid register below graphics version 11 ("GT0_PERF_LIMIT_REASONS is available only for Gen11+"). The X1's GPU (`0x9b41`) is version 9.
- **The current clock is one register,** for later: `GEN6_RPSTAT1` (`0xA01C`), field `GEN9_CAGF_MASK` (bits 31:23) on version 9 to 11 (`intel_rps_get_cagf()`), in units of 50/3 MHz. It needs forcewake, and R5 does not run RPS yet (I2b: the GPU runs at its boot clock), so it shows a fixed number until power management (step I6) exists.
- **What the X1 already has:** `pch_thermal` knows the X1's PCH (`0x02f9`), and ACPI zones through `acpi_thermal`. Neither is the GPU. Haiku has no driver for the Intel package temperature (no `coretemp`).

So the Intel backend in the first round is empty (`read_sensors` null, `count` 0). That fits the brief's rule "the Intel backend only if it is a few registers": for a temperature there is no register. The X1 shows no GPU temperature; its CPU line shows the chip's heat (decision 7), from `pch_thermal` and the ACPI zones until an Intel package-temperature driver exists.

### NVIDIA (for example an RTX card)

Checked against Linux v6.18 nouveau on 13 Dec 2026:

- **R5 has no driver for RTX cards.** Haiku's `nvidia` driver stops at the GeForce 7 era and has no R5 GPU interface. Until an NVIDIA kernel driver exists there is no node to publish and nothing to fill. The interface needs no change for it.
- **RTX 20 (Turing, TU102 to TU117):** nouveau uses `gp100_therm` there. `gp100_temp_get()` reads one register, `0x020460`: bit 29 says the value is valid, bits 16:3 hold the temperature, `>> 8` gives whole degrees. That is a backend of a few lines, once a driver maps the card's registers.
- **RTX 30, 40 and 50 (Ampere, Ada, Blackwell):** nouveau has no `therm` entry for these chipsets, only `gsp`. The temperature comes from NVIDIA's GSP firmware through its RPC calls, which needs the whole GSP start (firmware load, message queues) first. That is the NVK route of the roadmap, not a sensor task.
- **Licensing for later:** nouveau is MIT; reading it as a reference fits R5. NVIDIA's open kernel modules are dual MIT/GPL; that report is made when a driver is planned, not here.

## User side

### The call (recommended shape)

A quiet query, so a C function with the `r5_` prefix, shaped like Haiku's `get_next_team_info()`:

```c
typedef struct {
	char		device[B_PATH_NAME_LENGTH];	/* node it came from */
	char		label[B_OS_NAME_LENGTH];	/* "GPU", "GPU hot spot", "CPU" */
	uint32		source;		/* B_SENSOR_SOURCE_GPU, _CPU, _ZONE */
	uint32		kind;		/* R5_GPU_SENSOR_* for a GPU; TEMP_EDGE for others */
	uint32		index;		/* which GPU or CPU, 0 first */
	uint32		throttle;	/* GPU only: R5_GPU_THROTTLE_* */
	int64		value;		/* milli-°C for a temperature */
	bigtime_t	time;
} r5_sensor_info;

status_t _r5_get_next_sensor_info(int32* cookie, r5_sensor_info* info,
	size_t size);
#define r5_get_next_sensor_info(cookie, info) \
	_r5_get_next_sensor_info((cookie), (info), sizeof(*(info)))
```

- `B_OK` per sensor, `B_BAD_VALUE` when there are no more (as `get_next_team_info()`). The `size` argument keeps old callers working when the struct grows, as Haiku's `_get_next_team_info()` does.
- It walks `/dev/sensors/gpu/*/*` with `GET_SENSORS`, and (decision 2) `/dev/power/amd_thermal`, `pch_thermal` and `acpi_thermal` with their existing `drvOpGetThermalType`, converted to milli-°C. The labels are translated with `B_TRANSLATE` in the program, not in the library: the library gives a fixed English label and the kind.
### The class: `BSensorRoster` (decision 8)

In `libr5power.so`, header `<SensorRoster.h>` next to `<PowerRoster.h>`, in the same shape as `BPowerRoster` (no namespace, as that class; private data pointer and `_reserved[8]`; new calls at the end). It is built on the C call:

```cpp
const uint32 kMsgSensorChanged = 'r5sn';

enum sensor_change {
	B_SENSOR_THROTTLE_CHANGED	= 1,	// int32 "index", uint32 "throttle"
	B_SENSOR_LIST_CHANGED		= 2		// a GPU or zone came or went
};

class BSensorRoster {
public:
								BSensorRoster();
								~BSensorRoster();
			status_t			InitCheck() const;

			int32				CountSensors() const;
			status_t			GetSensorInfo(int32 index,
									r5_sensor_info* info) const;

	// Changes reach the target as kMsgSensorChanged. A program never polls.
	static	status_t			StartWatching(BMessenger target);
	static	status_t			StopWatching(BMessenger target);
};
```

- **Reading** needs no service and no rights: `GetSensorInfo()` reads the devices through the C call, so it also works in Safe mode.
- **Watching** goes through the power service (decision 8b), as `BPowerRoster::StartWatching()` does: the service reads the sensors once a second (it does the thermal trips anyway), and sends `kMsgSensorChanged` when a throttle starts or ends, or a sensor comes or goes. It does not send a message for every new temperature: a graph that wants the value reads it, as ActivityMonitor does. Without the service, `StartWatching()` returns `B_NO_INIT`, as `BPowerRoster::GetSettings()` does.
- The throttle log line stays in the kernel; the message is for programs (later: a notification or a Deskbar sign).

### ActivityMonitor

- No new kind of line: Haiku's `ThermalDataSource` ("Temperature", °C) stays and becomes one line per sensor, the way `CPUUsageDataSource` makes one line per CPU (`CopyForCPU()`). Its label is the sensor's label ("GPU", "GPU hot spot", "CPU", or the ACPI zone's name as today).
- `SystemInfoHandler` reads the values with `r5_get_next_sensor_info()` instead of parsing `/dev/power/acpi_thermal/0`'s text. The ACPI zone line keeps working as it does now. The files are copied into `distro/rest` (Haiku header kept, R5 parts in SPDX snippets).
- A GPU line is offered only when a GPU sensor exists (decision 6). With decision 10, two more lines on AMD: "GPU clock" (MHz, like `CPUFrequencyDataSource`) and "GPU load" (percent, like `CPUUsageDataSource`).

### Settings › Information

- The graphics line gets the temperature in its detail, for example "Hardware accelerated · 48 °C". No new row, so the page still fits 1030 × 610 without a scrollbar (decision 6). Without a GPU sensor the detail stays as it is today.
- `graphics_detail()` then reads `GET_INFO` from the sensor node, so the page no longer opens the render node read-write (finding 1). The layout, order and descriptions stay as `AGENTS.md` fixes them.

### Deskbar (later)

A Deskbar replicant only after the call has shipped and been checked on hardware; not part of this design's first round.

### Where it shows (mockups of decisions 6 and 9)

```
Settings › Information
┌──────────────────────────────────────────┐
│ Graphics    AMD Radeon Graphics          │
│             Hardware accelerated · 48 °C │
│ Display     1920 × 1080                  │
└──────────────────────────────────────────┘

ActivityMonitor, lines (AMD APU)
  ☑ Temperature (ACPI zone)   41 °C
  ☑ CPU                       55 °C
  ☑ GPU                       48 °C
  ☐ GPU hot spot              52 °C
  ☐ GPU clock                 1600 MHz
  ☐ GPU load                  37 %
A computer without a GPU sensor (the X1, QEMU) has no GPU lines.
```

## What does not change

- The GFX9 contracts, the PSP and SMU order, the render node and its calls `+ 0` to `+ 34`, the AMD and Intel vendor blocks.
- `radeon_thermal_query()`'s register path for the older chips.
- Haiku's thermal drivers and their `drvOpGetThermalType`.
- `libbe`: nothing is added to it.

## The implementation round (after the answers)

1. `r5_gpu.h` (`+ 35`, structs, minor 1), the core's sensor hooks and `read_sensors` entry, the sensor node in `radeon_hd`.
2. AMD SMU v12 backend, reference first against the Linux trace, all differences in one change.
3. The C call and `BSensorRoster` in `libr5power.so`; the watch path in the power service; `docs/LIBR5.md`, R5Book (`power-kit.html`), `docs/GPU-ARCHITECTURE.md` (calls table), `docs/POWER.md` (the temperature row).
4. ActivityMonitor (temperature, clock and load lines) and the Information page.
5. Tests: QEMU (no AMD GPU) shows no GPU sensor and nothing breaks; one boot on the test hardware shows a plausible GPU value next to Linux's `sensors` on the same machine, and a throttle line under load if the chip throttles. Intel and NVIDIA have nothing to test for the temperature.

## The questions as they were asked

All answered by the owner on 13 Dec 2026; the answers are the decisions table at the top. The recommended option was chosen everywhere except 8 (the class comes in the first round) and 10 (clocks and load come in the first round).

1. **Where the sensor node lives.** (a) `/dev/sensors/gpu/<driver>/<n>` (recommended: outside `/dev/gpu`, room for CPU later); (b) `/dev/power/<driver>_gpu/<n>`, next to Haiku's thermal drivers; (c) only the render node (cheapest, but costs a page table per read and is absent on most machines).
2. **GPU only, or CPU too.** (a) One call for every temperature: GPU from the new node, CPU and ACPI zones from Haiku's existing drivers (recommended: ActivityMonitor shows CPU and GPU side by side, as #4716 asks); (b) GPU only now, CPU in its own issue.
3. **Which library.** (a) `libr5power.so`, next to `BPowerRoster` (recommended: POWER.md already lists temperatures there, and Settings links it); (b) a new `libr5sensors.so`; (c) wait for the Graphics Kit (`libr5graphics.so`, not built yet).
4. **With `gpu false` or in Safe mode.** (a) Sensors stay readable on chips where reading is only a table request after a finished start, with their own switch `gpu_sensors false` (recommended); (b) every GPU switch off means no sensors either.
5. **How fresh a reading is.** (a) 1 ms, as Linux (`smu_cmn_get_metrics_table()`); (b) 250 ms, so a busy reader cannot keep the SMU busy (recommended); (c) 1 s.
6. **Where it shows, and what "no sensor" looks like.** (a) Information: in the graphics line's detail; ActivityMonitor: a line only when a sensor exists (recommended); (b) always show the line, with "unknown".
7. **The X1 (Intel built-in graphics).** (a) Show no GPU temperature, as Linux does; the CPU line covers the heat (recommended); (b) show the CPU package temperature on the GPU line, labelled as shared; this needs a new Intel package-temperature driver, which Haiku does not have.
8. **A class now?** (a) Only the C call now; a `BSensorRoster` with watch messages when a program needs to hear about throttling without polling (recommended); (b) the class in the first round too.
9. **Names of the kinds the user sees.** (a) "GPU" for edge, "GPU hot spot" for junction, "GPU memory" for memory (recommended); (b) the hardware names ("Graphics", "SoC").
10. **Clocks, load and power.** (a) Only temperatures and the throttle field in the first round; the other kinds are reserved (recommended); (b) also the AMD GFX clock and load from the same table, since it is already fetched.
