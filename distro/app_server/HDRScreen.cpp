/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A screen in HDR (docs/design/HDR.md). See the header.
 */


#include "HDRScreen.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

#include "CompositorPrivate.h"
#include "CompositorScanout.h"
#include "DelayedMessage.h"
#include "GPUNode.h"
#include "R5OutputHWInterface.h"
#include "R5ServerProtocol.h"
#include "compositor_shaders.h"


// More than this many rectangles are converted as the one around them.
static const int32 kMostRects = 64;
static const bigtime_t kFlipLimit = 1000000;
static const uint64 kConvertLimitNs = 5000000000ULL;
// After this time a start counts as one that works.
static const bigtime_t kStartWorks = 30000000;
// HDR that ended by itself this often stays off until somebody switches it on.
static const int32 kMostFailures = 2;
// Nor does it go on for ever when it works for a while each time.
static const int32 kMostFalls = 4;
static const bigtime_t kFallsTime = 3600 * 1000000LL;
// To get the ordinary picture back.
static const int32 kBackTries = 3;
static const bigtime_t kBackPause = 100000;

// hdr.comp
struct hdr_rect {
	uint32	x;
	uint32	y;
	uint32	width;
	uint32	height;
	uint32	sourceStride;
	uint32	targetStride;
	float	white;
};


// The card as this screen uses it: a Vulkan device of its own, so a slow frame of the
// compositor and a conversion do not wait for each other's locks.
struct HDRScreen::Card {
	CompositorVulkan	vk;
	VkBuffer			source;
	VkDeviceMemory		sourceMemory;
	GPUCopy::Scanout	pictures[2];
	VkBuffer			buffers[2];
	VkDeviceMemory		memory[2];
	bool				stuck;		// it may still use all of this

						Card();
						~Card();
	const char*			Init();
};


// What is known of the screens by their monitor, also of those that are ordinary.
struct hdr_choice {
	char	key[64];
	int8	asked;		// -1: nobody asked
	int32	failures;	// in a row
	int32	falls;		// all of them, since firstFall
	bigtime_t firstFall;
	bool	worked;		// for 30 seconds, since app_server started
};


int32 HDRScreen::sCount = 0;

// The list, and what belongs to it in every HDRScreen. Whoever holds it takes no other
// lock.
static pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
static HDRScreen* sScreens[HWInterface::kR5MaxOutputs + 1];
static hdr_choice sChoices[16];
// HDR by itself was refused for this start; the switch still works.
static bool sRefused;


//	#pragma mark - the switch


/*!	A file that is there while HDR that nobody asked for has not worked for 30 seconds
	yet. A computer or an app_server that did not get that far finds it at its next
	start, and then HDR stays off until somebody turns it on in Settings and it works
	that long. Turned off in order, HDR takes the file away and may write it again.
*/
static pthread_mutex_t sMarkLock = PTHREAD_MUTEX_INITIALIZER;
static int32 sMarks;			// the screens that the file is there for
static bool sMarkOld;			// the file is of a start before this one
static bool sMarkLooked;


static bool
mark_path(char* path, size_t size)
{
	return find_directory(B_SYSTEM_VAR_DIRECTORY, -1, true, path, size) == B_OK
		&& strlcat(path, "/app_server-hdr-start", size) < size;
}


//!	sMarkLock is held.
static void
mark_look(const char* path)
{
	if (sMarkLooked)
		return;
	sMarkLooked = true;
	sMarkOld = access(path, F_OK) == 0;
	if (sMarkOld) {
		log_line("hdr: off until somebody turns it on, the last start with it did not"
			" get far");
	}
}


//!	Whether HDR may start on one more screen without a person who asked for it.
static bool
mark_add()
{
	char path[B_PATH_NAME_LENGTH];
	if (!mark_path(path, sizeof(path)))
		return false;
	pthread_mutex_lock(&sMarkLock);
	mark_look(path);
	bool allowed = !sMarkOld;
	if (allowed && sMarks == 0) {
		int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
		if (fd < 0) {
			log_line("hdr: off, no file for the start: %s", strerror(errno));
			allowed = false;
		} else {
			fsync(fd);
			close(fd);
		}
	}
	if (allowed)
		sMarks++;
	pthread_mutex_unlock(&sMarkLock);
	return allowed;
}


//!	One screen less; the last one takes the file away.
static void
mark_remove()
{
	char path[B_PATH_NAME_LENGTH];
	pthread_mutex_lock(&sMarkLock);
	if (--sMarks == 0 && mark_path(path, sizeof(path)))
		unlink(path);
	pthread_mutex_unlock(&sMarkLock);
}


//!	HDR that a person asked for works: a start before this one does not count any more.
static void
mark_forgive()
{
	char path[B_PATH_NAME_LENGTH];
	if (!mark_path(path, sizeof(path)))
		return;
	pthread_mutex_lock(&sMarkLock);
	mark_look(path);
	if (sMarkOld) {
		sMarkOld = false;
		unlink(path);
	}
	pthread_mutex_unlock(&sMarkLock);
}


//!	The choice for the monitor of this screen; the list is locked.
static hdr_choice*
find_choice(const char* key)
{
	const size_t count = sizeof(sChoices) / sizeof(sChoices[0]);
	for (size_t i = 0; i < count; i++) {
		hdr_choice& choice = sChoices[i];
		if (choice.key[0] != '\0' && strcmp(choice.key, key) != 0
			&& i < count - 1)
			continue;
		if (strcmp(choice.key, key) != 0) {
			strlcpy(choice.key, key, sizeof(choice.key));
			choice.asked = -1;
			choice.failures = 0;
			choice.falls = 0;
			choice.worked = false;
		}
		return sChoices + i;
	}
	return NULL;
}


/*!	What the screen says of its light, with numbers that cannot be right put right
	(docs/design/HDR.md, 4).
*/
static status_t
get_light(const HWInterface* screen, r5_display_hdr_info& light)
{
	memset(&light, 0, sizeof(light));
	status_t status = screen->R5GetHDR(&light);
	if (!(light.brightest >= HDRScreen::kDefaultWhite && light.brightest <= 10000))
		light.brightest = 1000;
	if (!(light.brightestFull >= HDRScreen::kDefaultWhite))
		light.brightestFull = HDRScreen::kDefaultWhite;
	light.brightestFull = min_c(light.brightestFull, light.brightest);
	return status;
}


/*static*/ bool
HDRScreen::CanSwitch(const HWInterface* screen, r5_display_hdr_info* _light)
{
	r5_display_hdr_info light;
	const bool can = get_light(screen, light) == B_OK && light.supported
		&& light.canShow && !GPUNode::NamedFalse("gpu_hdr_desktop")
		&& !compositor_safe_mode();
	if (_light != NULL)
		*_light = light;
	return can;
}


/*static*/ void
HDRScreen::GetLight(const HWInterface* screen, r5_display_hdr_info& light)
{
	get_light(screen, light);
}


/*static*/ bool
HDRScreen::Wanted(const HWInterface* screen)
{
	if (!CanSwitch(screen))
		return false;
	char key[64];
	screen->R5MonitorKey(key, sizeof(key));
	if (key[0] == '\0')
		return false;
	pthread_mutex_lock(&sLock);
	const hdr_choice choice = *find_choice(key);
	const bool refused = sRefused;
	pthread_mutex_unlock(&sLock);
	if (choice.asked == 0 || choice.failures >= kMostFailures
		|| choice.falls >= kMostFalls)
		return false;
	return choice.asked == 1 || (!refused && r5_screen_hdr_stored(key));
}


/*static*/ void
HDRScreen::Ask(const HWInterface* screen, bool on)
{
	char key[64];
	screen->R5MonitorKey(key, sizeof(key));
	pthread_mutex_lock(&sLock);
	hdr_choice* choice = find_choice(key);
	choice->asked = on ? 1 : 0;
	choice->failures = 0;
	choice->falls = 0;
	pthread_mutex_unlock(&sLock);
}


/*!	HDR did not start, or ended by itself; the list is locked. One that worked for long
	and then ended with a sleep may try again, but not all day: a screen that is black
	for a moment every half a minute is of no use.
*/
static void
count_failure(hdr_choice& choice, bool worked)
{
	if (worked)
		choice.failures = 0;
	choice.failures++;
	const bigtime_t now = system_time();
	if (choice.falls == 0 || now - choice.firstFall > kFallsTime) {
		choice.falls = 0;
		choice.firstFall = now;
	}
	choice.falls++;
	if (choice.falls == kMostFalls)
		log_line("hdr: off until somebody turns it on, it ended too often");
}


//	#pragma mark - the card


HDRScreen::Card::Card()
	:
	source(VK_NULL_HANDLE),
	sourceMemory(VK_NULL_HANDLE),
	stuck(false)
{
	memset(&vk, 0, sizeof(vk));
	for (int32 i = 0; i < 2; i++) {
		memset(&pictures[i], 0, sizeof(pictures[i]));
		pictures[i].area = -1;
		buffers[i] = VK_NULL_HANDLE;
		memory[i] = VK_NULL_HANDLE;
	}
}


HDRScreen::Card::~Card()
{
	// The display and the GPU have the memory of the pictures as long as they use it.
	for (int32 i = 0; i < 2; i++)
		GPUCopy::FreeScanout(&pictures[i]);
	if (stuck) {
		// the objects stay, as the compositor leaves those of a lost device
		return;
	}
	if (vk.device != VK_NULL_HANDLE && vk.vkDestroyDevice != NULL) {
		for (int32 i = 0; i < 3; i++) {
			VkBuffer buffer = i == 2 ? source : buffers[i];
			VkDeviceMemory bytes = i == 2 ? sourceMemory : memory[i];
			if (buffer != VK_NULL_HANDLE)
				vk.vkDestroyBuffer(vk.device, buffer, NULL);
			if (bytes != VK_NULL_HANDLE)
				vk.vkFreeMemory(vk.device, bytes, NULL);
		}
		if (vk.fence != VK_NULL_HANDLE)
			vk.vkDestroyFence(vk.device, vk.fence, NULL);
		if (vk.commandPool != VK_NULL_HANDLE)
			vk.vkDestroyCommandPool(vk.device, vk.commandPool, NULL);
		if (vk.pipeline != VK_NULL_HANDLE)
			vk.vkDestroyPipeline(vk.device, vk.pipeline, NULL);
		if (vk.pipelineLayout != VK_NULL_HANDLE)
			vk.vkDestroyPipelineLayout(vk.device, vk.pipelineLayout, NULL);
		if (vk.setLayout != VK_NULL_HANDLE)
			vk.vkDestroyDescriptorSetLayout(vk.device, vk.setLayout, NULL);
		vk.vkDestroyDevice(vk.device, NULL);
	}
	if (vk.instance != VK_NULL_HANDLE && vk.vkDestroyInstance != NULL)
		vk.vkDestroyInstance(vk.instance, NULL);
	if (vk.drm != NULL)
		dlclose(vk.drm);
	if (vk.library != NULL)
		dlclose(vk.library);
}


//!	NULL, or what is missing. Never a device that is a processor.
const char*
HDRScreen::Card::Init()
{
	vk.library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
	if (vk.library == NULL)
		return "no vulkan loader";
	vk.vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)dlsym(vk.library,
		"vkGetInstanceProcAddr");
	if (vk.vkGetInstanceProcAddr == NULL)
		return "no vulkan loader";
	vk.vkCreateInstance = (PFN_vkCreateInstance)vk.vkGetInstanceProcAddr(NULL,
		"vkCreateInstance");
	VkApplicationInfo app = {};
	app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	app.pApplicationName = "app_server hdr";
	app.apiVersion = VK_API_VERSION_1_1;
	VkInstanceCreateInfo instanceInfo = {};
	instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instanceInfo.pApplicationInfo = &app;
	if (vk.vkCreateInstance == NULL
		|| vk.vkCreateInstance(&instanceInfo, NULL, &vk.instance) != VK_SUCCESS)
		return "no vulkan instance";
#define HDR_LOAD_INSTANCE(name) \
	vk.name = (PFN_##name)vk.vkGetInstanceProcAddr(vk.instance, #name); \
	if (vk.name == NULL) \
		return "vulkan " #name;
	VK_INSTANCE_FUNCTIONS(HDR_LOAD_INSTANCE)
#undef HDR_LOAD_INSTANCE

	uint32 count = 8;
	VkPhysicalDevice devices[8];
	if (vk.vkEnumeratePhysicalDevices(vk.instance, &count, devices) < VK_SUCCESS)
		return "no vulkan device";
	for (uint32 i = 0; i < count && vk.physical == VK_NULL_HANDLE; i++) {
		VkPhysicalDeviceProperties properties;
		vk.vkGetPhysicalDeviceProperties(devices[i], &properties);
		if (properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU)
			vk.physical = devices[i];
	}
	if (vk.physical == VK_NULL_HANDLE)
		return "no card";

	uint32 familyCount = 8;
	VkQueueFamilyProperties families[8];
	vk.vkGetPhysicalDeviceQueueFamilyProperties(vk.physical, &familyCount,
		families);
	// a graphics queue, as the compositor's (decision 16)
	const VkQueueFlags wanted = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
	vk.family = UINT32_MAX;
	for (uint32 i = 0; i < familyCount && vk.family == UINT32_MAX; i++) {
		if ((families[i].queueFlags & wanted) == wanted)
			vk.family = i;
	}
	if (vk.family == UINT32_MAX)
		return "no graphics queue";

	const float priority = 1.0f;
	VkDeviceQueueCreateInfo queueInfo = {};
	queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	queueInfo.queueFamilyIndex = vk.family;
	queueInfo.queueCount = 1;
	queueInfo.pQueuePriorities = &priority;
	// without one of these the device is not made
	const char* extensions[] = {
		VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME,
		VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
		VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME
	};
	VkDeviceCreateInfo deviceInfo = {};
	deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	deviceInfo.queueCreateInfoCount = 1;
	deviceInfo.pQueueCreateInfos = &queueInfo;
	deviceInfo.enabledExtensionCount = sizeof(extensions) / sizeof(extensions[0]);
	deviceInfo.ppEnabledExtensionNames = extensions;
	if (vk.vkCreateDevice(vk.physical, &deviceInfo, NULL, &vk.device)
			!= VK_SUCCESS) {
		vk.device = VK_NULL_HANDLE;
		return "vulkan device not created";
	}
#define HDR_LOAD_DEVICE(name) \
	vk.name = (PFN_##name)vk.vkGetDeviceProcAddr(vk.device, #name); \
	if (vk.name == NULL) \
		return "vulkan " #name;
	VK_DEVICE_FUNCTIONS(HDR_LOAD_DEVICE)
#undef HDR_LOAD_DEVICE
	vk.vkGetDeviceQueue(vk.device, vk.family, 0, &vk.queue);

	// the R5 DRM library that the device loaded, as in Compositor::_InitVulkan()
	vk.drm = dlopen("libdrm.so.2", RTLD_NOW | RTLD_LOCAL);
	if (vk.drm != NULL) {
		vk.tokenToFd = (r5_token_to_fd_hook)dlsym(vk.drm, "r5_drm_token_to_fd");
		vk.importSize = (r5_import_size_hook)dlsym(vk.drm, "r5_drm_import_size");
	}
	if (vk.tokenToFd == NULL || vk.importSize == NULL)
		return "no r5 drm library";
	// compositor_scan_import(): the shader reads or writes every buffer here
	vk.scanStorage = true;

	VkDescriptorSetLayoutBinding bindings[2] = {};
	for (int i = 0; i < 2; i++) {
		bindings[i].binding = i;
		bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		bindings[i].descriptorCount = 1;
		bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
	}
	VkDescriptorSetLayoutCreateInfo setInfo = {};
	setInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
	setInfo.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
	setInfo.bindingCount = 2;
	setInfo.pBindings = bindings;
	VkPushConstantRange range = {};
	range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
	range.size = sizeof(hdr_rect);
	VkPipelineLayoutCreateInfo layoutInfo = {};
	layoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	layoutInfo.setLayoutCount = 1;
	layoutInfo.pSetLayouts = &vk.setLayout;
	layoutInfo.pushConstantRangeCount = 1;
	layoutInfo.pPushConstantRanges = &range;
	VkShaderModuleCreateInfo shaderInfo = {};
	shaderInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
	shaderInfo.codeSize = sizeof(kHdrSpirv);
	shaderInfo.pCode = kHdrSpirv;
	VkShaderModule shader;
	if (vk.vkCreateDescriptorSetLayout(vk.device, &setInfo, NULL, &vk.setLayout)
			!= VK_SUCCESS
		|| vk.vkCreatePipelineLayout(vk.device, &layoutInfo, NULL,
			&vk.pipelineLayout) != VK_SUCCESS
		|| vk.vkCreateShaderModule(vk.device, &shaderInfo, NULL, &shader)
			!= VK_SUCCESS)
		return "shader";
	VkComputePipelineCreateInfo pipelineInfo = {};
	pipelineInfo.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
	pipelineInfo.stage.sType
		= VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	pipelineInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
	pipelineInfo.stage.module = shader;
	pipelineInfo.stage.pName = "main";
	pipelineInfo.layout = vk.pipelineLayout;
	const VkResult made = vk.vkCreateComputePipelines(vk.device, VK_NULL_HANDLE, 1,
		&pipelineInfo, NULL, &vk.pipeline);
	vk.vkDestroyShaderModule(vk.device, shader, NULL);
	if (made != VK_SUCCESS)
		return "pipeline";

	VkCommandPoolCreateInfo poolInfo = {};
	poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	poolInfo.queueFamilyIndex = vk.family;
	VkFenceCreateInfo fenceInfo = {};
	fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	if (vk.vkCreateCommandPool(vk.device, &poolInfo, NULL, &vk.commandPool)
			!= VK_SUCCESS
		|| vk.vkCreateFence(vk.device, &fenceInfo, NULL, &vk.fence) != VK_SUCCESS)
		return "command pool";
	VkCommandBufferAllocateInfo commandInfo = {};
	commandInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	commandInfo.commandPool = vk.commandPool;
	commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	commandInfo.commandBufferCount = 1;
	if (vk.vkAllocateCommandBuffers(vk.device, &commandInfo, &vk.commands)
			!= VK_SUCCESS)
		return "command buffer";
	return NULL;
}


//	#pragma mark - a screen


HDRScreen::HDRScreen(const HWInterface* screen, const Setup& setup, float white,
	port_id desktop)
	:
	fScreen(screen),
	fSetup(setup),
	fCard(NULL),
	fThread(-1),
	fWakeSem(-1),
	fQuit(false),
	fShown(0),
	fStarted(0),
	fShows(false),
	fWorks(false),
	fMarked(false),
	fWhite(white),
	fDesktop(desktop),
	fWaking(false),
	fEnded(false)
{
	screen->R5MonitorKey(fKey, sizeof(fKey));
}


HDRScreen::~HDRScreen()
{
	if (fWakeSem >= 0)
		delete_sem(fWakeSem);
	delete fCard;
}


bool
HDRScreen::_MakePicture(int32 index)
{
	GPUCopy::Scanout& picture = fCard->pictures[index];
	uint8 token[16];
	return GPUCopy::NewScanout(fSetup.width, fSetup.height, fSetup.bytesPerRow,
			false, &picture, true, true)
		&& GPUCopy::ExportScanout(picture, token)
		&& compositor_scan_import(&fCard->vk, token,
			(uint64)fSetup.bytesPerRow * fSetup.height, &fCard->buffers[index],
			&fCard->memory[index]);
}


status_t
HDRScreen::_Start()
{
	fWakeSem = create_sem(0, "hdr screen changed");
	fCard = new(std::nothrow) Card;
	if (fWakeSem < 0 || fCard == NULL)
		return B_NO_MEMORY;
	const char* missing = fCard->Init();
	if (missing == NULL && !compositor_scan_import(&fCard->vk, fSetup.source,
			(uint64)fSetup.bytesPerRow * fSetup.height, &fCard->source,
			&fCard->sourceMemory))
		missing = "the ordinary picture";
	if (missing == NULL && (!_MakePicture(0) || !_MakePicture(1)))
		missing = "no 10 bit picture";
	const BRegion whole(BRect(0, 0, (float)fSetup.width - 1,
		(float)fSetup.height - 1));
	if (missing == NULL && !_Convert(0, whole, fWhite))
		missing = "the first picture";
	if (missing != NULL) {
		log_line("hdr: not on: %s", missing);
		return B_ERROR;
	}

	uint32 depth = 0;
	status_t status = _Show(true, &depth);
	if (status != B_OK) {
		log_line("hdr: not on: the driver: %s", strerror(status));
		return status;
	}
	fShows = true;
	fMissed = whole;
	fStarted = system_time();
	fThread = spawn_thread(&_Entry, "hdr screen", B_URGENT_DISPLAY_PRIORITY, this);
	if (fThread < 0) {
		return fThread;
	}
	log_line("hdr: on, %" B_PRIu32 "x%" B_PRIu32 ", white %d, %" B_PRIu32
		" bits on the cable", fSetup.width, fSetup.height, (int)fWhite, depth);
	resume_thread(fThread);
	return B_OK;
}


/*!	Ends it, with the ordinary picture on the screen again. An error means that the
	display would not go back; the driver has it as ordinary, so its next change of
	anything puts it right.
*/
status_t
HDRScreen::_Quit()
{
	if (fThread >= 0) {
		__atomic_store_n(&fQuit, true, __ATOMIC_RELEASE);
		release_sem(fWakeSem);
		status_t result;
		wait_for_thread(fThread, &result);
		fThread = -1;
	}
	status_t status = B_OK;
	if (fShows) {
		for (int32 i = 0; i < kBackTries && fShows; i++) {
			if (i > 0)
				snooze(kBackPause);
			status = _Back();
		}
		log_line("hdr: off: %s", strerror(status));
	}
	// A start that did not even end counts as one that did not get far.
	if (fMarked && status == B_OK) {
		mark_remove();
		fMarked = false;
	}
	return status;
}


//!	The ordinary picture on the screen again.
status_t
HDRScreen::_Back()
{
	status_t status = _Show(false, NULL);
	if (status == B_BAD_INDEX)
		status = B_OK;	// the screen is off, or gone
	if (status == B_OK)
		fShows = false;
	return status;
}


//!	HDR with the picture that is ready, or the ordinary one.
status_t
HDRScreen::_Show(bool hdr, uint32* depth)
{
	r5_display_hdr_info light;
	memset(&light, 0, sizeof(light));
	if (hdr) {
		status_t status = get_light(fScreen, light);
		if (status != B_OK)
			return status;
	}
	r5_display_hdr_picture picture;
	memset(&picture, 0, sizeof(picture));
	picture.hdr = hdr;
	picture.displayOffset = hdr ? fCard->pictures[fShown].displayOffset
		: fSetup.ordinary;
	picture.width = fSetup.width;
	picture.height = fSetup.height;
	picture.bytesPerRow = fSetup.bytesPerRow;
	picture.brightest = light.brightest;
	picture.brightestFull = light.brightestFull;
	picture.darkest = light.darkest;
	picture.white = fWhite;
	status_t status = fSetup.setHDR(fSetup.output, &picture);
	if (depth != NULL)
		*depth = picture.depth;
	return status;
}


//!	Waits until the display reads the picture of the last flip.
bool
HDRScreen::_WaitShown()
{
	const bigtime_t limit = system_time() + kFlipLimit;
	int32 pending = fSetup.flipPending(fSetup.output);
	while (pending > 0 && system_time() < limit
		&& !__atomic_load_n(&fQuit, __ATOMIC_ACQUIRE)) {
		snooze(500);
		pending = fSetup.flipPending(fSetup.output);
	}
	return pending >= 0;
}


bool
HDRScreen::_Convert(int32 index, const BRegion& region, float white)
{
	CompositorVulkan& vk = fCard->vk;
	VkCommandBufferBeginInfo begin = {};
	begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	if (vk.vkResetFences(vk.device, 1, &vk.fence) != VK_SUCCESS
		|| vk.vkResetCommandBuffer(vk.commands, 0) != VK_SUCCESS
		|| vk.vkBeginCommandBuffer(vk.commands, &begin) != VK_SUCCESS)
		return false;

	// Others wrote the source: the compositor's device or the processor.
	VkMemoryBarrier barrier = {};
	barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
	barrier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_HOST_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
	vk.vkCmdPipelineBarrier(vk.commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT
			| VK_PIPELINE_STAGE_HOST_BIT,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &barrier, 0, NULL, 0, NULL);

	vk.vkCmdBindPipeline(vk.commands, VK_PIPELINE_BIND_POINT_COMPUTE, vk.pipeline);
	VkDescriptorBufferInfo buffers[2] = {};
	buffers[0].buffer = fCard->source;
	buffers[0].range = VK_WHOLE_SIZE;
	buffers[1].buffer = fCard->buffers[index];
	buffers[1].range = VK_WHOLE_SIZE;
	VkWriteDescriptorSet writes[2] = {};
	for (int i = 0; i < 2; i++) {
		writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		writes[i].dstBinding = i;
		writes[i].descriptorCount = 1;
		writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		writes[i].pBufferInfo = &buffers[i];
	}
	vk.vkCmdPushDescriptorSetKHR(vk.commands, VK_PIPELINE_BIND_POINT_COMPUTE,
		vk.pipelineLayout, 0, 2, writes);

	const bool one = region.CountRects() > kMostRects;
	const int32 count = one ? 1 : region.CountRects();
	for (int32 i = 0; i < count; i++) {
		const clipping_rect r = one ? region.FrameInt() : region.RectAtInt(i);
		hdr_rect rect;
		rect.x = r.left;
		rect.y = r.top;
		rect.width = r.right - r.left + 1;
		rect.height = r.bottom - r.top + 1;
		rect.sourceStride = fSetup.bytesPerRow / 4;
		rect.targetStride = fSetup.bytesPerRow / 4;
		rect.white = white;
		vk.vkCmdPushConstants(vk.commands, vk.pipelineLayout,
			VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(rect), &rect);
		vk.vkCmdDispatch(vk.commands, (rect.width + 15) / 16,
			(rect.height + 15) / 16, 1);
	}

	// the display reads it
	barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
	barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_HOST_READ_BIT;
	vk.vkCmdPipelineBarrier(vk.commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1,
		&barrier, 0, NULL, 0, NULL);
	if (vk.vkEndCommandBuffer(vk.commands) != VK_SUCCESS)
		return false;
	VkSubmitInfo submit = {};
	submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submit.commandBufferCount = 1;
	submit.pCommandBuffers = &vk.commands;
	if (vk.vkQueueSubmit(vk.queue, 1, &submit, vk.fence) != VK_SUCCESS)
		return false;
	if (vk.vkWaitForFences(vk.device, 1, &vk.fence, VK_TRUE, kConvertLimitNs)
			!= VK_SUCCESS) {
		fCard->stuck = true;
		return false;
	}
	return true;
}


/*static*/ status_t
HDRScreen::_Entry(void* data)
{
	((HDRScreen*)data)->_Loop();
	return B_OK;
}


void
HDRScreen::_Loop()
{
	const BRegion whole(BRect(0, 0, (float)fSetup.width - 1,
		(float)fSetup.height - 1));
	const bigtime_t period = fSetup.period > 0 ? fSetup.period : 16667;
	bool direct = false;
	while (true) {
		// A program that writes to the screen itself does not say when.
		bigtime_t timeout = B_INFINITE_TIMEOUT;
		if (direct)
			timeout = period;
		else if (!fWorks) {
			timeout = max_c(fStarted + kStartWorks - system_time(),
				(bigtime_t)100000);
		}
		status_t status = acquire_sem_etc(fWakeSem, 1, B_RELATIVE_TIMEOUT, timeout);
		if (__atomic_load_n(&fQuit, __ATOMIC_ACQUIRE))
			return;
		if (status != B_OK && status != B_TIMED_OUT && status != B_INTERRUPTED) {
			_Failed("the semaphore");
			return;
		}
		if (!fWorks && system_time() - fStarted >= kStartWorks)
			_Works();

		if (!_WaitShown()) {
			_Failed("no state of the flip");
			return;
		}

		// as late as can be, so one picture has all that changed until now
		pthread_mutex_lock(&sLock);
		fWaking = false;
		BRegion damage(fDamage);
		fDamage.MakeEmpty();
		damage.Include(&fDirect);
		direct = fDirect.CountRects() > 0;
		const float white = fWhite;
		pthread_mutex_unlock(&sLock);
		damage.IntersectWith(&whole);
		if (damage.CountRects() == 0)
			continue;

		const int32 hidden = 1 - fShown;
		BRegion region(damage);
		region.Include(&fMissed);
		if (!_Convert(hidden, region, white)) {
			_Failed("the card");
			return;
		}
		if (__atomic_load_n(&fQuit, __ATOMIC_ACQUIRE))
			return;
		status = fSetup.flip(fSetup.output, fCard->pictures[hidden].displayOffset,
			fSetup.width, fSetup.height, fSetup.bytesPerRow);
		if (status != B_OK) {
			_Failed("the display refused the picture");
			return;
		}
		fShown = hidden;
		fMissed = damage;
	}
}


//!	In the thread, once: it runs for long enough to trust it.
void
HDRScreen::_Works()
{
	fWorks = true;
	pthread_mutex_lock(&sLock);
	hdr_choice* choice = find_choice(fKey);
	choice->worked = true;
	const bool asked = choice->asked == 1;
	pthread_mutex_unlock(&sLock);
	if (fMarked) {
		mark_remove();
		fMarked = false;
	}
	if (asked) {
		mark_forgive();
		pthread_mutex_lock(&sLock);
		sRefused = false;
		pthread_mutex_unlock(&sLock);
	}
}


/*!	In the thread, as the last thing it does: the ordinary picture comes back now, and
	the desktop puts the rest right.
*/
void
HDRScreen::_Failed(const char* why)
{
	// when this fails, _Quit() tries again
	status_t status = _Back();
	log_line("hdr: ended by itself: %s; the ordinary picture: %s", why,
		strerror(status));

	pthread_mutex_lock(&sLock);
	count_failure(*find_choice(fKey), system_time() - fStarted > kStartWorks);
	fEnded = true;
	const port_id desktop = fDesktop;
	pthread_mutex_unlock(&sLock);

	DelayedMessage message(AS_R5_HDR_ENDED, DM_SHORT_DELAY);
	message.AddTarget(desktop);
	message.SetMerge(DM_MERGE_CANCEL);
	message.Flush();
}


//!	The list is locked.
void
HDRScreen::_Wake()
{
	if (!fWaking) {
		fWaking = true;
		release_sem_etc(fWakeSem, 1, B_DO_NOT_RESCHEDULE);
	}
}


//	#pragma mark - the list


/*static*/ HDRScreen*
HDRScreen::_Find(const HWInterface* screen)
{
	for (size_t i = 0; i < sizeof(sScreens) / sizeof(sScreens[0]); i++) {
		if (sScreens[i] != NULL && sScreens[i]->fScreen == screen)
			return sScreens[i];
	}
	return NULL;
}


/*static*/ status_t
HDRScreen::Start(const HWInterface* screen, const Setup& setup, float white,
	port_id desktop)
{
	if (setup.setHDR == NULL || setup.setWhite == NULL || setup.flip == NULL
		|| setup.flipPending == NULL || setup.width == 0 || setup.height == 0
		|| (setup.bytesPerRow & 3) != 0)
		return B_NOT_SUPPORTED;
	Stop(screen);
	HDRScreen* made = new(std::nothrow) HDRScreen(screen, setup, white, desktop);
	if (made == NULL)
		return B_NO_MEMORY;

	// In the list first: what changes from now on is not lost.
	bool listed = false;
	pthread_mutex_lock(&sLock);
	const hdr_choice choice = *find_choice(made->fKey);
	pthread_mutex_unlock(&sLock);
	bool allowed = choice.asked == 1 || choice.worked;
	if (!allowed)
		allowed = made->fMarked = mark_add();
	pthread_mutex_lock(&sLock);
	if (!allowed) {
		sRefused = true;
		pthread_mutex_unlock(&sLock);
		delete made;
		return B_NOT_ALLOWED;
	}
	for (size_t i = 0; i < sizeof(sScreens) / sizeof(sScreens[0]) && !listed; i++) {
		if (sScreens[i] == NULL) {
			sScreens[i] = made;
			made->fWaking = true;	// not before there is a thread
			listed = true;
		}
	}
	pthread_mutex_unlock(&sLock);
	if (!listed) {
		made->_Quit();
		delete made;
		return B_NO_MEMORY;
	}
	atomic_add(&sCount, 1);

	status_t status = made->_Start();
	if (status == B_OK) {
		// the second picture, and what changed meanwhile
		release_sem(made->fWakeSem);
		return B_OK;
	}
	pthread_mutex_lock(&sLock);
	count_failure(*find_choice(made->fKey), false);
	made->fEnded = true;
	pthread_mutex_unlock(&sLock);
	Stop(screen);
	return status;
}


/*static*/ status_t
HDRScreen::Stop(const HWInterface* screen)
{
	if (!Any())
		return B_OK;
	HDRScreen* gone = NULL;
	pthread_mutex_lock(&sLock);
	for (size_t i = 0; i < sizeof(sScreens) / sizeof(sScreens[0]); i++) {
		if (sScreens[i] != NULL && sScreens[i]->fScreen == screen) {
			gone = sScreens[i];
			sScreens[i] = NULL;
		}
	}
	pthread_mutex_unlock(&sLock);
	if (gone == NULL)
		return B_OK;
	const status_t status = gone->_Quit();
	atomic_add(&sCount, -1);
	delete gone;
	return status;
}


/*static*/ bool
HDRScreen::Exists(const HWInterface* screen)
{
	pthread_mutex_lock(&sLock);
	const bool exists = _Find(screen) != NULL;
	pthread_mutex_unlock(&sLock);
	return exists;
}


/*static*/ bool
HDRScreen::IsOn(const HWInterface* screen)
{
	pthread_mutex_lock(&sLock);
	const HDRScreen* found = _Find(screen);
	const bool on = found != NULL && !found->fEnded;
	pthread_mutex_unlock(&sLock);
	return on;
}


/*static*/ void
HDRScreen::Update(const HWInterface* screen, float white, port_id desktop)
{
	r5_set_display_hdr_white_hook setWhite = NULL;
	uint32 output = 0;
	pthread_mutex_lock(&sLock);
	HDRScreen* found = _Find(screen);
	if (found != NULL && !found->fEnded) {
		found->fDesktop = desktop;
		if (found->fWhite != white) {
			found->fWhite = white;
			found->fDamage.Set(BRect(0, 0, (float)found->fSetup.width - 1,
				(float)found->fSetup.height - 1));
			found->_Wake();
			setWhite = found->fSetup.setWhite;
			output = found->fSetup.output;
		}
	}
	pthread_mutex_unlock(&sLock);
	// the pointer of the display
	if (setWhite != NULL)
		setWhite(output, white);
}


/*static*/ void
HDRScreen::SetDirect(const HWInterface* screen, const BRegion& region)
{
	pthread_mutex_lock(&sLock);
	HDRScreen* found = _Find(screen);
	if (found != NULL
		&& (region.CountRects() > 0 || found->fDirect.CountRects() > 0)) {
		// once more where a program stopped writing
		found->fDamage.Include(&found->fDirect);
		found->fDirect = region;
		found->_Wake();
	}
	pthread_mutex_unlock(&sLock);
}


/*static*/ void
HDRScreen::Damage(const HWInterface* screen, int32 left, int32 top, int32 right,
	int32 bottom)
{
	pthread_mutex_lock(&sLock);
	HDRScreen* found = _Find(screen);
	clipping_rect rect = { max_c(left, 0), max_c(top, 0), right, bottom };
	if (found != NULL) {
		rect.right = min_c(right, (int32)found->fSetup.width - 1);
		rect.bottom = min_c(bottom, (int32)found->fSetup.height - 1);
	}
	if (found != NULL && rect.left <= rect.right && rect.top <= rect.bottom) {
		found->fDamage.Include(rect);
		if (found->fDamage.CountRects() > kMostRects)
			found->fDamage.Set(found->fDamage.FrameInt());
		found->_Wake();
	}
	pthread_mutex_unlock(&sLock);
}


/*static*/ void
HDRScreen::DamageAll()
{
	pthread_mutex_lock(&sLock);
	for (size_t i = 0; i < sizeof(sScreens) / sizeof(sScreens[0]); i++) {
		HDRScreen* screen = sScreens[i];
		if (screen == NULL)
			continue;
		screen->fDamage.Set(BRect(0, 0, (float)screen->fSetup.width - 1,
			(float)screen->fSetup.height - 1));
		screen->_Wake();
	}
	pthread_mutex_unlock(&sLock);
}
