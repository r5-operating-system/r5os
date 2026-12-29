/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Sleep (docs/POWER.md, section 6). A driver that holds hardware tells the
 * kernel here how to put it to sleep and set it up again.
 *
 * A driver of the device manager uses the suspend and resume hooks of its
 * driver_module_info. An old-style driver (one that is not a node of the
 * device manager) registers a sleep hook. Either way both directions exist,
 * or the computer does not sleep: everything is checked before the first
 * device stops, and a device without support is named as the reason.
 *
 * The hooks run in a kernel thread with interrupts on and no lock of the
 * kernel held, one at a time, for at most R5_SLEEP_HOOK_LIMIT. A suspend
 * hook that returns an error has left its device working; the devices that
 * were already asleep are woken and the computer stays on. User threads are
 * stopped while they run, other kernel threads are not: a hook makes sure
 * itself that no new request reaches its hardware. The
 * resume hook can run in another thread than the suspend hook, so what is
 * closed in one and opened in the other is an R5SleepGate (r5_sleep_gate.h),
 * not a lock.
 *
 * The calls that add or remove a hook or a check wait while the devices sleep.
 * Before that they do not wait: a program that is loading a driver goes on
 * until the driver is there, and the sleep then counts it. A caller that holds
 * the device manager's lock, as a driver does while it is probed, keeps a sleep
 * from starting: the sleep gives up after five seconds and the computer stays
 * awake.
 */
#ifndef _KERNEL_R5_SLEEP_H
#define _KERNEL_R5_SLEEP_H


#include <OS.h>


#define R5_SLEEP_HOOK_LIMIT		20000000LL
	// 20 s for each hook, as for a shutdown hook


// The PCI function a hook speaks for, as in pci_info.
typedef struct r5_sleep_pci_device {
	uint8	bus;
	uint8	device;
	uint8	function;
} r5_sleep_pci_device;

typedef status_t (*r5_sleep_hook)(void* cookie, bool resume);

// Says whether something can sleep right now. When it cannot, it calls
// r5_sleep_refuse() for each thing that cannot and returns an error.
typedef status_t (*r5_sleep_check)(void* cookie, char* reason, size_t size);


struct kernel_args;


#ifdef __cplusplus
extern "C" {
#endif

status_t r5_register_sleep_hook(const char* name,
			const r5_sleep_pci_device* device, r5_sleep_hook hook,
			void* cookie);
	// name: at most B_OS_NAME_LENGTH - 1 bytes are kept. device may be NULL.
status_t r5_unregister_sleep_hook(r5_sleep_hook hook, void* cookie);
	// Waits until a sleep that is under way is over, and until a call to this
	// hook that ran out of its time has returned: after this nothing uses the
	// cookie. The caller holds no lock that its hook takes.
bool r5_sleep_has_hook(uint8 bus, uint8 device, uint8 function);

status_t r5_register_sleep_check(r5_sleep_check check, void* cookie);
status_t r5_unregister_sleep_check(r5_sleep_check check, void* cookie);

// Whether a thread waits for an answer of a file server
typedef bool (*r5_sleep_server_busy)(void* cookie);

status_t r5_register_sleep_file_server(team_id team,
			r5_sleep_server_busy busy, void* cookie);
	// A program that is a file system (userlandfs). It stops after all other
	// programs, the one that was registered last first, and only when nobody
	// waits for it. busy is called with a lock held: it does not wait and
	// calls nothing here.
void r5_unregister_sleep_file_server(void* cookie);

void r5_sleep_refuse(char* reason, size_t size, const char* format, ...)
			__attribute__ ((format (__printf__, 3, 4)));
	// Writes a line to the syslog, and to reason when nothing is in it yet: the
	// person sees the first one, the syslog has them all. The text is English
	// and has no final period.
bool r5_sleep_uses_s0ix(void);
	// The settings choose S0ix on this computer. For a sleep check of a device
	// that comes back from S0ix, not from S3.
void r5_sleep_restart(const char* why);
	// For a resume hook, when the computer cannot be used any more: there is no
	// picture and nothing brings it back. The computer restarts as soon as the
	// sleep is over, and then sleep is off, as after a wake that failed.

void r5_sleep_note_wake(uint32 source);
	// What wakes the computer from S0ix: R5_WAKE_* of r5_sleep_request.h. A
	// driver calls it for each press, also from its interrupt handler; it does
	// nothing while the computer does not sleep like that, and for a source
	// that is turned off on the Power page.
bool r5_sleep_ignores(uint32 source);
	// The computer rests in S0ix, and this source is turned off. A key that
	// is pressed then does not count, also not after the wake.
uint32 r5_sleep_allowed_sources(void);
	// what may wake the computer in this sleep, R5_WAKE_*
void r5_sleep_add_wake_source(uint32 source);
	// This computer has a device whose driver reports the source with
	// r5_sleep_note_wake(). It stays known until the next start.
void r5_sleep_add_wake_controller(const r5_sleep_pci_device* controller,
			uint32 source);
	// The same for what can only wake the computer with the PME of its
	// controller, such as a USB keyboard. This only notes it. Whether the
	// firmware lets the controller do that is asked when S0ix is on and
	// somebody wants to know, once for each controller.
bool r5_sleep_can_wake_by(const r5_sleep_pci_device* controller);
	// that answer, for the suspend hook of the controller

bool r5_sleep_powers_down(void);
	// For a suspend hook: the computer goes into S0ix, and afterwards the PCI
	// bus manager puts the devices into their lowest power state (D3hot). They
	// keep their settings there, or lose them: a resume hook sets up its
	// device as after S3. False for S3, where the firmware does that.
void r5_sleep_keep_power(const r5_sleep_pci_device* device);
	// Called by the suspend hook of a device that has to stay in D0: it saves
	// power by itself, or loses more than its driver can set up again.
void r5_sleep_wakes_by(const r5_sleep_pci_device* device, uint32 source);
	// Called by the suspend hook of a device that may wake the computer with
	// its PME: R5_WAKE_* of r5_sleep_request.h.
uint32 r5_sleep_device_power(const r5_sleep_pci_device* device, bool* _keep);
	// For the PCI bus manager: what the two calls above said in this sleep.
struct acpi_module_info* r5_sleep_acpi(void);
	// The ACPI module, for whoever needs it while devices sleep: get_module()
	// waits for a lock, and a thread that loads a driver can hold that while it
	// waits for a disk that sleeps. The kernel takes the module before the
	// first device stops and keeps it. NULL when there was no sleep yet.
void r5_sleep_note_device_wake(uint32 source);
	// For the PCI bus manager: as r5_sleep_note_wake(). When the computer does
	// not rest yet, it is remembered until r5_sleep_check_devices().
void r5_sleep_set_device_check(void (*check)(void));
void r5_sleep_check_devices(void);
	// The PCI bus manager's look at the devices that may wake the computer.
	// It is called before each rest and after each event, because it depends
	// on the firmware how their signal arrives.

typedef status_t (*r5_early_sleep_hook)(void* cookie, bool resume,
			const char** message);
void r5_set_early_sleep_hook(r5_early_sleep_hook hook, void* cookie);
	// For the PCI host bridge only; there is one, NULL takes it away. It runs
	// on the boot processor as the last thing before the sleep and the first
	// after it, before ACPI's methods, with interrupts off and the other
	// processors stopped: it takes no lock but a spinlock of its own and
	// writes no log. message: a constant text that the kernel logs later.

// Private to the kernel
uint32 cpu_sleep_flags(void);
	// R5_POWER_F_S0IX and R5_POWER_F_S3: what the firmware offers
status_t r5_call_early_sleep_hook(bool resume, const char** message);
status_t r5_sleep_init(struct kernel_args* args);
	// after the boot volume is mounted; sees whether the last wake failed
bool r5_sleep_is_automatic(void);
	// The settings let the computer sleep, and the power service may start it
	// by itself: R5_POWER_F_SLEEP_WORKS.
bool r5_sleep_wake_failed(void);
	// Sleep is off until an administrator turns it on again:
	// R5_POWER_F_WAKE_FAILED.
void r5_sleep_trap_thread(void);
	// a user thread on its way out of the kernel waits here
team_id r5_messaging_held_by(void);
	// The kernel shares a lock with the registrar, for the messages it sends to
	// programs. The registrar's team while somebody has it, otherwise -1.
uint32 r5_sleep_wake_sources(void);
	// Which R5_WAKE_CHOICES this computer has, in the state it sleeps in:
	// R5_POWER_F_WAKE_LID and the two after it.
dev_t r5_swap_volume(int32 index);
	// the volume that the swap file with this number is on, -1 after the last

// The processor's part, in arch/<cpu>/r5_suspend.cpp
status_t arch_sleep_init(struct kernel_args* args);
status_t arch_sleep_check(char* reason, size_t size);
status_t arch_sleep_enter(uint32 wakeAfter);
	// B_OK after a sleep and a wake; an error when the computer never slept.
	// wakeAfter: seconds until the clock wakes it, 0 for never.
uint32 arch_sleep_wake_sources(void);
	// which R5_WAKE_CHOICES the firmware can let wake the computer from S3

// The same for S0ix, where the processors only rest (r5_s2idle.cpp). test: also
// on a computer that was not made for it.
status_t arch_sleep_idle_check(bool test, char* reason, size_t size);
status_t arch_sleep_idle_enter(uint32 wakeAfter);
void arch_sleep_note_wake(uint32 source);
bool arch_sleep_is_idle(void);
	// it rests in S0ix, and the reports of the drivers count

// Set while the computer rests in S0ix: each processor then stops its timer in
// cpu_idle() and takes its deepest idle state.
extern int32 gSleepIdle;
void arch_sleep_stop_timer(void);

// A processor that is asked to stop does so in its idle loop (cpu_idle()),
// where it holds no lock and is in no interrupt.
extern int32 gSleepParkRequest;
void arch_sleep_park(void);
	// interrupts are off

#ifdef __cplusplus
}
#endif


#endif	/* _KERNEL_R5_SLEEP_H */
