/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M11 A1: compose only, with exactly the pixels of the CPU mode. Every
 * window draws into its own buffer (WindowHWInterface). The compose
 * thread copies the damaged parts of the background and of each window,
 * back to front, into a frame with one compute shader, waits for the
 * fence, and puts the frame on the screen through the screen's back
 * buffer and CopyBackToFront: the CPU row copy on Lavapipe, the M8
 * DMA_DATA copy on RADV when gpu_app_server is on.
 */


#include "CompositorPrivate.h"
#include "CompositorScanout.h"

#include "GPUNode.h"
#include "R5ThinLines.h"
#include "ServerBitmap.h"
#include "r5_span_avx.h"


// The earliest mouse move that no damage has answered yet, or 0.
static int64 sInputWhen = 0;


static void
sort_samples(bigtime_t* samples, int32 count)
{
	// insertion sort, as for the compose median: at most 1024 samples,
	// once per report
	for (int32 i = 1; i < count; i++) {
		bigtime_t value = samples[i];
		int32 j = i - 1;
		while (j >= 0 && samples[j] > value) {
			samples[j + 1] = samples[j];
			j--;
		}
		samples[j + 1] = value;
	}
}


struct settings {
	bool	want;
	bool	lavapipe;
	bool	fail;
	bool	forceTimeout;
	bool	debug;
	// #5548: gpu_debug_share
	bool	debugShare;
	// M11 step 3b, decision 4: the frame is the back buffer and one
	// vkCmdCopyBuffer puts it on the scanout. M13 (stick 65): on by
	// default on a release-supported GPU, otherwise opt-in.
	// gpu_compositor_scanout false turns it off.
	bool	scanout;
	// M11 stick: gpu_compositor_zero_copy false, a test switch. Every
	// program keeps the copy path, so the stick can measure both ways in
	// one boot.
	bool	noZeroCopy;
	// M12: Skia draws the windows on the GPU. Off by default until the
	// stick (decision 1); gpu_draw_fail is the test switch of decision 8.
	bool	draw;
	bool	drawFail;
	// 7 Dec 2026: gpu_draw_fail_restart, the restarted device fails too
	bool	drawFailRestart;
	// M12 step 5b: gpu_draw_classic true keeps the classic look;
	// gpu_draw_linear_edges: 0 the default (off), 1 true, 2 false
	bool	drawClassic;
	// 7 Dec 2026 (Skia CPU): gpu_draw_raster false draws windows through
	// Lavapipe as before (test switch only, owner 6 Dec)
	bool	drawRaster;
	bool	noHardwareBlend;
	int		drawLinearEdges;
	// M13 step 3, Lavapipe only, opt-in (0: Mesa's and Skia's defaults):
	// gpu_lavapipe_msaa 1|4 (Skia's sample count for paths),
	// gpu_lavapipe_threads <n> (LP_NUM_THREADS; -1 without the line: 2,
	// 0: Mesa's own count), gpu_lavapipe_vector
	// 128|256 (LP_NATIVE_VECTOR_WIDTH)
	int		lavapipeMsaa;
	bool	noCull;
	int		lavapipeThreads;
	int		lavapipeVector;
	// 6 Dec 2026 (audit 4.4, A4-9): gpu_lavapipe_context_budget and
	// gpu_lavapipe_window_budget, in MB (0: the budgets as before)
	int		lavapipeContextBudget;
	int		lavapipeWindowBudget;
	// GPU perf round 1, I1: gpu_share_wait_us <0..4000>, off (0) by default
	int		shareWaitUs;
	// GPU perf round 1, A6 gpu_rect_compose, A10 gpu_lean_barriers, A9
	// gpu_draw_two_runs (all off by default)
	bool	rectCompose;
	bool	leanBarriers;
	bool	drawTwoRuns;
};


/*!	6 Dec 2026 (audit 3.8): a whole decimal number, or false. */
static bool
settings_int(void* handle, const char* key, int32* _value)
{
	const char* text = get_driver_parameter(handle, key, NULL, NULL);
	if (text == NULL || text[0] == '\0')
		return false;
	char* end;
	long value = strtol(text, &end, 10);
	if (*end != '\0')
		return false;
	*_value = (int32)value;
	return true;
}


/*!	Read the way GPUCopy reads gpu_app_server: the settings of the render
	node's driver (radeon_hd, intel_extreme; I7, #5335).
*/
static void
load_settings(settings& out)
{
	memset(&out, 0, sizeof(out));
	// M13: no gpu_lavapipe_threads line: the R5 default (2)
	out.lavapipeThreads = -1;
	// M13 step 5 (owner, 16 Nov 2026, done 19 Nov 2026): Skia on for
	// RADV and Lavapipe. gpu_draw false turns it off. Safe mode never
	// reaches this: the compositor is not created, and Painter draws.
	out.draw = true;
	// 7 Dec 2026 (Skia CPU, owner 6 Dec): raster on a CPU device
	out.drawRaster = true;
	// On by default (user, 15 Nov 2026): RADV when the GPU passed its
	// checks, Lavapipe otherwise. gpu_compositor false is the opt-out.
	out.want = true;
	out.scanout = GPUCopy::ReleaseDefault();
	// 6 Dec 2026 (audit 3.8): Haiku's driver settings parser, as the
	// radeon_hd driver and SkiaOffscreen read the same file, from the
	// same directory (/boot/system/settings/kernel/drivers since the home
	// layout of 9 Dec 2026). A value is a whole word: "gpu_draw
	// false_extra" is not "false".
	const char* driver = GPUNode::Driver();
	void* handle = load_driver_settings(driver);
	if (handle == NULL) {
		fprintf(stderr, "app_server: %s settings none\n", driver);
		syslog(LOG_INFO, "app_server: %s settings none\n", driver);
		return;
	}
	out.want = get_driver_boolean_parameter(handle, "gpu_compositor",
		out.want, out.want);
	out.lavapipe = get_driver_boolean_parameter(handle,
		"gpu_compositor_lavapipe", false, false);
	out.fail = get_driver_boolean_parameter(handle, "gpu_compositor_fail",
		false, false);
	out.forceTimeout = get_driver_boolean_parameter(handle,
		"gpu_compositor_timeout", false, false);
	out.debug = get_driver_boolean_parameter(handle, "gpu_debug", false,
		false);
	out.debugShare = get_driver_boolean_parameter(handle, "gpu_debug_share",
		false, true);
	// M13 step 3: a test switch for the occlusion culling
	out.noCull = !get_driver_boolean_parameter(handle, "gpu_compositor_cull",
		true, true);
	out.scanout = get_driver_boolean_parameter(handle,
		"gpu_compositor_scanout", out.scanout, out.scanout);
	out.noZeroCopy = !get_driver_boolean_parameter(handle,
		"gpu_compositor_zero_copy", true, true);
	out.draw = get_driver_boolean_parameter(handle, "gpu_draw", out.draw,
		out.draw);
	out.drawFail = get_driver_boolean_parameter(handle, "gpu_draw_fail",
		false, false);
	out.drawFailRestart = get_driver_boolean_parameter(handle,
		"gpu_draw_fail_restart", false, false);
	out.drawClassic = get_driver_boolean_parameter(handle,
		"gpu_draw_classic", false, false);
	out.drawRaster = get_driver_boolean_parameter(handle,
		"gpu_draw_raster", true, true);
	out.noHardwareBlend = !get_driver_boolean_parameter(handle,
		"gpu_draw_hardware_blend", true, true);
	const char* edges = get_driver_parameter(handle, "gpu_draw_linear_edges",
		NULL, NULL);
	if (edges != NULL) {
		if (strcmp(edges, "true") == 0)
			out.drawLinearEdges = 1;
		else if (strcmp(edges, "false") == 0)
			out.drawLinearEdges = 2;
	}
	int32 value;
	if (settings_int(handle, "gpu_lavapipe_msaa", &value)
		&& (value == 1 || value == 4))
		out.lavapipeMsaa = value;
	if (settings_int(handle, "gpu_lavapipe_threads", &value)
		&& value >= 0 && value <= 64)
		out.lavapipeThreads = value;
	if (settings_int(handle, "gpu_lavapipe_vector", &value)
		&& (value == 128 || value == 256))
		out.lavapipeVector = value;
	if (settings_int(handle, "gpu_lavapipe_context_budget", &value)
		&& value >= 16 && value <= 4096)
		out.lavapipeContextBudget = value;
	if (settings_int(handle, "gpu_lavapipe_window_budget", &value)
		&& value >= 4 && value <= 1024)
		out.lavapipeWindowBudget = value;
	if (settings_int(handle, "gpu_share_wait_us", &value)
		&& value >= 0 && value <= 4000)
		out.shareWaitUs = value;
	out.rectCompose = get_driver_boolean_parameter(handle,
		"gpu_rect_compose", false, true);
	out.leanBarriers = get_driver_boolean_parameter(handle,
		"gpu_lean_barriers", false, true);
	out.drawTwoRuns = get_driver_boolean_parameter(handle,
		"gpu_draw_two_runs", false, true);
	unload_driver_settings(handle);
	// load_driver_settings() reads the computer's file (home layout,
	// 9 Dec 2026); the log names it, or says that there is none.
	char path[B_PATH_NAME_LENGTH];
	snprintf(path, sizeof(path), "/boot/system/settings/kernel/drivers/%s",
		driver);
	if (access(path, F_OK) != 0)
		strlcpy(path, "(none)", sizeof(path));
	fprintf(stderr, "app_server: %s settings %s\n", driver, path);
	syslog(LOG_INFO, "app_server: %s settings %s\n", driver, path);
}


/*!	The CPU time of the whole app_server team, user and kernel. */
static bigtime_t
team_cpu_time()
{
	team_usage_info usage;
	if (get_team_usage_info(B_CURRENT_TEAM, B_TEAM_USAGE_SELF, &usage)
			!= B_OK)
		return 0;
	return usage.user_time + usage.kernel_time;
}


/*!	Whether the GPU passed its checks at boot (R5_GPU_CAP_AVAILABLE) and
	is not lost now. The bit decides RADV or Lavapipe, not the settings.
	I7: on a GPU that renders but is not release-supported (Intel), a named
	"gpu_compositor true" in its driver's settings is the development
	override, as gpu_present and gpu_opengl are for the window system and
	OpenGL (docs/GPU-ARCHITECTURE.md).
*/
static bool
gpu_available(uint64* _gttBytes, const char** _reason)
{
	int fd = open(GPUNode::Path(), O_RDWR);
	if (fd < 0) {
		*_reason = "no render node";
		return false;
	}
	r5_gpu_info info;
	memset(&info, 0, sizeof(info));
	info.size = sizeof(info);
	info.version = 1;
	bool ok = ioctl(fd, R5_GPU_GET_INFO, &info, sizeof(info)) == 0;
	close(fd);
	if (!ok) {
		*_reason = "no gpu info";
		return false;
	}
	/* K14: the share marks and fence waits use the scheduler numbers of
	 * interface 2. */
	if (info.api_major != R5_GPU_API_MAJOR) {
		*_reason = "gpu interface version";
		return false;
	}
	if ((info.capabilities & R5_GPU_CAP_AVAILABLE) == 0
		&& ((info.capabilities & R5_GPU_CAP_RENDER) == 0
			|| !GPUNode::NamedTrue("gpu_compositor"))) {
		*_reason = "gpu not available";
		return false;
	}
	if ((info.capabilities & R5_GPU_CAP_LOST) != 0) {
		*_reason = "gpu lost";
		return false;
	}
	if (_gttBytes != NULL)
		*_gttBytes = info.gtt_bytes;
	return true;
}


static bigtime_t
thread_cpu_time()
{
	thread_info info;
	if (get_thread_info(find_thread(NULL), &info) != B_OK)
		return 0;
	return info.user_time + info.kernel_time;
}



/*!	Whether the boot menu asked for safe mode or the fail-safe video
	mode. Both keep the desktop in the CPU mode, the way back when the
	composed desktop does not start.
*/
static bool
safe_mode_option(const char* name)
{
	char buffer[B_FILE_NAME_LENGTH];
	size_t size = sizeof(buffer);
	if (_kern_get_safemode_option(name, buffer, &size) != B_OK)
		return false;
	return strncasecmp(buffer, "true", size) == 0
		|| strncasecmp(buffer, "yes", size) == 0
		|| strncasecmp(buffer, "on", size) == 0
		|| strncasecmp(buffer, "enabled", size) == 0;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
compositor_safe_mode()
{
	return safe_mode_option(B_SAFEMODE_SAFE_MODE)
		|| safe_mode_option(B_SAFEMODE_FAIL_SAFE_VIDEO_MODE);
}
// SPDX-SnippetEnd


//	#pragma mark - Shared Vulkan / Skia device (fast user switching)


struct SharedCompositorState {
	bool						initialized;
	bool						failed;
	bool						splashDone;
	bool						onLavapipe;
	settings					options;
	CompositorVulkan*			device;
	uint64						budget;
	int							fenceFd;
	SkiaGpu*					skia;
	thread_id					drawThread;
	sem_id						drawSem;
	volatile bool				drawQuit;
	int32						refCount;
	BObjectList<Compositor, false> compositors;
	// 7 Dec 2026 (audit 3.1, 3.7, A3-3): the reset ladder. generation
	// counts the devices made; restarted: the one restart on the same
	// device was used; cpuOnly: Skia CPU (Lavapipe, raster windows).
	int32						generation;
	bool						restarted;
	bool						cpuOnly;

	SharedCompositorState()
		:
		initialized(false),
		failed(false),
		splashDone(false),
		onLavapipe(false),
		device(NULL),
		budget(0),
		fenceFd(-1),
		skia(NULL),
		drawThread(-1),
		drawSem(-1),
		drawQuit(false),
		refCount(0),
		compositors(4),
		generation(0),
		restarted(false),
		cpuOnly(false)
	{
		memset(&options, 0, sizeof(options));
	}
};

static BLocker sSharedLock("compositor shared");
// 7 Dec 2026 (audit 3.1): one rebuild of the shared device at a time;
// taken before sSharedLock, never under it
static BLocker sRebuildLock("compositor rebuild");
static SharedCompositorState sShared;


//	#pragma mark - Compositor


/*static*/ uint64
Compositor::TotalWindowBytes()
{
	return (uint64)atomic_get64(&gCompositorTotalWindowBytes);
}


/*static*/ void
Compositor::_SharedSkiaWake(void* cookie)
{
	(void)cookie;
	// GPU perf round 1, C1: a draw run starts the frame; no
	// B_DO_NOT_RESCHEDULE (the caller holds no lock the run takes)
	if (sShared.drawSem >= 0)
		release_sem(sShared.drawSem);
}


/*static*/ status_t
Compositor::_SharedDrawThread(void* data)
{
	_SharedDrawLoop((int32)(addr_t)data);
	return B_OK;
}


/*!	generation: the device this thread draws on. The ladder waits for the
	thread before it makes the next one, but a compositor may take the
	report only after its move.
*/
/*static*/ void
Compositor::_SharedDrawLoop(int32 generation)
{
	while (!sShared.drawQuit) {
		status_t status = acquire_sem_etc(sShared.drawSem, 1,
			B_RELATIVE_TIMEOUT, 100000);
		if (status != B_OK && status != B_TIMED_OUT && status != B_INTERRUPTED)
			break;
		if (sShared.drawQuit || sShared.skia == NULL
			|| sShared.skia->IsShutDown())
			break;
		const char* reason = NULL;
		if (!sShared.skia->RunWork(&reason)) {
			// #5907: a run that ended without a reason was stopped by an
			// Abandon() from outside (the ladder, or a desktop that turned
			// the GPU off), which tells the compositors itself. Reported as
			// a failure ("draw"), it counted against the next device.
			if (reason == NULL) {
				log_line("gpu draw stopped (device %" B_PRId32 ")",
					generation);
				break;
			}
			sShared.skia->Abandon();
			sShared.drawQuit = true;
			BAutolock _(sSharedLock);
			for (int32 i = 0; i < sShared.compositors.CountItems(); i++) {
				sShared.compositors.ItemAt(i)->_NotifySharedDrawFailure(
					reason, generation);
			}
			break;
		}
	}
}


void
Compositor::_NotifySharedDrawFailure(const char* reason, int32 generation)
{
	_ReportFailure(reason, generation, true);
	if (fWakeSem >= 0)
		release_sem_etc(fWakeSem, 1, B_DO_NOT_RESCHEDULE);
}


//!	#5907: the ladder made the next device; the compose thread moves to it.
void
Compositor::_NotifyDeviceMoved()
{
	atomic_set(&fDeviceMoved, 1);
	if (fWakeSem >= 0)
		release_sem_etc(fWakeSem, 1, B_DO_NOT_RESCHEDULE);
}


/*!	#5907: any thread; the compose loop takes it. generation is the device
	the failure happened on. One of a device this compositor has left says
	nothing about the one it is on now (24 Dec 2026: one hang counted
	twice and used up the ladder); one line in the log, and that is all.
	Of two failures of one device the first is the cause; one of a newer
	device replaces it.
*/
void
Compositor::_ReportFailure(const char* reason, int32 generation, bool draw)
{
	int32 current;
	{
		BAutolock _(fFailureLock);
		current = fSharedGeneration;
		if (generation >= current) {
			if (fFailure == NULL || generation > fFailureGeneration) {
				fFailure = reason;
				fFailureGeneration = generation;
				fDrawFailure = draw;
			}
			return;
		}
	}
	log_line("failure of an earlier device ignored: %s (device %" B_PRId32
		", now %" B_PRId32 ")", reason, generation, current);
}


/*!	The compose thread. The failure to handle and its device, or NULL; one
	that was reported just before this compositor moved is dropped here.
*/
const char*
Compositor::_TakeFailure(int32& _generation)
{
	const char* reason;
	int32 current;
	{
		BAutolock _(fFailureLock);
		reason = fFailure;
		_generation = fFailureGeneration;
		current = fSharedGeneration;
		fFailure = NULL;
	}
	if (reason != NULL && _generation < current) {
		log_line("failure of an earlier device ignored: %s (device %"
			B_PRId32 ", now %" B_PRId32 ")", reason, _generation, current);
		return NULL;
	}
	return reason;
}


/*!	The shared Vulkan device and Skia on it, made by a temporary holder;
	under sSharedLock. allowRadv false: Lavapipe only. False when no
	device could be made (sShared.failed).
	7 Dec 2026 (audit 3.1, 3.7, A3-3): also for the reset ladder
	(_RebuildShared()); moved here from Create().
*/
/*static*/ bool
Compositor::_BootSharedDevice(Desktop* desktop, HWInterface* screen,
	bool allowRadv)
{
	// Bootstrap the shared Vulkan device once using a temporary holder.
	Compositor* holder = new(std::nothrow) Compositor(desktop, screen);
	if (holder == NULL) {
		sShared.failed = true;
		return false;
	}
	holder->fDebug = sShared.options.debug;
	sShared.onLavapipe = false;

	const char* reason = NULL;
	uint64 gttBytes = 0;
	bool radv = allowRadv && !sShared.options.lavapipe
		&& gpu_available(&gttBytes, &reason);
	if (sShared.options.lavapipe)
		reason = "forced";
	else if (!allowRadv)
		reason = "skia cpu after a gpu failure";

	if (radv) {
		const char* radvReason = NULL;
		if (holder->_InitVulkan(true, &radvReason) == B_OK) {
			sShared.budget = gttBytes / 2;
			if (sShared.budget == 0) {
				system_info info;
				get_system_info(&info);
				sShared.budget = (uint64)info.max_pages * B_PAGE_SIZE / 4;
			}
			log_line("gpu compositor on %s (%s)", GPUNode::VulkanName(),
				holder->fVulkan->deviceName);
			// #5633, 40: a restart keeps the open file. The compositors
			// that did not move yet still wait through it, and opening it
			// again lost the old number.
			if (sShared.fenceFd < 0)
				sShared.fenceFd = open(GPUNode::Path(), O_RDWR | O_CLOEXEC);
		} else {
			reason = radvReason;
			radv = false;
		}
	}
	if (!radv) {
		const char* lavapipeReason = NULL;
		if (holder->_InitVulkan(false, &lavapipeReason) != B_OK) {
			delete holder;
			sShared.failed = true;
			return false;
		}
		sShared.onLavapipe = true;
		// #5907: a restart that ends here is the ladder's Skia CPU, also
		// when the GPU itself came back but Vulkan did not start on it
		if (sShared.generation > 0)
			sShared.cpuOnly = true;
		system_info info;
		get_system_info(&info);
		sShared.budget = (uint64)info.max_pages * B_PAGE_SIZE / 4;
		log_line("gpu compositor on lavapipe: %s", reason);
	}

	// Take ownership of the shared Vulkan device (free the bootstrap
	// command pool / fence / timestamps; each compositor makes its own).
	CompositorVulkan* vk = holder->fVulkan;
	holder->fVulkan = NULL;
	delete holder;
	if (vk->timestamps != VK_NULL_HANDLE) {
		vk->vkDestroyQueryPool(vk->device, vk->timestamps, NULL);
		vk->timestamps = VK_NULL_HANDLE;
	}
	// #5633, 40: both fences and the scratch, not only the first fence
	for (int i = 0; i < 2; i++) {
		if (vk->fences[i] != VK_NULL_HANDLE)
			vk->vkDestroyFence(vk->device, vk->fences[i], NULL);
		vk->fences[i] = VK_NULL_HANDLE;
		vk->fenceSubmitted[i] = false;
	}
	vk->fence = VK_NULL_HANDLE;
	delete vk->scratchPools;
	vk->scratchPools = NULL;
	if (vk->commandPool != VK_NULL_HANDLE) {
		vk->vkDestroyCommandPool(vk->device, vk->commandPool, NULL);
		vk->commandPool = VK_NULL_HANDLE;
	}
	vk->commandBuffers[0] = VK_NULL_HANDLE;
	vk->commandBuffers[1] = VK_NULL_HANDLE;
	vk->commands = VK_NULL_HANDLE;
	vk->deviceGeneration = sShared.generation;
	sShared.device = vk;

	SkiaDrawingEngine::SetDebug(sShared.options.debug);
	SkiaDrawingEngine::SetClassic(sShared.options.drawClassic);
	// 7 Dec 2026 (audit 3.1): Skia CPU, the last rung before Painter
	SkiaDrawingEngine::SetRaster(sShared.options.drawRaster || sShared.cpuOnly);
	if (!sShared.options.drawRaster)
		log_line("gpu draw raster off (setting)");
	SkiaDrawingEngine::SetHardwareBlend(!sShared.options.noHardwareBlend);
	if (sShared.options.noHardwareBlend)
		log_line("gpu draw hardware blend off (setting)");
	SkiaDrawingEngine::SetLinearEdges(sShared.options.drawLinearEdges == 1);

	if (sShared.options.draw) {
		skia_vulkan_device device;
		memset(&device, 0, sizeof(device));
		device.getInstanceProc = (void*)vk->vkGetInstanceProcAddr;
		device.instance = (void*)vk->instance;
		device.physicalDevice = (void*)vk->physical;
		device.device = (void*)vk->device;
		device.queue = (void*)vk->queue;
		device.queueFamily = vk->family;
		device.apiVersion = VK_API_VERSION_1_1;
		device.deviceExtensions = vk->extensions;
		device.deviceExtensionCount = vk->extensionCount;
		// 6 Dec 2026 (audit 3.4)
		device.instanceExtensions = vk->instanceExtensions;
		device.instanceExtensionCount = vk->instanceExtensionCount;
		device.deviceFeatures2 = vk->skiaFeatures != NULL
			? ((SkiaDeviceFeatures*)vk->skiaFeatures)->Features2() : NULL;
		// 6 Dec 2026 (audit 4.4, A4-9)
		device.lavapipeContextBudget
			= (size_t)sShared.options.lavapipeContextBudget << 20;
		device.lavapipeWindowBudget
			= (size_t)sShared.options.lavapipeWindowBudget << 20;
		const char* skiaReason = NULL;
		int samples = sShared.onLavapipe && sShared.options.lavapipeMsaa > 0
			? sShared.options.lavapipeMsaa : 4;
		if (sShared.onLavapipe) {
			const char* thr = getenv("LP_NUM_THREADS");
			const char* vec = getenv("LP_NATIVE_VECTOR_WIDTH");
			log_line("lavapipe config threads=%s vector=%s msaa=%d",
				thr != NULL ? thr : "auto", vec != NULL ? vec : "auto",
				samples);
		}
		if (samples != 4)
			log_line("lavapipe msaa %d (setting)", samples);
		SkiaGpu::SetDebug(sShared.options.debug);
		SkiaGpu::SetTwoRuns(sShared.options.drawTwoRuns);
		// gpu_draw_fail fails the first device's first run, and with
		// gpu_draw_fail_restart the restarted one's as well (test switches)
		bool drawFail = sShared.generation == 0 ? sShared.options.drawFail
			: sShared.generation == 1 && sShared.options.drawFailRestart;
		sShared.skia = SkiaGpu::Create(device, drawFail,
			samples, &skiaReason);
		if (sShared.skia == NULL) {
			log_line("gpu draw off: %s", skiaReason);
		} else {
			sShared.skia->SetWaker(&_SharedSkiaWake, NULL);
			SkiaGpu::SetCurrent(sShared.skia);
			sShared.drawSem = create_sem(0, "skia draw wake");
			if (sShared.drawSem >= 0) {
				sShared.drawThread = spawn_thread(_SharedDrawThread,
					"skia draw", B_DISPLAY_PRIORITY,
					(void*)(addr_t)sShared.generation);
				if (sShared.drawThread >= 0)
					resume_thread(sShared.drawThread);
			}
			thread_id warmUp = spawn_thread(&_SkiaWarmUp, "skia warm up",
				B_LOW_PRIORITY, NULL);
			if (warmUp >= 0)
				resume_thread(warmUp);
			log_line("gpu draw on %s skia %s", vk->deviceName,
				SkiaGpu::Version());
		}
	}
	return true;
}


Compositor*
Compositor::Create(Desktop* desktop, HWInterface* screen, bool startHidden)
{
	BAutolock sharedLocker(sSharedLock);

	if (!sShared.initialized) {
		sShared.initialized = true;
		load_settings(sShared.options);
		if (!sShared.options.want) {
			log_line("gpu compositor off: setting");
			sShared.failed = true;
			return NULL;
		}
		if (compositor_safe_mode()) {
			log_line("gpu compositor off: safe mode");
			sShared.failed = true;
			return NULL;
		}

		// 5625U stick, 17 Nov 2026: RADV and the R5 DRM library print their
		// errors on stderr, which did not reach the syslog. With gpu_debug
		// app_server's stderr goes to a file next to it.
		if (sShared.options.debug) {
			char path[B_PATH_NAME_LENGTH];
			if (find_directory(B_SYSTEM_LOG_DIRECTORY, -1, true, path,
					sizeof(path)) == B_OK
				&& strlcat(path, "/app_server-stderr.log", sizeof(path))
					< sizeof(path)) {
				struct stat st;
				if (stat(path, &st) == 0 && st.st_size > 0) {
					char oldPath[B_PATH_NAME_LENGTH + 8];
					snprintf(oldPath, sizeof(oldPath), "%s.old", path);
					rename(path, oldPath);
				}
				if (freopen(path, "w", stderr) != NULL) {
					setvbuf(stderr, NULL, _IOLBF, 0);
					fprintf(stderr, "app_server: stderr of this session\n");
					log_line("stderr into %s", path);
				}
			}
		}

		if (sShared.options.noCull)
			log_line("compose culling off (setting)");
		// #5629 / #5649: P6 switches stay off on Intel (screen corruption and
		// slower on X1) even if set in intel_extreme settings. The scanout is
		// for Intel's own driver, which takes it out of the caches.
		if (GPUNode::IsIntel()) {
			sShared.options.scanout = sShared.options.scanout
				&& GPUCopy::SharesOnly();
			if (sShared.options.rectCompose || sShared.options.leanBarriers
				|| sShared.options.drawTwoRuns
				|| sShared.options.shareWaitUs != 0) {
				sShared.options.rectCompose = false;
				sShared.options.leanBarriers = false;
				sShared.options.drawTwoRuns = false;
				sShared.options.shareWaitUs = 0;
				log_line("P6 switches ignored on Intel (screen corruption,"
					" slower; see #5649)");
			}
		}
		// GPU perf round 1: the A/B switches of this round, in one line
		log_line("perf round 1 rect_compose %d lean_barriers %d"
			" draw_two_runs %d share_wait_us %d",
			sShared.options.rectCompose ? 1 : 0,
			sShared.options.leanBarriers ? 1 : 0,
			sShared.options.drawTwoRuns ? 1 : 0, sShared.options.shareWaitUs);
		// A7, A4 and A11: their "(setting)" lines at start
		compositor_read_effect_switches();
		SkiaGpu::SpareImages();
		// M13 step 3: llvmpipe reads these when the driver starts; RADV does
		// not look at them. Set once per process before Vulkan loads.
		if (sShared.options.lavapipeThreads > 0) {
			char value[16];
			snprintf(value, sizeof(value), "%d",
				sShared.options.lavapipeThreads);
			setenv("LP_NUM_THREADS", value, 1);
			log_line("lavapipe threads %d (setting)",
				sShared.options.lavapipeThreads);
		} else if (sShared.options.lavapipeThreads < 0
			&& setenv("LP_NUM_THREADS", "2", 0) == 0) {
			log_line("lavapipe threads %s (default)",
				getenv("LP_NUM_THREADS"));
		}
		if (sShared.options.lavapipeVector > 0) {
			char value[16];
			snprintf(value, sizeof(value), "%d",
				sShared.options.lavapipeVector);
			setenv("LP_NATIVE_VECTOR_WIDTH", value, 1);
			log_line("lavapipe vector width %d (setting)",
				sShared.options.lavapipeVector);
		} else if (getenv("LP_NATIVE_VECTOR_WIDTH") == NULL) {
#if defined(__x86_64__)
			if ((r5_x86_cpu_flags() & R5_CPU_AVX2) != 0
				&& setenv("LP_NATIVE_VECTOR_WIDTH", "256", 0) == 0) {
				log_line("lavapipe vector width 256 (avx2)");
			}
#endif
		}
		if (sShared.options.noZeroCopy)
			log_line("zero-copy setting off");

		// the ladder's end holds for the session, also after every desktop
		// was gone for a moment
		if (!_BootSharedDevice(desktop, screen, !sShared.cpuOnly))
			return NULL;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A card that renders wrong gets no restart on the same device: the step
		// below goes to Skia CPU at once
		if (!sShared.onLavapipe && sShared.skia != NULL
			&& !start_check_card(sShared.skia, sShared.device->vendorID,
				sShared.device->deviceID)) {
			sShared.restarted = true;
			sShared.skia->Abandon();
		}
		// SPDX-SnippetEnd
	}

	// 7 Dec 2026 (audit 3.7): a new desktop after the shared Skia was
	// abandoned takes the next rung of the ladder, as a running one does
	if (!sShared.failed && sShared.skia != NULL
		&& sShared.skia->Abandoned()) {
		int32 generation = sShared.generation;
		sharedLocker.Unlock();
		{
			BAutolock rebuild(sRebuildLock);
			const char* rebuildReason = NULL;
			BAutolock shared(sSharedLock);
			bool same = sShared.generation == generation;
			shared.Unlock();
			if (same)
				_RebuildShared(desktop, screen, NULL, &rebuildReason);
		}
		sharedLocker.Lock();
	}
	if (sShared.failed || sShared.device == NULL)
		return NULL;
	if (sShared.skia != NULL && sShared.skia->Abandoned())
		return NULL;

	Compositor* compositor = new(std::nothrow) Compositor(desktop, screen);
	if (compositor == NULL)
		return NULL;
	compositor->fSharedDevice = true;
	sShared.refCount++;
	compositor->fHidden = startHidden;
	compositor->fDebug = sShared.options.debug;
	compositor->fDebugShare = sShared.options.debugShare;
	compositor->fForceFail = sShared.options.fail;
	compositor->fForceTimeout = sShared.options.forceTimeout;
	compositor->fLavapipeMsaa = sShared.options.lavapipeMsaa;
	compositor->fNoCull = sShared.options.noCull;
	compositor->fShareWaitUs = sShared.options.shareWaitUs;
	compositor->fRectCompose = sShared.options.rectCompose;
	compositor->fLeanBarriers = sShared.options.leanBarriers;
	compositor->fWantScanout = sShared.options.scanout;
	compositor->fZeroCopyOff = sShared.options.noZeroCopy ? 1 : 0;
	compositor->fOnLavapipe = sShared.onLavapipe;
	compositor->fBudget = sShared.budget;
	compositor->fFenceFd = sShared.fenceFd;
	compositor->fSkia = sShared.skia;
	compositor->fSharedGeneration = sShared.generation;

	const char* initReason = NULL;
	if (compositor->_InitSharedVulkan(sShared.device, &initReason) != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		sharedLocker.Unlock();
		delete compositor;
		return NULL;
// SPDX-SnippetEnd
	}

	// Start splash only for the first visible desktop at boot.
	if (!sShared.splashDone && !startHidden) {
		sShared.splashDone = true;
		const char* splashReason = NULL;
		if (compositor->_CaptureSplash(&splashReason)) {
			compositor->fSplashStart = system_time();
			compositor->fSplashHolding = true;
			log_line("start splash on");
		} else
			log_line("start splash off: %s", splashReason);
	}

	if (compositor->_Init() != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		sharedLocker.Unlock();
		delete compositor;
		return NULL;
// SPDX-SnippetEnd
	}
	sShared.compositors.AddItem(compositor);
	return compositor;
}


void
Compositor::SetHidden(bool hidden, HWInterface* screen)
{
	if (!fActive)
		return;

	if (hidden) {
		fComposeSlot.Lock();
		fHidden = true;
		AccelerantHWInterface* accelerant
			= dynamic_cast<AccelerantHWInterface*>(fScreen);
		if (accelerant != NULL) {
			accelerant->SetComposeDrain(NULL, NULL);
			accelerant->SetModeGuard(NULL);
		}
		if (fVulkan != NULL) {
			// 6 Dec 2026 (audit A1-3): waits only for a frame that writes
			// the screen's memory (the RADV scanout, at most kFenceLimit).
			// A late frame in the compositor's own memory (Lavapipe) is
			// left to the compose thread, which frees its slot once its
			// fence signals and composes its damage again.
			if (_FrameWritesScreen())
				_DrainComposeSlots();
			_ScanoutFree(fVulkan);
		}
		fScreen = screen;
		fComposeSlot.Unlock();
		// 6 Dec 2026 (audit 1.9, A1-4): no screen read is still inside
		// _DrainForRead() of this compositor
		if (accelerant != NULL)
			accelerant->WaitForComposeDrain();
		_DropAnimations();
	} else {
		fComposeSlot.Lock();
		fScreen = screen;
		AccelerantHWInterface* accelerant
			= dynamic_cast<AccelerantHWInterface*>(fScreen);
		if (accelerant != NULL) {
			accelerant->SetModeGuard(&fComposeSlot);
			accelerant->SetComposeDrain(&_DrainForRead, this);
		}
		fHidden = false;
		fComposeSlot.Unlock();
		_UpdatePeriod();
		if (fScreen != NULL && fDesktop != NULL) {
			{
				BAutolock _(fDamageLock);
				fWakePending = false;
			}
			BRect frame = fDesktop->VirtualScreen().R5RealFrame();
			Damage(BRegion(frame));
		}
	}
}


/*!	M12: Skia's Graphite context on this device and queue (decision 4).
	When it does not start, Painter keeps drawing into the window buffers,
	as in M11.
*/
void
Compositor::_InitSkia(bool forceFail)
{
	CompositorVulkan* vk = fVulkan;
	skia_vulkan_device device;
	memset(&device, 0, sizeof(device));
	device.getInstanceProc = (void*)vk->vkGetInstanceProcAddr;
	device.instance = (void*)vk->instance;
	device.physicalDevice = (void*)vk->physical;
	device.device = (void*)vk->device;
	device.queue = (void*)vk->queue;
	device.queueFamily = vk->family;
	device.apiVersion = VK_API_VERSION_1_1;
	device.deviceExtensions = vk->extensions;
	device.deviceExtensionCount = vk->extensionCount;
	// 6 Dec 2026 (audit 3.4)
	device.instanceExtensions = vk->instanceExtensions;
	device.instanceExtensionCount = vk->instanceExtensionCount;
	device.deviceFeatures2 = vk->skiaFeatures != NULL
		? ((SkiaDeviceFeatures*)vk->skiaFeatures)->Features2() : NULL;
	// 6 Dec 2026 (audit 4.4, A4-9)
	device.lavapipeContextBudget
		= (size_t)sShared.options.lavapipeContextBudget << 20;
	device.lavapipeWindowBudget
		= (size_t)sShared.options.lavapipeWindowBudget << 20;
	const char* reason = NULL;
	// M13 step 3: gpu_lavapipe_msaa, on Lavapipe only
	int samples = fOnLavapipe && fLavapipeMsaa > 0 ? fLavapipeMsaa : 4;
	if (fOnLavapipe) {
		const char* thr = getenv("LP_NUM_THREADS");
		const char* vec = getenv("LP_NATIVE_VECTOR_WIDTH");
		log_line("lavapipe config threads=%s vector=%s msaa=%d",
			thr != NULL ? thr : "auto", vec != NULL ? vec : "auto", samples);
	}
	if (samples != 4)
		log_line("lavapipe msaa %d (setting)", samples);
	SkiaGpu::SetDebug(fDebug);
	fSkia = SkiaGpu::Create(device, forceFail, samples, &reason);
	if (fSkia == NULL) {
		log_line("gpu draw off: %s", reason);
		return;
	}
	fSkia->SetWaker(&_SkiaWake, this);
	SkiaGpu::SetCurrent(fSkia);
	fDrawSem = create_sem(0, "skia draw wake");
	if (fDrawSem >= 0) {
		fDrawThread = spawn_thread(_DrawThread, "skia draw",
			B_DISPLAY_PRIORITY, this);
		if (fDrawThread >= 0)
			resume_thread(fDrawThread);
	}
	// without the thread the compose thread runs the work, as before
	// step 5c: the pipelines compile now, not when the first window draws
	thread_id warmUp = spawn_thread(&_SkiaWarmUp, "skia warm up",
		B_LOW_PRIORITY, this);
	if (warmUp >= 0)
		resume_thread(warmUp);
	SkiaDrawingEngine::SetDebug(fDebug);
	log_line("gpu draw on %s skia %s", vk->deviceName, SkiaGpu::Version());
}


/*static*/ status_t
Compositor::_SkiaWarmUp(void* cookie)
{
	skia_warm_up();
	return B_OK;
}


/*static*/ void
Compositor::_SkiaWake(void* cookie)
{
	// SkiaGpu wakes once per RunWork(); fWakePending is the damage's flag
	// and may stay set while the loop runs without damage
	Compositor* compositor = (Compositor*)cookie;
	// GPU perf round 1, C1: as _SharedSkiaWake()
	if (compositor->fDrawThread >= 0)
		release_sem(compositor->fDrawSem);
	else
		release_sem(compositor->fWakeSem);
}


/*static*/ status_t
Compositor::_DrawThread(void* data)
{
	((Compositor*)data)->_DrawLoop();
	return B_OK;
}


/*!	M12: runs what the windows drew (SkiaGpu::RunWork, the only thread
	that submits Skia's work). Deliver() copies the pixels into the window
	buffers and reports their damage, which wakes the compose. A failure
	turns the GPU drawing off through the compose thread (decision 8).
*/
void
Compositor::_DrawLoop()
{
	while (!fDrawQuit) {
		// a wake may be missed while a run is busy; look again anyway
		status_t status = acquire_sem_etc(fDrawSem, 1, B_RELATIVE_TIMEOUT,
			100000);
		if (status != B_OK && status != B_TIMED_OUT && status != B_INTERRUPTED)
			break;
		if (fDrawQuit || fSkia == NULL || fSkia->IsShutDown())
			break;
		const char* reason = NULL;
		if (!fSkia->RunWork(&reason)) {
			// #5907: without a reason it was stopped, as in
			// _SharedDrawLoop()
			if (reason != NULL) {
				_ReportFailure(reason, fSharedGeneration, true);
				release_sem_etc(fWakeSem, 1, B_DO_NOT_RESCHEDULE);
			}
			break;
		}
	}
}


//!	Stops the draw thread; Skia is shut down or the compositor ends.
void
Compositor::_StopDrawThread()
{
	if (fDrawThread < 0)
		return;
	fDrawQuit = true;
	release_sem(fDrawSem);
	status_t result;
	wait_for_thread(fDrawThread, &result);
	fDrawThread = -1;
}


Compositor::Compositor(Desktop* desktop, HWInterface* screen)
	:
	fDesktop(desktop),
	fScreen(screen),
	fVulkan(NULL),
	fActive(false),
	fOnLavapipe(false),
	fDebug(false),
	fForceFail(false),
	fForceTimeout(false),
	fForceTimeoutActive(false),
	fPendingFence(false),
	fPendingNeedPresent(false),
	fPendingSlot(0),
	fPendingStart(0),
	fPendingSignals(0),
	fPendingShares(0),
	fPendingSkipped(0),
	fPendingSite("sync"),
	fWantScanout(false),
	fScanoutLogged(false),
	fScanExtra(NULL),
	fFrontByVulkan(false),
	fAsyncInFlight(0),
	fPresentCount(0),
	fRestarted(false),
	fGeneration(0),
	fEntryLock("compositor entries"),
	fEntries(20),
	fTintLock("compositor glass tints"),
	fShareLock("compositor shares"),
	fShares(10),
	fShareCounter(0),
	fFenceFd(-1),
	fShareRetiring(false),
	fShareRetireNow(0),
	fShareRetireWaited(0),
	fShareRetireCompose(0),
	fShareRetireMax(0),
	fDebugShare(false),
	fShareReportStart(0),
	fRetireSem(-1),
	fRetireThread(-1),
	fShareNotReady(0),
	fPacedRetrace(0),
	fPacedClock(0),
	fShareSampleCount(0),
	fShareAsyncCount(0),
	fLayerLock("compositor layers"),
	fLayers(NULL),
	fBackground(0xff000000),
	fDamageLock("compositor damage"),
	fWakePending(false),
	fWakeSem(-1),
	fThread(-1),
	fQuit(false),
	fOutOfMemory(false),
	fPeriod(0),
	fLastCompose(0),
	fGridEpoch(0),
	fGridPeriod(0),
	fGridSlot(-1),
	fShadowDue(0),
	fFrameWidth(0),
	fFrameHeight(0),
	fScratch(NULL),
	fWindowBytes(0),
	fBackBytes(0),
	fBudget(0),
	fFrames(0),
	fSampleCount(0),
	fFrameCount(0),
	fLastFrame(0),
	fInputCount(0),
	fFrameInput(0),
	fReportStart(0),
	fCpuAtReport(0),
	fTeamCpuAtReport(0),
	fZeroCopyOff(0),
	fLateLogged(0),
	fEffects(kWindowEffectShadow | kWindowEffectFrostedGlass
		| kWindowEffectAnimations),
	fStrength(kWindowEffectsBalanced),
	fScale(1.0f),
	fChosenScale(1.0f),
	fDarkGlass(0),
	fEffectsLogged(false),
	fAnimLock("compositor animations"),
	fGhosts(4),
	fLastWorkspace(-1),
	fClipPassTime(0),
	fSlideActive(false),
	fSlideSnapshot(false),
	fSlideStart(0),
	fSlideDirection(1),
	fSlideFrames(0),
	fAnimationsRunning(false),
	fFrameGhosts(NULL),
	fFrameAnimating(false),
	fFrameSlide(false),
	fFrameSlideSnapshot(false),
	fFrameSlideShift(0),
	fComposeSlot("compositor slot"),
	fPaused(false),
	fHidden(false),
	fModePending(false),
	fPauseRedraw(false),
	fDirectWindows(4),
	fDirectScreenWanted(0),
	fFailure(NULL),
	fGpuBusy(0),
	fSkia(NULL),
	fDrawFailure(false),
	fSharedDevice(false),
	fDrawThread(-1),
	fDrawSem(-1),
	fDrawQuit(false),
	fSplashHolding(false),
	fSplashAsked(0),
	fSplashRenew(0),
	fSplashTicket(0),
	fSplashStart(0),
	fSplashChanged(0),
	fFrameSplash(false),
	fDesktopShown(false),
	fSplashTextLeft(0),
	fSplashPebbleLeft(0),
	fSplashLogoTop(0),
	fSplashIconsLeft(0),
	fSplashIconsTop(0)
{
}


Compositor::~Compositor()
{
	bool releaseShared = false;
	{
		BAutolock _(sSharedLock);
		if (fSharedDevice) {
			sShared.compositors.RemoveItem(this, false);
			if (sShared.refCount > 0 && --sShared.refCount == 0)
				releaseShared = true;
		}
	}
	AccelerantHWInterface* accelerant
		= dynamic_cast<AccelerantHWInterface*>(fScreen);
	// Review after M11: cleared with the slot held, so a SetMode that
	// already holds it ends first.
	if (accelerant != NULL) {
		fComposeSlot.Lock();
		// 6 Dec 2026: the drain hook too; only SetHidden(true) cleared it,
		// so a compositor that went while shown left the screen calling
		// _DrainForRead() on a deleted object.
		if (!fHidden)
			accelerant->SetComposeDrain(NULL, NULL);
		accelerant->SetModeGuard(NULL);
		fComposeSlot.Unlock();
		// audit 1.9, A1-4: a screen read inside _DrainForRead() ends
		// before this object goes (a hidden one waited in SetHidden())
		if (!fHidden)
			accelerant->WaitForComposeDrain();
	}
	if (fThread >= 0) {
		fQuit = true;
		release_sem(fWakeSem);
		status_t result;
		wait_for_thread(fThread, &result);
	}
	// #5548: before the device and the fence file go
	if (fRetireThread >= 0) {
		fQuit = true;
		release_sem(fRetireSem);
		status_t result;
		wait_for_thread(fRetireThread, &result);
	}
	if (fRetireSem >= 0)
		delete_sem(fRetireSem);
	if (!fSharedDevice) {
		_StopDrawThread();
		if (fDrawSem >= 0)
			delete_sem(fDrawSem);
	}
	if (fWakeSem >= 0)
		delete_sem(fWakeSem);
	// GPU perf round 1, C2: the compose thread has ended (waited for above)
	for (size_t i = 0; i < fShareDrawPool.size(); i++)
		delete fShareDrawPool[i];
	fShareDrawPool.clear();
	delete fLayers;
	delete fFrameGhosts;
	fGhosts.MakeEmpty();
	// M13 step 4: freed while the device is still there
	fOutlineMask.Unset();
	_EndSplash();
	_ExitVulkan();
	// GPU performance round 1, A2 and A3: its imports went with the device;
	// a second buffer the display still read then goes now, or stays (one
	// line) when the display does not let go of it
	if (!_FlipFreeParked(100000))
		log_line("page flip: the second buffer is kept, the screen still"
			" reads it");
	delete fScanExtra;
	fScanExtra = NULL;
	free(fScratch);
	if (!fSharedDevice && fFenceFd >= 0)
		close(fFenceFd);
	if (releaseShared) {
		// Extract shared handles under sSharedLock, then wait for drawThread
		// without holding sSharedLock so a RunWork() failure in _SharedDrawLoop
		// cannot deadlock on sSharedLock.
		thread_id drawThread = -1;
		sem_id drawSem = -1;
		SkiaGpu* skia = NULL;
		CompositorVulkan* vk = NULL;
		int fenceFd = -1;
		{
			BAutolock _(sSharedLock);
			if (sShared.refCount == 0 && sShared.device != NULL) {
				drawThread = sShared.drawThread;
				sShared.drawThread = -1;
				drawSem = sShared.drawSem;
				sShared.drawSem = -1;
				sShared.drawQuit = true;
				if (drawSem >= 0)
					release_sem(drawSem);
				vk = sShared.device;
				sShared.device = NULL;
				fenceFd = sShared.fenceFd;
				sShared.fenceFd = -1;
			}
		}
		if (drawThread >= 0) {
			status_t result;
			wait_for_thread(drawThread, &result);
		}
		if (drawSem >= 0)
			delete_sem(drawSem);
		if (vk != NULL) {
			{
				BAutolock _(sSharedLock);
				skia = sShared.skia;
				sShared.skia = NULL;
			}
			if (skia != NULL) {
				// 6 Dec 2026 (audit 1.15): a Finish() of a screen read ends
				// at once, then SetCurrent() waits for it to let go
				skia->Shutdown();
				SkiaGpu::SetCurrent(NULL);
				skia->DestroyContext();
				delete skia;
			}
			if (vk->device != VK_NULL_HANDLE && vk->vkDeviceWaitIdle != NULL) {
				SkiaGpu::LockQueue();
				vk->vkDeviceWaitIdle(vk->device);
				SkiaGpu::UnlockQueue();
				if (vk->effectsPipeline != VK_NULL_HANDLE)
					vk->vkDestroyPipeline(vk->device, vk->effectsPipeline, NULL);
				if (vk->effectsPipelineLayout != VK_NULL_HANDLE) {
					vk->vkDestroyPipelineLayout(vk->device,
						vk->effectsPipelineLayout, NULL);
				}
				if (vk->effectsSetLayout != VK_NULL_HANDLE) {
					vk->vkDestroyDescriptorSetLayout(vk->device,
						vk->effectsSetLayout, NULL);
				}
				if (vk->blankView != VK_NULL_HANDLE)
					vk->vkDestroyImageView(vk->device, vk->blankView, NULL);
				if (vk->blankImage != VK_NULL_HANDLE)
					vk->vkDestroyImage(vk->device, vk->blankImage, NULL);
				if (vk->blankMemory != VK_NULL_HANDLE)
					vk->vkFreeMemory(vk->device, vk->blankMemory, NULL);
				compositor_destroy_blank_storage(vk);
				if (vk->sampler != VK_NULL_HANDLE)
					vk->vkDestroySampler(vk->device, vk->sampler, NULL);
				if (vk->pipeline != VK_NULL_HANDLE)
					vk->vkDestroyPipeline(vk->device, vk->pipeline, NULL);
				if (vk->pipelineLayout != VK_NULL_HANDLE)
					vk->vkDestroyPipelineLayout(vk->device, vk->pipelineLayout, NULL);
				if (vk->setLayout != VK_NULL_HANDLE)
					vk->vkDestroyDescriptorSetLayout(vk->device, vk->setLayout, NULL);
				SkiaGpu::KeepImageMemory();
				vk->vkDestroyDevice(vk->device, NULL);
			}
			if (vk->instance != VK_NULL_HANDLE && vk->vkDestroyInstance != NULL)
				vk->vkDestroyInstance(vk->instance, NULL);
			if (vk->drm != NULL)
				dlclose(vk->drm);
			if (vk->library != NULL)
				dlclose(vk->library);
			// 6 Dec 2026 (audit 3.4): with the device it was made for
			delete (SkiaDeviceFeatures*)vk->skiaFeatures;
			delete vk;
			if (fenceFd >= 0)
				close(fenceFd);
			BAutolock _(sSharedLock);
			if (sShared.refCount == 0 && sShared.device == NULL) {
				sShared.initialized = false;
				sShared.failed = false;
				sShared.drawQuit = false;
			}
		}
	}
}


status_t
Compositor::_Init()
{
	fLayers = new(std::nothrow) LayerList(20);
	fWakeSem = create_sem(0, "compositor wake");
	if (fLayers == NULL || fWakeSem < 0)
		return B_NO_MEMORY;

	_UpdatePeriod();
	fActive = true;
	fReportStart = system_time();
	// #5548: the first report has the shared-view lines too
	fShareReportStart = fReportStart;
	// M11 review: a mode change waits for the frame in the compose slot
	AccelerantHWInterface* accelerant
		= dynamic_cast<AccelerantHWInterface*>(fScreen);
	if (accelerant != NULL) {
		accelerant->SetModeGuard(&fComposeSlot);
		// 6 Dec 2026 (audit 1.4): a screen read waits for a frame that
		// writes the screen from the first one on, not only after a
		// desktop switch (SetHidden(false))
		if (!fHidden)
			accelerant->SetComposeDrain(&_DrainForRead, this);
	}

	fThread = spawn_thread(_ComposeThread, "compositor",
		B_URGENT_DISPLAY_PRIORITY, this);
	if (fThread < 0) {
		fActive = false;
		return fThread;
	}
	resume_thread(fThread);
	// #5548, fix 3: without it the compose loop still gives overtaken
	// images back, once per refresh, as before
	fRetireSem = create_sem(0, "compositor retire");
	if (fRetireSem >= 0) {
		fRetireThread = spawn_thread(_RetireThread, "compositor retire",
			B_URGENT_DISPLAY_PRIORITY, this);
		if (fRetireThread >= 0)
			resume_thread(fRetireThread);
		else
			log_line("no retire thread: overtaken images go back per frame");
	}
	return B_OK;
}



/*!	One refresh period of the current display mode. Without a pixel clock
	there is no period, and the compose runs as soon as damage arrives.
*/
void
Compositor::_UpdatePeriod()
{
	display_mode mode;
	memset(&mode, 0, sizeof(mode));
	fScreen->GetMode(&mode);
	// A timing that gives no display refresh counts as none (VirtualBox:
	// pixel clock 60 read as kHz, a 15 s period that held every mode change
	// and every frame; compose_period.h).
	bigtime_t period = compose_period(mode.timing.pixel_clock,
		mode.timing.h_total, mode.timing.v_total);
	// 6 Dec 2026 (audit 3.5): with more than one screen the frame goes to
	// each of them; the fastest one sets the period, so it is not shown
	// a frame rate below its own
	HWInterface* outputs[HWInterface::kR5MaxOutputs];
	int32 outputCount = 0;
	if (fScreen->LockParallelAccess()) {
		outputCount = fScreen->R5CountOutputs();
		for (int32 i = 0; i < outputCount; i++)
			outputs[i] = fScreen->R5OutputInterface(i);
		fScreen->UnlockParallelAccess();
	}
	for (int32 i = 0; i < outputCount; i++) {
		if (outputs[i] == NULL)
			continue;
		display_mode outputMode;
		memset(&outputMode, 0, sizeof(outputMode));
		outputs[i]->GetMode(&outputMode);
		bigtime_t outputPeriod = compose_period(
			outputMode.timing.pixel_clock, outputMode.timing.h_total,
			outputMode.timing.v_total);
		if (outputPeriod > 0 && (period == 0 || outputPeriod < period))
			period = outputPeriod;
	}
	fPeriodOutputs = outputCount;
	if (period == 0) {
		// Once per pixel clock, not once per app_server: a hidden desktop's
		// screen has none (0) and used up the one line, so the VirtualBox
		// timing (60) was no longer logged (2 Dec 2026).
		static int64 sLoggedClock = -1;
		if (sLoggedClock != (int64)mode.timing.pixel_clock) {
			sLoggedClock = mode.timing.pixel_clock;
			log_line("compose period unknown: pixel clock %" B_PRIu32
				" kHz, total %u x %u", mode.timing.pixel_clock,
				(unsigned)mode.timing.h_total, (unsigned)mode.timing.v_total);
		}
	}
	fPeriod = period;
}


//	#pragma mark - windows


DrawingEngine*
Compositor::CreateWindowEngine(WindowHWInterface** _iface)
{
	WindowHWInterface* iface = new(std::nothrow) WindowHWInterface(this);
	if (iface == NULL || iface->Initialize() != B_OK) {
		delete iface;
		return NULL;
	}
	DrawingEngine* engine;
	if ((fSkia != NULL && !fSkia->IsShutDown()) || fDebug) {
		// M12: the GPU draws this window while it is bound to its buffer;
		// without gpu_draw (fSkia NULL) the same engine is Painter and only
		// measures with gpu_debug (decision 9)
		engine = new(std::nothrow) SkiaDrawingEngine(iface,
			fSkia != NULL && !fSkia->IsShutDown() ? fSkia : NULL, this);
	} else
		engine = iface->CreateDrawingEngine();
	if (engine == NULL) {
		delete iface;
		return NULL;
	}
	*_iface = iface;
	return engine;
}


void
Compositor::AddWindow(Window* window, WindowHWInterface* iface)
{
	DrawingEngine* engine = window->GetDrawingEngine();
	Entry* entry = new(std::nothrow) Entry(window, iface);
	BAutolock _(fEntryLock);
	if (entry == NULL || !fEntries.AddItem(entry)) {
		// M11 review: no entry, no buffer; the engine must not keep the
		// interface ~Entry deletes. The window draws to the screen.
		if (engine != NULL)
			engine->SetHWInterface(fScreen);
		if (entry != NULL)
			entry->ReleaseReference();
		else
			delete iface;
		return;
	}
	// M11 step 5: made during a pause; the resume binds it to its buffer.
	// M11 review: or after the switch to the CPU mode, which rebound only
	// the windows it had. fActive and fPaused change under fEntryLock.
	if ((!fActive || fPaused) && engine != NULL)
		engine->SetHWInterface(fScreen);
}


void
Compositor::RemoveWindow(Window* window)
{
	BAutolock _(fEntryLock);
	// M11 step 3b: the window's shared views end with it. M11 review:
	// also a window without an entry (an offscreen window, a failed
	// engine), or a share would keep the freed Window.
	bool ended = false;
	{
		BAutolock shareLock(fShareLock);
		for (int32 i = 0; i < fShares.CountItems(); i++) {
			Share* share = fShares.ItemAt(i);
			if (share->window == window) {
				if (!share->ended)
					share->giveBack = true;
				share->ended = true;
				share->window = NULL;
				ended = true;
			}
		}
	}
	// M11 review: a hidden view has no damage; wake the frame that
	// gives its images back and frees its imports
	if (ended)
		release_sem(fWakeSem);
	Entry* entry = _FindEntry(window);
	if (entry == NULL)
		return;
	fEntries.RemoveItem(entry);
	entry->window = NULL;
	entry->ReleaseReference();

	// M11 step 5: it cannot hold direct access any more
	if (fDirectWindows.RemoveItem(window) && fDirectWindows.IsEmpty()) {
		fModePending = true;
		release_sem(fWakeSem);
	}
}


bool
Compositor::BufferBounds(Window* window, clipping_rect* _bounds,
	int32* _firstX, int32* _firstY)
{
	BAutolock _(fEntryLock);
	Entry* entry = _FindEntry(window);
	if (entry == NULL || entry->iface->Buffer() == NULL)
		return false;
	WindowBuffer* buffer = entry->iface->Buffer();
	_bounds->left = entry->iface->Left();
	_bounds->top = entry->iface->Top();
	_bounds->right = _bounds->left + (int32)buffer->Width() - 1;
	_bounds->bottom = _bounds->top + (int32)buffer->Height() - 1;
	// the caller clips a logical region with it
	const r5_scale_map map = entry->iface->Map();
	*_bounds = map.FromReal(*_bounds);
	// Painter cannot draw left of or above the desktop's first pixel. With a
	// scale only Skia draws, and a screen with another scale may show it.
	if (fDesktop->VirtualScreen().R5IsScaled()) {
		*_firstX = _bounds->left;
		*_firstY = _bounds->top;
	} else {
		*_firstX = map.UnitX(0);
		*_firstY = map.UnitY(0);
	}
	return true;
}


Compositor::Entry*
Compositor::_FindEntry(Window* window) const
{
	for (int32 i = 0; i < fEntries.CountItems(); i++) {
		Entry* entry = fEntries.ItemAt(i);
		if (entry->window == window)
			return entry;
	}
	return NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static bool
same_seams(const std::vector<r5_seam>& a, const std::vector<r5_seam>& b)
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); i++) {
		if (a[i].x != b[i].x || a[i].y != b[i].y || !(a[i].area == b[i].area))
			return false;
	}
	return true;
}


/*!	Display scaling: where a window shows its last pixel once more, because
	it touches another window or the edge of the screen and their grids leave
	a pixel between them. A window that touches nothing gets none.
*/
void
Compositor::_FindSeams(LayerList& layers) const
{
	BRegion screens;
	fDesktop->VirtualScreen().R5GetRealRegion(screens);
	static const int8 kWays[8][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 },
		{ 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };

	for (int32 i = 0; i < layers.CountItems(); i++) {
		Layer* layer = layers.ItemAt(i);
		BRegion missing(layer->grid);
		missing.Exclude(&layer->shape);
		if (missing.CountRects() == 0)
			continue;
		BRegion source(layer->shape);
		source.Exclude(&layer->round.area);
		for (int32 way = 0; way < 8 && missing.CountRects() > 0; way++) {
			r5_seam seam;
			seam.x = kWays[way][0];
			seam.y = kWays[way][1];
			// the edge of the screen: the next pixel is on none
			BRegion inside(layer->clipped ? layer->clip : screens);
			inside.OffsetBy(-seam.x, -seam.y);
			BRegion near(source);
			near.OffsetBy(seam.x, seam.y);
			BRegion area(missing);
			area.IntersectWith(&near);
			area.Exclude(&inside);
			for (int32 j = 0; j < layers.CountItems(); j++) {
				Layer* other = layers.ItemAt(j);
				if (j != i && r5_find_seam(missing, layer->shape, source,
						other->grid, other->shape, seam))
					area.Include(&seam.area);
			}
			if (area.CountRects() == 0)
				continue;
			missing.Exclude(&area);
			seam.area = area;
			try {
				layer->seams.push_back(seam);
			} catch (...) {
				return;
			}
		}
	}
}


//!	Adds to \a region the pixels that are composed together with it.
void
Compositor::_GrowSeams(BRegion& region, const LayerList& layers) const
{
	bool grown = true;
	for (int32 pass = 0; grown && pass < 4; pass++) {
		grown = false;
		for (int32 i = 0; i < layers.CountItems(); i++) {
			const std::vector<r5_seam>& seams = layers.ItemAt(i)->seams;
			for (size_t j = 0; j < seams.size(); j++) {
				BRegion hit(seams[j].Source());
				hit.IntersectWith(&region);
				hit.OffsetBy(seams[j].x, seams[j].y);
				BRegion own(seams[j].area);
				own.IntersectWith(&region);
				hit.Include(&own);
				if (hit.CountRects() == 0)
					continue;
				BRegion source(hit);
				source.OffsetBy(-seams[j].x, -seams[j].y);
				hit.Include(&source);
				hit.Exclude(&region);
				if (hit.CountRects() > 0) {
					region.Include(&hit);
					grown = true;
				}
			}
		}
	}
}


/*!	The spare edge pixels of a window, copied inside the frame after all of
	the window is in it: its content, its glass and its shared views.
*/
void
Compositor::_RecordSeams(const Layer* layer, const BRegion& damage,
	uint64 frame, uint32 frameStride)
{
	CompositorVulkan* vk = fVulkan;
	VkMemoryBarrier barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT
		| VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	bool recorded = false;
	for (size_t i = 0; i < layer->seams.size(); i++) {
		const r5_seam& seam = layer->seams[i];
		BRegion part(seam.area);
		part.IntersectWith(&damage);
		for (int32 j = 0; j < part.CountRects(); j++) {
			if (!recorded) {
				recorded = true;
				vk->vkCmdPipelineBarrier(vk->commands,
					VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
						| VK_PIPELINE_STAGE_TRANSFER_BIT,
					VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
						| VK_PIPELINE_STAGE_TRANSFER_BIT,
					0, 1, &barrier, 0, NULL, 0, NULL);
				vk->vkCmdBindPipeline(vk->commands,
					VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipeline);
				push_compose_buffers(vk, (VkBuffer)frame, (VkBuffer)frame);
			}
			clipping_rect r = part.RectAtInt(j);
			compose_rect rect;
			memset(&rect, 0, sizeof(rect));
			rect.sourceStride = frameStride;
			rect.frameStride = frameStride;
			rect.frameX = r.left;
			rect.frameY = r.top;
			rect.sourceX = r.left - seam.x;
			rect.sourceY = r.top - seam.y;
			rect.width = r.right - r.left + 1;
			rect.height = r.bottom - r.top + 1;
			vk->vkCmdPushConstants(vk->commands, vk->pipelineLayout,
				VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(rect), &rect);
			vk->vkCmdDispatch(vk->commands, (rect.width + 15) / 16,
				(rect.height + 15) / 16, 1);
		}
	}
	if (recorded) {
		// the next window writes over it, or reads it for its glass
		vk->vkCmdPipelineBarrier(vk->commands,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			0, 1, &barrier, 0, NULL, 0, NULL);
	}
}


/*!	Display scaling: what a window looks like on one screen's grid, in
	pixels.
*/
struct Compositor::WindowShape {
	BRegion			full;
	BRegion			outline;
	// the pixels its units have on the grid of the screen (r5_seam)
	BRegion			grid;
	window_outline	rounded;
	clipping_rect	bounds;
};


//!	With all windows locked. False for a window without pixels.
bool
Compositor::_ShapeOf(Window* window, const r5_scale_map& map,
	WindowShape& shape)
{
	BRegion& full = shape.full;
	window->GetFullRegion(&full);
	// M13 step 4 (owner, 17 Nov 2026): the outline of a resize on
	// Lavapipe is not the window's: its buffer and shape stay the
	// window's own, so nothing is reallocated or redrawn while the
	// outline moves; _RecordOutline() draws it over the window
	BRegion& outline = shape.outline;
	::Decorator* outlined = window->Decorator();
	if (outlined != NULL && outlined->IsOutlineResizing()) {
		outlined->GetOutlineRegion(&outline);
		outlined->GetFootprintWithoutOutline(&full);
		full.Include(window->Frame());
	}
	// The round outline: the cut corners are not the window's (the
	// full region above has them out already, the outline's has not);
	// the arc's pixels are blended over what lies behind.
	// Display scaling: from here on everything is in pixels of the
	// screen. The identity map leaves it all as it is.
	window_outline& rounded = shape.rounded;
	BRegion& grid = shape.grid;
	if (map.IsIdentity())
		window->GetOutline(&rounded, true);
	else {
		if (map.IsFractional()) {
			grid = full;
			fDesktop->VirtualScreen().R5ToReal(grid, true);
		}
		map.ToReal(full);
		map.ToReal(outline);
		window->GetRealOutline(&rounded, map);
	}
	if (!rounded.IsSquare())
		full.Exclude(&rounded.cut);
	if (!full.Frame().IsValid())
		return false;
	shape.bounds = full.FrameInt();
	return true;
}


/*!	With all windows locked: where \a window is on the screen with the grid
	\a map, its round outline, its shadow and its glass.
*/
void
Compositor::_FillLayer(Layer* layer, Window* window, const r5_scale_map& map,
	const WindowShape& shape)
{
	Entry* entry = layer->entry.Get();
	const BRegion& full = shape.full;
	const window_outline& rounded = shape.rounded;
	const clipping_rect& bounds = shape.bounds;
	layer->scale = map.scale;
	layer->left = bounds.left;
	layer->top = bounds.top;
	layer->shape = full;
	layer->grid = shape.grid;
	layer->outline = shape.outline;
	if (!rounded.IsSquare()) {
		layer_round& round = layer->round;
		round.edge = rounded.edge;
		round.edge.IntersectWith(&full);
		round.area = rounded.area;
		round.area.IntersectWith(&full);
		round.cornerCount = rounded.cornerCount;
		memcpy(round.corners, rounded.corners,
			sizeof(window_corner) * rounded.cornerCount);
		// the decorator's own edge line, carried round the arc; none
		// for a window without one (review: no colour guessed from
		// the window's pixels)
		// (Deskbar styles: else the program's own line,
		// set_window_edge_line())
		rgb_color edgeColor;
		float edgeWidth = 0;
		if (window->GetEdgeLine(&edgeColor, &edgeWidth)
			&& edgeWidth > 0) {
			round.edgeColor = (uint32)edgeColor.blue
				| ((uint32)edgeColor.green << 8)
				| ((uint32)edgeColor.red << 16)
				| ((uint32)edgeColor.alpha << 24);
			round.edgeWidth = map.Length((int32)ceilf(edgeWidth));
			// a line of one unit has the width of all others, on the sides
			// the decorator draws it
			if (edgeWidth <= 1)
				round.edgeWidth = R5ThinLines::Width(map.scale);
		}
	}
	// what hides the windows below: the shape without the arc
	BRegion solid(full);
	solid.Exclude(&layer->round.edge);

	// M11 step 4: the shadow and the glass of this window, from its
	// decorator's hooks (decision 10) and the glass views.
	uint32 effects = fEffects;
	int32 strength = fStrength;
	::Decorator* decorator = window->Decorator();
	bool menu = window->Feel() == kMenuWindowFeel;
	// Deskbar styles (set_window_shadow()): 1 the full shadow whatever
	// the focus, 2 the same without the offset; also for a window
	// without a decorator. None at all when the tab is a button
	// (set_window_tab_button()).
	int32 shadowKind = window->ShadowKind();
	if ((effects & kWindowEffectShadow) != 0 && window->TabButton() == 0
		&& (decorator != NULL || menu || shadowKind != 0)) {
		layer->shadowSmall = shadowKind == 0
			&& (!window->IsFocus() || menu);
		layer->shadowFlat = shadowKind == 2;
		window_shadow_geometry shadow = window_shadow_for(strength,
			layer->shadowSmall, map.scale);
		if (layer->shadowFlat)
			shadow.offset = 0;
		int32 extentLeft;
		int32 extentTop;
		int32 extentRight;
		int32 extentBottom;
		// A round window gets the full soft shadow of the step, not a
		// decorator's short one (review: Haiku's bordered look cut a
		// 15 px blur at 1 to 2 px, a hard edge round the arc). The
		// blur of its round shape fades out round by itself.
		if (decorator != NULL && rounded.IsSquare() && shadowKind == 0) {
			BRect extent;
			decorator->GetShadowExtent(&extent);
			extentLeft = (int32)extent.left;
			extentTop = (int32)extent.top;
			extentRight = (int32)extent.right;
			extentBottom = (int32)extent.bottom;
		} else {
			window_shadow_extent(strength, &extentLeft, &extentTop,
				&extentRight, &extentBottom);
			if (layer->shadowFlat) {
				extentTop = shadow.reach;
				extentBottom = shadow.reach;
			}
		}
		// the decorator's extent and the step's are logical
		if (!map.IsIdentity()) {
			extentLeft = (int32)ceilf(extentLeft * map.scale);
			extentTop = (int32)ceilf(extentTop * map.scale);
			extentRight = (int32)ceilf(extentRight * map.scale);
			extentBottom = (int32)ceilf(extentBottom * map.scale);
		}
		clipping_rect area;
		area.left = max_c(bounds.left - shadow.reach,
			bounds.left - extentLeft);
		area.top = max_c(bounds.top - shadow.reach + shadow.offset,
			bounds.top - extentTop);
		area.right = min_c(bounds.right + shadow.reach,
			bounds.right + extentRight);
		area.bottom = min_c(bounds.bottom + shadow.reach + shadow.offset,
			bounds.bottom + extentBottom);
		if (area.left <= area.right && area.top <= area.bottom) {
			layer->shadowArea.Set(area);
			// under the arc too: its pixels are blended over the shadow
			layer->shadowArea.Exclude(&solid);
		}
		layer->shadow = layer->shadowArea.CountRects() > 0;
	}
	if ((effects & kWindowEffectFrostedGlass) != 0) {
		if (decorator != NULL) {
			decorator->GetGlassRegion(&layer->glassFixed);
			map.ToReal(layer->glassFixed);
			layer->glassFixed.IntersectWith(&full);
		}
		// 9 Dec 2026: the colours of its glass views, where they are now
		_UpdateGlassTints(entry, window, map);
		// A window with a glass view uses the alpha of its content;
		// only glass views are filled with alpha 0 (View::Draw).
		// 14 Dec 2026 (performance audit P2): only where its glass
		// views are, their children included (View::AddGlassTints(),
		// the areas _UpdateGlassTints() just took), not the whole
		// content: the rest of the window is drawn with alpha 255 and
		// got the blur for nothing. A glass view that moves or
		// resizes comes through here again (GlassAreaMoved()).
		if (entry->hasGlassViews) {
			BRegion content;
			window->GetContentRegion(&content);
			map.ToReal(content);
			{
				BAutolock _(fTintLock);
				for (int32 i = 0; i < entry->glassTints.CountItems(); i++)
					layer->glassAlpha.Include(
						&entry->glassTints.ItemAt(i)->region);
			}
			entry->glassArea = layer->glassAlpha;
			layer->glassAlpha.IntersectWith(&content);
			layer->glassAlpha.IntersectWith(&full);
			layer->glassAlpha.Exclude(&layer->glassFixed);
		}
	}
}


/*!	Display scaling, a scale per screen: \a window is drawn once, for its
	home screen (Desktop::_R5SetHome()). On every other screen it reaches whose
	grid is another one, it gets a layer of its own in \a parts: the same
	picture resampled for that screen (_RecordParts()), with the shadow, the
	corners and the glass made there. Its own layer shows on the rest. With
	all windows and fEntryLock locked.
*/
void
Compositor::_AddParts(Layer* layer, Window* window, const r5_scale_map& map,
	LayerList& parts)
{
	Entry* entry = layer->entry.Get();
	const ::VirtualScreen& screens = fDesktop->VirtualScreen();
	::VirtualScreen::r5_part found[::VirtualScreen::kR5MaxPlaces + 1];
	int32 count = 0;
	if (screens.R5IsScaled()) {
		BRegion full;
		window->GetFullRegion(&full);
		// with its shadow, and one unit more: a window that ends at the edge
		// of its screen has its last pixel there (_FindSeams())
		window_shadow_geometry shadow = window_shadow_for(fStrength, false);
		int32 reach = 1 + (layer->shadow ? shadow.reach + shadow.offset : 0);
		BRect frame = full.Frame();
		frame.InsetBy(-reach, -reach);
		count = screens.R5PartsFor(window->R5Anchor(), window->R5Home(), frame,
			found, B_COUNT_OF(found), window->Feel() == kDesktopWindowFeel);
	}
	if (count < 2) {
		entry->parts.clear();
		return;
	}

	BRegion rest;
	screens.R5GetRealRegion(rest);
	for (size_t i = 0; i < entry->parts.size(); i++)
		entry->parts[i]->partUsed = false;
	for (int32 i = 1; i < count; i++) {
		BRegion screen(found[i].real);
		rest.Exclude(&screen);
		// a desktop window begins and ends with the screen's own pixels
		const r5_scale_map& place = window->Feel() == kDesktopWindowFeel
			? found[i].grid : found[i].map;
		WindowShape shape;
		if (!_ShapeOf(window, place, shape))
			continue;

		BReference<Entry> own;
		for (size_t j = 0; j < entry->parts.size(); j++) {
			if (entry->parts[j]->partScreen == found[i].real)
				own = entry->parts[j];
		}
		bool added = !own.IsSet();
		if (added)
			own.SetTo(new(std::nothrow) Entry(NULL, NULL), true);
		Layer* part = new(std::nothrow) Layer;
		if (!own.IsSet() || part == NULL) {
			delete part;
			continue;
		}
		own->partScreen = found[i].real;
		own->hasGlassViews = entry->hasGlassViews;
		part->entry = own;
		part->base.SetTo(entry);
		_FillLayer(part, window, place, shape);
		part->ClipTo(screen);
		if (part->shape.CountRects() == 0 && !part->shadow
			&& part->outline.CountRects() == 0) {
			delete part;
			continue;
		}

		// Tracker's desktop window lies on every screen: only this one's
		// piece of it. Any other window whole: its size does not change while
		// it is moved.
		if (window->Feel() == kDesktopWindowFeel) {
			clipping_rect piece = part->shape.FrameInt();
			part->left = piece.left;
			part->top = piece.top;
			shape.bounds = piece;
		}
		uint32 width = shape.bounds.right - shape.bounds.left + 1;
		uint32 height = shape.bounds.bottom - shape.bounds.top + 1;
		WindowBuffer* buffer = own->partBuffer.Get();
		bool fits = buffer != NULL && buffer->Width() == width
			&& buffer->Height() == height
			&& buffer->Generation() == fGeneration;

		// The wallpaper there: app_server knows all of it and draws it for
		// this screen, so it is as sharp as on the main one. DrawParts()
		// draws it again when it changes.
		View* view = window->R5ScreenView(found[i].frame);
		if (view == NULL)
			own->partDrawn = false;
		else if (added || (own->partDrawn && !fits)
			|| own->partGrid != found[i].grid
			|| memcmp(&own->partPixels, &shape.bounds,
				sizeof(clipping_rect)) != 0) {
			// not again at each pass when there was no memory for it
			bigtime_t start = system_time();
			BReference<UtilityBitmap> picture(view->R5DrawForScreen(
				found[i].grid, shape.bounds), true);
			BReference<WindowBuffer> drawn(_KeepPart(picture), true);
			own->partDrawn = drawn.IsSet();
			log_line("wallpaper for a screen at %d %%: %" B_PRIu32 "x%"
				B_PRIu32 " pixels, %s, %" B_PRId64 " us",
				(int)(found[i].grid.scale * 100 + 0.5f), width, height,
				own->partDrawn ? "drawn" : "resampled",
				system_time() - start);
			if (own->partDrawn) {
				own->partBuffer = drawn;
				fits = true;
			}
		}
		own->partGrid = found[i].grid;
		own->partFrame = found[i].frame;
		own->partPixels = shape.bounds;

		if (!fits) {
			own->partBuffer.SetTo(_AllocateDeviceBuffer(width, height), true);
			if (!own->partBuffer.IsSet()) {
				if (!entry->partLogged) {
					entry->partLogged = true;
					log_line("window not shown on a screen with another "
						"scale: window memory");
				}
				delete part;
				continue;
			}
		}
		if (added) {
			try {
				entry->parts.push_back(own);
			} catch (...) {
				delete part;
				continue;
			}
		}
		own->partUsed = true;
		part->buffer = own->partBuffer;
		part->partRatio = found[i].map.scale / map.scale;
		part->partX = found[i].map.realLeft;
		part->partY = found[i].map.realTop;
		part->baseX = map.realLeft;
		part->baseY = map.realTop;
		part->partDrawn = own->partDrawn;
		part->partFresh = true;
		if (!parts.AddItem(part))
			delete part;
	}
	layer->ClipTo(rest);
	for (size_t i = entry->parts.size(); i-- > 0;) {
		if (!entry->parts[i]->partUsed)
			entry->parts.erase(entry->parts.begin() + i);
	}
}


/*!	The picture of a part (View::R5DrawForScreen()) in memory the compose
	reads. NULL without a picture or without window memory: the part is then
	resampled as any other.
*/
WindowBuffer*
Compositor::_KeepPart(const ServerBitmap* picture)
{
	if (picture == NULL)
		return NULL;
	WindowBuffer* buffer = _AllocateBuffer(picture->Width(),
		picture->Height());
	if (buffer == NULL)
		return NULL;
	const uint8* from = picture->Bits();
	uint8* to = (uint8*)buffer->Bits();
	for (uint32 y = 0; y < buffer->Height(); y++) {
		memcpy(to, from, buffer->BytesPerRow());
		from += picture->BytesPerRow();
		to += buffer->BytesPerRow();
	}
	buffer->MarkShown();
	return buffer;
}


/*!	From View::Draw(), before the view is drawn for the window's own screen:
	the damage of that drawing shows the new picture. A frame in flight keeps
	the buffer it reads.
*/
void
Compositor::DrawParts(Window* window, View* view)
{
	if (window == NULL || !fDesktop->VirtualScreen().R5IsScaled())
		return;

	struct part_picture {
		BReference<Entry>	part;
		clipping_rect		pixels;
		r5_scale_map		grid;
		BRect				frame;
	} pictures[::VirtualScreen::kR5MaxPlaces];
	int32 count = 0;
	{
		BAutolock _(fEntryLock);
		Entry* entry = IsActive() ? _FindEntry(window) : NULL;
		if (entry == NULL || entry->parts.empty())
			return;
		const BRect area = view->R5ScreenFrame();
		for (size_t i = 0; i < entry->parts.size()
				&& count < (int32)B_COUNT_OF(pictures); i++) {
			Entry* part = entry->parts[i].Get();
			if (!part->partFrame.Intersects(area))
				continue;
			pictures[count].part.SetTo(part);
			pictures[count].pixels = part->partPixels;
			pictures[count].grid = part->partGrid;
			pictures[count].frame = part->partFrame;
			count++;
		}
	}

	// The window is locked, so its parts keep their places meanwhile.
	for (int32 i = 0; i < count; i++) {
		Entry* part = pictures[i].part.Get();
		View* shown = window->R5ScreenView(pictures[i].frame);
		BReference<UtilityBitmap> picture;
		if (shown != NULL) {
			picture.SetTo(shown->R5DrawForScreen(pictures[i].grid,
				pictures[i].pixels), true);
		}

		BAutolock _(fEntryLock);
		if (!IsActive())
			return;
		BReference<WindowBuffer> drawn(_KeepPart(picture), true);
		if (!drawn.IsSet() && !part->partDrawn)
			continue;
		part->partDrawn = drawn.IsSet();
		if (part->partDrawn)
			part->partBuffer = drawn;
		BAutolock layerLock(fLayerLock);
		for (int32 j = 0; j < fLayers->CountItems(); j++) {
			Layer* layer = fLayers->ItemAt(j);
			if (layer->entry.Get() != part)
				continue;
			layer->buffer = part->partBuffer;
			layer->partDrawn = part->partDrawn;
			layer->partFresh = true;
		}
	}
}


/*!	Compose thread: what changed in a window that lies on a screen with
	another scale changed there too. The rest of its damage (\a generic: a
	shared view) is only composed again.
*/
void
Compositor::_TakePartDamage(BRegion& damage, BRegion& generic)
{
	BAutolock entryLock(fEntryLock);
	BAutolock _(fLayerLock);
	const Layer* own = NULL;
	for (int32 i = 0; i < fLayers->CountItems(); i++) {
		const Layer* layer = fLayers->ItemAt(i);
		if (!layer->base.IsSet()) {
			own = layer;
			continue;
		}
		if (own == NULL || own->entry.Get() != layer->base.Get())
			continue;
		BRegion changed = layer->FromBase(own->entry->takenDamage);
		layer->entry->partStale.Include(&changed);
		changed.IntersectWith(&layer->shape);
		layer->entry->takenDamage = changed;
		damage.Include(&changed);

		BRegion views(generic);
		views.IntersectWith(&own->Whole());
		views = layer->FromBase(views);
		views.IntersectWith(&layer->shape);
		damage.Include(&views);
		generic.Include(&views);
	}
}


/*!	In _Compose(), before the layers: the pictures of the windows for the
	screens with another scale, where they changed (mode 8 of effects.comp).
*/
void
Compositor::_RecordParts(const LayerList& layers)
{
	CompositorVulkan* vk = fVulkan;
	const Layer* own = NULL;
	bool recorded = false;
	for (int32 i = 0; i < layers.CountItems(); i++) {
		const Layer* layer = layers.ItemAt(i);
		if (!layer->base.IsSet()) {
			own = layer;
			continue;
		}
		if (own == NULL || own->entry.Get() != layer->base.Get()
			|| !own->HasPixels() || !layer->buffer.IsSet())
			continue;
		BRegion stale(layer->entry->partStale);
		BRegion pixels(layer->PixelRect());
		stale.IntersectWith(&pixels);
		layer->entry->partStale.MakeEmpty();
		if (stale.CountRects() == 0 || layer->partDrawn)
			continue;

		if (!recorded) {
			recorded = true;
			vk->vkCmdBindPipeline(vk->commands,
				VK_PIPELINE_BIND_POINT_COMPUTE, vk->effectsPipeline);
		}
		bool fromImage = own->image.IsSet();
		VkBuffer target = (VkBuffer)layer->buffer->VulkanBuffer();
		push_effect_buffers(vk, fromImage
				? target : (VkBuffer)own->buffer->VulkanBuffer(),
			target, target,
			fromImage ? (VkImageView)own->image->View() : VK_NULL_HANDLE);
		effect_rect effect;
		memset(&effect, 0, sizeof(effect));
		effect.mode = kEffectOver | kEffectEnlarge
			| (fromImage ? kEffectFromImage : 0);
		effect.amount = kEffectKeepAlpha;
		effect.offset = layer->partRatio;
		effect.targetStride = layer->buffer->Width();
		BRect source = own->PixelRect();
		effect.sourceStride = own->buffer->Width();
		effect.sourceWidth = source.IntegerWidth() + 1;
		effect.sourceHeight = source.IntegerHeight() + 1;
		// the window's corner in the source; past its edge the last pixel
		effect.shape[12] = layer->baseX - own->SourceLeft();
		effect.shape[13] = layer->baseY - own->SourceTop();
		for (int32 j = 0; j < stale.CountRects(); j++) {
			clipping_rect r = stale.RectAtInt(j);
			effect.width = r.right - r.left + 1;
			effect.height = r.bottom - r.top + 1;
			effect.targetX = r.left - layer->left;
			effect.targetY = r.top - layer->top;
			// signed: the tab lies above the window's corner
			effect.sourceX = (uint32)(r.left - layer->partX);
			effect.sourceY = (uint32)(r.top - layer->partY);
			dispatch_effect(vk, effect);
		}
	}
	if (!recorded)
		return;
	VkMemoryBarrier barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT
		| VK_ACCESS_TRANSFER_READ_BIT;
	vk->vkCmdPipelineBarrier(vk->commands,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		0, 1, &barrier, 0, NULL, 0, NULL);
}


/*!	A shared view as \a layer shows it, NULL when it is of another window.
	On a part it is enlarged or reduced from the program's own image.
*/
/*static*/ Compositor::ShareDraw*
Compositor::_ShareOn(const Layer* layer, ShareDraw* draw, ShareDraw& mapped)
{
	if (draw->window == NULL || draw->window != layer->Owner()->window)
		return NULL;
	if (!layer->base.IsSet())
		return draw;

	const float ratio = layer->partRatio;
	mapped = *draw;
	mapped.scale = draw->scale * ratio;
	mapped.left = layer->partX
		+ (int32)floorf((draw->left - layer->baseX) * ratio + 0.5f);
	mapped.top = layer->partY
		+ (int32)floorf((draw->top - layer->baseY) * ratio + 0.5f);
	mapped.shownWidth = (uint32)floorf(draw->width * mapped.scale + 0.5f);
	mapped.shownHeight = (uint32)floorf(draw->height * mapped.scale + 0.5f);
	mapped.shape.MakeEmpty();
	for (int32 i = 0; i < draw->shape.CountRects(); i++) {
		clipping_rect r = draw->shape.RectAtInt(i);
		r.left = layer->partX
			+ (int32)floorf((r.left - layer->baseX) * ratio + 0.5f);
		r.top = layer->partY
			+ (int32)floorf((r.top - layer->baseY) * ratio + 0.5f);
		r.right = layer->partX
			+ (int32)floorf((r.right + 1 - layer->baseX) * ratio + 0.5f) - 1;
		r.bottom = layer->partY
			+ (int32)floorf((r.bottom + 1 - layer->baseY) * ratio + 0.5f) - 1;
		mapped.shape.Include(r);
	}
	ShareDraw* shown = &mapped;
	return shown;
}
// SPDX-SnippetEnd


/*!	Called at the end of every clipping rebuild, with all windows locked.
	Allocates the buffer of a window on its first show and on a resize,
	moves the Painter view on a move, and damages what changed on screen.
*/
void
Compositor::ClippingChanged()
{
	if (!IsActive())
		return;

	LayerList* layers = new(std::nothrow) LayerList(20);
	if (layers == NULL)
		return;

	BObjectList<Window, false> fresh(10);
	BRegion damage;
	int32 workspace = fDesktop->CurrentWorkspace();
	// M11 review: a window that was not on screen in the last pass
	// (hidden, another workspace) was resized without a redraw.
	bigtime_t previousPass = fClipPassTime;
	fClipPassTime = system_time();

	// M11 step 4b: a workspace switch slides; it opens and closes nothing
	bool animations = (fEffects & kWindowEffectAnimations) != 0;
	bool switched = fLastWorkspace >= 0 && workspace != fLastWorkspace;
	if (switched && animations) {
		BAutolock _(fAnimLock);
		fSlideDirection = workspace > fLastWorkspace ? 1 : -1;
		fSlideStart = system_time();
		fSlideSnapshot = true;
		fSlideFrames = 0;
		fSlideActive = true;
	}
	fLastWorkspace = workspace;

	fEntryLock.Lock();
	for (Window* window = fDesktop->CurrentWindows().FirstWindow();
			window != NULL; window = window->NextWindow(workspace)) {
		if (window->IsHidden() || window->IsOffscreenWindow())
			continue;
		// Stacked windows lie exactly behind the one on top, and only that
		// one has the tabs and the frame in its buffer. What the others have
		// there is not drawn: black, seen through the glass of the tabs
		// (#6327). They take part again when they come on top.
		Window* top = window->TopLayerStackWindow();
		if (top != NULL && top != window && !top->IsHidden()
			&& top->InWorkspace(workspace))
			continue;
		Entry* entry = _FindEntry(window);
		if (entry == NULL)
			continue;

		const r5_scale_map map = window->R5Map();
		WindowShape shape;
		if (!_ShapeOf(window, map, shape))
			continue;
		const clipping_rect bounds = shape.bounds;
		uint32 width = bounds.right - bounds.left + 1;
		uint32 height = bounds.bottom - bounds.top + 1;

		WindowHWInterface* iface = entry->iface;
		WindowBuffer* buffer = iface->Buffer();
		bool firstBuffer = buffer == NULL;
		bool wasOnScreen = entry->lastShown >= previousPass;
		if (buffer == NULL || buffer->Width() != width
			|| buffer->Height() != height) {
			// M13 step 2: a window that Skia draws gets no memory; the
			// compositor samples its image. 7 Dec 2026 (Skia CPU): a raster
			// window draws into memory, as Painter's.
			SkiaDrawingEngine* skiaEngine = dynamic_cast<SkiaDrawingEngine*>(
				window->GetDrawingEngine());
			bool skiaWindow = fSkia != NULL && !fSkia->IsShutDown()
				&& skiaEngine != NULL && !skiaEngine->IsRaster();
			// 7 Dec 2026 (audit A3-1, A2-3, owner: "Skia CPU voor dat
			// venster"): a window larger than the device's images draws
			// with Skia raster into memory; the others stay on the GPU
			if (skiaWindow && !SkiaGpu::ImageFits((int32)width,
					(int32)height)) {
				skiaEngine->SwitchToRaster();
				skiaWindow = false;
				log_line("gpu draw raster for a window of %" B_PRIu32 "x%"
					B_PRIu32 " (device limit)", width, height);
			}
			WindowBuffer* newBuffer = _AllocateOrMakeRoom(width, height,
				entry, !skiaWindow);
			if (newBuffer == NULL) {
				fEntryLock.Unlock();
				delete layers;
				// #6383: over the budget, or did the GPU driver refuse?
				log_line("no room for a window of %" B_PRIu32 "x%" B_PRIu32
					": window memory %" B_PRId64 " of %" B_PRIu64 " KB",
					width, height,
					atomic_get64(&gCompositorTotalWindowBytes) / 1024,
					fBudget / 1024);
				// Not enough room for a window on this workspace: the
				// CPU mode for the rest of the session. The compose
				// thread switches, because that takes the window lock.
				BAutolock damageLock(fDamageLock);
				fOutOfMemory = true;
				release_sem(fWakeSem);
				return;
			}
			if (buffer != NULL) {
				// Keep what was drawn where the two overlap on screen; the
				// window draws the new parts itself. The overlap is found
				// in screen coordinates, so a window that grows to the left
				// or to the top (an outline, an edge drag) keeps its pixels
				// in place.
				int32 left = max_c(bounds.left, iface->Left());
				int32 top = max_c(bounds.top, iface->Top());
				int32 right = min_c(bounds.right,
					iface->Left() + (int32)buffer->Width() - 1);
				int32 bottom = min_c(bounds.bottom,
					iface->Top() + (int32)buffer->Height() - 1);
				if (newBuffer->Bits() == NULL || buffer->Bits() == NULL)
					bottom = top - 1;
				// M13 step 2: the new buffer shows the old image, at its
				// place on screen, until the window's new one is drawn
				int32 imageX;
				int32 imageY;
				SkiaImage* image = buffer->AcquireImage(&imageX, &imageY);
				if (image != NULL) {
					newBuffer->SetImage(image,
						iface->Left() + imageX - bounds.left,
						iface->Top() + imageY - bounds.top);
					image->ReleaseReference();
				}
				for (int32 y = top; y <= bottom && left <= right; y++) {
					memcpy((uint8*)newBuffer->Bits()
							+ (y - bounds.top) * newBuffer->BytesPerRow()
							+ (left - bounds.left) * 4,
						(uint8*)buffer->Bits()
							+ (y - iface->Top()) * buffer->BytesPerRow()
							+ (left - iface->Left()) * 4,
						(right - left + 1) * 4);
				}
				// M11 review: its new parts got no redraw while it was
				// off screen; _ShowWindow redraws only what is visible.
				// Display scaling: another scale draws everything again.
				if (!wasOnScreen || iface->Map().scale != map.scale)
					fresh.AddItem(window);
			} else {
				fresh.AddItem(window);
			}
			iface->SetBuffer(newBuffer, bounds.left, bounds.top, map);
			newBuffer->ReleaseReference();
		} else if (iface->Left() != bounds.left || iface->Top() != bounds.top
			|| iface->Map() != map)
			iface->SetBuffer(buffer, bounds.left, bounds.top, map);

		entry->lastShown = system_time();
		Layer* layer = new(std::nothrow) Layer;
		if (layer == NULL)
			continue;
		layer->entry.SetTo(entry);
		layer->buffer.SetTo(iface->Buffer());
		_FillLayer(layer, window, map, shape);
		LayerList parts(4);
		_AddParts(layer, window, map, parts);

		// M11 step 4b: a window that shows for the first time opens.
		// Notifications (29 Nov 2026): a window with its own transition
		// (set_window_transition()), also without a decorator, opens on
		// every show: it was not on screen in the last pass.
		bool transition = window->HasTransition();
		layer->animatable = (transition || (window->Decorator() != NULL
				&& window->Feel() != kMenuWindowFeel))
			&& !window->ServerWindow()->IsDirectlyAccessing();
		bool opens = transition
			? !wasOnScreen && window->TransitionShow() > 0 : firstBuffer;
		{
			BAutolock _(fAnimLock);
			entry->transition = transition;
			entry->transitionHide = window->TransitionHide();
		}
		if (opens && animations && !switched && layer->animatable) {
			BAutolock _(fAnimLock);
			entry->animOpen = true;
			entry->animStart = system_time();
			entry->animFrom = 0;
			entry->animFrames = 0;
			entry->animLength = transition ? window->TransitionShow()
				: kOpenAnimation;
			entry->animSlide = transition;
			entry->animShiftX = 0;
			entry->animShiftY = 0;
			if (transition) {
				int32 distance = (int32)roundf(window->TransitionDistance()
					* map.scale);
				switch (window->TransitionEdge()) {
					case 1:
						// from the left
						entry->animShiftX = -distance;
						break;
					case 2:
						// from the top
						entry->animShiftY = -distance;
						break;
					case 3:
						// from the right
						entry->animShiftX = distance;
						break;
					case 4:
						// from the bottom
						entry->animShiftY = distance;
						break;
					default:
						break;
				}
			}
			entry->animArea.MakeEmpty();
		}
		{
			// A window that grows or moves while it opens (a layout after
			// its first show): the last frame must cover where it is now.
			BAutolock _(fAnimLock);
			for (int32 i = -1; entry->animOpen && i < parts.CountItems();
					i++) {
				Layer* shown = i < 0 ? layer : parts.ItemAt(i);
				entry->animArea.Include(&shown->shape);
				entry->animArea.Include(&shown->shadowArea);
			}
		}
		layers->AddItem(layer);
		while (Layer* part = parts.RemoveItemAt(0)) {
			part->animatable = layer->animatable;
			if (!layers->AddItem(part))
				delete part;
		}
	}
	// a window that is not on screen keeps no picture for another scale
	for (int32 i = 0; i < fEntries.CountItems(); i++) {
		Entry* entry = fEntries.ItemAt(i);
		if (entry->lastShown < fClipPassTime)
			entry->parts.clear();
	}
	fEntryLock.Unlock();

	bool grids = false;
	for (int32 i = 0; !grids && i < layers->CountItems(); i++)
		grids = layers->ItemAt(i)->grid.CountRects() > 0;
	if (grids)
		_FindSeams(*layers);

	// M11 step 3b: where each shared view is now. A view that moved or
	// changed its shape is damaged where it was and where it is.
	{
		BAutolock shareLock(fShareLock);
		for (int32 i = 0; i < fShares.CountItems(); i++) {
			Share* share = fShares.ItemAt(i);
			BRegion before = share->shape;
			int32 left = share->left;
			int32 top = share->top;
			_ShareShape(share);
			if (before == share->shape && left == share->left
				&& top == share->top)
				continue;
			damage.Include(&before);
			damage.Include(&share->shape);
		}
	}

	// What changed on screen: a window that came, went, moved, changed
	// shape or changed its place in the stack. M11 step 4: with its
	// shadow, and told to the compose as that window's own change, so the
	// glass of the windows above it is blurred again there; a window that
	// went is nobody's.
	struct WindowDamage {
		WindowHWInterface*	iface;
		BRegion				region;
	};
	BObjectList<WindowDamage, true> windowDamage(10);
	fLayerLock.Lock();
	LayerList* old = fLayers;
	int32 count = max_c(old->CountItems(), layers->CountItems());
	for (int32 i = 0; i < count; i++) {
		Layer* before = old->ItemAt(i);
		Layer* after = layers->ItemAt(i);
		if (before != NULL && after != NULL
			&& before->entry.Get() == after->entry.Get()
			&& before->buffer.Get() == after->buffer.Get()
			&& before->left == after->left && before->top == after->top
			&& before->shape == after->shape
			&& before->shadow == after->shadow
			&& before->shadowSmall == after->shadowSmall
			&& before->shadowFlat == after->shadowFlat
			&& before->shadowArea == after->shadowArea
			&& before->glassFixed == after->glassFixed
			&& before->glassAlpha == after->glassAlpha
			// the round outline: its corners and its edge line
			&& before->round.area == after->round.area
			&& before->round.edgeColor == after->round.edgeColor
			&& before->round.edgeWidth == after->round.edgeWidth
			&& same_seams(before->seams, after->seams)
			&& before->scale == after->scale
			&& before->clipped == after->clipped
			&& before->clip == after->clip) {
			// M13 step 4 (review): a step of the outline alone damages
			// where it was and where it is, not the window
			if (!(before->outline == after->outline)) {
				damage.Include(&before->outline);
				damage.Include(&after->outline);
			}
			continue;
		}
		for (int32 side = 0; side < 2; side++) {
			Layer* layer = side == 0 ? before : after;
			if (layer == NULL)
				continue;
			BRegion area(layer->shape);
			area.Include(&layer->shadowArea);
			// M13 step 4: where the outline was and where it is
			area.Include(&layer->outline);
			for (size_t j = 0; j < layer->seams.size(); j++)
				area.Include(&layer->seams[j].area);
			bool stays = false;
			for (int32 j = 0; !stays && j < layers->CountItems(); j++)
				stays = layers->ItemAt(j)->Owner() == layer->Owner();
			// M11 step 4b: a window that closed (not one that went to
			// Deskbar or to another workspace) fades and shrinks away
			Window* gone = layer->Owner()->window;
			// 14 Dec 2026 (performance audit P23): none while hidden or
			// paused; nothing composes them then and they kept their
			// window buffers until the desktop came back
			if (side == 0 && !stays && animations && !switched
				&& !fHidden && !fPaused
				&& layer->animatable && layer->buffer.IsSet()
				&& (!layer->Owner()->transition
					|| layer->Owner()->transitionHide > 0)
				&& (gone == NULL
					|| (gone->IsHidden() && !gone->IsMinimized()))) {
				Ghost* ghost = new(std::nothrow) Ghost;
				if (ghost != NULL) {
					BAutolock _(fAnimLock);
					Entry* entry = layer->Owner();
					ghost->entry.SetTo(entry);
					ghost->buffer = layer->buffer;
					ghost->left = layer->left;
					ghost->top = layer->top;
					ghost->shape = layer->shape;
					ghost->round = layer->round;
					ghost->clipped = layer->clipped;
					ghost->clip = layer->clip;
					ghost->whole = layer->whole;
					ghost->area = area;
					ghost->start = system_time();
					// set_window_transition(): its own length, no shrink
					ghost->slide = entry->transition;
					ghost->length = entry->transition
						? entry->transitionHide : kCloseAnimation;
					// from where a running open animation is
					ghost->from = 1.0f;
					if (entry->animOpen) {
						ghost->from = entry->animFrom + (1.0f - entry->animFrom)
							* ease_out((float)(ghost->start - entry->animStart)
								/ entry->animLength);
						entry->animOpen = false;
					}
					// a part closes as its window's own layer, before it
					for (int32 j = 0; layer->base.IsSet()
							&& j < fGhosts.CountItems(); j++) {
						Ghost* own = fGhosts.ItemAt(j);
						if (own->entry.Get() == entry) {
							ghost->start = own->start;
							ghost->from = own->from;
						}
					}
					ghost->visible = ghost->from;
					ghost->frames = 0;
					if (!fGhosts.AddItem(ghost))
						delete ghost;
				}
			}
			WindowDamage* item = stays && !layer->base.IsSet()
				? new(std::nothrow) WindowDamage : NULL;
			if (item != NULL) {
				item->iface = layer->entry->iface;
				item->region = area;
				if (!windowDamage.AddItem(item)) {
					delete item;
					item = NULL;
				}
			}
			if (item == NULL)
				damage.Include(&area);
		}
	}
	fLayers = layers;
	fLayerLock.Unlock();
	// old still holds its entries, so each interface is alive here
	for (int32 i = 0; i < windowDamage.CountItems(); i++) {
		WindowDamage* item = windowDamage.ItemAt(i);
		Damage(item->region, item->iface);
	}
	delete old;

	// A window that got its first buffer draws all of it once.
	for (int32 i = 0; i < fresh.CountItems(); i++) {
		Window* window = fresh.ItemAt(i);
		BRegion full;
		window->GetFullRegion(&full);
		window->ProcessDirtyRegion(full, full);
	}

	Damage(damage);
}


void
Compositor::SetBackgroundColor(rgb_color color)
{
	uint32 pixel = 0xff000000 | ((uint32)color.red << 16)
		| ((uint32)color.green << 8) | color.blue;
	if (pixel == fBackground)
		return;
	fBackground = pixel;
	BRegion screen(BRect(0, 0, (float)fFrameWidth - 1,
		(float)fFrameHeight - 1));
	Damage(screen);
}


void
Compositor::Damage(const BRegion& region)
{
	Damage(region, NULL);
}


void
Compositor::Damage(const BRegion& region, WindowHWInterface* source)
{
	if (!IsActive() || region.CountRects() == 0)
		return;
	// GPU perf round 1, C1: the wake that starts a frame reschedules, so
	// the compose thread (B_URGENT_DISPLAY_PRIORITY) runs at once instead
	// of at the caller's next reschedule; it is released after the damage
	// lock, which that thread takes first
	bool wake = false;
	{
		BAutolock _(fDamageLock);
		fDamage.Include(&region);
		// M13 step 0: the mouse move this damage answers, if it is recent.
		// Use a 50 ms window so an idle mouse move is not attributed to an
		// unrelated 250 ms cursor blink.
		int64 input = atomic_get_and_set64(&sInputWhen, 0);
		if (input != 0 && fFrameInput == 0 && system_time() - input < 50000)
			fFrameInput = input;
		// M11 step 4: who changed it, for the kept blur of the glass
		if (source != NULL)
			source->ContentDamage().Include(&region);
		else
			fGenericDamage.Include(&region);
		if (!fWakePending) {
			fWakePending = true;
			wake = true;
		}
	}
	if (wake)
		release_sem(fWakeSem);
}


void
Compositor::DamageLogical(const BRegion& region)
{
	if (fScale == 1.0f) {
		Damage(region);
		return;
	}
	BRegion real(region);
	fDesktop->VirtualScreen().R5ToReal(real);
	Damage(real);
}


/*!	Display scaling: the window effects' lengths follow the scale. A mask or
	a blur kept from the scale before is made again (_EnsureShadowMask(),
	_PrepareEffects()).
*/
void
Compositor::SetScale(float scale)
{
	fScale = scale;
}


float
Compositor::WantedScale() const
{
	return fPaused ? 1.0f : ResumeScale();
}


float
Compositor::ResumeScale() const
{
	return CanScale() ? fChosenScale : 1.0f;
}


bool
Compositor::CanScale() const
{
	return fActive && fSkia != NULL && !fSkia->IsShutDown();
}


/*!	The scale the person chose, with all windows locked. A pause for a
	BDirectWindow ends when the desktop is scaled (it has its own memory
	then), so the compose thread looks at it again.
*/
void
Compositor::SetChosenScale(float scale)
{
	if (scale == fChosenScale)
		return;
	fChosenScale = scale;
	if (fPaused) {
		fModePending = true;
		release_sem(fWakeSem);
	}
}


//	#pragma mark - window effects (M11 step 4)


void
Compositor::SetDarkGlass(bool dark)
{
	int32 value = dark ? 1 : 0;
	if (atomic_get_and_set(&fDarkGlass, value) == value || !GlassActive())
		return;

	// #6044: the glass that is on screen now has the other blur
	BRegion screen(BRect(0, 0, (float)fFrameWidth - 1,
		(float)fFrameHeight - 1));
	Damage(screen);
}


void
Compositor::SetInitialEffects(uint32 effects, int32 strength)
{
	fEffects = effects & kWindowEffectsAll;
	fStrength = window_effect_strength_valid(strength);
}


/*!	All windows locked. The layers get their new shadow and glass, the
	whole screen is composed again, and windows with glass views draw their
	background again (alpha 0 only while frosted glass is on).
*/
void
Compositor::SetEffects(uint32 effects, int32 strength)
{
	effects &= kWindowEffectsAll;
	strength = window_effect_strength_valid(strength);
	bool glassChanged = ((fEffects ^ effects) & kWindowEffectFrostedGlass)
		!= 0;
	fEffects = effects;
	fStrength = strength;
	if (!IsActive())
		return;

	ClippingChanged();
	if (glassChanged) {
		BObjectList<Window, false> redraw(10);
		fEntryLock.Lock();
		for (int32 i = 0; i < fEntries.CountItems(); i++) {
			Entry* entry = fEntries.ItemAt(i);
			if (entry->hasGlassViews && entry->window != NULL)
				redraw.AddItem(entry->window);
		}
		fEntryLock.Unlock();
		for (int32 i = 0; i < redraw.CountItems(); i++) {
			BRegion content;
			redraw.ItemAt(i)->GetContentRegion(&content);
			redraw.ItemAt(i)->ProcessDirtyRegion(content, content);
		}
	}
	BRegion screen(BRect(0, 0, (float)fFrameWidth - 1,
		(float)fFrameHeight - 1));
	Damage(screen);
}


bool
Compositor::GlassActive() const
{
	return IsActive() && (fEffects & kWindowEffectFrostedGlass) != 0;
}


//!	All windows locked: a view of \a window was marked or unmarked as glass.
void
Compositor::GlassViewChanged(Window* window, View* view)
{
	(void)view;
	if (!IsActive() || window == NULL)
		return;
	bool hasGlass = window->TopView() != NULL
		&& window->TopView()->HasGlass();
	fEntryLock.Lock();
	Entry* entry = _FindEntry(window);
	if (entry != NULL)
		entry->hasGlassViews = hasGlass;
	fEntryLock.Unlock();
	// M12: a window with glass has pixels with alpha below 255; its GPU
	// drawing then always goes through the R5 shader
	SkiaDrawingEngine* skia
		= dynamic_cast<SkiaDrawingEngine*>(window->GetDrawingEngine());
	if (skia != NULL) {
		skia->SetOpaque(!hasGlass);
		skia->SetGlass(hasGlass);
	}

	if (GlassActive()) {
		BRegion content;
		window->GetContentRegion(&content);
		window->ProcessDirtyRegion(content, content);
	}
	ClippingChanged();
}


/*!	#6055: a view of \a window was moved, resized, scrolled, shown, hidden or
	removed. That changes no window's clipping, so ClippingChanged() does not
	run by itself, and the glass stays where the view was.
*/
bool
Compositor::GlassAreaMoved(Window* window)
{
	// A window that is not on the screen has no layer: the area is taken when
	// it is shown.
	if (!GlassActive() || window == NULL || !window->IsVisible())
		return false;
	BAutolock _(fEntryLock);
	Entry* entry = _FindEntry(window);
	if (entry == NULL || !entry->hasGlassViews)
		return false;
	_UpdateGlassTints(entry, window, entry->iface->Map());

	BRegion area;
	BAutolock tintLock(fTintLock);
	for (int32 i = 0; i < entry->glassTints.CountItems(); i++)
		area.Include(&entry->glassTints.ItemAt(i)->region);
	return !(area == entry->glassArea);
}


/*!	9 Dec 2026, from View::Draw() with the window locked: a glass view of
	\a window has a new colour.
*/
void
Compositor::GlassTintsChanged(Window* window)
{
	if (!IsActive() || window == NULL)
		return;
	BAutolock _(fEntryLock);
	Entry* entry = _FindEntry(window);
	if (entry != NULL)
		_UpdateGlassTints(entry, window, entry->iface->Map());
}


/*!	9 Dec 2026, with \a window locked: the screen area and the colour of
	each of its glass views (View::AddGlassTints()), as frame words, for
	_RecordGlass(). The glass effect blends a pixel drawn with alpha (the
	edge of a letter or an icon) over the glass of its view's colour, the
	glass its alpha-0 neighbours show, so the edges get no fringe.
*/
void
Compositor::_UpdateGlassTints(Entry* entry, Window* window,
	const r5_scale_map& map)
{
	BObjectList<view_glass_tint, true> views(4);
	if (entry->hasGlassViews && window->TopView() != NULL)
		window->TopView()->AddGlassTints(views);
	BObjectList<glass_tint, true> tints(views.CountItems() + 1);
	for (int32 i = 0; i < views.CountItems(); i++) {
		const view_glass_tint* view = views.ItemAt(i);
		glass_tint* tint = new(std::nothrow) glass_tint;
		if (tint == NULL)
			continue;
		tint->region = view->region;
		map.ToReal(tint->region);
		tint->word = (uint32)view->color.blue
			| ((uint32)view->color.green << 8)
			| ((uint32)view->color.red << 16) | 0xff000000u;
		if (!tints.AddItem(tint))
			delete tint;
	}
	BAutolock _(fTintLock);
	entry->glassTints.MakeEmpty();
	for (int32 i = 0; i < tints.CountItems(); i++)
		entry->glassTints.AddItem(tints.ItemAt(i));
	tints.MakeEmpty(false);
}


//	#pragma mark - compose thread


status_t
Compositor::_ComposeThread(void* data)
{
	Compositor* compositor = (Compositor*)data;
	compositor->_ComposeLoop();
	if (!compositor->fActive)
		compositor->_ExitVulkan();
	return B_OK;
}


void
Compositor::_ComposeLoop()
{
	fCpuAtReport = thread_cpu_time();
	fTeamCpuAtReport = team_cpu_time();

	// 14 Dec 2026 (performance audit P25): the frame's copies of the
	// layers are reused from frame to frame (their regions keep their
	// memory) instead of a new Layer per window and frame
	struct LayerPool {
		std::vector<Layer*> free;
		~LayerPool()
		{
			for (Layer* layer : free)
				delete layer;
		}
		Layer* Get()
		{
			if (free.empty())
				return new(std::nothrow) Layer;
			Layer* layer = free.back();
			free.pop_back();
			return layer;
		}
	} layerPool;
	// a frame's list gives its layers back when it ends: emptied the way a
	// new Layer starts, so the window references go at the same point
	struct LayerReturn {
		LayerList& list;
		LayerPool& pool;
		~LayerReturn()
		{
			while (!list.IsEmpty()) {
				Layer* layer = list.RemoveItemAt(list.CountItems() - 1);
				// a copy, not a move: BRegion's copy keeps its memory
				static const Layer kEmpty;
				*layer = kEmpty;
				try {
					pool.free.push_back(layer);
				} catch (...) {
					delete layer;
				}
			}
		}
	};

	// GPU perf round 1, C2: the frame's list keeps its array from frame to
	// frame (LayerReturn empties it at the end of each pass)
	LayerList layers(20);
	// and the shared-view draws go back to fShareDrawPool, emptied
	struct ShareReturn {
		ShareDrawList& list;
		std::vector<ShareDraw*>& pool;
		~ShareReturn()
		{
			while (!list.IsEmpty()) {
				ShareDraw* draw = list.RemoveItemAt(list.CountItems() - 1);
				draw->share = NULL;
				draw->window = NULL;
				draw->shape.MakeEmpty();
				try {
					pool.push_back(draw);
				} catch (...) {
					delete draw;
				}
			}
		}
	};
	ShareDrawList shares(4);

	while (true) {
		// A compose that failed, outside the compose slot: the switch to
		// the CPU mode and the restart take the window lock (step 5).
		// #5907: or the next device, made by another desktop's compositor.
		int32 failed = -1;
		const char* failure = _TakeFailure(failed);
		bool moved = atomic_get_and_set(&fDeviceMoved, 0) != 0
			&& fSharedDevice && fSkia != NULL;
		if (failure != NULL || moved) {
			// one restart after a successful reset (RADV only). M12: not
			// while Skia draws; its images went with the device, so the
			// GPU drawing goes off (decision 8; step 6 brings the ladder).
			if (failure != NULL && !fOnLavapipe && !fRestarted
				&& fSkia == NULL && strcmp(failure, "device lost") == 0
				&& _RestartAfterReset()) {
				Damage(BRegion(BRect(0, 0, (float)fFrameWidth - 1,
					(float)fFrameHeight - 1)));
				continue;
			}
			// 7 Dec 2026 (audit 3.1, 3.7, A3-3; owner: "1x herstarten,
			// dan Skia CPU"): while Skia draws on the shared device, a
			// failure restarts the device once, on RADV when it ran on
			// RADV; a failure after that goes to Skia CPU (Lavapipe,
			// windows drawn with Skia raster) for the rest of the
			// session; only a failure there ends in Painter.
			// review of #4939, finding 4: when only this desktop's move
			// onto the new device failed, that device stays for the others
			bool ownFailure = false;
			// Boot i7c (14 Dec 2026): the reason that starts the ladder;
			// the restart lines alone did not say it
			// #5907: with who saw it (the drawing or the compose) and on
			// which device; one hang gives several of these
			if (failure != NULL && fSharedDevice && fSkia != NULL) {
				log_line("gpu draw failed: %s (%s, device %" B_PRId32 ")",
					failure, fDrawFailure ? "draw" : "compose", failed);
			}
			if (fSharedDevice && fSkia != NULL
				&& (failure == NULL
					|| strcmp(failure, "window memory") != 0)
				&& _ClimbLadder(failure != NULL ? failed : -1,
					&ownFailure)) {
				Damage(BRegion(BRect(0, 0, (float)fFrameWidth - 1,
					(float)fFrameHeight - 1)));
				continue;
			}
			if (failure == NULL)
				failure = "shared device lost";
			_TurnOff(ownFailure ? "restart of this desktop" : failure,
				ownFailure);
			return;
		}

		// An overtaken image goes back once the GPU is done with it; until
		// then the thread looks again every refresh period, also without
		// damage (a hidden window).
		bigtime_t wait = fDebug || fDebugShare
			? kReportInterval : B_INFINITE_TIMEOUT;
		// M11 step 4b: an animation composes every refresh period
		if (fShareRetiring || fAnimationsRunning || fSplashHolding
			|| fPendingFence) {
			bigtime_t slice = fPeriod > 0 ? fPeriod : 16667;
			if (wait == B_INFINITE_TIMEOUT || slice < wait)
				wait = slice;
		}
		// M13 step 4: a stretched shadow mask is blurred again when its
		// window stays the same, also without new damage
		if (fShadowDue > 0 && !fPaused) {
			bigtime_t until = max_c(fShadowDue - system_time(), 1);
			if (wait == B_INFINITE_TIMEOUT || until < wait)
				wait = until;
		}
		status_t status = acquire_sem_etc(fWakeSem, 1, B_RELATIVE_TIMEOUT,
			wait);
		if (status != B_OK && status != B_TIMED_OUT)
			return;
		if (fDebug)
			_Report();
		else {
			// #5548: the shared-view lines with the async scanout on
			if (fDebugShare)
				_ReportShare(system_time());
			_ReadZeroCopySwitch();
		}

		// app_server ends: no switch, the desktop is going away
		if (fQuit)
			return;
		if (fOutOfMemory) {
			_TurnOff("window memory");
			return;
		}
		_ShareRetireDone();
		// M12: Skia's work runs on the draw thread (_DrawLoop / _SharedDrawLoop);
		// only when that thread could not be made does the compose thread run it
		// before the compose. A failure turns the GPU drawing off.
		bool hasDrawThread = fSharedDevice
			? (sShared.drawThread >= 0) : (fDrawThread >= 0);
		if (!hasDrawThread && fSkia != NULL && !fSkia->IsShutDown()
			&& !fSkia->Abandoned()) {
			const char* drawReason = NULL;
			// #5907: without a reason the ladder stopped it; the notice of
			// the next device follows
			if (!fSkia->RunWork(&drawReason) && drawReason != NULL) {
				_ReportFailure(drawReason, fSharedGeneration, true);
				continue;
			}
		}
		// M12, decision 9: Painter's drawing sessions end at a compose
		SkiaDrawingEngine::CloseCpuSessions();
		// M11 step 5: the pause's redraw, and the resume
		if (fModePending) {
			bool wasPaused = fPaused;
			_ApplyMode();
			// M12: the resume binds every window to a buffer again, which
			// still holds other pixels; Skia's next run fills it with the
			// whole window (WindowTarget::SetBuffer()). Compose after that
			// run, not now, or the old pixels show for a frame.
			if (wasPaused && !fPaused && fSkia != NULL
				&& !fSkia->IsShutDown()) {
				if (hasDrawThread) {
					// one run of the draw thread, at most 250 ms; a slower
					// run does not keep the screen from coming back
					fSkia->Finish(250000);
				} else {
					release_sem_etc(fWakeSem, 1, B_DO_NOT_RESCHEDULE);
					continue;
				}
			}
		}
		if (fPaused || fHidden) {
			// M11 review: no frame runs while paused, but a program whose
			// window app_server ended still waits for its images. The
			// last frame waited for its fence, so none is read. Third
			// review: their imports go now too, not at the resume.
			// Fourth review: the last frame's closing windows go too, or
			// their buffers stay held for the whole pause.
			// 6 Dec 2026: in the compose slot. SetHidden() drains the same
			// slots on the admin thread; two clear()s of one slot released
			// each window buffer twice ("reference count is negative").
			// 6 Dec 2026 (audit A1-3): a late frame is polled, not waited
			// for with the slot held, so a desktop switch or a mode change
			// does not wait for a long Lavapipe frame; its damage is
			// composed again after the pause (_PollPendingFence()).
			if (fPendingFence)
				_PollPendingFence();
			else {
				BAutolock composeSlot(fComposeSlot);
				_DrainComposeSlots();
			}
			delete fFrameGhosts;
			fFrameGhosts = NULL;
			// audit P23: a ghost made just before the pause began
			{
				BAutolock _(fAnimLock);
				fGhosts.MakeEmpty();
			}
			if (atomic_get(&fGpuBusy) == 0) {
				BAutolock _(fShareLock);
				_ShareRetire();
			}
			continue;
		}
		if (fPendingFence && !_PollPendingFence())
			continue;
		bool animating = _AnimationDamage(system_time());
		bool settling = _ShadowSettleDamage(system_time());
		// Damage that is not taken yet. Its wake can be used up by a pass
		// that only polled a late fence (#4768); the pass that then sees the
		// fence done may have woken by its time-out. Skipping it then left
		// the damage, and fWakePending kept every later Damage() from
		// waking this thread: after a mode change in VirtualBox (Lavapipe,
		// frames over 100 ms) the screen kept the old picture for good,
		// read with the new line length (2 Dec 2026).
		bool damageWaiting;
		{
			BAutolock _(fDamageLock);
			damageWaiting = fWakePending;
		}
		// #5633, 18: a screen read gave up on a frame
		if (atomic_get(&fDrainWanted) != 0) {
			BAutolock composeSlot(fComposeSlot);
			_DrainComposeSlots();
			if (fFailure != NULL)
				continue;
		}
		if (status == B_TIMED_OUT && !animating && !settling
			&& !fSplashHolding && !damageWaiting)
			continue;

		// At most once per refresh period. The wait is outside the compose
		// slot, so a mode change (SetMode takes the slot) never waits for
		// it; the damage is taken after it, so nothing waits unseen.
		// M13 step 4: on a fixed grid of periods, so the time this thread
		// spends before a compose no longer pushes every next frame later.
		// A slot that already began and has not composed goes at once (as
		// a frame after a pause did); a slot composes once at most.
		int64 gridSlot = -1;
		// 6 Dec 2026 (audit 3.5): a screen added or taken away
		if (fScreen->R5CountOutputs() != fPeriodOutputs)
			_UpdatePeriod();
		if (fPeriod > 0) {
			bigtime_t now = system_time();
			if (fGridPeriod != fPeriod || fGridEpoch == 0) {
				fGridPeriod = fPeriod;
				fGridEpoch = now;
				fGridSlot = -1;
			}
			gridSlot = (now - fGridEpoch) / fGridPeriod;
			if (gridSlot <= fGridSlot)
				gridSlot = fGridSlot + 1;
			bigtime_t next = fGridEpoch + gridSlot * fGridPeriod;
			// #5548, gpu_debug: which of the two paced the frame. An
			// overtaken image no longer waits for this (the retire thread).
			if (now < next) {
				if (_WaitRetrace(next))
					fPacedRetrace++;
				else {
					fPacedClock++;
					// GPU perf round 1, I1: a little before, for the wait
					// on a shared view that is nearly done (_ShareFrame)
					snooze_until(next - fShareWaitUs, B_SYSTEM_TIMEBASE);
				}
			}
		}

		// One frame, in the compose slot: a pause waits for it to end.
		BAutolock slot(fComposeSlot);
		if (fPaused || fHidden) {
			// Fourth review: the pause began after the check above; the
			// ended shares still go now, not at the resume.
			slot.Unlock();
			delete fFrameGhosts;
			fFrameGhosts = NULL;
			BAutolock _(fShareLock);
			_ShareRetire();
			continue;
		}

		BRegion damage;
		BRegion generic;
		bigtime_t frameInput = 0;
		{
			// M11 step 4: with it, what each window changed itself
			// (WindowHWInterface::ContentDamage) and what nobody did.
			BAutolock entryLock(fEntryLock);
			BAutolock _(fDamageLock);
			fWakePending = false;
			damage = fDamage;
			fDamage.MakeEmpty();
			frameInput = fFrameInput;
			fFrameInput = 0;
			generic = fGenericDamage;
			fGenericDamage.MakeEmpty();
			for (int32 i = 0; i < fEntries.CountItems(); i++) {
				Entry* entry = fEntries.ItemAt(i);
				entry->takenDamage = entry->iface->ContentDamage();
				entry->iface->ContentDamage().MakeEmpty();
			}
		}
		if (fScale != 1.0f)
			_TakePartDamage(damage, generic);

		// the frame follows the screen size (a mode change)
		RenderingBuffer* back = fScreen->BackBuffer();
		if (back == NULL)
			continue;
		if (back->Width() != fFrameWidth || back->Height() != fFrameHeight) {
			_DrainComposeSlots();
			// #5633, 13: a drain that failed set the reason; the top of
			// the loop restarts the device with it
			if (fFailure != NULL)
				continue;
			if (!_EnsureFrame(back->Width(), back->Height())) {
				_ReportFailure("window memory", fVulkan->deviceGeneration);
				continue;
			}
			log_line("frame follows the screen %" B_PRIu32 "x%" B_PRIu32
				", period %" B_PRId64 " us", fFrameWidth, fFrameHeight,
				fPeriod);
			damage.Set(BRect(0, 0, (float)fFrameWidth - 1,
				(float)fFrameHeight - 1));
		}
		// Decision 4: drain any in-flight compose slot before importing a new
		// back buffer or scanout.
		if (fVulkan->scanGeneration != GPUCopy::Generation())
			_DrainComposeSlots();
		if (fFailure != NULL)
			continue;
		if (_ScanoutPrepare(back))
			damage.Set(BRect(0, 0, (float)fFrameWidth - 1,
				(float)fFrameHeight - 1));
		// #5633, 13: the drain in there failed; nothing is composed on a
		// device that is about to go
		if (fFailure != NULL)
			continue;
		BRegion screen(BRect(0, 0, (float)fFrameWidth - 1,
			(float)fFrameHeight - 1));
		// Start splash: the windows draw unseen; each frame redraws the
		// picture where it moves
		bool splash = fSplashHolding;
		if (splash) {
			// a window's new pixels: the screen counts as built only after
			// a quiet spell
			if (damage.CountRects() > 0)
				fSplashChanged = system_time();
			BRegion area(fSplashArea);
			if (fFrames == 0)
				area = screen;
			damage = area;
		}
		damage.IntersectWith(&screen);
		if (damage.CountRects() == 0) {
			// Fourth review: the wake of an ended share has no damage when
			// its view is hidden; what ended is still freed and given back.
			BAutolock _(fShareLock);
			_ShareRetire();
			continue;
		}

		LayerReturn layersReturn = { layers, layerPool };
		{
			BAutolock _(fLayerLock);
			for (int32 i = 0; i < fLayers->CountItems(); i++) {
				Layer* source = fLayers->ItemAt(i);
				Layer* copy = layerPool.Get();
				if (copy == NULL)
					continue;
				copy->CopySnapshotFrom(*source);
				// Display scaling: a part that is new, or whose window
				// moved, is made whole
				if (source->base.IsSet() && source->partFresh
					&& source->buffer.IsSet()) {
					source->partFresh = false;
					source->entry->partStale.Set(source->PixelRect());
				}
				// M13 step 2: the image this frame samples, kept until its
				// fence even when the window shows a newer one meanwhile
				if (copy->buffer.IsSet()) {
					copy->image.SetTo(copy->buffer->AcquireImage(
						&copy->imageX, &copy->imageY), true);
				}
				if (!layers.AddItem(copy))
					delete copy;
			}
		}
		// Display scaling: a part shows once its window has pixels; the next
		// _Compose() makes them (_RecordParts())
		for (int32 i = 1; i < layers.CountItems(); i++) {
			Layer* part = layers.ItemAt(i);
			for (int32 j = i - 1; part->base.IsSet() && j >= 0; j--) {
				Layer* own = layers.ItemAt(j);
				if (own->entry.Get() != part->base.Get())
					continue;
				if (own->HasPixels() && part->buffer.IsSet())
					part->buffer->MarkShown();
				break;
			}
		}
		bool effects = false;
		{
			BAutolock _(fEntryLock);
			// M11 third review: a window whose buffer was taken to make
			// room gives its shadow mask and glass back too; they count
			// in the window memory. Only this thread uses them.
			for (int32 i = 0; i < fEntries.CountItems(); i++) {
				Entry* entry = fEntries.ItemAt(i);
				if (entry->iface != NULL && entry->iface->Buffer() == NULL
					&& (entry->mask.IsSet() || entry->glass.IsSet())) {
					entry->mask.Unset();
					entry->maskSpare.Unset();
					entry->glass.Unset();
					entry->glassValid = false;
				}
				if (entry->iface != NULL && entry->iface->Buffer() == NULL)
					entry->parts.clear();
			}
			for (int32 i = 0; i < layers.CountItems(); i++) {
				Layer* layer = layers.ItemAt(i);
				layer->contentDamage = layer->entry->takenDamage;
				layer->entry->takenDamage.MakeEmpty();
				effects |= layer->HasEffects();
				// A window's first pixels: its shadow is composed too. It
				// was skipped while the window had none, and the window's
				// drawing damages only its own pixels (22 Nov 2026: a new
				// window showed no shadow until it moved).
				// External review, 23 Nov 2026: not while it opens; the
				// animation damages the shadow every frame, the last one
				// included (animArea).
				bool hasPixels = layer->HasPixels();
				bool opening;
				{
					BAutolock animLock(fAnimLock);
					opening = layer->Owner()->animOpen;
				}
				if (hasPixels != layer->entry->hadPixels) {
					layer->entry->hadPixels = hasPixels;
					if (hasPixels && layer->shadow && !splash && !opening) {
						BRegion area(layer->shadowArea);
						area.IntersectWith(&screen);
						damage.Include(&area);
					}
				}
			}
		}
		// M11 step 4b: where each animation is in this frame
		_AnimationFrame(layers, system_time());

		if (splash) {
			const char* reason = NULL;
			if (_SplashDone(layers, system_time(), &reason)) {
				log_line("start splash %" B_PRId64 " ms (%s)",
					(system_time() - fSplashStart) / 1000, reason);
				splash = false;
				_EndSplash();
				// the windows were never shown: all of the screen, and
				// the glass blurred again everywhere
				damage = screen;
				generic = screen;
			}
		}
		if (splash) {
			// the picture instead of the windows; their animations and
			// closing windows go on unseen
			LayerList pictures(3);
			_SplashLayers(pictures, system_time());
			LayerList* ghosts = fFrameGhosts;
			fFrameGhosts = NULL;
			bool slideFrame = fFrameSlide;
			fFrameSlide = false;
			fFrameSplash = true;
			ShareDrawList noShares(1);
			fLastCompose = system_time();
			if (gridSlot >= 0)
				fGridSlot = gridSlot;
			bool ok = _Compose(damage, pictures, noShares, false);
			fFrameSplash = false;
			fFrameSlide = slideFrame;
			fFrameGhosts = ghosts;
			if (!ok) {
				slot.Unlock();
				continue;
			}
			fLastFrame = system_time();
			continue;
		}

		// Display scaling: a spare edge pixel is made from the pixel beside
		// it, so both are composed when one of them is
		bool seams = false;
		for (int32 i = 0; i < layers.CountItems(); i++) {
			Layer* layer = layers.ItemAt(i);
			for (size_t j = 0; j < layer->seams.size(); j++) {
				const r5_seam& seam = layer->seams[j];
				BRegion changed(seam.Source());
				changed.IntersectWith(&layer->contentDamage);
				changed.OffsetBy(seam.x, seam.y);
				layer->contentDamage.Include(&changed);
				seams = true;
			}
		}
		if (seams) {
			_GrowSeams(damage, layers);
			_GrowSeams(generic, layers);
		}

		// M11 step 4: the shadow masks and the kept blur, and the damage
		// grown where the blur needs fresh input. Without an effect on
		// screen nothing of this runs, and the compose is step 2's.
		if (effects && !_PrepareEffects(damage, layers, generic))
			effects = false;
		if (seams) {
			// where the blur grew it
			_GrowSeams(damage, layers);
		}

		// M11 step 3b: shared views. A presented image that is not ready
		// yet keeps the previous one, and its view comes back next period.
		ShareReturn sharesReturn = { shares, fShareDrawPool };
		BRegion retry;
		_ShareFrame(shares, retry);

		fLastCompose = system_time();
		// M13 step 4: this slot has composed (a frame without damage
		// above leaves its slot free)
		if (gridSlot >= 0)
			fGridSlot = gridSlot;
		if (!_Compose(damage, layers, shares, effects)) {
			// 6 Dec 2026 (audit 1.18): _Compose() keeps what a submitted
			// frame reads in its slot (_KeepComposeSlot()) when its fence
			// cannot be waited for; the grace wait that stood here waited
			// for a "fence timeout" _Compose() never reports.
			slot.Unlock();
			// fFailure is set; the top of the loop handles it
			continue;
		}
		// M13 step 0: this frame is on the screen
		bigtime_t shown = system_time();
		// X1 boot i7d (14 Dec 2026): the first frame with the windows,
		// after the start splash or without one. A GPU's first start
		// warms up only from here on (skia_warm_up()).
		if (!fDesktopShown) {
			fDesktopShown = true;
			if (fSplashStart != 0) {
				log_line("first desktop frame %" B_PRId64
					" ms after the start splash began",
					(shown - fSplashStart) / 1000);
			} else
				log_line("first desktop frame (no start splash)");
			SkiaGpu::SetDesktopShown();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			start_check_desktop(OnGraphicsCard(), fVulkan->vendorID,
				fVulkan->deviceID, fDesktop->UserID());
			// SPDX-SnippetEnd
		}
		if (fLastFrame > 0 && shown - fLastFrame < kFrameGap
			&& fFrameCount < (int32)(sizeof(fFrameSamples)
				/ sizeof(fFrameSamples[0])))
			fFrameSamples[fFrameCount++] = shown - fLastFrame;
		fLastFrame = shown;
		if (frameInput != 0 && fInputCount < (int32)(sizeof(fInputSamples)
				/ sizeof(fInputSamples[0])))
			fInputSamples[fInputCount++] = shown - frameInput;
		Damage(retry);
	}
}


/*!	6 Dec 2026 (audit 3.5): with the direct scanout on one screen, the
	frame waits for the screen's retrace instead of the clock, so its copy
	to the scanout starts at the start of a refresh. False when the screen
	has no retrace semaphore (the clock then), or no scanout.
*/
bool
Compositor::_WaitRetrace(bigtime_t next)
{
	if (!fRetraceOk || fVulkan == NULL || !fVulkan->scanActive
		|| fScreen->R5CountOutputs() > 0)
		return false;
	bigtime_t timeout = next - system_time() + fPeriod;
	status_t status = fScreen->WaitForRetrace(max_c(timeout, 1000));
	if (status == B_OK || status == B_TIMED_OUT)
		return true;
	fRetraceOk = false;
	log_line("compose paced by the clock: no retrace (%s)", strerror(status));
	return false;
}


/*!	#5548: the shared-view lines, every kReportInterval (its own clock,
	fShareReportStart, started with fReportStart in _Init(), so the first
	report has them too), from _Report() (gpu_debug) or alone
	(gpu_debug_share, which keeps the async scanout:
	gpu_debug's timestamps and CPU compare wait for every frame). Overtaken
	images given back by the retire thread on its first look ("at once"),
	by it after the kernel's fence wait ("after wait", with the longest),
	or by this thread once per refresh ("by compose"); the presents whose
	mark had not passed at their frame, per second; what paced the frames;
	the compose time of frames with a shared view, and how many of them
	were not waited for (async). Compose thread.
*/
void
Compositor::_ReportShare(bigtime_t now)
{
	if (fShareReportStart == 0)
		fShareReportStart = now;
	if (now - fShareReportStart < kReportInterval)
		return;
	{
		BAutolock _(fShareLock);
		bigtime_t seconds = max_c((now - fShareReportStart) / 1000000, 1);
		log_line("shared overtaken back at once %" B_PRId64 " after wait %"
			B_PRId64 " (max %" B_PRId64 " us) by compose %" B_PRId64
			", not ready at a frame %" B_PRId64 " per s", fShareRetireNow,
			fShareRetireWaited, fShareRetireMax, fShareRetireCompose,
			fShareNotReady / seconds);
		if (fShareWaitUs > 0) {
			log_line("share wait landed %" B_PRId64 " missed %" B_PRId64
				" max %" B_PRId64 " us of %" B_PRId64, fShareWaitLanded,
				fShareWaitMissed, fShareWaitMax, fShareWaitUs);
		}
		fShareWaitLanded = 0;
		fShareWaitMissed = 0;
		fShareWaitMax = 0;
		fShareRetireNow = 0;
		fShareRetireWaited = 0;
		fShareRetireCompose = 0;
		fShareRetireMax = 0;
		fShareNotReady = 0;
	}
	log_line("compose paced by retrace %" B_PRId64 " clock %" B_PRId64,
		fPacedRetrace, fPacedClock);
	fPacedRetrace = 0;
	fPacedClock = 0;
	if (fShareSampleCount > 0) {
		sort_samples(fShareSamples, fShareSampleCount);
		log_line("compose with shared views median %" B_PRId64 " us p95 %"
			B_PRId64 " us frames %" B_PRId32 " async %" B_PRId32,
			fShareSamples[fShareSampleCount / 2],
			fShareSamples[fShareSampleCount * 95 / 100], fShareSampleCount,
			fShareAsyncCount);
		fShareSampleCount = 0;
		fShareAsyncCount = 0;
	}
	fShareReportStart = now;
}


/*static*/ void
Compositor::NoteInput()
{
	// keep the earliest move not answered yet; one that no damage answered
	// is replaced once it is too old to count
	bigtime_t now = system_time();
	int64 old = atomic_get64(&sInputWhen);
	if (old == 0 || now - old >= kInputWindow)
		atomic_test_and_set64(&sInputWhen, now, old);
}


/*!	Records one frame: the background in the damage, then each window's
	part of the damage, back to front. Waits for the fence, then puts the
	damage on the screen. Returns false when the GPU mode ended.
*/

// M13 step 3, gpu_debug: what the compose records, summed per 10 s
static int64 sComposeDispatches = 0;
static int64 sComposeRegions = 0;
static int64 sComposeCopied = 0;
static int64 sComposeFrames = 0;
// GPU perf round 1: the scanout copy's regions and compose.comp rectangles
// (A6), and the layer barriers recorded and left out (A10)
static int64 sScanRegions = 0;
static int64 sScanRects = 0;
static int64 sLayerBarriers = 0;
static int64 sLayerBarriersSkipped = 0;
// A10: barriers inside one layer (between its overlapping shared views,
// and before the resize outline), counted apart from the layer barriers
static int64 sInLayerBarriers = 0;
// A12: frames left in flight, and of those the animation frames
static int64 sAsyncFrames = 0;
static int64 sAsyncAnimationFrames = 0;


/*!	Compose thread, outside the compose slot. The fence is polled without
	the slot (a mode change or SetHidden() never waits for this poll); what
	the poll then changes is changed in the slot, after checking that
	SetHidden() or _DrainForRead() did not drain the slot meanwhile
	(6 Dec 2026). Only this thread submits and resets the fences, so the
	fence polled here stays the frame's until this thread moves on.
*/
bool
Compositor::_PollPendingFence()
{
	// 6 Dec 2026 (audit 1.14): the pending frame read in the slot, as
	// SetHidden() and _DrainForRead() change it there
	CompositorVulkan* vk;
	uint32 slot;
	bigtime_t pendingStart;
	const char* pendingSite;
	bool forceTimeout;
	int32 generation;
	{
		BAutolock composeSlot(fComposeSlot);
		vk = fVulkan;
		if (vk == NULL || !fPendingFence) {
			fPendingFence = false;
			return true;
		}
		slot = fPendingSlot;
		pendingStart = fPendingStart;
		pendingSite = fPendingSite;
		forceTimeout = fForceTimeoutActive;
		generation = vk->deviceGeneration;
	}
	VkFence fence = vk->fences[slot];
	VkResult result;
	if (forceTimeout) {
		snooze(kFenceSlice);
		result = VK_TIMEOUT;
	} else {
		result = vk->vkWaitForFences(vk->device, 1, &fence, VK_TRUE,
			kFenceSlice * 1000);
	}
	if (result == VK_SUCCESS) {
		BAutolock composeSlot(fComposeSlot);
		if (!fPendingFence) {
			// drained by another thread while this one polled
			return true;
		}
		_FreeComposeSlot(vk, slot);
		_UpdateAsyncInFlight(vk);
		// GPU performance round 1, A2: a late frame's flip
		_FlipAfterFence();
		if (fPendingNeedPresent) {
			if (!fPaused && !fHidden) {
				_TakeStamps(slot);
				_Present(fPendingDamage);
			} else {
				// 6 Dec 2026 (audit A1-3): not shown during the pause; it
				// is composed again after it, as _DrainComposeSlots() does
				Damage(fPendingDamage);
			}
		}
		fPendingFence = false;
		fPendingNeedPresent = false;
		fPendingDamage.MakeEmpty();
		fPendingSkipped = 0;
		return true;
	}
	if (result != VK_TIMEOUT) {
		BAutolock composeSlot(fComposeSlot);
		if (fPendingFence) {
			// audit 1.14, A1-6: what the frame reads goes with the lost
			// device (_ExitVulkan()), not now
			_KeepComposeSlot(vk, slot);
			_UpdateAsyncInFlight(vk);
			fPendingFence = false;
			fPendingNeedPresent = false;
			fPendingDamage.MakeEmpty();
		}
		_ReportFailure("device lost", generation);
		return false;
	}
	fPendingSkipped++;
	bigtime_t now = system_time();
	bigtime_t late = now - pendingStart;
	if (now - fLateLogged >= (late >= kFenceLimit ? 10000000 : 1000000)) {
		fLateLogged = now;
		log_line("compose late %" B_PRId64 " ms site %s frameSlot %u "
			"signals %zu shares %" B_PRId32 " skipped %" B_PRId32,
			late / 1000, pendingSite, slot, fPendingSignals, fPendingShares,
			fPendingSkipped);
	}
	if (late >= kFenceLimit && (!fOnLavapipe || forceTimeout)) {
		// Short bounded grace wait before keeping window memory and falling
		// back to Painter; keeps the compose thread responsive to fQuit.
		VkResult waited = VK_TIMEOUT;
		for (uint64 spent = 0; spent < kFenceGraceNs && !fQuit
				&& waited == VK_TIMEOUT; spent += kFenceStepNs) {
			if (forceTimeout) {
				snooze(kFenceStepNs / 1000);
				waited = VK_TIMEOUT;
			} else {
				waited = vk->vkWaitForFences(vk->device, 1, &fence, VK_TRUE,
					kFenceStepNs);
			}
		}
		if (waited != VK_SUCCESS) {
			atomic_set(&fGpuBusy, 1);
			SkiaGpu::KeepImageMemory();
			log_line("compose fence still busy: window memory kept");
		}
		BAutolock composeSlot(fComposeSlot);
		if (fPendingFence) {
			// audit 1.14: a fence that signalled in the grace frees its
			// slot; one that did not keeps it for good
			if (waited == VK_SUCCESS)
				_FreeComposeSlot(vk, slot);
			else
				_KeepComposeSlot(vk, slot);
			_UpdateAsyncInFlight(vk);
			fPendingFence = false;
			fPendingNeedPresent = false;
			fPendingDamage.MakeEmpty();
		}
		fForceTimeoutActive = false;
		_ReportFailure("fence timeout", generation);
		return false;
	}
	return false;
}


bool
Compositor::_WaitComposeSlot(uint32 slot, const char** _failure)
{
	CompositorVulkan* vk = fVulkan;
	if (vk == NULL || !vk->slotInFlight[slot])
		return true;
	VkFence fence = vk->fences[slot];
	bigtime_t started = system_time();
	const char* failure = NULL;
	while (true) {
		VkResult result = vk->vkWaitForFences(vk->device, 1, &fence, VK_TRUE,
			kFenceSlice * 1000);
		if (result == VK_SUCCESS)
			break;
		if (result != VK_TIMEOUT) {
			failure = "device lost";
			break;
		}
		bigtime_t late = system_time() - started;
		if (late >= kFenceLimit && !fOnLavapipe) {
			failure = "fence timeout";
			break;
		}
		if (system_time() - fLateLogged
				>= (late >= kFenceLimit ? 10000000 : 1000000)) {
			fLateLogged = system_time();
			size_t sigs = vk->scratchPools != NULL
				? vk->scratchPools->slotSignals[slot].size() : 0;
			log_line("compose late %" B_PRId64 " ms site slot frameSlot %u "
				"signals %zu shares 0 skipped 0", late / 1000, slot, sigs);
		}
	}
	if (failure != NULL) {
		// 6 Dec 2026 (audit A1-6): the GPU may still use what the slot
		// holds; it goes with the device, not with the next frame
		_KeepComposeSlot(vk, slot);
		if (_failure != NULL)
			*_failure = failure;
		return false;
	}
	_FreeComposeSlot(vk, slot);
	return true;
}


/*!	A slot whose fence signalled: its Skia signals go back and the window
	buffers and images it held are released. In the compose slot only
	(6 Dec 2026): the compose thread and the admin thread (SetHidden())
	both get here, and two clear()s of one vector at once released each
	buffer twice.
*/
void
Compositor::_FreeComposeSlot(CompositorVulkan* vk, uint32 slot)
{
	if (!fComposeSlot.IsLocked())
		log_line("compose slot %u freed outside the compose slot", slot);
	_SetSlotInFlight(vk, slot, false);
	// GPU perf round 1, A12: the fence passed, so the timestamps are there
	if (vk == fVulkan)
		_TakeStamps(slot);
	// #5548, fix 5: the shared images this slot's frame read
	_ShareSlotDone(slot);
	// 6 Dec 2026 (audit 1.6): the compare copies of a frame that went late
	_FreeCompareCopies(fSlotCopies[slot]);
	if (vk->scratchPools == NULL)
		return;
	// audit 1.10: after _TurnOff() on a shared device fSkia is NULL; the
	// signals go back to the SkiaGpu they came from
	SkiaGpu* owner = fSkia != NULL ? fSkia : fSlotSkia;
	if (!vk->scratchPools->slotSignals[slot].empty() && owner != NULL)
		owner->ReturnSignals(vk->scratchPools->slotSignals[slot]);
	vk->scratchPools->slotSignals[slot].clear();
	vk->scratchPools->slotBuffers[slot].clear();
	vk->scratchPools->slotImages[slot].clear();
}


/*!	6 Dec 2026 (audit A1-6, 1.14): a slot whose fence wait failed (a lost
	device, a fence over kFenceLimit). The GPU may still read and write
	what the frame holds, so its signals, buffers, images and compare
	copies stay until the device goes (_ExitVulkan(), or never when the
	GPU stays busy); the slot itself is free for the next frame.
	In the compose slot.
*/
void
Compositor::_KeepComposeSlot(CompositorVulkan* vk, uint32 slot)
{
	_SetSlotInFlight(vk, slot, false);
	// #5548, fix 5: the shared images it read stay held
	_ShareSlotKept(slot);
	fKeptCopies.insert(fKeptCopies.end(), fSlotCopies[slot].begin(),
		fSlotCopies[slot].end());
	fSlotCopies[slot].clear();
	CompositorScratch* pools = vk->scratchPools;
	if (pools == NULL)
		return;
	pools->keptSignals.insert(pools->keptSignals.end(),
		pools->slotSignals[slot].begin(), pools->slotSignals[slot].end());
	pools->keptBuffers.insert(pools->keptBuffers.end(),
		pools->slotBuffers[slot].begin(), pools->slotBuffers[slot].end());
	pools->keptImages.insert(pools->keptImages.end(),
		pools->slotImages[slot].begin(), pools->slotImages[slot].end());
	pools->slotSignals[slot].clear();
	pools->slotBuffers[slot].clear();
	pools->slotImages[slot].clear();
}


//!	6 Dec 2026 (audit 1.3): fAsyncInFlight ends once both slots are free.
void
Compositor::_UpdateAsyncInFlight(CompositorVulkan* vk)
{
	if (!vk->slotInFlight[0] && !vk->slotInFlight[1])
		atomic_set(&fAsyncInFlight, 0);
}


//!	6 Dec 2026: a frame whose fence was not waited for is on the GPU.
bool
Compositor::_AnySlotInFlight() const
{
	return fVulkan != NULL
		&& (fVulkan->slotInFlight[0] || fVulkan->slotInFlight[1]);
}


/*!	6 Dec 2026 (audit 1.3, 1.5, A1-3): the GPU may still write the
	screen's memory: a frame in flight that copies to the back buffer or
	the scanout (fAsyncInFlight), or the scanout imports that are about to
	go. Never on Lavapipe, which has no scanout.
*/
bool
Compositor::_FrameWritesScreen() const
{
	return fVulkan != NULL
		&& (atomic_get(const_cast<int32*>(&fAsyncInFlight)) != 0 || fVulkan->scanActive);
}


/*!	6 Dec 2026 (audit 1.6, 1.8): what a frame whose fence is not waited
	for reads, held by its slot until _FreeComposeSlot(): the Skia
	signals, each window's buffer and image, the shadow masks and glass
	caches (rebuilt or replaced before the next compose), the outline
	mask, and the compare copies. In the compose slot.
*/
void
Compositor::_HoldFrame(CompositorVulkan* vk, uint32 slot,
	const LayerList& layers, std::vector<uint64>& signals)
{
	_SetSlotInFlight(vk, slot, true);
	CompositorScratch* pools = vk->scratchPools;
	if (pools == NULL)
		return;
	pools->slotSignals[slot].swap(signals);
	pools->slotBuffers[slot].clear();
	pools->slotImages[slot].clear();
	for (int32 i = 0; i < layers.CountItems(); i++) {
		Layer* layer = layers.ItemAt(i);
		if (layer->buffer.IsSet())
			pools->slotBuffers[slot].push_back(layer->buffer);
		if (layer->image.IsSet())
			pools->slotImages[slot].push_back(layer->image);
		Entry* entry = layer->entry.Get();
		if (entry == NULL)
			continue;
		if (entry->mask.IsSet())
			pools->slotBuffers[slot].push_back(entry->mask);
		if (entry->glass.IsSet())
			pools->slotBuffers[slot].push_back(entry->glass);
	}
	if (fOutlineMask.IsSet())
		pools->slotBuffers[slot].push_back(fOutlineMask);
	// GPU perf round 1, A12: the closing windows this frame draws; the
	// next animation frame lets go of fFrameGhosts
	for (int32 i = 0; fFrameGhosts != NULL && i < fFrameGhosts->CountItems();
			i++) {
		Layer* ghost = fFrameGhosts->ItemAt(i);
		if (ghost->buffer.IsSet())
			pools->slotBuffers[slot].push_back(ghost->buffer);
		if (ghost->image.IsSet())
			pools->slotImages[slot].push_back(ghost->image);
	}
}


/*!	Waits for both slots and frees them. In the compose slot: SetHidden(),
	SetMode() (_DrainForRead()), and the compose thread (6 Dec 2026, also in
	its paused or hidden pass). The wait under the slot is bounded by the GPU alone:
	the frames wait only on Skia runs already submitted.
*/
void
Compositor::_DrainComposeSlots()
{
	if (fVulkan == NULL)
		return;
	if (!fComposeSlot.IsLocked())
		log_line("compose slots drained outside the compose slot");
	atomic_set(&fDrainWanted, 0);
	bool allDone = true;
	for (uint32 i = 0; i < 2; i++) {
		const char* failure = NULL;
		if (!_WaitComposeSlot(i, &failure) && failure != NULL) {
			allDone = false;
			if (strcmp(failure, "fence timeout") == 0) {
				atomic_set(&fGpuBusy, 1);
				SkiaGpu::KeepImageMemory();
			}
			// 6 Dec 2026 (audit A1-6): the compose thread turns the GPU
			// mode off, as after its own failed wait; before, a drain on
			// another thread left it composing with a busy GPU
			_ReportFailure(failure, fVulkan->deviceGeneration);
			if (fWakeSem >= 0)
				release_sem_etc(fWakeSem, 1, B_DO_NOT_RESCHEDULE);
		}
	}
	// GPU performance round 1, A2: a frame that was waited for here is in
	// its buffer; show it. One that failed is not shown (the GPU mode ends).
	if (allDone)
		_FlipAfterFence();
	else if (fScanExtra != NULL)
		_FlipDropQueued();
	// A late frame that was never put on the screen is composed again,
	// not dropped: nothing else damages its area (2 Dec 2026).
	BRegion unshown;
	if (fPendingFence && fPendingNeedPresent)
		unshown = fPendingDamage;
	fPendingFence = false;
	fPendingNeedPresent = false;
	fPendingDamage.MakeEmpty();
	atomic_set(&fAsyncInFlight, 0);
	if (unshown.CountRects() > 0)
		Damage(unshown);
}


/*static*/ void
Compositor::_DrainForRead(void* cookie)
{
	Compositor* self = static_cast<Compositor*>(cookie);
	// 6 Dec 2026 (audit 1.3, A1-3): fAsyncInFlight is set by every frame
	// that writes the screen's memory and is not waited for, the late
	// sync frame too; a late frame in the compositor's own memory
	// (Lavapipe) is not waited for by a screen read
	if (self == NULL || atomic_get(&self->fAsyncInFlight) == 0
		|| find_thread(NULL) == self->fThread) {
		return;
	}
	if (self->fComposeSlot.IsLocked()) {
		// SetMode(), which took the slot first (SetModeGuard())
		self->_DrainComposeSlots();
		return;
	}
	self->_WaitSlotsForRead();
}


/*!	#5633, 18: the caller holds the screen's lock, and SetMode() and
	_Compose() take that lock with fComposeSlot held. So a screen read must
	not wait for the slot: it waits for the fences of the frames on the GPU,
	and changes nothing. fSlotWaitLock keeps those fences alive and in use
	meanwhile; whoever holds it takes no other lock. A wait that fails is
	left to the compose thread, which drains the slots itself and turns the
	GPU mode off.
*/
void
Compositor::_WaitSlotsForRead()
{
	bigtime_t started = system_time();
	while (true) {
		{
			BAutolock _(fSlotWaitLock);
			CompositorVulkan* vk = fVulkan;
			if (vk == NULL || atomic_get(&fAsyncInFlight) == 0)
				return;
			VkFence fences[2];
			uint32 count = 0;
			for (uint32 i = 0; i < 2; i++) {
				if (vk->slotInFlight[i])
					fences[count++] = vk->fences[i];
			}
			if (count == 0)
				return;
			VkResult result = vk->vkWaitForFences(vk->device, count, fences,
				VK_TRUE, kFenceSlice * 1000);
			if (result == VK_SUCCESS)
				return;
			if (result != VK_TIMEOUT
				|| system_time() - started >= kFenceLimit)
				break;
		}
		// the compose thread may want fSlotWaitLock for a slot of its own
		snooze(100);
	}
	atomic_set(&fDrainWanted, 1);
	if (fWakeSem >= 0)
		release_sem_etc(fWakeSem, 1, B_DO_NOT_RESCHEDULE);
}


//!	A slot's fence is on the GPU, or done with (see _WaitSlotsForRead()).
void
Compositor::_SetSlotInFlight(CompositorVulkan* vk, uint32 slot, bool inFlight)
{
	BAutolock _(fSlotWaitLock);
	vk->slotInFlight[slot] = inFlight;
}


bool
Compositor::_Compose(const BRegion& damage, const LayerList& layers,
	const ShareDrawList& shares, bool effects)
{
	CompositorVulkan* vk = fVulkan;
	fFrames++;
	vk->frameSlot = (vk->frameSlot + 1) & 1;
	vk->commands = vk->commandBuffers[vk->frameSlot];
	vk->fence = vk->fences[vk->frameSlot];
	// Issue #4768: bounded wait per frame on an async slot; if still busy,
	// defer polling to _ComposeLoop so the compose thread never freezes.
	if (vk->slotInFlight[vk->frameSlot]) {
		bigtime_t slotStart = system_time();
		VkResult slotRes = vk->vkWaitForFences(vk->device, 1, &vk->fence,
			VK_TRUE, kFenceSlice * 1000);
		if (slotRes == VK_SUCCESS) {
			_FreeComposeSlot(vk, vk->frameSlot);
		} else if (slotRes == VK_TIMEOUT) {
			fPendingFence = true;
			fPendingNeedPresent = false;
			fPendingSlot = vk->frameSlot;
			fPendingStart = slotStart;
			fPendingSignals = vk->scratchPools != NULL
				? vk->scratchPools->slotSignals[vk->frameSlot].size() : 0;
			fPendingShares = shares.CountItems();
			fPendingSkipped = 0;
			fPendingSite = "slot";
			fPendingDamage.MakeEmpty();
			fLateLogged = system_time();
			log_line("compose late %" B_PRId64 " ms site slot frameSlot %u "
				"signals %zu shares %" B_PRId32 " skipped 0",
				(fLateLogged - slotStart) / 1000, fPendingSlot,
				fPendingSignals, fPendingShares);
			// 9 Dec 2026: nothing of this frame was recorded; the kept
			// blur _PrepareEffects() counted as made stays to be made
			for (int32 i = 0; i < layers.CountItems(); i++)
				_KeepBlurStale(layers.ItemAt(i));
			Damage(damage);
			return true;
		} else {
			// 6 Dec 2026 (audit A1-6): kept, with the lost device
			_KeepComposeSlot(vk, vk->frameSlot);
			_UpdateAsyncInFlight(vk);
			_ReportFailure("device lost", vk->deviceGeneration);
			return false;
		}
	}
	// M11 step 4: the CPU compare knows no effects; it runs only on a
	// frame without them.
	bool compare = fDebug && fFrames % 100 == 1 && !effects
		&& !fFrameAnimating && !fFrameSplash;
	// M13 step 4 (review): nor the outline of a resize on Lavapipe
	for (int32 i = 0; compare && i < layers.CountItems(); i++) {
		if (layers.ItemAt(i)->outline.CountRects() > 0
			|| !layers.ItemAt(i)->seams.empty() || layers.ItemAt(i)->clipped)
			compare = false;
	}
	// start splash: the boot picture's white
	uint32 background = fFrameSplash ? 0xffffffff : fBackground;

	// A compare frame keeps the windows from drawing until the CPU copy
	// is done, so both read the same pixels. The window lock is never
	// held here.
	if (compare) {
		// 6 Dec 2026 (audit 1.2): a drawing thread that waits for a run
		// inside a message holds its window's parallel access, and the run
		// delivers through that lock: waiters give up while this waits
		if (fSkia != NULL)
			fSkia->SetComposeBlocked(true);
		for (int32 i = 0; i < layers.CountItems(); i++)
			layers.ItemAt(i)->entry->iface->LockExclusiveAccess();
		if (fSkia != NULL)
			fSkia->SetComposeBlocked(false);
	}

	vk->vkResetCommandBuffer(vk->commands, 0);
	VkCommandBufferBeginInfo begin = {};
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	VkResult recorded = vk->vkBeginCommandBuffer(vk->commands, &begin);
	// Make Skia's colour-attachment/compute/transfer writes and prior compose
	// writes visible to this frame's compute and transfer reads without a
	// full ALL_COMMANDS pipeline bubble.
	VkMemoryBarrier fromBefore = {};
	fromBefore.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	fromBefore.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT
		| VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
	// #5633, 26: and this frame's writes come after those of the frame
	// before, which may still be on the GPU and writes the same back buffer
	// and scanout
	fromBefore.dstAccessMask = VK_ACCESS_SHADER_READ_BIT
		| VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	vk->vkCmdPipelineBarrier(vk->commands,
		VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
			| VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
			| VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		0, 1, &fromBefore, 0, NULL, 0, NULL);
	// Display scaling: windows on a screen with another scale than theirs
	if (fScale != 1.0f)
		_RecordParts(layers);
	vk->vkCmdBindPipeline(vk->commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk->pipeline);

	VkMemoryBarrier between = {};
	between.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	between.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
	between.dstAccessMask = VK_ACCESS_SHADER_READ_BIT
		| VK_ACCESS_SHADER_WRITE_BIT;

	VkDescriptorBufferInfo frameInfo = {};
	frameInfo.buffer = vk->scanActive ? vk->back : vk->frame;
	frameInfo.range = VK_WHOLE_SIZE;

	// M13 step 2: the compare reads a window that Skia draws from a copy
	// of its image, made in this command buffer before the compose reads
	// the same image: the one read-back left besides screenshots.
	CompareCopies copies;
	if (compare)
		_RecordCompareCopies(layers, copies);

	// M13 step 2, gpu_debug: a timestamp after each pass
	fStampCount = 0;
	if (vk->timestamps != VK_NULL_HANDLE) {
		// GPU perf round 1, A12: this slot's range; the slot's last frame
		// gave its timestamps when its fence passed (_FreeComposeSlot)
		vk->vkCmdResetQueryPool(vk->commands, vk->timestamps,
			vk->frameSlot * kPassStamps, kPassStamps);
		_Stamp(kPassCopy);
	}

	compose_rect rect;
	memset(&rect, 0, sizeof(rect));
	rect.frameStride = vk->scanActive ? vk->backPitch / 4 : fFrameWidth;

	// M11 step 4b: the picture shown now is the old side of the slide
	bool slide = fFrameSlide && _EnsureSlideBuffers(rect.frameStride);
	if (slide && fFrameSlideSnapshot) {
		_RecordSlideCopy((uint64)frameInfo.buffer, (uint64)vk->slideOld,
			rect.frameStride);
	}

	// M13 step 3: what the layers above each one overwrite with their
	// plain copy, so it is not copied first and then overwritten (a pixel
	// under three windows was written four times). An upper layer covers
	// its shape without its glass; what an effect of an upper layer reads
	// of the frame below stays: the glass with the blur's reach, an
	// opening window's rectangle, a closing window's fade. No culling
	// during the workspace slide. The frame is the same pixels.
	std::vector<BRegion>& covered = vk->scratchPools->covered;
	covered.resize(layers.CountItems() + 1);
	for (size_t i = 0; i < covered.size(); i++)
		covered[i].MakeEmpty();
	if (!slide && !fNoCull) {
		BRegion over;
		BRegion read;
		int32 reach = window_glass_for(fStrength, fScale).reach;
		for (int32 i = 0; fFrameGhosts != NULL
				&& i < fFrameGhosts->CountItems(); i++) {
			Layer* ghost = fFrameGhosts->ItemAt(i);
			if (ghost->HasPixels()) {
				BRegion area(ghost->PixelRect());
				read.Include(&area);
			}
		}
		for (int32 i = layers.CountItems() - 1; i >= -1; i--) {
			// Display scaling: a spare edge pixel reads the one beside it
			for (size_t j = 0; i >= 0 && j < layers.ItemAt(i)->seams.size();
					j++) {
				BRegion source(layers.ItemAt(i)->seams[j].Source());
				read.Include(&source);
			}
			covered[i + 1] = over;
			covered[i + 1].Exclude(&read);
			if (i < 0)
				break;
			Layer* upper = layers.ItemAt(i);
			if (!upper->HasPixels())
				continue;
			BRegion pixels(upper->PixelRect());
			if (upper->visible >= 0) {
				read.Include(&pixels);
				continue;
			}
			BRegion plain(upper->shape);
			plain.IntersectWith(&pixels);
			BRegion glass(upper->glassFixed);
			glass.Include(&upper->glassAlpha);
			plain.Exclude(&glass);
			// the arc of a round corner is blended over what lies below
			plain.Exclude(&upper->round.edge);
			over.Include(&plain);
			if (glass.CountRects() > 0) {
				BRegion grown = grow_region(glass, reach);
				read.Include(&grown);
			}
		}
	}

	// GPU perf round 1, A10 (gpu_lean_barriers): what the layers wrote or
	// read since the last barrier, as the frames of their areas; a layer
	// that touches it gets one barrier for compute and transfer first, and
	// the barrier after every layer is left out. Off: as before.
	BRegion leanPending;
	VkMemoryBarrier leanFull = {};
	leanFull.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	leanFull.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	leanFull.dstAccessMask = VK_ACCESS_SHADER_READ_BIT
		| VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	auto leanBarrier = [&]() {
		vk->vkCmdPipelineBarrier(vk->commands,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			0, 1, &leanFull, 0, NULL, 0, NULL);
		leanPending.MakeEmpty();
		sLayerBarriers++;
	};
	// A10: a barrier inside one layer; what is pending stays pending
	auto innerBarrier = [&]() {
		vk->vkCmdPipelineBarrier(vk->commands,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			0, 1, &leanFull, 0, NULL, 0, NULL);
		sInLayerBarriers++;
	};
	int32 leanReach = window_glass_for(fStrength, fScale).reach;

	for (int32 layerIndex = -1; layerIndex < layers.CountItems();
			layerIndex++) {
		Layer* layer = layerIndex >= 0 ? layers.ItemAt(layerIndex) : NULL;
		BRegion part(damage);
		part.Exclude(&covered[layerIndex + 1]);
		// M11 step 4: a window with a shadow or glass. Without one, this
		// loop is step 2's copy.
		bool withEffects = effects && layer != NULL && layer->HasEffects()
			&& layer->HasPixels();
		BRegion glassPart;
		// the arc of a round corner, blended after the plain part
		BRegion edgePart;
		if (layer != NULL && layer->visible >= 0 && layer->HasPixels()) {
			// A10: the animation reads and writes wherever it reaches; what
			// the layers below wrote is done first, and after it as before
			if (fLeanBarriers && leanPending.CountRects() > 0)
				leanBarrier();
			// M11 step 4b: opening, scaled and faded, without its effects
			_RecordWindowAnimation(layer, damage, (uint64)frameInfo.buffer,
				rect.frameStride);
			vk->vkCmdPipelineBarrier(vk->commands,
				VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
				VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &between, 0, NULL,
				0, NULL);
			sLayerBarriers++;
			vk->vkCmdBindPipeline(vk->commands,
				VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipeline);
			continue;
		}
		if (layer != NULL) {
			if (!layer->HasPixels())
				continue;
			part.IntersectWith(&layer->shape);
			if (layer->round.area.CountRects() > 0) {
				edgePart = part;
				edgePart.IntersectWith(&layer->round.area);
				part.Exclude(&edgePart);
			}
			bool shadowHit = withEffects && layer->shadow
				&& damage.Intersects(layer->shadowArea.Frame());
			// M13 step 4: an outline outside the window is drawn too
			bool outlineHit = layer->outline.CountRects() > 0
				&& damage.Intersects(layer->outline.Frame());
			if (part.CountRects() == 0 && edgePart.CountRects() == 0
				&& !shadowHit && !outlineHit) {
				// 9 Dec 2026: its blur is not recorded; it stays to do
				_KeepBlurStale(layer);
				continue;
			}
		}
		if (fLeanBarriers) {
			// A10: every pixel this layer writes or reads of the frame
			// lies in these frames: its shape and pixels (the copy, the
			// glass, the corners, its shared views), the shadow, the
			// outline, and the blur with its reach
			BRegion touch;
			if (layer == NULL)
				touch.Include(damage.Frame());
			else {
				touch.Include(layer->shape.Frame());
				touch.Include(layer->PixelRect());
				if (layer->shadow && layer->shadowArea.CountRects() > 0)
					touch.Include(layer->shadowArea.Frame());
				if (layer->outline.CountRects() > 0)
					touch.Include(layer->outline.Frame());
				for (size_t j = 0; j < layer->seams.size(); j++)
					touch.Include(layer->seams[j].area.Frame());
				if (layer->blurRegion.CountRects() > 0) {
					BRect blur = layer->blurRegion.Frame();
					blur.InsetBy(-(float)leanReach, -(float)leanReach);
					touch.Include(blur);
				}
			}
			BRegion overlap(leanPending);
			overlap.IntersectWith(&touch);
			if (overlap.CountRects() > 0)
				leanBarrier();
			else
				sLayerBarriersSkipped++;
			leanPending.Include(&touch);
		}
		// A10: the copy's own barriers go when nothing else of this layer
		// reads or writes its pixels before the next barrier (no blur or
		// shadow before it, no outline over it)
		bool leanCopy = fLeanBarriers && !withEffects && layer != NULL
			&& layer->outline.CountRects() == 0;
		if (withEffects) {
			// The blur reads what lies below, before this window's own
			// shadow darkens it; then the shadow; then the window.
			_Stamp(kPassCopy);
			if (layer->blurRegion.CountRects() > 0) {
				_RecordBlur(layer, (uint64)frameInfo.buffer, rect.frameStride);
				_Stamp(kPassBlur);
			}
			if (layer->shadow) {
				_RecordShadow(layer, damage, (uint64)frameInfo.buffer,
					rect.frameStride);
				_Stamp(kPassShadow);
			}
			glassPart = layer->glassFixed;
			glassPart.Include(&layer->glassAlpha);
			// glass in a round corner is drawn by _RecordGlass() with the
			// corner's coverage
			BRegion both(part);
			both.Include(&edgePart);
			glassPart.IntersectWith(&both);
			part.Exclude(&glassPart);
			edgePart.Exclude(&glassPart);
			vk->vkCmdBindPipeline(vk->commands,
				VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipeline);
		}

		// M13 step 2: a window that Skia draws is read from its image; a
		// part its image does not reach (a resize not drawn yet) keeps
		// what lies below
		bool fromImage = layer != NULL && layer->image.IsSet();
		VkBuffer source = frameInfo.buffer;
		if (layer != NULL && !fromImage)
			source = (VkBuffer)layer->buffer->VulkanBuffer();
		push_compose_buffers(vk, source, frameInfo.buffer,
			fromImage ? (VkImageView)layer->image->View() : VK_NULL_HANDLE);
		if (fromImage) {
			BRegion pixels(layer->PixelRect());
			part.IntersectWith(&pixels);
		}

		rect.fill = layer == NULL ? 1 : fromImage ? kComposeFromImage : 0;
		rect.color = background;
		rect.sourceStride = layer != NULL ? layer->buffer->Width() : 0;
		bool copied = false;
		if (fromImage && part.CountRects() > 0) {
			// M13 (step 3's copy path, done with step 2): the plain part of
			// a Skia window is a transfer copy from its image into the
			// frame, the same bytes as the copy shader. On Lavapipe
			// texelFetch in compose.comp cost 150-160 ms per frame while
			// dragging (QEMU, "compose passes"), a copy is a row memcpy.
			// review 17 Nov 2026: without memory for the list the shader
			// below copies the part
			copied = _RecordImageCopy(layer, part, frameInfo.buffer,
				rect.frameStride, leanCopy);
		} else if (layer != NULL && part.CountRects() > 0) {
			// M13 step 3: a Painter window's plain part too, row by row
			// from its buffer (vkCmdCopyBuffer), the same words
			copied = _RecordBufferCopy(layer, part, frameInfo.buffer,
				rect.frameStride, leanCopy);
		}
		// 5625U stick, 17 Nov 2026: part stays as it is; the window's
		// shared views below are drawn inside it (part was emptied after
		// the copy, and VulkanTeapot's zero-copy view stayed white)
		for (int32 i = 0; !copied && i < part.CountRects(); i++) {
			clipping_rect r = part.RectAtInt(i);
			rect.frameX = r.left;
			rect.frameY = r.top;
			rect.width = r.right - r.left + 1;
			rect.height = r.bottom - r.top + 1;
			if (layer != NULL) {
				rect.sourceX = r.left - layer->SourceLeft();
				rect.sourceY = r.top - layer->SourceTop();
			}
			vk->vkCmdPushConstants(vk->commands, vk->pipelineLayout,
				VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(rect), &rect);
			vk->vkCmdDispatch(vk->commands, (rect.width + 15) / 16,
				(rect.height + 15) / 16, 1);
			sComposeDispatches++;
			sComposeCopied += (int64)rect.width * rect.height;
		}
		if (withEffects && glassPart.CountRects() > 0) {
			// next to the copy above, on other pixels: no barrier between
			_Stamp(kPassCopy);
			_RecordGlass(layer, glassPart, (uint64)frameInfo.buffer,
				rect.frameStride);
			_Stamp(kPassGlass);
			vk->vkCmdBindPipeline(vk->commands,
				VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipeline);
			// a shared view below is drawn over all of the window's part
			part.Include(&glassPart);
		}
		if (edgePart.CountRects() > 0) {
			// A zero-copy shared view reaching into a corner draws those
			// pixels itself through _RecordShareCorners() over the untouched
			// background below, so _RecordCorners() skips them to avoid
			// double-blending.
			BRegion windowCorners(edgePart);
			for (int32 s = 0; s < shares.CountItems(); s++) {
				ShareDraw mapped;
				ShareDraw* draw = _ShareOn(layer, shares.ItemAt(s), mapped);
				if (draw == NULL)
					continue;
				// #5613: a see-through view goes over the window's own
				// corner, so that corner is composed first (without glass
				// the view's clear pixels showed the desktop)
				if (draw->premultiplied)
					continue;
				BRegion shareArea(draw->shape);
				BRegion shareImage(BRect((float)draw->left, (float)draw->top,
					(float)draw->left + draw->shownWidth - 1,
					(float)draw->top + draw->shownHeight - 1));
				shareArea.IntersectWith(&shareImage);
				windowCorners.Exclude(&shareArea);
			}
			// on other pixels than the copy and the glass: no barrier
			if (windowCorners.CountRects() > 0) {
				_RecordCorners(layer, windowCorners, (uint64)frameInfo.buffer,
					rect.frameStride);
				vk->vkCmdBindPipeline(vk->commands,
					VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipeline);
			}
			// a shared view below is drawn over the corners too, so a
			// zero-copy view keeps its corner pixels (review)
			part.Include(&edgePart);
		}
		// the next layer writes over this one
		if (!fLeanBarriers) {
			vk->vkCmdPipelineBarrier(vk->commands,
				VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
				VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &between, 0, NULL,
				0, NULL);
			sLayerBarriers++;
		} else {
			// A10: only its own shared views write over this layer's
			// pixels (the copy may have been a transfer)
			bool viewsOver = false;
			for (int32 s = 0; layer != NULL && s < shares.CountItems(); s++) {
				ShareDraw* draw = shares.ItemAt(s);
				if (draw->window != NULL
					&& draw->window == layer->Owner()->window) {
					viewsOver = true;
					break;
				}
			}
			if (viewsOver) {
				BRegion kept(leanPending);
				leanBarrier();
				leanPending = kept;
			} else
				sLayerBarriersSkipped++;
		}

		// A10: what this layer's shared views wrote, so a view that
		// overlaps an earlier one (and the outline below) waits for it, as
		// the barrier after each view does without the switch
		BRegion sharesWritten;

		// M11 step 3b: the window's shared views, over its own pixels and
		// under the next window.
		for (int32 s = 0; layer != NULL && s < shares.CountItems(); s++) {
			ShareDraw mapped;
			ShareDraw* draw = _ShareOn(layer, shares.ItemAt(s), mapped);
			if (draw == NULL)
				continue;
			BRegion view(part);
			view.IntersectWith(&draw->shape);
			BRegion image(BRect((float)draw->left, (float)draw->top,
				(float)draw->left + draw->shownWidth - 1,
				(float)draw->top + draw->shownHeight - 1));
			view.IntersectWith(&image);
			if (view.CountRects() == 0)
				continue;
			bool viewWaited = false;
			if (fLeanBarriers && sharesWritten.Intersects(view.Frame())) {
				BRegion overlap(sharesWritten);
				overlap.IntersectWith(&view);
				if (overlap.CountRects() > 0) {
					// #5613's see-through view also reads what is below it
					innerBarrier();
					viewWaited = true;
					sharesWritten.MakeEmpty();
				}
			}
			if (fLeanBarriers)
				sharesWritten.Include(&view);
			BRegion shareCorners;
			if (layer->round.IsRound()) {
				shareCorners = view;
				shareCorners.IntersectWith(&layer->round.area);
				view.Exclude(&shareCorners);
			}
			if (view.CountRects() > 0
				&& (draw->premultiplied || draw->scale != 1.0f)) {
				// #5613: a see-through view (AS_R5_SHARE_ALPHA) over the
				// window's pixels and glass composed below; display
				// scaling: also a view that is enlarged
				_RecordShareOver(draw, view, (uint64)frameInfo.buffer,
					rect.frameStride);
				vk->vkCmdBindPipeline(vk->commands,
					VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipeline);
			} else if (view.CountRects() > 0) {
				push_compose_buffers(vk, draw->buffer, frameInfo.buffer);
				rect.fill = 0;
				rect.sourceStride = draw->pitch / 4;
				for (int32 i = 0; i < view.CountRects(); i++) {
					clipping_rect r = view.RectAtInt(i);
					rect.frameX = r.left;
					rect.frameY = r.top;
					rect.width = r.right - r.left + 1;
					rect.height = r.bottom - r.top + 1;
					rect.sourceX = r.left - draw->left;
					rect.sourceY = r.top - draw->top;
					vk->vkCmdPushConstants(vk->commands, vk->pipelineLayout,
						VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(rect), &rect);
					vk->vkCmdDispatch(vk->commands, (rect.width + 15) / 16,
						(rect.height + 15) / 16, 1);
					sComposeDispatches++;
					sComposeCopied += (int64)rect.width * rect.height;
				}
			}
			if (shareCorners.CountRects() > 0) {
				_RecordShareCorners(layer, draw, shareCorners,
					(uint64)frameInfo.buffer, rect.frameStride);
				vk->vkCmdBindPipeline(vk->commands,
					VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipeline);
			}
			// A10: its pixels are in the layer's shape, in leanPending; a
			// view that waited above is counted as an in-layer barrier
			if (fLeanBarriers) {
				if (!viewWaited)
					sLayerBarriersSkipped++;
			} else {
				vk->vkCmdPipelineBarrier(vk->commands,
					VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
					VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &between, 0,
					NULL, 0, NULL);
				sLayerBarriers++;
			}
		}

		// M13 step 4: the outline of a resize on Lavapipe, over the window
		// and its shared views, under the next window
		// A10: it reads and writes pixels this layer's own compute writes
		// may have written (copy, glass, corners, shadow, shared views),
		// with no barrier since when the layer has no shared view
		if (fLeanBarriers && layer != NULL
			&& layer->outline.CountRects() > 0) {
			BRect outline = layer->outline.Frame();
			bool wrote = sharesWritten.Intersects(outline)
				|| layer->shape.Intersects(outline)
				|| layer->PixelRect().Intersects(outline)
				|| (layer->shadow && layer->shadowArea.Intersects(outline));
			if (wrote)
				innerBarrier();
		}
		if (layer != NULL && layer->outline.CountRects() > 0
			&& _RecordOutline(layer, damage, (uint64)frameInfo.buffer,
				rect.frameStride)) {
			vk->vkCmdBindPipeline(vk->commands,
				VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipeline);
		}
		// Display scaling: last, from what this window put in the frame
		if (layer != NULL && !layer->seams.empty()) {
			_RecordSeams(layer, damage, (uint64)frameInfo.buffer,
				rect.frameStride);
		}
	}

	// A10: what the layers wrote is done before the closing windows, the
	// slide and the scanout copy read it
	if (fLeanBarriers && leanPending.CountRects() > 0)
		leanBarrier();

	// M11 step 4b: windows that closed, over the others, then the slide
	for (int32 i = 0; fFrameGhosts != NULL && i < fFrameGhosts->CountItems();
			i++) {
		Layer* ghost = fFrameGhosts->ItemAt(i);
		_RecordWindowAnimation(ghost, damage, (uint64)frameInfo.buffer,
			rect.frameStride);
		vk->vkCmdPipelineBarrier(vk->commands,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &between, 0, NULL, 0,
			NULL);
	}
	if (slide) {
		_RecordSlideCopy((uint64)frameInfo.buffer, (uint64)vk->slideNew,
			rect.frameStride);
		_RecordSlide((uint64)frameInfo.buffer, rect.frameStride);
	}
	_Stamp(fFrameAnimating ? kPassAnimation : kPassCopy);

	// Decision 4: the damaged rows of the back buffer onto the scanout, in
	// this submit, under this fence. Each pitch is its buffer's own.
	// The race with the software cursor: from here until _Present has drawn
	// the cursor, the GPU writes the back buffer and the front, which the
	// mouse thread reads and writes (MoveCursorTo, under the parallel
	// lock). The exclusive lock keeps it out for that time, usually a
	// millisecond; a late fence holds the cursor that long.
	bool exclusive = false;
	bool hasSoftwareCursor = false;
	if (vk->scanActive) {
		// Only take exclusive screen access when a software cursor is active:
		// a hardware cursor updates the display's cursor registers on its own
		// and never touches vk->back or vk->scanout, so leaving exclusive
		// unlocked lets the cursor keep moving smoothly during GPU rendering.
		// radeon_hd has one only with "hardware_cursor true" (#5609); without
		// it every AMD screen has a software cursor.
		clipping_rect cursor;
		hasSoftwareCursor = static_cast<AccelerantHWInterface*>(fScreen)
			->SoftwareCursorFrame(&cursor);
		if (hasSoftwareCursor) {
			// Drain any async compose slot before taking exclusive screen
			// access so _DrainForRead can never invert locks.
			if (atomic_get(&fAsyncInFlight) != 0)
				_DrainComposeSlots();
			exclusive = fScreen->LockExclusiveAccess();
			hasSoftwareCursor = static_cast<AccelerantHWInterface*>(fScreen)
				->SoftwareCursorFrame(&cursor);
			if (!hasSoftwareCursor && exclusive) {
				fScreen->UnlockExclusiveAccess();
				exclusive = false;
			}
		}
		BRegion copy(damage);
		if (hasSoftwareCursor)
			copy.Exclude(cursor);
		// GPU performance round 1, A2 (gpu_page_flip): the copy writes the
		// buffer that is not shown and shows it after the fence; a software
		// cursor draws into the boot frame buffer, so it ends the flip.
		int32 flipTarget = _FlipTarget(vk, copy,
			hasSoftwareCursor ? "software cursor" : NULL);
		VkBuffer copyTarget = (VkBuffer)_FlipBuffer(vk, flipTarget);
		// GPU perf round 1, A6: with gpu_rect_compose a rectangle that is
		// not whole rows goes through compose.comp (one dispatch instead of
		// one copy region per row); whole rows stay one copy. Lavapipe has
		// no scanout, so this is a GPU only. With A2 it writes the flip
		// target, which is imported for the shader too (scanStorage).
		bool rectCompose = fRectCompose && vk->scanStorage && !fOnLavapipe;
		// The compose and the copies before it may both have written the
		// back buffer (A10 leaves the transfer writes without their own
		// barrier); the scanout is read by the copy and the shader
		VkMemoryBarrier toCopy = {};
		toCopy.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
		toCopy.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT
			| VK_ACCESS_TRANSFER_WRITE_BIT;
		toCopy.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT
			| (rectCompose ? VK_ACCESS_SHADER_READ_BIT : 0);
		vk->vkCmdPipelineBarrier(vk->commands,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT
				| (rectCompose ? VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT : 0),
			0, 1, &toCopy, 0, NULL, 0, NULL);
		std::vector<VkBufferCopy>& regions = vk->scratchPools->bufferCopies;
		regions.clear();
		bool rectsPushed = false;
		// GPU performance round 1, A3 (gpu_multi_scanout): each screen's
		// part into its own buffer
		if (_MultiScanActive()) {
			_MultiScanRecord(vk, copy);
			copy.MakeEmpty();
		}
		for (int32 i = 0; i < copy.CountRects(); i++) {
			clipping_rect r = copy.RectAtInt(i);
			uint32 widthBytes = (uint32)(r.right - r.left + 1) * 4;
			// One linear copy only when the rows are contiguous in both
			// buffers. A partial row has a gap, and one copy would overwrite it.
			if (vk->backPitch == vk->scanPitch && r.left == 0
				&& widthBytes == vk->backPitch) {
				VkBufferCopy c = {};
				c.srcOffset = (uint64)r.top * vk->backPitch;
				c.dstOffset = (uint64)r.top * vk->scanPitch;
				c.size = (uint64)(r.bottom - r.top + 1) * vk->backPitch;
				regions.push_back(c);
				continue;
			}
			if (rectCompose && r.bottom > r.top) {
				if (!rectsPushed) {
					vk->vkCmdBindPipeline(vk->commands,
						VK_PIPELINE_BIND_POINT_COMPUTE, vk->pipeline);
					push_compose_buffers(vk, vk->back, copyTarget);
					rectsPushed = true;
				}
				compose_rect scanRect;
				memset(&scanRect, 0, sizeof(scanRect));
				scanRect.sourceX = r.left;
				scanRect.sourceY = r.top;
				scanRect.sourceStride = vk->backPitch / 4;
				scanRect.frameX = r.left;
				scanRect.frameY = r.top;
				scanRect.frameStride = vk->scanPitch / 4;
				scanRect.width = r.right - r.left + 1;
				scanRect.height = r.bottom - r.top + 1;
				vk->vkCmdPushConstants(vk->commands, vk->pipelineLayout,
					VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(scanRect),
					&scanRect);
				vk->vkCmdDispatch(vk->commands, (scanRect.width + 15) / 16,
					(scanRect.height + 15) / 16, 1);
				sComposeDispatches++;
				sScanRects++;
				continue;
			}
			for (int32 y = r.top; y <= r.bottom; y++) {
				VkBufferCopy c = {};
				c.srcOffset = (uint64)y * vk->backPitch + (uint64)r.left * 4;
				c.dstOffset = (uint64)y * vk->scanPitch + (uint64)r.left * 4;
				c.size = widthBytes;
				regions.push_back(c);
			}
		}
		if (!regions.empty()) {
			vk->vkCmdCopyBuffer(vk->commands, vk->back, copyTarget,
				(uint32)regions.size(), regions.data());
		}
		sScanRegions += (int64)regions.size();
		fFrontByVulkan = true;
	} else
		fFrontByVulkan = false;

	VkMemoryBarrier toHost = {};
	toHost.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	toHost.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	toHost.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
	vk->vkCmdPipelineBarrier(vk->commands,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &toHost, 0, NULL, 0, NULL);
	// M13 step 2: Skia's next run draws into images this frame reads;
	// synchronize against Skia's graphics/compute/transfer stages without
	// stalling ALL_COMMANDS.
	vk->vkCmdPipelineBarrier(vk->commands,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT
			| VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
			| VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
			| VK_PIPELINE_STAGE_TRANSFER_BIT,
		0, 0, NULL, 0, NULL, 0, NULL);
	// A driver without memory for the commands says so here. Those commands
	// have no end, so they do not go to the GPU: the frame failed.
	if (recorded == VK_SUCCESS)
		recorded = vk->vkEndCommandBuffer(vk->commands);

	VkSubmitInfo submit = {};
	submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submit.commandBufferCount = 1;
	submit.pCommandBuffers = &vk->commands;
	vk->vkResetFences(vk->device, 1, &vk->fence);
	vk->fenceSubmitted[vk->frameSlot] = false;
	bigtime_t started = system_time();
	// M13 step 2 (replaces SyncToCpu::kYes): the frame waits on the GPU for
	// every Skia run submitted before it. Taken under the queue lock, so
	// no run's submit lands between taking the semaphores and this one.
	// GPU perf round 1, C2: the scratch's vectors, empty at this point
	std::vector<uint64>& signals = vk->scratchPools->signals;
	std::vector<VkSemaphore>& waits = vk->scratchPools->waits;
	std::vector<VkPipelineStageFlags>& waitStages
		= vk->scratchPools->waitStages;
	signals.clear();
	waits.clear();
	waitStages.clear();
	SkiaGpu::LockQueue();
	if (fSkia != NULL && !fSkia->IsShutDown())
		fSkia->TakeSignals(signals);
	for (size_t i = 0; i < signals.size(); i++) {
		waits.push_back((VkSemaphore)signals[i]);
		waitStages.push_back(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
			| VK_PIPELINE_STAGE_TRANSFER_BIT);
	}
	submit.waitSemaphoreCount = (uint32)waits.size();
	submit.pWaitSemaphores = waits.empty() ? NULL : &waits[0];
	submit.pWaitDstStageMask = waitStages.empty() ? NULL : &waitStages[0];
	VkResult result = recorded;
	if (result == VK_SUCCESS)
		result = vk->vkQueueSubmit(vk->queue, 1, &submit, vk->fence);
	SkiaGpu::UnlockQueue();
	// 6 Dec 2026 (audit 1.18, A1-6): the GPU runs this frame from here on
	bool submitted = result == VK_SUCCESS;
	vk->fenceSubmitted[vk->frameSlot] = submitted;
	bool forced = fForceFail;
	if (forced) {
		// gpu_compositor_fail: the first submit counts as failed
		fForceFail = false;
		result = VK_ERROR_UNKNOWN;
	}

	// On hardware direct scanout with a hardware cursor (!exclusive, !compare,
	// !fOnLavapipe), keep this compose slot in flight (2 frames in flight)
	// and hold its signals/buffers/images until the slot is reused on the
	// next-but-one frame. GPU perf round 1, A12: an animation frame too
	// (_HoldFrame() holds the closing windows, the slide buffers wait for
	// both slots before a new size), and with gpu_debug's timestamps (one
	// query range per slot). A2: a flip waits for its frame's fence.
	// HDR: a screen in HDR converts a frame that is ready.
	bool asyncScanout = result == VK_SUCCESS && fFrontByVulkan && !exclusive
		&& !compare && !fOnLavapipe && !_FlipActive() && !HDRScreen::Any();
	if (asyncScanout) {
		sAsyncFrames++;
		if (fFrameAnimating)
			sAsyncAnimationFrames++;
		uint32 slot = vk->frameSlot;
		// 6 Dec 2026 (audit 1.8): with the shadow masks, the glass caches
		// and the outline mask the frame reads
		_HoldFrame(vk, slot, layers, signals);
		// #5548, fix 5: and the shared images it reads, until its fence
		_ShareMarkSlot(shares, slot);
		atomic_set(&fAsyncInFlight, 1);
		bigtime_t took = system_time() - started;
		if (fSampleCount < (int32)(sizeof(fSamples) / sizeof(fSamples[0])))
			fSamples[fSampleCount++] = took;
		if (shares.CountItems() > 0 && fShareSampleCount
				< (int32)(sizeof(fShareSamples) / sizeof(fShareSamples[0]))) {
			fShareSamples[fShareSampleCount++] = took;
			fShareAsyncCount++;
		}
		sComposeFrames++;
		return true;
	}

	// Issue #4768: wait at most one bounded slice (kFenceSlice) inside
	// _Compose(). If the fence is still busy, keep window buffers/signals
	// alive in the slot and hand off polling to _ComposeLoop() so the compose
	// thread skips frames and keeps retiring client swapchain images instead
	// of freezing for 15 s + 5 s.
	const char* failure = NULL;
	if (result != VK_SUCCESS)
		failure = forced ? "forced failure" : "submit";
	if (failure == NULL) {
		bool forceTimeout = fForceTimeout && fFrames >= 10;
		if (forceTimeout) {
			snooze(kFenceSlice);
			result = VK_TIMEOUT;
		} else {
			result = vk->vkWaitForFences(vk->device, 1, &vk->fence, VK_TRUE,
				kFenceSlice * 1000);
		}
		if (result == VK_TIMEOUT) {
			if (exclusive)
				fScreen->UnlockExclusiveAccess();
			if (compare) {
				for (int32 i = 0; i < layers.CountItems(); i++)
					layers.ItemAt(i)->entry->iface->UnlockExclusiveAccess();
			}
			uint32 slot = vk->frameSlot;
			// 6 Dec 2026 (audit 1.6): the compare copies are still being
			// written by the GPU; they go with the slot
			_FreeCompareCopies(fSlotCopies[slot]);
			fSlotCopies[slot].swap(copies);
			// audit 1.8: the effect buffers too
			size_t signalCount = signals.size();
			_HoldFrame(vk, slot, layers, signals);
			_ShareMarkSlot(shares, slot);
			// audit 1.3: a screen read waits for a frame that writes the
			// screen's memory, the late one too
			if (fFrontByVulkan)
				atomic_set(&fAsyncInFlight, 1);
			fPendingFence = true;
			fPendingNeedPresent = !fFrontByVulkan;
			fPendingSlot = slot;
			fPendingStart = started;
			fPendingSignals = signalCount;
			fPendingShares = shares.CountItems();
			fPendingSkipped = 0;
			fPendingSite = "sync";
			fPendingDamage = damage;
			fForceTimeoutActive = forceTimeout;
			fLateLogged = system_time();
			log_line("compose late %" B_PRId64 " ms site sync frameSlot %u "
				"signals %zu shares %" B_PRId32 " skipped 0",
				(fLateLogged - started) / 1000, slot, fPendingSignals,
				fPendingShares);
			sComposeFrames++;
			return true;
		}
		if (result != VK_SUCCESS)
			failure = "device lost";
	}
	if (failure != NULL) {
		// M13 step 2: the semaphores and the compare copies stay; the GPU
		// may still use them, and the GPU drawing goes off now.
		// 6 Dec 2026 (audit 1.18, A1-6): a frame that was submitted keeps
		// what it reads, the windows' buffers and images too (the layers
		// go at the end of the compose loop's pass), until the device
		// goes. The forced failure (gpu_compositor_fail) is a test on a
		// working device: its fence is waited for, as a frame's would be.
		if (submitted) {
			uint32 slot = vk->frameSlot;
			VkResult waited = VK_ERROR_DEVICE_LOST;
			if (forced) {
				waited = VK_TIMEOUT;
				for (bigtime_t spent = 0; spent < kFenceLimit && !fQuit
						&& waited == VK_TIMEOUT; spent += kFenceSlice) {
					waited = vk->vkWaitForFences(vk->device, 1, &vk->fence,
						VK_TRUE, kFenceSlice * 1000);
				}
			}
			if (waited == VK_SUCCESS)
				_FreeCompareCopies(copies);
			else {
				_FreeCompareCopies(fSlotCopies[slot]);
				fSlotCopies[slot].swap(copies);
				_HoldFrame(vk, slot, layers, signals);
				_ShareMarkSlot(shares, slot);
				_KeepComposeSlot(vk, slot);
				if (forced) {
					atomic_set(&fGpuBusy, 1);
					SkiaGpu::KeepImageMemory();
				}
			}
		}
		if (exclusive)
			fScreen->UnlockExclusiveAccess();
		if (compare) {
			for (int32 i = 0; i < layers.CountItems(); i++)
				layers.ItemAt(i)->entry->iface->UnlockExclusiveAccess();
		}
		// handled by _ComposeLoop() once the compose slot is free: the
		// restart after a reset, or the CPU mode (step 5)
		_ReportFailure(failure, vk->deviceGeneration);
		return false;
	}

	// GPU performance round 1, A2: the frame is in its buffer; show it
	_FlipAfterFence();
	bigtime_t took = system_time() - started;
	if (fSampleCount < (int32)(sizeof(fSamples) / sizeof(fSamples[0])))
		fSamples[fSampleCount++] = took;
	if (shares.CountItems() > 0 && fShareSampleCount
			< (int32)(sizeof(fShareSamples) / sizeof(fShareSamples[0])))
		fShareSamples[fShareSampleCount++] = took;
	if (!signals.empty())
		fSkia->ReturnSignals(signals);
	_TakeStamps(vk->frameSlot);
	sComposeFrames++;

	if (compare) {
		// The CPU cannot read an imported image; those parts are left out.
		BRegion shared;
		for (int32 s = 0; s < shares.CountItems(); s++)
			shared.Include(&shares.ItemAt(s)->shape);
		_Compare(damage, layers, background, shared, copies);
		for (int32 i = 0; i < layers.CountItems(); i++)
			layers.ItemAt(i)->entry->iface->UnlockExclusiveAccess();
	}
	_FreeCompareCopies(copies);

	_Present(damage);
	if (exclusive)
		fScreen->UnlockExclusiveAccess();
	return true;
}


/*!	M13 step 2, a compare frame: each window image into host memory, in the
	frame's command buffer, before the compose reads it. The image goes
	back to the sampler's layout after the copy.
*/
void
Compositor::_RecordCompareCopies(const LayerList& layers,
	CompareCopies& copies)
{
	CompositorVulkan* vk = fVulkan;
	for (int32 l = 0; l < layers.CountItems(); l++) {
		Layer* layer = layers.ItemAt(l);
		if (!layer->image.IsSet())
			continue;
		SkiaImage* image = layer->image.Get();
		CompareCopy copy;
		copy.layer = layer;
		VkBuffer buffer;
		VkDeviceMemory memory;
		if (!compositor_allocate_host_buffer(vk,
				(uint64)image->Width() * image->Height() * 4, &buffer,
				&memory, &copy.bits))
			continue;
		copy.buffer = (uint64)buffer;
		copy.memory = (uint64)memory;
		VkImageMemoryBarrier barrier = {};
		barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier.srcAccessMask = 0;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
		barrier.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = (VkImage)image->Image();
		barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		barrier.subresourceRange.levelCount = 1;
		barrier.subresourceRange.layerCount = 1;
		vk->vkCmdPipelineBarrier(vk->commands,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &barrier);
		VkBufferImageCopy region = {};
		region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		region.imageSubresource.layerCount = 1;
		region.imageExtent.width = image->Width();
		region.imageExtent.height = image->Height();
		region.imageExtent.depth = 1;
		vk->vkCmdCopyImageToBuffer(vk->commands, (VkImage)image->Image(),
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
		barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
		barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		vk->vkCmdPipelineBarrier(vk->commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, NULL, 0, NULL, 1,
			&barrier);
		copies.push_back(copy);
	}
}


//!	After the fence (or with the GPU idle): the compare copies go.
void
Compositor::_FreeCompareCopies(CompareCopies& copies)
{
	CompositorVulkan* vk = fVulkan;
	for (size_t i = 0; i < copies.size(); i++) {
		vk->vkDestroyBuffer(vk->device, (VkBuffer)copies[i].buffer, NULL);
		vk->vkFreeMemory(vk->device, (VkDeviceMemory)copies[i].memory, NULL);
	}
	copies.clear();
}


/*!	M13: \a region (screen pixels inside the window's image) copied from
	the image into the frame with vkCmdCopyImageToBuffer. The image goes
	to TRANSFER_SRC_OPTIMAL and back to the sampler's layout; the frame's
	writes before and after are ordered with the compute passes.
*/
bool
Compositor::_RecordImageCopy(const Layer* layer, const BRegion& region,
	VkBuffer_T* frame, uint32 frameStride, bool lean)
{
	CompositorVulkan* vk = fVulkan;
	SkiaImage* image = layer->image.Get();
	int32 count = region.CountRects();
	std::vector<VkBufferImageCopy>& copies = vk->scratchPools->imageCopies;
	copies.resize(count);
	int32 sourceLeft = layer->SourceLeft();
	int32 sourceTop = layer->SourceTop();
	for (int32 i = 0; i < count; i++) {
		clipping_rect r = region.RectAtInt(i);
		VkBufferImageCopy& copy = copies[i];
		memset(&copy, 0, sizeof(copy));
		copy.bufferOffset = ((uint64)r.top * frameStride + r.left) * 4;
		copy.bufferRowLength = frameStride;
		copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		copy.imageSubresource.layerCount = 1;
		copy.imageOffset.x = r.left - sourceLeft;
		copy.imageOffset.y = r.top - sourceTop;
		copy.imageExtent.width = r.right - r.left + 1;
		copy.imageExtent.height = r.bottom - r.top + 1;
		copy.imageExtent.depth = 1;
	}

	VkMemoryBarrier before = {};
	before.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	before.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	before.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	VkImageMemoryBarrier toCopy = {};
	toCopy.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	toCopy.srcAccessMask = 0;
	toCopy.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
	toCopy.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	toCopy.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	toCopy.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	toCopy.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	toCopy.image = (VkImage)image->Image();
	toCopy.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	toCopy.subresourceRange.levelCount = 1;
	toCopy.subresourceRange.layerCount = 1;
	// GPU perf round 1, A10: lean, the layer's barrier ordered the frame;
	// the image's layout changes stay
	vk->vkCmdPipelineBarrier(vk->commands,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_PIPELINE_STAGE_TRANSFER_BIT, 0, lean ? 0 : 1, &before, 0, NULL, 1,
		&toCopy);
	vk->vkCmdCopyImageToBuffer(vk->commands, (VkImage)image->Image(),
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, frame, count, copies.data());
	sComposeRegions += count;
	for (int32 i = 0; i < count; i++) {
		sComposeCopied += (int64)copies[i].imageExtent.width
			* copies[i].imageExtent.height;
	}

	VkMemoryBarrier after = {};
	after.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	after.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	after.dstAccessMask = VK_ACCESS_SHADER_READ_BIT
		| VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	VkImageMemoryBarrier toRead = toCopy;
	toRead.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
	toRead.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
	toRead.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
	toRead.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	vk->vkCmdPipelineBarrier(vk->commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		0, lean ? 0 : 1, &after, 0, NULL, 1, &toRead);
	return true;
}


/*!	M13 step 3: \a region (screen pixels inside the window's buffer)
	copied row by row from the buffer into the frame with vkCmdCopyBuffer;
	ordered with the compute passes before and after.
*/
bool
Compositor::_RecordBufferCopy(const Layer* layer, const BRegion& region,
	VkBuffer_T* frame, uint32 frameStride, bool lean)
{
	CompositorVulkan* vk = fVulkan;
	std::vector<VkBufferCopy>& copies = vk->scratchPools->bufferCopies;
	copies.clear();
	uint32 sourceStride = layer->buffer->Width();
	// GPU perf round 1, A6: with gpu_rect_compose on a GPU, a rectangle of
	// more than one row that is not whole rows goes to compose.comp (one
	// dispatch, false here) instead of one copy region per row
	if (fRectCompose && !fOnLavapipe) {
		for (int32 i = 0; i < region.CountRects(); i++) {
			clipping_rect r = region.RectAtInt(i);
			uint32 width = (uint32)(r.right - r.left + 1);
			if (r.bottom > r.top && !(sourceStride == frameStride
					&& r.left == layer->left && r.left == 0
					&& width == sourceStride))
				return false;
		}
	}
	for (int32 i = 0; i < region.CountRects(); i++) {
		clipping_rect r = region.RectAtInt(i);
		uint32 sourceX = r.left - layer->left;
		uint32 width = (uint32)(r.right - r.left + 1);
		// Pitches are in pixels. One copy per rectangle when they match and
		// the rectangle is the whole row; otherwise the gap between rows
		// would be copied too.
		if (sourceStride == frameStride && sourceX == 0 && r.left == 0
			&& width == sourceStride) {
			uint32 sourceY = r.top - layer->top;
			VkBufferCopy c = {};
			c.srcOffset = (uint64)sourceY * sourceStride * 4;
			c.dstOffset = (uint64)r.top * frameStride * 4;
			c.size = (uint64)(r.bottom - r.top + 1) * sourceStride * 4;
			copies.push_back(c);
			continue;
		}
		for (int32 y = r.top; y <= r.bottom; y++) {
			uint32 sourceY = y - layer->top;
			VkBufferCopy c = {};
			c.srcOffset = ((uint64)sourceY * sourceStride + sourceX) * 4;
			c.dstOffset = ((uint64)y * frameStride + r.left) * 4;
			c.size = (uint64)width * 4;
			copies.push_back(c);
		}
	}
	VkMemoryBarrier before = {};
	before.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	before.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	before.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	// GPU perf round 1, A10: lean, the layer's barrier ordered the frame
	if (!lean) {
		vk->vkCmdPipelineBarrier(vk->commands,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &before, 0, NULL, 0, NULL);
	}
	if (!copies.empty()) {
		vk->vkCmdCopyBuffer(vk->commands,
			(VkBuffer)layer->buffer->VulkanBuffer(), frame,
			(uint32)copies.size(), copies.data());
	}
	sComposeRegions += (int64)copies.size();
	for (size_t i = 0; i < copies.size(); i++)
		sComposeCopied += (int64)copies[i].size / 4;
	VkMemoryBarrier after = {};
	after.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	after.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	after.dstAccessMask = VK_ACCESS_SHADER_READ_BIT
		| VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT
		| VK_ACCESS_TRANSFER_WRITE_BIT;
	if (!lean) {
		vk->vkCmdPipelineBarrier(vk->commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT
				| VK_PIPELINE_STAGE_TRANSFER_BIT,
			0, 1, &after, 0, NULL, 0, NULL);
	}
	return true;
}


//!	M13 step 2, gpu_debug: a timestamp; the time since the last one counts
//!	for \a pass.
void
Compositor::_Stamp(int32 pass)
{
	CompositorVulkan* vk = fVulkan;
	if (vk->timestamps == VK_NULL_HANDLE || fStampCount >= kPassStamps)
		return;
	vk->vkCmdWriteTimestamp(vk->commands,
		VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, vk->timestamps,
		vk->frameSlot * kPassStamps + fStampCount);
	fStampPass[fStampCount++] = pass;
	// GPU perf round 1, A12: kept with the slot until its fence
	uint32 slot = vk->frameSlot & 1;
	fSlotStampCount[slot] = fStampCount;
	fSlotStampPass[slot][fStampCount - 1] = pass;
}


//!	After the fence: the frame's timestamps into the per-pass sums.
//!	GPU perf round 1, A12: those of \a slot's frame, once.
void
Compositor::_TakeStamps(uint32 slot)
{
	CompositorVulkan* vk = fVulkan;
	slot &= 1;
	int32 count = fSlotStampCount[slot];
	fSlotStampCount[slot] = 0;
	if (vk == NULL || vk->timestamps == VK_NULL_HANDLE || count < 2)
		return;
	uint64 values[kPassStamps];
	if (vk->vkGetQueryPoolResults(vk->device, vk->timestamps,
			slot * kPassStamps, count, sizeof(values), values,
			sizeof(uint64), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
		return;
	const int32* passes = fSlotStampPass[slot];
	for (int32 i = 1; i < count; i++) {
		if (values[i] < values[i - 1])
			continue;
		fPassTime[passes[i]] += (bigtime_t)((values[i] - values[i - 1])
			* (double)vk->timestampPeriod / 1000.0);
	}
	fPassFrames++;
}


/*!	Copies the composed damage into the screen's back buffer and lets the
	screen interface put it on the front: the row copy, or the M8 DMA_DATA
	copy when gpu_app_server is on. The cursor is drawn there, as before.
*/
void
Compositor::_Present(const BRegion& damage)
{
	if (!fScreen->LockParallelAccess())
		return;

	bigtime_t started = system_time();
	RenderingBuffer* back = fScreen->BackBuffer();
	if (fFrontByVulkan && back != NULL) {
		// Decision 4: the back buffer and the front are both this frame
		// already. Invalidate only draws the cursor where the copy went.
		GPUCopy::SetFrontCurrent(true);
		fScreen->InvalidateRegion(damage);
		GPUCopy::SetFrontCurrent(false);
	} else if (fVulkan->scanActive && back != NULL) {
		// The compose wrote the back buffer itself: no CPU copy.
		fScreen->InvalidateRegion(damage);
	} else if (back != NULL && back->Width() == fFrameWidth
		&& back->Height() == fFrameHeight) {
		const uint8* frame = (const uint8*)fVulkan->frameBits;
		uint32 frameRow = fFrameWidth * 4;
		uint8* bits = (uint8*)back->Bits();
		uint32 backRow = back->BytesPerRow();
		for (int32 i = 0; i < damage.CountRects(); i++) {
			clipping_rect r = damage.RectAtInt(i);
			uint32 bytes = (r.right - r.left + 1) * 4;
			if (frameRow == backRow && r.left == 0 && bytes == frameRow) {
				r5_span_copy(bits + (size_t)r.top * backRow,
					frame + (size_t)r.top * frameRow,
					(size_t)(r.bottom - r.top + 1) * frameRow);
				continue;
			}
			for (int32 y = r.top; y <= r.bottom; y++) {
				r5_span_copy(bits + y * backRow + r.left * 4,
					frame + y * frameRow + r.left * 4, bytes);
			}
		}
		fScreen->InvalidateRegion(damage);
	}
	bigtime_t took = system_time() - started;
	if (fPresentCount < (int32)(sizeof(fPresentSamples)
			/ sizeof(fPresentSamples[0])))
		fPresentSamples[fPresentCount++] = took;
	fScreen->UnlockParallelAccess();
}


/*!	gpu_debug: the same frame on the CPU, from the same window buffers,
	compared with what the GPU wrote. Colour channels only.
*/
bool
Compositor::_Compare(const BRegion& damage, const LayerList& layers,
	uint32 background, const BRegion& shared, const CompareCopies& copies)
{
	if (fScratch == NULL)
		return false;
	uint32 stride = fFrameWidth;
	// Decision 4: the GPU wrote into the back buffer, with its own pitch.
	const uint32* frame = fVulkan->frameBits;
	uint32 frameStride = fFrameWidth;
	RenderingBuffer* back = fScreen->BackBuffer();
	if (fVulkan->scanActive && back != NULL) {
		frame = (const uint32*)back->Bits();
		frameStride = back->BytesPerRow() / 4;
	}
	for (int32 i = 0; i < damage.CountRects(); i++) {
		clipping_rect r = damage.RectAtInt(i);
		for (int32 y = r.top; y <= r.bottom; y++) {
			for (int32 x = r.left; x <= r.right; x++)
				fScratch[y * stride + x] = background;
		}
	}
	for (int32 l = 0; l < layers.CountItems(); l++) {
		Layer* layer = layers.ItemAt(l);
		if (!layer->HasPixels())
			continue;
		BRegion part(damage);
		part.IntersectWith(&layer->shape);
		const uint32* source = (const uint32*)layer->buffer->Bits();
		uint32 sourceStride = layer->buffer->Width();
		if (layer->image.IsSet()) {
			// M13 step 2: the copy of its image made in this frame
			source = NULL;
			for (size_t c = 0; c < copies.size(); c++) {
				if (copies[c].layer == layer)
					source = (const uint32*)copies[c].bits;
			}
			if (source == NULL)
				return false;
			sourceStride = layer->image->Width();
			BRegion pixels(layer->PixelRect());
			part.IntersectWith(&pixels);
		}
		int32 sourceLeft = layer->SourceLeft();
		int32 sourceTop = layer->SourceTop();
		for (int32 i = 0; i < part.CountRects(); i++) {
			clipping_rect r = part.RectAtInt(i);
			for (int32 y = r.top; y <= r.bottom; y++) {
				memcpy(fScratch + y * stride + r.left,
					source + (y - sourceTop) * sourceStride
						+ (r.left - sourceLeft),
					(r.right - r.left + 1) * 4);
			}
		}
	}
	BRegion checked(damage);
	checked.Exclude(&shared);
	// The corners of a round layer are blended with what lies below (mode
	// 6, glass mode 3); the copy above has the raw pixels. Left out
	// (external review, 23 Nov 2026: the MISMATCH beside the Deskbar).
	for (int32 l = 0; l < layers.CountItems(); l++) {
		Layer* layer = layers.ItemAt(l);
		if (layer->round.IsRound())
			checked.Exclude(&layer->round.area);
	}
	for (int32 i = 0; i < checked.CountRects(); i++) {
		clipping_rect r = checked.RectAtInt(i);
		for (int32 y = r.top; y <= r.bottom; y++) {
			for (int32 x = r.left; x <= r.right; x++) {
				uint32 at = y * stride + x;
				uint32 framed = frame[y * frameStride + x];
				if (((fScratch[at] ^ framed) & 0x00ffffff) != 0) {
					log_line("compose compare MISMATCH at %" B_PRId32 ",%"
						B_PRId32, x, y);
					return false;
				}
			}
		}
	}
	log_line("compose compare ok");
	return true;
}


/*!	Decision 14: after the GPU was reset and passed its self-test, make the
	device once more on RADV. Every window buffer is new, so every window
	draws once. Returns false when the GPU does not come back.
*/
bool
Compositor::_RestartAfterReset()
{
	if (fSharedDevice) {
		BAutolock _(sSharedLock);
		if (sShared.compositors.CountItems() > 1)
			return false;
	}
	fRestarted = true;
	bigtime_t until = system_time() + kFenceLimit;
	const char* reason = NULL;
	while (!gpu_available(NULL, &reason)) {
		if (system_time() >= until) {
			log_line("the gpu did not come back: %s", reason);
			return false;
		}
		snooze(500000);
	}

	if (!fDesktop->LockAllWindows())
		return false;

	// Every engine points at memory of the lost device. Park each engine
	// on the screen first; Painter keeps that attachment until the window
	// gets a new buffer, so a hidden window never writes freed memory.
	fEntryLock.Lock();
	for (int32 i = 0; i < fEntries.CountItems(); i++) {
		Entry* entry = fEntries.ItemAt(i);
		if (entry->window != NULL
			&& entry->window->GetDrawingEngine() != NULL)
			entry->window->GetDrawingEngine()->SetHWInterface(fScreen);
		entry->iface->SetBuffer(NULL, 0, 0, r5_scale_map());
	}
	fEntryLock.Unlock();
	{
		BAutolock _(fLayerLock);
		fLayers->MakeEmpty();
	}

	_DropEffects();
	{
		// #5907: what else the lost device reported meanwhile. The own
		// device has no generation of the ladder.
		BAutolock _(fFailureLock);
		fFailure = NULL;
	}
	const char* initReason = NULL;
	RenderingBuffer* back = fScreen->BackBuffer();
	bool ok = back != NULL && _InitVulkan(true, &initReason) == B_OK
		&& _EnsureFrame(back->Width(), back->Height());
	if (ok) {
		// all buffers are new now: every window draws once
		ClippingChanged();
		fEntryLock.Lock();
		// M11 third review: a pause that began during the restart keeps
		// the windows on the screen (as AddWindow does); the resume binds
		// them to their buffers.
		for (int32 i = 0; i < fEntries.CountItems(); i++) {
			Entry* entry = fEntries.ItemAt(i);
			if (entry->window != NULL
				&& entry->window->GetDrawingEngine() != NULL)
				entry->window->GetDrawingEngine()->SetHWInterface(
					fPaused ? (HWInterface*)fScreen : entry->iface);
		}
		fEntryLock.Unlock();
		// Display scaling: a scale that fell to 100 % while Skia was away
		// comes back, and one that has no Skia now goes.
		if (WantedScale() != fScale)
			fDesktop->CompositorTurnedOff();
		log_line("gpu compositor restarted after reset");
	}
	fDesktop->UnlockAllWindows();
	return ok;
}


/*!	7 Dec 2026 (audit 3.1, 3.7, A3-3): the next rung of the reset ladder
	for the shared device, then this compositor onto it. Compose thread.
	The first compositor that gets here after a failure makes the new
	device; the others only move onto it. False: the ladder is at its end
	(or this compositor could not move), and the caller goes to Painter.
	#5907: failedGeneration is the device that failed, -1 for the notice
	that another compositor made the next one. Only a failure of the device
	that is current makes a new one.
*/
bool
Compositor::_ClimbLadder(int32 failedGeneration, bool* _ownFailure)
{
	{
		BAutolock rebuild(sRebuildLock);
		sSharedLock.Lock();
		int32 current = sShared.generation;
		sSharedLock.Unlock();
		if (failedGeneration != current) {
			// this compositor followed already, with a failure of its own
			if (current == fSharedGeneration)
				return true;
		} else {
			const char* reason = NULL;
			if (!_RebuildShared(fDesktop, fScreen, this, &reason)) {
				log_line("gpu draw restart failed: %s", reason != NULL
					? reason : "?");
				return false;
			}
		}
	}
	return _MoveToShared(_ownFailure);
}


/*!	Under sRebuildLock, without sSharedLock. The shared Skia is abandoned
	and its draw thread ends; the device and Skia are left in place (a
	lost device's are not freed, stick 61). Then the next rung: the one
	restart on the same kind of device (RADV once more after the reset,
	when the GPU comes back), else Skia CPU on Lavapipe. caller (may be
	NULL) moves itself; every other compositor is told to move.
*/
/*static*/ bool
Compositor::_RebuildShared(Desktop* desktop, HWInterface* screen,
	Compositor* caller, const char** _reason)
{
	thread_id drawThread;
	bool radv;
	{
		BAutolock _(sSharedLock);
		if (sShared.failed || sShared.cpuOnly) {
			*_reason = "skia cpu failed too";
			return false;
		}
		if (sShared.skia != NULL && !sShared.skia->Abandoned())
			sShared.skia->Abandon();
		sShared.drawQuit = true;
		if (sShared.drawSem >= 0)
			release_sem_etc(sShared.drawSem, 1, B_DO_NOT_RESCHEDULE);
		drawThread = sShared.drawThread;
		radv = !sShared.restarted && !sShared.onLavapipe;
		if (sShared.restarted)
			sShared.cpuOnly = true;
		sShared.restarted = true;
	}
	// the draw thread ends after its run; a run waits at most kFenceLimit
	if (drawThread >= 0) {
		status_t result;
		wait_for_thread(drawThread, &result);
	}
	// RADV once more only after the GPU was reset and passed its test
	if (radv) {
		bigtime_t until = system_time() + kFenceLimit;
		const char* reason = NULL;
		while (!gpu_available(NULL, &reason)) {
			if (system_time() >= until) {
				log_line("the gpu did not come back: %s", reason);
				radv = false;
				break;
			}
			snooze(500000);
		}
	}

	BAutolock _(sSharedLock);
	if (sShared.drawSem >= 0)
		delete_sem(sShared.drawSem);
	sShared.drawSem = -1;
	sShared.drawThread = -1;
	sShared.drawQuit = false;
	if (!radv && !sShared.cpuOnly) {
		// the restart could not use RADV: that is Skia CPU already
		sShared.cpuOnly = true;
	}
	// the old device and Skia stay where they are
	sShared.device = NULL;
	sShared.skia = NULL;
	sShared.onLavapipe = false;
	sShared.generation++;
	log_line("gpu draw restart %" B_PRId32 ": %s", sShared.generation,
		sShared.cpuOnly ? "skia cpu" : "same device");
	if (!_BootSharedDevice(desktop, screen, radv) || sShared.skia == NULL) {
		*_reason = "no new device";
		sShared.failed = true;
		// review of #4939, finding 5: the others still point at the left
		// device, whose draw thread has ended; they go to Painter too
		// (their _ClimbLadder() finds sShared.failed)
		for (int32 i = 0; i < sShared.compositors.CountItems(); i++) {
			Compositor* other = sShared.compositors.ItemAt(i);
			if (other != caller)
				other->_NotifySharedDrawFailure("shared device lost",
					sShared.generation);
		}
		return false;
	}
	for (int32 i = 0; i < sShared.compositors.CountItems(); i++) {
		Compositor* other = sShared.compositors.ItemAt(i);
		if (other != caller)
			other->_NotifyDeviceMoved();
	}
	return true;
}


/*!	This compositor and its windows onto the shared device of the current
	generation, as _RestartAfterReset() does for its own device: the
	engines are parked on the screen, this compositor's objects on the old
	device are left with it, its objects are made on the new one, and
	every window engine is moved (raster on Skia CPU), so every window
	draws once. Compose thread.
*/
bool
Compositor::_MoveToShared(bool* _ownFailure)
{
	CompositorVulkan* device;
	SkiaGpu* skia;
	bool lavapipe;
	uint64 budget;
	int32 generation;
	{
		BAutolock _(sSharedLock);
		if (sShared.failed || sShared.device == NULL || sShared.skia == NULL)
			return false;
		device = sShared.device;
		skia = sShared.skia;
		lavapipe = sShared.onLavapipe;
		budget = sShared.budget;
		generation = sShared.generation;
	}

	if (fSkia != NULL)
		fSkia->SetComposeBlocked(true);
	bool locked = fDesktop->LockAllWindows();
	if (fSkia != NULL)
		fSkia->SetComposeBlocked(false);
	if (!locked)
		return false;

	fEntryLock.Lock();
	for (int32 i = 0; i < fEntries.CountItems(); i++) {
		Entry* entry = fEntries.ItemAt(i);
		if (entry->window != NULL
			&& entry->window->GetDrawingEngine() != NULL)
			entry->window->GetDrawingEngine()->SetHWInterface(fScreen);
		entry->iface->SetBuffer(NULL, 0, 0, r5_scale_map());
	}
	fEntryLock.Unlock();
	_ReturnSharedImages();
	{
		BAutolock _(fLayerLock);
		fLayers->MakeEmpty();
	}
	_DropEffects();

	// _ExitVulkan() inside sees the abandoned Skia and leaves the device
	const char* initReason = NULL;
	RenderingBuffer* back = fScreen->BackBuffer();
	bool ok = _InitSharedVulkan(device, &initReason) == B_OK;
	{
		BAutolock composeSlot(fComposeSlot);
		fSlotSkia = NULL;
		fSkia = skia;
	}
	fOnLavapipe = lavapipe;
	fBudget = budget;
	{
		// #5907: from here a report of the device before is an old one
		BAutolock _(fFailureLock);
		fSharedGeneration = generation;
	}
	// Boot i7c: a screen without a back buffer at this moment is not a
	// failure; the compose loop makes the frame when the buffer is there
	// ("frame follows the screen"), as it does at the start. Only a frame
	// that cannot be made is.
	if (ok && back != NULL && !_EnsureFrame(back->Width(), back->Height())) {
		ok = false;
		initReason = "frame memory";
	}
	if (ok) {
		fEntryLock.Lock();
		for (int32 i = 0; i < fEntries.CountItems(); i++) {
			Entry* entry = fEntries.ItemAt(i);
			SkiaDrawingEngine* engine = entry->window != NULL
				? dynamic_cast<SkiaDrawingEngine*>(
					entry->window->GetDrawingEngine()) : NULL;
			if (engine != NULL)
				engine->MoveToGpu(skia);
		}
		fEntryLock.Unlock();
		// all buffers are new now: every window draws once
		ClippingChanged();
		fEntryLock.Lock();
		for (int32 i = 0; i < fEntries.CountItems(); i++) {
			Entry* entry = fEntries.ItemAt(i);
			if (entry->window != NULL
				&& entry->window->GetDrawingEngine() != NULL)
				entry->window->GetDrawingEngine()->SetHWInterface(
					fPaused ? (HWInterface*)fScreen : entry->iface);
		}
		fEntryLock.Unlock();
		// Display scaling: a scale that fell to 100 % while Skia was away
		// comes back, and one that has no Skia now goes.
		if (WantedScale() != fScale)
			fDesktop->CompositorTurnedOff();
		log_line("gpu draw restarted on %s%s", lavapipe
			? (SkiaDrawingEngine::Raster() ? "skia cpu" : "lavapipe")
			: "the same gpu", back == NULL ? " (frame at the next compose)" : "");
	} else {
		log_line("gpu draw restart of this desktop failed: %s",
			initReason != NULL ? initReason : "frame");
		// fSkia is the new device now, healthy for the others
		*_ownFailure = true;
	}
	fDesktop->UnlockAllWindows();
	if (ok) {
		// the programs that follow the effects pick them up again
		fDesktop->BroadcastToAllApps(kMsgWindowEffectsChanged);
	}
	return ok;
}


/*!	The CPU mode for the rest of the session (decision 11): every window's
	engine goes back to the screen, the desktop redraws, and the window
	buffers are freed. Never back to the GPU mode in this session.
*/
void
Compositor::_TurnOff(const char* reason, bool ownFailure)
{
	if (fSkia != NULL)
		fSkia->SetComposeBlocked(true);
	bool locked = fDesktop->LockAllWindows();
	if (fSkia != NULL)
		fSkia->SetComposeBlocked(false);
	if (!locked)
		return;

	// M11 review: under fEntryLock, so AddWindow sees the CPU mode
	fEntryLock.Lock();
	fActive = false;
	fPaused = false;
	fEntryLock.Unlock();
	// GPU performance round 1, A2: the CPU draws into the boot frame
	// buffer, so the display shows it again before any window draws
	_FlipCpuOff();
	_DropEffects();
	fEntryLock.Lock();
	for (int32 i = 0; i < fEntries.CountItems(); i++) {
		Entry* entry = fEntries.ItemAt(i);
		if (entry->window != NULL
			&& entry->window->GetDrawingEngine() != NULL)
			entry->window->GetDrawingEngine()->SetHWInterface(fScreen);
		entry->iface->SetBuffer(NULL, 0, 0, r5_scale_map());
	}
	fEntryLock.Unlock();
	{
		// M11 step 3b: the programs get a refusal at their next present
		// and make copy swapchains; the imports go with the device.
		_ReturnSharedImages();
	}
	{
		BAutolock _(fLayerLock);
		fLayers->MakeEmpty();
	}
	// M12: every engine is on the screen now (Painter). The device stays
	// allocated: destroying it waits on the hung ring, and a window that
	// closes afterwards faulted in Graphite (stick 61). Decision 8: one
	// line when the drawing failed.
	if (fSkia != NULL) {
		if (!fSharedDevice) {
			fSkia->Abandon();
			_StopDrawThread();
		} else {
			// Single-desktop fallback: leave the shared Skia context and draw
			// thread intact for other desktops; a fatal shared draw failure
			// is abandoned in _SharedDrawLoop().
			// 6 Dec 2026 (audit 3.3): a failure of the device itself (one
			// queue for every desktop) is not one desktop's: the shared
			// Skia is abandoned, as after a failed run, and every other
			// desktop goes to the CPU mode too.
			bool deviceWide = atomic_get(&fGpuBusy) != 0 || (!fDrawFailure
				&& reason != NULL && (strcmp(reason, "device lost") == 0
					|| strcmp(reason, "fence timeout") == 0
					|| strcmp(reason, "submit") == 0));
			// review of #4939, finding 4: only for the device the others
			// draw on now; a desktop whose own move failed, or that is
			// still on a device the ladder already left, leaves the
			// current one (and its draw thread) to the others
			if (deviceWide) {
				BAutolock _(sSharedLock);
				deviceWide = !ownFailure && sShared.skia == fSkia;
			}
			if (deviceWide) {
				fSkia->Abandon();
				BAutolock _(sSharedLock);
				sShared.drawQuit = true;
				if (sShared.drawSem >= 0)
					release_sem_etc(sShared.drawSem, 1, B_DO_NOT_RESCHEDULE);
				for (int32 i = 0; i < sShared.compositors.CountItems(); i++) {
					Compositor* other = sShared.compositors.ItemAt(i);
					if (other != this)
						other->_NotifySharedDrawFailure("shared device",
							sShared.generation);
				}
			}
			// audit 1.10: in the compose slot, and the slots' signals still
			// go back to the shared SkiaGpu when their fences signal
			BAutolock composeSlot(fComposeSlot);
			fSlotSkia = fSkia;
			fSkia = NULL;
		}
	}
	// review of #4939, finding 6: the windows draw with Painter on the
	// screen now; each Skia window's target lets go of its buffer, its
	// surface and its scratch, as the compositor's eviction does. A left
	// device's surfaces were let go by Abandon() (LeakGpu()) already.
	fEntryLock.Lock();
	for (int32 i = 0; i < fEntries.CountItems(); i++) {
		Entry* entry = fEntries.ItemAt(i);
		SkiaDrawingEngine* engine = entry->window != NULL
			? dynamic_cast<SkiaDrawingEngine*>(
				entry->window->GetDrawingEngine()) : NULL;
		if (engine != NULL)
			engine->ReleaseBuffer();
	}
	fEntryLock.Unlock();
	if (fDrawFailure)
		log_line("gpu draw off: %s", reason);
	else
		log_line("gpu compositor off: %s", reason);

	fDesktop->CompositorTurnedOff();
	fDesktop->UnlockAllWindows();
	// the programs that follow the effects drop them (external review,
	// 23 Nov 2026: Deskbar kept its glass look after a fall back)
	fDesktop->BroadcastToAllApps(kMsgWindowEffectsChanged);
	// The back buffer is the last frame the CPU still has. Copy it to the
	// front now, on this thread, so a striped scanout does not stay up
	// until the window threads have redrawn.
	GPUCopy::SetFrontCurrent(false);
	if (fScreen != NULL && fScreen->LockParallelAccess()) {
		if (fFrameWidth > 0 && fFrameHeight > 0) {
			BRegion whole(BRect(0, 0, (float)fFrameWidth - 1,
				(float)fFrameHeight - 1));
			fScreen->InvalidateRegion(whole);
		}
		fScreen->UnlockParallelAccess();
	}
	// The device goes when the compose thread ends, after its last
	// references to the window buffers are gone. Abandon() leaves it.
}



/*!	M11 stick: the zero-copy test switch, read again at most every report
	interval, so the stick can change it without a restart. Only new
	swapchains follow it. Review after M11: also without gpu_debug.
	Compose thread only.
*/
void
Compositor::_ReadZeroCopySwitch()
{
	if (!fDebug)
		return;
	static bigtime_t sLastRead = 0;
	bigtime_t now = system_time();
	if (now - sLastRead < kReportInterval)
		return;
	sLastRead = now;
	settings options;
	load_settings(options);
	int32 off = options.noZeroCopy ? 1 : 0;
	if (atomic_get_and_set(&fZeroCopyOff, off) != off)
		log_line("zero-copy setting %s", off != 0 ? "off" : "on");
}


void
Compositor::_Report()
{
	bigtime_t now = system_time();
	if (now - fReportStart < kReportInterval)
		return;

	bigtime_t cpu = thread_cpu_time();
	bigtime_t median = 0;
	if (fSampleCount > 0) {
		// insertion sort: at most 128 samples
		for (int32 i = 1; i < fSampleCount; i++) {
			bigtime_t value = fSamples[i];
			int32 j = i - 1;
			while (j >= 0 && fSamples[j] > value) {
				fSamples[j + 1] = fSamples[j];
				j--;
			}
			fSamples[j + 1] = value;
		}
		median = fSamples[fSampleCount / 2];
	}
	log_line("compose median %" B_PRId64 " us cpu %" B_PRId64
		" ms per 10 s", median, (cpu - fCpuAtReport) / 1000);
	// M13 step 2: where the compose's GPU time goes, per frame
	if (fPassFrames > 0) {
		log_line("compose passes us per frame copy %" B_PRId64 " blur %"
			B_PRId64 " shadow %" B_PRId64 " glass %" B_PRId64 " animation %"
			B_PRId64 " frames %" B_PRId32,
			fPassTime[kPassCopy] / fPassFrames,
			fPassTime[kPassBlur] / fPassFrames,
			fPassTime[kPassShadow] / fPassFrames,
			fPassTime[kPassGlass] / fPassFrames,
			fPassTime[kPassAnimation] / fPassFrames, fPassFrames);
	}
	memset(fPassTime, 0, sizeof(fPassTime));
	fPassFrames = 0;
	if (sComposeFrames > 0) {
		log_line("compose work per frame dispatches %" B_PRId64 " regions %"
			B_PRId64 " pixels %" B_PRId64 " frames %" B_PRId64,
			sComposeDispatches / sComposeFrames,
			sComposeRegions / sComposeFrames, sComposeCopied / sComposeFrames,
			sComposeFrames);
		// GPU perf round 1 (A6, A10)
		log_line("compose scanout regions %" B_PRId64 " rects %" B_PRId64
			" layer barriers %" B_PRId64 " skipped %" B_PRId64
			" per frame (rect %d lean %d) in layer %" B_PRId64,
			sScanRegions / sComposeFrames, sScanRects / sComposeFrames,
			sLayerBarriers / sComposeFrames,
			sLayerBarriersSkipped / sComposeFrames, fRectCompose ? 1 : 0,
			fLeanBarriers ? 1 : 0, sInLayerBarriers / sComposeFrames);
		log_line("compose async frames %" B_PRId64 " animating %" B_PRId64
			" of %" B_PRId64, sAsyncFrames, sAsyncAnimationFrames,
			sComposeFrames);
	}
	sAsyncFrames = 0;
	sAsyncAnimationFrames = 0;
	sScanRegions = 0;
	sScanRects = 0;
	sLayerBarriers = 0;
	sLayerBarriersSkipped = 0;
	sInLayerBarriers = 0;
	sComposeDispatches = 0;
	sComposeRegions = 0;
	sComposeCopied = 0;
	sComposeFrames = 0;
	// M11 stick: the whole app_server, for the FPS compare of zero-copy
	// and the copy path. A standard account cannot read another uid's
	// team usage, so app_server logs it itself.
	bigtime_t teamCpu = team_cpu_time();
	// M12, decision 9: the median of the drawing sessions (first command
	// until the pixels are in the window buffer) and app_server's CPU time
	if (fSkia != NULL && !fSkia->IsShutDown()) {
		bigtime_t drawMedian = 0;
		int32 drawCount = 0;
		fSkia->TakeDrawMedian(&drawMedian, &drawCount);
		log_line("draw median %" B_PRId64 " us cpu %" B_PRId64
			" ms per 10 s", drawMedian, (teamCpu - fTeamCpuAtReport) / 1000);
		// M12 step 5c: the profile of these 10 s
		int64 p[SkiaGpu::kProfileCount];
		fSkia->TakeProfile(p);
		int64 runs = p[SkiaGpu::kCountRuns] > 0 ? p[SkiaGpu::kCountRuns] : 1;
		log_line("draw profile runs %" B_PRId64 " per run us snap %" B_PRId64
			" insert %" B_PRId64 " submit %" B_PRId64 " deliver %" B_PRId64,
			p[SkiaGpu::kCountRuns], p[SkiaGpu::kTimeSnap] / runs,
			p[SkiaGpu::kTimeInsert] / runs, p[SkiaGpu::kTimeSubmit] / runs,
			p[SkiaGpu::kTimeDeliver] / runs);
		log_line("draw profile composite %" B_PRId64 " coverage %" B_PRId64
			" direct %" B_PRId64 " upload %" B_PRId64,
			p[SkiaGpu::kCountComposite], p[SkiaGpu::kCountCoverage],
			p[SkiaGpu::kCountDirect], p[SkiaGpu::kCountUpload]);
		// GPU perf round 1: A5 snapshots, A9 overlapped runs, A14 the
		// offscreen uploads after a read point (done and left out)
		log_line("draw snapshots glass %" B_PRId64 " opaque %" B_PRId64
			" runs overlapped %" B_PRId64 " offscreen uploads %" B_PRId64
			" skipped %" B_PRId64, p[SkiaGpu::kCountSnapshotGlass],
			p[SkiaGpu::kCountSnapshotOpaque], p[SkiaGpu::kCountRunsOverlapped],
			p[SkiaGpu::kCountOffscreenUploads],
			p[SkiaGpu::kCountOffscreenUploadsSkipped]);
		log_line("draw profile snap_parts targets %" B_PRId64
			" pipelines %" B_PRId64 " (%" B_PRId64 " us cpu)"
			" compute %" B_PRId64 " (%" B_PRId64 " us)"
			" shaders %" B_PRId64 " (%" B_PRId64 " us)"
			" alloc %" B_PRId64 " (%" B_PRId64 " us)",
			p[SkiaGpu::kCountTargets],
			p[SkiaGpu::kCountPipelines], p[SkiaGpu::kTimePipelines],
			p[SkiaGpu::kCountComputePipelines],
			p[SkiaGpu::kTimeComputePipelines],
			p[SkiaGpu::kCountShaders], p[SkiaGpu::kTimeShaders],
			p[SkiaGpu::kCountAllocMem], p[SkiaGpu::kTimeAllocMem]);
		log_line("draw profile ops text %" B_PRId64 " (%" B_PRId64 " us)"
			" path %" B_PRId64 " (%" B_PRId64 " us)"
			" bitmap %" B_PRId64 " (%" B_PRId64 " us)"
			" upload %" B_PRId64 " (%" B_PRId64 " us)",
			p[SkiaGpu::kCountText], p[SkiaGpu::kTimeText],
			p[SkiaGpu::kCountPath], p[SkiaGpu::kTimePath],
			p[SkiaGpu::kCountBitmap], p[SkiaGpu::kTimeBitmap],
			p[SkiaGpu::kCountUpload], p[SkiaGpu::kTimeUpload]);
		log_line("draw profile deliver_parts fence_wait %" B_PRId64
			" us async_check %" B_PRId64 " us",
			p[SkiaGpu::kTimeFenceWait] / runs,
			p[SkiaGpu::kTimeAsyncCheck] / runs);
		// 6 Dec 2026 (audit A4-5): what the throttle counted per run, and
		// how often drawing threads waited (inside a message: the memory
		// guard of one long message such as a picture)
		log_line("draw profile throttle pending %" B_PRId64 " KB %" B_PRId64
			" kpixels per run, waits %" B_PRId64 " (inside %" B_PRId64 ")"
			" %" B_PRId64 " ms",
			p[SkiaGpu::kCountPendingBytes] / runs / 1024,
			p[SkiaGpu::kCountPendingPixels] / runs / 1000,
			p[SkiaGpu::kCountThrottleWait],
			p[SkiaGpu::kCountThrottleWaitInside],
			p[SkiaGpu::kTimeThrottleWait] / 1000);
		// 6 Dec 2026 (audit A4-9): where the memory of the drawing is, per
		// run: the windows' recorders and scratch images that had work,
		// and the context
		log_line("draw profile memory per run windows %" B_PRId64
			" MB scratch %" B_PRId64 " MB context %" B_PRId64 " MB",
			p[SkiaGpu::kCountRecorderBytes] / runs >> 20,
			p[SkiaGpu::kCountScratchBytes] / runs >> 20,
			p[SkiaGpu::kCountContextBytes] / runs >> 20);
		// GPU perf round 1, A11: window images per 10 s; with
		// gpu_draw_spare_image a resize from the left takes the spare
		log_line("draw images new %" B_PRId64 " in place %" B_PRId64
			" spare %" B_PRId64, p[SkiaGpu::kCountImagesNew],
			p[SkiaGpu::kCountImagesInPlace], p[SkiaGpu::kCountImagesSpare]);
	} else {
		bigtime_t drawMedian = 0;
		int32 drawCount = 0;
		SkiaDrawingEngine::TakeCpuMedian(&drawMedian, &drawCount);
		log_line("draw cpu median %" B_PRId64 " us cpu %" B_PRId64
			" ms per 10 s", drawMedian, (teamCpu - fTeamCpuAtReport) / 1000);
	}
	log_line("team cpu %" B_PRId64 " ms per 10 s",
		(teamCpu - fTeamCpuAtReport) / 1000);
	fTeamCpuAtReport = teamCpu;
	_ReadZeroCopySwitch();
	// M11 step 4: what the median above was measured with
	uint32 effects = fEffects;
	log_line("compose effects shadow %s frosted %s strength %s",
		(effects & kWindowEffectShadow) != 0 ? "on" : "off",
		(effects & kWindowEffectFrostedGlass) != 0 ? "on" : "off",
		window_effect_level_for(fStrength).name);
	// Decision 4: the time after the fence, per way, for the stick report
	// (vulkan: the cursor only; cpu: the copy into the back buffer plus
	// CopyBackToFront, the M8 DMA_DATA copy when gpu_app_server is on).
	if (fPresentCount > 0) {
		for (int32 i = 1; i < fPresentCount; i++) {
			bigtime_t value = fPresentSamples[i];
			int32 j = i - 1;
			while (j >= 0 && fPresentSamples[j] > value) {
				fPresentSamples[j + 1] = fPresentSamples[j];
				j--;
			}
			fPresentSamples[j + 1] = value;
		}
		log_line("present median %" B_PRId64 " us (%s)",
			fPresentSamples[fPresentCount / 2],
			fVulkan != NULL && fVulkan->scanActive ? "vulkan" : "cpu");
		fPresentCount = 0;
	}
	// M13 step 0: only when something moved in these 10 s
	if (fFrameCount > 0) {
		sort_samples(fFrameSamples, fFrameCount);
		log_line("frame interval median %" B_PRId64 " us p95 %" B_PRId64
			" us frames %" B_PRId32, fFrameSamples[fFrameCount / 2],
			fFrameSamples[fFrameCount * 95 / 100], fFrameCount);
		fFrameCount = 0;
	}
	if (fInputCount > 0) {
		sort_samples(fInputSamples, fInputCount);
		log_line("input latency median %" B_PRId64 " us p95 %" B_PRId64
			" us moves %" B_PRId32, fInputSamples[fInputCount / 2],
			fInputSamples[fInputCount * 95 / 100], fInputCount);
		fInputCount = 0;
	}
	log_line("window memory %" B_PRIu64 " MB, of which back buffers %"
		B_PRIu64 " MB", fWindowBytes / (1024 * 1024),
		(uint64)atomic_get64((int64*)&fBackBytes) / (1024 * 1024));
	_ReportShare(now);

	fSampleCount = 0;
	fCpuAtReport = cpu;
	fReportStart = now;
}
