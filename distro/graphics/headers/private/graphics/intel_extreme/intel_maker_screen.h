/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef INTEL_MAKER_SCREEN_H
#define INTEL_MAKER_SCREEN_H


/*!	Which driver has an Intel card with all its screens: intel_extreme, or
	intel_gpu_screen with Intel's own core (docs/design/GPU-LINUX-CORE.md, step
	L4b). Both ask here, and so does intel_gpu, which shares the card with
	intel_extreme. Until intel_gpu_screen begins, the answer is the same in whatever
	order the kernel loads them. From then on the card is not for the other two until
	the computer starts again, also when that start fails: Intel's core may have left
	the card half set up. Not for applications.
*/


#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include <driver_settings.h>
#include <image.h>
#include <ksystem_info.h>
#include <OS.h>
#include <PCI.h>
#include <safemode.h>

#include <r5_start_mark.h>


#define INTEL_SCREEN_DRIVER	"intel_gpu_screen"
/*	What intel_gpu_screen remembers of its starts (StartCheck.h of the GPU drivers):
	the first says that it stays off, the second that a start has not passed yet.
	intel_gpu has its own, without "_screen". */
#define INTEL_SCREEN_MARK \
	"/boot/system/settings/kernel/drivers/intel_extreme_screen_screen_start"
#define INTEL_SCREEN_TRY \
	"/boot/system/settings/kernel/drivers/intel_extreme_screen_start_try"
/*	A semaphore of the kernel, there from the moment that Intel's core gets the card
	until the computer goes off. */
#define INTEL_SCREEN_BEGUN	"intel_gpu_screen begun"


static inline bool
intel_file_is_there(const char* path)
{
	int file = open(path, O_RDONLY | O_CLOEXEC);
	if (file < 0)
		return false;
	close(file);
	return true;
}


/*!	The card that intel_gpu_screen would take: the first of Intel. 0 without one. */
static inline uint16
intel_screen_card()
{
	pci_module_info* pci;
	if (get_module(B_PCI_MODULE_NAME, (module_info**)&pci) != B_OK)
		return 0;
	uint16 device = 0;
	pci_info info;
	for (long i = 0; device == 0 && pci->get_nth_pci_info(i, &info) == B_OK; i++) {
		if (info.vendor_id == 0x8086 && info.class_base == PCI_display)
			device = info.device_id;
	}
	put_module(B_PCI_MODULE_NAME);
	return device;
}


static inline void
intel_screen_mark_text(char text[R5_START_MARK_SIZE])
{
	static const char* const kFolders[] = R5_FIRMWARE_FOLDERS;
	r5_start_mark_text(text, get_haiku_revision(), 0x8086, intel_screen_card(), kFolders,
		sizeof(kFolders) / sizeof(kFolders[0]), "i915");
}


/*!	Whether its starts did not pass the checks, and nothing is new since. The mark of
	an older R5, or from before other firmware, does not count: then intel_gpu_screen
	tries again.
*/
static inline bool
intel_screen_start_failed(const char* mark)
{
	if (!intel_file_is_there(mark))
		return false;
	char text[R5_START_MARK_SIZE];
	intel_screen_mark_text(text);
	return r5_start_mark_is_there(mark, text);
}


/*!	From now on intel_extreme has the card, without a second try. */
static inline status_t
intel_screen_give_up(const char* mark)
{
	char text[R5_START_MARK_SIZE];
	intel_screen_mark_text(text);
	return r5_start_mark_write(mark, text);
}


/*!	Whether the kernel has a driver of this name in memory. One that did not take
	a card is not there any more.
*/
static inline bool
intel_driver_is_loaded(const char* name)
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(B_SYSTEM_TEAM, &cookie, &info) == B_OK) {
		const char* leaf = strrchr(info.name, '/');
		if (strcmp(leaf != NULL ? leaf + 1 : info.name, name) == 0)
			return true;
	}
	return false;
}


/*!	Whether intel_gpu_screen gave the card to Intel's core in this start of the
	computer. After a failure the add-on itself is not in memory any more.
*/
static inline bool
intel_screen_was_begun()
{
	sem_info info;
	int32 cookie = 0;
	while (get_next_sem_info(B_SYSTEM_TEAM, &cookie, &info) == B_OK) {
		if (strcmp(info.name, INTEL_SCREEN_BEGUN) == 0)
			return true;
	}
	return false;
}


/*!	False too when its starts did not pass the checks, in safe mode, and when a file
	is missing. Then intel_extreme has the card, as always. Turning the
	setting off for one start lets the next one try again.
*/
static inline bool
intel_maker_screen_is_wanted()
{
	void* settings = load_driver_settings("intel_extreme");
	if (settings == NULL)
		return false;
	const bool wanted
		= get_driver_boolean_parameter(settings, "gpu", true, true)
		&& get_driver_boolean_parameter(settings, "gpu_maker_core", false, false)
		&& get_driver_boolean_parameter(settings, "gpu_maker_screen", false,
			false);
	unload_driver_settings(settings);
	if (!wanted) {
		unlink(INTEL_SCREEN_MARK);
		unlink(INTEL_SCREEN_TRY);
		return false;
	}
	if (get_safemode_boolean(B_SAFEMODE_SAFE_MODE, false)
		|| get_safemode_boolean(B_SAFEMODE_FAIL_SAFE_VIDEO_MODE, false)
		|| intel_screen_start_failed(INTEL_SCREEN_MARK))
		return false;

	const bool user = !get_safemode_boolean(B_SAFEMODE_DISABLE_USER_ADD_ONS,
		false);
	return (intel_file_is_there("/boot/system/add-ons/kernel/drivers/dev/"
				"graphics/" INTEL_SCREEN_DRIVER)
			|| (user && intel_file_is_there("/boot/system/non-packaged/add-ons/"
				"kernel/drivers/dev/graphics/" INTEL_SCREEN_DRIVER)))
		&& (intel_file_is_there("/boot/system/add-ons/accelerants/"
				"r5_screen.accelerant")
			|| (user && intel_file_is_there("/boot/system/non-packaged/add-ons/"
				"accelerants/r5_screen.accelerant")));
}


/*!	Whether intel_extreme and intel_gpu have to leave the card alone. */
static inline bool
intel_card_is_for_screen_driver()
{
	return intel_driver_is_loaded(INTEL_SCREEN_DRIVER) || intel_screen_was_begun()
		|| intel_maker_screen_is_wanted();
}


#endif	/* INTEL_MAKER_SCREEN_H */
