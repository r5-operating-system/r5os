<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Activity Monitor: what the graphics card does

A design, 30 Dec 2026. **The owner said yes to the mockup, and the code is written** (see As built). The inventory was read in the source at `0d11435923`, before the change. It adds to `GPU-SENSORS.md`, whose decisions stay.

Mockup: [`activitymonitor-mockup/overview.html`](activitymonitor-mockup/overview.html), pictures in `activitymonitor-mockup/shots/`. All numbers in it are made up.

Short paths: **SR** `distro/power/lib/SensorRoster.cpp`, **AM** `distro/rest/src/apps/activitymonitor/`, **RHD** `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/r5_gpu.cpp`, **FF** `distro/media/src/add-ons/media/plugins/ffmpeg/`.

## Chosen by the owner, 30 Dec 2026

1. Overview is a page of its own. The window opens on Graphs, as it does today.
2. The decoder reports what it does, so that a film on the processor shows too.
3. Vulkan and Video say "Hardware". The opposite, "Software", is our proposal.
4. Sizes are in KB, MB and GB, as everywhere in R5: `string_for_size()` and `string_for_rate()`.
5. Extra: Copy, battery and power use, screen, running for, and disk. Not: "Slowed down by heat" and "Kept awake by".

## Inventory

| To show | What exists | What is missing |
|---|---|---|
| Desktop on the card or not | `r5_is_gpu_accelerated()`, SR:585, used by `DisplayModule.cpp:1657` and `InformationModule.cpp:358` | It applies app_server's rule to the driver (SR:384); it does not ask app_server. When app_server goes on with the processor during a session (`Compositor.cpp:5804`), it can still say yes. `window_effects_active()` is no answer either: it is true on Lavapipe too (`ServerApp.cpp:5024`). app_server knows (`fOnLavapipe`, `Compositor.h:148`). Needed: one answer from app_server, used by `r5_is_gpu_accelerated()`, so that Settings is right as well |
| Name of the card | `graphics_card_name()`, `distro/settings/GraphicsCardName.cpp:15` | It is the card of the screen, and it is built into Settings: it has to move to a library. A second card has only the driver's own name (`r5_gpu_activity_info::name`), which can be worded differently |
| Name of the driver | `maker_driver_name()`, `DisplayModule.cpp:1595`; Device Manager has a copy, `DeviceModel.cpp:745` | One shared call in place of the two |
| Why the card does not render | `maker_driver_failed()`, `DisplayModule.cpp:1612` | The same: private to that page. Only for a maker's driver that did not start |
| Vulkan: card or processor, version | `BGPUDevice::IsSoftware()`, `Name()`, `PhysicalDevice()`, `distro/graphics/lib/GPUDevice.h:71`; the version from `vkGetPhysicalDeviceProperties2()` | No call, but it makes a whole device (`SharedDevice.cpp:294`). So: once at the start and once when the effects change, in a thread of its own, and the device goes at once. How long it takes was not measured |
| Film decoded by the card, in which program | `r5_get_next_gpu_client_info()`, `busy_ns[B_GPU_ENGINE_VIDEO_DECODE - 1]`, SR:560 | Nothing where the driver names a video engine (below) |
| Film decoded by the processor | **Nothing.** The add-on knows (`fHardware`, FF`AVCodecDecoder.cpp:1800`) and tells only the log and `GetCodecInfo()`, which works inside the program itself (line 245) | Something new in the Media Kit: the decoder says which program, format, size, and card or processor. That "the screen stays on" is no proof of a film: games take that hold too (`distro/sdl3/src/video/haiku/SDL_bscreensaver.cc`) |
| Format and size of the film | Only in the log, FF`AVCodecDecoder.cpp:1811` | The same new message |
| Processor: name, load, clock, cores | `r5_x86_cpu_brand()` (`InformationModule.cpp:174`), `CPUUsageDataSource`, `frequency_text()` (238), `cpu_counts()` (187) | Nothing |
| Processor: temperature | `B_SENSOR_SOURCE_CPU`, SR:225 | AMD only. Intel has the chipset and the board's zones, and no reading of the processor. That needs a driver |
| Card: load, memory, clock, temperature | `r5_get_gpu_activity()`, `r5_get_next_sensor_info()` | Depends on the driver (below) |
| Programs that use the card | `r5_get_next_gpu_client_info()`; ProcessController has it (`GPUUsage.cpp`) | Nothing |

### What each driver fills in

| | R5's own, AMD | The maker's, Intel | The maker's, AMD | No driver that renders |
|---|---|---|---|---|
| Load of 3D | Measured (`r5_gpu_core.cpp`, `gpu_get_activity()`) | Measured (`gpu-shell/Info.cpp`, `_Activity()`) | Measured | No |
| Video decode | No engine; only the firmware's figure for the whole card (RHD:2979) | Measured, when video is on | Measured, when video is on | No |
| Per program | Yes | Yes | Yes | No |
| Memory | Dedicated and shared | Shared. The "dedicated" line in the graphs is there too | Dedicated and shared | No |
| Clock | Yes | Yes, but not while the card rests (`r5_i915.c:544`) | If the card answers | No |
| Temperature | Yes, on some chips | No, and Linux has none there either | If the card answers | Old AMD cards |
| Slowed down by heat | Yes (RHD:2909) | No | No: the glue does not fill it in | No |

Without the maker's driver an Intel card has no sensor node at all: only `radeon_hd/driver.cpp:775` and the files in `distro/graphics/gpu-driver/` publish one.

### Who sees what

Everyone sees every program's use of the card: neither driver looks at who asks (`r5_gpu_core.cpp:7015`, `gpu-shell/Info.cpp:238`), as the owner chose (decision 16). Only "Kept awake by" is limited to the person's own programs (`power_holds.cpp`, `Get()`).

### Why lines can be missing today

1. The graphs come from the settings file after the first start, so a card that is found later gets no graph by itself (`ActivityWindow.cpp:108`).
2. The list of sensors is made once, at the start (`SystemInfoHandler.cpp:55`), and a sensor that does not answer then is left out (SR:277). Intel's clock does not answer while the card rests, so whether its line exists depends on the moment of the start.
3. The lines need `B_GPU_ACCELERATED` (`DataSource.cpp:1340`). A second card that does not render has none.

Found by reading. Which of them the owner has met was not found out.

### Two cards

The sensors sort by the driver's name, so `intel_extreme` is card 0 (SR:120). app_server and programs take `radeon_hd` first (`r5_gpu_node.h:69`). With both, Display names the driver of the wrong card, and `r5_is_gpu_accelerated()` asks the wrong one. The order of the sensors has to become that of `r5_gpu_node.h`. Two cards of one maker: each driver publishes only card 0, so the second one is not seen.

## The window

Two pages, Graphs and Overview, in one window of 720 by 636 (today 640 by 620). Graphs opens first and is today's window. Copy is on Overview. What a computer does not have is not there.

| Piece | Existing class |
|---|---|
| Graphs and Overview | `BAppearanceKit::BSegmentedControl` |
| Cards | `BAppearanceKit::BCard` (`B_CARD_DOCUMENT`), bold `BStringView` |
| Dot before the answer | `r5_fill_ellipse()`; the words say the same |
| Load | `BStatusBar` |
| Programs | `BColumnListView`, with the look of Tracker's list |
| Copy | `BButton`; the text as `add_copy_line()` makes it on Information (`InformationModule.cpp:1485`) |
| Glass, menu bar | As today: `set_window_glass()`, `BChromeMenuBar` |

The picture of MediaPlayer in the mockup is that of a film file.

Information says "Drawn by the processor (software)" (`InformationModule.cpp:362`). That becomes the same text as here: "Rendered by the processor".

## As built

| Piece | Where |
|---|---|
| The page | AM`OverviewView.cpp`. Its layouts have no views of their own, so that the glass shows between the cards |
| The readings | AM`OverviewReader.cpp`: a thread, once a second, only while the page is on the screen. Another thread asks Vulkan at the first look and again after `B_WINDOW_EFFECTS_CHANGED` |
| Does the card render the desktop | `AS_R5_GPU_RENDERS_DESKTOP`, asked by `r5_is_gpu_accelerated()`. The order of the cards is now that of `r5_gpu_node.h` |
| Films | FF`AVCodecDecoder.cpp`, `_ReportVideo()`: every 2 seconds to media_server (`VideoDecoders.cpp`), after 10 pictures and 1 second. The kernel names the team. `r5_media_get_video_decoders()` gives the list |
| Names of card and driver | `distro/ui/GraphicsCard.cpp`, for Settings, Device Manager and this page |
| Power use | `power_battery_info::rate`, only on battery and only when the firmware counts in mW |

What to know:

- A program's processor load is its part of all processors, so the programs add up to the load above. ProcessController counts per processor.
- The load of a card is that of its busiest engine.
- Memory of a program is what it can write to, as in ProcessController.
- The desktop is a program of root. The kernel gives its own times and its memory only to root, so its load comes from the times of its threads, and its memory stays empty.
- Programs with the same load are in the order of their names. The list has the overlay scroll bar (`BOverlayScrollView`).
- A row that had a value keeps its place: a resting Intel card gives no clock, and the row shows a dash.
- Intel has no temperature for the processor: the sensor there is that of the chipset, and it is left out.
- A program that decodes films itself, without the Media Kit, is not under Video.
- Only the first battery is read.

## What else could be shown

| Idea | Source | State |
|---|---|---|
| Copy everything as text, for a report | The values on the page | Ready |
| Slowed down by heat | `r5_sensor_info::throttle` | Not chosen |
| Kept awake by | `BPowerRoster::GetHolds()` | Not chosen |
| Battery and time left | `BPowerRoster::GetBatteryInfo()` | Ready |
| Power use in watts, on battery | `current_rate`, `PowerBattery.h:45` | Read, but `power_battery_info` does not pass it on |
| Resolution and refresh rate | `BScreen::GetMode()` | Ready |
| Running for | `system_info::boot_time` | Ready |
| Free space on the disk | `BVolume` | Ready |
| Processor and memory per program | `get_team_usage_info()`, `TeamBarMenuItem.cpp:54` | Ready |
| Which films the card can decode | Vulkan, with the same question | Not looked into further |
| OpenGL | Needs a GL context | Not looked into further |
| Frames per second of a program or the desktop | Only in app_server's log | Something new |
| Speed of the disk | No counter found in R5's own files; Haiku's were not searched completely | Something new |
| Fan | Nothing found | A driver |
