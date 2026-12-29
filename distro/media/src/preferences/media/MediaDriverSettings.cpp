/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "MediaDriverSettings.h"

#include <AdminLock.h>
#include <Directory.h>
#include <String.h>

#include <stdlib.h>
#include <string.h>


// The HDA and usb_audio drivers read these files with load_driver_settings()
// in the kernel. They are the computer's /boot/system/settings/kernel/drivers
// (home layout, 9 Dec 2026), not the home of the person running Media
// (libr5ui, r5_driver_settings_*()). Media writes them through Login after
// unlocking.

static const char* kLatencyKeys[] = {
	"play_buffer_frames",
	"record_buffer_frames"
};
static const char* kLayoutKeys[] = { "channel_layout" };


static status_t
save_setting(const char* fileName, const char* const* keys, int32 keyCount,
	const BString& lines, bool replaceFile, BString& error)
{
	status_t status;
	if (r5_driver_settings_writable()) {
		status = r5_driver_settings_write(fileName, keys, keyCount,
			lines.String(), replaceFile);
		if (status != B_OK)
			error = strerror(status);
	} else {
		status = r5_admin_set_driver_setting(fileName, keys, keyCount,
			lines.String(), replaceFile, error);
	}
	return status;
}


static status_t
write_latency_file(const char* fileName, int32 frames, BString& error)
{
	BString lines;
	if (frames == 256 || frames == 128) {
		lines << "play_buffer_frames " << frames << "\n";
		lines << "record_buffer_frames " << frames << "\n";
	}
	return save_setting(fileName, kLatencyKeys, B_COUNT_OF(kLatencyKeys),
		lines, false, error);
}


int32
media_engine_buffer_frames()
{
	BString value;
	if (r5_driver_settings_read("hda.settings", "play_buffer_frames", value)
			!= B_OK)
		return 0;
	int32 frames = atoi(value.String());
	return frames == 256 || frames == 128 ? frames : 0;
}


status_t
media_set_engine_buffer_frames(int32 frames, BString& error)
{
	const int32 previous = media_engine_buffer_frames();
	status_t status = write_latency_file("hda.settings", frames, error);
	if (status != B_OK)
		return status;
	status = write_latency_file("usb_audio", frames, error);
	if (status != B_OK) {
		// Both drivers keep the same choice.
		BString ignored;
		write_latency_file("hda.settings", previous, ignored);
	}
	return status;
}


int32
media_usb_channel_layout()
{
	BString value;
	if (r5_driver_settings_read("usb_audio", "channel_layout", value) != B_OK)
		return 0;
	int32 channels = atoi(value.String());
	return channels >= 1 && channels <= 16 ? channels : 0;
}


status_t
media_set_usb_channel_layout(int32 channels, BString& error)
{
	BString lines;
	if (channels >= 1 && channels <= 16)
		lines << "channel_layout " << channels << "\n";
	else
		lines << "channel_layout auto\n";
	return save_setting("usb_audio", kLayoutKeys, B_COUNT_OF(kLayoutKeys),
		lines, false, error);
}


bool
media_has_usb_audio()
{
	// usb_audio publishes its cards as audio/hmulti/usb/<n> (sDeviceBaseName
	// in its Driver.cpp).
	BDirectory directory("/dev/audio/hmulti/usb");
	return directory.InitCheck() == B_OK && directory.CountEntries() > 0;
}


bool
media_driver_settings_writable()
{
	return r5_driver_settings_writable();
}
