/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Firmware for a card, from R5's own folders (r5_file.h), and only what is on
 * R5's list (r5_firmware_list.h).
 */


#include <lx/haiku.h>
#include <r5_firmware_list.h>
#include <r5_layer_haiku.h>


/* #pragma mark - firmware */


int
firmware_request_nowarn(const struct firmware** _firmware, const char* name,
	struct device* device)
{
	static const char* const kFolders[] = {
		"/boot/system/non-packaged/data/firmware/",
		"/boot/system/data/firmware/"
	};
	struct firmware* firmware;
	int error = -ENOENT;
	int i;

	*_firmware = NULL;
	if (name == NULL || name[0] == '\0' || strstr(name, "..") != NULL)
		return -EINVAL;
	if (!r5_firmware_is_known(name, NULL, 0)) {
		printk(KERN_DEBUG "firmware %s is not on R5's list\n", name);
		return -ENOENT;
	}
	firmware = kzalloc(sizeof(struct firmware), GFP_KERNEL);
	if (firmware == NULL)
		return -ENOMEM;
	for (i = 0; i < ARRAY_SIZE(kFolders); i++) {
		char* path = kasprintf(GFP_KERNEL, "%s%s", kFolders[i], name);
		void* data = NULL;
		int found;

		if (path == NULL) {
			error = -ENOMEM;
			break;
		}
		found = lx_haiku_read_file(path, &data, &firmware->size);
		if (found == 0) {
			if (r5_firmware_is_known(name, data, firmware->size)) {
				kfree(path);
				firmware->data = data;
				*_firmware = firmware;
				return 0;
			}
			/* perhaps an older one: the next folder may have the right one */
			printk(KERN_ERR "%s is not the file that is on R5's list\n", path);
			lx_haiku_free(data);
			found = -EINVAL;
		}
		kfree(path);
		if (found != -ENOENT)
			error = found;
	}
	kfree(firmware);
	return error;
}


int
request_firmware(const struct firmware** _firmware, const char* name,
	struct device* device)
{
	int error = firmware_request_nowarn(_firmware, name, device);
	if (error != 0)
		dev_err(device, "firmware %s: error %d\n", name, error);
	return error;
}


void
release_firmware(const struct firmware* firmware)
{
	if (firmware == NULL)
		return;
	lx_haiku_free((void*)firmware->data);
	kfree(firmware);
}
