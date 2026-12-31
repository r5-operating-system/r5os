/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "HardwareVideo.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <syslog.h>

#include <new>

#include <Application.h>
#include <Autolock.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Path.h>

#include <driver_settings.h>

#if LIBAVUTIL_VERSION_MAJOR >= 60
#	include <fcntl.h>
#	include <sys/ioctl.h>
#	include <unistd.h>

#	include <GPUDevice.h>

#	include "r5_gpu.h"
#	include "r5_gpu_node.h"

extern "C" {
	#include "hwcontext_vulkan.h"
}

using namespace BGraphicsKit;
#endif


// The program that uses the graphics card when the person's file does not say
// anything about it. For a thumbnail Vulkan would have to start each time to
// give one picture, and no other program was tried on a card
// (docs/design/VIDEO-DECODE.md, "What is left before MediaPlayer uses it by
// itself").
static const char* const kPlayer = "application/x-vnd.Haiku-MediaPlayer";

static BLocker sLock("hardware video");
static AVBufferRef* sDevice;
static int32 sUsers;
static bool sBroken;


#if LIBAVUTIL_VERSION_MAJOR >= 60


/*!	FFmpeg names a queue by its family, the kit by what it is for. */
static gpu_queue_type
queue_type(const BGPUDevice* device, uint32_t family)
{
	for (int type = B_GPU_QUEUE_GRAPHICS; type < B_GPU_QUEUE_VIDEO_DECODE;
			type++) {
		const gpu_queue* queue = device->Queue((gpu_queue_type)type);
		if (queue != NULL && queue->family == family)
			return (gpu_queue_type)type;
	}
	return B_GPU_QUEUE_VIDEO_DECODE;
}


static void
lock_queue(AVHWDeviceContext* context, uint32_t family, uint32_t)
{
	BGPUDevice* device = (BGPUDevice*)context->user_opaque;
	device->LockQueue(queue_type(device, family));
}


static void
unlock_queue(AVHWDeviceContext* context, uint32_t family, uint32_t)
{
	BGPUDevice* device = (BGPUDevice*)context->user_opaque;
	device->UnlockQueue(queue_type(device, family));
}


/*!	With the last picture. */
static void
free_device(AVHWDeviceContext* context)
{
	delete (BGPUDevice*)context->user_opaque;
}


/*!	Whether the driver of this render node takes work for a video engine now.
	Not with "gpu false", in Safe mode or after a card was given up.
*/
static bool
has_video_engine(const char* driver)
{
	char path[B_PATH_NAME_LENGTH];
	snprintf(path, sizeof(path), R5_GPU_NODE_DIR "/%s/0", driver);
	int fd = open(path, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return false;
	// The rings follow the block of the vendor, which has a size of its own.
	uint8 answer[sizeof(r5_gpu_info) + sizeof(r5_gpu_amd_info)
		+ sizeof(r5_gpu_intel_info) + sizeof(r5_gpu_engine_table)] = {};
	r5_gpu_info info = {};
	info.size = sizeof(info);
	info.version = 1;
	memcpy(answer, &info, sizeof(info));
	int error = ioctl(fd, R5_GPU_GET_INFO, answer, sizeof(answer));
	close(fd);
	if (error != 0)
		return false;

	memcpy(&info, answer, sizeof(info));
	r5_gpu_engine_table engines;
	const size_t offset = sizeof(info) + (size_t)info.vendor_block_size;
	if (offset > sizeof(answer) - sizeof(engines))
		return false;
	memcpy(&engines, answer + offset, sizeof(engines));
	if (engines.size != sizeof(engines) || engines.ring_count > R5_GPU_RING_MAX)
		return false;
	for (uint32 i = 0; i < engines.ring_count; i++) {
		if (engines.ring[i].engine == R5_GPU_ENGINE_VIDEO_DEC
			&& (engines.ring[i].flags & R5_GPU_RING_USABLE) != 0) {
			return true;
		}
	}
	return false;
}


static AVBufferRef*
make_device(bool anyDevice, status_t& _status)
{
	BGPUDevice* device = anyDevice ? new(std::nothrow) BGPUDevice
		: new(std::nothrow) BGPUDevice(B_GPU_QUEUE_VIDEO_DECODE);
	_status = device != NULL ? device->InitCheck() : B_NO_MEMORY;
	if (_status != B_OK) {
		delete device;
		return NULL;
	}
	_status = B_ERROR;
	AVBufferRef* reference = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_VULKAN);
	if (reference == NULL) {
		delete device;
		return NULL;
	}

	AVHWDeviceContext* context = (AVHWDeviceContext*)reference->data;
	context->user_opaque = device;
	context->free = &free_device;
	AVVulkanDeviceContext* vulkan = (AVVulkanDeviceContext*)context->hwctx;
	vulkan->get_proc_addr = (PFN_vkGetInstanceProcAddr)device->GetProcAddress(
		"vkGetInstanceProcAddr");
	vulkan->inst = device->Instance();
	vulkan->phys_dev = device->PhysicalDevice();
	vulkan->act_dev = device->Device();
	vulkan->device_features = *device->Features();
	int32 count;
	vulkan->enabled_inst_extensions = device->InstanceExtensions(&count);
	vulkan->nb_enabled_inst_extensions = count;
	vulkan->enabled_dev_extensions = device->Extensions(&count);
	vulkan->nb_enabled_dev_extensions = count;
	// FFmpeg would like queues that lock themselves
	// (VK_KHR_internally_synchronized_queues). Mesa's do not yet.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
	vulkan->lock_queue = &lock_queue;
	vulkan->unlock_queue = &unlock_queue;
#pragma GCC diagnostic pop

	for (int type = B_GPU_QUEUE_GRAPHICS; type <= B_GPU_QUEUE_VIDEO_DECODE;
			type++) {
		const gpu_queue* queue = device->Queue((gpu_queue_type)type);
		if (queue == NULL)
			continue;
		bool known = false;
		for (int i = 0; i < vulkan->nb_qf; i++)
			known |= vulkan->qf[i].idx == (int)queue->family;
		if (known)
			continue;
		AVVulkanDeviceQueueFamily& family = vulkan->qf[vulkan->nb_qf++];
		family.idx = queue->family;
		family.num = 1;
		family.flags = (VkQueueFlagBits)queue->flags;
	}

	if (av_hwdevice_ctx_init(reference) < 0)
		av_buffer_unref(&reference);
	else
		_status = B_OK;
	return reference;
}


static const BGPUDevice*
device_of(const AVBufferRef* reference)
{
	const AVHWDeviceContext* context
		= (const AVHWDeviceContext*)reference->data;
	return (const BGPUDevice*)context->user_opaque;
}


/*!	Whether the device was lost. The decoders that have it go on with the
	processor, and a new one gets a new device.
*/
static bool
is_lost(const AVBufferRef* reference)
{
	return device_of(reference)->InitCheck() != B_OK;
}


#else


// R5's FFmpeg 6 has no Vulkan.
static AVBufferRef*
make_device(bool, status_t& _status)
{
	_status = B_NOT_SUPPORTED;
	return NULL;
}


static bool
is_lost(const AVBufferRef*)
{
	return false;
}


#endif	// LIBAVUTIL_VERSION_MAJOR >= 60


bool
HardwareVideo::HasEngine()
{
#if LIBAVUTIL_VERSION_MAJOR >= 60
	char driver[64];
	for (int i = 0; r5_gpu_driver_at(i, driver, sizeof(driver)) == 0; i++) {
		if (has_video_engine(driver))
			return true;
	}
#endif
	return false;
}


void
HardwareVideo::GetSettings(hardware_video_settings& settings)
{
	settings.enabled = be_app != NULL
		&& strcasecmp(be_app->Signature(), kPlayer) == 0;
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

	settings.enabled = get_driver_boolean_parameter(handle, "hardware",
		settings.enabled, true);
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
HardwareVideo::GetDevice(const hardware_video_settings& settings)
{
	BAutolock locker(sLock);
	if (sBroken)
		return NULL;

	if (sDevice != NULL && is_lost(sDevice))
		av_buffer_unref(&sDevice);
	if (sDevice == NULL) {
		status_t status;
		sDevice = make_device(settings.testAnyCodec, status);
		if (sDevice == NULL) {
			syslog(LOG_INFO, "video: no Vulkan device that decodes video, the "
				"processor decodes (%s)\n", strerror(status));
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


bool
HardwareVideo::NeedsCopy(const AVBufferRef* device)
{
#if LIBAVUTIL_VERSION_MAJOR >= 60
	// The pictures of a lost device are gone, also for a copy.
	return !is_lost(device) && !device_of(device)->IsForViews();
#else
	return true;
#endif
}


void
HardwareVideo::SetBroken()
{
	BAutolock locker(sLock);
	sBroken = true;
}
