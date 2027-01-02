/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which of the three drivers for an Intel card gets it: intel_extreme, intel_gpu
 * beside it, or intel_gpu_screen with the screens. The kernel may load them in any
 * order, and more than once. In every case below, and in all six orders, exactly one of
 * them has the screens, and at most one renders.
 * The questions are asked by the drivers' own files (Tested.cpp, Intel.cpp,
 * IntelScreen.cpp, intel_maker_screen.h); the kernel, the PCI bus, the settings and
 * the core are made up here. Run by scripts/quality/host-tests.py.
 */

// the stubs of these know no settings, no safe mode, no other driver and no picture
#define get_boot_item host_get_boot_item
#define get_driver_boolean_parameter host_get_driver_boolean_parameter
#define get_next_image_info host_get_next_image_info
#define get_safemode_boolean host_get_safemode_boolean
#define unload_driver_settings host_unload_driver_settings
#include "intel_host.h"
#undef get_boot_item
#undef get_driver_boolean_parameter
#undef get_next_image_info
#undef get_safemode_boolean
#undef unload_driver_settings

#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <vector>


static void* get_boot_item(const char* name, size_t* _size);
static bool get_driver_boolean_parameter(void* settings, const char* name,
	bool unknown, bool noArgument);
static status_t get_next_image_info(int32 team, int32* cookie, image_info* info);
static bool get_safemode_boolean(const char* name, bool byDefault);
static status_t unload_driver_settings(void* settings);

// the files of R5 are in a folder of this test
static std::string sFolder;

static int
test_open(const char* path, int flags, int mode = 0)
{
	return open((sFolder + path).c_str(), flags, mode);
}

static int
test_unlink(const char* path)
{
	return unlink((sFolder + path).c_str());
}

#define open test_open
#define unlink test_unlink

#include <intel_extreme_share.h>
#include <intel_maker_screen.h>
#include <r5_screen_calls.h>

#include "../distro/graphics/gpu-driver/Driver.h"
#include "../distro/graphics/gpu-driver/Screen.h"
#include "r5_i915.h"


namespace beside {
extern const gpu_driver_maker kMaker;
#include "../distro/graphics/gpu-driver/Tested.cpp"
#include "../distro/graphics/gpu-driver/Intel.cpp"
}

namespace screens {
extern const gpu_driver_maker kMaker;
#include "../distro/graphics/gpu-driver/Tested.cpp"
#include "../distro/graphics/gpu-driver/IntelScreen.cpp"

// (sound is not asked about here)
void intel_sound_start(const gpu_driver_card&) {}
void intel_sound_stop() {}
void intel_sound_sleep() {}
void intel_sound_wake() {}
}

#undef open
#undef unlink


static const uint64 kOnIntel = 0xe0000000;
static const uint64 kOnOther = 0x7c00000000;
static const uint16 kKnown = 0x9b41;
// before Skylake: off in r5_gpu_maker.h
static const uint16 kOff = 0x1616;

static const char* const kScreenDriver
	= "/boot/system/add-ons/kernel/drivers/dev/graphics/intel_gpu_screen";
static const char* const kBesideDriver
	= "/boot/system/add-ons/kernel/drivers/dev/graphics/intel_gpu";
static const char* const kAccelerant
	= "/boot/system/add-ons/accelerants/r5_screen.accelerant";

const char* gRevision = "r5-10000";
const char* gSemaphore = NULL;
const r5_core_ops kI915Core = {};
const gpu_driver_screen kScreen = {};

// the computer of a case
static std::vector<pci_info> sCards;
static uint64 sPicture;
static std::map<std::string, bool> sSettings;
static bool sHasFile;
static std::string sSafeMode;
static int sCoreAnswer;
// what is in the mark of an earlier start; empty: there is none
static char sMark[R5_START_MARK_SIZE];

// one start of it
static bool sExtremeIsLoaded;
// intel_gpu is turned off in Device Manager: its file is out of sight
static bool sBesideIsOff;
static bool sBesideRuns;
static bool sScreensRuns;

static int sCases;
static int sFailed;


static void*
get_boot_item(const char* name, size_t*)
{
	static frame_buffer_boot_info info;
	info.physical_frame_buffer = sPicture;
	return sPicture != 0 && strcmp(name, FRAME_BUFFER_BOOT_INFO) == 0 ? &info : NULL;
}


void*
load_driver_settings(const char* name)
{
	return sHasFile && strcmp(name, "intel_extreme") == 0 ? &sSettings : NULL;
}


static status_t
unload_driver_settings(void*)
{
	return B_OK;
}


static bool
get_driver_boolean_parameter(void* settings, const char* name, bool unknown, bool)
{
	if (settings == NULL || sSettings.count(name) == 0)
		return unknown;
	return sSettings[name];
}


static bool
get_safemode_boolean(const char* name, bool byDefault)
{
	return sSafeMode == name || byDefault;
}


static status_t
get_next_image_info(int32, int32* cookie, image_info* info)
{
	if (!sExtremeIsLoaded || (*cookie)++ != 0)
		return B_BAD_VALUE;
	strcpy(info->name, "/boot/system/add-ons/kernel/drivers/bin/intel_extreme");
	return B_OK;
}


extern "C" void
dprintf(const char*, ...)
{
}


sem_id
create_sem(int32, const char* name)
{
	gSemaphore = name;
	return 1;
}


status_t
delete_sem(sem_id)
{
	gSemaphore = NULL;
	return B_OK;
}


static long
nth_card(long index, pci_info* info)
{
	if (index >= (long)sCards.size())
		return B_ENTRY_NOT_FOUND;
	*info = sCards[index];
	return B_OK;
}


static status_t
share_acquire(uint32, intel_share_info* info)
{
	memset(info, 0, sizeof(*info));
	for (const pci_info& card : sCards) {
		if (card.vendor_id == 0x8086) {
			info->device_id = card.device_id;
			break;
		}
	}
	return B_OK;
}


static status_t
share_release(uint32)
{
	return B_OK;
}


extern "C" status_t
get_module(const char* name, module_info** _info)
{
	static pci_module_info pci = {};
	static intel_share_module_info share = {};
	pci.get_nth_pci_info = nth_card;
	share.acquire = share_acquire;
	share.release = share_release;
	if (strcmp(name, INTEL_EXTREME_SHARE_MODULE_NAME) == 0) {
		// it is in the file of intel_extreme
		sExtremeIsLoaded = true;
		*_info = (module_info*)&share;
	} else
		*_info = (module_info*)&pci;
	return B_OK;
}


extern "C" status_t
put_module(const char*)
{
	return B_OK;
}


// #pragma mark - the core


extern "C" {

int
r5_i915_start(const r5_i915_host*, r5_core_card**)
{
	return sCoreAnswer;
}

int r5_i915_draws(r5_core_card*) { return 1; }
void r5_i915_rest(r5_core_card*) {}
void r5_i915_stop(r5_core_card*) {}
int r5_i915_suspend(r5_core_card*, int) { return R5_CORE_OK; }
int r5_i915_resume(r5_core_card*) { return R5_CORE_OK; }
void r5_i915_interrupt(uint32_t) {}
drm_device* r5_i915_screen_device(r5_core_card*) { return NULL; }

}	// extern "C"


// #pragma mark - the drivers


/*!	init_hardware() and init_driver() of Driver.cpp, up to the start of the core. */
static bool
start(const gpu_driver_maker& maker, bool (*wanted)(), gpu_driver_choice (*choice)())
{
	gpu_driver_card card = {};
	if (!wanted() || maker.take(&card) != B_OK)
		return false;
	if (choice() != GPU_DRIVER_ON
		&& !r5_gpu_maker_is_default(card.vendor, card.device)) {
		maker.give_back();
		return false;
	}
	r5_core_card* core = NULL;
	if (maker.start(false, maker.screen != NULL, &core) == R5_CORE_OK)
		return true;
	maker.give_back();
	return false;
}


static void
load(char driver)
{
	switch (driver) {
		case 'e':
			if (!sExtremeIsLoaded)
				sExtremeIsLoaded = !intel_card_is_for_screen_driver();
			break;
		case 'g':
			if (!sBesideRuns && !sBesideIsOff) {
				sBesideRuns = start(beside::kMaker, beside::gpu_driver_is_wanted,
					beside::gpu_driver_read_choice);
			}
			break;
		case 's':
			if (!sScreensRuns) {
				sScreensRuns = start(screens::kMaker, screens::gpu_driver_is_wanted,
					screens::gpu_driver_read_choice);
			}
			break;
	}
}


static void
touch(const char* path, const char* text = "")
{
	const std::string file = sFolder + path;
	for (size_t i = file.find('/', 1); i != std::string::npos; i = file.find('/', i + 1))
		mkdir(file.substr(0, i).c_str(), 0755);
	FILE* out = fopen(file.c_str(), "w");
	if (out == NULL) {
		sFailed++;
		return;
	}
	fputs(text, out);
	fclose(out);
}


static void
add(uint16 vendor, uint16 device, uint64 memory)
{
	pci_info info = {};
	info.vendor_id = vendor;
	info.device_id = device;
	info.class_base = PCI_display;
	info.class_sub = PCI_vga;
	info.u.h0.base_register_flags[2] = PCI_address_type_64;
	info.u.h0.base_registers[2] = (uint32)memory;
	info.u.h0.base_registers[3] = memory >> 32;
	info.u.h0.base_register_sizes[2] = 0x10000000;
	sCards.push_back(info);
}


/*!	An ordinary computer with a card that Intel's own driver is on for, and no file
	of settings.
*/
static void
new_computer(uint16 device = kKnown)
{
	sCards.clear();
	add(0x8086, device, kOnIntel);
	sPicture = kOnIntel;
	sSettings.clear();
	sHasFile = false;
	sSafeMode = "";
	sCoreAnswer = R5_CORE_OK;
	touch(kScreenDriver);
	touch(kBesideDriver);
	touch(kAccelerant);
	sMark[0] = '\0';
}


static void
set(const char* name, bool value)
{
	sHasFile = true;
	sSettings[name] = value;
}


//!	The mark as this version of R5 writes it.
static void
leave_mark()
{
	intel_screen_mark_text(sMark);
}


enum { kExtreme = 1, kExtremeRenders, kScreens, kNobody };


static void
expect(const char* what, int who)
{
	std::string order = "egs";
	do {
		if (sMark[0] != '\0')
			touch(INTEL_SCREEN_MARK, sMark);
		else
			unlink((sFolder + INTEL_SCREEN_MARK).c_str());
		sExtremeIsLoaded = sBesideRuns = sScreensRuns = false;
		gSemaphore = NULL;
		// the kernel looks again when somebody opens /dev/graphics
		for (char driver : order + order)
			load(driver);

		sCases++;
		if (sExtremeIsLoaded != (who == kExtreme || who == kExtremeRenders)
			|| sBesideRuns != (who == kExtremeRenders)
			|| sScreensRuns != (who == kScreens)) {
			sFailed++;
			fprintf(stderr, "FAIL %s, order %s: intel_extreme %d, intel_gpu %d, "
				"intel_gpu_screen %d\n", what, order.c_str(), sExtremeIsLoaded,
				sBesideRuns, sScreensRuns);
		}
	} while (std::next_permutation(order.begin(), order.end()));
}


int
main()
{
	char folder[] = "/tmp/r5-one-driver-XXXXXX";
	if (mkdtemp(folder) == NULL)
		return 1;
	sFolder = folder;
	touch(INTEL_SCREEN_MARK);

	new_computer();
	expect("no file of settings", kScreens);
	set("gpu_debug", true);
	expect("a file about something else", kScreens);
	new_computer();
	set("gpu_maker_core", false);
	expect("gpu_maker_core false turns nothing off", kScreens);
	new_computer();
	set("gpu_maker_screen", false);
	expect("gpu_maker_screen false", kExtremeRenders);
	new_computer();
	set("gpu", false);
	expect("gpu false", kExtreme);
	set("gpu_maker_core", true);
	set("gpu_maker_screen", true);
	expect("gpu false wins", kExtreme);

	new_computer();
	sSafeMode = B_SAFEMODE_SAFE_MODE;
	expect("safe mode", kExtreme);
	sSafeMode = B_SAFEMODE_FAIL_SAFE_VIDEO_MODE;
	expect("the fail-safe picture", kExtreme);

	// a start that did not pass
	new_computer();
	leave_mark();
	expect("marked", kExtremeRenders);
	gRevision = "r5-10001";
	expect("marked by an older R5", kScreens);
	gRevision = "r5-10000";
	new_computer();
	sCoreAnswer = R5_CORE_FAILED;
	expect("the core fails with the card in its hands", kNobody);

	new_computer();
	unlink((sFolder + kScreenDriver).c_str());
	expect("no intel_gpu_screen", kExtremeRenders);
	new_computer();
	unlink((sFolder + kAccelerant).c_str());
	expect("no accelerant", kExtremeRenders);

	new_computer();
	unlink((sFolder + kBesideDriver).c_str());
	sBesideIsOff = true;
	expect("intel_gpu is turned off", kExtreme);
	sBesideIsOff = false;

	new_computer(kOff);
	expect("a card that is off", kExtreme);
	set("gpu_maker_core", true);
	expect("a card that is off, asked for", kScreens);
	set("gpu_maker_screen", false);
	expect("a card that is off, asked for without the screens", kExtremeRenders);

	new_computer();
	add(0x1002, 0x15e7, kOnOther);
	expect("a second card of AMD", kScreens);
	sPicture = kOnOther;
	expect("the picture is on the card of AMD", kExtremeRenders);
	set("gpu_maker_core", true);
	expect("the picture is on the card of AMD, asked for", kScreens);
	new_computer();
	sPicture = 0;
	expect("no picture of the firmware", kScreens);

	// two of Intel: the first one counts
	new_computer(kOff);
	add(0x8086, kKnown, kOnOther);
	expect("a second card of Intel that is on", kExtreme);

	const std::string clean = "rm -r '" + sFolder + "'";
	if (system(clean.c_str()) != 0)
		sFailed++;
	printf("one driver for an Intel card: %d starts, %d failed\n", sCases, sFailed);
	return sFailed == 0 ? 0 : 1;
}
