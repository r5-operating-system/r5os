/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Other operating systems in the boot menu: step 5 of
	docs/design/INSTALLER.md, section 6, row 22 of section 2 and the texts of
	section 14.

	Windows Boot Manager is looked for at \EFI\Microsoft\Boot\bootmgfw.efi
	and started with LoadImage() and StartImage(), as systemd-boot and GRUB's
	chainloader do. The rules taken from them:
	- Only a file on an EFI system partition is started: the partition R5's
	  loader came from, or one whose EFI_PARTITION_INFO_PROTOCOL says it is a
	  system partition. Nothing is read from NTFS or any other partition.
	- The loader's own partition is searched first (systemd-boot finds
	  Windows on its own ESP).
	- LoadImage() gets a device path, not a buffer, so Secure Boot checks the
	  file as the firmware would, and Windows sees where it came from.
	- A failed LoadImage() or StartImage() is reported, the image is
	  unloaded, and the menu comes back. Nothing is changed on the disk and no
	  firmware variable is written.
	- The 5-minute watchdog the firmware's boot manager sets before it starts
	  a boot option (UEFI 2.x, section 3.1.2) is set before StartImage() and
	  turned off again if the image returns.
	- The countdown and the default only apply to Windows on the disk R5 was
	  started from. A Windows on another disk is listed, but never started by
	  itself; so a USB stick with R5 on it does not start the computer's
	  Windows after 5 seconds.

	The default and the wait come from the EFI variable R5BootMenu
	(<drivers/r5_boot_menu.h>): Windows after 10 seconds, no longer 5, when
	it is missing or not valid (owner, 14 Dec 2026). systemd-boot keeps the same two values
	in LoaderEntryDefault and LoaderConfigTimeout.
*/


#include "r5_other_systems.h"

#include <string.h>

#include <boot/menu.h>
#include <boot/platform.h>
#include <boot/stdio.h>
#include <boot/platform/generic/text_console.h>
#include <boot/platform/generic/text_menu.h>
#include <drivers/r5_boot_menu.h>
#include <efi/protocol/device-path.h>
#include <efi/protocol/loaded-image.h>
#include <efi/protocol/simple-file-system.h>
#include <util/kernel_cpp.h>

#include "efi_platform.h"


// UEFI 2.7, section 13.18. Only the head of the protocol is read; the
// partition record after it is not needed.
#define R5_EFI_PARTITION_INFO_PROTOCOL_GUID \
	{0x8cf2f62c, 0xbc9b, 0x4821, {0x80, 0x8d, 0xec, 0x9e, 0xc4, 0x21, 0xa1, \
		0xa0}}

struct r5_efi_partition_info_head {
	uint32	revision;
	uint32	type;
	uint8	system;
		// 1: the partition is an EFI system partition
	uint8	reserved[7];
};


static efi_guid sSimpleFileSystemGUID = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
static efi_guid sDevicePathGUID = EFI_DEVICE_PATH_PROTOCOL_GUID;
static efi_guid sLoadedImageGUID = EFI_LOADED_IMAGE_PROTOCOL_GUID;
static efi_guid sPartitionInfoGUID = R5_EFI_PARTITION_INFO_PROTOCOL_GUID;

static const char16_t kWindowsLoaderPath[]
	= u"\\EFI\\Microsoft\\Boot\\bootmgfw.efi";

// B8 of docs/design/INSTALLER.md, section 14: the tidy form of
// "Windows Boot Manager"
static const char* const kWindowsLabel = "Windows";

static char16_t sBootMenuName[] = u"R5BootMenu";
static efi_guid sR5VendorGuid = R5_VENDOR_GUID_INIT;

static const size_t kMaxDevicePathNodes = 64;
static const size_t kWatchdogSeconds = 5 * 60;
static const uint64 kWatchdogCode = 0x10000;
	// codes below 0x10000 are reserved for the firmware

static bool sSearched = false;
static efi_handle sWindowsVolume = NULL;
static bool sWindowsOnBootDisk = false;
static bool sMenuOpenedByItself = false;
static r5_boot_menu sBootMenu;
static bool sBootMenuRead = false;


static uint16
node_length(const efi_device_path_protocol* node)
{
	// the nodes are packed; Length may be unaligned
	uint16 length;
	memcpy(&length, &node->Length, sizeof(length));
	return length;
}


static const efi_device_path_protocol*
next_node(const efi_device_path_protocol* node)
{
	return (const efi_device_path_protocol*)((const uint8*)node
		+ node_length(node));
}


static bool
is_end_node(const efi_device_path_protocol* node)
{
	return node->Type == DEVICE_PATH_END
		&& node->SubType == DEVICE_PATH_ENTIRE_END;
}


/*!	The size of the device path in bytes, the end node included, or 0 when
	it is not well formed.
*/
static size_t
device_path_size(const efi_device_path_protocol* path)
{
	const efi_device_path_protocol* node = path;
	for (size_t i = 0; i < kMaxDevicePathNodes; i++) {
		if (node_length(node) < sizeof(efi_device_path_protocol))
			return 0;
		if (is_end_node(node)) {
			return (const uint8*)node - (const uint8*)path
				+ node_length(node);
		}
		node = next_node(node);
	}
	return 0;
}


/*!	The size of the part of the device path that names the disk: everything
	before the hard drive (partition) node. Returns -1 when the path has no
	partition node or is not well formed.
*/
static ssize_t
disk_path_size(const efi_device_path_protocol* path)
{
	const efi_device_path_protocol* node = path;
	for (size_t i = 0; i < kMaxDevicePathNodes; i++) {
		if (node_length(node) < sizeof(efi_device_path_protocol)
			|| is_end_node(node)) {
			return -1;
		}
		if (node->Type == DEVICE_PATH_MEDIA
			&& node->SubType == MEDIA_HARDDRIVE_DP) {
			return (const uint8*)node - (const uint8*)path;
		}
		node = next_node(node);
	}
	return -1;
}


static efi_device_path_protocol*
device_path_of(efi_handle handle)
{
	efi_device_path_protocol* path = NULL;
	if (handle == NULL
		|| kBootServices->HandleProtocol(handle, &sDevicePathGUID,
			(void**)&path) != EFI_SUCCESS) {
		return NULL;
	}
	return path;
}


static bool
on_same_disk(efi_handle a, efi_handle b)
{
	const efi_device_path_protocol* pathA = device_path_of(a);
	const efi_device_path_protocol* pathB = device_path_of(b);
	if (pathA == NULL || pathB == NULL)
		return false;

	ssize_t sizeA = disk_path_size(pathA);
	ssize_t sizeB = disk_path_size(pathB);
	return sizeA > 0 && sizeA == sizeB && memcmp(pathA, pathB, sizeA) == 0;
}


static bool
is_efi_system_partition(efi_handle handle, efi_handle bootDevice)
{
	// The firmware started R5's loader from this partition.
	if (handle == bootDevice)
		return true;

	r5_efi_partition_info_head* info = NULL;
	if (kBootServices->HandleProtocol(handle, &sPartitionInfoGUID,
			(void**)&info) != EFI_SUCCESS || info == NULL) {
		// Firmware without the protocol (older than UEFI 2.7): only the
		// loader's own partition counts.
		return false;
	}

	return info->system == 1;
}


static bool
has_windows_loader(efi_handle handle)
{
	efi_simple_file_system_protocol* fileSystem = NULL;
	if (kBootServices->HandleProtocol(handle, &sSimpleFileSystemGUID,
			(void**)&fileSystem) != EFI_SUCCESS || fileSystem == NULL) {
		return false;
	}

	efi_file_protocol* root = NULL;
	if (fileSystem->OpenVolume(fileSystem, &root) != EFI_SUCCESS
		|| root == NULL) {
		return false;
	}

	efi_file_protocol* file = NULL;
	efi_status status = root->Open(root, &file, kWindowsLoaderPath,
		EFI_FILE_MODE_READ, 0);
	if (status == EFI_SUCCESS && file != NULL)
		file->Close(file);
	root->Close(root);

	return status == EFI_SUCCESS;
}


/*!	R5BootMenu, read once before ExitBootServices. Anything but a whole,
	valid variable with the contract's attributes gives the default: Windows
	after 10 seconds.
*/
static const r5_boot_menu&
boot_menu()
{
	if (sBootMenuRead)
		return sBootMenu;
	sBootMenuRead = true;
	r5_boot_menu_set_default(&sBootMenu);
	if (kRuntimeServices == NULL)
		return sBootMenu;

	r5_boot_menu stored;
	uint32_t attributes = 0;
	size_t size = sizeof(stored);
	efi_status status = kRuntimeServices->GetVariable(sBootMenuName,
		&sR5VendorGuid, &attributes, &size, &stored);
	if (status == EFI_NOT_FOUND)
		return sBootMenu;
	if (status != EFI_SUCCESS || attributes != R5_BOOT_MENU_ATTRIBUTES
		|| !r5_boot_menu_valid(&stored, size)) {
		dprintf("R5 boot menu: R5BootMenu not used (status 0x%lx, size %lu, "
			"attributes 0x%x)\n", (unsigned long)status, (unsigned long)size,
			(unsigned)attributes);
		return sBootMenu;
	}
	sBootMenu = stored;
	dprintf("R5 boot menu: R5BootMenu: default %s, %u seconds\n",
		stored.default_system == R5_BOOT_MENU_DEFAULT_R5 ? "R5" : "Windows",
		(unsigned)stored.timeout);
	return sBootMenu;
}


static void
find_other_systems()
{
	if (sSearched)
		return;
	sSearched = true;

	efi_handle bootDevice = NULL;
	efi_loaded_image_protocol* loadedImage = NULL;
	if (kBootServices->HandleProtocol(kImage, &sLoadedImageGUID,
			(void**)&loadedImage) == EFI_SUCCESS && loadedImage != NULL) {
		bootDevice = loadedImage->DeviceHandle;
	}

	// The loader's own partition first, as systemd-boot does.
	if (bootDevice != NULL && has_windows_loader(bootDevice)) {
		sWindowsVolume = bootDevice;
		sWindowsOnBootDisk = true;
	} else {
		size_t count = 0;
		efi_handle* handles = NULL;
		if (kBootServices->LocateHandleBuffer(ByProtocol,
				&sSimpleFileSystemGUID, NULL, &count, &handles) == EFI_SUCCESS
			&& handles != NULL) {
			for (size_t i = 0; i < count; i++) {
				efi_handle handle = handles[i];
				if (handle == bootDevice
					|| !is_efi_system_partition(handle, bootDevice)
					|| !has_windows_loader(handle)) {
					continue;
				}

				bool sameDisk = on_same_disk(handle, bootDevice);
				if (sWindowsVolume == NULL || (sameDisk && !sWindowsOnBootDisk)) {
					sWindowsVolume = handle;
					sWindowsOnBootDisk = sameDisk;
				}
				if (sWindowsOnBootDisk)
					break;
			}
			kBootServices->FreePool(handles);
		}
	}

	if (sWindowsVolume != NULL) {
		dprintf("R5 boot menu: Windows Boot Manager found on %s\n",
			sWindowsOnBootDisk ? "the boot disk" : "another disk");
	} else
		dprintf("R5 boot menu: no other operating system found\n");
}


/*!	Waits at most \a timeout microseconds for a key the menu knows. Returns
	TEXT_CONSOLE_NO_KEY when the time is up.

	The keystroke is read once per key event, never with a wait of its own:
	some firmware signals WaitForKey without a readable keystroke (a lone
	modifier, some USB keyboards), and the countdown must still end. The timer
	event lives only for this call, so no R5 event outlives the loader.
*/
static int
wait_for_key(bigtime_t timeout)
{
	efi_event timer = NULL;
	if (kBootServices->CreateEvent(EVT_TIMER, TPL_APPLICATION, NULL, NULL,
			&timer) != EFI_SUCCESS || timer == NULL) {
		// Without a timer there is no countdown; wait for a key instead.
		return console_wait_for_key();
	}

	int key = TEXT_CONSOLE_NO_KEY;

	// the timer counts in units of 100 ns
	if (kBootServices->SetTimer(timer, TimerRelative, (uint64)timeout * 10)
			== EFI_SUCCESS) {
		while (true) {
			efi_event events[2] = { kSystemTable->ConIn->WaitForKey, timer };
			size_t index = 0;
			if (kBootServices->WaitForEvent(2, events, &index) != EFI_SUCCESS
				|| index != 0) {
				// the time is up (or waiting failed: count on)
				break;
			}

			// -1: no keystroke after all; 0: a key the menu does not know.
			// Both wait on for the rest of the time.
			int read = console_read_key();
			if (read > 0) {
				key = read;
				break;
			}
		}
	}

	kBootServices->SetTimer(timer, TimerCancel, 0);
	kBootServices->CloseEvent(timer);
	return key;
}


// The firmware's TestString() does not tell: EDK2's graphics console takes
// the font's "unknown glyph" warning for a yes and then draws nothing (the
// labels lost their ellipsis in QEMU, 8 Dec 2026). So the menu always shows
// three dots, which every firmware font has.
static bool
console_can_show_ellipsis()
{
	return false;
}


static efi_status
start_image(efi_handle volume, const char16_t* filePath, size_t filePathSize)
{
	efi_device_path_protocol* volumePath = device_path_of(volume);
	if (volumePath == NULL)
		return EFI_NOT_FOUND;

	size_t volumeSize = device_path_size(volumePath);
	if (volumeSize < sizeof(efi_device_path_protocol))
		return EFI_INVALID_PARAMETER;

	// the volume's path without its end node, a file path node, an end node
	size_t prefixSize = volumeSize - sizeof(efi_device_path_protocol);
	size_t fileNodeSize = sizeof(efi_device_path_protocol) + filePathSize;
	if (fileNodeSize > 0xffff)
		return EFI_INVALID_PARAMETER;
	size_t totalSize = prefixSize + fileNodeSize
		+ sizeof(efi_device_path_protocol);

	uint8* path = NULL;
	efi_status status = kBootServices->AllocatePool(EfiLoaderData, totalSize,
		(void**)&path);
	if (status != EFI_SUCCESS)
		return status;

	memcpy(path, volumePath, prefixSize);

	efi_device_path_protocol node;
	node.Type = DEVICE_PATH_MEDIA;
	node.SubType = MEDIA_FILEPATH_DP;
	node.Length = (uint16)fileNodeSize;
	memcpy(path + prefixSize, &node, sizeof(node));
	memcpy(path + prefixSize + sizeof(node), filePath, filePathSize);

	efi_device_path_protocol end;
	end.Type = DEVICE_PATH_END;
	end.SubType = DEVICE_PATH_ENTIRE_END;
	end.Length = sizeof(efi_device_path_protocol);
	memcpy(path + prefixSize + fileNodeSize, &end, sizeof(end));

	efi_handle image = NULL;
	status = kBootServices->LoadImage(false, kImage,
		(efi_device_path_protocol*)path, NULL, 0, &image);
	kBootServices->FreePool(path);

	if (status != EFI_SUCCESS) {
		// With EFI_SECURITY_VIOLATION the image may be loaded but must not
		// run; unload it.
		if (image != NULL)
			kBootServices->UnloadImage(image);
		return status;
	}

	kBootServices->SetWatchdogTimer(kWatchdogSeconds, kWatchdogCode, 0, NULL);
	status = kBootServices->StartImage(image, NULL, NULL);
	kBootServices->SetWatchdogTimer(0, kWatchdogCode, 0, NULL);

	// After an error, unload the image, as GRUB's chainloader does. An
	// application that called Exit() may already be unloaded by the firmware;
	// UnloadImage() then answers EFI_INVALID_PARAMETER and does nothing.
	if (status != EFI_SUCCESS)
		kBootServices->UnloadImage(image);

	return status;
}


static bool
start_windows(Menu* menu, MenuItem* item)
{
	console_set_color(GRAY, BLACK);
	console_clear_screen();

	dprintf("R5 boot menu: starting Windows Boot Manager\n");
	efi_status status = start_image(sWindowsVolume, kWindowsLoaderPath,
		sizeof(kWindowsLoaderPath));

	// Back here: Windows did not start, or its loader returned.
	dprintf("R5 boot menu: Windows Boot Manager returned 0x%lx\n",
		(unsigned long)status);

	if (status != EFI_SUCCESS) {
		console_set_color(WHITE, BLACK);
		console_clear_screen();
		console_set_cursor(0, 2);
		printf("  Windows could not be started (EFI error 0x%lx).\n\n",
			(unsigned long)(status & ~EFI_ERROR_MASK));
		printf("  Press any key to return to the menu.\n");
		console_wait_for_key();
	}

	// stay in the menu
	return false;
}


uint32
r5_other_systems_boot_options(uint32 bootOptions)
{
	find_other_systems();

	if (sWindowsVolume == NULL || !sWindowsOnBootDisk
		|| (bootOptions & BOOT_OPTION_MENU) != 0) {
		return 0;
	}

	sMenuOpenedByItself = true;
	return BOOT_OPTION_MENU;
}


void
r5_add_other_systems(Menu* menu)
{
	find_other_systems();
	platform_generic_set_text_menu_ellipsis(console_can_show_ellipsis());

	if (sWindowsVolume == NULL)
		return;

	MenuItem* item = new(std::nothrow) MenuItem(kWindowsLabel);
	if (item == NULL)
		return;

	item->SetTarget(start_windows);
	menu->AddItem(item);

	if (!sWindowsOnBootDisk)
		return;

	// B7: the system that started until now stays the default: Windows,
	// unless R5BootMenu says R5 (owner, 14 Dec 2026). "R5 Operating System"
	// is the menu's first item (loader/menu.cpp, user_menu()).
	const r5_boot_menu& settings = boot_menu();
	MenuItem* defaultItem = item;
	if (settings.default_system == R5_BOOT_MENU_DEFAULT_R5) {
		MenuItem* r5Item = menu->ItemAt(0);
		if (r5Item != NULL && r5Item != item && r5Item->IsEnabled())
			defaultItem = r5Item;
	}
	defaultItem->Select(true);

	// B3: only when the menu opened by itself, and only once: after a
	// failed R5 start the loader shows the menu again without a countdown.
	if (sMenuOpenedByItself) {
		sMenuOpenedByItself = false;
		platform_generic_set_text_menu_countdown(defaultItem,
			settings.timeout, wait_for_key);
	}
}


/*!	The size of the device path without its end node, or 0 when it is not
	well formed.
*/
static size_t
device_path_prefix_size(const efi_device_path_protocol* path)
{
	const efi_device_path_protocol* node = path;
	for (size_t i = 0; i < kMaxDevicePathNodes; i++) {
		if (node_length(node) < sizeof(efi_device_path_protocol))
			return 0;
		if (is_end_node(node))
			return (const uint8*)node - (const uint8*)path;
		node = next_node(node);
	}
	return 0;
}


bool
r5_is_loader_disk(efi_handle disk)
{
	efi_loaded_image_protocol* loadedImage = NULL;
	if (disk == NULL
		|| kBootServices->HandleProtocol(kImage, &sLoadedImageGUID,
			(void**)&loadedImage) != EFI_SUCCESS
		|| loadedImage == NULL || loadedImage->DeviceHandle == NULL) {
		return false;
	}

	// A disk without partitions (a "superfloppy") is its own device.
	if (loadedImage->DeviceHandle == disk)
		return true;

	const efi_device_path_protocol* imagePath
		= device_path_of(loadedImage->DeviceHandle);
	const efi_device_path_protocol* diskPath = device_path_of(disk);
	if (imagePath == NULL || diskPath == NULL)
		return false;

	// The partition the loader came from is the disk's path plus one
	// media node: a hard drive node (GPT or MBR) or, on a hybrid ISO
	// started through El Torito, a CD-ROM node (UEFI 2.x, section 10.3.5).
	size_t diskSize = device_path_prefix_size(diskPath);
	size_t imageSize = device_path_prefix_size(imagePath);
	if (diskSize == 0 || imageSize <= diskSize
		|| memcmp(diskPath, imagePath, diskSize) != 0) {
		return false;
	}

	// device_path_prefix_size() walked every node of the image path, so
	// the node at diskSize is whole and imageSize is where its end node
	// starts. The media node must be the last one: next_node() of it is
	// the end node.
	const efi_device_path_protocol* node
		= (const efi_device_path_protocol*)((const uint8*)imagePath
			+ diskSize);
	if (diskSize + node_length(node) != imageSize
		|| !is_end_node(next_node(node))) {
		return false;
	}

	return node->Type == DEVICE_PATH_MEDIA
		&& (node->SubType == MEDIA_HARDDRIVE_DP
			|| node->SubType == MEDIA_CDROM_DP);
}
