/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Firmware for a card, from R5's own folders (r5_file.h).
 */


#include <lx/haiku.h>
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
	firmware = kzalloc(sizeof(struct firmware), GFP_KERNEL);
	if (firmware == NULL)
		return -ENOMEM;
	for (i = 0; i < ARRAY_SIZE(kFolders); i++) {
		char* path = kasprintf(GFP_KERNEL, "%s%s", kFolders[i], name);
		void* data = NULL;

		if (path == NULL) {
			error = -ENOMEM;
			break;
		}
		error = lx_haiku_read_file(path, &data, &firmware->size);
		kfree(path);
		if (error == 0 && firmware->size > 0) {
			firmware->data = data;
			*_firmware = firmware;
			return 0;
		}
		if (error == 0) {
			lx_haiku_free(data);
			error = -EINVAL;
			break;
		}
		if (error != -ENOENT)
			break;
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
