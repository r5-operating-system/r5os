# Power in R5

The contract for power management: CPU performance profiles, the Power page in Settings, battery, brightness, sleep and wake. It covers every R5 target: AMD and Intel on AMD64, then ARM64 and RISC-V 64. The mockup is `docs/design/power-mockup/` (owner, 22 Nov 2026). The work order is in the Platform section of `docs/ROADMAP.md`.

**Every processor R5 runs on.** On AMD64 everything in this contract (profiles, battery, brightness, sleep and wake) is for every processor that meets R5's baseline, x86-64-v2 (`CHANGELOG.md`, 18 Nov 2026), from any vendor and generation. The 5625U and the X1 Carbon are where it is tested first, not what it is written for. Paths are chosen by what the processor and the firmware report (CPUID, ACPI), never by a list of known models. A vendor part (such as the AMD or Intel PMC) is used on every processor that has the hardware for it, found from CPUID, PCI and ACPI; a processor without it still gets the generic path.

Nothing in this document is built yet unless it says so. "Exists" means it is on `main`; "planned" means this contract describes it and the owner must still say "build it".

## 1. What exists (22 Nov 2026, build 10066)

| Part | State |
|---|---|
| AMD CPU frequency | R5's copy of `amd_pstates` turns on CPPC through the MSR and writes min, max and EPP per CPU. Low-latency scheduler mode allows the boost (max = highest, EPP performance). Power-saving mode keeps max at nominal with EPP balance-performance. Stick 49 logs `R5 CPPC:` on all twelve cores of the 5625U |
| AMD without the CPPC MSR | No cpufreq module (older Zen, and firmware that only offers shared-memory `_CPC`) |
| Intel CPU frequency | Haiku's `intel_pstates`: HWP with EPP where the CPU has both, otherwise a model list. Not tested on the X1 Carbon |
| Switch | The scheduler mode only (`_kern_set_scheduler_mode`, ProcessController). No profile, no settings file |
| Idle | `x86_acpi_cstates` (ACPI `_CST`, from air/OS) on the 5625U, `x86_cstates` elsewhere on x86 |
| ARM64, RISC-V | No cpufreq and no cpuidle module |
| Battery, AC, lid, button, thermal | Haiku's ACPI drivers (`drivers/power/`) and PowerStatus are in the image; not checked on the two laptops. Reading the battery is private to PowerStatus (`DriverInterface`, `ACPIDriverInterface`, `headers/private/device/power_managment.h`); no library offers it |
| Power service | Haiku's `power_daemon` (`src/servers/power/`, launch service `x-vnd.Haiku-power_daemon`, `no_safemode`): it watches AC, the lid and the power button, and the power button shuts down through `BRoster` |
| Brightness | Haiku's `BScreen::SetBrightness()` and `GetBrightness()`, through the accelerant hooks `B_SET_BRIGHTNESS` and `B_GET_BRIGHTNESS`. The radeon_hd accelerant has `radeon_set_brightness()` and intel_extreme has `intel_set_brightness()`. Not checked on the 5625U, whose picture is still the firmware one |
| Sleep | None |
| Information | CPU Info shows whether CPPC and HWP are active (`R5_PSTATE_GET_KERNEL_INFO`) |

## 2. The Power page

A page under System in the Settings window, between Notifications and Virtual memory (alphabetical). It follows the fixed layout in `AGENTS.md` and `docs/SETTINGS.md`.

- **Title and icon.** The title is "Power", and the subtitle and home card read "Battery, performance and sleep". The icon is Haiku's `App_PowerStatus` with the preferences wrench (`r5_settings_apply_prefs_overlay()`), added in `module_icon()`.
- **Layout.** Two columns. Battery with Sleep under it on the left (the wider column), and Performance with Wake under it on the right. When the page is taller than the area, the page scrolls.

### Battery (left, top)

Hidden on a computer without a battery.

- The `R5_LEVEL_BATTERY` glyph from `libr5icons.so`, four steps, in the text color.
- The charge in percent.
- "On battery · about N h N min left", or "Charging · full in about …", or "Plugged in · full".
- "Battery health N % of its design capacity", from full charge capacity divided by design capacity, shown only when the firmware reports both.

### Sleep (left, under Battery)

A grid with two columns, "On battery" and "Plugged in". Without a battery there is one column.

| Row | Choices | Works today |
|---|---|---|
| Turn off the display after | Never, 1, 2, 5, 10, 15, 30 minutes | yes from step 2: the service asks app_server to turn the display off (`AS_R5_SCREENS_IN_USE`) |
| Put the computer to sleep after | Never, 5, 10, 15, 30 minutes, 1 hour | no: gray until sleep works |

Under the grid:

- "When the lid is closed": Sleep, Turn off the display, Do nothing. Hidden without a lid.
- "When the power button is pressed": Sleep, Shut down, Ask, Do nothing.
- "Stay awake when an external display is connected": when the lid closes and an external display is connected, the lid action is skipped. Only on a computer with a lid, like the lid menu.
- Until sleep works on this computer, the choice "Sleep" is gray in both menus. A note under the box says "Sleep is not available on this computer yet. Until it is, "Sleep" is gray in these menus."

### Performance (right, top)

- **Profile:** Power saver, Balanced, Performance, separately on battery and plugged in. Without a battery there is one menu.
- One line under the menus explains the profile in use: "Balanced: full speed when needed, less power when idle.", "Power saver: uses less power, programs may run slower." or "Performance: full speed, uses more power." (texts of the owner, 25 Dec 2026, like the check boxes for sleep and wake).
- When the processor offers no way to change its speed (section 4, last column), the menus are gray with "R5 can't change the speed of this processor."
- **Brightness:** a slider. Hidden when no brightness path exists (section 5).
- **"Dim the display on battery":** a checkbox, also hidden without a brightness path.

### After a wake that failed

A line at the bottom of the Sleep box, "Sleep is off: the last wake failed.", with the button "Turn on again" behind the lock (owner, 25 Dec 2026). It is only there in that case. Revert and Defaults leave it alone, because it is no setting.

### Wake (right, under Performance)

- Checkboxes "Wake when the lid is opened", "Allow the keyboard to wake this computer" and "Allow the mouse or touchpad to wake this computer". Each one is shown only when the machine can wake that way: the kernel says so (`BPowerRoster::WakeSources()`, "What may wake it" in section 6).
- "Require password after sleep" (owner, 25 Dec 2026), on by default. It is only there when sleep works.
- A line says how this computer sleeps: "Sleep type: S0ix (Modern Standby)", "Sleep type: S3 (suspend to RAM)", or "This computer cannot sleep".
- The whole box is gray until sleep works.

### Lock, Revert, Defaults

- The settings are machine-wide (owner, 22 Nov 2026). Profile, Sleep and Wake need the lock: gray, and nothing sent, until an administrator opens it.
  - A change goes to the power service as an admin request through `r5_admin_send()` (`libr5admin.so`, `docs/LIBR5.md`, "Admin requests").
  - The kernel names the sender, the service checks that the sender is an administrator, and the service writes the file. The page does not write it.
  - The service never decides by `BMessage::ReturnAddress()` or `IsSourceRemote()`.
- Brightness and the Battery box do not need the lock: anyone may change the brightness, and everyone sees the battery.
- A change is applied at once. Revert restores the values from when the page was opened and applies them.
- Defaults (section 7) restores the factory values and applies them. It does not change the brightness.

## 3. Settings file and service

### File

- **Where.** `power` in `B_SYSTEM_SETTINGS_DIRECTORY`, found with `find_directory()`, never a path in the code. Today that is `/boot/system/settings/power`.
- **Format.** driver_settings text, as air/OS's file, but machine-wide.
- **Who writes it.** Only the power service writes it, after an admin request (section 2). The image creates nothing for it, and a missing file means the defaults.

### Service

The service is Haiku's own `power_daemon` (`src/servers/power/`, MIT): the launch service `x-vnd.Haiku-power_daemon`, with its AC, lid and power-button monitors. It is copied into `distro/` with its header kept, and the policy of air/OS (`power_policy.cpp` and the thermal monitor, MIT) is added on top under the import rules in `docs/ROADMAP.md`. It is not a second daemon.

- It runs as a system service (uid 0) from the launch file, as today.
- It watches its file with `BPathMonitor`, and AC, the lid, the power button and thermal trips under `/dev/power/`.
- It applies the profile (section 4), the display-off and sleep timers, the lid and button actions, and dimming.
- A critical thermal trip shuts the computer down through `BRoster`, as the power button does today.
- It takes admin requests on its admin port through `libr5admin.so` (section 2), and ordinary `BMessage`s on its looper for everything that needs no lock.
- Haiku's launch file marks it `no_safemode`. In Safe mode there is therefore no profile change, no timer and no sleep: the processor runs as the kernel module starts it. The page then shows "Power settings are off in Safe mode" and grays every group except Battery.

### Brightness

- Brightness uses Haiku's existing call, `BScreen::SetBrightness()` and `GetBrightness()`, which reaches the accelerant hooks `B_SET_BRIGHTNESS` and `B_GET_BRIGHTNESS`. There is no new R5 GPU interface call for it.
- The page and the service call `BScreen`. The service keeps the value for dimming and puts it back after a wake.
- Where the accelerant has no hook (the firmware picture, VESA), the service tries ACPI `_BCM`. Where neither exists, the slider is hidden.
- An accelerant reports a brightness only where its path works. radeon_hd's AtomBIOS backlight path is DCE only, for an attached LVDS or eDP panel with a mode set; on DCN (Renoir and later) it reports none, so the 5625U has no slider until step 3 (stick 74: the DCE path hung the desktop and every later start). app_server sets a brightness only when the accelerant can read one, and turns brightness off for the session after a failing call or one slower than a second, so the restore at start cannot stop app_server.
- Brightness is not part of the machine file, and it needs no lock.

### The Power Kit: `libr5power.so`

Nothing like it exists today: reading the battery is private to PowerStatus. The owner approved a new library (22 Nov 2026).

- **Where.** A new MIT shared library `libr5power.so` next to `libbe`, from `distro/power/lib`, installed in `/system/lib` on the regular and the minimum image, like the other LibR5 libraries. It is described in `docs/LIBR5.md` and R5Book in the same change, and is never part of `libbe`.
- **The class.** `BPowerRoster`, in the style of `BNetworkRoster` and `BGameController`. The name is checked against the Haiku tree when the header is written; there is no clash on 22 Nov 2026. It offers:
  - `GetBatteries()`: charge, state, time left and health per battery;
  - `IsOnAC()`;
  - `Profile()`;
  - `CanSleep()`: the sleep state, and whether sleep works on this computer;
  - `StartWatching(BMessenger)` and `StopWatching()`;
  - since 15 Dec 2026, `BPowerKit::BPowerHold`: a program keeps the screen on or the computer awake while it runs, and the Power page shows "Kept on by:" (`docs/design/KEEP-SCREEN-ON.md`). The sleep timer of step 4 must skip while a `B_HOLD_SYSTEM_AWAKE` hold of the person on screen exists.
- **Changes reach programs as `BMessage`s.** A watching program gets one message code (named as in `R5Bluetooth.h`) with a field that says what changed: the battery, AC, the profile, "will sleep" or "did wake". A program never polls.
- **Who uses it.** PowerStatus and its Deskbar replicant read through the library. PowerStatus's private driver interface moves into the library instead of being written again. The Settings page and the service use it too.
- **Setting the profile.** The library sets the profile through the service, as an admin request; it does not call the kernel directly. Reading needs no rights.
- **Sensors (13 Dec 2026).** The same library reads every temperature, the GPU's clocks and load, and the GPU's activity per engine and per team: `<SensorRoster.h>`, `BSensorRoster` (`docs/LIBR5.md`, "Sensors and GPU activity"; `docs/design/GPU-SENSORS.md`). The power service reads the sensors once a second only while a program watches, and tells it when a GPU starts or stops slowing down.

### Low battery

- The service sends a `BNotification` through Haiku's notification server at the low and critical levels the firmware reports (`_BIX` warning and low capacity).
- It uses Haiku's icons `Battery_Low` and `Battery_Critical`.
- At the critical level it acts as the lid action says (sleep when sleep works, otherwise nothing), and it says so in the notification.

## 4. Profiles on every processor

The kernel side follows the way Haiku already switches the scheduler mode:

- **The call.** A private syscall next to `_kern_set_scheduler_mode()`. Only the power service calls it, and programs go through `BPowerRoster`. The scheduler mode keeps working for ProcessController and old programs.
- **The scheduler mode.** Power saver also sets `SCHEDULER_MODE_POWER_SAVING`; Balanced and Performance set low latency.
- **The cpufreq modules.** They get the profile through a new version of the cpufreq module interface: the existing `cpufreq_module_info` stays as it is, and a module that offers the new hook publishes the new version name. A module that only has the old version keeps following the scheduler mode.

The values come from the processor's own capability registers or ACPI tables, never from a number typed in.

| Processor | Power saver | Balanced | Performance | No speed control |
|---|---|---|---|---|
| AMD with the CPPC MSR (exists) | max = nominal, EPP toward energy | max = highest, EPP balance-performance | max = highest, EPP performance | — |
| AMD with shared-memory `_CPC` (planned) | the same values through the ACPI `_CPC` registers | the same | the same | — |
| Intel with HWP and EPP (exists in Haiku) | HWP max = guaranteed, EPP toward energy | HWP max = highest, EPP balance | HWP max = highest, EPP performance | — |
| x86 with ACPI `_PSS` only | the highest allowed state is the nominal one (no boost) | all states, within the firmware's `_PPC` limit | all states, within `_PPC` | — |
| ARM64 (when the target boots) | SCMI performance domain, ACPI CPPC, or device-tree OPP: the lowest third of the table | the full table, chosen on load | the full table, highest first | — |
| RISC-V 64 (when the target boots) | device-tree OPP through the platform's own clock driver | as ARM64 | as ARM64 | — |
| None of the above | — | — | — | the menus are gray |

The constants for EPP are the ones the vendor's documentation names, as `amd_pstates` and `intel_pstates` already use them. Each profile write logs one line per CPU, as `R5 CPPC:` does today.

### ACPI processor handshake

Before any cpufreq or cpuidle module is loaded, the kernel tells the firmware what it handles itself (issue #5614). `r5_acpi_processor_handshake()` (`distro/kernel/x86/r5_acpi_processor.cpp`) runs once from `arch_cpu_init_post_modules()`, in the order of Linux's `acpi_bus_init()`:

1. The platform `_OSC` of `\_SB` (UUID `0811B06E-4A27-44F9-8D60-3CBBC22E7B48`): a query, then the request with the acknowledged bits. R5 asks for the `_CPC` bits it uses: CPC (0x20), CPC v2 (0x40) and the flexible address space for the CPC registers (0x4000).
2. The processor `_OSC` (Intel UUID `4077A616-290C-47BE-9EBD-D87058713953`) of every processor that is present (its ACPI id mapped to a CPU through its `_MAT`, then the MADT, as Linux's `acpi_get_cpuid()`; not through the I/O APIC code, which a safe-mode start can turn off), with the capability word of Linux's `arch_acpi_set_proc_cap_bits()`. Bit 12 (0x1000) is set when the CPU has HWP: Linux calls it collaborative processor performance control, FreeBSD native handling of CPPC notifications. Without it, the SMM code of some ThinkPads handles those notifications itself and hangs once HWP is on.
3. When one processor `_OSC` fails, every processor gets `_PDC` with the same word (Intel and Centaur only).

On AMD the processor word has no HWP bit and no EST bits, as in Linux, and no `_PDC` is sent. The `_CPC` path of `amd_pstates` (`amd_cppc_acpi.cpp`, processors without the CPPC MSR) uses what step 1 granted, as Linux's `acpi_cppc_processor_probe()`: without CPPC v2 it reads `_CPC` only on the Zen 2 and early Zen 3 models that Linux's `cpc_supported_by_cpu()` names, and a register in system memory also needs the flexible address space bit (`r5_acpi_platform_control()`). The CPPC MSR path does not depend on `_OSC`.

When a CPU's processor took neither `_OSC` nor `_PDC`, or no processor was found, one `R5 ACPI: processor _OSC and _PDC: cpu N was not told` line says so, and `intel_pstates` leaves HWP off if the firmware left it off (`intel_pstates: HWP not enabled: the ACPI processor handshake did not reach every processor`); the legacy P-states are used, as with `r5_intel_no_hwp`.

The syslog has one `R5 ACPI: platform _OSC:` line and one `R5 ACPI: processor` line per processor, with the bits sent and the bits returned. `x86_acpi_cstates` no longer evaluates `_OSC` or `_PDC` itself; `r5_acpi_processor_result()` tells a module what happened.

### Intel HWP

`intel_pstates` enables HWP once per CPU at load, in Linux's order (notification interrupt off, `IA32_PM_ENABLE` on, `IA32_HWP_STATUS` cleared). A profile or scheduler mode change writes only `IA32_HWP_REQUEST`, from the CPU's own capabilities, with package control and the bits 59 to 63 cleared. When `IA32_MISC_ENABLE` says the turbo is off, the maximum stays at the guaranteed level. Kernel settings (`/boot/system/settings/kernel/drivers/kernel`):

- `r5_intel_no_hwp true`: HWP stays off when the firmware left it off, and the P-state path is used (Linux `intel_pstate=no_hwp`). It has no effect when the firmware already enabled HWP.
- `r5_thermal_stats true`: every 10 s, one `R5 thermal: package` line and one `R5 thermal: cpu` line per CPU with `IA32_THERM_STATUS`, `IA32_PACKAGE_THERM_STATUS`, `IA32_HWP_STATUS` and the current `IA32_HWP_REQUEST`.

The thermal LVT stays masked, as Linux leaves it without a thermal interrupt handler; when the firmware routes it to SMI, every CPU gets the boot CPU's value back. The processor's own throttling (TM1 in `IA32_MISC_ENABLE`) is turned on when it is off, as Linux does (`apic.cpp`, `apic_thermal_per_cpu_init()`). One `R5 thermal: LVT` line at start shows the firmware's value and what R5 left.

## 5. Where each value comes from

A value has one source order. The first source that works is used. When none works, the control is hidden or gray, never a guess.

| Value | First | Then | Otherwise |
|---|---|---|---|
| Battery charge, state, time, health | ACPI `_BST`, `_BIX` (or `_BIF`) | — | Battery box hidden |
| AC | ACPI `ACPI0003` | — | "On battery" column hidden |
| Lid, power button | ACPI lid and button devices | — | lid row hidden |
| Temperatures and trips | ACPI thermal zones, `amd_thermal`, `pch_thermal`; the GPU from its sensor node (`docs/design/GPU-SENSORS.md`) | — | no thermal shutdown; a program shows no line for a sensor that is not there |
| Brightness | `BScreen::SetBrightness()`, through the accelerant's `B_SET_BRIGHTNESS` hook (radeon_hd, intel_extreme) | ACPI `_BCL`/`_BCM` | slider hidden |
| Sleep states | ACPI FADT low-power-S0 flag and LPS0 `_DSM`; `_S3_` | — | "This computer cannot sleep" |
| Wake at a set time (later) | UEFI `SetWakeupTime` through `generic/efi/v1` | the ACPI RTC alarm | not offered |
| Power off and restart fallback (later) | ACPI | UEFI `ResetSystem` through `generic/efi/v1` | Haiku's existing path |

### The EFI rule

UEFI does not provide battery, AC, lid, temperature or brightness data. The firmware hands over the ACPI tables at boot, and those values are read through ACPI while R5 runs.

Where power work uses the UEFI runtime services:

- It loads `generic/efi/v1` with `get_module()` at the moment it needs it.
- It does not list the module in `module_dependencies`.
- It must work when the module is absent, which happens:
  - after a BIOS start;
  - on ARM64 and RISC-V today;
  - after a firmware fault switched the module off;
  - when the runtime map is incomplete.

  This is the rule in `docs/EFI-RUNTIME.md`, "When the module is absent".
- A new UEFI call (`GetWakeupTime`, `SetWakeupTime`, `ResetSystem`) is added to the module at the end of its interface, in `docs/EFI-RUNTIME.md` in the same change, and only when power work needs it.

## 6. Sleep and wake

- **Programs are told first, the BeOS way.**
  - Before anything stops, the power service sends "will sleep" to every program that watches through `BPowerRoster` (section 3), as the registrar asks programs before a shutdown. Media, network and Bluetooth servers use it to finish what they are doing.
  - The service waits 5 seconds for all programs together, and then sleeps anyway. A program cannot refuse (owner, 24 Dec 2026).
  - After the wake, every watching program gets "did wake", also when the computer stayed awake after all.
- **Drivers are checked before anything stops** (owner, 24 Dec 2026). When a device has no driver that can sleep and wake it, the computer stays awake and the reason names it. That includes every graphics card whose driver has no resume path. The check asks three places:
  - the device tree: every driver in it, and every PCI device that is switched on;
  - the USB stack: whether a device that would have to be added again is also a disk;
  - the network cards of the FreeBSD layer that are connected through USB.
  The same checks run again when the programs are stopped, because a device can have been plugged in meanwhile. What a check cannot know is whether a device does as it is told: a disk that cannot write its cache, or a controller that does not stop, is found in step 6. The devices that sleep already are then woken, and the computer stays awake.
- **Order to sleep:**
  1. Check the setting, the last wake, the firmware and every driver.
  2. Tell the programs (above).
  3. Write everything to disk.
  4. Leave the mark of a sleep on the disk, and write that out too.
  5. Stop the user threads.
  6. Put the devices to sleep in reverse probe order, through the device manager's power hooks (from air/OS) and the hooks that drivers register. The GPU and the display belong here, under the GFX9 rules.
  7. Take the other processors offline.
  8. Stop the timers of the last processor and enter S0ix or S3. Until 24 Dec 2026 this list stopped the timers second. That cannot work: every wait with a limit in steps 3 to 7 needs them.
- **Wake:** the reverse order. So the programs run again before the mark is removed.
- **When a step fails,** the steps before it are undone in reverse order, the computer goes on as before, and the reason goes to whoever asked.

### What is built (S3, round 1, 24 Dec 2026)

The generic S3 path is in the kernel, **off by default**. Settings, the lid and the power button do not use it: `CanSleep()` stays false and Sleep stays gray. It compiles, and its order, its calls with a limit and its clock arithmetic are tested on a host. In QEMU the computer slept and woke 12 times with one processor and 12 times with four, and through UEFI (OVMF) with four. Its disks, the USB disk too, and its networks came back every time. The first test with one processor failed because it woke the computer with a key; it does not do that any more, and passes. In the UEFI run the registrar was once stopped with the lock of the messages, which had made an earlier wake take 20 seconds; it was let go, and that sleep and wake were normal. It has not run on a computer. `CHANGELOG.md` has the state of the tests.

- **Turning it on:** the driver settings file `/boot/system/settings/kernel/drivers/sleep` with the line `s3 true`. It is read at every request.
- **Asking for it:** `BPowerRoster::Sleep()`, an admin request to the power service, or the command `r5sleep [--wake <seconds>]`.
- **Where it is:** the order in `src/system/kernel/r5_sleep.cpp`, the processor in `arch/x86/r5_suspend.cpp` and `arch/x86/64/r5_suspend_asm.S`, the device tree in `device_manager.cpp`, the calls for drivers in `headers/private/kernel/r5_sleep.h`, the programs' part in `distro/power/server/power_sleep.cpp`.

What each step waits for. Every wait for a program, a disk, a driver or a processor has a limit. The firmware's own methods have none. No step holds a lock of the kernel while it waits, apart from the one that keeps sleep hooks from being added or removed. Interrupts are on until the processors are parked.

| Step | Waits for | Limit | When the limit is over |
|---|---|---|---|
| programs | every watching program | 5 s together | goes on, and logs which program was not ready |
| disks | every volume that can be written, one after the other | 60 s together | stays awake, and names the volume. The same when one reports an error |
| mark | the mark on the disk, with everything else for the boot volume | 60 s | removes it, stays awake |
| user threads | every user thread to stop, and the registrar without the lock of the messages | 20 s | lets them all go, stays awake |
| devices | the lock of the device manager | 5 s | stays awake |
| devices | 4 MB of memory for the way back | 10 s | stays awake |
| devices | each driver's hook | 20 s each | wakes the devices that sleep, stays awake |
| firmware | its methods for a sleep (`_PTS`), and after the last step the hardware's own sign that it woke (ACPICA, `hwsleep.c`) | none | the computer hangs. When it is switched off, the next start sees the mark |
| park the other processors | an answer from each | 1 s together, tried twice | takes the request back from the one that did not answer, restarts the others, tries once more, then stays awake |
| wake: devices | each driver's hook | 20 s each | goes on without that device, and logs it |
| wake: SATA disks | every disk on one controller to spin up | 15 s together. A link that is up without a word from the disk is reset once more after 5 s | its requests fail |
| wake: a USB disk | the disk to be ready | 15 s for all slots of a reader together; 1 s when it says that it has no medium | it counts as pulled out, and is then found anew |
| wake: mark | removing it from the disk. The programs run already | 5 s | whoever asked for the sleep hears of the wake; the mark goes away when the disk answers, and until then the computer does not sleep again |
| wake: firmware | its method for a wake (`_WAK`) | none | the computer hangs. When it is switched off, the next start sees the mark |
| wake: start the other processors | each to reach the kernel, and then to have its registers and its microcode back | 1 s for each of three tries, then 10 s | restarts the computer: the kernel cannot run without a processor it counts on. Open files were written, and the next start sees the mark |

The calls into the drivers and to the disk run in worker threads (`r5_sleep_worker.h`). They all exist before the first device stops, one for each device, so every device gets its call on the way back, also when others hang or memory is short.

**What a stopped program may have.** A user thread stops on its way out of the kernel, where it holds no lock of the kernel, or where it waits for an event. Five things are special:

- The kernel and the registrar share a lock, for the messages about files and devices that the kernel sends to programs (`messaging/MessagingService.cpp`). When the registrar stopped with it, it goes on for 10 ms at a time until it stops without it. Otherwise the kernel's own threads would wait for it until the programs run again. That also happens while other programs still run: one that starts or ends has a message for the registrar, and waits for that lock where nothing ends the wait.
- A program that loads a driver, because it opened a device, goes on until the driver is there. The driver can register its sleep hook meanwhile: the lock on the list of hooks is only taken when the programs stand still ([#6166](https://github.com/r5-operating-system/r5os/issues/6166)). The devices are checked again after that, so the new driver counts.
- A program that is being loaded goes on until it is loaded. The one that starts it waits for that, and nothing ends that wait.
- A mounted network share or archive is a file system that is a program (`userlandfs`). It stops after all other programs, and only when nobody waits for an answer from it ([#5939](https://github.com/r5-operating-system/r5os/issues/5939)). The one that was started last stops first, because an archive can be on a share. The kernel part of `userlandfs` tells the sleep which programs these are (`r5_register_sleep_file_server()`), and whether somebody waits. All of this is within the 20 s for the programs. When a server on the network does not answer in that time, the computer stays awake. After the wake `smbfs` makes a new connection when the old one is gone, and opens the files again; without a network the program gets an error.
- A thread that is killed may end. The end of its program waits for it.

**No memory on the way back.** Memory can be swapped to a disk that still sleeps, so a wake must not wait for it. The hooks of AHCI, NVMe and virtio allocate nothing: what they need exists since the driver started. The USB stack allocates something for every transfer, and so can the network drivers. For them the kernel keeps 4 MB free before the first device stops, and lets go of it before the first one wakes. If it cannot get that, the computer stays awake.

From parking until the other processors run again, interrupts are off on the first processor and the others are halted. A processor stops in its idle loop (`cpu_idle()`), not in the interrupt that asks for it. There it holds no lock: `acquire_spinlock()` handles messages while it waits, so in an interrupt it could hold one. The first processor handles messages, too, while it waits for the others to stop. A processor that is started again claims its start before it takes a lock, and is not reset after that.

- **The way to the PCI configuration comes back first.** The memory window for it (MMCONFIG) is set up by a register of the host bridge, which the firmware has to write again. `r5_early_sleep_hook` is called right after the wake, before ACPI's methods. The x86 PCI controller compares the host bridge's ID through the window with the one before the sleep (`r5_pci_window.h`). When it is right, it writes nothing. When it is not, as with SeaBIOS in QEMU, it writes the lost chipset registers back through the I/O ports 0xcf8 and 0xcfc, from a table with the `q35` computer only. When the window stays away on any computer, the ports are used from then on; they reach the first 256 bytes of each device.
- **A resume hook does not trust its first read.** Where nothing answers, a read gives 0 or all ones, and a wait for a bit to clear ends at once. So each hook first compares something that it knows: the PCI bus manager the ID and then the addresses it wrote, AHCI its version, xHCI its capability registers, virtio its status bits. It returns an error when that is wrong. The others are woken all the same, the syslog has "sleep: N of the devices did not come back", and the reason in `B_POWER_DID_WAKE` names the first one. Its "status" is still `B_OK`: the computer slept.
- **No log line under the scheduler's locks.** Taking a processor away moves its interrupts while the big scheduler lock is held. Nothing below that may write to the syslog or release a semaphore: both wake a thread, which needs the lock. The line "msi: vector ... moved" is written by a timer a moment later.
- **A failed wake.** The mark is `/boot/system/var/log/r5-sleep-mark`. It is written before the programs stop and removed when they run again, so neither a stopped program nor a slow disk is in the way. A power failure in the moment between the two counts as a failed wake, too. When it is there at the next start, sleep is off until an administrator turns it on again (owner, 24 Dec 2026): `BPowerRoster::AllowSleep()` or `r5sleep --allow`. It says `sleeping`, or why R5 restarted the computer itself (`r5_sleep_mark.h`).
- **Drivers that sleep and wake:** PCI, AHCI, NVMe, xHCI with USB hubs and the devices of round 2 below, PS/2 keyboard and mouse, the wired network cards that use the FreeBSD layer, Wi-Fi cards on PCI, HD Audio, the accelerometer of the AMD Sensor Fusion Hub (not seen on a computer yet), virtio disk and network over PCI, and the graphics of QEMU (framebuffer and VESA driver on that one card).
- **Virtual machines:** NVMM switches the processor's extension on when something first looks into `/dev/misc`. It switches it off for the sleep and on again after it. While a virtual machine is open the computer stays awake.
- **The button that wakes the computer** is not a press for the power service: its status is cleared before interrupts are on again, and the button driver ignores what comes until the devices run.
- **The same disk after the wake.** A disk can be exchanged while the computer sleeps, and what the file system has in memory would then go to the wrong one.
  - NVMe compares the serial number, the model and the size of each namespace with those of the first start. On a difference every request fails, and that stays so until the next start of R5, also when the first disk is back.
  - A USB disk is compared twice. xHCI compares the device descriptor and the serial number, as long as its string descriptor says it is. The disk driver compares the size and the first 4 KiB: the partition table with its identifier, or the start of the file system. On a difference the old disk counts as pulled out, so nothing that was kept in memory reaches the new one. The USB stack then finds the device again, and what is in it now works.
  - A serial number or a first block that cannot be read, in three tries, has the same result: nobody knows what disk it is. The log says "not readable" then, and not "another disk".
  - A card reader is one device. When the card in one slot was taken out or exchanged, the volumes on the cards in its other slots go too, and appear again.
  - A USB stick without a serial number, and a card in a card reader, have only the size and the first 4 KiB. Two copies of the same image on two such sticks cannot be told apart.
  - AHCI only sees whether a disk of the same kind (disk or optical drive) answers.
- **The clock** is read from the hardware clock after the wake. When it says a time before the sleep, because it was reset or its battery is empty, the old time stays. The syslog has a line at each wake, "sleep: clock: ...", with both times, the one that was taken, and `system_time()` before and after the sleep. The time of the hardware clock is not written. `r5sleep --wake` does write its alarm registers.
- **Intel graphics** (29 Dec 2026, not tested on a computer): Skylake, Kaby Lake, Coffee Lake and Comet Lake, with the screens as `intel_extreme` knows them. The kernel driver turns the screens off and on itself, for S3 and for S0ix. When no screen comes back, the computer restarts. `docs/GRAPHICS.md`, "The screen of an Intel card around sleep".
- **Everything else keeps the computer awake,** with its name in the reason (for a USB device the name it gives itself, so that it is clear what to unplug, and its driver): every other graphics card, IDE, other USB controllers, the other virtio devices, USB network and Wi-Fi adapters with a driver of the FreeBSD layer ([#5942](https://github.com/r5-operating-system/r5os/issues/5942)), and a USB device that is a disk and something else in one, when the driver of the other part cannot sleep.
- **Which driver needs hooks** (`r5_sleep_drivers.h`): one that sits directly on a device of ACPI, PCI, USB or virtio. A layer above another driver does not, and neither do the drivers in the list there, which have nothing to put to sleep. On a normal computer these refuse for now: the card readers (`sdhci`, `rtsx`), the I2C controller of a touchpad (`pch_i2c`), the older USB controllers, IDE, the random number generator of AMD (`ccp_rng`), `pch_thermal`, and the keys of a laptop (`wmi`, `acpi_thinkpad`): their drivers tell the firmware at the start which keys to report, and not again after a sleep.
- **HD Audio** (round 2, [#5942](https://github.com/r5-operating-system/r5os/issues/5942)). A codec forgets everything in a sleep. The driver keeps the last value of every setting it sent (`r5_hda_settings.h`), and sends them again after the wake: first the power of each part, then the rest. Linux does it in the same way. After that it looks at the jacks, because headphones can have been plugged in or out. The program that plays goes on by itself. A speaker amplifier of its own (`cs35l41`) has no sleep yet; a computer with one that is in use stays awake. Before each reset the driver stops the two command rings and clears what they still report. The controller of QEMU keeps the count of unhandled answers over a reset, and over S3, and then reads no command any more (`r5_hda_commands.h`).
- **Wi-Fi cards on PCI** (round 2, [#5942](https://github.com/r5-operating-system/r5os/issues/5942)). The interface goes down before the sleep and up after it. The card then gets its firmware again, from the disk, which is awake by then, and the network is joined as after any lost connection. This works in the same way for every card, with three differences. The FreeBSD drivers have a suspend and a resume method, which are called. The OpenBSD drivers (`iwm`, `iwx`, `wpi`) need nothing else. `mt7922wifi` got both methods: before the sleep it stops its rings and hands the registers back, as Linux does, and after it the card starts from its reset. Linux keeps the firmware when the card kept its power; R5 does not try that. When the radio was switched off meanwhile, that is not a failed wake. USB Wi-Fi keeps the computer awake. From the end of the suspend to the start of the resume the layer does not call the interrupt handler of a network card, Wi-Fi or wired: another device on the same line may wake first.
- **USB devices after the wake** (round 2, [#5942](https://github.com/r5-operating-system/r5os/issues/5942)). The controller was reset, so every device gets its address and its configuration again: a hub first, then what is behind it. After that there are two kinds:
  - Disks, keyboards, mice, MIDI devices, ECM network adapters and devices that a program uses itself go on where they were. A program that had one open does not notice the sleep. That works behind hubs, too.
  - The driver of any other device would have to set it up again, and drivers only do that for a new one. So the device is taken away and found again, as if somebody pulled it out and plugged it in: Bluetooth (which gets its firmware again), cameras, sound, serial ports, and the other network adapters. A sound card plays on by itself, with the volume it had. A program that had a serial port open has to open it again, and the port can have another number.
  - A device that is not there within 2 seconds, or is another one, counts as pulled out. After 10 seconds for one controller, what is left is found anew, too.
- **The syslog names all of them** after one try, a line "sleep: cannot sleep: ..." for each driver and device. The person sees the first.
- **So do these:** R5 that was started from a USB disk ([#5941](https://github.com/r5-operating-system/r5os/issues/5941)), because nothing is left when that disk does not come back; virtual memory (swap) on a USB disk, because the programs whose memory is there would stop; a processor with five levels of page tables in use (LA57), because the way back builds four; interrupts that do not go through an I/O APIC; a timer other than the APIC's; no memory below 640 KB from the boot loader.

**What the firmware can lose** (round 2, [#5940](https://github.com/r5-operating-system/r5os/issues/5940)). Compared with Linux 7.3:

- **The ACPI NVS memory.** The boot loader notes where it is, from the memory map of UEFI or of the BIOS (`boot/r5_acpi_nvs.h`). For firmware from before 2012, the kernel copies it after `_PTS` and puts it back before `_WAK`. Newer firmware is left alone, as in Linux: ACPI does not ask for this in S3, and on some computers it does harm. The year is in the firmware's release date (SMBIOS). Linux also has a list of computers that are an exception in one way or the other. R5 has no such list: the line `acpi_nvs true` or `acpi_nvs false` in the settings of the sleep takes the place of the year. When the copy is needed and the boot loader gave no complete list, the computer stays awake.
- **PCI interrupt links.** What `_SRS` set at the start is kept, and set again after the wake, before `_WAK`. The link itself is not asked: after S3 its `_CRS` can be empty.
- **Power resources.** The ones that `_PRW` names for the lid and the buttons are switched on before `_DSW`, in the order the firmware gives, and off again after the wake. When one does not come on, or cannot stay on in S3, that device does not wake the computer, and the syslog says so. After `_WAK`, a resource that was on before the sleep and is off now is switched on. R5 does not count who uses a resource, so it never switches one off that it did not switch on.
- **The events of the lid and the buttons stay on** (round 3). The call that prepared them for the wake (`AcpiSetupGpeForWake()`) also took away the reference that keeps an event with a firmware method on while the computer runs, and never gave it back. After the first sleep the lid or a button of a laptop could then have been silent. R5 now calls `AcpiMarkGpeForWake()`, which changes nothing else. QEMU has no such event, so this did not show there.
- **What may wake it** ([#5991](https://github.com/r5-operating-system/r5os/issues/5991), 25 Dec 2026). The three check boxes under Wake go with every sleep: the power service gives them to `_kern_r5_sleep()` as `R5_WAKE_LID`, `R5_WAKE_KEYBOARD` and `R5_WAKE_POINTER`. The buttons and the clock cannot be turned off.
  - **S3:** only the devices that may wake the computer are prepared for it. The others get `_DSW` (or `_PSW`) with 0, because the firmware can have them on by itself; Linux does that for every device when it finds it. A keyboard or mouse on PS/2 is found by its ID (`PNP03xx`, `PNP0Fxx`, also as `_CID`) and has to be present (`_STA`).
  - **S0ix:** the drivers go on, and a report of a source that is off does not end the sleep. A key that is pressed then is not typed after the wake, for a computer in a bag.
  - **What the computer has:** in S0ix a lid, keyboard or pointer whose driver runs; in S3 one with a `_PRW` for that state. A keyboard that the firmware lets wake the computer without saying so in `_PRW` still does, and the page has no line for it.
  - **USB:** in S0ix (see below). In S3 not yet, and neither do touchpads and touch screens on I2C.
- **Wake events.** All events (GPEs) are off from the wake until `_WAK`, so the one that woke the computer is not handled before that. The wake devices are disarmed before `_WAK`; in round 1 that came after it.

What runs with sleep off, too:

- the boot loader notes the ranges of the ACPI NVS memory, and the kernel keeps what the PCI interrupt links were set to;
- the boot loader reserves five pages below 640 KB, after everything the start needs there;
- the kernel keeps a copy of the microcode update it loaded;
- at the start it reads which registers the processor has (CPUID, the MTRR capabilities) and looks for the mark;
- the way out of the kernel tests one more thread flag, and the idle loop reads one number;
- the syslog line about an MSI interrupt that moved to another processor comes from a timer, and an interrupt that cannot move no longer stops a processor from being turned off;
- each interrupt of a network card looks whether that card sleeps;
- drivers register their hooks, and one that goes away waits for a hook that ran out of its time;
- the PCI bus manager notes that an old-style driver wrote the command register of a device. A driver of the device manager uses the PCI module of its parent node, never the old module, or it is noted, too;
- NVMe and virtio disk requests pass a gate, and AHCI, xHCI, virtio and the power button look whether the computer sleeps;
- AHCI, NVMe, xHCI and virtio set up their hardware through new functions that the wake uses, too;
- the reset of a virtio device waits at most 1 second. When it fails that is logged, a device that is starting is not used, and the memory of its queues is not used again;
- a USB disk looks whether the computer sleeps before each operation;
- HD Audio keeps a list of the settings of its codecs, and only one thread at a time talks to them;
- a USB sound card or Davicom network adapter that is plugged in again is only taken for the one that was there when that one is gone; a sound card gets its volume back, and is not used while it is away;
- a USB Bluetooth radio that is pulled out frees its memory, also when nothing used it;
- the USB stack registers a sleep check, and so does the driver of a USB network card, for as long as such a card is plugged in;
- the status of a USB floppy drive has a limit of 10 seconds; it had none;
- an NVMe controller keeps the memory for its start, and does not allocate it at each reset;
- `sync()` of a layer (`write_overlay`, `attribute_overlay`, `log_overlay`) over a file system that has no such call, as on a live disc, succeeds. It returned an error;
- after a reset of an NVMe controller its namespaces stay where they were in memory. When that reset fails, requests fail.

Known limits:

- With the AMD IOMMU on (`iommu true`) the computer stays awake: its driver has no resume.
- The firmware's methods for a sleep and a wake have no limit. One that hangs, hangs the computer.
- A driver whose hook never returns cannot be unloaded any more: what the hook uses would be freed.
- `r5sleep --wake 1` wakes after 2 seconds: the hardware clock counts whole seconds. The time counts from the moment the computer goes to sleep.
- Losing power while asleep looks like a failed wake. What programs wrote between the mark and their stop, normally a fraction of a second, is then lost, as with any power failure.
- A SATA disk that is exchanged for another one during the sleep is not noticed.
- A disk that needs more than 15 seconds to spin up counts as gone.
- The network card gets back the speed that was chosen for it; other settings of a driver are not looked at.
- PCI Express error reporting and other extended configuration space is not put back.
- PS/2 mice are published anew, about 1.5 seconds after the wake; `input_server` drops the old one ("Mouse device exiting") and opens the new one.
- Whether the firmware took xHCI back during S3 is not checked.
- A program's `B_HOLD_SYSTEM_AWAKE` does not stop a sleep that an administrator asks for. It is for the sleep timer, which does not exist yet.

### Suspend to idle (S0ix, round 3, 25 Dec 2026)

The part of S0ix that every computer shares, what the firmware is told, and the parts that only AMD or Intel has. The full comparison with Linux is in `docs/design/SLEEP-S0IX-DIFF.md`. **Off by default**, like S3. It compiles, and its rules are tested on a host. It works in QEMU, with 1 and 4 processors, with BIOS and UEFI (25 Dec 2026). It has not run on a computer yet. The parts for AMD and Intel and the counters (26 Dec 2026) have only been tested on a host and compiled: QEMU has none of that hardware. **On a computer with an AMD or Intel GPU nothing sleeps yet:** the graphics driver has no sleep, so the computer stays awake and says so. The design for it is in `docs/GRAPHICS.md`, "GPU and display around S0ix".

- **Turning it on:** the line `s0ix true` in the same settings file as `s3 true`. The firmware has to offer it (the FADT flag and the LPS0 device). With both lines S0ix comes first; with only `s3 true` nothing changes. `s0ix test` skips both checks and is only for the test in QEMU.
- **The order** is that of S3 up to the last step: programs, disks, the mark, devices. There S0ix does something else (`arch/x86/r5_s2idle.cpp`, based on air/OS's `arch_s2idle.cpp`). Memory, processors and interrupt controllers keep their power, so nothing is saved and no processor is stopped or started again.
- **The processors** rest in their own idle threads. `cpu_idle()` stops the timer of its processor while `gSleepIdle` is set, and `cpu_wants_deepest_idle()` tells `x86_acpi_cstates` and `x86_cstates` to take their deepest state. That is the one place for it, next to `cpu_deep_idle_blocked()`, which still comes first. The scheduler is not changed: a kernel thread that has something to do runs, and then its processor rests again. With no timer, a kernel thread that waits for a time waits until the next event.
- **What the firmware is told.** The `_DSM` of the LPS0 device has a set of functions for the UUID of Intel or AMD and one for that of Microsoft. R5 asks which functions they have, and calls only those. The order is the one that Linux 7.3 used on a computer with an Intel and on one with an AMD processor (`r5_sleep_idle.h`): display off, standby entry, low power entry, and at the wake low power exit, standby exit, display on. On those computers both sets are there and each does a part of the work, so both are called. Some AMD firmware leaves function 0 out when it says which functions it has (`r5_lps0_amd_functions()`). A call that fails is in the syslog and does not stop the sleep.
- **What wakes it:** the power button, the sleep button, opening the lid, pressing a key on a PS/2 keyboard, and the alarm of the clock. The drivers report it with `r5_sleep_note_wake()`. The clock comes through its own interrupt (IRQ 8), through ACPI, or on AMD through the GPIO controller, whichever the chipset uses. After every event R5 also asks the clock itself. A mouse, touchpad or pointing stick on PS/2 wakes it when the Power page says so. Letting go of a key does not count, and neither does a lid that was open all the time.
- **Anything else goes back to sleep.** An interrupt of ACPI, such as one about the battery, lets the timers run for a second, so that the threads of ACPI and the firmware's methods can handle it. Then the processors rest again.
- **The lowest power state of the devices** (26 Dec 2026). After the drivers have stopped their devices, the PCI bus manager saves every configuration, as for S3, and then puts the devices into D3hot, those behind a bridge before the bridge. The rules are in `r5_sleep_power.h`, without a list of devices:
  - These stay on: the display, memory and system devices, every bridge that is not a port of PCI Express, a device without the PCI power management capability, and a port with something behind it that stays on or may wake the computer.
  - The firmware does its part after that (`set_pci_device_power()` of the ACPI module): the power resources in `_PR3` on, `_PS3`, and the ones in `_PR0` off when nothing else needs them. Without a `_PR3` they stay on, because the device would then lose all power (D3cold), and R5 does not do that. At the wake it goes the other way, only for what was changed, and then every device gets its configuration back.
  - **NVMe:** with `StorageD3Enable` in the firmware the disk is shut down as for S3, because it loses its power. Without it the disk goes into its own deepest power state and stays in D0. The order is in `r5_nvme_sleep.h`: first the gate in front of the disk closes, which waits for the last write, then the cache is written, then the power state changes. When the cache cannot be written, the disk is shut down instead. The two laptops have one of each. After the wake the controller is set up again in both cases.
  - **AHCI:** the disks are in standby already; the controller goes to D3hot.
  - **What a device forgets.** Some reset on their way back from D3hot, and a disk can have lost its power. The first 256 bytes of the configuration were saved already. Now PCI Express has the rest, too (`r5_pci_extended.h`): the limits of LTR, ACS (on which the IOMMU depends), the masks of AER, and the L1 substates of a link. Those have an order: ASPM off, the substates off at both ends, their values, on again from the port to the device, ASPM last. Only what was lost is written. The syslog says "lost its settings in the sleep" for each register, also for some that R5 does not set again, such as the size of a resizable BAR. In S3 this is left to the firmware, as before.
  - **No lock of the modules.** The kernel takes the ACPI module before the first device stops and keeps it (`r5_sleep_acpi()`). `get_module()` waits for a lock that another thread can hold while it loads a driver from a disk that sleeps. That goes for S3 as well.
  - A driver tells with `r5_sleep_keep_power()` that its device stays on. `r5_sleep_powers_down()` tells it that this is such a sleep.
  - **Settings:** `s0ix_devices false` leaves all devices in D0, to find out whether a problem comes from this. With `s0ix test` they stay in D0 unless there is a line `s0ix_devices true`.
- **USB keyboards and mice** wake it (26 Dec 2026), when the Power page allows it, the controller can signal from D3hot (PME) and the firmware has a wake event for it (`_PRW`). It is about the ones with the boot protocol, which nearly all have. The driver tells them and the hubs in front of them that they may wake the computer, and suspends the ports. The controller does not say which device it was, so with both allowed the syslog says "the keyboard or mouse". The key itself is not typed. After every event the PCI bus manager looks at the PME bit of the devices that may wake: how that signal arrives, as a GPE, a GPIO or something else, is up to the chipset. The message for the device (`Notify(device, 2)`) counts as a wake by itself when the firmware has a method for the GPE (`_Lxx` or `_Exx`). Without one ACPICA sends that message for every signal on the GPE, whoever sent it; then it is only a reason to look at the PME bit. A signal that comes before the computer rests is remembered until then.
- **With sleep off no firmware is asked about USB.** When a keyboard or mouse is plugged in, the driver only notes that it is there. Whether its controller may wake the computer is asked when S0ix is on and the Power page or a sleep wants to know, once for each controller. So with sleep off, and with `s0ix_devices false`, the page has no choice for a USB keyboard.
- **`system_time()` goes on** during S0ix. In S3 it stands still. To set the clock of every processor back would also set back times that the scheduler had just taken. The wall clock is compared with the hardware clock after the wake, as after S3.
- **The syslog** has one line after every wake: how long it rested, what woke it, how often something else came by, whether a driver kept the processors out of their deep states, whether the deepest state was reached and for how long, and what kept it from that. For example: "S0ix: rested 11000 ms, woken by the clock, back to sleep after 0 other events, processors free to use their deepest state; SLP_S0 not reached; not asleep: PEG0.PEGP". The names are those of the firmware's list of devices that have to sleep (function 1 of the LPS0 device), compared with the state each PCI device was in. On AMD the line does not say yet how deep it was; the log of the power controller is in lines of its own (below). CPU Info has no row for it (owner, 25 Dec 2026).
- **AMD: the power controller (PMC).** Without a message that the system is ready, an AMD processor does not go into its deepest state, S0i3. R5 sends it right before the processors rest, and takes it back after the wake (`arch/x86/r5_s0ix_vendor.cpp`, the rules in `r5_amd_pmc.h`). When it does not answer in time, R5 still takes the message back once after the wake, and then leaves it alone until the next start. The controller also writes a log of the sleep. R5 puts its numbers in the syslog as they are: what each one means is only described in Linux, which is GPL, and has to be measured (#6158). Its registers are found through a pair of registers that the temperature driver uses, too; both take one lock (`r5_amd_smn.h`). An address that the kernel uses as memory is refused. Where its registers are depends on the processor: one table by the ID of the host bridge, the only one in S0ix, with the source of each value. A processor that is not in it, or a controller that does not answer within a second, goes without: the syslog says so, and the rest of S0ix is the same.
- **AMD: the alarm of the clock** goes with that message where that was seen, and then wakes the computer through the GPIO controller. R5 listens to that controller's interrupt only while the computer sleeps, and then always, because the firmware also reports a wake by USB there. The alarm of the hardware clock is always set as well.
- **Intel: two counters** that the firmware's LPIT table names: the time all processors were together in their deepest state, and the time the whole chipset was in its own (SLP_S0). Nothing has to be told. On our Intel computer Linux did not reach SLP_S0 either after the lid or the power button.
- **Not built for Intel:** the list of blocks that kept SLP_S0 away, and telling the chipset to ignore the wishes of some devices. We know both only from Linux, which is GPL.

### The screens (26 Dec 2026)

In S3 the firmware takes the power from the graphics card. In S0ix nothing does, so R5 turns the screens off itself, and only then: with sleep off, or with S3, none of this runs.

- **Who.** The driver of the screens on an AMD card (Display Core) is a part of app_server, not of the kernel. So the screens go off while the programs still run, after the lock screen and right before `_kern_r5_sleep()`, and on again as soon as the programs run again, whatever came of the sleep. The power service asks for it (`AS_R5_SLEEP_SCREENS`, over app_server's admin port, only from uid 0), after it asked the kernel which kind of sleep this is (`R5_SLEEP_IS_S0IX`).
- **What stays.** The mode, the place and the picture of every screen. What the programs draw in between is on the screens after the wake. The pointer comes back where it is by then.
- **When the screens do not turn off,** they are turned on again, the computer stays awake, and the notification says "The screens do not turn off."
- **When they do not come back,** the driver tries it once more, and then with the main screen alone: a monitor that was changed during the sleep must not take the picture of the panel with it. When that works, app_server sees that the other screens are off. It starts each of them once more, and goes on without the ones that fail.
- **When the main screen stays dark too,** the driver answers `B_DEV_NOT_READY`, and the power service asks the kernel to restart the computer (`R5_SLEEP_RESTART`; owner, 26 Dec 2026): nobody can use it without a picture. It does not matter whether the computer slept: a driver may have refused, or turning the screens off may have failed halfway. Any other error, for example no answer in time, is not a reason: the screens may be on.
- **Who may ask that.** The power service tells the kernel right before it turns the screens off (`R5_SLEEP_SCREENS_OFF`), and when they are on again (`R5_SLEEP_SCREENS_ON`). In between that service may ask for a restart, once, and at most 90 seconds after the screens went off or after the sleep was over. Another program with uid 0 may only do it when the service that turned them off no longer exists (`r5_sleep_mark.h`).
- **After such a restart** sleep is off, as after any wake that failed, so it cannot go round and round. The reason is in the mark on the disk. The next start prints it in the syslog, and the notification "Sleep is off" says "The picture did not come back, so the computer restarted."
- **When the power service ends during a sleep,** launch_daemon starts it again and it asks for the screens once. When they are on, this does nothing. When they do not come on, the computer restarts, as above.
- **A graphics driver without this** (Intel, VESA, a virtual machine) answers `B_NOT_SUPPORTED`. Then the kernel decides alone, as before.
- **The kernel's part** of the graphics card, its sleep hook in `radeon_hd`, is in `docs/GRAPHICS.md`, "The GPU around S0ix". Without that hook the kernel's check refuses before any screen goes off. Neither has run on a computer yet.
- **"Display off" by the timer or the lid** is something else, and does nothing on these AMD cards: `radeon_dpms_set()` only remembers it there ([#6163](https://github.com/r5-operating-system/r5os/issues/6163)).

What it does to the hardware, next to a recording of Linux: `docs/DISPLAY-CORE.md`, "Around a sleep".

### The screens (26 Dec 2026)

In S3 the firmware takes the power from the graphics card. In S0ix nothing does, so R5 turns the screens off itself, and only then: with sleep off, or with S3, none of this runs.

- **Who.** The driver of the screens on an AMD card (Display Core) is a part of app_server, not of the kernel. So the screens go off while the programs still run, after the lock screen and right before `_kern_r5_sleep()`, and on again as soon as the programs run again, whatever came of the sleep. The power service asks for it (`AS_R5_SLEEP_SCREENS`, over app_server's admin port, only from uid 0), after it asked the kernel which kind of sleep this is (`R5_SLEEP_IS_S0IX`).
- **What stays.** The mode, the place and the picture of every screen. What the programs draw in between is on the screens after the wake. The pointer comes back where it is by then.
- **When the screens do not turn off,** they are turned on again, the computer stays awake, and the notification says "The screens do not turn off."
- **When they do not come back,** the driver tries it once more, and then with the main screen alone: a monitor that was changed during the sleep must not take the picture of the panel with it. When that works, app_server sees that the other screens are off. It starts each of them once more, and goes on without the ones that fail.
- **When the main screen stays dark too,** the driver answers `B_DEV_NOT_READY`, and the power service asks the kernel to restart the computer (`R5_SLEEP_RESTART`; owner, 26 Dec 2026): nobody can use it without a picture. It does not matter whether the computer slept: a driver may have refused, or turning the screens off may have failed halfway. Any other error, for example no answer in time, is not a reason: the screens may be on.
- **Who may ask that.** The power service tells the kernel right before it turns the screens off (`R5_SLEEP_SCREENS_OFF`), and when they are on again (`R5_SLEEP_SCREENS_ON`). In between that service may ask for a restart, once, and at most 90 seconds after the screens went off or after the sleep was over. Another program with uid 0 may only do it when the service that turned them off no longer exists (`r5_sleep_mark.h`).
- **After such a restart** sleep is off, as after any wake that failed, so it cannot go round and round. The reason is in the mark on the disk. The next start prints it in the syslog, and the notification "Sleep is off" says "The picture did not come back, so the computer restarted."
- **When the power service ends during a sleep,** launch_daemon starts it again and it asks for the screens once. When they are on, this does nothing. When they do not come on, the computer restarts, as above.
- **A graphics driver without this** (Intel, VESA, a virtual machine) answers `B_NOT_SUPPORTED`. Then the kernel decides alone, as before.
- **The kernel's part** of the graphics card, its sleep hook in `radeon_hd`, is in `docs/GRAPHICS.md`, "The GPU around S0ix". Without that hook the kernel's check refuses before any screen goes off. Neither has run on a computer yet.
- **"Display off" by the timer or the lid** is something else: `BScreen::SetDPMS()` in general, and on these AMD cards the screens off with the engine running (`docs/DISPLAY-CORE.md`, "Only the screens off", [#6163](https://github.com/r5-operating-system/r5os/issues/6163)).

What it does to the hardware, next to a recording of Linux: `docs/DISPLAY-CORE.md`, "Around a sleep".

### When it sleeps by itself (round 5, 25 Dec 2026)

Off by default: the line `automatic true` in the settings file of the sleep, next to `s3 true` or `s0ix true`. With it `BPowerRoster::CanSleep()` is true, the values of section 7 count, and the Power page no longer shows Sleep in gray. The power service reads the file for the lid and the buttons when it starts, so restart after a change.

- **The decision** is in `distro/power/server/sleep_decision.h`. It asks no device and calls no service, so the host test plays whole days with it.
- **Time without use.** The time since the last input on any desktop, as for the display. The service asks app_server for it over the admin port (`AS_R5_SCREENS_IN_USE`, 26 Dec 2026). `idle_time()` and `BScreen` belong to the desktop that a program started on. For this service that was Sign in's, so after a sign-in the time ran on while somebody worked (#6163). The time starts again after a wake, after a sleep that was refused, when the plug goes in or out, and when the last hold ends.
- **What holds it back.** A `BPowerKit::BPowerHold` for the computer of any program that runs, also behind the lock and also of somebody else who is still signed in (owner, 25 Dec 2026): a copy goes on when its owner locks the screen. A hold for the display (a film) counts only for the person on screen. R5 takes these itself, and only while sleep works:
  - the mixer, while something is heard: louder than -60 dB, and up to a minute after that. A program that only keeps its sound open does not count;
  - Tracker, while it copies, moves or deletes. A job that is paused does not count;
  - the Package Kit, during the downloads and the installation. Software Update, Appsolutely and `pkgman` all go through it.
- **The lid.** Closing it does what the Power page says, whatever holds the time back. With an external display and "Stay awake when an external display is connected" on, nothing happens until that display is pulled out. Then the lid does what the page says, also "Turn off the display". When an external display is connected while the lid keeps the display off, the display goes on again. A computer that starts with its lid closed stays on. When it wakes with the lid closed and nobody touches it for 30 seconds, it sleeps again: something woke it in a bag. When the sleep is refused, the display goes off, as without sleep.
- **The power button** does what the Power page says. A sleep button (the moon) always means sleep. A press in the first 2 seconds after a wake does not count.
- **A change of mind.** The programs have 5 seconds to get ready. When somebody touches the computer in that time, or opens the lid again, it stays awake; the programs hear `B_POWER_DID_WAKE` with `B_CANCELED`. A sleep that somebody asked for goes on.
- **After a wake** the service reads the lid once more, and turns the display on when the timer had turned it off before the sleep.
- **`acpi_lid`** asked the firmware nothing at the start and said "closed", so the first time that the lid closed after a start did nothing. It asks now, and again after a sleep.
- **Not built:** a keyboard's own sleep key does nothing, and a login over the network does not keep the computer awake.
- **What stays as it is** (owner, 25 Dec 2026): what somebody saved on the Power page before sleep worked, also "Turn off the display" for the lid. CPU Info gets no row about the last sleep.

### What the person sees of it (25 Dec 2026)

All of it only when `CanSleep()` is true, except what comes after a wake that failed.

- **Deskbar menu.** "Sleep" stands under Restart, for everyone. The power service takes `BPowerRoster::Sleep()` without a time to wake from the person on screen; everything else about sleep stays an administrator's request.
- **A sleep that is refused** always gives a notification, "The computer stays awake", with the reason. The power service runs as root and has no language of its own, so it sends `B_POWER_SLEEP_REFUSED` to the programs of the person on screen, and Deskbar shows it (`SleepItems.cpp`). Deskbar knows the kernel's English sentences (`SleepReason.h`) and says them in the person's language; one it does not know is shown as it is. The icon is that of the Power page, without the wrench, which is only for Settings. It stays as long as the person chose in Notifications.
- **Not every few minutes.** The time without use can be refused over and over while nobody is there. The notification waits until somebody uses the computer again, and then there is one, with the last reason. For the lid it waits until the lid is open. A sleep that somebody asked for is answered at once. On Sign in and behind the lock it waits until somebody has signed in. When the computer did sleep in the meantime, nothing is said. A change of mind (somebody touched the computer in time) is no refusal.
- **The password.** Right before the kernel is asked, the power service lets Login lock the screen, so the desktop is not on screen after the wake. It waits at most 2 seconds. When the lock screen does not come, the computer sleeps anyway, the syslog says so, and it is asked again after the wake. A sleep that a device stops after that leaves the screen locked. The guest account has no password and is not locked. A screen saver that would ask for the password itself is ended, so nobody types it twice.
- **After a wake that failed** each person gets one notification after signing in, "Sleep is off". A click on it opens the Power page with "Turn on again" (section 2). The kernel reports the state in `R5_POWER_F_WAKE_FAILED`, `BPowerRoster::WakeFailed()`.

### What to click in QEMU

The host test has the rules. What is on screen needs a person. Run `scripts/qemu-stability-tests.py` with `STAB_SLEEP=1`, `STAB_SLEEP_SETTINGS="automatic true"` and `STAB_ROOT=scripts/sleep-click-root.sh`, or start QEMU with the copy of the image that it planted, with a display. The files under `/tmp` are made in a Terminal; `sleep-click-root.sh` does what they ask.

| Do | See |
|---|---|
| Open the Deskbar menu | "Sleep" under Restart, in each Deskbar style |
| Open Settings, Power, at 1030 by 610 | No scrollbar and no text that is cut. "Require password after sleep" is in the Wake box, gray until the lock is open. With S3 the lines for the keyboard and the mouse are not there: the firmware of QEMU does not say that they can wake the computer. The harness turned it off; turn it on |
| Choose Sleep, then wake QEMU (`system_wakeup`) | The lock screen, never the desktop. The password opens the same desktop |
| Turn the check box off, choose Sleep, wake | The desktop, without a password |
| Let the screen saver with its own password come on, press the power button (set to Sleep), wake | The password is asked once |
| `touch /tmp/refuse`, choose Sleep | At once a notification "The computer stays awake", "The test driver refuses." The screen is not locked |
| Leave it alone for the time on the Power page (at least 5 minutes) twice over, then move the mouse | One notification, within 5 seconds |
| `touch /tmp/allow`, choose Sleep, wake | It sleeps, and there is no notification |
| Run `powerhold awake 1200` in a Terminal, lock the screen, wait for longer than the time | It stays awake. The syslog says that a program keeps it awake |
| The same, but switch to another person instead | It stays awake |
| `touch /tmp/failed`, wait 2 seconds, restart, sign in | One notification "Sleep is off". A click opens the Power page |
| Look at the Power page | "Sleep is off: the last wake failed." and "Turn on again", gray until the lock is open. The page still fits |
| Choose Sleep in the menu panel with the mouse, and leave the mouse alone | No tooltip before the sleep, nor after a refusal |
| Choose Sleep in the Deskbar menu | A notification that says the computer did not wake up the last time |
| Open the lock, click "Turn on again" | The line goes away, and Sleep works again |
| Start once without `automatic true` | No Sleep in the menu, no password check box, and the page as it was |

### Test in QEMU

`scripts/qemu-stability-tests.py` with `STAB_SLEEP=1`, `scripts/sleep-guest.sh` and `scripts/sleep-root.sh`: a `q35` computer with only devices that can sleep, among them two USB hubs with a disk, a network card, a sound card and a serial port, and HD Audio. QEMU writes what HD Audio plays to a file, and the host listens there: the file grows only while the sound card's stream runs, and what is in it must not be silence, nor the same fraction of a second over and over (then the media server has stopped and the card repeats its last buffers). On a desktop where nothing has played the stream stands still. So the test sleeps once like that and starts a sound after the wake (it waits up to 60 seconds for the card to start), and that sound then plays during everything up to the end of the stopped sleeps. The driver also has to say in the syslog that it went on after each wake. The media server plays on HD Audio when nobody chose another card; of the sound card on USB the test only looks whether it is back. First `multicast_ping_test` adds and removes multicast addresses on both network cards while packets come in, which the network programs also do after every wake. After that sleep without a sound come ten sleeps with a wake by the clock while every disk is written and read back, and a file is read from an archive inside another mounted archive (a round is ok when no device stayed away and each disk and the archive did so again after the wake; the networks, and the sound card and the serial port on USB, have to be back, too), a program that needs 20 seconds, and a sleep during which the power goes, and four that are stopped. The power: the host kills QEMU and starts a new one with the same disks. (A reset is no test of that. QEMU keeps the CMOS shutdown byte of a sleep over a reset, and SeaBIOS then wakes the computer.) The host presses Enter until somebody has signed in, but not while the computer sleeps: every key wakes it. For the four that are stopped the harness puts the driver `r5_sleep_test` in its copy of the image (`distro/tests/kernel`, built by `scripts/build-stability-tests.sh`; no image has it). It refuses in the check, lets its hook fail, fails as the last driver of the tree when all the others sleep, and needs longer than its limit. Each time the computer has to stay awake, name the driver, leave no mark, and go on with its disks, the archive, its networks and the sound. A normal sleep has to work after that. Run it with `STAB_SMP=1` and `STAB_SMP=4`. With `STAB_SLEEP_SETTINGS="s0ix test"` every sleep in it is S0ix. QEMU has no firmware for that, so it gets a made-up LPS0 device (`scripts/sleep-host/lps0.asl`, built with `iasl`) that writes down each call, and the host compares them. A sixth part then lets the host press the power button and a key, which have to wake the computer, and move the mouse and plug in a device, which must not. With `STAB_SLEEP_SETTINGS="acpi_nvs true"` and OVMF it copies the NVS memory, which it otherwise does not: the firmware of QEMU is from after 2011. In all these tests `password_after_sleep` is off: behind the lock screen the test programs are no longer those of the person on screen. It returns 1 when a line says FAIL, when the kernel panics, when a program enters the debugger, when one of the parts does not say "ok", or when the test does not end.

**The devices in D3hot.** `scripts/test-sleep-devices.sh IMAGE OUT`, in WSL: the same computer in S0ix with `s0ix_devices true`, with the NVMe disk, the USB controller and a network card each behind a port of PCI Express, and a second AHCI disk. Files are written to four disks until the sleep stops the program that writes them. After the wake each has to be whole, for three of the disks also after an unmount and a mount. Five sleeps, then four that a test driver stops, two of them when the PCI devices are in D3hot already, and one more sleep. The network controller has to be in D3hot every time, by its address. The AHCI and the USB controller of QEMU have no power management capability, so they stay in D0; that they go to D3hot needs a computer. Before the first sleep every driver is loaded, because one that is loaded during a sleep keeps the computer awake (#6166). The test fails when a device does not get its configuration back. The log says which way the NVMe disk took. If it was shut down each time, the other way (the disk's own deepest power state, in D0) still needs a computer: the recording of the Intel laptop has it. The devices of QEMU can keep their settings in D3hot. So this test does not show that LTR, ACS, the masks of AER and the L1 substates come back; only the host test has that. QEMU has no wake event for a USB controller, so a wake by a USB keyboard needs a computer.

### Every x86-64-v2 processor

Sleep is written for every AMD64 computer that meets the x86-64-v2 baseline, AMD and Intel, of any generation. The 5625U is the first test machine, not the target.

- **Which sleep state.** It comes from the firmware alone:
  - the FADT low-power-S0 flag plus an LPS0 device means suspend to idle (S0ix);
  - `_S3_` means suspend to RAM (S3);
  - neither means "This computer cannot sleep".
- **S0ix: one generic path for every vendor.** air/OS's `arch_s2idle` is the basis, made generic:
  - the LPS0 `_DSM` with the Microsoft UUID, plus the AMD or Intel UUID when the firmware offers it. R5 calls every function the `_DSM` reports: display off and on, and sleep entry and exit, in the order the ACPI and Microsoft documents give;
  - the deepest idle state that `x86_acpi_cstates` or `x86_cstates` has;
  - the wake through the SCI.
  - In air/OS a table of root-device IDs gates the whole path. In R5 nothing gates it: every processor runs the generic path, and the vendor part below is added on top.
- **The vendor parts, built in the same step (owner, 22 Nov 2026: complete, not later).** They are not left for later. Each one is used on every processor that has the hardware for it, found from CPUID, PCI and ACPI. Only a processor without that hardware runs the generic path alone.
  - **AMD:**
    - the PMC OS hint over SMN before entry and after exit;
    - the S0i3 counters, to show whether the deepest state was reached and for how long;
    - the blocker log: which device kept the computer out of S0i3.
  - **Intel:**
    - the PMC (`pmc_core` in Linux terms, read as a reference only);
    - the SLP_S0 and package C10 residency counters;
    - the list of IP blocks that were not power-gated, which is Intel's form of the blocker log.
  - **Both:**
    - after every wake the service logs one line with the state reached, the time in it and any blocker;
    - CPU Info shows the last sleep.
  - **When it fails:** a vendor part that fails at run time logs that once and stops for that start. The generic path still runs, so a missing or broken extra never stops sleep.
- **S3: one generic path.** The ACPI sleep sequence with a real-mode wake trampoline, from air/OS's `arch_suspend`, for every firmware that offers `_S3_` and no S0ix.
- **Device hooks are not processor-specific.** xHCI, NVMe, PCI, the network and Wi-Fi drivers, HDA and USB audio suspend the same way on every CPU.
- **ARM64 and RISC-V.** PSCI `SYSTEM_SUSPEND` and SBI SUSP, designed here and built when those targets boot.

### GPU, wake sources, and when sleep is offered

- **GPU and display.** A design in `docs/GRAPHICS.md` first. The fixed GFX9 sequences and the stop at shutdown are not changed without the owner's go and a 5625U boot, as `AGENTS.md` requires. A GPU without a resume path keeps the computer awake, and the page says why.
- **Wake sources.** Lid, power button and keyboard, plus the mouse or touchpad where the firmware offers it. A wake only counts when a wake source reported it or the lid is open, as air/OS does.
- **When sleep is offered.** A sleep state is offered on every x86-64-v2 computer whose firmware reports it, once the generic path for that state has passed its test:
  - S3 in QEMU and on one laptop;
  - S0ix on the 5625U (AMD) and the X1 Carbon (Intel).

  The kernel reports this through the profile call's information block. Until then the page grays Sleep and Wake (section 2).
- **A failed wake turns sleep off on that computer.** The next start sees the mark that the sleep left on the disk. Sleep is then off on that computer until an administrator turns it on again, and the page says why.
- **Pass rules:**
  - **QEMU.** The generic S3 path sleeps and wakes, with no panic, on every boot of the smoke test.
  - **5625U (AMD S0ix) and X1 Carbon (Intel).** On each: close and open the lid five times, with no panic. The desktop, Wi-Fi, Bluetooth, USB and sound come back each time. The battery drain over one hour is recorded in `CHANGELOG.md`.
  - **Any other x86-64-v2 computer.** A result from an owner or tester goes in `CHANGELOG.md`. A failure is fixed in the generic path or in an extra, never with a model check.

## 7. Defaults

| Setting | On battery | Plugged in |
|---|---|---|
| Profile | Balanced | Balanced |
| Turn off the display after | 5 minutes | 10 minutes |
| Put the computer to sleep after | 15 minutes | 30 minutes |

Other defaults:

- **When the lid is closed:** Sleep. While sleep does not work: Turn off the display.
- **When the power button is pressed:** Sleep. While sleep does not work: Ask.
- **Stay awake when an external display is connected:** on.
- **Dim the display on battery:** on.
- **Wake:** lid on, keyboard on, mouse or touchpad off.

## 8. Order of the work

1. This contract and the mockup (done 22 Nov 2026, waiting for "build it").
2. Haiku's `power_daemon` in `distro/` with air/OS's policy and the admin port, `libr5power.so` with `BPowerRoster`, the profile syscall and the new cpufreq interface on AMD (MSR and shared memory) and Intel, and the Power page with Sleep and Wake gray. Stick: the profile visible in `R5 CPPC:` lines and CPU Info on the 5625U.
   - Built 22 Nov 2026 (build 10067). The owner moved two parts of step 3 into it: PowerStatus and its Deskbar item read the battery through `libr5power.so`, and the brightness slider (`BScreen::SetBrightness()`) is on the page. Dimming on battery, the `_BCM` fallback, thermal and the low-battery notification stay in step 3. A processor with only ACPI `_PSS` gets gray profile menus until `_PSS` is built. The state of the tests is in `CHANGELOG.md`.
3. Battery, thermal, the low-battery notification and brightness (`BScreen` first) on the 5625U. PowerStatus and its Deskbar replicant move to `BPowerRoster`.
4. Sleep and wake for every x86-64-v2 computer (its own round, the owner's go first): the generic S0ix and S3 paths and the AMD and Intel vendor parts together, tested in QEMU (S3), on the 5625U (AMD) and on the X1 Carbon (Intel).
   - Round 3, second part, 26 Dec 2026: the firmware calls and the power controller of AMD, the counters of AMD and Intel, what kept the computer out of the deepest state, and the design for the GPU. Off by default, not seen on a computer.
   - Round 5, first part, 25 Dec 2026: the time without use, the lid, the buttons and what holds a sleep back (section 6, "When it sleeps by itself"), off by default. Nothing in Settings or the Deskbar changed.
   - Round 3, first part, 25 Dec 2026: the generic path of S0ix, the firmware calls of Intel and Microsoft, and what wakes it (section 6, "Suspend to idle"). The AMD part, the power states of devices and the counters were not built then.
   - Round 2, in parts, 24 and 25 Dec 2026: what the firmware can lose in S3, and a test of a sleep that is stopped; USB hubs and every kind of USB device behind them; HD Audio; Wi-Fi cards on PCI; mounted network shares and archives, and a check for swap on a USB disk.
   - Round 3, third part, 26 Dec 2026: the lowest power states of devices in S0ix, and USB keyboards and mice that wake it. Not tested on a computer: the graphics driver still keeps it awake.
   - Round 1, 24 Dec 2026: the generic S3 path, off by default (section 6, "What is built"). S0ix, the vendor parts, the GPU's resume, the Wi-Fi and sound drivers, and Sleep in Settings were not built then.
5. ARM64 and RISC-V, in their own trees, when those targets boot.

### R5Book and the other documentation

Every step that ships something a developer can use updates R5Book (`docs/r5book/`) in the same change. A step is not done while R5Book still describes the old state.

- **A new page `power-kit.html`,** in the layout of `bluetooth-kit.html` and `game-kit.html`. It covers:
  - `BPowerRoster`, with every call, the watch messages and their fields, and a short example (a program that pauses its work on "will sleep" and resumes on "did wake");
  - how brightness goes through `BScreen::SetBrightness()`;
  - what a program gets on a computer without a battery, in Safe mode, and before sleep works.
- **Links to that page** from `index.html`, `class-index.html` (`BPowerRoster`) and the page table in `docs/r5book/README.md`.
- **`admin-kit.html`:** the power service as an example of a service that takes admin requests.
- **`docs/LIBR5.md`:** `libr5power.so` and its calls (`AGENTS.md`, LibR5), in the same change as the code.
- **`docs/SETTINGS.md`:** the Power page, with its fixed place, description and lock rules.
- **Step by step:**
  - step 2 writes the page with `BPowerRoster`, the profile and the watch messages;
  - step 3 adds the battery, brightness and the low-battery notification;
  - step 4 adds "will sleep" and "did wake", with the example.

## 9. Not in this contract

- Battery charge limits.
- Wake on LAN.
- Hibernation to disk.
- The on-screen brightness and volume panel (air/OS `src/servers/osd`, on the owner's "maybe" list).
- Per-person power settings.
