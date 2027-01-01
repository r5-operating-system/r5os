/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */

#include "GPUCopy.h"

#include "GPUCopyBands.h"
#include "GPUNode.h"
#include "RenderingBuffer.h"

#include <r5_gpu.h>

#include <FindDirectory.h>
#include <driver_settings.h>
#include <errno.h>
#include <GraphicsDefs.h>
#include <OS.h>

#include <new>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>
#include <sys/ioctl.h>


class GpuBackBuffer : public RenderingBuffer {
public:
								GpuBackBuffer(uint32 width, uint32 height,
									uint32 bytesPerRow, void* bits);
	virtual						~GpuBackBuffer();

	virtual	status_t			InitCheck() const;
	virtual	color_space			ColorSpace() const;
	virtual	void*				Bits() const;
	virtual	uint32				BytesPerRow() const;
	virtual	uint32				Width() const;
	virtual	uint32				Height() const;

private:
			void*				fBits;
			uint32				fWidth;
			uint32				fHeight;
			uint32				fBytesPerRow;
};


namespace {

int sFd = -1;
bool sLoaded = false;
bool sWant = false;
// The compositor may write the screen's memory, but this copy may not: see
// load_settings().
bool sShareOnly = false;
bool sForceFail = false;
bool sDebug = false;
// GPU performance round 1, A2 and A3: off by default (stick first).
bool sPageFlip = false;
bool sMultiScanout = false;
bool sOff = false;
bool sTookOff = false;
const char* sOffReason = NULL;
char sCompareDetail[192];
bool sLoggedOn = false;
bool sCompared = false;
uint32 sFrame = 0;
void* sBits = NULL;
uint32 sBackHandle = 0;
uint64 sBackVa = 0;
uint64 sBackBytes = 0;
uint32 sIbHandle = 0;
uint64 sIbVa = 0;
void* sIbBits = NULL;
uint32 sScanHandle = 0;
uint64 sScanVa = 0;
uint32 sScanWidth = 0;
uint32 sScanHeight = 0;
uint32 sScanPitch = 0;
const uint32 kIbBytes = 65536;

struct copy_times {
	bigtime_t	samples[128];
	int			count;
	bigtime_t	cpu;
	bigtime_t	window;
};

copy_times sCpuTimes;
copy_times sGpuTimes;

// M11 step 3b: a new back buffer or scanout gives a new generation, so the
// compositor imports again; and the thread whose frame is already on the
// front (decision 4).
uint32 sGeneration = 1;
thread_id sFrontCurrent = -1;
// The scanout and its handle: GPUCopy::Copy (a CopyBackToFront caller) and
// the compositor's thread (ExportForCompositor) both reach them.
pthread_mutex_t sScanLock = PTHREAD_MUTEX_INITIALIZER;


void
off(const char* reason)
{
	if (!sOff) {
		sOff = true;
		sTookOff = true;
		sOffReason = reason;
		fprintf(stderr, "app_server: gpu copy off: %s\n", reason);
		syslog(LOG_INFO, "app_server: gpu copy off: %s\n", reason);
	}
}


/*!	M13 (stick 65): the GPU passed its checks and is release-supported
	(R5_GPU_CAP_AVAILABLE and R5_GPU_CAP_RELEASE). Lost or off is false.
	Asked once per app_server start: the checks run at boot, and a GPU
	lost later is handled by the copy and the compositor themselves.
*/
bool
release_default()
{
	static int32 sRelease = -1;
	int32 known = atomic_get(&sRelease);
	if (known >= 0)
		return known != 0;
	bool release = false;
	int fd = open(GPUNode::Path(), O_RDWR);
	if (fd >= 0) {
		r5_gpu_info info;
		memset(&info, 0, sizeof(info));
		info.size = sizeof(info);
		info.version = 1;
		bool ok = ioctl(fd, R5_GPU_GET_INFO, &info, sizeof(info)) == 0;
		close(fd);
		const uint32 wanted = R5_GPU_CAP_AVAILABLE | R5_GPU_CAP_RELEASE;
		release = ok && (info.capabilities & wanted) == wanted
			&& (info.capabilities & R5_GPU_CAP_LOST) == 0;
	}
	atomic_set(&sRelease, release ? 1 : 0);
	return release;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	The copy and its registers were tested on graphics 9.3 only. Other AMD cards
	can have a render node with the same name (docs/design/GPU-LINUX-CORE.md,
	section 8). The numbers are Mesa's for that generation.
*/
bool
is_graphics_9_3()
{
	const uint32 kFamilyRaven = 142;
	const uint32 kFirstRenoir = 0x91;

	struct {
		r5_gpu_info		info;
		r5_gpu_amd_info	amd;
	} answer;
	memset(&answer, 0, sizeof(answer));
	answer.info.size = sizeof(answer.info);
	answer.info.version = 1;
	int fd = open(GPUNode::Path(), O_RDWR);
	if (fd < 0)
		return false;
	bool ok = ioctl(fd, R5_GPU_GET_INFO, &answer, sizeof(answer)) == 0;
	close(fd);
	return ok && answer.info.vendor_block_size == sizeof(answer.amd)
		&& answer.amd.device.family == kFamilyRaven
		&& answer.amd.device.external_rev >= kFirstRenoir;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Whether the maker's own driver draws on the card. It takes the screen's memory
	out of the caches; R5's own driver for Intel did not, and there the picture was
	damaged (#5649).
*/
bool
is_makers_driver()
{
	r5_gpu_activity activity;
	memset(&activity, 0, sizeof(activity));
	activity.size = sizeof(activity);
	activity.version = R5_GPU_ACTIVITY_VERSION;
	int fd = open(GPUNode::Path(), O_RDWR);
	if (fd < 0)
		return false;
	bool ok = ioctl(fd, R5_GPU_GET_ACTIVITY, &activity, sizeof(activity)) == 0;
	close(fd);
	return ok && activity.driver[0] != '\0';
}
// SPDX-SnippetEnd


void
load_settings()
{
	if (sLoaded)
		return;
	sLoaded = true;
	// M13: on by default on a release-supported GPU (the back buffer for
	// the compositor's scanout). gpu_app_server false turns it off.
	sWant = release_default();
	// Haiku's driver settings parser reads the computer's file,
	// /boot/system/settings/kernel/drivers/<driver> (home layout, 9 Dec
	// 2026), as the GPU driver and the compositor do. app_server is uid 0,
	// and root's own settings are not the computer's.
	// I7 (#5335): the settings of the render node's driver (r5_gpu_node.h).
	// Without the file there is no handle, and each call gives the default.
	void* handle = load_driver_settings(GPUNode::Driver());
	sWant = get_driver_boolean_parameter(handle, "gpu_app_server", sWant,
		sWant);
	sForceFail = get_driver_boolean_parameter(handle,
		"gpu_app_server_fail", false, false);
	sDebug = get_driver_boolean_parameter(handle, "gpu_copy_debug", false,
		false);
	// On by default on a card of the release whose maker's own driver has the screens:
	// AMD since 30 Dec 2026, Intel since 31 Dec. Both were seen on a card.
	const bool screens = GPUNode::IsIntelWithScreens();
	sPageFlip = get_driver_boolean_parameter(handle, "gpu_page_flip",
		release_default() && (GPUNode::IsAmd() || screens), true);
	const bool scanout = get_driver_boolean_parameter(handle,
		"gpu_compositor_scanout", release_default() && screens, true);
	sMultiScanout = get_driver_boolean_parameter(handle, "gpu_multi_scanout",
		false, true);
	const bool refused = !get_driver_boolean_parameter(handle,
		"gpu_app_server", true, true);
	if (handle != NULL)
		unload_driver_settings(handle);
	// I7: the copy is an AMD packet (PM4 DMA_DATA), so on another GPU the
	// CPU copy stays, and the compositor's scanout with it, which imports
	// this back buffer (docs/design/INTEL-GPU-PLAN.md, I7; #5649).
	// With the maker's own driver the compositor can still have both buffers: it
	// copies with Vulkan, which works on every card. On by default where Intel's own
	// driver has the screens; elsewhere only when a setting says so.
	const bool copies = GPUNode::IsAmd() && is_graphics_9_3();
	sShareOnly = !copies && !refused
		&& scanout && is_makers_driver();
	if (sWant && !copies) {
		sWant = false;
		fprintf(stderr, "app_server: gpu copy not on %s: AMD graphics "
			"9.3 only, CPU copy\n", GPUNode::Driver());
		syslog(LOG_INFO, "app_server: gpu copy not on %s: AMD graphics "
			"9.3 only, CPU copy\n", GPUNode::Driver());
	}
}


//!	Whether the buffers here may be used at all.
bool
has_buffers()
{
	return (sWant || sShareOnly) && !sOff;
}


bool
map_bo(uint32* handle, uint64 va, uint64 bytes, uint32 flags, void** cpu)
{
	r5_gpu_bo bo;
	memset(&bo, 0, sizeof(bo));
	bo.size = (uint32)sizeof(bo);
	bo.version = 1;
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = bytes;
	if (ioctl(sFd, R5_GPU_BO_CREATE, &bo, sizeof(bo)) != 0)
		return false;
	uint32 createdHandle = bo.handle;
	area_id mappedArea = -1;
	auto cleanup = [&]() {
		if (mappedArea >= 0)
			delete_area(mappedArea);
		r5_gpu_bo gone;
		memset(&gone, 0, sizeof(gone));
		gone.size = (uint32)sizeof(gone);
		gone.version = 1;
		gone.handle = createdHandle;
		ioctl(sFd, R5_GPU_BO_FREE, &gone, sizeof(gone));
		*handle = 0;
		*cpu = NULL;
	};
	memset(&bo, 0, sizeof(bo));
	bo.size = (uint32)sizeof(bo);
	bo.version = 1;
	bo.handle = createdHandle;
	if (ioctl(sFd, R5_GPU_BO_MAP, &bo, sizeof(bo)) != 0) {
		cleanup();
		return false;
	}
	mappedArea = bo.area;
	area_info info;
	if (get_area_info(mappedArea, &info) != B_OK) {
		cleanup();
		return false;
	}
	r5_gpu_va map;
	memset(&map, 0, sizeof(map));
	map.size = (uint32)sizeof(map);
	map.version = 1;
	map.context = 1;
	map.handle = createdHandle;
	map.gpu_va = va;
	map.map_bytes = (bytes + 4095ull) & ~4095ull;
	map.flags = flags;
	if (ioctl(sFd, R5_GPU_VA_MAP, &map, sizeof(map)) != 0) {
		cleanup();
		return false;
	}
	*handle = createdHandle;
	*cpu = info.address;
	return true;
}


/*!	Gives the back buffer back before a new one is mapped at the same
	address (a mode change): its address range, its CPU mapping and its
	handle. The compose slot is held, so no copy uses it.
*/
void
free_back()
{
	if (sBackHandle == 0)
		return;
	r5_gpu_va unmap;
	memset(&unmap, 0, sizeof(unmap));
	unmap.size = (uint32)sizeof(unmap);
	unmap.version = 1;
	unmap.context = 1;
	unmap.handle = sBackHandle;
	unmap.gpu_va = sBackVa;
	unmap.map_bytes = sBackBytes;
	if (sBackVa != 0)
		ioctl(sFd, R5_GPU_VA_UNMAP, &unmap, sizeof(unmap));
	if (sBits != NULL) {
		area_id area = area_for(sBits);
		if (area >= 0)
			delete_area(area);
	}
	r5_gpu_bo gone;
	memset(&gone, 0, sizeof(gone));
	gone.size = (uint32)sizeof(gone);
	gone.version = 1;
	gone.handle = sBackHandle;
	ioctl(sFd, R5_GPU_BO_FREE, &gone, sizeof(gone));
	sBackHandle = 0;
	sBackVa = 0;
	sBackBytes = 0;
	sBits = NULL;
}


/*!	The scanout for this back buffer: the one already held, or a new one
	from R5_GPU_SCANOUT_BO when the size changed. A new one is a new
	generation.
*/
bool
ensure_scanout_sized(uint32 width, uint32 height, uint32 pitch,
	r5_gpu_scanout* scan)
{
	// pitch 0: any pitch (A3, a desktop back buffer has its own)
	if (sScanHandle != 0 && (sScanWidth != width || sScanHeight != height
			|| (pitch != 0 && sScanPitch != pitch))) {
		r5_gpu_bo gone;
		memset(&gone, 0, sizeof(gone));
		gone.size = (uint32)sizeof(gone);
		gone.version = 1;
		gone.handle = sScanHandle;
		ioctl(sFd, R5_GPU_BO_FREE, &gone, sizeof(gone));
		sScanHandle = 0;
	}
	memset(scan, 0, sizeof(*scan));
	if (sScanHandle == 0) {
		scan->size = (uint32)sizeof(*scan);
		scan->which = R5_GPU_SCANOUT_MAIN;
		if (ioctl(sFd, R5_GPU_SCANOUT_BO, scan, sizeof(*scan)) != 0) {
			off("scanout refused");
			return false;
		}
		sScanHandle = scan->handle;
		sScanVa = scan->gpu_va;
		sScanWidth = scan->width;
		sScanHeight = scan->height;
		sScanPitch = scan->bytes_per_row;
		sGeneration++;
	} else {
		scan->handle = sScanHandle;
		scan->width = sScanWidth;
		scan->height = sScanHeight;
		scan->bytes_per_row = sScanPitch;
		scan->gpu_va = sScanVa;
	}
	return true;
}


bool
ensure_scanout(RenderingBuffer* back, r5_gpu_scanout* scan)
{
	return ensure_scanout_sized(back->Width(), back->Height(),
		back->BytesPerRow(), scan);
}


bool
export_bo(uint32 handle, uint8 token[16])
{
	r5_gpu_bo_export out;
	memset(&out, 0, sizeof(out));
	out.size = (uint32)sizeof(out);
	out.version = 1;
	out.handle = handle;
	out.target = R5_GPU_SHARE_COMPOSITOR;
	if (ioctl(sFd, R5_GPU_BO_EXPORT, &out, sizeof(out)) != 0)
		return false;
	memcpy(token, out.token, sizeof(out.token));
	return true;
}


bool
open_node()
{
	if (sFd >= 0)
		return true;
	if (sOff)
		return false;
	sFd = open(GPUNode::Path(), O_RDWR);
	if (sFd < 0) {
		off("no render node");
		return false;
	}
	/* K14: the sequence numbers of interface 2 are scheduler numbers; a
	 * driver of another major version reads them differently. */
	r5_gpu_info info;
	memset(&info, 0, sizeof(info));
	info.size = sizeof(info);
	info.version = 1;
	if (ioctl(sFd, R5_GPU_GET_INFO, &info, sizeof(info)) != 0
		|| info.api_major != R5_GPU_API_MAJOR) {
		off("gpu interface version");
		close(sFd);
		sFd = -1;
		return false;
	}
	r5_gpu_ctx ctx;
	memset(&ctx, 0, sizeof(ctx));
	ctx.size = (uint32)sizeof(ctx);
	ctx.version = 1;
	if (ioctl(sFd, R5_GPU_CTX_CREATE, &ctx, sizeof(ctx)) != 0) {
		off("no render node");
		close(sFd);
		sFd = -1;
		return false;
	}
	if (!map_bo(&sIbHandle, 0x210000000ull, kIbBytes,
			R5_GPU_VA_READ | R5_GPU_VA_WRITE | R5_GPU_VA_EXEC, &sIbBits)) {
		off("no render node");
		close(sFd);
		sFd = -1;
		return false;
	}
	sIbVa = 0x210000000ull;
	return true;
}


void
note(copy_times* times, bigtime_t microseconds)
{
	if (times->count < 128)
		times->samples[times->count++] = microseconds;
	times->cpu += microseconds;
	if (times->window == 0)
		times->window = system_time();
}


bigtime_t
median_of(const copy_times* times)
{
	if (times->count <= 0)
		return 0;
	bigtime_t sorted[128];
	for (int i = 0; i < times->count; i++)
		sorted[i] = times->samples[i];
	for (int i = 1; i < times->count; i++) {
		bigtime_t value = sorted[i];
		int j = i;
		while (j > 0 && sorted[j - 1] > value) {
			sorted[j] = sorted[j - 1];
			j--;
		}
		sorted[j] = value;
	}
	return sorted[times->count / 2];
}


void
report()
{
	if (!sDebug)
		return;
	bigtime_t start = sCpuTimes.window;
	if (start == 0 || (sGpuTimes.window != 0 && sGpuTimes.window < start))
		start = sGpuTimes.window;
	if (start == 0 || system_time() - start < 10000000)
		return;
	if (sCpuTimes.count > 0) {
		if (sOff) {
			syslog(LOG_INFO, "app_server: copy cpu median %" B_PRId64
				" us cpu %" B_PRId64
				" ms per 10 s, gpu copy off: %s%s%s\n",
				(int64)median_of(&sCpuTimes),
				(int64)(sCpuTimes.cpu / 1000),
				sOffReason != NULL ? sOffReason : "unknown",
				sCompareDetail[0] != '\0' ? " " : "",
				sCompareDetail);
		} else {
			syslog(LOG_INFO, "app_server: copy cpu median %" B_PRId64
				" us cpu %" B_PRId64 " ms per 10 s\n",
				(int64)median_of(&sCpuTimes), (int64)(sCpuTimes.cpu / 1000));
		}
	}
	if (sGpuTimes.count > 0) {
		syslog(LOG_INFO, "app_server: copy gpu median %" B_PRId64
			" us cpu %" B_PRId64 " ms per 10 s\n",
			(int64)median_of(&sGpuTimes), (int64)(sGpuTimes.cpu / 1000));
	}
	if (sCompared)
		syslog(LOG_INFO, "app_server: copy compare ok\n");
	sCpuTimes.count = 0;
	sCpuTimes.cpu = 0;
	sCpuTimes.window = 0;
	sGpuTimes.count = 0;
	sGpuTimes.cpu = 0;
	sGpuTimes.window = 0;
	sCompared = false;
}


void
flush_front(const void* address, size_t bytes)
{
#if defined(__x86_64__)
	uintptr_t start = (uintptr_t)address & ~(uintptr_t)63;
	uintptr_t end = ((uintptr_t)address + bytes + 63u) & ~(uintptr_t)63;
	for (uintptr_t line = start; line < end; line += 64)
		asm volatile("clflush (%0)" :: "r"((void*)line) : "memory");
	asm volatile("sfence" ::: "memory");
#else
	(void)address;
	(void)bytes;
#endif
}


void
note_mismatch(uint32 y, uint32 byte, const uint8* back, const uint8* front,
	uint32 rowBytes, int32 left, int32 top, int32 right, int32 bottom)
{
	uint32 n = 0;
	if (byte < rowBytes)
		n = rowBytes - byte;
	if (n > 8u)
		n = 8u;
	int used = snprintf(sCompareDetail, sizeof(sCompareDetail),
		"at %" B_PRIu32 " byte %" B_PRIu32 " back", y, byte);
	if (used < 0 || (size_t)used >= sizeof(sCompareDetail)) {
		sCompareDetail[0] = '\0';
		return;
	}
	for (uint32 i = 0; i < n && (size_t)used + 3 < sizeof(sCompareDetail); i++)
		used += snprintf(sCompareDetail + used, sizeof(sCompareDetail) - used,
			" %02x", back[byte + i]);
	if ((size_t)used + 7 < sizeof(sCompareDetail))
		used += snprintf(sCompareDetail + used, sizeof(sCompareDetail) - used,
			" front");
	for (uint32 i = 0; i < n && (size_t)used + 3 < sizeof(sCompareDetail); i++)
		used += snprintf(sCompareDetail + used, sizeof(sCompareDetail) - used,
			" %02x", front[byte + i]);
	if ((size_t)used + 16 < sizeof(sCompareDetail)) {
		snprintf(sCompareDetail + used, sizeof(sCompareDetail) - used,
			" in rect %" B_PRId32 ",%" B_PRId32 "-%" B_PRId32 ",%" B_PRId32,
			left, top, right, bottom);
	}
}


bool
same_picture(RenderingBuffer* back, RenderingBuffer* front,
	const BRegion& region)
{
	const uint8* src = (const uint8*)back->Bits();
	const uint8* dst = (const uint8*)front->Bits();
	uint32 pitch = back->BytesPerRow();
	uint32 rowBytes = back->Width() * 4u;
	if (src == NULL || dst == NULL || front->BytesPerRow() != pitch
		|| rowBytes == 0 || rowBytes > pitch)
		return false;
	int rects = region.CountRects();
	for (int i = 0; i < rects; i++) {
		clipping_rect rect = region.RectAtInt(i);
		int32 left = rect.left;
		int32 right = rect.right;
		int32 top = rect.top;
		int32 bottom = rect.bottom;
		if (left < 0)
			left = 0;
		if (top < 0)
			top = 0;
		if (right >= (int32)back->Width())
			right = (int32)back->Width() - 1;
		if (bottom >= (int32)back->Height())
			bottom = (int32)back->Height() - 1;
		if (left > right || top > bottom)
			continue;
		uint32 byte0 = (uint32)left * 4u;
		uint32 span = (uint32)(right - left + 1) * 4u;
		if (byte0 >= rowBytes || span > rowBytes - byte0)
			continue;
		for (int32 y = top; y <= bottom; y++) {
			size_t offset = (size_t)y * pitch + byte0;
			const uint8* srcRow = src + offset;
			const uint8* dstRow = dst + offset;
			flush_front(dstRow, span);
			if (memcmp(srcRow, dstRow, span) != 0) {
				uint32 byte = 0;
				while (byte < span && srcRow[byte] == dstRow[byte])
					byte++;
				note_mismatch((uint32)y, byte0 + byte, src + (size_t)y * pitch,
					dst + (size_t)y * pitch, rowBytes, rect.left, rect.top,
					rect.right, rect.bottom);
				return false;
			}
		}
	}
	return true;
}

} // namespace


GpuBackBuffer::GpuBackBuffer(uint32 width, uint32 height,
	uint32 bytesPerRow, void* bits)
	:
	fBits(bits),
	fWidth(width),
	fHeight(height),
	fBytesPerRow(bytesPerRow)
{
}


GpuBackBuffer::~GpuBackBuffer()
{
}


status_t
GpuBackBuffer::InitCheck() const
{
	return fBits != NULL ? B_OK : B_NO_INIT;
}


color_space
GpuBackBuffer::ColorSpace() const
{
	return B_RGBA32;
}


void*
GpuBackBuffer::Bits() const
{
	return fBits;
}


uint32
GpuBackBuffer::BytesPerRow() const
{
	return fBytesPerRow;
}


uint32
GpuBackBuffer::Width() const
{
	return fWidth;
}


uint32
GpuBackBuffer::Height() const
{
	return fHeight;
}


RenderingBuffer*
GPUCopy::BackBuffer(uint32 width, uint32 height, uint32 bytesPerRow)
{
	load_settings();
	// A new back buffer, or none, is always a new generation: the compositor
	// must not keep importing the one from before a mode change.
	sGeneration++;
	if (sFd >= 0)
		free_back();
	if (!has_buffers() || width == 0 || height == 0)
		return NULL;
	if (bytesPerRow < width * 4u || (bytesPerRow & 3u) != 0) {
		off("pitch");
		return NULL;
	}
	uint64 bytes = (uint64)bytesPerRow * height;
	if (bytes > 64ull * 1024ull * 1024ull) {
		off("submit");
		return NULL;
	}
	if (!open_node())
		return NULL;
	void* bits = NULL;
	if (!map_bo(&sBackHandle, 0x200000000ull, bytes,
			R5_GPU_VA_READ | R5_GPU_VA_WRITE, &bits)) {
		off("submit");
		return NULL;
	}
	sBits = bits;
	sBackVa = 0x200000000ull;
	sBackBytes = (bytes + 4095ull) & ~4095ull;
	memset(bits, 255, (size_t)bytes);
	return new(std::nothrow) GpuBackBuffer(width, height, bytesPerRow, bits);
}


bool
GPUCopy::TookOff()
{
	if (!sTookOff)
		return false;
	sTookOff = false;
	return true;
}


bool
GPUCopy::Copy(const BRegion& region, RenderingBuffer* back,
	RenderingBuffer* front, clipping_rect* bandBounds)
{
	if (bandBounds != NULL) {
		bandBounds->left = 0;
		bandBounds->top = 0;
		bandBounds->right = -1;
		bandBounds->bottom = -1;
	}
	load_settings();
	if (!sWant || sOff || back == NULL || front == NULL)
		return false;
	if (back->Bits() != sBits || sFd < 0)
		return false;
	color_space space = front->ColorSpace();
	if (space != B_RGB32 && space != B_RGBA32) {
		off("format");
		return false;
	}
	if (front->BytesPerRow() != back->BytesPerRow()
		|| front->Width() != back->Width()
		|| front->Height() != back->Height()) {
		off("pitch");
		return false;
	}
	int rects = region.CountRects();
	if (rects > 256)
		return false;
	r5_copy_rows rows[256];
	for (int i = 0; i < rects; i++) {
		clipping_rect rect = region.RectAtInt(i);
		rows[i].top = rect.top;
		rows[i].bottom = rect.bottom;
	}
	r5_copy_band bands[64];
	int bandCount = r5_copy_bands(rows, rects, (int)back->Height(), bands, 64);
	if (bandCount < 0)
		return false;
	if (bandCount == 0)
		return true;
	r5_gpu_scanout scan;
	pthread_mutex_lock(&sScanLock);
	bool scanOk = ensure_scanout(back, &scan);
	pthread_mutex_unlock(&sScanLock);
	if (!scanOk)
		return false;
	if (scan.bytes_per_row != back->BytesPerRow()
		|| scan.width != back->Width() || scan.height != back->Height()) {
		off("pitch");
		return false;
	}
	int words = r5_copy_bands_pm4(bands, bandCount, back->BytesPerRow(),
		sBackVa, scan.gpu_va, (uint32*)sIbBits, (int)(kIbBytes / 4));
	if (words < 0) {
		off("submit");
		return false;
	}
	// AMD's own driver only takes a multiple of 8 words (Linux 7.3
	// amdgpu_kms.c, ib_size_alignment 32). This is a NOP of one word.
	while (words % 8 != 0)
		((uint32*)sIbBits)[words++] = 0xffff1000;
	if (sForceFail) {
		off("forced failure");
		return false;
	}
	r5_gpu_ib ib;
	memset(&ib, 0, sizeof(ib));
	ib.gpu_va = sIbVa;
	ib.dwords = (uint32)words;
	r5_gpu_cs cs;
	memset(&cs, 0, sizeof(cs));
	cs.size = (uint32)sizeof(cs);
	cs.version = R5_GPU_SEQUENCE_VERSION;
	cs.context = 1;
	cs.ib_count = 1;
	cs.ibs = (uint64)(addr_t)&ib;
	bigtime_t started = system_time();
	if (ioctl(sFd, R5_GPU_CS_SUBMIT, &cs, sizeof(cs)) != 0) {
		off("submit");
		return false;
	}
	r5_gpu_fence fence;
	memset(&fence, 0, sizeof(fence));
	fence.size = (uint32)sizeof(fence);
	fence.version = R5_GPU_SEQUENCE_VERSION;
	fence.sequence = cs.sequence;
	fence.timeout_us = 100000;
	if (ioctl(sFd, R5_GPU_FENCE_WAIT, &fence, sizeof(fence)) != 0) {
		off("fence timeout");
		return false;
	}
	note(&sGpuTimes, system_time() - started);
	if (sDebug) {
		sFrame++;
		if (sFrame == 1 || sFrame % 100u == 0) {
			if (!same_picture(back, front, region)) {
				syslog(LOG_INFO, "app_server: copy compare MISMATCH %s\n",
					sCompareDetail);
				off("compare");
				return false;
			}
			sCompared = true;
		}
	}
	report();
	if (!sLoggedOn) {
		sLoggedOn = true;
		syslog(LOG_INFO, "app_server: gpu copy on scanout %" B_PRIu32
			"x%" B_PRIu32 " pitch %" B_PRIu32 "\n",
			scan.width, scan.height, scan.bytes_per_row);
	}
	if (bandBounds != NULL && back->Width() > 0) {
		int32 top = (int32)bands[0].y;
		int32 bottom = top + (int32)bands[0].rows - 1;
		for (int i = 1; i < bandCount; i++) {
			int32 bandTop = (int32)bands[i].y;
			int32 bandBottom = bandTop + (int32)bands[i].rows - 1;
			if (bandTop < top)
				top = bandTop;
			if (bandBottom > bottom)
				bottom = bandBottom;
		}
		bandBounds->left = 0;
		bandBounds->top = top;
		bandBounds->right = (int32)back->Width() - 1;
		bandBounds->bottom = bottom;
	}
	return true;
}


bool
GPUCopy::ExportForCompositor(RenderingBuffer* back, uint8 backToken[16],
	uint8 scanToken[16], uint32* scanPitch, uint32* generation)
{
	load_settings();
	if (!has_buffers() || back == NULL || back->Bits() != sBits || sFd < 0
		|| sBackHandle == 0)
		return false;
	r5_gpu_scanout scan;
	pthread_mutex_lock(&sScanLock);
	bool ok = ensure_scanout(back, &scan)
		&& scan.width == back->Width() && scan.height == back->Height()
		&& export_bo(sBackHandle, backToken) && export_bo(sScanHandle, scanToken);
	if (ok) {
		*scanPitch = scan.bytes_per_row;
		*generation = sGeneration;
	}
	pthread_mutex_unlock(&sScanLock);
	return ok;
}


void
GPUCopy::FrameBufferGone()
{
	pthread_mutex_lock(&sScanLock);
	if (sScanHandle != 0 && sFd >= 0) {
		r5_gpu_bo gone;
		memset(&gone, 0, sizeof(gone));
		gone.size = (uint32)sizeof(gone);
		gone.version = 1;
		gone.handle = sScanHandle;
		ioctl(sFd, R5_GPU_BO_FREE, &gone, sizeof(gone));
	}
	sScanHandle = 0;
	sGeneration++;
	pthread_mutex_unlock(&sScanLock);
}


bool
GPUCopy::ExportDesktopForCompositor(RenderingBuffer* back, uint32 mainWidth,
	uint32 mainHeight, uint8 backToken[16], uint8 scanToken[16],
	uint32* scanPitch, uint32* generation)
{
	load_settings();
	if (!has_buffers() || back == NULL || back->Bits() != sBits || sFd < 0
		|| sBackHandle == 0 || mainWidth > back->Width()
		|| mainHeight > back->Height())
		return false;
	r5_gpu_scanout scan;
	pthread_mutex_lock(&sScanLock);
	bool ok = ensure_scanout_sized(mainWidth, mainHeight, 0, &scan)
		&& scan.width == mainWidth && scan.height == mainHeight
		&& export_bo(sBackHandle, backToken)
		&& export_bo(sScanHandle, scanToken);
	if (ok) {
		*scanPitch = scan.bytes_per_row;
		*generation = sGeneration;
	}
	pthread_mutex_unlock(&sScanLock);
	return ok;
}


bool
GPUCopy::NewScanout(uint32 width, uint32 height, uint32 bytesPerRow,
	bool cpu, Scanout* scanout, bool deep, bool always)
{
	load_settings();
	memset(scanout, 0, sizeof(*scanout));
	scanout->area = -1;
	if (!has_buffers() && !always)
		return false;
	pthread_mutex_lock(&sScanLock);
	if (!open_node()) {
		pthread_mutex_unlock(&sScanLock);
		return false;
	}
	r5_gpu_scanout scan;
	memset(&scan, 0, sizeof(scan));
	scan.size = (uint32)sizeof(scan);
	scan.which = R5_GPU_SCANOUT_NEW;
	scan.width = width;
	scan.height = height;
	scan.bytes_per_row = bytesPerRow;
	scan.format = deep ? R5_GPU_SCANOUT_RGB10 : (uint32)B_RGB32;
	int result = ioctl(sFd, R5_GPU_SCANOUT_BO, &scan, sizeof(scan));
	int error = errno;
	pthread_mutex_unlock(&sScanLock);
	if (result != 0) {
		// Once: a size or pitch the kernel refuses, or a full VRAM.
		static bool sLogged = false;
		if (!sLogged) {
			sLogged = true;
			syslog(LOG_INFO, "app_server: scanout buffer %" B_PRIu32 "x%"
				B_PRIu32 " pitch %" B_PRIu32 " refused: %s\n", width, height,
				bytesPerRow, strerror(error));
		}
		return false;
	}
	scanout->handle = scan.handle;
	scanout->width = width;
	scanout->height = height;
	scanout->bytesPerRow = bytesPerRow;
	scanout->displayOffset = scan.display_offset;
	scanout->bytes = scan.bytes;
	if (deep && scan.format != R5_GPU_SCANOUT_RGB10) {
		// a driver that does not know the format gives an ordinary one
		FreeScanout(scanout);
		return false;
	}
	if (cpu) {
		r5_gpu_bo bo;
		memset(&bo, 0, sizeof(bo));
		bo.size = (uint32)sizeof(bo);
		bo.version = 1;
		bo.handle = scan.handle;
		area_info info;
		if (ioctl(sFd, R5_GPU_BO_MAP, &bo, sizeof(bo)) != 0
			|| get_area_info(bo.area, &info) != B_OK) {
			FreeScanout(scanout);
			return false;
		}
		scanout->area = bo.area;
		scanout->bits = info.address;
	}
	return true;
}


void
GPUCopy::FreeScanout(Scanout* scanout)
{
	if (scanout == NULL || scanout->handle == 0 || sFd < 0)
		return;
	if (scanout->area >= 0)
		delete_area(scanout->area);
	r5_gpu_bo gone;
	memset(&gone, 0, sizeof(gone));
	gone.size = (uint32)sizeof(gone);
	gone.version = 1;
	gone.handle = scanout->handle;
	ioctl(sFd, R5_GPU_BO_FREE, &gone, sizeof(gone));
	memset(scanout, 0, sizeof(*scanout));
	scanout->area = -1;
}


bool
GPUCopy::ExportScanout(const Scanout& scanout, uint8 token[16])
{
	if (scanout.handle == 0 || sFd < 0)
		return false;
	pthread_mutex_lock(&sScanLock);
	bool ok = export_bo(scanout.handle, token);
	pthread_mutex_unlock(&sScanLock);
	return ok;
}


bool
GPUCopy::ExportFront(uint32 width, uint32 height, uint32 bytesPerRow,
	uint8 token[16])
{
	load_settings();
	pthread_mutex_lock(&sScanLock);
	r5_gpu_scanout scan;
	bool ok = open_node() && ensure_scanout_sized(width, height, 0, &scan)
		&& scan.width == width && scan.height == height
		&& scan.bytes_per_row == bytesPerRow && export_bo(sScanHandle, token);
	pthread_mutex_unlock(&sScanLock);
	return ok;
}


bool
GPUCopy::SharesOnly()
{
	load_settings();
	return sShareOnly;
}


bool
GPUCopy::PageFlipWanted()
{
	load_settings();
	return sPageFlip;
}


bool
GPUCopy::MultiScanoutWanted()
{
	load_settings();
	return sMultiScanout;
}


uint32
GPUCopy::Generation()
{
	return sGeneration;
}


bool
GPUCopy::ReleaseDefault()
{
	return release_default();
}


void
GPUCopy::SetFrontCurrent(bool current)
{
	sFrontCurrent = current ? find_thread(NULL) : -1;
}


bool
GPUCopy::FrontCurrent()
{
	return sFrontCurrent >= 0 && sFrontCurrent == find_thread(NULL);
}


void
GPUCopy::NoteCpu(bigtime_t microseconds)
{
	load_settings();
	if (!sDebug)
		return;
	note(&sCpuTimes, microseconds);
	report();
}
