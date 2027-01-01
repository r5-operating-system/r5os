# Boot counter (R5BootTry)

Contract for the boot counter of the update service (`docs/design/X1-TEST-UPDATER.md`, "Boot counter"; owner's answers 8 Dec 2026). Written 8 Dec 2026. Compiled in every whole build since 8 Dec 2026; run in QEMU with OVMF on 11 Dec 2026, where a forced failed start fell back by itself (`docs/changelog/2026-W50.md`); no run on hardware recorded.

When the update service has installed a new build it restarts into it. If that build does not reach Sign in, the next start goes back to the package state that ran before, without a menu and without a person. This is loader code on the path of every start: change it only with a test of every case below in QEMU with OVMF, then once on real hardware, and record that in `CHANGELOG.md`.

## The variable

- Name `R5BootTry`, vendor GUID `83004fc5-24e6-4807-a24b-1f64ea99fee0` (R5's own, made for this on 8 Dec 2026; the recovery partition's GPT type GUID goes in the same table, `docs/design/INSTALLER.md` section 16).
- Attributes: non-volatile, boot service access, runtime access. A variable with other attributes is not R5's and is ignored.
- Exactly 80 bytes, little-endian (every R5 target). Header: `headers/private/drivers/r5_boot_try.h` (`distro/kernel/...`), shared by the loader, the `efi_vars` driver and sudo_server.

| Offset | Size | Field | Value |
|---|---|---|---|
| 0 | 4 | magic | `0x54423552` ("R5BT" in memory) |
| 4 | 2 | version | 1 |
| 6 | 2 | size | 80 |
| 8 | 1 | mode | 1 try, 2 fell back |
| 9 | 1 | tries left | starts of the newest state still allowed (armed with 1) |
| 10 | 1 | failed starts | starts since the last confirmed one; the loader adds 1 at each start it handles (stops at 255), a confirmation sets 0 |
| 11 | 1 | reserved | 0 |
| 12 | 4 | reserved | 0 |
| 16 | 64 | fallback state | `state_...`, the folder in `system/packages/administrative`, terminated; only letters, digits, `_`, `-`, `:` after `state_` |

`r5_boot_try_valid()` is the one check; everyone who reads or writes the variable uses it. A new field is a new version; version 1 readers ignore a version 2 variable, so a loader never acts on a format it does not know.

No variable is the normal case: the loader starts the newest state, as Haiku always did.

## The loader

`distro/kernel/src/system/boot/loader/main.cpp` (a copy of Haiku's, the R5 part in SPDX snippets), `r5_apply_boot_try()`. EFI side: `platform_r5_boot_try_get()` and `_set()` in `distro/kernel/src/system/boot/platform/efi/r5_efi_runtime.cpp`; other platforms have weak stubs that answer `B_UNSUPPORTED`.

Runs unless the person chose a volume or a package state in the boot menu (`BOOT_VOLUME_USER_SELECTED`, set by the menu itself): that choice wins and the variable is not touched. Opening the menu and starting R5 as it is still counts, so the menu that opens by itself on a disk with Windows (`docs/design/INSTALLER.md`, section 14) does not stop the counter. Then:

1. Read the variable. None, unsupported, unreadable or not valid: start as always, write nothing.
2. Look for the fallback state among the states of the chosen volume (`PackageVolumeInfo::LoadOldStates()`). Not there (another volume, a USB stick): start as always, write nothing.
3. Count (`r5_boot_try_next()`), then write the variable back and read it back, before anything starts:
   - mode try, tries left > 0: tries left − 1, start the newest state;
   - mode try, tries left 0: mode becomes fell back, start the fallback state;
   - mode fell back: start the fallback state. With 2 or more failed starts before this one the rule answers "recovery" (`docs/design/INSTALLER.md`, section 16); until the recovery partition exists the loader starts the fallback state and says so in the log.
4. If the write fails, the newest state is not started: the fallback state is, because without the count the newest would be tried at every start.
5. The fallback state is set with `BootVolume::SetTo(root, info, state)`, the same call as "previous state…" in the boot menu. If that fails, the newest state starts.

When the variable is there, every decision leaves one `R5BootTry:` line in the loader's output (the start of the syslog).

With one try (owner, 8 Dec 2026): start 1 is the new build. If it does not reach Sign in (hang, reset, power held), start 2 is the old state. If that one does not confirm either, start 3 is where recovery comes in.

## The update service

`distro/update/server/UpdateService.cpp`; calls in `<R5Update.h>` (`docs/LIBR5.md`, "Update service"), carried out by sudo_server for uid 0 only (`distro/sudo/BootTry.cpp`).

- **Arm** (`r5_update_arm_boot_try()`), after the package_daemon transaction and before the restart: mode try, 1 try, 0 failed starts, fallback state = the state that runs now. That is the old state the loader or a person started, or, when the newest runs, the state folder the transaction just made. After a fall-back, a newer build is armed with the same good state, never with the failed build's folder.
- **Confirm** (`r5_update_confirm_boot_try()`), when a start reached Sign in (Login, `r5_update_report_started()`), in the test channel too (owner, 8 Dec 2026). The test channel's logs are sent after that, tried again at every interval; confirming does not wait for them. The service asks package_daemon which state runs (`BInstallationLocationInfo::ActiveStateName()`):
  - the newest state runs: the variable is removed;
  - an old state runs and the mode is fell back: failed starts go to 0, the rest stays, so the loader keeps starting that state ("keep starting the old state", owner, 8 Dec 2026). The variable stays in fell-back mode until a newer build is armed: without it the loader would start the newest state, which is the build that failed. So every later start logs "R5BootTry: falling back" and counts one failed start, which its confirmation sets to 0 again; the service logs the counter before the confirmation ("start reached Sign in": 2 failed starts on the first fall-back start, the trial and the fall-back; 1 on each later one) and after it ("boot counter after the confirmation: … 0 failed start(s)", QEMU 11 Dec 2026);
  - an old state runs and the mode is try (the person chose a state in the menu, or the loader could not write): the variable stays as it is.
- A build id is never installed twice, so the build that failed stays out until the channel has a newer one. While an old state runs, or while a start is not confirmed, no state folder is removed and nothing new is installed.
- No variables (a BIOS start, safe mode, QEMU without OVMF): arming answers `B_NOT_SUPPORTED`, the service says so in syslog and restarts without a fall-back.

`sudo r5update counter` shows the variable; `r5update status` shows how this start went.

## Who may write it

- The loader, through the firmware, before the kernel runs.
- `/dev/misc/efi_vars` (`docs/EFI-RUNTIME.md`): uid 0 may read, delete or write `R5BootTry` of the R5 GUID, whole, with the attributes above and contents that `r5_boot_try_valid()` accepts (checked again on the kernel's copy). No other name of the R5 GUID can be read or written.
- sudo_server: `kMsgSudoBootTryRead`, `kMsgSudoBootTryArm`, `kMsgSudoBootTryConfirm`, uid 0 only; a Yes from the administrator prompt is not enough. Every write is read back.

The variable does not hold a secret. Anyone with uid 0 can already install packages; the counter only chooses between states that are on the disk.

## Limits

- A power loss between the transaction and the arming restarts into the new build without a fall-back. The menu's "previous state…" still works.
- Decided by the owner (8 Dec 2026): a start is confirmed when Sign in appears, also in the test channel and also when our server is off. A fall-back start with the server off is therefore confirmed and does not lead to recovery; its logs follow when the server is back.
- A volume or state chosen in the menu is not counted; the next start without that choice counts. A start in safe mode is counted, and the update service does not run in safe mode, so that start is not confirmed: the start after it falls back.
- A broken loader cannot be helped by the counter, because the loader reads it: that is step 3 (`BOOTX64_prev.EFI`).

## Test

Not run yet. In QEMU with OVMF (`docs/EFI-RUNTIME.md`, "Test"), with `boot_try_test` from `scripts/build-stability-tests.sh`:

1. `boot_try_test logic`: the rules (also on a Linux host, see the file).
2. `boot_try_test refused`: the driver refuses a bad magic, a bad mode, a bad state name, a short size, other attributes, and any other name of the R5 GUID.
3. No variable: the loader log has no `R5BootTry:` line; the start is as before.
4. `boot_try_test fail <state>` with a state from `/boot/system/packages/administrative`, restart: the loader log says "falling back", `r5update status` says "start: fallback", `boot_try_test show` says mode 2, failed starts 0 after Sign in.
5. The real path: publish a build with `scripts/x1-channel.py`, let the service install it and restart. In the trial start, reset QEMU before Sign in (monitor `system_reset`): the next start falls back. Then publish a newer build: it is armed with the same good state, starts, confirms, and the variable is gone.
6. In a trial, open the menu with Space and choose "previous state…": the variable does not change. Open the menu and continue without a choice: the trial counts as usual.
7. Server off: stop `x1-channel.py serve`, then `boot_try_test fail <state>` and restart. The fall-back start reaches Sign in and `r5update status` says "confirmed" while the syslog says "logs not sent, trying again"; `boot_try_test show` says mode 2, failed starts 0 (the old state keeps starting). Start the server again: the logs of that start arrive at the next interval.
