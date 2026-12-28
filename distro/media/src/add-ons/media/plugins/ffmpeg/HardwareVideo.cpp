/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "HardwareVideo.h"

#include <stdlib.h>
#include <string.h>
#include <syslog.h>

#include <Autolock.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Path.h>

#include <driver_settings.h>


static BLocker sLock("hardware video");
static AVBufferRef* sDevice;
static int32 sUsers;
static bool sBroken;


void
HardwareVideo::GetSettings(hardware_video_settings& settings)
{
	settings.enabled = false;
	settings.testAnyCodec = false;
	settings.testPretend = false;
	settings.testFailPicture = 0;

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append("Media/video_decoding") != B_OK) {
		return;
	}
	void* handle = load_driver_settings(path.Path());
	if (handle == NULL)
		return;

	settings.enabled = get_driver_boolean_parameter(handle, "hardware", false,
		true);
	settings.testAnyCodec = get_driver_boolean_parameter(handle,
		"test_any_codec", false, true);
	settings.testPretend = get_driver_boolean_parameter(handle, "test_pretend",
		false, true);
	settings.testFailPicture = atoi(get_driver_parameter(handle,
		"test_fail_picture", "0", "0"));
	unload_driver_settings(handle);
}


const AVCodec*
HardwareVideo::FindDecoder(AVCodecID codec,
	const hardware_video_settings& settings)
{
	switch (codec) {
		case AV_CODEC_ID_H264:
		case AV_CODEC_ID_HEVC:
		case AV_CODEC_ID_VP9:
		case AV_CODEC_ID_AV1:
			break;
		default:
			// FFmpeg decodes some others with shaders. Whether that is
			// faster than the processor was never measured.
			if (!settings.testAnyCodec)
				return NULL;
	}

	// avcodec_find_decoder() can give one that only has the processor, such
	// as dav1d for AV1.
	void* cookie = NULL;
	while (const AVCodec* decoder = av_codec_iterate(&cookie)) {
		if (decoder->id != codec || !av_codec_is_decoder(decoder))
			continue;
		const AVCodecHWConfig* config;
		for (int i = 0; (config = avcodec_get_hw_config(decoder, i)) != NULL;
				i++) {
			if (config->device_type == AV_HWDEVICE_TYPE_VULKAN
				&& config->pix_fmt == AV_PIX_FMT_VULKAN
				&& (config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)
					!= 0) {
				return decoder;
			}
		}
	}
	return NULL;
}


AVBufferRef*
HardwareVideo::GetDevice()
{
	BAutolock locker(sLock);
	if (sBroken)
		return NULL;

	if (sDevice == NULL) {
		int error = av_hwdevice_ctx_create(&sDevice, AV_HWDEVICE_TYPE_VULKAN,
			NULL, NULL, 0);
		if (error < 0) {
			syslog(LOG_INFO, "video: no Vulkan device (%d), the processor "
				"decodes\n", error);
			sDevice = NULL;
			sBroken = true;
			return NULL;
		}
	}

	AVBufferRef* device = av_buffer_ref(sDevice);
	if (device != NULL)
		sUsers++;
	else if (sUsers == 0)
		av_buffer_unref(&sDevice);
	return device;
}


void
HardwareVideo::PutDevice(AVBufferRef*& device)
{
	if (device == NULL)
		return;

	BAutolock locker(sLock);
	av_buffer_unref(&device);
	// The add-on can be unloaded after the last decoder, so nothing stays.
	if (--sUsers == 0)
		av_buffer_unref(&sDevice);
}


void
HardwareVideo::SetBroken()
{
	BAutolock locker(sLock);
	sBroken = true;
}
