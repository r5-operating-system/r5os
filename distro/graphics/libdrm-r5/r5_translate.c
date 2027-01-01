/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Translate the AMDGPU ioctls libdrm issues into the R5 GPU interface.
 * Every R5 call uses the four-argument ioctl. Unknown AMDGPU commands
 * fail once with ENOSYS.
 *
 * Step I3a (docs/design/INTEL-GPU-PLAN.md): this file is also the common
 * part for the Intel front ends (r5_translate_i915.c, r5_translate_xe.c). A
 * file's vendor comes from GET_INFO; on an Intel file every driver-private
 * number goes to its front end, so the AMDGPU translation below never sees
 * one.
 */

#include "r5_translate.h"
#include "r5_translate_private.h"
#include "r5_gpu.h"
#include "r5_gpu_node.h"
#include "libdrm_macros.h"

#include <drm.h>
#include <amdgpu_drm.h>

#include <xf86drm.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#if !defined(_WIN32)
#include <unistd.h>
#endif

#if defined(__HAIKU__)
#include <OS.h>
#include <driver_settings.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#define R5_IOC_NR(request) ((unsigned)(request) & 0xffu)

static unsigned char sUnknownSeen[32];
/* M13 step 1: per thread. RADV and Zink call ioctls from more than one
 * thread; one global buffer mixed their details and was written while
 * another thread printed it. */
static __thread const char *sIoctlName;
static __thread unsigned long sIoctlRequest;
static __thread char sIoctlDetail[192];
/* Step I3d: set by r5_drm_quiet() for a refusal that is the answer Linux
 * gives on this hardware (a probe), printed only with gpu_trace. */
static __thread int sIoctlQuiet;


static int
r5_fail(int err)
{
	errno = err;
	return -1;
}


#if defined(R5_HOST_TEST)
int r5_host_gpu_debug;
int r5_host_gpu_trace;
static int
r5_debug_on(void)
{
	return r5_host_gpu_debug;
}
static int
r5_trace_on(void)
{
	return r5_host_gpu_trace;
}
#else
static pthread_once_t sLogKeysOnce = PTHREAD_ONCE_INIT;
static int sR5Debug = 0;
static int sR5Trace = 0;
/* The two log keys, read with Haiku's own parser (reuse audit C2,
   supersedes #5134): the settings of the driver whose render node is in
   use (r5_gpu_settings_driver(), r5_gpu_node.h: intel_extreme on Intel,
   radeon_hd on AMD and when there is no node), in the computer's
   /boot/system/settings/kernel/drivers, as the kernel driver reads them.
   A key without a value means true, as in the kernel's reader. */
static void
r5_read_log_keys_once(void)
{
	char driver[64];
	void *settings;
	int debug = 0;
	int trace = 0;
	r5_gpu_settings_driver(driver, sizeof(driver));
	settings = load_driver_settings(driver);
	if (settings == NULL) {
		/* The old place in /boot/home until R5 2027.1, read only when the
		   computer has no file for this driver (review of #5547). */
		char old[128];
		snprintf(old, sizeof(old),
			"/boot/home/config/settings/kernel/drivers/%s", driver);
		settings = load_driver_settings(old);
	}
	if (settings != NULL) {
		debug = get_driver_boolean_parameter(settings, "gpu_debug", 0, 1)
			? 1 : 0;
		trace = get_driver_boolean_parameter(settings, "gpu_trace", 0, 1)
			? 1 : 0;
		unload_driver_settings(settings);
	}
	sR5Debug = debug;
	sR5Trace = trace;
}
static void
r5_read_log_keys(void)
{
	pthread_once(&sLogKeysOnce, r5_read_log_keys_once);
}
static int
r5_debug_on(void)
{
	r5_read_log_keys();
	return sR5Debug;
}
static int
r5_trace_on(void)
{
	r5_read_log_keys();
	return sR5Trace;
}
#endif


/* The detail of an ioctl is only formatted with gpu_trace, where every
 * call is printed. A failed ioctl is printed without that detail. */
#define R5_DETAIL(...) \
	do { \
		if (r5_trace_on()) \
			snprintf(sIoctlDetail, sizeof(sIoctlDetail), __VA_ARGS__); \
	} while (0)


static int
r5_ioctl_done(int ret)
{
	/* A syncobj wait that timed out is an answer, not a failure: RADV
	 * polls with timeout 0. Printed only with gpu_trace, like a success,
	 * so a poll costs no write to stderr. */
	if (ret < 0 && (errno == ETIME || sIoctlQuiet) && !r5_trace_on())
		return ret;
	if (ret < 0) {
		fprintf(stderr, "r5 libdrm: %s linux %#lx nr %#x%s%s errno %d\n",
			sIoctlName != NULL ? sIoctlName : "ioctl", sIoctlRequest,
			(unsigned)R5_IOC_NR(sIoctlRequest),
			sIoctlDetail[0] != '\0' ? " " : "", sIoctlDetail, errno);
	} else if (r5_trace_on()) {
		fprintf(stderr, "r5 libdrm: %s linux %#lx nr %#x%s%s\n",
			sIoctlName != NULL ? sIoctlName : "ioctl", sIoctlRequest,
			(unsigned)R5_IOC_NR(sIoctlRequest),
			sIoctlDetail[0] != '\0' ? " " : "", sIoctlDetail);
	}
	return ret;
}


/* Linux returns -errno. Haiku errno values are already negative. */
static inline int
r5_neg(int err)
{
	return err < 0 ? err : -err;
}


static int
r5_call(int fd, unsigned long op, void *buf, size_t bytes)
{
#if defined(__HAIKU__)
	if (ioctl(fd, op, buf, bytes) < 0)
		return -1;
	return 0;
#elif defined(R5_HOST_TEST)
	int r5_host_ioctl(int, unsigned long, void *, size_t);
	int ret = r5_host_ioctl(fd, op, buf, bytes);
	if (ret < 0) {
#if defined(R5_HOST_NEGATIVE_ERRNO)
		/* The fake kernel returns the Haiku errno, which is already negative. */
		errno = ret;
#else
		errno = -ret;
#endif
		return -1;
	}
	return 0;
#else
	(void)fd;
	(void)op;
	(void)buf;
	(void)bytes;
	return r5_fail(ENOSYS);
#endif
}


/* For the vendor front ends (r5_translate_private.h). */
int
r5_drm_call(int fd, unsigned long op, void *buf, size_t bytes)
{
	return r5_call(fd, op, buf, bytes);
}


int
r5_drm_fail(int err)
{
	return r5_fail(err);
}


void
r5_drm_ioctl_named(const char *name)
{
	sIoctlName = name;
}


void
r5_drm_quiet(void)
{
	sIoctlQuiet = 1;
}


/* Step I3a: the vendor of each file, from GET_INFO (only its first part,
 * which every kernel answers). 0 is not asked yet. A file that does not
 * answer is remembered as R5_VENDOR_NONE and goes the AMDGPU way, as every
 * file did before. DRM_IOCTL_VERSION, the first call of every libdrm and
 * Mesa device, asks again, so a number reused for another device is seen
 * there (the same rule as the fence page below). */
#define R5_VENDOR_FDS 1024
#define R5_VENDOR_NONE 0xffffffffu
/* K14: the kernel speaks another major version of the R5 GPU interface.
 * Every call on that file fails with ENODEV, so Mesa does not use the
 * device and renders in software. */
#define R5_VENDOR_OTHER_API 0xfffffffeu
/* A card of Intel's driver xe: it has a front end of its own. PCI has no
 * vendor with this number. */
#define R5_VENDOR_INTEL_XE (R5_GPU_VENDOR_INTEL | 0x10000u)

static uint32_t sFdVendor[R5_VENDOR_FDS];


/* K14 (docs/design/GPU-SUBMIT-QUEUE.md): the sequence numbers of
 * interface 2 are scheduler numbers. A kernel of another major version
 * reads them differently, so this library does not use it. Said once. */
static int
r5_api_mismatch(const r5_gpu_info *info)
{
	static int sSaid = 0;
	if (info->api_major == R5_GPU_API_MAJOR)
		return 0;
	if (!__atomic_exchange_n(&sSaid, 1, __ATOMIC_RELAXED)) {
		fprintf(stderr, "r5 libdrm: the GPU driver speaks interface %u, "
			"this library %u; the GPU is not used\n",
			(unsigned)info->api_major, (unsigned)R5_GPU_API_MAJOR);
	}
	return 1;
}


static uint32_t
r5_vendor_ask(int fd)
{
	r5_gpu_info info;
	int saved = errno;
	memset(&info, 0, sizeof(info));
	info.size = (uint32_t)sizeof(info);
	info.version = 1;
	if (r5_call(fd, R5_GPU_GET_INFO, &info, sizeof(info)) != 0) {
		errno = saved;
		return R5_VENDOR_NONE;
	}
	if (r5_api_mismatch(&info))
		return R5_VENDOR_OTHER_API;
	if (info.vendor == R5_GPU_VENDOR_INTEL
		&& info.vendor_block_version >= R5_GPU_INTEL_XE_INFO_VERSION)
		return R5_VENDOR_INTEL_XE;
	return info.vendor != 0 ? info.vendor : R5_VENDOR_NONE;
}


static uint32_t
r5_fd_vendor(int fd)
{
	uint32_t vendor;
	if (fd < 0 || fd >= R5_VENDOR_FDS)
		return r5_vendor_ask(fd);
	vendor = __atomic_load_n(&sFdVendor[fd], __ATOMIC_ACQUIRE);
	if (vendor == 0) {
		vendor = r5_vendor_ask(fd);
		__atomic_store_n(&sFdVendor[fd], vendor, __ATOMIC_RELEASE);
	}
	return vendor;
}


/* The last sequence of each file, for the sync files below: on ring 0, and
 * on any other ring. The rings run next to each other, so one of the two
 * says nothing about the other. */
static uint64_t sFdLastSubmit[R5_VENDOR_FDS];
static uint64_t sFdLastOther[R5_VENDOR_FDS];

/* r5_device_key() of each file, asked once (review of boot i7d: every
 * sync file export, import and wait asked GET_INFO again, which sums every
 * buffer of the device under the kernel's GPU lock). 0 is not asked yet.
 * DRM_IOCTL_VERSION asks again, as for the vendor above. */
static uint64_t sFdDeviceKey[R5_VENDOR_FDS];


static void
r5_fd_vendor_forget(int fd)
{
	if (fd >= 0 && fd < R5_VENDOR_FDS) {
		__atomic_store_n(&sFdVendor[fd], 0, __ATOMIC_RELEASE);
		__atomic_store_n(&sFdLastSubmit[fd], 0, __ATOMIC_RELEASE);
		__atomic_store_n(&sFdLastOther[fd], 0, __ATOMIC_RELEASE);
		__atomic_store_n(&sFdDeviceKey[fd], 0, __ATOMIC_RELEASE);
	}
}


static void
r5_note_last(uint64_t *last, uint64_t sequence)
{
	uint64_t old = __atomic_load_n(last, __ATOMIC_RELAXED);
	while (sequence > old
		&& !__atomic_compare_exchange_n(last, &old, sequence, 0,
			__ATOMIC_RELEASE, __ATOMIC_RELAXED))
		;
}


void
r5_drm_note_submit(int fd, uint64_t sequence)
{
	if (fd >= 0 && fd < R5_VENDOR_FDS)
		r5_note_last(&sFdLastSubmit[fd], sequence);
}


/* The same for a job on a ring other than ring 0. */
static void
r5_note_submit_other(int fd, uint64_t sequence)
{
	if (fd >= 0 && fd < R5_VENDOR_FDS)
		r5_note_last(&sFdLastOther[fd], sequence);
}


static uint64_t
r5_fd_last_other(int fd)
{
	if (fd < 0 || fd >= R5_VENDOR_FDS)
		return 0;
	return __atomic_load_n(&sFdLastOther[fd], __ATOMIC_ACQUIRE);
}


static uint64_t
r5_fd_last_submit(int fd)
{
	if (fd < 0 || fd >= R5_VENDOR_FDS)
		return 0;
	return __atomic_load_n(&sFdLastSubmit[fd], __ATOMIC_ACQUIRE);
}


#if defined(__HAIKU__)
static void *
r5_area_address(int area)
{
	area_info info;
	if (get_area_info(area, &info) != B_OK)
		return NULL;
	return info.address;
}
#elif defined(R5_HOST_TEST)
void *r5_area_address(int area);
int r5_area_destroy(int area);
#endif

static int r5_fence_sequence_done(int fd, uint64_t sequence);

static void
r5_unknown(unsigned nr, const char *name)
{
	unsigned byte = nr / 8u;
	unsigned bit = 1u << (nr % 8u);
	if (byte >= sizeof(sUnknownSeen) || (sUnknownSeen[byte] & bit) != 0)
		return;
	sUnknownSeen[byte] |= bit;
	if (name != NULL)
		fprintf(stderr, "r5 libdrm: %s is not translated\n", name);
	else
		fprintf(stderr, "r5 libdrm: ioctl nr %#x is not translated\n", nr);
}


/* engines may be NULL. Its size stays 0 when the driver has no table of
 * rings, or its vendor block is not the one this library knows. */
static int
r5_info_all(int fd, r5_gpu_info *info, r5_gpu_amd_info *amd,
	r5_gpu_engine_table *engines)
{
	unsigned char bytes[sizeof(*info) + sizeof(*amd) + sizeof(*engines)];
	size_t length = sizeof(bytes);
	if (engines == NULL)
		length -= sizeof(*engines);
	memset(bytes, 0, sizeof(bytes));
	r5_gpu_info *head = (r5_gpu_info *)bytes;
	head->size = (uint32_t)sizeof(*head);
	head->version = 1;
	if (r5_call(fd, R5_GPU_GET_INFO, bytes, length) != 0)
		return -1;
	memcpy(info, bytes, sizeof(*info));
	memcpy(amd, bytes + sizeof(*info), sizeof(*amd));
	if (engines == NULL)
		return 0;
	memcpy(engines, bytes + sizeof(*info) + sizeof(*amd), sizeof(*engines));
	if (info->vendor_block_size != sizeof(*amd)
		|| engines->size != sizeof(*engines)
		|| engines->version != R5_GPU_ENGINE_INFO_VERSION
		|| engines->ring_count > R5_GPU_RING_MAX
		|| engines->format_count > R5_GPU_VIDEO_FORMAT_MAX)
		memset(engines, 0, sizeof(*engines));
	return 0;
}


static int
r5_info(int fd, r5_gpu_info *info, r5_gpu_amd_info *amd)
{
	return r5_info_all(fd, info, amd, NULL);
}


static int
r5_copy_out(void *dest, uint32_t destBytes, const void *src, uint32_t srcBytes)
{
	if (dest == NULL || destBytes == 0)
		return r5_fail(EINVAL);
	uint32_t bytes = destBytes < srcBytes ? destBytes : srcBytes;
	memcpy(dest, src, bytes);
	if (bytes < destBytes)
		memset((unsigned char *)dest + bytes, 0, destBytes - bytes);
	return 0;
}


static void
r5_version_string(char *dest, size_t *len, const char *src)
{
	size_t full = strlen(src);
	size_t room = dest == NULL ? 0 : *len;
	size_t copy = room < full ? room : full;
	if (dest != NULL && copy > 0)
		memcpy(dest, src, copy);
	*len = full;
}


static int
r5_version(void *arg, uint32_t vendor)
{
	struct drm_version *version = arg;
	const char *name = "amdgpu";
	const char *date = "20260101";
	const char *desc = "R5 AMDGPU";
	/* 3.59 is the oldest version Mesa 26 accepts (AC_AMDGPU_DRM_MINOR).
	 * Mesa then assumes VRAM is cleared, VM_ALWAYS_VALID works and the
	 * VGPR count is reported; R5 does all three. 3.65 would offer user
	 * queues, which R5 does not have. */
	version->version_major = 3;
	version->version_minor = 59;
	version->version_patchlevel = 0;
	/* Step I3a: ANV takes a file whose driver is "i915" or "xe". 1.6.0 is
	 * what Linux's i915 answers (trace of step T). */
	if (vendor == R5_GPU_VENDOR_INTEL) {
		name = R5_I915_DRIVER_NAME;
		desc = R5_I915_DRIVER_DESC;
		version->version_major = R5_I915_VERSION_MAJOR;
		version->version_minor = R5_I915_VERSION_MINOR;
	} else if (vendor == R5_VENDOR_INTEL_XE) {
		name = R5_XE_DRIVER_NAME;
		desc = R5_XE_DRIVER_DESC;
		version->version_major = R5_XE_VERSION_MAJOR;
		version->version_minor = R5_XE_VERSION_MINOR;
	}
	{
		size_t len = version->name_len;
		r5_version_string(version->name, &len, name);
		version->name_len = len;
		len = version->date_len;
		r5_version_string(version->date, &len, date);
		version->date_len = len;
		len = version->desc_len;
		r5_version_string(version->desc, &len, desc);
		version->desc_len = len;
	}
	return 0;
}


static r5_gpu_info sStaticInfo;
static r5_gpu_amd_info sStaticAmd;
static r5_gpu_engine_table sStaticEngines;
static int sStaticInfoValid = 0;
static pthread_mutex_t sStaticInfoLock = PTHREAD_MUTEX_INITIALIZER;

static int
r5_info_static(int fd, r5_gpu_info *info, r5_gpu_amd_info *amd)
{
	if (!__atomic_load_n(&sStaticInfoValid, __ATOMIC_ACQUIRE)) {
		r5_gpu_info tmpInfo;
		r5_gpu_amd_info tmpAmd;
		r5_gpu_engine_table tmpEngines;
		memset(&tmpInfo, 0, sizeof(tmpInfo));
		memset(&tmpAmd, 0, sizeof(tmpAmd));
		if (r5_info_all(fd, &tmpInfo, &tmpAmd, &tmpEngines) != 0)
			return -1;
		pthread_mutex_lock(&sStaticInfoLock);
		if (!sStaticInfoValid) {
			sStaticInfo = tmpInfo;
			sStaticAmd = tmpAmd;
			sStaticEngines = tmpEngines;
			__atomic_store_n(&sStaticInfoValid, 1, __ATOMIC_RELEASE);
		}
		pthread_mutex_unlock(&sStaticInfoLock);
	}
	*info = sStaticInfo;
	*amd = sStaticAmd;
	return 0;
}


/* Which of amdgpu's engines decodes video on this card: UVD on cards of up to
 * Vega, VCN_DEC on VCN 1 to 3, VCN_ENC on newer ones, where one engine does
 * both. RADV goes by the same version. The driver chose it, and its vendor
 * block has a ring for that one only. AMDGPU_HW_IP_NUM: none. */
static uint32_t
r5_video_engine(const r5_gpu_amd_info *amd)
{
	static const uint32_t kEngines[] = {
		AMDGPU_HW_IP_UVD, AMDGPU_HW_IP_VCN_DEC, AMDGPU_HW_IP_VCN_ENC
	};
	uint32_t i;
	for (i = 0; i < sizeof(kEngines) / sizeof(kEngines[0]); i++) {
		if (amd->hw_ip[kEngines[i]].available_rings != 0)
			return kEngines[i];
	}
	return AMDGPU_HW_IP_NUM;
}


/* The ring that CS_SUBMIT takes for an amdgpu engine, or -1 when R5 has
 * none for it. Graphics is always ring 0; Compute has no ring of its own
 * (HW_IP_INFO says so). Whether the ring is usable now is the kernel's
 * answer to the submit: a table read once can be out of date. */
static int
r5_ring_of(int fd, uint32_t ipType)
{
	r5_gpu_info info;
	r5_gpu_amd_info amd;
	uint32_t i;
	if (ipType == AMDGPU_HW_IP_GFX)
		return 0;
	if (ipType >= AMDGPU_HW_IP_NUM || r5_info_static(fd, &info, &amd) != 0
		|| ipType != r5_video_engine(&amd))
		return -1;
	for (i = 0; i < sStaticEngines.ring_count; i++) {
		if (sStaticEngines.ring[i].engine == R5_GPU_ENGINE_VIDEO_DEC)
			return (int)sStaticEngines.ring[i].ring;
	}
	return -1;
}


/* The row of the ring that decodes video, when it takes jobs now. NULL: there
 * is no such ring, or its engine is off. RADV then offers no video. */
static const r5_gpu_ring *
r5_video_ring(const r5_gpu_engine_table *engines)
{
	uint32_t i;
	for (i = 0; i < engines->ring_count; i++) {
		if (engines->ring[i].engine == R5_GPU_ENGINE_VIDEO_DEC
			&& (engines->ring[i].flags & R5_GPU_RING_USABLE) != 0)
			return &engines->ring[i];
	}
	return NULL;
}


/* VIDEO_CAPS from the driver's table of formats. Linux has the same numbers
 * per chip (soc15.c, codec_info_build()): the largest picture is the largest
 * width times the largest height. */
static void
r5_video_caps(const r5_gpu_engine_table *engines,
	struct drm_amdgpu_info_video_caps *caps)
{
	uint32_t i;
	memset(caps, 0, sizeof(*caps));
	if (r5_video_ring(engines) == NULL)
		return;
	for (i = 0; i < engines->format_count; i++) {
		const r5_gpu_video_format *format = &engines->format[i];
		struct drm_amdgpu_info_video_codec_info *codec;
		if (format->engine != R5_GPU_ENGINE_VIDEO_DEC)
			continue;
		switch (format->codec) {
			case R5_GPU_VIDEO_H264:
				codec = &caps->codec_info[
					AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_MPEG4_AVC];
				break;
			case R5_GPU_VIDEO_H265:
				codec = &caps->codec_info[
					AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_HEVC];
				break;
			case R5_GPU_VIDEO_VP9:
				codec = &caps->codec_info[
					AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_VP9];
				break;
			case R5_GPU_VIDEO_AV1:
				codec = &caps->codec_info[
					AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_AV1];
				break;
			default:
				continue;
		}
		codec->valid = 1;
		codec->max_width = format->max_width;
		codec->max_height = format->max_height;
		codec->max_pixels_per_frame = format->max_width * format->max_height;
		codec->max_level = format->max_level;
	}
}


/* The part of the video memory that the computer sees. */
static uint64_t
r5_visible_vram(const r5_gpu_info *info)
{
	return info->visible_vram_bytes != 0
		? info->visible_vram_bytes : info->vram_bytes;
}


static int
r5_amdgpu_info(int fd, struct drm_amdgpu_info *query)
{
	r5_gpu_info info;
	r5_gpu_amd_info amd;
	r5_gpu_engine_table engines;
	void *out;
	int isStatic = (query->query == AMDGPU_INFO_DEV_INFO
		|| query->query == AMDGPU_INFO_FW_VERSION
		|| query->query == AMDGPU_INFO_HW_IP_COUNT
		|| query->query == AMDGPU_INFO_HW_IP_INFO);
	memset(&info, 0, sizeof(info));
	memset(&amd, 0, sizeof(amd));
	memset(&engines, 0, sizeof(engines));
	/* Whether the video engine runs can change, so not from the cache. */
	if ((query->query == AMDGPU_INFO_HW_IP_COUNT
			|| query->query == AMDGPU_INFO_HW_IP_INFO)
		&& query->query_hw_ip.type != AMDGPU_HW_IP_GFX
		&& query->query_hw_ip.type != AMDGPU_HW_IP_COMPUTE)
		isStatic = 0;
	if (isStatic ? r5_info_static(fd, &info, &amd) != 0
			: r5_info_all(fd, &info, &amd, &engines) != 0)
		return -1;
	if (query->query == AMDGPU_INFO_SENSOR || query->query == AMDGPU_INFO_VIDEO_CAPS)
		R5_DETAIL("query %#x type %#x",
			query->query, query->sensor_info.type);
	else
		R5_DETAIL("query %#x", query->query);
	out = (void *)(uintptr_t)query->return_pointer;
	if (query->query == AMDGPU_INFO_ACCEL_WORKING) {
		uint32_t working = (info.capabilities & R5_GPU_CAP_RENDER) ? 1u : 0u;
		return r5_copy_out(out, query->return_size, &working, sizeof(working));
	}
	if (query->query == AMDGPU_INFO_DEV_INFO)
		return r5_copy_out(out, query->return_size, &amd.device, sizeof(amd.device));
	if (query->query == AMDGPU_INFO_FW_VERSION) {
		uint32_t type = query->query_fw.fw_type;
		if (type >= R5_AMDGPU_FW_COUNT)
			return r5_fail(EINVAL);
		return r5_copy_out(out, query->return_size, &amd.firmware[type],
			sizeof(amd.firmware[type]));
	}
	if (query->query == AMDGPU_INFO_HW_IP_INFO) {
		uint32_t type = query->query_hw_ip.type;
		if (type >= R5_AMDGPU_HW_IP_COUNT)
			return r5_fail(EINVAL);
		if (type == r5_video_engine(&amd)) {
			/* The driver gives the version of the engine in its vendor
			 * block, the table says whether there is a ring. */
			const r5_gpu_ring *ring = r5_video_ring(&engines);
			if (ring == NULL)
				memset(&amd.hw_ip[type], 0, sizeof(amd.hw_ip[type]));
			else {
				amd.hw_ip[type].available_rings = 1;
				amd.hw_ip[type].ib_start_alignment = ring->address_align;
				amd.hw_ip[type].ib_size_alignment = ring->size_align;
			}
		}
		return r5_copy_out(out, query->return_size, &amd.hw_ip[type],
			sizeof(amd.hw_ip[type]));
	}
	if (query->query == AMDGPU_INFO_HW_IP_COUNT) {
		uint32_t count = 0;
		if (query->query_hw_ip.type == AMDGPU_HW_IP_GFX
			|| query->query_hw_ip.type == AMDGPU_HW_IP_COMPUTE
			|| (query->query_hw_ip.type < AMDGPU_HW_IP_NUM
				&& query->query_hw_ip.type == r5_video_engine(&amd)
				&& r5_video_ring(&engines) != NULL))
			count = 1;
		return r5_copy_out(out, query->return_size, &count, sizeof(count));
	}
	if (query->query == AMDGPU_INFO_READ_MMR_REG) {
		uint32_t offset = query->read_mmr_reg.dword_offset;
		uint32_t count = query->read_mmr_reg.count;
		uint32_t values[32];
		uint32_t i;
		if (offset == 0x263eu)
			offset = 0x063eu;
		/* The driver has the list of what may be read. Mesa asks for at most 32
		 * at a time, and only on a card of before Vega for more than one. */
		if (count == 0 || count > sizeof(values) / sizeof(values[0]))
			return r5_fail(EINVAL);
		for (i = 0; i < count; i++) {
			r5_gpu_read_reg reg;
			memset(&reg, 0, sizeof(reg));
			reg.size = (uint32_t)sizeof(reg);
			reg.version = 1;
			reg.offset = offset + i;
			reg.instance = query->read_mmr_reg.instance;
			if (r5_call(fd, R5_GPU_READ_REG, &reg, sizeof(reg)) != 0)
				return -1;
			values[i] = reg.value;
		}
		return r5_copy_out(out, query->return_size, values,
			count * (uint32_t)sizeof(values[0]));
	}
	if (query->query == AMDGPU_INFO_VRAM_GTT) {
		struct drm_amdgpu_info_vram_gtt heap;
		memset(&heap, 0, sizeof(heap));
		heap.vram_size = info.vram_bytes;
		heap.vram_cpu_accessible_size = r5_visible_vram(&info);
		heap.gtt_size = info.gtt_bytes;
		return r5_copy_out(out, query->return_size, &heap, sizeof(heap));
	}
	if (query->query == AMDGPU_INFO_VRAM_USAGE)
		return r5_copy_out(out, query->return_size, &info.vram_usage,
			sizeof(info.vram_usage));
	if (query->query == AMDGPU_INFO_VIS_VRAM_USAGE)
		return r5_copy_out(out, query->return_size, &info.visible_vram_usage,
			sizeof(info.visible_vram_usage));
	if (query->query == AMDGPU_INFO_GTT_USAGE)
		return r5_copy_out(out, query->return_size, &info.gtt_usage,
			sizeof(info.gtt_usage));
	if (query->query == AMDGPU_INFO_MAX_IBS) {
		uint32_t maxibs[AMDGPU_HW_IP_NUM];
		memset(maxibs, 0, sizeof(maxibs));
		maxibs[AMDGPU_HW_IP_GFX] = 8;
		uint32_t video = r5_video_engine(&amd);
		if (video < AMDGPU_HW_IP_NUM && r5_video_ring(&engines) != NULL)
			maxibs[video] = 8;
		return r5_copy_out(out, query->return_size, maxibs, sizeof(maxibs));
	}
	if (query->query == AMDGPU_INFO_VIDEO_CAPS) {
		/* Linux returns zeros for a codec that the chip does not have.
		 * R5 has no encoder, so that table is all zeros. */
		uint32_t type = query->video_cap.type;
		struct drm_amdgpu_info_video_caps caps;
		if (type != AMDGPU_INFO_VIDEO_CAPS_DECODE
			&& type != AMDGPU_INFO_VIDEO_CAPS_ENCODE)
			return r5_fail(EINVAL);
		if (type == AMDGPU_INFO_VIDEO_CAPS_DECODE)
			r5_video_caps(&engines, &caps);
		else
			memset(&caps, 0, sizeof(caps));
		return r5_copy_out(out, query->return_size, &caps, sizeof(caps));
	}
	if (query->query == AMDGPU_INFO_MEMORY) {
		struct drm_amdgpu_memory_info memory;
		uint64_t vram = info.vram_bytes;
		uint64_t gtt = info.gtt_bytes;
		uint64_t cap = 64ull * 1024ull * 1024ull;
		memset(&memory, 0, sizeof(memory));
		memory.vram.total_heap_size = vram;
		memory.vram.usable_heap_size = vram;
		memory.vram.max_allocation = vram < cap ? vram : cap;
		memory.cpu_accessible_vram = memory.vram;
		vram = r5_visible_vram(&info);
		memory.cpu_accessible_vram.total_heap_size = vram;
		memory.cpu_accessible_vram.usable_heap_size = vram;
		memory.cpu_accessible_vram.max_allocation = vram < cap ? vram : cap;
		memory.gtt.total_heap_size = gtt;
		memory.gtt.usable_heap_size = gtt;
		memory.gtt.max_allocation = gtt < cap ? gtt : cap;
		return r5_copy_out(out, query->return_size, &memory, sizeof(memory));
	}
	return r5_fail(ENOSYS);
}


static uint32_t
r5_domain(uint64_t domains)
{
	/* GDS and GWS are no memory R5 has: refused (r5_gem_create()), not
	 * silently GTT. RADV does not use them. It asks for OA on GFX 11, to write
	 * down what a shader makes; only the driver with AMD's own core has it. */
	if (domains == AMDGPU_GEM_DOMAIN_OA)
		return R5_GPU_DOMAIN_OA;
	if ((domains & AMDGPU_GEM_DOMAIN_VRAM) != 0)
		return R5_GPU_DOMAIN_VRAM;
	return R5_GPU_DOMAIN_GTT;
}


static int
r5_gem_create(int fd, union drm_amdgpu_gem_create *gem)
{
	R5_DETAIL(
		"domains %#llx flags %#llx size %llu align %llu",
		(unsigned long long)gem->in.domains,
		(unsigned long long)gem->in.domain_flags,
		(unsigned long long)gem->in.bo_size,
		(unsigned long long)gem->in.alignment);
	r5_gpu_bo bo;
	memset(&bo, 0, sizeof(bo));
	bo.size = (uint32_t)sizeof(bo);
	bo.version = 1;
	if ((gem->in.domains & (AMDGPU_GEM_DOMAIN_GDS | AMDGPU_GEM_DOMAIN_GWS)) != 0
		|| ((gem->in.domains & AMDGPU_GEM_DOMAIN_OA) != 0
			&& (gem->in.domains != AMDGPU_GEM_DOMAIN_OA
				|| gem->in.bo_size > 16)))
		return r5_fail(EINVAL);
	bo.domain = r5_domain(gem->in.domains);
	bo.bytes = gem->in.bo_size;
	if (bo.domain == R5_GPU_DOMAIN_OA)
		bo.bytes *= 4096;
	if ((gem->in.domain_flags & AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED) != 0)
		bo.flags |= R5_GPU_BO_CPU_ACCESS;
	if ((gem->in.domain_flags & AMDGPU_GEM_CREATE_CPU_GTT_USWC) != 0)
		bo.flags |= R5_GPU_BO_WC;
	if (r5_call(fd, R5_GPU_BO_CREATE, &bo, sizeof(bo)) != 0) {
		/* A buffer that asks for VRAM and no longer fits is made in GTT,
		 * as Linux does (v6.18 amdgpu_gem.c, amdgpu_gem_create_ioctl(),
		 * lines 486-497: initial_domain |= AMDGPU_GEM_DOMAIN_GTT, retry;
		 * amdgpu_object.c, amdgpu_bo_create(): a user buffer that allows
		 * only VRAM may also live in GTT, unless it is DISCARDABLE; a
		 * request that names GTT itself may always live there, and RADV
		 * names it with every VRAM request, radv_amdgpu_bo.c).
		 * RADV relies on it: on an APU it reports 2/3 of VRAM plus GTT as
		 * its VRAM heap (radv_physical_device_init_mem_types()), more
		 * than the kernel's VRAM pool. 5625U, 16 Nov 2026: app_server's
		 * Skia stopped on "refuse BO_CREATE vram". Only a refusal for
		 * lack of memory falls back; a bad size or domain stays an
		 * error. */
		int err = errno;
		if (err != ENOMEM || bo.domain != R5_GPU_DOMAIN_VRAM
			|| ((gem->in.domain_flags & AMDGPU_GEM_CREATE_DISCARDABLE) != 0
				&& (gem->in.domains & AMDGPU_GEM_DOMAIN_GTT) == 0))
			return r5_fail(err);
		bo.domain = R5_GPU_DOMAIN_GTT;
		bo.handle = 0;
		if (r5_call(fd, R5_GPU_BO_CREATE, &bo, sizeof(bo)) != 0)
			return -1;
		if (r5_debug_on()) {
			fprintf(stderr, "kernel bo vram full, %llu bytes in gtt\n",
				(unsigned long long)bo.bytes);
		}
	}
	if (r5_trace_on()) {
		fprintf(stderr, "kernel bo domain %u flags %08x bytes %llu\n",
			bo.domain, bo.flags, (unsigned long long)bo.bytes);
	}
	gem->out.handle = bo.handle;
	return 0;
}


/* M11 step 3b (docs/APP-SERVER-COMPOSITOR.md, "The R5 DRM library and
 * the fifth libdrm patch", and "Decided in step 3b"). Haiku has no
 * dma-buf. A shared buffer travels as an export number; inside this
 * process a local fd stands for it, so RADV and libdrm see their usual
 * PRIME calls.
 *
 * - A local fd (a stand-in) is the read end of a pipe of its own: a
 *   number the caller can close, dup() or poll(). The table below says
 *   what it stands for, and finds the row by the pipe's (st_dev, st_ino),
 *   never by the fd number (#5642): a dup() finds the same row, and a
 *   number that was closed and came back for another file finds none.
 *   The library keeps the write end; once no read end is open anywhere,
 *   the write end reports POLLERR and the row is freed.
 * - An import is remembered by an id of its own, not by the fd number:
 *   RADV closes the fd after a successful import. The id names the
 *   device fd that imported and the new handle; GEM_CLOSE of that
 *   handle ends it, and r5_drm_mark_get() on it fails after that. */
#define R5_SHARE_FDS 64
#define R5_SHARE_IMPORTS 128

enum {
	R5_FD_FREE = 0,
	R5_FD_EXPORT = 1,		/* from PRIME_HANDLE_TO_FD */
	R5_FD_IMPORT = 2,		/* from r5_drm_token_to_fd, not imported yet */
	R5_FD_IMPORTED = 3,		/* PRIME_FD_TO_HANDLE done; bytes for libdrm */
	R5_FD_SYNC_FILE = 4,	/* a sync file (steps I3a and I3d) */
	R5_FD_SYNCOBJ = 5		/* an opaque syncobj fd (step I3d) */
};

typedef struct {
	int			state;
	/* The stand-in's pipe, which names the row (r5_share_fd_find()), and
	 * the library's write end of it. */
	dev_t		dev;
	ino_t		ino;
	int			writer;
	uint8_t		token[R5_GPU_SHARE_TOKEN_BYTES];
	int32_t		client_team;
	uint64_t	bytes;
	uint32_t	id;
	/* R5_FD_EXPORT: RADV's device fd and handle, for the export id.
	 * R5_FD_IMPORTED: the device fd and handle of the import. */
	int			device_fd;
	uint32_t	handle;
	/* R5_FD_SYNC_FILE: done when the ring of device_fd's device has
	 * retired sequence (0: done). R5_FD_SYNCOBJ: device_fd and handle
	 * (0 once destroyed). device_key: r5_device_key() of device_fd then. */
	uint64_t	sequence;
	uint64_t	device_key;
} r5_share_fd;

/* The program's side: one id per exported (device fd, handle), for
 * r5_drm_mark_set. A second export of the same handle keeps the id. */
typedef struct {
	uint32_t	id;		/* 0 is a free row */
	int			device_fd;
	uint32_t	handle;
} r5_share_export_id;

typedef struct {
	uint32_t	id;		/* 0 is a free row */
	int			device_fd;
	uint32_t	handle;
	uint32_t	domain;
	uint32_t	bo_flags;
	uint64_t	bytes;
} r5_share_import;

static pthread_mutex_t sShareLock = PTHREAD_MUTEX_INITIALIZER;
static r5_share_fd sShareFds[R5_SHARE_FDS];
static r5_share_import sShareImports[R5_SHARE_IMPORTS];
static r5_share_export_id sShareExports[R5_SHARE_IMPORTS];
/* GPU performance round 1, D6: set (never cleared) once this process
 * exported or imported a buffer. Until then a GEM_CLOSE has no row to
 * clear, needs no lock and no scan. */
static int sShareUsed;
static uint32_t sShareNextId = 1;


/* Ids of imports and exports come from one counter, so one id never
 * names both. */
static uint32_t
r5_share_next_id(void)
{
	uint32_t id = sShareNextId++;
	if (sShareNextId == 0)
		sShareNextId = 1;
	return id;
}


/* A new stand-in, before it has a row. */
typedef struct {
	int			fd;			/* the read end, for the caller */
	int			writer;		/* the write end, kept by the library */
	dev_t		dev;
	ino_t		ino;
} r5_stand_in;


/* 1 while the row's writer number is still the write end of its pipe. A
 * program that closed that number with plain close() may have it back for
 * a file of its own. Called with sShareLock held. */
static int
r5_share_writer_ours(const r5_share_fd *row)
{
	struct stat st;
	return fstat(row->writer, &st) == 0 && S_ISFIFO(st.st_mode)
		&& st.st_dev == row->dev && st.st_ino == row->ino;
}


/* Frees a row and closes the library's write end, so the pipe goes with
 * the caller's last read end. Called with sShareLock held. */
static void
r5_share_row_free(r5_share_fd *row)
{
	if (row->state != R5_FD_FREE && r5_share_writer_ours(row))
		close(row->writer);
	memset(row, 0, sizeof(*row));
}


/* Frees every row whose stand-in is closed everywhere (in this team and
 * in any child that inherited it): with no reader left, the write end
 * reports POLLERR (Haiku fifo.cpp Inode::Select and SelectEvents,
 * B_SELECT_ERROR when fReaderCount is 0; Linux pipe_poll()). One poll() for
 * the whole table. Called with sShareLock held. */
static void
r5_share_sweep(void)
{
	struct pollfd fds[R5_SHARE_FDS];
	int rows[R5_SHARE_FDS];
	int count = 0;
	int i;
	for (i = 0; i < R5_SHARE_FDS; i++) {
		if (sShareFds[i].state == R5_FD_FREE)
			continue;
		fds[count].fd = sShareFds[i].writer;
		fds[count].events = POLLOUT;
		fds[count].revents = 0;
		rows[count++] = i;
	}
	if (count == 0 || poll(fds, (nfds_t)count, 0) <= 0)
		return;
	for (i = 0; i < count; i++) {
		if ((fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
			r5_share_row_free(&sShareFds[rows[i]]);
	}
}


/* The row of stand-in fd, by its pipe: a dup() of it finds the same row; a
 * closed stand-in whose number came back for another file, /dev/null or a
 * pipe of the program's own, finds none. Called with sShareLock held. */
static r5_share_fd *
r5_share_fd_find(int fd)
{
	struct stat st;
	int i;
	if (fd < 0 || fstat(fd, &st) != 0 || !S_ISFIFO(st.st_mode))
		return NULL;
	/* The library's own write end stands for nothing. */
	if ((fcntl(fd, F_GETFL) & O_ACCMODE) != O_RDONLY)
		return NULL;
	for (i = 0; i < R5_SHARE_FDS; i++) {
		if (sShareFds[i].state != R5_FD_FREE && sShareFds[i].dev == st.st_dev
			&& sShareFds[i].ino == st.st_ino)
			return &sShareFds[i];
	}
	return NULL;
}


/* A row for a new stand-in. Rows whose stand-ins are closed are freed
 * first. Called with sShareLock held. */
static r5_share_fd *
r5_share_fd_new(const r5_stand_in *in)
{
	r5_share_fd *row = NULL;
	int i;
	r5_share_sweep();
	for (i = 0; i < R5_SHARE_FDS && row == NULL; i++) {
		if (sShareFds[i].state == R5_FD_FREE)
			row = &sShareFds[i];
	}
	/* Full: a row whose write end the program closed never reports its
	 * last reader, so it is lost. */
	for (i = 0; i < R5_SHARE_FDS && row == NULL; i++) {
		if (!r5_share_writer_ours(&sShareFds[i]))
			row = &sShareFds[i];
	}
	if (row == NULL)
		return NULL;
	memset(row, 0, sizeof(*row));
	row->dev = in->dev;
	row->ino = in->ino;
	row->writer = in->writer;
	return row;
}


/* A new stand-in: the read end of a pipe of its own for the caller, the
 * write end for the library, always close-on-exec. On Haiku every pipe is
 * a new rootfs node and node ids are never used again (rootfs.cpp,
 * next_vnode_id++), so (st_dev, st_ino) names the row for its whole life.
 * One byte in the pipe, so poll() on the stand-in says ready at once, as it
 * did on /dev/null. Costs per live row: two fds, and one FIFO buffer of
 * VFS_FIFO_BUFFER_CAPACITY (64 KB) in the kernel. A closed stand-in keeps
 * its write end (one fd and the buffer) until the next sweep: a new
 * stand-in, an export token, an import size, a GEM_CLOSE in a program that
 * shared a buffer, or a dropped sync file. */
static int
r5_share_local_fd(uint32_t flags, r5_stand_in *in)
{
	static const char kByte = 0;
	struct stat st;
	int ends[2];
	if (pipe2(ends, O_CLOEXEC) != 0) {
		if (errno != EMFILE && errno != ENFILE)
			return -1;
		/* Rows whose stand-ins are closed still hold their write ends. */
		pthread_mutex_lock(&sShareLock);
		r5_share_sweep();
		pthread_mutex_unlock(&sShareLock);
		if (pipe2(ends, O_CLOEXEC) != 0)
			return -1;
	}
	if (((flags & DRM_CLOEXEC) == 0 && fcntl(ends[0], F_SETFD, 0) != 0)
		|| write(ends[1], &kByte, 1) != 1 || fstat(ends[0], &st) != 0) {
		int err = errno;
		close(ends[0]);
		close(ends[1]);
		errno = err;
		return -1;
	}
	in->fd = ends[0];
	in->writer = ends[1];
	in->dev = st.st_dev;
	in->ino = st.st_ino;
	return 0;
}


/* A stand-in that got no row. */
static void
r5_share_local_close(const r5_stand_in *in)
{
	close(in->fd);
	close(in->writer);
}


static r5_share_import *
r5_share_import_find(uint32_t id)
{
	int i;
	if (id == 0)
		return NULL;
	for (i = 0; i < R5_SHARE_IMPORTS; i++) {
		if (sShareImports[i].id == id)
			return &sShareImports[i];
	}
	return NULL;
}


static r5_share_import *
r5_share_import_of(int fd, uint32_t handle)
{
	int i;
	for (i = 0; i < R5_SHARE_IMPORTS; i++) {
		if (sShareImports[i].id != 0 && sShareImports[i].device_fd == fd
			&& sShareImports[i].handle == handle)
			return &sShareImports[i];
	}
	return NULL;
}


/* DRM_IOCTL_PRIME_HANDLE_TO_FD: BO_EXPORT to the compositor. */
static int
r5_prime_export(int fd, struct drm_prime_handle *prime)
{
	r5_gpu_bo_export call;
	r5_share_fd *row;
	r5_stand_in in;
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	call.handle = prime->handle;
	call.target = R5_GPU_SHARE_COMPOSITOR;
	R5_DETAIL("export handle %u",
		prime->handle);
	if (r5_call(fd, R5_GPU_BO_EXPORT, &call, sizeof(call)) != 0)
		return -1;
	if (r5_share_local_fd(prime->flags, &in) != 0)
		return -1;
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_new(&in);
	if (row != NULL) {
		__atomic_store_n(&sShareUsed, 1, __ATOMIC_RELEASE);
		row->state = R5_FD_EXPORT;
		memcpy(row->token, call.token, sizeof(row->token));
		row->bytes = call.bytes;
		row->device_fd = fd;
		row->handle = prime->handle;
	}
	pthread_mutex_unlock(&sShareLock);
	if (row == NULL) {
		/* The number expires in the kernel after five seconds. */
		r5_share_local_close(&in);
		return r5_fail(ENOMEM);
	}
	prime->fd = in.fd;
	return 0;
}


/* DRM_IOCTL_PRIME_FD_TO_HANDLE: BO_IMPORT of the number that
 * r5_drm_token_to_fd put behind this fd, on the device fd of the call. */
static int
r5_prime_import(int fd, struct drm_prime_handle *prime)
{
	r5_gpu_bo_import call;
	r5_share_fd *row;
	r5_share_import *import = NULL;
	int i;
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_find(prime->fd);
	if (row == NULL || row->state != R5_FD_IMPORT) {
		pthread_mutex_unlock(&sShareLock);
		R5_DETAIL("import fd %d unknown",
			prime->fd);
		return r5_fail(EINVAL);
	}
	memcpy(call.token, row->token, sizeof(call.token));
	call.client_team = row->client_team;
	pthread_mutex_unlock(&sShareLock);
	R5_DETAIL("import fd %d", prime->fd);
	if (r5_call(fd, R5_GPU_BO_IMPORT, &call, sizeof(call)) != 0)
		return -1;
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_find(prime->fd);
	for (i = 0; i < R5_SHARE_IMPORTS && import == NULL; i++) {
		if (sShareImports[i].id == 0)
			import = &sShareImports[i];
	}
	if (row == NULL || row->state != R5_FD_IMPORT || import == NULL) {
		r5_gpu_bo bo;
		pthread_mutex_unlock(&sShareLock);
		memset(&bo, 0, sizeof(bo));
		bo.size = (uint32_t)sizeof(bo);
		bo.version = 1;
		bo.handle = call.handle;
		r5_call(fd, R5_GPU_BO_FREE, &bo, sizeof(bo));
		return r5_fail(ENOMEM);
	}
	__atomic_store_n(&sShareUsed, 1, __ATOMIC_RELEASE);
	import->id = row->id;
	import->device_fd = fd;
	import->handle = call.handle;
	import->domain = call.domain;
	import->bo_flags = call.bo_flags;
	import->bytes = call.bytes;
	row->state = R5_FD_IMPORTED;
	row->bytes = call.bytes;
	row->device_fd = fd;
	row->handle = call.handle;
	pthread_mutex_unlock(&sShareLock);
	prime->handle = call.handle;
	return 0;
}


int
r5_drm_import_handle_bytes(int fd, uint32_t handle, uint64_t *bytes)
{
	r5_share_import *import;
	int ret = -1;
	pthread_mutex_lock(&sShareLock);
	import = r5_share_import_of(fd, handle);
	if (import != NULL) {
		*bytes = import->bytes;
		ret = 0;
	}
	pthread_mutex_unlock(&sShareLock);
	return ret;
}


drm_public int
r5_drm_fd_to_token(int fd, uint8_t token[R5_GPU_SHARE_TOKEN_BYTES],
	uint32_t *id)
{
	r5_share_fd *row;
	r5_share_export_id *export = NULL;
	r5_share_export_id *free_row = NULL;
	int ret = r5_neg(EINVAL);
	int i;
	if (token == NULL || id == NULL)
		return ret;
	pthread_mutex_lock(&sShareLock);
	r5_share_sweep();
	row = r5_share_fd_find(fd);
	if (row != NULL && row->state == R5_FD_EXPORT) {
		for (i = 0; i < R5_SHARE_IMPORTS && export == NULL; i++) {
			r5_share_export_id *scan = &sShareExports[i];
			if (scan->id != 0 && scan->device_fd == row->device_fd
				&& scan->handle == row->handle)
				export = scan;
			else if (scan->id == 0 && free_row == NULL)
				free_row = scan;
		}
		if (export == NULL && free_row != NULL) {
			export = free_row;
			export->id = r5_share_next_id();
			export->device_fd = row->device_fd;
			export->handle = row->handle;
		}
		if (export != NULL) {
			/* One use, like the number: the row is free again. */
			memcpy(token, row->token, R5_GPU_SHARE_TOKEN_BYTES);
			*id = export->id;
			r5_share_row_free(row);
			ret = 0;
		} else
			ret = r5_neg(ENOMEM);
	}
	pthread_mutex_unlock(&sShareLock);
	return ret;
}


drm_public int
r5_drm_mark_set(uint32_t id)
{
	r5_gpu_bo_mark call;
	int device = -1;
	int i;
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	call.op = R5_GPU_MARK_SET;
	pthread_mutex_lock(&sShareLock);
	for (i = 0; i < R5_SHARE_IMPORTS && id != 0; i++) {
		if (sShareExports[i].id == id) {
			device = sShareExports[i].device_fd;
			call.handle = sShareExports[i].handle;
			break;
		}
	}
	pthread_mutex_unlock(&sShareLock);
	if (device < 0)
		return r5_neg(ENOENT);
	if (r5_call(device, R5_GPU_BO_PRESENT_MARK, &call, sizeof(call)) != 0)
		return r5_neg(errno);
	return 0;
}


drm_public int
r5_drm_token_to_fd(int device_fd, const uint8_t token[R5_GPU_SHARE_TOKEN_BYTES],
	int32_t client_team, int *fd, uint32_t *id)
{
	r5_share_fd *row;
	r5_stand_in in;
	(void)device_fd;
	if (token == NULL || fd == NULL || id == NULL)
		return r5_neg(EINVAL);
	if (r5_share_local_fd(DRM_CLOEXEC, &in) != 0)
		return r5_neg(errno);
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_new(&in);
	if (row != NULL) {
		row->state = R5_FD_IMPORT;
		memcpy(row->token, token, sizeof(row->token));
		row->client_team = client_team;
		row->id = r5_share_next_id();
		*id = row->id;
	}
	pthread_mutex_unlock(&sShareLock);
	if (row == NULL) {
		r5_share_local_close(&in);
		return r5_neg(ENOMEM);
	}
	*fd = in.fd;
	return 0;
}


drm_public int64_t
r5_drm_import_bytes(int fd)
{
	r5_share_fd *row;
	int64_t bytes = -1;
	pthread_mutex_lock(&sShareLock);
	r5_share_sweep();
	row = r5_share_fd_find(fd);
	if (row != NULL && row->state == R5_FD_IMPORTED) {
		/* libdrm asks once, right after PRIME_FD_TO_HANDLE. The id
		 * lives on in the import table. */
		bytes = (int64_t)row->bytes;
		r5_share_row_free(row);
	}
	pthread_mutex_unlock(&sShareLock);
	return bytes;
}


drm_public int
r5_drm_mark_get(uint32_t id, uint64_t *sequence)
{
	r5_gpu_bo_mark call;
	r5_share_import *import;
	int device = -1;
	if (sequence == NULL)
		return r5_neg(EINVAL);
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	call.op = R5_GPU_MARK_GET;
	pthread_mutex_lock(&sShareLock);
	import = r5_share_import_find(id);
	if (import != NULL) {
		device = import->device_fd;
		call.handle = import->handle;
	}
	pthread_mutex_unlock(&sShareLock);
	if (device < 0)
		return r5_neg(ENOENT);
	if (r5_call(device, R5_GPU_BO_PRESENT_MARK, &call, sizeof(call)) != 0)
		return r5_neg(errno);
	*sequence = call.sequence;
	return 0;
}


/* app_server: the real size of an import, from BO_IMPORT, to check the
 * width, height and pitch of the program's message against. */
drm_public int
r5_drm_import_size(uint32_t id, uint64_t *bytes)
{
	r5_share_import *import;
	int ret = r5_neg(ENOENT);
	if (bytes == NULL)
		return r5_neg(EINVAL);
	pthread_mutex_lock(&sShareLock);
	import = r5_share_import_find(id);
	if (import != NULL) {
		*bytes = import->bytes;
		ret = 0;
	}
	pthread_mutex_unlock(&sShareLock);
	return ret;
}


/* AMDGPU_GEM_OP_GET_GEM_CREATE_INFO for an imported buffer: the size,
 * domain and flags that BO_IMPORT returned. */
static int
r5_gem_op(int fd, struct drm_amdgpu_gem_op *op)
{
	struct drm_amdgpu_gem_create_in *info;
	r5_share_import *import;
	if (op->op != AMDGPU_GEM_OP_GET_GEM_CREATE_INFO || op->value == 0)
		return r5_fail(EINVAL);
	info = (struct drm_amdgpu_gem_create_in *)(uintptr_t)op->value;
	pthread_mutex_lock(&sShareLock);
	import = r5_share_import_of(fd, op->handle);
	if (import != NULL) {
		memset(info, 0, sizeof(*info));
		info->bo_size = import->bytes;
		info->alignment = 4096;
		info->domains = import->domain == R5_GPU_DOMAIN_VRAM
			? AMDGPU_GEM_DOMAIN_VRAM : AMDGPU_GEM_DOMAIN_GTT;
		if ((import->bo_flags & R5_GPU_BO_WC) != 0)
			info->domain_flags |= AMDGPU_GEM_CREATE_CPU_GTT_USWC;
	}
	pthread_mutex_unlock(&sShareLock);
	if (import == NULL)
		return r5_fail(EINVAL);
	return 0;
}


/* Shared images are linear: no tiling, no metadata of the driver. A set
 * is not kept (RADV sends it only for GFX12 and ignores the result). */
static int
r5_gem_metadata(int fd, struct drm_amdgpu_gem_metadata *meta)
{
	(void)fd;
	if (meta->op == AMDGPU_GEM_METADATA_OP_GET_METADATA) {
		memset(&meta->data, 0, sizeof(meta->data));
		return 0;
	}
	if (meta->op == AMDGPU_GEM_METADATA_OP_SET_METADATA)
		return 0;
	return r5_fail(EINVAL);
}


static int
r5_gem_close(int fd, struct drm_gem_close *close)
{
	r5_gpu_bo bo;
	r5_share_import *import;
	memset(&bo, 0, sizeof(bo));
	bo.size = (uint32_t)sizeof(bo);
	bo.version = 1;
	bo.handle = close->handle;
	/* D6: no buffer of this process was ever shared. A share that starts
	 * on another thread meanwhile makes its own row after this free, so
	 * nothing here can wipe it. */
	if (!__atomic_load_n(&sShareUsed, __ATOMIC_ACQUIRE))
		return r5_call(fd, R5_GPU_BO_FREE, &bo, sizeof(bo)) != 0 ? -1 : 0;
	/* The id of an imported or exported handle ends with it.
	 * Boot i7c: BO_FREE and the clear under one lock. The kernel hands the
	 * freed number out again at once; an import on another thread that got
	 * it between the two had its new record wiped here. */
	pthread_mutex_lock(&sShareLock);
	if (r5_call(fd, R5_GPU_BO_FREE, &bo, sizeof(bo)) != 0) {
		pthread_mutex_unlock(&sShareLock);
		return -1;
	}
	import = r5_share_import_of(fd, close->handle);
	if (import != NULL)
		memset(import, 0, sizeof(*import));
	{
		int i;
		for (i = 0; i < R5_SHARE_IMPORTS; i++) {
			if (sShareExports[i].id != 0 && sShareExports[i].device_fd == fd
				&& sShareExports[i].handle == close->handle)
				memset(&sShareExports[i], 0, sizeof(sShareExports[i]));
		}
		for (i = 0; i < R5_SHARE_FDS; i++) {
			if (sShareFds[i].state == R5_FD_EXPORT
				&& sShareFds[i].device_fd == fd
				&& sShareFds[i].handle == close->handle)
				r5_share_row_free(&sShareFds[i]);
		}
	}
	r5_share_sweep();
	pthread_mutex_unlock(&sShareLock);
	return 0;
}


static int
r5_ctx(int fd, union drm_amdgpu_ctx *ctx)
{
	r5_gpu_ctx call;
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	if (ctx->in.op == AMDGPU_CTX_OP_ALLOC_CTX) {
		if (r5_call(fd, R5_GPU_CTX_CREATE, &call, sizeof(call)) != 0)
			return -1;
		ctx->out.alloc.ctx_id = call.context;
		return 0;
	}
	if (ctx->in.op == AMDGPU_CTX_OP_FREE_CTX) {
		call.context = ctx->in.ctx_id;
		if (r5_call(fd, R5_GPU_CTX_DESTROY, &call, sizeof(call)) != 0)
			return -1;
		return 0;
	}
	if (ctx->in.op == AMDGPU_CTX_OP_QUERY_STATE2) {
		r5_gpu_info info;
		r5_gpu_amd_info amd;
		if (ctx->in.ctx_id == 0)
			return r5_fail(EINVAL);
		/* GPU performance round 1, D4: a fence block that reads (not
		 * GONE) means this file is not lost, so there is nothing to
		 * report and no ioctl; Intel's reset stats do the same. Linux
		 * reads only the context's own counter here. */
		if (r5_drm_fence_gone(fd) == 0) {
			ctx->out.state.flags = 0;
			ctx->out.state.hangs = 0;
			ctx->out.state.reset_status = AMDGPU_CTX_NO_RESET;
			return 0;
		}
		if (r5_info(fd, &info, &amd) != 0)
			return -1;
		ctx->out.state.flags = 0;
		ctx->out.state.hangs = 0;
		ctx->out.state.reset_status = AMDGPU_CTX_NO_RESET;
		/* Linux reports RESET and GUILTY after a reset. There is
		 * no reset here. The lost bit is that report, so Mesa
		 * returns VK_ERROR_DEVICE_LOST. */
		if ((info.capabilities & R5_GPU_CAP_LOST) != 0) {
			ctx->out.state.flags = AMDGPU_CTX_QUERY2_FLAGS_RESET;
			ctx->out.state.hangs = 1;
			ctx->out.state.reset_status = AMDGPU_CTX_INNOCENT_RESET;
			if (r5_gpu_query_guilty(info.capabilities)) {
				ctx->out.state.flags |= AMDGPU_CTX_QUERY2_FLAGS_GUILTY;
				ctx->out.state.reset_status = AMDGPU_CTX_GUILTY_RESET;
			}
		}
		return 0;
	}
	/* Mesa 26 sets a stable power state before SQTT capture and the
	 * performance query. R5 has no call for that, so the request is
	 * accepted, nothing changes, and the reported state is "none". */
	if (ctx->in.op == AMDGPU_CTX_OP_SET_STABLE_PSTATE
		|| ctx->in.op == AMDGPU_CTX_OP_GET_STABLE_PSTATE) {
		if (ctx->in.ctx_id == 0)
			return r5_fail(EINVAL);
		ctx->out.pstate.flags = AMDGPU_CTX_STABLE_PSTATE_NONE;
		return 0;
	}
	return r5_fail(ENOSYS);
}


static uint32_t
r5_va_flags(uint32_t flags)
{
	uint32_t out = 0;
	if ((flags & AMDGPU_VM_PAGE_READABLE) != 0)
		out |= R5_GPU_VA_READ;
	if ((flags & AMDGPU_VM_PAGE_WRITEABLE) != 0)
		out |= R5_GPU_VA_WRITE;
	if ((flags & AMDGPU_VM_PAGE_EXECUTABLE) != 0)
		out |= R5_GPU_VA_EXEC;
	if ((flags & AMDGPU_VM_PAGE_PRT) != 0)
		out |= R5_GPU_VA_PRT;
	if ((flags & AMDGPU_VM_MTYPE_MASK) == AMDGPU_VM_MTYPE_UC)
		out |= R5_GPU_VA_UNCACHED;
	if ((out & (R5_GPU_VA_READ | R5_GPU_VA_WRITE | R5_GPU_VA_EXEC)) == 0
		&& (out & R5_GPU_VA_PRT) == 0)
		out = R5_GPU_VA_READ | R5_GPU_VA_WRITE;
	return out;
}


/* Input fences of one GEM_VA call, like the 8 waits of one submit. */
#define R5_VA_INPUT_FENCES 8
/* The longest GEM_VA waits for its input syncobjs: five seconds, the same
 * as a submit dependency. Linux never blocks in this ioctl, so a fence
 * that never signals must not hang the caller; the call returns ETIME. */
#define R5_VA_INPUT_WAIT_NS 5000000000ll

static int r5_sync_one(int fd, unsigned long op, uint32_t handle, uint64_t point,
	uint32_t flags, uint64_t timeout_us);
static int r5_sync_wait(int fd, uint32_t *handles, uint64_t *points, uint32_t count,
	uint32_t drmFlags, int binary, int64_t timeout_nsec, uint32_t *first);


static int
r5_gem_va(int fd, struct drm_amdgpu_gem_va *va)
{
	r5_gpu_va call;
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	/* drm_amdgpu_gem_va has no context field. */
	call.context = 1;
	call.handle = va->handle;
	call.gpu_va = va->va_address;
	call.bo_offset = va->offset_in_bo;
	call.map_bytes = va->map_size;
	call.flags = r5_va_flags(va->flags);
	R5_DETAIL(
		"operation %u va %#llx size %llu flags %#x", va->operation,
		(unsigned long long)va->va_address,
		(unsigned long long)va->map_size, va->flags);
	unsigned long op = 0;
	if (va->operation == AMDGPU_VA_OP_MAP)
		op = R5_GPU_VA_MAP;
	else if (va->operation == AMDGPU_VA_OP_UNMAP)
		op = R5_GPU_VA_UNMAP;
	else if (va->operation == AMDGPU_VA_OP_REPLACE)
		op = R5_GPU_VA_REPLACE;
	else if (va->operation == AMDGPU_VA_OP_CLEAR)
		op = R5_GPU_VA_CLEAR;
	else
		return r5_fail(ENOSYS);
	if (va->operation == AMDGPU_VA_OP_MAP && va->handle == 0
		&& (va->flags & AMDGPU_VM_PAGE_PRT) == 0)
		return r5_fail(EINVAL);
	/* Linux starts the page-table update after these syncobjs signal.
	 * The R5 update is done when the call returns, so wait first.
	 * RADV 26 passes none. */
	if (va->num_syncobj_handles != 0) {
		uint32_t *handles = (uint32_t *)(uintptr_t)va->input_fence_syncobj_handles;
		uint64_t points[R5_VA_INPUT_FENCES];
		if (handles == NULL || va->num_syncobj_handles > R5_VA_INPUT_FENCES)
			return r5_fail(EINVAL);
		struct timespec now;
		int64_t deadline = R5_VA_INPUT_WAIT_NS;
		memset(points, 0, sizeof(points));
		/* r5_sync_wait takes an absolute CLOCK_MONOTONIC time; without
		 * the clock it reads the value as the time left. */
		if (clock_gettime(CLOCK_MONOTONIC, &now) == 0)
			deadline += (int64_t)now.tv_sec * 1000000000ll + now.tv_nsec;
		if (r5_sync_wait(fd, handles, points, va->num_syncobj_handles,
				DRM_SYNCOBJ_WAIT_FLAGS_WAIT_ALL
					| DRM_SYNCOBJ_WAIT_FLAGS_WAIT_FOR_SUBMIT,
				1, deadline, NULL) != 0)
			return -1;
	}
	if (r5_call(fd, op, &call, sizeof(call)) != 0)
		return -1;
	/* Linux puts the page-table update fence in this timeline at this
	 * point. The R5 update is already done, so signal the point now.
	 * RADV 26 waits on it for drirc radv_wait_for_vm_map_updates. */
	if (va->vm_timeline_syncobj_out != 0
		&& r5_sync_one(fd, R5_GPU_SYNCOBJ_SIGNAL, va->vm_timeline_syncobj_out,
			va->vm_timeline_point, 0, 0) != 0)
		return -1;
	return 0;
}


static int
r5_cs(int fd, union drm_amdgpu_cs *cs)
{
	uint64_t *chunks = (uint64_t *)(uintptr_t)cs->in.chunks;
	if (cs->in.num_chunks == 0 || chunks == NULL)
		return r5_fail(EINVAL);
	r5_gpu_ib ibs[8];
	r5_gpu_cs_sync waits[8];
	r5_gpu_cs_sync signals[8];
	uint32_t ibCount = 0;
	uint32_t waitCount = 0;
	uint32_t signalCount = 0;
	int ring = -1;
	memset(ibs, 0, sizeof(ibs));
	memset(waits, 0, sizeof(waits));
	memset(signals, 0, sizeof(signals));
	for (uint32_t i = 0; i < cs->in.num_chunks; i++) {
		struct drm_amdgpu_cs_chunk *chunk =
			(struct drm_amdgpu_cs_chunk *)(uintptr_t)chunks[i];
		if (chunk == NULL)
			return r5_fail(EINVAL);
		if (chunk->chunk_id == AMDGPU_CHUNK_ID_IB) {
			struct drm_amdgpu_cs_chunk_ib *ib =
				(struct drm_amdgpu_cs_chunk_ib *)(uintptr_t)chunk->chunk_data;
			if (ib == NULL || ibCount >= 8 || (ib->ib_bytes & 3u) != 0)
				return r5_fail(EINVAL);
			/* Every IB of one job runs on one ring, as on Linux. */
			int ibRing = r5_ring_of(fd, ib->ip_type);
			if (ibRing < 0 || (ring >= 0 && ibRing != ring))
				return r5_fail(EINVAL);
			ring = ibRing;
			if (ib->flags != 0)
				return r5_fail(EINVAL);
			ibs[ibCount].gpu_va = ib->va_start;
			ibs[ibCount].dwords = ib->ib_bytes / 4u;
			ibs[ibCount].flags = 0;
			ibCount++;
		} else if (chunk->chunk_id == AMDGPU_CHUNK_ID_SYNCOBJ_IN
			|| chunk->chunk_id == AMDGPU_CHUNK_ID_SYNCOBJ_OUT) {
			uint32_t bytes = chunk->length_dw * 4u;
			uint32_t count = bytes / (uint32_t)sizeof(struct drm_amdgpu_cs_chunk_sem);
			struct drm_amdgpu_cs_chunk_sem *list =
				(struct drm_amdgpu_cs_chunk_sem *)(uintptr_t)chunk->chunk_data;
			int signal = chunk->chunk_id == AMDGPU_CHUNK_ID_SYNCOBJ_OUT;
			if (bytes == 0)
				continue;
			if (list == NULL || (bytes % sizeof(struct drm_amdgpu_cs_chunk_sem)) != 0)
				return r5_fail(EINVAL);
			for (uint32_t n = 0; n < count; n++) {
				r5_gpu_cs_sync *slot;
				if (signal) {
					if (signalCount >= 8)
						return r5_fail(EINVAL);
					slot = &signals[signalCount++];
				} else {
					if (waitCount >= 8)
						return r5_fail(EINVAL);
					slot = &waits[waitCount++];
				}
				slot->handle = list[n].handle;
				slot->flags = R5_GPU_CS_SYNC_BINARY;
				slot->point = 0;
			}
		} else if (chunk->chunk_id == AMDGPU_CHUNK_ID_SYNCOBJ_TIMELINE_WAIT
			|| chunk->chunk_id == AMDGPU_CHUNK_ID_SYNCOBJ_TIMELINE_SIGNAL) {
			uint32_t bytes = chunk->length_dw * 4u;
			uint32_t count = bytes / (uint32_t)sizeof(struct drm_amdgpu_cs_chunk_syncobj);
			struct drm_amdgpu_cs_chunk_syncobj *list =
				(struct drm_amdgpu_cs_chunk_syncobj *)(uintptr_t)chunk->chunk_data;
			int signal = chunk->chunk_id == AMDGPU_CHUNK_ID_SYNCOBJ_TIMELINE_SIGNAL;
			if (bytes == 0)
				continue;
			if (list == NULL || (bytes % sizeof(struct drm_amdgpu_cs_chunk_syncobj)) != 0)
				return r5_fail(EINVAL);
			for (uint32_t n = 0; n < count; n++) {
				r5_gpu_cs_sync *slot;
				if (signal) {
					if (signalCount >= 8)
						return r5_fail(EINVAL);
					slot = &signals[signalCount++];
				} else {
					if (waitCount >= 8)
						return r5_fail(EINVAL);
					slot = &waits[waitCount++];
				}
				slot->handle = list[n].handle;
				slot->flags = list[n].point == 0 ? R5_GPU_CS_SYNC_BINARY : 0;
				slot->point = list[n].point;
			}
		} else if (chunk->chunk_id == AMDGPU_CHUNK_ID_DEPENDENCIES) {
			uint32_t bytes = chunk->length_dw * 4u;
			uint32_t count = bytes / (uint32_t)sizeof(struct drm_amdgpu_cs_chunk_dep);
			struct drm_amdgpu_cs_chunk_dep *list =
				(struct drm_amdgpu_cs_chunk_dep *)(uintptr_t)chunk->chunk_data;
			if (list == NULL || (bytes % sizeof(struct drm_amdgpu_cs_chunk_dep)) != 0)
				return r5_fail(EINVAL);
			for (uint32_t n = 0; n < count; n++) {
				r5_gpu_fence fence;
				if (r5_fence_sequence_done(fd, list[n].handle))
					continue;
				memset(&fence, 0, sizeof(fence));
				fence.size = (uint32_t)sizeof(fence);
				fence.version = R5_GPU_SEQUENCE_VERSION;
				fence.sequence = list[n].handle;
				fence.timeout_us = 5000000;
				if (r5_call(fd, R5_GPU_FENCE_WAIT, &fence, sizeof(fence)) != 0)
					return -1;
			}
		} else if (chunk->chunk_id == AMDGPU_CHUNK_ID_FENCE
			|| chunk->chunk_id == AMDGPU_CHUNK_ID_BO_HANDLES)
			continue;
		else
			return r5_fail(ENOSYS);
	}
	if (ibCount == 0)
		return r5_fail(EINVAL);
	r5_gpu_cs call;
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = R5_GPU_SEQUENCE_VERSION;
	call.context = cs->in.ctx_id;
	call.ring = (uint32_t)ring;
	call.ib_count = ibCount;
	call.wait_count = waitCount;
	call.signal_count = signalCount;
	call.ibs = (uint64_t)(uintptr_t)ibs;
	call.waits = (uint64_t)(uintptr_t)waits;
	call.signals = (uint64_t)(uintptr_t)signals;
	if (r5_call(fd, R5_GPU_CS_SUBMIT, &call, sizeof(call)) != 0)
		return -1;
	cs->out.handle = call.sequence;
	if (ring == 0)
		r5_drm_note_submit(fd, call.sequence);
	else
		r5_note_submit_other(fd, call.sequence);
	return 0;
}


static uint64_t
r5_timeout_us(int64_t timeout_nsec)
{
	struct timespec now;
	int64_t left = timeout_nsec;
	if (timeout_nsec <= 0)
		return 0;
	if (clock_gettime(CLOCK_MONOTONIC, &now) == 0) {
		int64_t clock = (int64_t)now.tv_sec * 1000000000ll + now.tv_nsec;
		if (timeout_nsec > clock)
			left = timeout_nsec - clock;
		else
			left = 0;
	}
	if (left <= 0)
		return 0;
	return (uint64_t)(left / 1000) + ((left % 1000) != 0 ? 1ull : 0ull);
}


/* R5_GPU_FENCE_PAGE (docs/GPU-ARCHITECTURE.md, "Fence page"). A wait that
 * the file's fence block already decides, a query, and a WAIT_CS whose
 * sequence this file's retired jobs passed are answered here, without an
 * ioctl and without the kernel's GPU lock. Everything else, and every
 * doubt, goes to the kernel as before.
 *
 * One binding per fd number below R5_FENCE_FDS. A binding is never freed:
 * a thread may still read it while another replaces it. It is replaced
 * only when the kernel hands out another block, so their number is
 * bounded by the files the program opens. The block's memory stays
 * mapped while the team lives (the kernel never unmaps it), so a stale
 * binding reads CLOSED or a new generation and asks the kernel again. An
 * fd number can be reused for another file of this team: DRM_IOCTL_VERSION,
 * the first call of every libdrm device, makes the next use ask the kernel
 * which block the fd has now. Nothing else re-asks, so a syncobj create or
 * a new context costs no extra ioctl. */
#define R5_FENCE_FDS 256
/* GPU performance round 1, D7: the kernel holds seq odd while it rewrites
 * a block. A reader retries with a pause, as a Linux seqlock reader spins
 * with cpu_relax(), before it falls back to the ioctl. */
#define R5_FENCE_TRIES 32
#if defined(__x86_64__) || defined(__i386__)
#define R5_FENCE_RELAX() __builtin_ia32_pause()
#elif defined(__aarch64__)
#define R5_FENCE_RELAX() __asm__ __volatile__("yield" ::: "memory")
#else
#define R5_FENCE_RELAX() ((void)0)
#endif

typedef struct {
	const volatile r5_gpu_fence_page *page;	/* NULL: no fence page */
	uint32_t generation;
	int32_t area;
	uint32_t offset;
} r5_fence_bind;

static const r5_fence_bind sFenceNone = { NULL, 0, -1, 0 };
static const r5_fence_bind *sFenceBind[R5_FENCE_FDS];
static int sFenceCheck[R5_FENCE_FDS];
/* The kernel has no R5_GPU_FENCE_PAGE: never ask again. */
static int sFenceUnsupported;

#if defined(R5_HOST_TEST)
/* The host test counts the answers that needed no ioctl. */
unsigned long r5_host_fence_fast;
#define R5_FENCE_FAST() (r5_host_fence_fast++)
/* D7: snapshots that gave up because the kernel kept writing. */
unsigned long r5_host_fence_slow;
#define R5_FENCE_SLOW() (r5_host_fence_slow++)
#else
#define R5_FENCE_FAST() ((void)0)
#define R5_FENCE_SLOW() ((void)0)
#endif


static void
r5_fence_recheck(int fd)
{
	if (fd >= 0 && fd < R5_FENCE_FDS)
		__atomic_store_n(&sFenceCheck[fd], 1, __ATOMIC_RELEASE);
}


static const r5_fence_bind *
r5_fence_bind_fd(int fd, const r5_fence_bind *old)
{
	r5_gpu_fence_page_map map;
	const volatile r5_gpu_fence_page *page;
	r5_fence_bind *bind;
	int saved = errno;
	uint8_t *base;

	/* Cleared first: a recheck that comes in while this runs stays. */
	__atomic_store_n(&sFenceCheck[fd], 0, __ATOMIC_RELEASE);
	memset(&map, 0, sizeof(map));
	map.size = (uint32_t)sizeof(map);
	map.version = 1;
	if (r5_call(fd, R5_GPU_FENCE_PAGE, &map, sizeof(map)) != 0) {
		if (errno == ENOSYS
#if defined(__HAIKU__)
			|| errno == B_UNSUPPORTED
#endif
			)
			__atomic_store_n(&sFenceUnsupported, 1, __ATOMIC_RELAXED);
		errno = saved;
		__atomic_store_n(&sFenceBind[fd], &sFenceNone, __ATOMIC_RELEASE);
		return NULL;
	}
	errno = saved;
	if (old != NULL && old->page != NULL && old->area == map.area
		&& old->offset == map.offset && old->generation == map.generation) {
		__atomic_store_n(&sFenceBind[fd], old, __ATOMIC_RELEASE);
		return old;
	}
	base = (uint8_t *)r5_area_address(map.area);
	if (base == NULL || map.offset > 1024u * 1024u
		|| (map.offset % R5_GPU_FENCE_BLOCK_BYTES) != 0) {
		__atomic_store_n(&sFenceBind[fd], &sFenceNone, __ATOMIC_RELEASE);
		return NULL;
	}
	page = (const volatile r5_gpu_fence_page *)(base + map.offset);
	if (page->magic != R5_GPU_FENCE_MAGIC
		|| page->version != R5_GPU_FENCE_VERSION
		|| page->slot_count != R5_GPU_FENCE_SLOTS) {
		__atomic_store_n(&sFenceBind[fd], &sFenceNone, __ATOMIC_RELEASE);
		return NULL;
	}
	bind = malloc(sizeof(*bind));
	if (bind == NULL)
		return NULL;
	bind->page = page;
	bind->generation = map.generation;
	bind->area = map.area;
	bind->offset = map.offset;
	__atomic_store_n(&sFenceBind[fd], bind, __ATOMIC_RELEASE);
	return bind;
}


static const r5_fence_bind *
r5_fence_bound(int fd)
{
	const r5_fence_bind *bind;
	if (fd < 0 || fd >= R5_FENCE_FDS
		|| __atomic_load_n(&sFenceUnsupported, __ATOMIC_RELAXED))
		return NULL;
	bind = __atomic_load_n(&sFenceBind[fd], __ATOMIC_ACQUIRE);
	if (bind != NULL && !__atomic_load_n(&sFenceCheck[fd], __ATOMIC_ACQUIRE))
		return bind->page != NULL ? bind : NULL;
	return r5_fence_bind_fd(fd, bind);
}


/* A consistent copy of the slots of these handles, and of retired. 0: ask
 * the kernel (GONE, CLOSED, another generation, a handle out of range,
 * or the kernel kept writing). */
static int
r5_fence_snapshot(int fd, const uint32_t *handles, uint32_t count,
	r5_gpu_fence_slot *slots, uint64_t *retired)
{
	const r5_fence_bind *bind = r5_fence_bound(fd);
	const volatile r5_gpu_fence_page *page;
	int tries;
	if (bind == NULL)
		return 0;
	page = bind->page;
	for (tries = 0; tries < R5_FENCE_TRIES; tries++) {
		uint32_t before = __atomic_load_n(&page->seq, __ATOMIC_ACQUIRE);
		uint32_t flags;
		uint32_t generation;
		uint32_t i;
		if ((before & 1u) != 0) {
			R5_FENCE_RELAX();
			continue;
		}
		flags = page->flags;
		generation = page->generation;
		if (generation != bind->generation
			|| (flags & R5_GPU_FENCE_CLOSED) != 0) {
			/* Another file has this block now, or none does. */
			r5_fence_recheck(fd);
			return 0;
		}
		if ((flags & R5_GPU_FENCE_GONE) != 0)
			return 0;
		for (i = 0; i < count; i++) {
			uint32_t handle = handles[i];
			if (handle == 0 || handle > R5_GPU_FENCE_SLOTS)
				return 0;
			slots[i].point = page->slot[handle - 1].point;
			slots[i].submitted = page->slot[handle - 1].submitted;
			slots[i].flags = page->slot[handle - 1].flags;
			slots[i]._pad = 0;
		}
		if (retired != NULL)
			*retired = page->retired;
		__atomic_thread_fence(__ATOMIC_ACQUIRE);
		if (__atomic_load_n(&page->seq, __ATOMIC_RELAXED) == before)
			return 1;
		R5_FENCE_RELAX();
	}
	R5_FENCE_SLOW();
	return 0;
}


/* 1: decided here (*result is 0, or -1 with errno ETIME). 0: ask the
 * kernel. Only a timeout of 0 turns NOT_READY into ETIME; a wait that
 * would block always goes to the kernel. */
static int
r5_fence_try_wait(int fd, const uint32_t *handles, const uint64_t *points,
	uint32_t count, uint32_t waitFlags, uint64_t timeout_us, uint32_t *first,
	int *result)
{
	r5_gpu_fence_slot slots[R5_GPU_FENCE_SLOTS];
	uint32_t index = 0;
	int answer;
	if (count == 0 || count > R5_GPU_FENCE_SLOTS)
		return 0;
	if (!r5_fence_snapshot(fd, handles, count, slots, NULL))
		return 0;
	answer = r5_gpu_fence_wait_list(slots, points, count, waitFlags, &index);
	if (answer == R5_GPU_FENCE_READY) {
		if (first != NULL)
			*first = index;
		*result = 0;
		R5_FENCE_FAST();
		return 1;
	}
	if (answer == R5_GPU_FENCE_NOT_READY && timeout_us == 0) {
		errno = ETIME;
		*result = -1;
		R5_FENCE_FAST();
		return 1;
	}
	return 0;
}


/* A WAIT_CS or a dependency on sequence, both one of fd's own jobs: done
 * when fd's retired jobs passed it. retired is the highest scheduler
 * number below fd's oldest job that has not ended. Jobs on two rings can
 * end out of order, and then retired stops before the one that still runs.
 * So this holds only for fd's own numbers (K14). Another file's job can
 * still be queued below it; such a number, from a syncobj or a sync file,
 * always goes to the kernel (R5_GPU_FENCE_WAIT). Not done yet: the kernel
 * looks as well. */
static int
r5_fence_sequence_done(int fd, uint64_t sequence)
{
	uint64_t retired = 0;
	if (!r5_fence_snapshot(fd, NULL, 0, NULL, &retired))
		return 0;
	if (retired < sequence)
		return 0;
	R5_FENCE_FAST();
	return 1;
}


/* For a front end: the same, only for fd's own numbers (see above). */
int
r5_drm_fence_done(int fd, uint64_t sequence)
{
	return r5_fence_sequence_done(fd, sequence);
}


/* The block reads only while neither GONE nor CLOSED is set and the
 * generation is this file's (r5_fence_snapshot). */
int
r5_drm_fence_gone(int fd)
{
	uint64_t retired = 0;
	if (r5_fence_snapshot(fd, NULL, 0, NULL, &retired)) {
		R5_FENCE_FAST();
		return 0;
	}
	return -1;
}


/* The fence block answers for a file that is not lost, without an ioctl;
 * else the kernel does, for this file only (R5_GPU_CAP_LOST). */
drm_public int
r5_drm_file_lost(int fd)
{
	r5_gpu_info info;
	r5_gpu_amd_info amd;
	int saved = errno;
	int lost;
	if (r5_drm_fence_gone(fd) == 0)
		return 0;
	lost = r5_info(fd, &info, &amd) == 0
		&& (info.capabilities & R5_GPU_CAP_LOST) != 0;
	errno = saved;
	return lost;
}


/* Which open file fd names now: its fence block and that block's
 * generation, which the kernel changes when a file takes or leaves it.
 * 0 when there is no fence page. One ioctl; for rare calls only. */
uint64_t
r5_drm_file_key(int fd)
{
	r5_gpu_fence_page_map map;
	int saved = errno;
	memset(&map, 0, sizeof(map));
	map.size = (uint32_t)sizeof(map);
	map.version = 1;
	if (r5_call(fd, R5_GPU_FENCE_PAGE, &map, sizeof(map)) != 0) {
		errno = saved;
		return 0;
	}
	errno = saved;
	return ((uint64_t)(map.offset / R5_GPU_FENCE_BLOCK_BYTES + 1u) << 32)
		| map.generation;
}


static int
r5_sync_call(int fd, unsigned long op, uint32_t handle, uint32_t flags,
	uint64_t point, uint64_t timeout_us, uint64_t *outPoint)
{
	r5_gpu_syncobj sync;
	memset(&sync, 0, sizeof(sync));
	sync.size = (uint32_t)sizeof(sync);
	sync.version = 1;
	sync.handle = handle;
	sync.flags = flags;
	sync.point = point;
	sync.timeout_us = timeout_us;
	if (r5_call(fd, op, &sync, sizeof(sync)) != 0)
		return -1;
	if (outPoint != NULL)
		*outPoint = sync.point;
	if (op == R5_GPU_SYNCOBJ_CREATE && handle == 0)
		return (int)sync.handle;
	return 0;
}


static int
r5_sync_create(int fd, struct drm_syncobj_create *create)
{
	int handle = r5_sync_call(fd, R5_GPU_SYNCOBJ_CREATE, 0,
		(create->flags & DRM_SYNCOBJ_CREATE_SIGNALED) ? R5_GPU_SYNCOBJ_SIGNALED : 0,
		0, 0, NULL);
	if (handle < 0)
		return -1;
	create->handle = (uint32_t)handle;
	return 0;
}


static int
r5_sync_one(int fd, unsigned long op, uint32_t handle, uint64_t point,
	uint32_t flags, uint64_t timeout_us)
{
	return r5_sync_call(fd, op, handle, flags, point, timeout_us, NULL);
}


static int
r5_sync_wait(int fd, uint32_t *handles, uint64_t *points, uint32_t count,
	uint32_t drmFlags, int binary, int64_t timeout_nsec, uint32_t *first)
{
	r5_gpu_syncobj_wait wait;
	memset(&wait, 0, sizeof(wait));
	wait.size = (uint32_t)sizeof(wait);
	wait.version = 1;
	wait.count = count;
	wait.handles = (uint64_t)(uintptr_t)handles;
	wait.points = (uint64_t)(uintptr_t)points;
	wait.timeout_us = r5_timeout_us(timeout_nsec);
	if ((drmFlags & DRM_SYNCOBJ_WAIT_FLAGS_WAIT_ALL) != 0)
		wait.flags |= R5_GPU_WAIT_ALL;
	if ((drmFlags & DRM_SYNCOBJ_WAIT_FLAGS_WAIT_AVAILABLE) != 0)
		wait.flags |= R5_GPU_WAIT_AVAILABLE;
	if ((drmFlags & DRM_SYNCOBJ_WAIT_FLAGS_WAIT_FOR_SUBMIT) != 0)
		wait.flags |= R5_GPU_WAIT_FOR_SUBMIT;
	if (binary)
		wait.flags |= R5_GPU_WAIT_BINARY;
	{
		int result;
		if (r5_fence_try_wait(fd, handles, points, count, wait.flags,
				wait.timeout_us, first, &result))
			return result;
	}
	if (r5_call(fd, R5_GPU_SYNCOBJ_WAIT_LIST, &wait, sizeof(wait)) != 0) {
		if (errno == ETIMEDOUT
#if defined(__HAIKU__)
			|| errno == B_TIMED_OUT
#endif
			)
			errno = ETIME;
		return -1;
	}
	if (first != NULL)
		*first = wait.first_signaled;
	return 0;
}


static int
r5_get_cap(struct drm_get_cap *cap)
{
	cap->value = 0;
	if (cap->capability == DRM_CAP_SYNCOBJ || cap->capability == DRM_CAP_SYNCOBJ_TIMELINE)
		cap->value = 1;
	return 0;
}


static int
r5_wait_cs(int fd, union drm_amdgpu_wait_cs *wait)
{
	r5_gpu_fence fence;
	memset(&fence, 0, sizeof(fence));
	fence.size = (uint32_t)sizeof(fence);
	fence.version = R5_GPU_SEQUENCE_VERSION;
	fence.sequence = wait->in.handle;
	if (r5_fence_sequence_done(fd, fence.sequence)) {
		wait->out.status = 0;
		return 0;
	}
	fence.timeout_us = (int64_t)wait->in.timeout < 0
		? UINT64_MAX : r5_timeout_us((int64_t)wait->in.timeout);
	if (r5_call(fd, R5_GPU_FENCE_WAIT, &fence, sizeof(fence)) != 0) {
		if (errno == ETIMEDOUT
#if defined(__HAIKU__)
			|| errno == B_TIMED_OUT
#endif
			) {
			wait->out.status = 1;
			return 0;
		}
		return -1;
	}
	wait->out.status = 0;
	return 0;
}


/* The render node folders of every GPU driver, in the order of
 * r5_gpu_node.h: radeon_hd first, then every other driver with a node 0
 * (intel_extreme since step I3a). Every vendor's driver publishes
 * /dev/gpu/<driver>/<n>. NULL after the last. Found again on every call,
 * so a node that appears later is seen; one buffer per thread and index. */
#define R5_DEV_DIRS 8
static const char *
r5_dev_dir(int index)
{
	static __thread char sDir[R5_DEV_DIRS][96];
	char driver[64];
#if defined(R5_HOST_TEST)
	const char *env = getenv(index == 0 ? "R5_GPU_DEV_DIR"
		: "R5_GPU_DEV_DIR_INTEL");
	if (env != NULL && env[0] != '\0')
		return env;
#endif
	if (index < 0 || index >= R5_DEV_DIRS
		|| r5_gpu_driver_at(index, driver, sizeof(driver)) != 0)
		return NULL;
	snprintf(sDir[index], sizeof(sDir[index]), R5_GPU_NODE_DIR "/%s", driver);
	return sDir[index];
}


static drmDevicePtr
r5_device_new(const char *path, const r5_gpu_info *info)
{
	size_t extra = DRM_NODE_MAX * (sizeof(void *) + 64);
	size_t bytes = sizeof(drmDevice) + extra + sizeof(drmPciBusInfo)
		+ sizeof(drmPciDeviceInfo);
	drmDevice *device = calloc(1, bytes);
	char *ptr;
	unsigned i;
	if (device == NULL)
		return NULL;
	ptr = (char *)device + sizeof(*device);
	device->nodes = (char **)ptr;
	ptr += DRM_NODE_MAX * sizeof(void *);
	for (i = 0; i < DRM_NODE_MAX; i++) {
		device->nodes[i] = ptr;
		ptr += 64;
	}
	snprintf(device->nodes[DRM_NODE_RENDER], 64, "%s", path);
	device->available_nodes = 1 << DRM_NODE_RENDER;
	device->bustype = DRM_BUS_PCI;
	device->businfo.pci = (drmPciBusInfoPtr)ptr;
	ptr += sizeof(drmPciBusInfo);
	device->deviceinfo.pci = (drmPciDeviceInfoPtr)ptr;
	device->businfo.pci->domain = 0;
	device->businfo.pci->bus = (uint8_t)info->bus;
	device->businfo.pci->dev = (uint8_t)info->dev;
	device->businfo.pci->func = (uint8_t)info->func;
	device->deviceinfo.pci->vendor_id = (uint16_t)info->vendor;
	device->deviceinfo.pci->device_id = (uint16_t)info->device;
	device->deviceinfo.pci->revision_id = (uint8_t)info->revision;
	device->deviceinfo.pci->subvendor_id = (uint16_t)info->subsystem_vendor;
	device->deviceinfo.pci->subdevice_id = (uint16_t)info->subsystem_device;
	return device;
}


static drmDevicePtr
r5_device_from_fd(int fd, const char *path)
{
	r5_gpu_info info;
	r5_gpu_amd_info amd;
	memset(&info, 0, sizeof(info));
	memset(&amd, 0, sizeof(amd));
	if (r5_info(fd, &info, &amd) != 0) {
		int err = errno != 0 ? errno : EIO;
		fprintf(stderr, "r5 libdrm: R5_GPU_GET_INFO failed: %s\n",
			strerror(err));
		errno = err;
		return NULL;
	}
	if (r5_api_mismatch(&info)) {
		errno = ENODEV;
		return NULL;
	}
	return r5_device_new(path, &info);
}


int
r5_drm_get_devices2(uint32_t flags, drmDevicePtr devices[], int max_devices)
{
	DIR *dir;
	struct dirent *dent;
	drmDevicePtr found[8];
	int count = 0;
	int dirIndex;
	const char *directory;
	(void)flags;
	for (dirIndex = 0; (directory = r5_dev_dir(dirIndex)) != NULL; dirIndex++) {
		dir = opendir(directory);
		/* Linux libdrm returns 0 devices when /dev/dri is missing. A negative
		 * Haiku errno, negated again, is a large positive count, and RADV
		 * then walks devices[] slots that were never filled. */
		if (dir == NULL)
			continue;
		while ((dent = readdir(dir)) != NULL && count < 8) {
			char path[512];
			size_t dirLen = strlen(directory);
			size_t nameLen = strlen(dent->d_name);
			int node;
			drmDevicePtr device;
			if (dent->d_name[0] == '.')
				continue;
			if (dirLen + 1 + nameLen + 1 > sizeof(path))
				continue;
			memcpy(path, directory, dirLen);
			path[dirLen] = '/';
			memcpy(path + dirLen + 1, dent->d_name, nameLen + 1);
			node = open(path, O_RDWR);
			if (node < 0)
				continue;
			device = r5_device_from_fd(node, path);
			close(node);
			if (device == NULL)
				continue;
			found[count++] = device;
		}
		closedir(dir);
	}
	if (devices == NULL) {
		int i;
		for (i = 0; i < count; i++)
			drmFreeDevice(&found[i]);
		return count;
	}
	{
		int keep = count < max_devices ? count : max_devices;
		int i;
		for (i = 0; i < count; i++) {
			if (i < keep)
				devices[i] = found[i];
			else
				drmFreeDevice(&found[i]);
		}
		return keep;
	}
}


int
r5_drm_get_device2(int fd, uint32_t flags, drmDevicePtr *device)
{
	DIR *dir;
	struct dirent *dent;
	struct stat mine;
	int dirIndex;
	const char *directory;
	(void)flags;
	if (device == NULL || fstat(fd, &mine) != 0)
		return r5_neg(EINVAL);
	for (dirIndex = 0; (directory = r5_dev_dir(dirIndex)) != NULL; dirIndex++) {
		dir = opendir(directory);
		if (dir == NULL)
			continue;
		while ((dent = readdir(dir)) != NULL) {
			char path[512];
			size_t dirLen = strlen(directory);
			size_t nameLen = strlen(dent->d_name);
			struct stat other;
			int node;
			if (dent->d_name[0] == '.')
				continue;
			if (dirLen + 1 + nameLen + 1 > sizeof(path))
				continue;
			memcpy(path, directory, dirLen);
			path[dirLen] = '/';
			memcpy(path + dirLen + 1, dent->d_name, nameLen + 1);
			if (stat(path, &other) != 0)
				continue;
			if (other.st_dev != mine.st_dev || other.st_ino != mine.st_ino)
				continue;
			node = open(path, O_RDWR);
			if (node < 0)
				continue;
			*device = r5_device_from_fd(node, path);
			{
				int err = *device == NULL ? (errno != 0 ? errno : ENODEV) : 0;
				close(node);
				closedir(dir);
				return err != 0 ? r5_neg(err) : 0;
			}
		}
		closedir(dir);
	}
	return r5_neg(ENODEV);
}


/* Mesa 26 RADV keeps st_rdev of the render node and later asks libdrm
 * for the device again by that number, once per VkDevice and for the
 * memory budget. libdrm's own lookup needs the Linux DRM major number,
 * so on Haiku it would return -EINVAL. This walks the R5 render nodes
 * and returns the one whose st_rdev matches. */
int
r5_drm_get_device_from_devid(dev_t devid, uint32_t flags, drmDevicePtr *device)
{
	DIR *dir;
	struct dirent *dent;
	int dirIndex;
	const char *directory;
	(void)flags;
	if (device == NULL)
		return r5_neg(EINVAL);
	for (dirIndex = 0; (directory = r5_dev_dir(dirIndex)) != NULL; dirIndex++) {
		dir = opendir(directory);
		if (dir == NULL)
			continue;
		while ((dent = readdir(dir)) != NULL) {
			char path[512];
			size_t dirLen = strlen(directory);
			size_t nameLen = strlen(dent->d_name);
			struct stat other;
			int node;
			if (dent->d_name[0] == '.')
				continue;
			if (dirLen + 1 + nameLen + 1 > sizeof(path))
				continue;
			memcpy(path, directory, dirLen);
			path[dirLen] = '/';
			memcpy(path + dirLen + 1, dent->d_name, nameLen + 1);
			if (stat(path, &other) != 0 || other.st_rdev != devid)
				continue;
			node = open(path, O_RDWR);
			if (node < 0)
				continue;
			*device = r5_device_from_fd(node, path);
			{
				int err = *device == NULL ? (errno != 0 ? errno : ENODEV) : 0;
				close(node);
				closedir(dir);
				return err != 0 ? r5_neg(err) : 0;
			}
		}
		closedir(dir);
	}
	return r5_neg(ENODEV);
}


static int r5_drm_ioctl_body(int fd, unsigned long request, void *arg, size_t size);


static const char *
r5_ioctl_name(unsigned nr)
{
	if (nr == R5_IOC_NR(DRM_IOCTL_VERSION))
		return "DRM_IOCTL_VERSION";
	if (nr == R5_IOC_NR(DRM_IOCTL_GET_CAP))
		return "DRM_IOCTL_GET_CAP";
	if (nr == R5_IOC_NR(DRM_IOCTL_GEM_CLOSE))
		return "DRM_IOCTL_GEM_CLOSE";
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD))
		return "DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD";
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_FD_TO_HANDLE))
		return "DRM_IOCTL_SYNCOBJ_FD_TO_HANDLE";
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_DESTROY))
		return "DRM_IOCTL_SYNCOBJ_DESTROY";
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_INFO))
		return "DRM_IOCTL_AMDGPU_INFO";
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_GEM_CREATE))
		return "DRM_IOCTL_AMDGPU_GEM_CREATE";
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_GEM_VA))
		return "DRM_IOCTL_AMDGPU_GEM_VA";
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_CTX))
		return "DRM_IOCTL_AMDGPU_CTX";
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_CS))
		return "DRM_IOCTL_AMDGPU_CS";
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_WAIT_CS))
		return "DRM_IOCTL_AMDGPU_WAIT_CS";
	return "ioctl";
}


/* Sync files (step I3a, reworked in step I3d). A sync file is a local fd
 * (as above) that stands for one ring sequence of one device: done when
 * its job has retired; 0 is done already. The numbers are the device's
 * scheduler numbers, not one file's, so any file of that device can wait
 * for one (R5_GPU_FENCE_WAIT) or hang a syncobj point on it
 * (R5_GPU_SYNCOBJ_FENCE). The files' queues do not retire in one order
 * (K14): only the kernel knows whether another file's number is done.
 * device_key tells devices apart, so a device fd number that was closed
 * and reused for another device is seen.
 *
 * Both DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD and FD_TO_HANDLE (drm_syncobj.c of
 * Linux 6.18) and the dma-buf calls (Linux uapi dma-buf.h: type 'b',
 * numbers 2 and 3, one u32 flags and one s32 fd) make and take these.
 * ANV refuses a device without the dma-buf ones
 * (i915_gem_supports_dma_buf_sync_file()); Mesa's VkSemaphore SYNC_FD
 * export and import, on every vendor, uses the syncobj ones
 * (drmSyncobjExportSyncFile, drmSyncobjImportSyncFile). Haiku has no
 * dma-buf: the dma-buf fd is the local fd of the M11 sharing path above.
 * R5 has no implicit sync, so a dma-buf import waits for the sequence
 * before it returns. */
#define R5_IOC_TYPE(request) (((unsigned)(request) >> 8) & 0xffu)
#define R5_DMA_BUF_TYPE 'b'
#define R5_DMA_BUF_EXPORT_SYNC_FILE 2u
#define R5_DMA_BUF_IMPORT_SYNC_FILE 3u
#define R5_DMA_BUF_SYNC_READ 1u
#define R5_DMA_BUF_SYNC_WRITE 2u
/* The longest a CPU wait for a sync file takes, as a submit dependency
 * (EXECBUFFER2 FENCE_IN) or a dma-buf import (5 s). Linux has no such cap:
 * the kernel queues the batch behind the fence and does not wait in the
 * call. Here a fence that is not done in time fails the call with ETIME;
 * on FENCE_IN that is a failed submit, which ANV reports as a lost device
 * (review of #5547: a limit, recorded in CHANGELOG). */
#define R5_SYNC_FILE_WAIT_US 5000000ull

typedef struct {
	uint32_t	flags;
	int32_t		fd;
} r5_dma_buf_sync_file;


static int
r5_unsupported(int err)
{
	return err == ENOSYS
#if defined(__HAIKU__)
		|| err == B_UNSUPPORTED
#endif
		;
}


/* Which device fd is a file of: its vendor and device id and its PCI
 * place, never 0. 0 when GET_INFO does not answer. One ioctl. */
static uint64_t
r5_device_key_ask(int fd)
{
	r5_gpu_info info;
	int saved = errno;
	if (fd < 0)
		return 0;
	memset(&info, 0, sizeof(info));
	info.size = (uint32_t)sizeof(info);
	info.version = 1;
	if (r5_call(fd, R5_GPU_GET_INFO, &info, sizeof(info)) != 0) {
		errno = saved;
		return 0;
	}
	errno = saved;
	return ((uint64_t)(info.bus & 0xffu) << 56)
		| ((uint64_t)(info.dev & 0x1fu) << 51)
		| ((uint64_t)(info.func & 0x7u) << 48)
		| (1ull << 47)
		| ((uint64_t)(info.vendor & 0xffffu) << 16)
		| (uint64_t)(info.device & 0xffffu);
}


/* r5_device_key_ask(), once per file (sFdDeviceKey). */
static uint64_t
r5_device_key(int fd)
{
	uint64_t key;
	if (fd < 0 || fd >= R5_VENDOR_FDS)
		return r5_device_key_ask(fd);
	key = __atomic_load_n(&sFdDeviceKey[fd], __ATOMIC_ACQUIRE);
	if (key == 0) {
		key = r5_device_key_ask(fd);
		__atomic_store_n(&sFdDeviceKey[fd], key, __ATOMIC_RELEASE);
	}
	return key;
}


/* A new sync file for sequence on deviceFd's device. */
static int
r5_sync_file_new(int deviceFd, uint64_t sequence, int32_t *out)
{
	r5_share_fd *row;
	r5_stand_in in;
	uint64_t key = 0;
	if (sequence == 0)
		deviceFd = -1;
	else
		key = r5_device_key(deviceFd);
	if (r5_share_local_fd(DRM_CLOEXEC, &in) != 0)
		return -1;
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_new(&in);
	if (row != NULL) {
		row->state = R5_FD_SYNC_FILE;
		row->device_fd = deviceFd;
		row->sequence = sequence;
		row->device_key = key;
	}
	pthread_mutex_unlock(&sShareLock);
	if (row == NULL) {
		r5_share_local_close(&in);
		return r5_fail(ENOMEM);
	}
	*out = in.fd;
	return 0;
}


/* What sync file syncFd stands for. EINVAL when it is none, as Linux's
 * sync_file_get_fence(). */
static int
r5_sync_file_get(int32_t syncFd, int *deviceFd, uint64_t *sequence,
	uint64_t *key)
{
	r5_share_fd *row;
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_find(syncFd);
	if (row == NULL || row->state != R5_FD_SYNC_FILE) {
		pthread_mutex_unlock(&sShareLock);
		return r5_fail(EINVAL);
	}
	*deviceFd = row->device_fd;
	*sequence = row->sequence;
	*key = row->device_key;
	pthread_mutex_unlock(&sShareLock);
	return 0;
}


/* 1 when the sequence of a sync file made on deviceFd (key) means the
 * same on fd: both are files of one device. */
static int
r5_sync_file_same_device(int fd, int deviceFd, uint64_t key)
{
	if (key == 0)
		return fd == deviceFd;
	return r5_device_key(fd) == key;
}


/* Waits on the CPU until the sync file is done. */
static int
r5_sync_file_wait(int deviceFd, uint64_t sequence, uint64_t key)
{
	r5_gpu_fence fence;
	if (sequence == 0 || deviceFd < 0)
		return 0;
	/* The exporting file was closed and the number went to another
	 * device: as EBADF below. */
	if (key != 0 && r5_device_key(deviceFd) != key)
		return 0;
	/* The number may be another file's job (a syncobj point that file
	 * set), so no shortcut through deviceFd's own retired jobs. */
	memset(&fence, 0, sizeof(fence));
	fence.size = (uint32_t)sizeof(fence);
	fence.version = R5_GPU_SEQUENCE_VERSION;
	fence.sequence = sequence;
	fence.timeout_us = R5_SYNC_FILE_WAIT_US;
	if (r5_call(deviceFd, R5_GPU_FENCE_WAIT, &fence, sizeof(fence)) != 0) {
		int err = errno;
		/* The exporting file was closed: its jobs ran to the end without
		 * it, nothing is left to wait for through that number. */
		if (err == EBADF)
			return 0;
		/* The number went to a file that is no device without a
		 * DRM_IOCTL_VERSION (the cached key did not see it): as EBADF. */
		if (key != 0 && r5_device_key_ask(deviceFd) != key)
			return 0;
		errno = err;
		if (errno == ETIMEDOUT
#if defined(__HAIKU__)
			|| errno == B_TIMED_OUT
#endif
			)
			errno = ETIME;
		return -1;
	}
	return 0;
}


/* For the front ends (r5_translate_private.h): I915_EXEC_FENCE_OUT and
 * I915_EXEC_FENCE_IN. */
int
r5_drm_sync_file_new(int fd, uint64_t sequence, int32_t *out)
{
	return r5_sync_file_new(fd, sequence, out);
}


/* I915_EXEC_FENCE_OUT, as i915_gem_do_execbuffer() takes its out fence
 * fd before the submit (review of boot i7d): the fd and its row first, so
 * a full table or the fd limit fails the call before the batch runs. Until
 * r5_drm_sync_file_fill() the row is a signalled sync file; nobody knows
 * its number yet. */
int
r5_drm_sync_file_reserve(int fd, int32_t *out)
{
	(void)r5_device_key(fd);
	return r5_sync_file_new(-1, 0, out);
}


void
r5_drm_sync_file_fill(int32_t syncFd, int fd, uint64_t sequence)
{
	r5_share_fd *row;
	uint64_t key = sequence != 0 ? r5_device_key(fd) : 0;
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_find(syncFd);
	if (row != NULL && row->state == R5_FD_SYNC_FILE) {
		row->device_fd = sequence != 0 ? fd : -1;
		row->sequence = sequence;
		row->device_key = key;
	}
	pthread_mutex_unlock(&sShareLock);
}


void
r5_drm_sync_file_drop(int32_t syncFd)
{
	r5_share_fd *row;
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_find(syncFd);
	if (row != NULL && row->state == R5_FD_SYNC_FILE)
		r5_share_row_free(row);
	r5_share_sweep();
	pthread_mutex_unlock(&sShareLock);
	close(syncFd);
}


int
r5_drm_sync_file_check(int32_t syncFd)
{
	int deviceFd;
	uint64_t sequence;
	uint64_t key;
	return r5_sync_file_get(syncFd, &deviceFd, &sequence, &key);
}


int
r5_drm_sync_file_wait(int32_t syncFd)
{
	int deviceFd;
	uint64_t sequence;
	uint64_t key;
	if (r5_sync_file_get(syncFd, &deviceFd, &sequence, &key) != 0)
		return -1;
	return r5_sync_file_wait(deviceFd, sequence, key);
}


/* DRM_SYNCOBJ_HANDLE_TO_FD_FLAGS_EXPORT_SYNC_FILE: Linux's
 * drm_syncobj_export_sync_file(). An unknown handle is ENOENT; a point
 * without a fence (never submitted) is EINVAL. */
static int
r5_sync_export_file(int fd, uint32_t handle, uint64_t point, int32_t *out)
{
	r5_gpu_syncobj_fence call;
	uint64_t sequence;
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	call.op = R5_GPU_SYNC_FENCE_GET;
	call.handle = handle;
	call.point = point;
	if (r5_call(fd, R5_GPU_SYNCOBJ_FENCE, &call, sizeof(call)) == 0)
		sequence = call.sequence;
	else if (r5_unsupported(errno)) {
		/* A kernel without SYNCOBJ_FENCE: signalled now is 0, still
		 * pending is this file's last submit, which is not earlier. */
		uint64_t points[1];
		points[0] = point;
		if (r5_sync_wait(fd, &handle, point != 0 ? points : NULL, 1, 0,
				point == 0, 0, NULL) == 0)
			sequence = 0;
		else if (errno == ETIME) {
			sequence = r5_fd_last_submit(fd);
			if (sequence == 0)
				return r5_fail(EINVAL);
		} else
			return -1;
	} else
		return -1;
	R5_DETAIL("export sync file handle %u point %llu sequence %llu", handle,
		(unsigned long long)point, (unsigned long long)sequence);
	return r5_sync_file_new(fd, sequence, out);
}


/* DRM_SYNCOBJ_FD_TO_HANDLE_FLAGS_IMPORT_SYNC_FILE: Linux's
 * drm_syncobj_import_sync_file_fence(). A fd that is no sync file is
 * EINVAL, an unknown handle ENOENT. Point 0 is the binary fence; another
 * point adds that timeline point. */
static int
r5_sync_import_file(int fd, int32_t syncFd, uint32_t handle, uint64_t point)
{
	r5_gpu_syncobj_fence call;
	int deviceFd;
	uint64_t sequence;
	uint64_t key;
	if (r5_sync_file_get(syncFd, &deviceFd, &sequence, &key) != 0)
		return -1;
	R5_DETAIL("import sync file %d handle %u point %llu sequence %llu",
		syncFd, handle, (unsigned long long)point,
		(unsigned long long)sequence);
	/* Another device: its ring sequences mean nothing here. */
	if (sequence != 0 && !r5_sync_file_same_device(fd, deviceFd, key)) {
		if (r5_sync_file_wait(deviceFd, sequence, key) != 0)
			return -1;
		sequence = 0;
	}
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	call.op = R5_GPU_SYNC_FENCE_SET;
	call.handle = handle;
	call.point = point;
	call.sequence = sequence;
	if (r5_call(fd, R5_GPU_SYNCOBJ_FENCE, &call, sizeof(call)) == 0)
		return 0;
	if (!r5_unsupported(errno))
		return -1;
	/* A kernel without SYNCOBJ_FENCE: wait here, then signal. */
	if (r5_sync_file_wait(deviceFd, sequence, key) != 0)
		return -1;
	return r5_sync_one(fd, R5_GPU_SYNCOBJ_SIGNAL, handle, point,
		point == 0 ? R5_GPU_SYNCOBJ_BINARY : 0, 0);
}


/* Opaque syncobj fds (DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD without
 * EXPORT_SYNC_FILE). A kernel syncobj belongs to one open file, so the fd
 * can only come back on that file: FD_TO_HANDLE there gives the same
 * handle again, counted here, so SYNCOBJ_DESTROY of one of the two keeps
 * the other (Linux gives a second handle to the same object). Unlike
 * Linux, the fd holds no reference of its own: once every handle is
 * destroyed, FD_TO_HANDLE of it is EINVAL. On another file, or after the
 * fd number went to another device, it is EINVAL, as a fd that is no
 * syncobj is on Linux. */
#define R5_SYNC_ALIASES 64

typedef struct {
	int			fd;
	uint32_t	handle;
	uint32_t	extra;		/* handles beyond the first; 0 is a free row */
} r5_sync_alias;

static r5_sync_alias sSyncAliases[R5_SYNC_ALIASES];


static int
r5_sync_export_opaque(int fd, uint32_t handle, int32_t *out)
{
	r5_share_fd *row;
	r5_stand_in in;
	uint64_t key;
	uint64_t point;
	key = r5_device_key(fd);
	if (r5_share_local_fd(DRM_CLOEXEC, &in) != 0)
		return -1;
	/* Review of boot i7d: the check and the row under sShareLock, which
	 * r5_sync_destroy() holds across SYNCOBJ_DESTROY, so the handle is not
	 * destroyed (and given to a new syncobj) in between. QUERY does not
	 * wait. Linux: an unknown handle is EINVAL here. */
	pthread_mutex_lock(&sShareLock);
	if (r5_sync_call(fd, R5_GPU_SYNCOBJ_QUERY, handle, 0, 0, 0, &point) != 0) {
		pthread_mutex_unlock(&sShareLock);
		r5_share_local_close(&in);
		return r5_fail(EINVAL);
	}
	row = r5_share_fd_new(&in);
	if (row != NULL) {
		row->state = R5_FD_SYNCOBJ;
		row->device_fd = fd;
		row->handle = handle;
		row->device_key = key;
	}
	pthread_mutex_unlock(&sShareLock);
	if (row == NULL) {
		r5_share_local_close(&in);
		return r5_fail(ENOMEM);
	}
	R5_DETAIL("export syncobj handle %u", handle);
	*out = in.fd;
	return 0;
}


static int
r5_sync_import_opaque(int fd, int32_t syncFd, uint32_t *handle)
{
	r5_share_fd *row;
	r5_sync_alias *alias = NULL;
	r5_sync_alias *freeRow = NULL;
	uint64_t key;
	uint64_t point;
	uint32_t found;
	int i;
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_find(syncFd);
	if (row == NULL || row->state != R5_FD_SYNCOBJ || row->device_fd != fd) {
		pthread_mutex_unlock(&sShareLock);
		return r5_fail(EINVAL);
	}
	found = row->handle;
	key = row->device_key;
	pthread_mutex_unlock(&sShareLock);
	if (key != 0 && r5_device_key(fd) != key)
		return r5_fail(EINVAL);
	/* Review of boot i7d: the handle is checked and counted under one
	 * hold of sShareLock, which r5_sync_destroy() holds across
	 * SYNCOBJ_DESTROY; the row is looked up again, as a destroy in
	 * between clears its handle. */
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_find(syncFd);
	if (row == NULL || row->state != R5_FD_SYNCOBJ || row->device_fd != fd
		|| row->handle != found || found == 0
		|| r5_sync_call(fd, R5_GPU_SYNCOBJ_QUERY, found, 0, 0, 0, &point) != 0) {
		pthread_mutex_unlock(&sShareLock);
		return r5_fail(EINVAL);
	}
	for (i = 0; i < R5_SYNC_ALIASES && alias == NULL; i++) {
		if (sSyncAliases[i].extra != 0 && sSyncAliases[i].fd == fd
			&& sSyncAliases[i].handle == found)
			alias = &sSyncAliases[i];
		else if (sSyncAliases[i].extra == 0 && freeRow == NULL)
			freeRow = &sSyncAliases[i];
	}
	if (alias == NULL && freeRow != NULL) {
		alias = freeRow;
		alias->fd = fd;
		alias->handle = found;
	}
	if (alias != NULL)
		alias->extra++;
	pthread_mutex_unlock(&sShareLock);
	if (alias == NULL)
		return r5_fail(ENOMEM);
	R5_DETAIL("import syncobj fd %d handle %u", syncFd, found);
	*handle = found;
	return 0;
}


/* DRM_IOCTL_SYNCOBJ_DESTROY. A handle that FD_TO_HANDLE gave a second
 * time only drops that count. */
static int
r5_sync_destroy(int fd, uint32_t handle)
{
	int i;
	pthread_mutex_lock(&sShareLock);
	for (i = 0; i < R5_SYNC_ALIASES; i++) {
		if (sSyncAliases[i].extra != 0 && sSyncAliases[i].fd == fd
			&& sSyncAliases[i].handle == handle) {
			sSyncAliases[i].extra--;
			pthread_mutex_unlock(&sShareLock);
			return 0;
		}
	}
	/* Review of boot i7d: SYNCOBJ_DESTROY and the clear below under the
	 * same hold of sShareLock (DESTROY does not wait). Let go in between,
	 * a SYNCOBJ_CREATE and an export on another thread got the same
	 * number, and this clear then cut that new opaque fd off; an import
	 * in between counted a handle that was gone. */
	if (r5_sync_one(fd, R5_GPU_SYNCOBJ_DESTROY, handle, 0, 0, 0) != 0) {
		int err = errno;
		pthread_mutex_unlock(&sShareLock);
		errno = err;
		return -1;
	}
	/* The kernel may give this handle number to a new syncobj: an opaque
	 * fd of the old one must not bring that one back. */
	for (i = 0; i < R5_SHARE_FDS; i++) {
		if (sShareFds[i].state == R5_FD_SYNCOBJ && sShareFds[i].device_fd == fd
			&& sShareFds[i].handle == handle)
			sShareFds[i].handle = 0;
	}
	pthread_mutex_unlock(&sShareLock);
	return 0;
}


/* DRM_IOCTL_VERSION: a new device file on this number. The syncobjs of
 * the old one are gone. */
static void
r5_sync_forget(int fd)
{
	int i;
	pthread_mutex_lock(&sShareLock);
	for (i = 0; i < R5_SYNC_ALIASES; i++) {
		if (sSyncAliases[i].fd == fd)
			sSyncAliases[i].extra = 0;
	}
	for (i = 0; i < R5_SHARE_FDS; i++) {
		if (sShareFds[i].state == R5_FD_SYNCOBJ && sShareFds[i].device_fd == fd)
			sShareFds[i].handle = 0;
	}
	pthread_mutex_unlock(&sShareLock);
}


static int
r5_sync_handle_to_fd(int fd, struct drm_syncobj_handle *args)
{
	uint32_t valid = DRM_SYNCOBJ_HANDLE_TO_FD_FLAGS_EXPORT_SYNC_FILE
		| DRM_SYNCOBJ_HANDLE_TO_FD_FLAGS_TIMELINE;
	uint64_t point = 0;
	if (args->pad != 0 || (args->flags & ~valid) != 0)
		return r5_fail(EINVAL);
	if ((args->flags & DRM_SYNCOBJ_HANDLE_TO_FD_FLAGS_TIMELINE) != 0)
		point = args->point;
	if ((args->flags & DRM_SYNCOBJ_HANDLE_TO_FD_FLAGS_EXPORT_SYNC_FILE) != 0)
		return r5_sync_export_file(fd, args->handle, point, &args->fd);
	if (args->point != 0)
		return r5_fail(EINVAL);
	return r5_sync_export_opaque(fd, args->handle, &args->fd);
}


static int
r5_sync_fd_to_handle(int fd, struct drm_syncobj_handle *args)
{
	uint32_t valid = DRM_SYNCOBJ_FD_TO_HANDLE_FLAGS_IMPORT_SYNC_FILE
		| DRM_SYNCOBJ_FD_TO_HANDLE_FLAGS_TIMELINE;
	uint64_t point = 0;
	if (args->pad != 0 || (args->flags & ~valid) != 0)
		return r5_fail(EINVAL);
	if ((args->flags & DRM_SYNCOBJ_FD_TO_HANDLE_FLAGS_TIMELINE) != 0)
		point = args->point;
	if ((args->flags & DRM_SYNCOBJ_FD_TO_HANDLE_FLAGS_IMPORT_SYNC_FILE) != 0)
		return r5_sync_import_file(fd, args->fd, args->handle, point);
	if (args->point != 0)
		return r5_fail(EINVAL);
	return r5_sync_import_opaque(fd, args->fd, &args->handle);
}


static int
r5_dma_buf_ioctl(int fd, unsigned long request, void *arg)
{
	r5_dma_buf_sync_file *sync = arg;
	unsigned nr = R5_IOC_NR(request);
	r5_share_fd *row;
	uint32_t rw = R5_DMA_BUF_SYNC_READ | R5_DMA_BUF_SYNC_WRITE;
	if (nr != R5_DMA_BUF_EXPORT_SYNC_FILE && nr != R5_DMA_BUF_IMPORT_SYNC_FILE)
		return r5_fail(ENOTTY);
	if ((sync->flags & ~rw) != 0 || (sync->flags & rw) == 0)
		return r5_fail(EINVAL);
	if (nr == R5_DMA_BUF_EXPORT_SYNC_FILE) {
		int deviceFd = -1;
		pthread_mutex_lock(&sShareLock);
		row = r5_share_fd_find(fd);
		if (row == NULL || (row->state != R5_FD_EXPORT
				&& row->state != R5_FD_IMPORT && row->state != R5_FD_IMPORTED)) {
			pthread_mutex_unlock(&sShareLock);
			return r5_fail(ENOTTY);
		}
		if (row->state != R5_FD_IMPORT)
			deviceFd = row->device_fd;
		pthread_mutex_unlock(&sShareLock);
		R5_DETAIL("export sync file of fd %d", fd);
		{
			/* A sync file has one number. With jobs on two rings, the
			 * lower one is waited for here, as an import waits. */
			uint64_t last = 0;
			uint64_t other = 0;
			if (deviceFd >= 0) {
				last = r5_fd_last_submit(deviceFd);
				other = r5_fd_last_other(deviceFd);
			}
			if (last != 0 && other != 0) {
				uint64_t lower = last < other ? last : other;
				if (r5_sync_file_wait(deviceFd, lower, 0) != 0)
					return -1;
			}
			return r5_sync_file_new(deviceFd, last > other ? last : other,
				&sync->fd);
		}
	}
	pthread_mutex_lock(&sShareLock);
	row = r5_share_fd_find(fd);
	if (row == NULL || (row->state != R5_FD_EXPORT
			&& row->state != R5_FD_IMPORT && row->state != R5_FD_IMPORTED)) {
		pthread_mutex_unlock(&sShareLock);
		return r5_fail(ENOTTY);
	}
	pthread_mutex_unlock(&sShareLock);
	R5_DETAIL("import sync file %d into fd %d", sync->fd, fd);
	return r5_drm_sync_file_wait(sync->fd);
}


int
r5_drm_ioctl(int fd, unsigned long request, void *arg, size_t size)
{
	sIoctlRequest = request;
	sIoctlName = r5_ioctl_name(R5_IOC_NR(request));
	sIoctlDetail[0] = '\0';
	sIoctlQuiet = 0;
	return r5_ioctl_done(r5_drm_ioctl_body(fd, request, arg, size));
}


static int
r5_drm_ioctl_body(int fd, unsigned long request, void *arg, size_t size)
{
	unsigned nr = R5_IOC_NR(request);
	if (arg == NULL)
		return r5_fail(EINVAL);
	if (R5_IOC_TYPE(request) == R5_DMA_BUF_TYPE) {
		sIoctlName = "DMA_BUF_IOCTL";
		return r5_dma_buf_ioctl(fd, request, arg);
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_VERSION))
		r5_fd_vendor_forget(fd);
	if (r5_fd_vendor(fd) == R5_VENDOR_OTHER_API)
		return r5_fail(ENODEV);
	if (r5_fd_vendor(fd) == R5_GPU_VENDOR_INTEL) {
		int ret;
		/* The AMDGPU names of r5_ioctl_name() are wrong here; the front
		 * end names its own calls. */
		if (nr >= DRM_COMMAND_BASE && nr < DRM_COMMAND_END)
			sIoctlName = "DRM_IOCTL_I915";
		ret = r5_i915_ioctl(fd, request, arg, size);
		if (ret != R5_DRM_PASS)
			return ret;
	} else if (r5_fd_vendor(fd) == R5_VENDOR_INTEL_XE) {
		int ret = r5_xe_ioctl(fd, request, arg, size);
		if (ret != R5_DRM_PASS)
			return ret;
	}
	return r5_drm_ioctl_common(fd, request, arg, size);
}


int
r5_drm_ioctl_common(int fd, unsigned long request, void *arg, size_t size)
{
	unsigned nr = R5_IOC_NR(request);
	(void)size;
	if (arg == NULL)
		return r5_fail(EINVAL);
	if (nr == R5_IOC_NR(DRM_IOCTL_VERSION)) {
		/* A new device on this fd number starts here: ask for its
		 * fence block at the next wait. */
		r5_fence_recheck(fd);
		r5_sync_forget(fd);
		return r5_version(arg, r5_fd_vendor(fd));
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_GET_CAP))
		return r5_get_cap(arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_GET_CLIENT)) {
		struct drm_client *client = arg;
		client->auth = 0;
		return 0;
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_GEM_CLOSE))
		return r5_gem_close(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_CREATE))
		return r5_sync_create(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_DESTROY)) {
		struct drm_syncobj_destroy *destroy = arg;
		if (destroy->pad != 0)
			return r5_fail(EINVAL);
		return r5_sync_destroy(fd, destroy->handle);
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_RESET) || nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_SIGNAL)) {
		struct drm_syncobj_array *list = arg;
		uint32_t *handles = (uint32_t *)(uintptr_t)list->handles;
		uint32_t i;
		unsigned long op = nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_RESET)
			? R5_GPU_SYNCOBJ_RESET : R5_GPU_SYNCOBJ_SIGNAL;
		if (handles == NULL)
			return r5_fail(EINVAL);
		if (list->count_handles > 1) {
			r5_gpu_syncobj_batch batch;
			memset(&batch, 0, sizeof(batch));
			batch.size = (uint32_t)sizeof(batch);
			batch.version = 1;
			batch.op = op == R5_GPU_SYNCOBJ_RESET
				? R5_GPU_SYNCOBJ_OP_RESET : R5_GPU_SYNCOBJ_OP_SIGNAL;
			batch.flags = op == R5_GPU_SYNCOBJ_SIGNAL ? R5_GPU_SYNCOBJ_BINARY : 0;
			batch.count = list->count_handles;
			batch.handles = list->handles;
			if (r5_call(fd, R5_GPU_SYNCOBJ_BATCH, &batch, sizeof(batch)) == 0)
				return 0;
			if (errno != ENOSYS
#if defined(__HAIKU__)
				&& errno != B_UNSUPPORTED
#endif
				)
				return -1;
		}
		for (i = 0; i < list->count_handles; i++) {
			uint32_t flags = op == R5_GPU_SYNCOBJ_SIGNAL ? R5_GPU_SYNCOBJ_BINARY : 0;
			if (r5_sync_one(fd, op, handles[i], 0, flags, 0) != 0)
				return -1;
		}
		return 0;
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_WAIT)) {
		struct drm_syncobj_wait *wait = arg;
		uint32_t *handles = (uint32_t *)(uintptr_t)wait->handles;
		if (handles == NULL)
			return r5_fail(EINVAL);
		if (r5_sync_wait(fd, handles, NULL, wait->count_handles, wait->flags,
			1, wait->timeout_nsec, &wait->first_signaled) != 0)
			return -1;
		return 0;
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_TIMELINE_WAIT)) {
		struct drm_syncobj_timeline_wait *wait = arg;
		uint32_t *handles = (uint32_t *)(uintptr_t)wait->handles;
		uint64_t *points = (uint64_t *)(uintptr_t)wait->points;
		if (handles == NULL || points == NULL)
			return r5_fail(EINVAL);
		if (r5_sync_wait(fd, handles, points, wait->count_handles, wait->flags,
			0, wait->timeout_nsec, &wait->first_signaled) != 0)
			return -1;
		return 0;
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_TIMELINE_SIGNAL)) {
		struct drm_syncobj_timeline_array *list = arg;
		uint32_t *handles = (uint32_t *)(uintptr_t)list->handles;
		uint64_t *points = (uint64_t *)(uintptr_t)list->points;
		uint32_t i;
		if (handles == NULL || points == NULL)
			return r5_fail(EINVAL);
		if (list->count_handles > 1) {
			r5_gpu_syncobj_batch batch;
			memset(&batch, 0, sizeof(batch));
			batch.size = (uint32_t)sizeof(batch);
			batch.version = 1;
			batch.op = R5_GPU_SYNCOBJ_OP_SIGNAL;
			batch.flags = 0;
			batch.count = list->count_handles;
			batch.handles = list->handles;
			batch.points = list->points;
			if (r5_call(fd, R5_GPU_SYNCOBJ_BATCH, &batch, sizeof(batch)) == 0)
				return 0;
			if (errno != ENOSYS
#if defined(__HAIKU__)
				&& errno != B_UNSUPPORTED
#endif
				)
				return -1;
		}
		for (i = 0; i < list->count_handles; i++) {
			if (r5_sync_one(fd, R5_GPU_SYNCOBJ_SIGNAL, handles[i], points[i], 0, 0) != 0)
				return -1;
		}
		return 0;
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_QUERY)) {
		struct drm_syncobj_timeline_array *list = arg;
		uint32_t *handles = (uint32_t *)(uintptr_t)list->handles;
		uint64_t *points = (uint64_t *)(uintptr_t)list->points;
		uint32_t i;
		if (handles == NULL || points == NULL)
			return r5_fail(EINVAL);
		if (list->count_handles > 0 && list->count_handles <= R5_GPU_FENCE_SLOTS) {
			r5_gpu_fence_slot slots[R5_GPU_FENCE_SLOTS];
			if (r5_fence_snapshot(fd, handles, list->count_handles, slots, NULL)) {
				int all = 1;
				for (i = 0; i < list->count_handles; i++) {
					if ((slots[i].flags & R5_GPU_FENCE_SLOT_LIVE) == 0)
						all = 0;
				}
				if (all) {
					/* The kernel's QUERY returns the point, as here. */
					for (i = 0; i < list->count_handles; i++)
						points[i] = slots[i].point;
					R5_FENCE_FAST();
					return 0;
				}
			}
		}
		if (list->count_handles > 1) {
			r5_gpu_syncobj_batch batch;
			memset(&batch, 0, sizeof(batch));
			batch.size = (uint32_t)sizeof(batch);
			batch.version = 1;
			batch.op = R5_GPU_SYNCOBJ_OP_QUERY;
			batch.flags = 0;
			batch.count = list->count_handles;
			batch.handles = list->handles;
			batch.points = list->points;
			if (r5_call(fd, R5_GPU_SYNCOBJ_BATCH, &batch, sizeof(batch)) == 0)
				return 0;
			if (errno != ENOSYS
#if defined(__HAIKU__)
				&& errno != B_UNSUPPORTED
#endif
				)
				return -1;
		}
		for (i = 0; i < list->count_handles; i++) {
			if (r5_sync_call(fd, R5_GPU_SYNCOBJ_QUERY, handles[i], 0, 0, 0,
				&points[i]) != 0)
				return -1;
		}
		return 0;
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD))
		return r5_sync_handle_to_fd(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_FD_TO_HANDLE))
		return r5_sync_fd_to_handle(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_SYNCOBJ_TRANSFER)) {
		struct drm_syncobj_transfer *transfer = arg;
		r5_gpu_syncobj_transfer call;
		if (transfer->pad != 0 || transfer->flags != 0)
			return r5_fail(EINVAL);
		memset(&call, 0, sizeof(call));
		call.size = (uint32_t)sizeof(call);
		call.version = 1;
		call.src_handle = transfer->src_handle;
		call.dst_handle = transfer->dst_handle;
		call.src_point = transfer->src_point;
		call.dst_point = transfer->dst_point;
		if (r5_call(fd, R5_GPU_SYNCOBJ_TRANSFER, &call, sizeof(call)) != 0)
			return -1;
		return 0;
	}
	if (nr == R5_IOC_NR(DRM_IOCTL_PRIME_HANDLE_TO_FD))
		return r5_prime_export(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_PRIME_FD_TO_HANDLE))
		return r5_prime_import(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_GEM_OP))
		return r5_gem_op(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_GEM_METADATA))
		return r5_gem_metadata(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_INFO))
		return r5_amdgpu_info(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_GEM_CREATE))
		return r5_gem_create(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_CTX))
		return r5_ctx(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_GEM_VA))
		return r5_gem_va(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_CS))
		return r5_cs(fd, arg);
	if (nr == R5_IOC_NR(DRM_IOCTL_AMDGPU_WAIT_CS))
		return r5_wait_cs(fd, arg);
	r5_unknown(nr, NULL);
	return r5_fail(ENOSYS);
}


drm_public int
r5_bo_cpu_map(int fd, unsigned int handle, void **cpu, int *area)
{
	r5_gpu_bo bo;
	memset(&bo, 0, sizeof(bo));
	bo.size = (uint32_t)sizeof(bo);
	bo.version = 1;
	bo.handle = handle;
	if (r5_call(fd, R5_GPU_BO_MAP, &bo, sizeof(bo)) != 0) {
		fprintf(stderr, "r5 libdrm: BO_MAP handle %u errno %d\n", handle, errno);
		return r5_neg(errno);
	}
	if (bo.area < 0)
		return r5_neg(ENODEV);
	void *address = r5_area_address(bo.area);
	if (address == NULL)
		return r5_neg(ENOMEM);
	if (area != NULL)
		*area = bo.area;
	*cpu = address;
	return 0;
}


drm_public int
r5_bo_cpu_unmap(int fd, int area)
{
	(void)fd;
	(void)area;
	/* The kernel owns the clone and deletes it when the buffer is
	 * released. Deleting it here would make the next BO_MAP from this
	 * team return an area id that is already gone.
	 */
	return 0;
}


/* The render node programs use, for every vendor (r5_gpu_node.h, docs/
 * LIBR5.md "The R5 DRM library"): its path and its driver's name. 0, or
 * ENOENT without a GPU, or EINVAL. */
drm_public int
r5_drm_render_node(char *path, size_t path_size, char *driver,
	size_t driver_size)
{
	return r5_gpu_render_node(path, path_size, driver, driver_size);
}
