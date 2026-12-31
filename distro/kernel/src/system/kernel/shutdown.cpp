/*
 * Copyright 2009, Olivier Coursière. All rights reserved.
 * Copyright 2004, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * R5 changes (the shutdown hooks) are marked with SPDX-Snippet tags,
 * copyright 2026 R5OS Contributors, MIT.
 * The watched shutdown thread is from air/OS (airos-works/haiku), copyright
 * 2026 jmgasper, MIT, also in SPDX-Snippet tags.
 */


#include <kernel.h>
#include <syscalls.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <fcntl.h>
#include <stdio.h>
#include <string.h>

#include <debug.h>
#include <disk_device_manager/KPartition.h>
#include <lock.h>
#include <team.h>
#include <thread.h>
#include <util/AutoLock.h>
#include <r5_shutdown.h>


static const char* kShutdownTrailPath = "/boot/system/var/log/r5-shutdown-trail";
static int32 sShutdownStuck;
	// a step of the shutdown did not finish in its time: no more file
	// writes or syncs, they could wait for the same lock
static bigtime_t sShutdownStart;


static void
r5_shutdown_trail_step(const char* step, bool reset, bool flushVolume)
{
	if (step == NULL || step[0] == '\0')
		return;
	dprintf("r5 shutdown: %s\n", step);
	if (!r5_shutdown_can_sync())
		return;

	int flags = O_WRONLY | O_CREAT | (reset ? O_TRUNC : O_APPEND);
	int fd = _kern_open(-1, kShutdownTrailPath, flags, 0644);
	if (fd < 0)
		return;

	char line[128];
	int len = snprintf(line, sizeof(line), "%s\n", step);
	if (len > 0) {
		if ((size_t)len >= sizeof(line))
			len = (int)sizeof(line) - 1;
		_kern_write(fd, -1, line, (size_t)len);
		_kern_fsync(fd, false);
	}
	_kern_close(fd);
	// BFS Inode::Sync() (called by _kern_fsync) flushes file data pages but
	// does not flush the BFS metadata journal. Commit the journal so the
	// updated file size survives an immediate reset or power-off.
	if (flushVolume)
		sync();
}


bool
r5_shutdown_can_sync(void)
{
	return are_interrupts_enabled() && !debug_debugger_running()
		&& atomic_get(&sShutdownStuck) == 0;
}


void
r5_shutdown_trail(const char* step, bool reset)
{
	r5_shutdown_trail_step(step, reset, false);
}


void
r5_shutdown_log_previous(void)
{
	int fd = _kern_open(-1, kShutdownTrailPath, O_RDONLY, 0);
	if (fd < 0)
		return;

	char raw[512];
	ssize_t got = _kern_read(fd, 0, raw, sizeof(raw) - 1);
	_kern_close(fd);
	_kern_unlink(-1, kShutdownTrailPath);

	if (got <= 0)
		return;
	raw[got] = '\0';

	char summary[600];
	size_t out = 0;
	bool needSep = false;
	for (ssize_t i = 0; i < got && out + 5 < sizeof(summary); i++) {
		char c = raw[i];
		if (c == '\r')
			continue;
		if (c == '\n') {
			needSep = (out > 0);
			continue;
		}
		if (needSep) {
			summary[out++] = ' ';
			summary[out++] = '-';
			summary[out++] = '>';
			summary[out++] = ' ';
			needSep = false;
		}
		summary[out++] = c;
	}
	summary[out] = '\0';
	if (out > 0)
		dprintf("r5 previous shutdown: %s\n", summary);
}


/* R5: a driver that leaves hardware running (a GPU's command processor,
 * its firmware rings, its interrupts) stops it here, before the machine
 * restarts or powers off. Haiku calls no driver at shutdown, and the
 * 5625U's firmware then starts with the GPU still running. */
static const int32 kMaxShutdownHooks = 8;

struct shutdown_hook {
	r5_shutdown_hook	hook;
	void*				cookie;
};

static shutdown_hook sShutdownHooks[kMaxShutdownHooks];
static mutex sShutdownHookLock = MUTEX_INITIALIZER("r5 shutdown hooks");


status_t
r5_register_shutdown_hook(r5_shutdown_hook hook, void* cookie)
{
	if (hook == NULL)
		return B_BAD_VALUE;
	MutexLocker locker(sShutdownHookLock);
	for (int32 i = 0; i < kMaxShutdownHooks; i++) {
		if (sShutdownHooks[i].hook == NULL) {
			sShutdownHooks[i].hook = hook;
			sShutdownHooks[i].cookie = cookie;
			return B_OK;
		}
	}
	return B_NO_MEMORY;
}


status_t
r5_unregister_shutdown_hook(r5_shutdown_hook hook, void* cookie)
{
	MutexLocker locker(sShutdownHookLock);
	for (int32 i = 0; i < kMaxShutdownHooks; i++) {
		if (sShutdownHooks[i].hook == hook
			&& sShutdownHooks[i].cookie == cookie) {
			sShutdownHooks[i].hook = NULL;
			sShutdownHooks[i].cookie = NULL;
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
// What system_shutdown() does after it was asked runs in a kernel thread of
// its own and is watched: a step that does not finish in its time (a
// driver's hook waiting for hardware that no longer answers, a sync() that
// never returns) must not keep the machine from going off. Such a machine
// answers pings and nothing else (airos-works/haiku #136).
static const char* volatile sShutdownStep;
static int64 sShutdownStepStart;
static int64 sShutdownStepLimit;
static int32 sShutdownStepsDone;

static const bigtime_t kShutdownSyncLimit = 60000000;
static const bigtime_t kShutdownHookLimit = 20000000;


static void
shutdown_step(const char* step, bigtime_t limit)
{
	dprintf("shutdown: %s\n", step);
	sShutdownStep = step;
	atomic_set64(&sShutdownStepLimit, limit);
	atomic_set64(&sShutdownStepStart, system_time());
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
static void
call_shutdown_hooks(bool reboot)
{
	shutdown_hook hooks[kMaxShutdownHooks];
	{
		MutexLocker locker(sShutdownHookLock);
		memcpy(hooks, sShutdownHooks, sizeof(hooks));
	}
	for (int32 i = kMaxShutdownHooks - 1; i >= 0; i--) {
		if (hooks[i].hook == NULL)
			continue;
		dprintf("shutdown: hook %" B_PRId32 " (%p)\n", i, hooks[i].hook);
		shutdown_step("a driver's shutdown hook", kShutdownHookLimit);
		hooks[i].hook(reboot, hooks[i].cookie);
	}
}


/*!	The sync and the hooks, in a kernel thread without pending signals.
	system_shutdown() waits for it, but not for longer than the step that
	runs is allowed (60 s for the sync, 20 s for each hook).
*/
static status_t
finish_shutdown(void* _reboot)
{
	bool reboot = _reboot != NULL;

	shutdown_step("syncing", kShutdownSyncLimit);
	sync();
	char stepBuf[64];
	snprintf(stepBuf, sizeof(stepBuf), "sync_done +%lldms",
		(long long)((system_time() - sShutdownStart) / 1000));
	r5_shutdown_trail_step(stepBuf, false, true);

	snprintf(stepBuf, sizeof(stepBuf), "hooks_start +%lldms",
		(long long)((system_time() - sShutdownStart) / 1000));
	r5_shutdown_trail_step(stepBuf, false, false);
	call_shutdown_hooks(reboot);
	snprintf(stepBuf, sizeof(stepBuf), "hooks_done +%lldms",
		(long long)((system_time() - sShutdownStart) / 1000));
	r5_shutdown_trail_step(stepBuf, false, true);

	atomic_set(&sShutdownStepsDone, 1);
	return B_OK;
}
// SPDX-SnippetEnd


status_t
system_shutdown(bool reboot)
{
	gKernelShutdown = true;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	sShutdownStart = system_time();
	r5_shutdown_trail_step(reboot ? "enter reboot=1" : "enter reboot=0",
		true, false);
// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Restart used to kill_team() every other team, then sync(). kill_team()
	// only signals the team's main thread and does not wait, so sync() walked
	// vnodes and the block cache while those teams were tearing them down.
	// The next boot's trail stopped at "teams_killed": sync() never returned.
	// Power off never killed teams and did reach the end. Both paths now
	// sync, run the shutdown hooks, then reset or power off. A team is not
	// killed: a dying app can take a lock sync() needs, or touch a device
	// the hook just stopped.
	// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The sync and the hooks run in a kernel thread, watched from here: a
	// step that hangs must not keep the machine from going off. A hook still
	// runs to its end unless it takes longer than 20 s.
	dprintf("shutdown: %s requested by thread %" B_PRId32 "\n",
		reboot ? "reboot" : "power off", thread_get_current_thread_id());
	void* argument = reboot ? (void*)1 : NULL;
	atomic_set(&sShutdownStepsDone, 0);
	shutdown_step("starting the shutdown thread", kShutdownSyncLimit);
	thread_id thread = spawn_kernel_thread(&finish_shutdown, "shutdown",
		B_URGENT_DISPLAY_PRIORITY, argument);
	status_t status = thread >= 0 ? resume_thread(thread) : thread;
	if (status != B_OK) {
		dprintf("shutdown: no thread for the last steps: %s\n",
			strerror(status));
		finish_shutdown(argument);
	}

	while (atomic_get(&sShutdownStepsDone) == 0) {
		snooze(100000);
		bigtime_t running = system_time() - atomic_get64(&sShutdownStepStart);
		if (atomic_get(&sShutdownStepsDone) == 0
			&& running > atomic_get64(&sShutdownStepLimit)) {
			dprintf("shutdown: %s did not finish in %" B_PRId64 " s; going "
				"on without it\n", sShutdownStep, running / 1000000);
			// R5: no more file writes or syncs; they could wait on the
			// same lock (arch_cpu_shutdown() asks r5_shutdown_can_sync())
			atomic_set(&sShutdownStuck, 1);
			break;
		}
	}

	dprintf("shutdown: %s\n", reboot ? "resetting" : "powering off");
	status = arch_cpu_shutdown(reboot);
	dprintf("shutdown: %s failed: %s\n", reboot ? "reset" : "power off",
		strerror(status));
	return status;
// SPDX-SnippetEnd
}


//	#pragma mark -


status_t
_user_shutdown(bool reboot)
{
	if (geteuid() != 0)
		return B_NOT_ALLOWED;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A file system that a program makes smaller is lost when that stops
	// halfway (R5_DEVFS_BEGIN_WRITE). The registrar has waited already; this is
	// for a program that calls the kernel by itself.
	if (KPartitionHold::IsAnyWriting()) {
		dprintf("shutdown: waits for a program that changes a partition\n");
		do {
			status_t status = snooze_etc(500000, B_SYSTEM_TIMEBASE,
				B_RELATIVE_TIMEOUT | B_KILL_CAN_INTERRUPT);
			if (status == B_INTERRUPTED)
				return status;
		} while (KPartitionHold::IsAnyWriting());
	}
	// SPDX-SnippetEnd
	return system_shutdown(reboot);
}

