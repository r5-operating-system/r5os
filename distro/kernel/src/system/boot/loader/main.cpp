/*
 * Copyright 2003-2013, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */


#include "menu.h"
#include "loader.h"
#include "load_driver_settings.h"

#include <boot/stage2.h>
#include <boot/vfs.h>
#include <boot/platform.h>
#include <boot/heap.h>
#include <boot/PathBlocklist.h>
#include <boot/stdio.h>
#include <system_revision.h>

#include "file_systems/packagefs/packagefs.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>

#include <new>

#include <drivers/r5_boot_try.h>

#include "package_support.h"
// SPDX-SnippetEnd


//#define TRACE_MAIN
#ifdef TRACE_MAIN
#	define TRACE(x) dprintf x
#else
#	define TRACE(x) ;
#endif


void *__dso_handle;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

/*!	The boot counter (docs/BOOT-TRY.md). The EFI platform has the real
	calls; every other platform keeps these and starts as before.
*/
extern "C" status_t __attribute__((weak))
platform_r5_boot_try_get(r5_boot_try* bootTry)
{
	return B_UNSUPPORTED;
}


extern "C" status_t __attribute__((weak))
platform_r5_boot_try_set(const r5_boot_try* bootTry)
{
	return B_UNSUPPORTED;
}


/*!	Runs once, unless the person chose a volume or a state in the menu. A
	valid R5BootTry whose fall-back state is on this volume is counted
	(r5_boot_try_next()) and written back before anything starts; then the
	newest or the fall-back state is set on "bootVolume". Anything else
	leaves the variable and the volume as they are: another volume (a USB
	stick) does not have that state.
*/
static void
r5_apply_boot_try(BootVolume& bootVolume)
{
	if (!bootVolume.IsPackaged())
		return;

	r5_boot_try bootTry;
	status_t status = platform_r5_boot_try_get(&bootTry);
	if (status == B_UNSUPPORTED || status == B_ENTRY_NOT_FOUND)
		return;
	if (status != B_OK) {
		dprintf("R5BootTry: cannot read it: %s\n", strerror(status));
		return;
	}
	if (!r5_boot_try_valid(&bootTry, sizeof(bootTry))) {
		dprintf("R5BootTry: not valid, ignored\n");
		return;
	}

	BReference<PackageVolumeInfo> volumeInfo(
		new(std::nothrow) PackageVolumeInfo, true);
	if (volumeInfo.Get() == NULL
		|| volumeInfo->SetTo(bootVolume.RootDirectory(), "system/packages")
			!= B_OK
		|| volumeInfo->LoadOldStates() != B_OK) {
		dprintf("R5BootTry: cannot read the package states\n");
		return;
	}

	PackageVolumeState* fallbackState = NULL;
	for (PackageVolumeStateList::ConstIterator it
			= volumeInfo->States().GetIterator();
		PackageVolumeState* state = it.Next();) {
		if (state->Name() != NULL
			&& strcmp(state->Name(), bootTry.fallback_state) == 0) {
			fallbackState = state;
			break;
		}
	}
	if (fallbackState == NULL) {
		dprintf("R5BootTry: state \"%s\" is not on this volume, left alone\n",
			bootTry.fallback_state);
		return;
	}

	uint8 failedStarts = bootTry.failed_starts;
	int start = r5_boot_try_next(&bootTry);
	status = platform_r5_boot_try_set(&bootTry);
	if (status != B_OK) {
		// Without the count the newest state would be tried at every start;
		// the fall-back state is the one known to work.
		dprintf("R5BootTry: cannot write it: %s\n", strerror(status));
		if (start == R5_BOOT_TRY_START_NEWEST)
			start = R5_BOOT_TRY_START_FALLBACK;
	}

	if (start == R5_BOOT_TRY_START_NEWEST) {
		dprintf("R5BootTry: trying the newest state, %u start(s) left\n",
			bootTry.tries_left);
		return;
	}
	if (start == R5_BOOT_TRY_START_RECOVERY) {
		// Reserved for the recovery partition (docs/design/INSTALLER.md,
		// section 16).
		dprintf("R5BootTry: %u failed starts, no recovery yet\n",
			failedStarts);
	}

	dprintf("R5BootTry: falling back to \"%s\"\n", fallbackState->Name());
	Directory* rootDirectory = bootVolume.RootDirectory();
	rootDirectory->Acquire();
	status = bootVolume.SetTo(rootDirectory, volumeInfo.Get(),
		fallbackState);
	if (status != B_OK) {
		dprintf("R5BootTry: cannot set \"%s\": %s, newest state\n",
			fallbackState->Name(), strerror(status));
		bootVolume.SetTo(rootDirectory);
	}
	rootDirectory->Release();
}

// SPDX-SnippetEnd


extern "C" int
main(stage2_args *args)
{
	TRACE(("boot(): enter\n"));

	if (heap_init(args) < B_OK)
		panic("Could not initialize heap!\n");

	TRACE(("boot(): heap initialized...\n"));

	// set debug syslog default
#if KDEBUG_ENABLE_DEBUG_SYSLOG
	gKernelArgs.keep_debug_output_buffer = true;
	gKernelArgs.previous_debug_size = true;
		// used as a boolean indicator until initialized for the kernel
#endif

	add_stage2_driver_settings(args);

	platform_init_video();

	// the main platform dependent initialisation
	// has already taken place at this point.

	if (vfs_init(args) < B_OK)
		panic("Could not initialize VFS!\n");

	dprintf("Welcome to the Haiku boot loader!\n");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	dprintf("R5 revision: %s\n", get_haiku_revision());
	// SPDX-SnippetEnd

	bool mountedAllVolumes = false;

	BootVolume bootVolume;
	PathBlocklist pathBlocklist;

	if (get_boot_file_system(args, bootVolume) != B_OK
		|| (platform_boot_options() & BOOT_OPTION_MENU) != 0) {
		if (!bootVolume.IsValid())
			puts("\tno boot path found, scan for all partitions...\n");

		if (mount_file_systems(args) < B_OK) {
			// That's unfortunate, but we still give the user the possibility
			// to insert a CD-ROM or just rescan the available devices
			puts("Could not locate any supported boot devices!\n");
		}

		// ToDo: check if there is only one bootable volume!

		mountedAllVolumes = true;

		if (user_menu(bootVolume, pathBlocklist) < B_OK) {
			// user requested to quit the loader
			goto out;
		}
	}

	if (bootVolume.IsValid()) {
		// we got a volume to boot from!

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A volume or a package state the person chose in the menu wins
		// over the boot counter. The menu that opens by itself next to
		// Windows, left with R5 as it was, does not count as a choice.
		if (!gBootParams.GetBool(BOOT_VOLUME_USER_SELECTED, false))
			r5_apply_boot_try(bootVolume);
		// SPDX-SnippetEnd

		// TODO: fix for riscv64
#ifndef __riscv
		load_driver_settings(args, bootVolume.RootDirectory());
#endif
		status_t status;
		while ((status = load_kernel(args, bootVolume)) < B_OK) {
			// loading the kernel failed, so let the user choose another
			// volume to boot from until it works
			bootVolume.Unset();

			if (!mountedAllVolumes) {
				// mount all other file systems, if not already happened
				if (mount_file_systems(args) < B_OK)
					panic("Could not locate any supported boot devices!\n");

				mountedAllVolumes = true;
			}

			if (user_menu(bootVolume, pathBlocklist) != B_OK
				|| !bootVolume.IsValid()) {
				// user requested to quit the loader
				goto out;
			}
		}

		// if everything is okay, continue booting; the kernel
		// is already loaded at this point and we definitely
		// know our boot volume, too
		if (status == B_OK) {
			if (bootVolume.IsPackaged()) {
				packagefs_apply_path_blocklist(bootVolume.SystemDirectory(),
					pathBlocklist);
			}

			register_boot_file_system(bootVolume);

			if ((platform_boot_options() & BOOT_OPTION_DEBUG_OUTPUT) == 0)
				platform_switch_to_logo();

			load_modules(args, bootVolume);

			gKernelArgs.ucode_data = NULL;
			gKernelArgs.ucode_data_size = 0;
			platform_load_ucode(bootVolume);

			// TODO: fix for riscv64
#ifndef __riscv
			// apply boot settings
			apply_boot_settings();
#endif

			// set up kernel args version info
			gKernelArgs.kernel_args_size = sizeof(kernel_args);
			gKernelArgs.version = CURRENT_KERNEL_ARGS_VERSION;
			if (gKernelArgs.ucode_data == NULL)
				gKernelArgs.kernel_args_size = kernel_args_size_v1;

			// clone the boot_volume KMessage into kernel accessible memory
			// note, that we need to 8-byte align the buffer and thus allocate
			// 7 more bytes
			void* buffer = kernel_args_malloc(gBootParams.ContentSize() + 7);
			if (!buffer) {
				panic("Could not allocate memory for the boot volume kernel "
					"arguments");
			}

			buffer = (void*)(((addr_t)buffer + 7) & ~(addr_t)0x7);
			memcpy(buffer, gBootParams.Buffer(), gBootParams.ContentSize());
			gKernelArgs.boot_volume = buffer;
			gKernelArgs.boot_volume_size = gBootParams.ContentSize();

			platform_cleanup_devices();
				// Further cleanup (e.g. heap_release) is the platform's responsibility.

			platform_start_kernel();
		}
	}

out:
	heap_release();
	return 0;
}
