<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
# GPU sensors: one way to read GPU temperatures on every card

Design, 13 Dec 2026. Built the same day in one round (PR #5351; first run on a computer on 13 Dec 2026, `docs/changelog/2026-W50.md`); "As built" below lists where the code differs from this text and why. GitHub: #4716. The owner answered questions 1 to 10 on 13 Dec 2026 (table below). The owner then added GPU activity, ActivityMonitor, its fixes and its look, saw the mockup and answered questions 11 to 22 the same day. Every decision is in the table below.

## In plain words

Today R5 cannot tell how warm the graphics chip is. On newer AMD chips the log says "GPU thermal status: unknown". ActivityMonitor shows one temperature, from the first ACPI zone of the board; nothing shows the processor's or the graphics chip's own.

The design gives every GPU driver the same small "sensor" call. AMD, Intel and later NVIDIA each fill it in their own way, with a few lines of their own. Every program reads the same thing, whichever card is in the computer: ActivityMonitor, the Information page in Settings, and later Deskbar.

A program asks with one quiet call, in the style of Haiku's `get_next_team_info()`: "give me the next sensor". It gets a name, a kind (for example "GPU" or "GPU hot spot") and a value in thousandths of a degree. When a card has no sensor, the program simply gets none, and shows nothing or "unknown".

What a card can report differs:

- **AMD** (newer chips): the chip's own power manager keeps a table with the temperatures. R5 asks for that table, as Linux does.
- **Intel** (built-in graphics, such as the X1's): the graphics part has no thermometer of its own. Its heat is the processor's heat. Linux shows no GPU temperature here either.
- **NVIDIA RTX**: R5 has no driver for these cards yet. When one comes, an RTX 20 card reads its temperature from one register. RTX 30, 40 and 50 cards only tell it through their own firmware, which needs a much larger driver first.

The second part is what the Windows Task Manager shows: how busy each part of the graphics chip is (3D, compute, video), how much of its memory is used, and which program uses it. Most of that R5's own GPU code can count itself, the same way for every card. ActivityMonitor shows it in its usual graphs, gets a cleaner R5 look, and its known bugs are fixed in the same round.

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

| 11 | Per engine or one total | One graph line per engine class the card has (3D, Compute, Copy, Video decode, Video encode) | Owner, 13 Dec 2026 |
| 12 | Which figure when both exist | The core's measured busy time for the engines R5 drives; the firmware figure only for engines R5 does not drive | Owner, 13 Dec 2026 |
| 13 | Sample rate | ActivityMonitor's own update interval (default 1 s); the SMU is read at most every 250 ms | Owner, 13 Dec 2026 |
| 14 | Engines R5 does not drive | Left out of the menu until R5 submits to them | Owner, 13 Dec 2026 |
| 15 | A buffer shared between programs | Counts for the program that made it, as Linux | Owner, 13 Dec 2026 |
| 16 | Who sees which programs | Everyone sees every program's GPU use, as Haiku's team info | Owner, 13 Dec 2026 |
| 17 | Where the activity calls live | `libr5power.so`, with the sensors; `BSensorRoster` gets the activity calls | Owner, 13 Dec 2026 |
| 18 | Where per-program GPU use shows | ProcessController in Deskbar: a GPU bar per team next to CPU and memory (F7, the wording of #19475, comes along) | Owner, 13 Dec 2026 |
| 19 | Layout | Each graph view in a `BCard`, equal cards, two columns | Owner, 13 Dec 2026 |
| 20 | Line colours | The first line takes the accent; the others keep Haiku's per-source colours, checked in light and dark. No palette call in libr5ui | Owner, 13 Dec 2026 |
| 21 | Glass | Glass behind the window and the menu bar in the GPU mode, the cards opaque; the plain panel without the GPU | Owner, 13 Dec 2026 |
| 22 | Settings window | Haiku's own small settings window stays, in theme colours | Owner, 13 Dec 2026 |

Mockups of what the owner chose for question 6 and 9 are under "Where it shows" below; the ActivityMonitor mockup is `docs/design/activitymonitor-mockup/index.html`.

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

## GPU activity (added 13 Dec 2026, owner)

The owner added a second part after the first ten answers: the interface also covers GPU **activity**, as the Windows Task Manager shows it. That means load per engine (3D, compute, copy, video decode, video encode, where the card has them), memory use (dedicated VRAM, and shared memory the GPU uses through the GART), and per-program GPU use. It is a first-class part of the interface, with the same vendor-neutral fields and per-vendor backends as the temperatures. Questions 11 to 17 are about it.

### Where Linux gets it

| What | AMD (amdgpu, v6.18) | Intel (i915, v6.18) |
|---|---|---|
| Load of the whole GPU | SMU v12 metrics table: `AverageGfxActivity` and `AverageUvdActivity` (video), in 1/100 % (`smu12_driver_if.h`; `renoir_get_smu_metrics_data()` divides by 100). This is what `AMDGPU_PP_SENSOR_GPU_LOAD` and `VCN_LOAD` return. Tools such as radeontop sample `GRBM_STATUS` (the GUI active bit) instead. That is a register read many times a second, and it measures only the graphics block | Busy time per engine, kept in software: `intel_engine_context_in()` and `intel_engine_context_out()` (`intel_engine_stats.h`) add up the time a context is on the engine. The i915 PMU reports that time |
| Per program | `amdgpu_fdinfo.c`: per open file, `drm-engine-<ip>` in ns per engine type, summed in `amdgpu_ctx_mgr_usage()` from each job's fence times (scheduled to finished), plus `drm-memory-vram` and `drm-memory-gtt` | `i915_drm_client.c`: `drm-engine-<class>` in ns from `intel_context_get_total_runtime_ns()`, plus `drm_print_memory_stats()` |
| Memory of the whole GPU | VRAM and GTT use from the memory manager | The same, through the memory regions |

The pattern on both: **per-program use comes from the kernel's own bookkeeping of jobs and buffers, not from the hardware.** Only the whole-GPU percentage on an AMD APU comes from firmware.

### What the R5 core already knows

- **Jobs.** Each job has `submitted` (`system_time()` at `CS_SUBMIT`, `r5_gpu_core.cpp`), used by the watchdog. Jobs retire in order per ring in the retire thread (`gpu_retire_thread()`). A retire time is not kept yet. Each job belongs to a client (an open file of the render node) and so to a team and a uid (`gpu_client.team`, `.uid`).
- **Engines.** R5 submits to one ring per vendor today: AMD's GFX ring (plus the compute stage, which is opt-in), Intel's `rcs0`. R5 does not drive SDMA (copy) or VCN (video) yet, so the core cannot measure those engines. On an AMD APU the SMU's `AverageUvdActivity` still shows video work, if any is done.
- **Memory.** `GET_INFO` already reports `vram_usage`, `visible_vram_usage` and `gtt_usage` for the whole device (`radeon_hd/r5_gpu.cpp`, summed over the live buffers, a shared buffer counted once). The core keeps each file's VRAM and GTT bytes for its limits (`r5_vram_fits()`, `r5_gtt_fits()` in `r5_gpu_book.h`).

So most of it is already in the core and only needs to be counted and reported. Nothing here needs a new register on AMD or Intel.

### Kernel side

Two more calls at the end of `r5_gpu.h`, answered on the sensor node (and the render node), with the same rules as `GET_SENSORS`. The numbers are the next free ones when they land.

```c
/* Engine classes. A number never changes; new ones at the end. */
#define R5_GPU_ENGINE_3D          1u
#define R5_GPU_ENGINE_COMPUTE     2u
#define R5_GPU_ENGINE_COPY        3u
#define R5_GPU_ENGINE_VIDEO_DEC   4u
#define R5_GPU_ENGINE_VIDEO_ENC   5u
#define R5_GPU_ENGINE_MAX         8u

typedef struct {
	uint32_t	engine;		/* R5_GPU_ENGINE_* */
	uint32_t	flags;		/* R5_GPU_ACTIVITY_MEASURED, _FIRMWARE */
	uint64_t	busy_ns;	/* rises only; 0 at driver start */
	int32_t		percent_x100;	/* the firmware's own figure, -1 none */
	uint32_t	_pad;
} r5_gpu_engine_activity;

/* R5_GPU_GET_ACTIVITY (+ 36): the whole GPU. */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	uint32_t	engine_count;
	uint32_t	_pad;
	uint64_t	time;		/* system_time() of the reading */
	uint64_t	vram_total;
	uint64_t	vram_used;
	uint64_t	shared_total;	/* GART the GPU may use */
	uint64_t	shared_used;
	char		name[64];	/* the card's name, from the device table */
	char		driver[32];	/* the maker's driver that draws, or empty */
	r5_gpu_engine_activity	engine[R5_GPU_ENGINE_MAX];
} r5_gpu_activity;

/* R5_GPU_GET_CLIENTS (+ 37): one row per team that has the GPU open.
 * The caller gives a cookie, as get_next_team_info() does. */
typedef struct {
	uint32_t	size;
	uint32_t	version;
	int32_t		cookie;		/* in and out */
	int32_t		team;
	uint32_t	uid;
	uint32_t	_pad;
	uint64_t	busy_ns[R5_GPU_ENGINE_MAX];	/* index = engine - 1 */
	uint64_t	vram_bytes;
	uint64_t	shared_bytes;
	uint8_t		_reserved[32];
} r5_gpu_client;
```

- **Busy time is measured by the core, the same way for every vendor.** The core notes when a job is written to the ring and when it retires. A team's `busy_ns` adds up its jobs, as Linux's fdinfo does. The GPU's `busy_ns` per engine counts the time at least one job was on that engine, so two waiting jobs are not counted twice. Load in percent is the rise of `busy_ns` over the time between two readings, as ActivityMonitor already computes CPU usage from active time. The core keeps the retire time it does not keep now; nothing else changes in the submit path.
- **The firmware figure is extra.** Where a vendor has its own figure (AMD APU: `AverageGfxActivity`, `AverageUvdActivity` from the same metrics table as the temperature), the backend puts it in `percent_x100`, with `_FIRMWARE` in `flags`. Engines that R5 does not drive (video on AMD) then still show a value. Question 12 decides which figure a program shows when both exist.
- **Memory** comes from what `GET_INFO` already sums, and per team from the core's file accounting. A buffer shared between teams counts for the team that created it (question 15).
- **Backend entries.** `read_activity(info, buffer, length)` for the firmware figure and the card's name, at the end of `r5_gpu_backend_ops`. The busy times and the memory are core code, so a new vendor backend gets them for free. NVIDIA, once a driver exists, has the same core counts.
- **Who may see whom.** Haiku's `get_team_info()` shows every team to everyone. `GET_CLIENTS` does the same for the team and the use, nothing more (no buffer contents, no addresses). Question 16 asks whether a standard account sees only its own teams.

### User side

Next to the sensor call, in the library decision 3 chose:

```c
status_t r5_get_gpu_activity(int32 gpu, r5_gpu_activity_info* info);
status_t _r5_get_next_gpu_client_info(int32 gpu, int32* cookie,
	r5_gpu_client_info* info, size_t size);
#define r5_get_next_gpu_client_info(gpu, cookie, info) \
	_r5_get_next_gpu_client_info((gpu), (cookie), (info), sizeof(*(info)))
```

The `_info` structs copy the kernel fields and add `gpu` (0 first) and the card's name. `BSensorRoster` gets `CountGPUs()`, `GetGPUActivity()` and `GetNextGPUClient()` at the end. There is no watch message for activity: a graph reads it.

## ActivityMonitor (added 13 Dec 2026, owner)

ActivityMonitor stays ActivityMonitor: the same signature, the same settings file, Haiku's `DataSource` model, no second monitor program. The files that change are copied into `distro/rest/src/apps/activitymonitor` (today only `ActivityView.cpp` is there), with Haiku's license and copyright kept and the R5 parts in SPDX snippets.

### New data sources

They sit next to Haiku's in `DataSource.cpp` and appear in the same "add" and "remove" menus and graph views as the existing sources. With more than one GPU there is one set per GPU, named after the card ("AMD Radeon Graphics: 3D").

| Source | Value | Like the existing |
|---|---|---|
| `GPUEngineDataSource` | Load of one engine class in percent, one instance per engine the card reports (3D, Compute, Copy, Video decode, Video encode) | `CPUUsageDataSource` (percent from busy time) |
| `GPUVideoMemoryDataSource` | Dedicated memory (VRAM) used, scale up to `vram_total` | `UsedMemoryDataSource` |
| `GPUSharedMemoryDataSource` | Shared memory (GART) the GPU uses, scale up to `shared_total` | `CachedMemoryDataSource` |
| `ThermalDataSource` (Haiku's, extended) | One instance per sensor: the ACPI zones, the CPU, and the GPU sensors of decision 9 | Itself, one line per sensor |
| GPU clock (decision 10) | `GPUClockDataSource`, MHz | `CPUFrequencyDataSource` |

One instance per sensor, engine or GPU uses `CountInstances()`, `CopyForInstance()` and `Instance()` on `DataSource`. RenkuOS added them for the temperatures (commit `2dc8ae6026`, below); their defaults map to the per-CPU calls, so the CPU sources do not change. They are taken from there with credit, not written a second time.

**Never 0 for "no data".** A source with no instance (no GPU backend, no sensor, QEMU) does not appear in the menus. A source that loses its data while it is shown (the GPU was lost, the node went away) shows "unavailable" in its legend and draws no line, never 0. Haiku's `ThermalDataSource` returns 0 when the temperature is unknown (`NextValue()`, `isnan()`); that is fixed in the same change.

### Per-program GPU use

ActivityMonitor has no process list. Haiku shows per-team data in two places today:

- **ProcessController** (Deskbar, `distro/desktop/src/apps/processcontroller`, already in R5's tree): a menu with one row per team, a CPU bar and a memory bar per row (`TeamBarMenuItem`, `MemoryBarMenuItem`). A GPU bar per team fits its model.
- **Team monitor** (Ctrl+Alt+Del, `distro/rest/src/add-ons/input_server/devices/keyboard/TeamMonitorWindow.cpp`): a list of teams to kill, without usage columns.

Question 18 chooses the place. The mockup shows the ProcessController option.

## ActivityMonitor fixes (added 13 Dec 2026, owner)

These go in with the implementation round. Searched on 13 Dec 2026: open issues on `origin` (titles and bodies, "activitymonitor" and "activity monitor"), the Haiku tickets behind them, `upstream/master`, RenkuOS, and the code itself.

| # | Source | Problem | Fix | Take? |
|---|---|---|---|---|
| F1 | Haiku #17915 (r5os #2921) | The first window is not scaled with the font size: the view starts at a fixed `BRect(0, 0, 300, 200)` and the resize dragger is a fixed 7 px (`kDraggerSize`) | Size both from `be_plain_font` (R5's scaling rule) | Yes |
| F2 | Haiku #17513 (r5os #2770) | High CPU use with the CPU graph on an 8-core machine, rising over time | Reproduce with `-smp 8` in QEMU, then fix the cause in the drawing loop | Yes, after reproducing |
| F3 | Haiku #20169 (r5os #3867) | The network graph keeps the scale of an old peak, so later traffic is a flat line | The adaptive scale shrinks again when the peak has left the visible history | Yes |
| F4 | Haiku #19365 (r5os #3503) | With a VPN the network speed is counted twice (the tunnel and the real interface) | Leave tunnel interfaces out of the total | Yes |
| F5 | Haiku #14880 (r5os #1873) | Removing an ActivityMonitor replicant from the desktop can crash Tracker | Find the cause in `ActivityView`'s replicant code (archive, detach) and fix it there | Yes, after reproducing |
| F6 | Haiku #20282 (r5os #3927), Haiku #19075 (r5os #3384) | CPU speed shows 0 MHz, or odd values on some Atom CPUs | Both are in the kernel's CPU frequency reporting, not in ActivityMonitor. R5 has its own cpufreq v2 (`docs/POWER.md`) | No, out of scope here; checked on hardware separately |
| F7 | Haiku #19475 (r5os #3560) | ProcessController's wording does not match ActivityMonitor | Same words in both | Only if question 18 chooses ProcessController |
| F8 | RenkuOS `99bfc39cd5`, `b62cf03e32`, `2dc8ae6026` (atomozero, 17 Nov to 1 Dec 2026; Haiku's MIT files) | The temperature reads only `/dev/power/acpi_thermal/0`, so it is empty on machines without ACPI zones and shows one zone only | Look at the other `*_thermal` drivers, one graph per sensor, `CountInstances()` / `CopyForInstance()` | Yes, with credit in the file and in `THIRD_PARTY_NOTICES.md`. Then the reader moves to `r5_get_next_sensor_info()` (decision 2) |
| F9 | Code reading, `SystemInfoHandler::Temperature()` | `pread()` into a 256-byte buffer, return value not checked and the text not terminated, then `strstr()`: it can read past the buffer | Check the result and terminate the text. RenkuOS `b62cf03e32` does the same; the new reader replaces the text parsing entirely | Yes |
| F10 | Code reading, `SystemInfoHandler` constructor | `fThermalFD <= 0` treats descriptor 0 as a failure; on a failed `open()` the destructor calls `close(-1)` | `< 0`, and close only a valid descriptor | Yes |
| F11 | Code reading, `ThermalDataSource::NextValue()` | No sensor shows "0 °C" | Rule above: hide, or "unavailable" | Yes |
| — | Haiku `upstream/master` (12 Dec 2026) | Every ActivityMonitor commit up to `7a8abde99b` (17 May 2026, window size limits) | — | Already in R5: the files under `haiku/src/apps/activitymonitor` are identical to `upstream/master` |
| — | R5 issues | No open R5 issue about ActivityMonitor apart from the Haiku tickets above. R5's own change so far is the dark-mode graph background (`c02b2dcfba`, #5208) | — | Kept |

RenkuOS also shows GPU temperatures through a port of Linux amdgpu. That code is GPL-2.0-only and against R5's design, so it is not taken.

## Look (added 13 Dec 2026, owner)

ActivityMonitor gets the R5 look with existing parts only. Read for this: `docs/APPEARANCE-KIT.md`, `docs/LIBR5.md`, `docs/LOOK.md`, `docs/STYLE.md`, R5Book `appearance-effects.html` ("Window effects"), `docs/design/THEMING.md`, and the Settings mockups.

Mockup: [`docs/design/activitymonitor-mockup/index.html`](activitymonitor-mockup/index.html). It shows a light window in the GPU mode with glass, and a dark window without effects (the fallback). Both have CPU, memory, network, temperature and the new GPU sources. The ProcessController option for per-program use is on the same page.

| Piece of the window | Existing class or call that draws it | New |
|---|---|---|
| Tab, frame, corners | The theme's decorator (R5 Modern rounds a titled window) | Nothing |
| Glass behind the window | `BAppearanceKit::set_window_glass()` (`<WindowEffects.h>`). Shown only in the GPU mode with frosted glass on; otherwise the plain theme panel (CPU mode, Safe mode, glass off) | One call in `ActivityWindow`'s constructor (question 21) |
| Menu bar | `BAppearanceKit::BChromeMenuBar` (`<ChromeView.h>`), which draws only its titles on glass | Replaces Haiku's `BMenuBar` in `ActivityWindow` |
| One card per graph view | `BAppearanceKit::BCard`, `B_CARD_DOCUMENT` since 30 Dec 2026, as on Overview (it was `B_CARD_PANEL`) (`<Card.h>`): theme colours, one-pixel border, radius from the font size | Each `ActivityView` sits in a card. Content stays opaque on glass, as the R5Book says |
| Card title | A bold `BStringView` (the box-title rule in `AGENTS.md`) | The view's name ("Processor", "AMD Radeon Graphics: memory") |
| Equal cards in columns | Haiku's `BGridLayout` | A grid of equal cells instead of the stacked views (question 19) |
| The graph and its history | Haiku's `ActivityView` (history, scale, the R5 dark background since #5208) | Grid lines and text in `ui_color()` colours |
| The legend (colour, name, value) | Haiku's `ActivityView` legend | Values in one right-aligned column; "unavailable" in the muted colour |
| Line colours | Haiku's `DataSource::Color()`, fixed per source | The first line takes the accent (`B_CONTROL_HIGHLIGHT_COLOR`). For the other lines there is **no R5 class or call** (no chart palette in libr5ui). Stopped on this piece: question 20 |
| A switch between graphs and a program list, if question 18 chooses ActivityMonitor | `BAppearanceKit::BSegmentedControl` (`<SegmentedControl.h>`) | Only with question 18 (c) |
| The program list itself, if question 18 chooses ActivityMonitor | Haiku's `BColumnListView` (private, used by Haiku's own apps) | Only with question 18 (c) |
| The settings window (update interval, colours) | Haiku's `SettingsWindow` in ActivityMonitor | Kept, or `BAppearanceKit::BSettingsWindow` (question 22) |
| GPU bar per team, if question 18 chooses ProcessController | Haiku's `BarMenuItem` family in ProcessController | One more bar per row |

No piece is drawn by hand. The two pieces without a class are the line palette (question 20) and nothing else.

## What does not change

- The GFX9 contracts, the PSP and SMU order, the render node and its calls `+ 0` to `+ 34`, the AMD and Intel vendor blocks.
- `radeon_thermal_query()`'s register path for the older chips.
- Haiku's thermal drivers and their `drvOpGetThermalType`.
- `libbe`: nothing is added to it.

## As built (13 Dec 2026)

The round followed this design. Where the code differs, it is here, with the reason. Nothing in it has been built or booted yet; the lead builds, runs QEMU and boots.

| Where | The design said | Built | Why |
|---|---|---|---|
| CPU and zone temperatures | `drvOpGetThermalType` on `amd_thermal`, `pch_thermal`, `acpi_thermal` | The text each driver returns on `read()` ("Current Temperature: ") and, for an ACPI zone, its name from `B_GET_DEVICE_NAME` | Haiku's thermal drivers copy their answer to the caller's pointer with `memcpy`, not `user_memcpy`, so a call from a program faults with SMAP on, and the ACPI answer lacks the kelvin fix-up. The text is already correct. The drivers' SMAP bug is a separate issue |
| The sensor node | Answers `GET_INFO` (common part) and `GET_SENSORS` | Answers `GET_SENSORS`, `GET_ACTIVITY` and `GET_CLIENTS`; `GET_ACTIVITY` carries the capabilities (available, lost) | One call gives a program everything it shows; the Information page reads "accelerated" from it. `GET_INFO` stays a render-node call |
| `pch_thermal` | The CPU line (decision 7) | Labelled as a zone, "Chipset" | It measures the chipset (PCH), not the processor. On the X1 that is the only reading, so the line is still there |
| Intel | I2b to land first | I2b is on `main` (#5328): the sensor node is published with the render node and answers `GET_ACTIVITY` (name, memory, the 3D busy time). No temperature (decision 7) | As planned |
| AMD reference | The Linux mmiotrace first | The Linux v6.18 source and the Linux state capture of round 7 (`pm_info`: 47 °C, SCLK 400 MHz, MCLK 1200 MHz at idle) | No mmiotrace of the SMU table exists. The hardware boot compares the values with that capture |
| SMU sensors | On AMD APUs | Only on chips with the GFX9 kernel start (`0x15e7`, `0x1636`, `0x1638`) and while it runs: the table lives in VRAM that start allocates | `0x164c` has no kernel start, so no SMU sensors there; with `gpu false` there are none either |
| ActivityMonitor sources | `GPUVideoMemoryDataSource`, `GPUSharedMemoryDataSource`, `GPUClockDataSource`, "GPU load" | `GPUMemoryDataSource` (dedicated or shared), `GPUSensorDataSource` (clock, memory clock or load) | One class each instead of two or three copies |
| ActivityMonitor engines | One line per engine the card reports | One line per engine R5 measures (`MEASURED`), on a GPU that draws | Decision 14: engines R5 does not drive stay out. Today that is the 3D engine |
| F2 (8 CPUs) | Reproduce with `-smp 8` | Read, not reproduced (no QEMU in this round). One real fault found in the drawing loop: an early return left the bitmap locked. Fixed; whether it was the cause is open | The lead's QEMU run checks it |
| F5 (replicant crash) | Reproduce, then fix | Read, not reproduced. A replicant in Tracker created a Media Kit roster whose looper ran after the add-on image was unloaded. A replicant now uses only a roster its host already has | The lead's run checks it |
| Extra fix | — | Removing a line from a graph left its view history behind, so the next lines drew the wrong history | Found while adding instances |

Per submit the cost is nothing: the submit path is unchanged. The busy time is counted when jobs retire (`r5_gpu_eop()`): one pass over the 64 job slots and one `system_time()` per interrupt.

## The implementation round (after the answers)

1. `r5_gpu.h` (`+ 35`, structs, minor 1), the core's sensor hooks and `read_sensors` entry, the sensor node in `radeon_hd`.
2. AMD SMU v12 backend, reference first against the Linux trace, all differences in one change.
3. The C call and `BSensorRoster` in `libr5power.so`; the watch path in the power service; `docs/LIBR5.md`, R5Book (`power-kit.html`), `docs/GPU-ARCHITECTURE.md` (calls table), `docs/POWER.md` (the temperature row).
4. The activity calls (`GET_ACTIVITY`, `GET_CLIENTS`): retire times and busy time in the core, the AMD firmware figure, the user calls.
5. ActivityMonitor: the new sources, the fixes F1 to F5 and F8 to F11, the look (decisions 19 to 22); the GPU bar per team in ProcessController with F7 (decision 18); and the Information page.
6. Tests: QEMU (no AMD GPU) shows no GPU sensor and nothing breaks; one boot on the test hardware shows a plausible GPU value next to Linux's `sensors` on the same machine, and a throttle line under load if the chip throttles. Intel and NVIDIA have nothing to test for the temperature.

## Round 2 questions as they were asked (13 Dec 2026)

All answered by the owner on 13 Dec 2026, each with the recommended option; the answers are rows 11 to 22 of the decisions table.

GPU activity:

11. **Per engine, or one total.** (a) One graph line per engine class the card has (3D, Compute, Copy, Video decode, Video encode), as Task Manager does (recommended: the data is there per engine anyway, and the menu only offers the engines a card has); (b) one total "GPU load" line, the busiest engine.
12. **Which figure when both exist.** On an AMD APU the firmware has its own percentage, and the core measures busy time from its jobs. (a) The core's measured time for the engines R5 drives, the firmware figure only for engines R5 does not drive (video) (recommended: the same meaning on every vendor); (b) the firmware figure wherever there is one.
13. **Sample rate.** (a) ActivityMonitor's own update interval (default 1 s; the calls are cheap and the SMU is read at most every 250 ms, decision 5) (recommended); (b) a fixed rate in the kernel.
14. **Copy and video engines R5 does not drive.** (a) Leave them out of the menu until R5 submits to them (recommended); (b) show them with the firmware figure only.
15. **A buffer shared between programs.** (a) It counts for the program that made it, as Linux does (recommended); (b) it counts for each program that holds it, so the sum can be more than the total.
16. **Who sees which programs.** (a) Everyone sees every program's GPU use, as Haiku's team info does (recommended); (b) a standard account sees only its own programs.
17. **Where the activity calls live.** (a) In `libr5power.so` with the sensors (decision 3), and `BSensorRoster` gets the activity calls (recommended: one place to read the GPU); (b) in the Graphics Kit (`libr5graphics.so`), when it exists.

ActivityMonitor:

18. **Where per-program GPU use shows.** (a) ProcessController in Deskbar: a GPU bar per team next to CPU and memory (recommended: Haiku's existing per-team view, already in R5's tree, no new list to build; mockup); (b) the Team monitor (Ctrl+Alt+Del) gets a GPU column; (c) ActivityMonitor gets a second view, "Programs", with a `BSegmentedControl` to switch and a `BColumnListView` list, closest to Task Manager but a new view in ActivityMonitor.

Look (mockup in `docs/design/activitymonitor-mockup/`):

19. **Cards in a grid, or Haiku's stacked graphs.** (a) Each graph view in a `BCard`, equal cards, two columns, as in the mockup (recommended); (b) one column of full-width cards; (c) keep Haiku's stacked views and change only the colours.
20. **Line colours.** No R5 class exists for a chart palette. (a) The first line of each graph takes the accent, the others keep Haiku's per-source colours, checked in light and dark in ActivityMonitor itself (recommended: no new library call for one user); (b) a palette call in libr5ui, added when a second program needs it.
21. **Glass.** (a) Glass behind the window in the GPU mode, the menu bar on glass, the cards opaque; the plain panel without the GPU (recommended, as in the mockup); (b) no glass for ActivityMonitor.
22. **The settings window.** (a) Keep Haiku's small settings window, with theme colours (recommended: it has only the update interval and colours); (b) move it to `BAppearanceKit::BSettingsWindow`.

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
