/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Only for a test stick, with intel_gpu_screen (issue #5649): finds out where old
	picture stays when the card copies a picture to the screen.

	r5-screen-test <log file>

	It makes two pictures for the screen of its own, as app_server does, and copies
	into the one that is not shown in every way there is. Then it shows that one and
	lets the card add up what the screen really reads (a CRC). The right numbers come
	from the same pictures, written by the processor. Nobody has to look at anything.

	The driver holds the screen meanwhile, and gives it back when this program ends in
	whatever way (ScreenTest.cpp).
*/


#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <OS.h>

#include <emmintrin.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include "compositor_shaders.h"
#include "r5_gpu.h"
#include "r5_gpu_node.h"
#include "r5_screen_test.h"


static const char* const kSettings
	= "/boot/system/settings/kernel/drivers/intel_extreme";
static const bigtime_t kNodeLimit = 120000000;
static const bigtime_t kDesktopLimit = 300000000;
static const bigtime_t kQuietTime = 15000000;
static const uint32 kSleeps = 4;
static const uint32 kSleepSeconds = 8;
static const bigtime_t kHoldLimit = 30000000;
static const bigtime_t kLastWay = 75000000;		// none begins after that
static const uint32 kMostSeconds = 95;
// How often: a way whose answer counts, and one that was settled on 30 Dec 2026. All
// can be divided by four: then both pictures for the screen have the same one again.
static const int kMany = 100;
static const int kTurn = 20;					// of the many, then the next way
static const int kFew = 4;
// So often wrong in one of two ways and never in the other is no chance: 1 in 32.
static const int kEnough = 5;
static const uint32 kScreens = 2;
static const uint32 kPictures = 2;

// values of the registers, from i915's gt/intel_mocs.c (MIT)
static const uint32 kPageTable = 0x30;		// LE_0_PAGETABLE, LRU 3
static const uint32 kNoCache = 0x09;		// LE_1_UC, LLC and eLLC
static const uint32 kNoL3 = 0x10;			// L3_1_UC
static const uint32 kInL3 = 0x30;			// L3_3_WB

static FILE* sLog;
static bool sHasRepair;				// the Mesa of this start


static void
say(const char* format, ...)
{
	va_list list;
	va_start(list, format);
	vfprintf(sLog, format, list);
	va_end(list);
	fflush(sLog);
}


template<typename Type>
static Type
make(uint32 version)
{
	Type out;
	memset(&out, 0, sizeof(out));
	out.size = sizeof(out);
	out.version = version;
	return out;
}


// #pragma mark - Vulkan


#define INSTANCE_CALLS(DO) \
	DO(vkEnumeratePhysicalDevices) DO(vkGetPhysicalDeviceProperties) \
	DO(vkGetPhysicalDeviceMemoryProperties) \
	DO(vkGetPhysicalDeviceQueueFamilyProperties) DO(vkCreateDevice) \
	DO(vkGetDeviceProcAddr)
#define DEVICE_CALLS(DO) \
	DO(vkGetDeviceQueue) DO(vkCreateBuffer) DO(vkGetBufferMemoryRequirements) \
	DO(vkAllocateMemory) DO(vkBindBufferMemory) DO(vkMapMemory) \
	DO(vkCreateShaderModule) DO(vkCreateDescriptorSetLayout) \
	DO(vkCreatePipelineLayout) DO(vkCreateComputePipelines) \
	DO(vkCreateCommandPool) DO(vkAllocateCommandBuffers) \
	DO(vkBeginCommandBuffer) DO(vkEndCommandBuffer) DO(vkResetCommandBuffer) \
	DO(vkCmdPipelineBarrier) DO(vkCmdBindPipeline) DO(vkCmdPushConstants) \
	DO(vkCmdDispatch) DO(vkCmdCopyBuffer) DO(vkCmdPushDescriptorSetKHR) \
	DO(vkCreateFence) DO(vkResetFences) DO(vkWaitForFences) DO(vkQueueSubmit) \
	DO(vkCreateImage) DO(vkGetImageMemoryRequirements) DO(vkBindImageMemory) \
	DO(vkCreateImageView) DO(vkCreateSampler)
#define DECLARE(name) static PFN_##name name;
INSTANCE_CALLS(DECLARE)
DEVICE_CALLS(DECLARE)

typedef int (*token_to_fd_hook)(int, const uint8_t[16], int32_t, int*, uint32_t*);

static VkPhysicalDevice sPhysical;
static VkDevice sDevice;
static VkQueue sQueue;
static uint32 sMemoryType;			// that the processor sees through its cache
static VkCommandBuffer sCommands;
static VkFence sFence;
static VkPipeline sPipeline;
static VkPipelineLayout sLayout;
static VkImageView sNoImage;
static VkSampler sSampler;
static token_to_fd_hook sTokenToFd;

// the constants of compose.comp
struct compose_rect {
	uint32	sourceX, sourceY, sourceStride;
	uint32	frameX, frameY, frameStride;
	uint32	width, height;
	uint32	fill, color;
};


static bool
good(VkResult result, const char* what)
{
	if (result == VK_SUCCESS)
		return true;
	say("%s: Vulkan says %d\n", what, (int)result);
	return false;
}


static bool
open_device(uint32* _family)
{
	void* library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
	PFN_vkGetInstanceProcAddr find = library == NULL ? NULL
		: (PFN_vkGetInstanceProcAddr)dlsym(library, "vkGetInstanceProcAddr");
	if (find == NULL) {
		say("there is no Vulkan\n");
		return false;
	}
	PFN_vkCreateInstance create = (PFN_vkCreateInstance)find(NULL,
		"vkCreateInstance");
	VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
	app.pApplicationName = "r5-screen-test";
	app.apiVersion = VK_API_VERSION_1_1;
	VkInstanceCreateInfo about = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	about.pApplicationInfo = &app;
	VkInstance instance;
	if (create == NULL || !good(create(&about, NULL, &instance), "instance"))
		return false;
#define LOAD_INSTANCE(name) \
	name = (PFN_##name)find(instance, #name); \
	if (name == NULL) { say("no %s\n", #name); return false; }
	INSTANCE_CALLS(LOAD_INSTANCE)

	uint32 count = 8;
	VkPhysicalDevice all[8];
	vkEnumeratePhysicalDevices(instance, &count, all);
	for (uint32 i = 0; i < count && sPhysical == VK_NULL_HANDLE; i++) {
		VkPhysicalDeviceProperties properties;
		vkGetPhysicalDeviceProperties(all[i], &properties);
		if (properties.vendorID != 0x8086
			|| properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
			continue;
		sPhysical = all[i];
		say("card: %s, %04x, Vulkan driver %" B_PRIx32 "\n", properties.deviceName,
			(unsigned)properties.deviceID, properties.driverVersion);
	}
	if (sPhysical == VK_NULL_HANDLE) {
		say("Vulkan has no card of Intel\n");
		return false;
	}

	VkQueueFamilyProperties families[8];
	count = 8;
	vkGetPhysicalDeviceQueueFamilyProperties(sPhysical, &count, families);
	const VkQueueFlags both = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
	uint32 family = 0;
	while (family < count && (families[family].queueFlags & both) != both)
		family++;
	if (family == count)
		return false;
	*_family = family;
	float priority = 1.0f;
	VkDeviceQueueCreateInfo queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
	queue.queueFamilyIndex = family;
	queue.queueCount = 1;
	queue.pQueuePriorities = &priority;
	const char* const extensions[] = {
		VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME,
		VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
		VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME
	};
	VkDeviceCreateInfo device = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
	device.queueCreateInfoCount = 1;
	device.pQueueCreateInfos = &queue;
	device.enabledExtensionCount = B_COUNT_OF(extensions);
	device.ppEnabledExtensionNames = extensions;
	if (!good(vkCreateDevice(sPhysical, &device, NULL, &sDevice), "device"))
		return false;
#define LOAD_DEVICE(name) \
	name = (PFN_##name)vkGetDeviceProcAddr(sDevice, #name); \
	if (name == NULL) { say("no %s\n", #name); return false; }
	DEVICE_CALLS(LOAD_DEVICE)
	vkGetDeviceQueue(sDevice, family, 0, &sQueue);

	// the copy that Vulkan loaded: it knows the buffers of this program
	void* drm = dlopen("libdrm.so.2", RTLD_NOW | RTLD_LOCAL);
	sTokenToFd = drm == NULL ? NULL
		: (token_to_fd_hook)dlsym(drm, "r5_drm_token_to_fd");
	if (sTokenToFd == NULL) {
		say("libdrm cannot take a buffer of another program\n");
		return false;
	}

	// the same choice as app_server
	VkPhysicalDeviceMemoryProperties memory;
	vkGetPhysicalDeviceMemoryProperties(sPhysical, &memory);
	const VkMemoryPropertyFlags wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
		| VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
	for (sMemoryType = 0; sMemoryType < memory.memoryTypeCount; sMemoryType++) {
		if ((memory.memoryTypes[sMemoryType].propertyFlags & wanted) == wanted)
			return true;
	}
	say("no memory that the processor sees through its cache\n");
	return false;
}


static bool
allocate(const VkMemoryRequirements& needs, VkDeviceMemory* _memory)
{
	VkMemoryAllocateInfo about = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
	about.allocationSize = needs.size;
	about.memoryTypeIndex = sMemoryType;
	if ((needs.memoryTypeBits & (1u << sMemoryType)) == 0) {
		about.memoryTypeIndex = 0;
		while ((needs.memoryTypeBits & (1u << about.memoryTypeIndex)) == 0)
			about.memoryTypeIndex++;
	}
	return good(vkAllocateMemory(sDevice, &about, NULL, _memory), "memory");
}


//! compose.comp wants an image also when it does not look at it.
static bool
make_no_image()
{
	VkImageCreateInfo about = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
	about.imageType = VK_IMAGE_TYPE_2D;
	about.format = VK_FORMAT_B8G8R8A8_UNORM;
	about.extent.width = about.extent.height = about.extent.depth = 1;
	about.mipLevels = about.arrayLayers = 1;
	about.samples = VK_SAMPLE_COUNT_1_BIT;
	about.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
	VkImage image;
	if (!good(vkCreateImage(sDevice, &about, NULL, &image), "image"))
		return false;
	VkMemoryRequirements needs;
	vkGetImageMemoryRequirements(sDevice, image, &needs);
	VkDeviceMemory memory;
	if (!allocate(needs, &memory)
		|| !good(vkBindImageMemory(sDevice, image, memory, 0), "image"))
		return false;
	VkImageViewCreateInfo view = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
	view.image = image;
	view.viewType = VK_IMAGE_VIEW_TYPE_2D;
	view.format = about.format;
	view.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	view.subresourceRange.levelCount = view.subresourceRange.layerCount = 1;
	VkSamplerCreateInfo sampler = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
	return good(vkCreateImageView(sDevice, &view, NULL, &sNoImage), "view")
		&& good(vkCreateSampler(sDevice, &sampler, NULL, &sSampler), "sampler");
}


static bool
make_pipeline(uint32 family)
{
	VkShaderModuleCreateInfo code = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
	code.codeSize = sizeof(kComposeSpirv);
	code.pCode = kComposeSpirv;
	VkShaderModule shader;
	if (!good(vkCreateShaderModule(sDevice, &code, NULL, &shader), "shader"))
		return false;
	VkDescriptorSetLayoutBinding bindings[3] = {};
	for (uint32 i = 0; i < 3; i++) {
		bindings[i].binding = i;
		bindings[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
			: VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		bindings[i].descriptorCount = 1;
		bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
	}
	VkDescriptorSetLayoutCreateInfo set
		= { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
	set.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
	set.bindingCount = 3;
	set.pBindings = bindings;
	VkDescriptorSetLayout setLayout;
	if (!good(vkCreateDescriptorSetLayout(sDevice, &set, NULL, &setLayout), "set"))
		return false;
	VkPushConstantRange range = { VK_SHADER_STAGE_COMPUTE_BIT, 0,
		sizeof(compose_rect) };
	VkPipelineLayoutCreateInfo layout
		= { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	layout.setLayoutCount = 1;
	layout.pSetLayouts = &setLayout;
	layout.pushConstantRangeCount = 1;
	layout.pPushConstantRanges = &range;
	if (!good(vkCreatePipelineLayout(sDevice, &layout, NULL, &sLayout), "layout"))
		return false;
	VkComputePipelineCreateInfo pipeline
		= { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
	pipeline.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
	pipeline.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
	pipeline.stage.module = shader;
	pipeline.stage.pName = "main";
	pipeline.layout = sLayout;
	if (!good(vkCreateComputePipelines(sDevice, VK_NULL_HANDLE, 1, &pipeline, NULL,
			&sPipeline), "pipeline"))
		return false;

	VkCommandPoolCreateInfo pool = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
	pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	pool.queueFamilyIndex = family;
	VkCommandPool commandPool;
	if (!good(vkCreateCommandPool(sDevice, &pool, NULL, &commandPool), "pool"))
		return false;
	VkCommandBufferAllocateInfo commands
		= { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
	commands.commandPool = commandPool;
	commands.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	commands.commandBufferCount = 1;
	VkFenceCreateInfo fence = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
	return good(vkAllocateCommandBuffers(sDevice, &commands, &sCommands), "commands")
		&& good(vkCreateFence(sDevice, &fence, NULL, &sFence), "fence");
}


static bool
begin()
{
	vkResetCommandBuffer(sCommands, 0);
	VkCommandBufferBeginInfo about = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	about.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	return good(vkBeginCommandBuffer(sCommands, &about), "begin");
}


static bool
submit()
{
	if (!good(vkEndCommandBuffer(sCommands), "end"))
		return false;
	VkSubmitInfo job = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
	job.commandBufferCount = 1;
	job.pCommandBuffers = &sCommands;
	vkResetFences(sDevice, 1, &sFence);
	return good(vkQueueSubmit(sQueue, 1, &job, sFence), "submit")
		&& good(vkWaitForFences(sDevice, 1, &sFence, VK_TRUE, 5000000000ull),
			"the job");
}


static void
barrier(VkPipelineStageFlags fromStage, VkAccessFlags from,
	VkPipelineStageFlags toStage, VkAccessFlags to)
{
	VkMemoryBarrier memory = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, from, to };
	vkCmdPipelineBarrier(sCommands, fromStage, toStage, 0, 1, &memory, 0, NULL, 0,
		NULL);
}


// #pragma mark - pictures


struct Picture {
	uint32				number;		// for the screen; 0: only memory
	uint32				handle;
	VkBuffer			buffer;
	uint32*				bits;		// as the processor sees it
};

static uint32 sWidth;
static uint32 sHeight;
static uint32 sBytesPerRow;
static int sNode = -1;


static uint64
picture_bytes()
{
	return (uint64)sBytesPerRow * sHeight;
}


/*!	A buffer of the render node, as app_server's back buffer, or one for a screen.
	Vulkan gets it as a buffer from outside, as app_server's does.
*/
static bool
make_picture(bool forScreen, Picture* picture)
{
	r5_gpu_bo map = make<r5_gpu_bo>(1);
	if (forScreen) {
		r5_gpu_scanout screen;
		memset(&screen, 0, sizeof(screen));
		screen.size = sizeof(screen);
		screen.which = R5_GPU_SCANOUT_NEW;
		screen.width = sWidth;
		screen.height = sHeight;
		screen.bytes_per_row = sBytesPerRow;
		if (ioctl(sNode, R5_GPU_SCANOUT_BO, &screen, sizeof(screen)) != 0) {
			say("no picture for the screen: %s\n", strerror(errno));
			return false;
		}
		picture->number = (uint32)screen.display_offset;
		picture->handle = screen.handle;
	} else {
		r5_gpu_bo memory = make<r5_gpu_bo>(1);
		memory.domain = R5_GPU_DOMAIN_GTT;
		memory.bytes = picture_bytes();
		if (ioctl(sNode, R5_GPU_BO_CREATE, &memory, sizeof(memory)) != 0) {
			say("no memory for a picture: %s\n", strerror(errno));
			return false;
		}
		picture->number = 0;
		picture->handle = memory.handle;
	}
	map.handle = picture->handle;
	area_info info;
	if (ioctl(sNode, R5_GPU_BO_MAP, &map, sizeof(map)) != 0
		|| get_area_info(map.area, &info) != B_OK) {
		say("cannot see a picture: %s\n", strerror(errno));
		return false;
	}
	picture->bits = (uint32*)info.address;

	r5_gpu_bo_export share = make<r5_gpu_bo_export>(1);
	share.handle = picture->handle;
	share.target = R5_GPU_SHARE_COMPOSITOR;
	int fd = -1;
	uint32_t id = 0;
	if (ioctl(sNode, R5_GPU_BO_EXPORT, &share, sizeof(share)) != 0
		|| sTokenToFd(-1, share.token, getpid(), &fd, &id) != 0) {
		say("cannot give a picture to Vulkan: %s\n", strerror(errno));
		return false;
	}
	VkExternalMemoryBufferCreateInfo outside
		= { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO };
	outside.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
	VkBufferCreateInfo about = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &outside };
	about.size = picture_bytes();
	about.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
		| VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	if (!good(vkCreateBuffer(sDevice, &about, NULL, &picture->buffer), "buffer"))
		return false;
	VkMemoryRequirements needs;
	vkGetBufferMemoryRequirements(sDevice, picture->buffer, &needs);
	VkImportMemoryFdInfoKHR import = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR };
	import.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
	import.fd = fd;
	VkMemoryAllocateInfo memory = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &import };
	memory.allocationSize = needs.size;
	memory.memoryTypeIndex = sMemoryType;
	VkDeviceMemory imported;
	return good(vkAllocateMemory(sDevice, &memory, NULL, &imported), "import")
		&& good(vkBindBufferMemory(sDevice, picture->buffer, imported, 0), "import");
}


//! What a window has: memory of Vulkan itself.
static bool
make_source(Picture* picture)
{
	VkBufferCreateInfo about = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
	about.size = picture_bytes();
	about.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
		| VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	if (!good(vkCreateBuffer(sDevice, &about, NULL, &picture->buffer), "buffer"))
		return false;
	VkMemoryRequirements needs;
	vkGetBufferMemoryRequirements(sDevice, picture->buffer, &needs);
	VkDeviceMemory memory;
	void* bits;
	if (!allocate(needs, &memory)
		|| !good(vkBindBufferMemory(sDevice, picture->buffer, memory, 0), "buffer")
		|| !good(vkMapMemory(sDevice, memory, 0, VK_WHOLE_SIZE, 0, &bits), "map"))
		return false;
	picture->number = 0;
	picture->bits = (uint32*)bits;
	return true;
}


/*!	Every pixel of one picture differs from that of the other, enough for a panel with
	six bits per colour, and no row is like the one above it.
*/
static uint32
pixel_of(uint32 picture, uint32 x, uint32 y)
{
	uint32 mix = (x * 2654435761u) ^ (y * 2246822519u) ^ (picture * 3266489917u);
	mix ^= mix >> 15;
	const uint32 base = picture == 0 ? 40 : 112;
	return 0xff000000 | (base + (mix & 7) * 8) << 16
		| (base + (mix >> 3 & 7) * 8) << 8 | (base + (mix >> 6 & 7) * 8);
}


static void
fill(uint32* bits, uint32 picture)
{
	const uint32 words = sBytesPerRow / 4;
	for (uint32 y = 0; y < sHeight; y++) {
		for (uint32 x = 0; x < words; x++)
			bits[y * words + x] = pixel_of(picture, x, y);
	}
	_mm_sfence();
}


/*!	How many pixels are not of this picture, and where the first runs are.
*/
static uint32
wrong_pixels(const uint32* bits, uint32 picture, bool tells)
{
	const uint32 words = sBytesPerRow / 4;
	uint32 wrong = 0;
	uint32 old = 0;
	uint32 runs = 0;
	uint32 longest = 0;
	uint32* row = (uint32*)malloc(sBytesPerRow);
	if (row == NULL)
		return UINT32_MAX;
	for (uint32 y = 0; y < sHeight; y++) {
		memcpy(row, bits + y * words, sBytesPerRow);
		uint32 length = 0;
		for (uint32 x = 0; x <= sWidth; x++) {
			if (x < sWidth && row[x] != pixel_of(picture, x, y)) {
				if (row[x] == pixel_of(1 - picture, x, y))
					old++;
				length++;
				continue;
			}
			if (length == 0)
				continue;
			if (tells && runs < 8)
				say("    row %u: %u pixels from %u\n", y, length, x - length);
			runs++;
			wrong += length;
			if (length > longest)
				longest = length;
			length = 0;
		}
	}
	free(row);
	if (tells) {
		say("    the processor finds %u wrong pixels in the memory, %u of them of "
			"the old picture, in %u runs, the longest %u\n", wrong, old, runs,
			longest);
	}
	return wrong;
}


// #pragma mark - the screen


class Screen {
public:
			bool				Open();
			bool				Do(uint32 op, const char* what);

			r5_screen_test		ask;
			bool				isLost;		// app_server has the screen again

private:
			int					fNode;
};


bool
Screen::Open()
{
	memset(&ask, 0, sizeof(ask));
	isLost = false;
	fNode = open("/dev/" R5_SCREEN_TEST_NODE, O_RDWR | O_CLOEXEC);
	return fNode >= 0;
}


bool
Screen::Do(uint32 op, const char* what)
{
	if (ioctl(fNode, op, &ask, sizeof(ask)) == 0)
		return true;
	isLost |= errno == B_CANCELED;
	say("%s: %s\n", what, strerror(errno));
	return false;
}


static Screen sScreen;
static Picture sSources[kPictures];		// "windows", from the processor
static Picture sBack;
static Picture sScreens[kScreens];
static Picture sPlain;					// uncached memory, for the blitter
static uint32 sRight[kPictures];
static uint32 sCrcOf = R5_SCREEN_TEST_OF_PIPE;


static bool
write_back(const Picture& picture)
{
	sScreen.ask.buffer = picture.number;
	return sScreen.Do(R5_SCREEN_TEST_WRITE_BACK, "write back");
}


struct Seen {
	uint32				first;		// frame of it
	uint32				last;
	bool				isSteady;
};


//!	Of what the screen reads. "picture" is shown first; NULL: what is there.
static bool
crc(const Picture* picture, Seen* seen)
{
	sScreen.ask.buffer = picture != NULL ? picture->number : 0;
	sScreen.ask.source = sCrcOf;
	if (!sScreen.Do(R5_SCREEN_TEST_CRC, "CRC"))
		return false;
	seen->first = sScreen.ask.first;
	seen->last = sScreen.ask.crc;
	seen->isSteady = sScreen.ask.is_steady != 0;
	return true;
}


static void
look(const char* when, uint32 number)
{
	sScreen.ask.buffer = number;
	if (sScreen.Do(R5_SCREEN_TEST_LOOK, "look"))
		say("-- %s\n%s\n", when, sScreen.ask.text);
}


/*!	The right numbers, from pictures of the processor, and whether a CRC sees one
	pixel at all.
*/
static bool
find_right_numbers()
{
	for (uint32 i = 0; i < kPictures; i++) {
		for (uint32 j = 0; j < kScreens; j++) {
			Seen seen;
			fill(sScreens[j].bits, i);
			if (!write_back(sScreens[j]) || !crc(&sScreens[j], &seen))
				return false;
			if (!seen.isSteady) {
				say("the CRC of a still picture does not stand still\n");
				return false;
			}
			const uint32 number = seen.last;
			if (j > 0 && number != sRight[i]) {
				say("the same picture has two numbers: %08x and %08x\n", sRight[i],
					number);
				return false;
			}
			sRight[i] = number;
		}
	}
	const Picture& last = sScreens[kScreens - 1];
	const uint32 at = sHeight / 2 * (sBytesPerRow / 4) + sWidth / 2;
	Seen other;
	Seen back;
	last.bits[at] = pixel_of(0, sWidth / 2, sHeight / 2);
	_mm_sfence();
	bool ok = write_back(last) && crc(NULL, &other);
	last.bits[at] = pixel_of(1, sWidth / 2, sHeight / 2);
	_mm_sfence();
	ok = ok && write_back(last) && crc(NULL, &back);
	if (!ok)
		return false;
	say("right: %08x and %08x; with one wrong pixel %08x, and again %08x\n",
		sRight[0], sRight[1], other.last, back.last);
	return sRight[0] != sRight[1] && other.last != sRight[1]
		&& back.last == sRight[1];
}


// #pragma mark - the ways to copy


enum Way {
	kCompute,		// what app_server does
	kComputeRows,	// and for a part of the screen: a piece of each row
	k3D,
	kShader,
	kBlitter,
	kProcessor
};


static void
dispatch(const Picture& from, const Picture& to)
{
	vkCmdBindPipeline(sCommands, VK_PIPELINE_BIND_POINT_COMPUTE, sPipeline);
	VkDescriptorBufferInfo buffers[2] = {
		{ from.buffer, 0, VK_WHOLE_SIZE }, { to.buffer, 0, VK_WHOLE_SIZE }
	};
	VkDescriptorImageInfo image = { sSampler, sNoImage,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
	VkWriteDescriptorSet writes[3] = {};
	for (uint32 i = 0; i < 3; i++) {
		writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		writes[i].dstBinding = i;
		writes[i].descriptorCount = 1;
		writes[i].descriptorType = i < 2 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
			: VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		if (i < 2)
			writes[i].pBufferInfo = &buffers[i];
		else
			writes[i].pImageInfo = &image;
	}
	vkCmdPushDescriptorSetKHR(sCommands, VK_PIPELINE_BIND_POINT_COMPUTE, sLayout, 0,
		3, writes);
	compose_rect all = {};
	all.sourceStride = all.frameStride = all.width = sBytesPerRow / 4;
	all.height = sHeight;
	vkCmdPushConstants(sCommands, sLayout, VK_SHADER_STAGE_COMPUTE_BIT, 0,
		sizeof(all), &all);
	vkCmdDispatch(sCommands, (all.width + 15) / 16, (all.height + 15) / 16, 1);
}


/*!	The barriers are those of app_server (Compositor.cpp).
*/
static void
before_copy()
{
	barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
		VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_SHADER_READ_BIT);
}


static void
after_copy()
{
	barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
}


static void
copy_rows(const Picture& to)
{
	const uint32 split = 333 * 4;		// not at the start of a piece of the cache
	VkBufferCopy* regions
		= (VkBufferCopy*)malloc(2 * sHeight * sizeof(VkBufferCopy));
	if (regions == NULL)
		return;
	for (uint32 y = 0; y < sHeight; y++) {
		const uint64 row = (uint64)y * sBytesPerRow;
		const VkBufferCopy left = { row, row, split };
		const VkBufferCopy right = { row + split, row + split, sBytesPerRow - split };
		regions[2 * y] = left;
		regions[2 * y + 1] = right;
	}
	vkCmdCopyBuffer(sCommands, sBack.buffer, to.buffer, 2 * sHeight, regions);
	free(regions);
}


/*!	The card composes the picture in the back buffer, and it goes to "to" from there.
*/
static bool
copy(Way way, uint32 picture, const Picture& to)
{
	if (!begin())
		return false;
	barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT
			| VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT);
	dispatch(sSources[picture], sBack);
	if (way == k3D || way == kBlitter || way == kProcessor) {
		// commands of their own: after a dispatch Vulkan copies with compute
		before_copy();
		after_copy();
		if (!submit())
			return false;
	}
	const uint32 words = sBytesPerRow / 4;
	const VkBufferCopy whole = { 0, 0, picture_bytes() };
	switch (way) {
		case kCompute:
			before_copy();
			vkCmdCopyBuffer(sCommands, sBack.buffer, to.buffer, 1, &whole);
			break;
		case kComputeRows:
			before_copy();
			copy_rows(to);
			break;
		case kShader:
			before_copy();
			dispatch(sBack, to);
			break;
		case k3D:
			if (!begin())
				return false;
			vkCmdCopyBuffer(sCommands, sBack.buffer, to.buffer, 1, &whole);
			break;
		case kBlitter:
			// only a picture for a screen has a number, so by way of that memory
			memcpy(sPlain.bits, sBack.bits, picture_bytes());
			_mm_sfence();
			if (!write_back(sPlain))
				return false;
			sScreen.ask.from = sPlain.number;
			sScreen.ask.buffer = to.number;
			return sScreen.Do(R5_SCREEN_TEST_BLIT, "the blitter");
		case kProcessor:
			for (uint32 y = 0; y < sHeight; y++)
				memcpy(to.bits + y * words, sBack.bits + y * words, sBytesPerRow);
			_mm_sfence();
			return true;
	}
	after_copy();
	return submit();
}


/*!	A job that does nothing but empty all caches of the card, and forget what is in
	them.
*/
static bool
empty_caches()
{
	if (!begin())
		return false;
	barrier(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_ACCESS_MEMORY_WRITE_BIT,
		VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT,
		VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT
			| VK_ACCESS_HOST_READ_BIT);
	return submit();
}


// #pragma mark - the test


enum Step {
	kCopied,
	kWaited,			// nothing was done, so what is right now came by itself
	kEmptied,
	kWrittenBack,
	kCopiedAgain,
	kSteps
};

struct Entry {
	uint32		index;
	uint32		control;
	uint32		l3;
};

/*	Mesa writes by entry 0 since haiku-anv-outside-write.patch. With what entry 1 has in
	entry 0, the same Mesa writes as it did before that patch.
*/
static const Entry kAsBefore = { 0, kPageTable, kInL3 };

struct Trial {
	const char*	name;
	Way			way;
	int			rounds;				// kMany: only the first step
	Entry		entries[2];			// of MOCS, for this way; control 0: none
	// the answer
	int			tried;
	int			right[kSteps];
	int			flashes;			// wrong in the first frame, then right
	int			restless;			// CRCs that did not stand still
	int			backWrong;

	bool		IsDone() const { return tried == rounds; }
	int			Steps() const { return rounds == kMany ? 1 : kSteps; }
};

enum {
	kBefore,
	kNow,
	kEntry63,
	kManyTrials
};

static Trial sTrials[] = {
	{ "compute, before the repair", kCompute, kMany, { kAsBefore } },
	{ "compute, as app_server now", kCompute, kMany },
	// "used by the L3 for all of its evictions", intel_mocs.c
	{ "before, entry 63 without a cache", kCompute, kMany,
		{ kAsBefore, { 63, kNoCache, kNoL3 } } },
	{ "compute, a piece of each row", kComputeRows, kFew },
	{ "3D", k3D, kFew },
	{ "a shader that writes", kShader, kFew },
	{ "the blitter", kBlitter, kFew },
	{ "the processor, from the back", kProcessor, kFew },
	{ "before, without L3", kCompute, kFew, { { 0, kPageTable, kNoL3 } } }
};


/*!	Nothing of what was copied before may come out of a cache later, over what the
	next copy writes.
*/
static bool
clean()
{
	bool ok = empty_caches();
	for (uint32 i = 0; i < kScreens; i++)
		ok = ok && write_back(sScreens[i]);
	return ok;
}


static bool
one_round(Trial& trial)
{
	const Way way = trial.way;
	// each of the two on the screen gets the other picture every time
	const Picture& to = sScreens[trial.tried % kScreens];
	const uint32 picture = trial.tried / kScreens % kPictures;
	Seen seen[kSteps];
	if (!copy(way, picture, to) || !crc(&to, &seen[kCopied]))
		return false;
	if (trial.Steps() == kSteps && (!crc(NULL, &seen[kWaited])
		|| !empty_caches() || !crc(NULL, &seen[kEmptied])
		|| !write_back(to) || !crc(NULL, &seen[kWrittenBack])
		|| !copy(way, picture, to) || !crc(NULL, &seen[kCopiedAgain])))
		return false;
	if (!clean())
		return false;
	// one that does not stand still is an answer too: not right
	for (int step = 0; step < trial.Steps(); step++) {
		trial.right[step] += seen[step].isSteady
			&& seen[step].last == sRight[picture];
		trial.restless += !seen[step].isSteady;
	}
	trial.flashes += seen[kCopied].isSteady && seen[kCopied].last == sRight[picture]
		&& seen[kCopied].first != sRight[picture];
	if (memcmp(sBack.bits, sSources[picture].bits, picture_bytes()) != 0)
		trial.backWrong++;
	trial.tried++;
	return true;
}


static void
say_trial(const Trial& trial)
{
	say("%-34s right: copied %d", trial.name, trial.right[kCopied]);
	if (trial.Steps() == kSteps) {
		say(", waited %d, card emptied %d, written back %d, copied again %d",
			trial.right[kWaited], trial.right[kEmptied], trial.right[kWrittenBack],
			trial.right[kCopiedAgain]);
	}
	say(" of %d; %d wrong for a moment, %d not steady%s\n", trial.tried, trial.flashes,
		trial.restless, trial.backWrong > 0 ? "; THE BACK BUFFER IS WRONG" : "");
}


static bool
try_way(Trial& trial, int rounds)
{
	if (!clean())
		return false;
	for (int i = 0; i < rounds; i++) {
		if (!one_round(trial)) {
			say("%s: no answer, in round %d\n", trial.name, trial.tried + 1);
			return false;
		}
	}
	say_trial(trial);
	if (trial.IsDone() && trial.right[kCopied] < trial.rounds
		&& trial.way != kBlitter) {
		// Once more, only to see where. Looking may itself write the caches back.
		const Picture& to = sScreens[0];
		if (copy(trial.way, 0, to))
			wrong_pixels(to.bits, 0, true);
		// both have picture 1 when the next way starts
		if (!clean())
			return false;
		fill(to.bits, 1);
		return write_back(to);
	}
	return true;
}


/*!	The driver lets the card read the table after each change, and says no when it is
	not what was asked.
*/
static bool
set_mocs(const Entry& entry, bool tells)
{
	sScreen.ask.buffer = 0;
	sScreen.ask.index = entry.index;
	sScreen.ask.control = entry.control;
	sScreen.ask.l3 = entry.l3;
	sScreen.ask.text[0] = '\0';
	if (!sScreen.Do(R5_SCREEN_TEST_MOCS, "MOCS")) {
		if (!sScreen.isLost) {
			say("STOPPED: the card did not get the MOCS table that was asked for, "
				"entry %u as %02x, L3 %02x\n%s", entry.index, entry.control, entry.l3,
				sScreen.ask.text);
		}
		return false;
	}
	if (tells) {
		say("-- MOCS entry %u is now %02x, L3 %02x\n%s", entry.index, entry.control,
			entry.l3, sScreen.ask.text);
	}
	return true;
}


static bool
mocs_back()
{
	sScreen.ask.buffer = 0;
	sScreen.ask.text[0] = '\0';
	if (sScreen.Do(R5_SCREEN_TEST_MOCS_BACK, "MOCS back"))
		return true;
	if (!sScreen.isLost)
		say("STOPPED: the MOCS table is not as it was\n%s", sScreen.ask.text);
	return false;
}


/*!	"goesOn" false: the next ones would say nothing.
*/
static bool
try_with_entries(Trial& trial, int rounds, bool* goesOn)
{
	bool isChanged = false;
	bool ok = true;
	for (uint32 i = 0; i < B_COUNT_OF(trial.entries) && ok; i++) {
		if (trial.entries[i].control == 0)
			break;
		isChanged = true;
		ok = set_mocs(trial.entries[i], trial.tried == 0);
	}
	*goesOn = ok;
	ok = ok && try_way(trial, rounds);
	if (isChanged && !mocs_back())
		*goesOn = false;
	return ok && *goesOn;
}


static bool
always(const Trial& trial, Step step)
{
	return trial.right[step] == trial.tried;
}


/*!	How often the screen did not get the right picture at once.
*/
static int
wrong_times(const Trial& trial)
{
	return trial.tried - trial.right[kCopied] + trial.flashes;
}


/*!	The lines that start with ANSWER are all that somebody has to read.
*/
static void
conclude()
{
	const Trial& before = sTrials[kBefore];
	const Trial& now = sTrials[kNow];
	const Trial& entry63 = sTrials[kEntry63];
	bool backWrong = false;
	for (uint32 i = 0; i < B_COUNT_OF(sTrials); i++)
		backWrong |= sTrials[i].backWrong > 0;
	if (backWrong)
		say("ANSWER: the back buffer is already wrong, before the copy\n");
	if (!before.IsDone() || !now.IsDone())
		say("ANSWER: none about the repair, the test did not get that far\n");
	else {
		say("ANSWER: a wrong picture %d of %d times before the repair, %d of %d "
			"times now: %s\n", wrong_times(before), before.tried, wrong_times(now),
			now.tried, backWrong ? "not of use, see above"
			: !sHasRepair ? "this Mesa does not have the repair"
			: wrong_times(now) > 0 ? "the repair is NOT enough"
			: wrong_times(before) >= kEnough ? "the repair works"
			: "too seldom to say anything about the repair");
	}
	if (before.IsDone() && entry63.IsDone() && !backWrong
		&& wrong_times(before) >= kEnough) {
		say("ANSWER: with entry 63 without a cache, before the repair, %d of %d "
			"times: %s\n", wrong_times(entry63), entry63.tried,
			wrong_times(entry63) == 0 ? "the L3 writes out by entry 63"
			: "entry 63 alone is not the cause");
	}
	for (uint32 i = 0; i < B_COUNT_OF(sTrials); i++) {
		const Trial& trial = sTrials[i];
		say("ANSWER: %-34s ", trial.name);
		if (!trial.IsDone())
			say("not done, %d of %d\n", trial.tried, trial.rounds);
		else if (!always(trial, kCopied))
			say("WRONG, %d of %d\n", wrong_times(trial), trial.tried);
		else if (trial.flashes > 0)
			say("wrong for a moment, %d of %d\n", trial.flashes, trial.tried);
		else
			say("always right, %d of %d\n", trial.tried, trial.tried);
	}
}


/*!	The first copies in each way, small and before the screen is held: Vulkan makes
	its shaders for them then, and that can take seconds.
*/
static bool
warm_up()
{
	sWidth = 512;
	sHeight = 64;
	sBytesPerRow = sWidth * 4;
	Picture to;
	bool ok = make_source(&sSources[0]) && make_source(&sBack) && make_source(&to);
	const Way ways[] = { kCompute, kComputeRows, k3D, kShader };
	for (uint32 i = 0; i < B_COUNT_OF(ways); i++)
		ok = ok && copy(ways[i], 0, to);
	return ok;
}


/*!	"compute, as app_server now" is only about the repair with the Mesa that has it, and
	Vulkan does not tell the number of a package.
*/
static void
say_mesa()
{
	DIR* packages = opendir("/boot/system/packages");
	if (packages == NULL)
		return;
	while (dirent* entry = readdir(packages)) {
		int version[4];
		if (sscanf(entry->d_name, "mesa_anv-%d.%d.%d-%d", &version[0], &version[1],
				&version[2], &version[3]) != 4)
			continue;
		// the first package with haiku-anv-outside-write.patch
		const int first[4] = { 26, 3, 2, 17 };
		int i = 0;
		while (i < 3 && version[i] == first[i])
			i++;
		sHasRepair = version[i] >= first[i];
		say("Mesa: %s, %s the repair\n", entry->d_name,
			sHasRepair ? "with" : "WITHOUT");
	}
	closedir(packages);
}


static bool
prepare()
{
	say_mesa();
	char path[B_PATH_NAME_LENGTH];
	char driver[64];
	if (r5_gpu_render_node(path, sizeof(path), driver, sizeof(driver)) != 0
		|| (sNode = open(path, O_RDWR | O_CLOEXEC)) < 0) {
		say("no card that programs can use\n");
		return false;
	}
	r5_gpu_ctx context = make<r5_gpu_ctx>(1);
	uint32 family;
	if (ioctl(sNode, R5_GPU_CTX_CREATE, &context, sizeof(context)) != 0) {
		say("no context: %s\n", strerror(errno));
		return false;
	}
	return open_device(&family) && make_no_image() && make_pipeline(family)
		&& warm_up();
}


static bool
make_pictures()
{
	for (uint32 i = 0; i < kPictures; i++) {
		if (!make_source(&sSources[i]))
			return false;
		fill(sSources[i].bits, i);
	}
	for (uint32 i = 0; i < kScreens; i++) {
		if (!make_picture(true, &sScreens[i]))
			return false;
	}
	return make_picture(false, &sBack) && make_picture(true, &sPlain);
}


static bool
measure(bigtime_t end)
{
	look("what app_server showed", 0);
	if (!find_right_numbers()) {
		if (sScreen.isLost)
			return false;
		say("not of the pipe, then of the picture alone\n");
		sCrcOf = R5_SCREEN_TEST_OF_PLANE;
		if (!find_right_numbers())
			return false;
	}
	// The three in turns, and each turn another one first: what changes while the test
	// runs, a card that gets warm for example, is the same for all three then.
	bool all = true;
	bool goesOn = true;
	for (int turn = 0; turn < kMany / kTurn && goesOn; turn++) {
		for (int i = 0; i < kManyTrials && goesOn; i++) {
			Trial& trial = sTrials[(turn + i) % kManyTrials];
			if (system_time() > end) {
				say("%s: no time left\n", trial.name);
				all = false;
				continue;
			}
			all &= try_with_entries(trial, kTurn, &goesOn);
			goesOn = goesOn && !sScreen.isLost;
		}
		if (turn == 0 && goesOn)
			look("a picture of this test, after that", sScreens[0].number);
	}
	for (uint32 i = kManyTrials; i < B_COUNT_OF(sTrials) && goesOn; i++) {
		if (system_time() > end) {
			say("%s: no time left\n", sTrials[i].name);
			all = false;
			continue;
		}
		all &= try_with_entries(sTrials[i], kFew, &goesOn);
		goesOn = goesOn && !sScreen.isLost;
	}
	if (!sScreen.isLost)
		look("at the end", sScreens[0].number);
	return all && goesOn && !sScreen.isLost;
}


static bool
hold()
{
	sScreen.isLost = false;
	const bigtime_t limit = system_time() + kHoldLimit;
	while (!sScreen.Do(R5_SCREEN_TEST_HOLD, "hold")) {
		// app_server shows nothing yet
		if (system_time() > limit)
			return false;
		snooze(1000000);
	}
	return true;
}


/*!	Only the card sleeps, and the computer stays on: R5 on a USB disk cannot sleep
	(#5941). After each time the test takes the screen for a moment, which shows two
	pictures of app_server through the card.
*/
static bool
test_sleep()
{
	uint32 good = 0;
	for (uint32 i = 0; i < kSleeps; i++) {
		const bool idle = i % 2 == 0;
		sScreen.ask.index = kSleepSeconds;
		sScreen.ask.source = idle ? R5_SCREEN_TEST_OF_IDLE : R5_SCREEN_TEST_OF_S3;
		const bool slept = sScreen.Do(R5_SCREEN_TEST_SLEEP, "sleep");
		say("%s: %s, down in %u ms, up in %u ms\n", idle ? "S0ix" : "S3 steps",
			slept ? "good" : "FAILED", sScreen.ask.first, sScreen.ask.crc);
		snooze(3000000);
		const bool shows = hold()
			&& sScreen.Do(R5_SCREEN_TEST_GIVE_BACK, "give back");
		say("the screen afterwards: %s\n", shows ? "good" : "FAILED");
		if (!slept || !shows)
			break;
		good++;
		fflush(sLog);
		fsync(fileno(sLog));
		snooze(5000000);
	}
	say("ANSWER: the card slept and woke up %u of %u times\n", good, kSleeps);
	return good == kSleeps;
}


static bool
is_set(const char* setting)
{
	FILE* file = fopen(kSettings, "r");
	if (file == NULL)
		return false;
	char line[256];
	bool wanted = false;
	while (fgets(line, sizeof(line), file) != NULL)
		wanted |= strncmp(line, setting, strlen(setting)) == 0;
	fclose(file);
	return wanted;
}


static bool
has_deskbar()
{
	team_info info;
	int32 cookie = 0;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (strstr(info.args, "/Deskbar") != NULL)
			return true;
	}
	return false;
}


/*!	The driver comes with app_server, after this job; and a desktop that still starts
	uses the card too.
*/
static bool
wait_for_desktop()
{
	bigtime_t limit = system_time() + kNodeLimit;
	while (access("/dev/" R5_SCREEN_TEST_NODE, F_OK) != 0) {
		if (system_time() > limit) {
			say("no " R5_SCREEN_TEST_NODE ": the driver did not start\n");
			return false;
		}
		snooze(1000000);
	}
	limit = system_time() + kDesktopLimit;
	while (!has_deskbar()) {
		if (system_time() > limit) {
			say("nobody signed in, the test goes on without a desktop\n");
			break;
		}
		snooze(1000000);
	}
	snooze(kQuietTime);
	return true;
}


int
main(int argc, char** argv)
{
	// BRoster takes a program without a file type for a document, and adds its path
	// behind the arguments of the launch job.
	if (argc < 2) {
		fprintf(stderr, "usage: r5-screen-test <log file>\n");
		return 2;
	}
	if (!is_set("gpu_screen_test true"))
		return 0;

	sLog = fopen(argv[1], "w");
	if (sLog == NULL)
		return 1;
	const bool sleeps = is_set("gpu_screen_sleep true");
	say("r5-screen-test, %s\n", sleeps ? "the card sleeps" : "issue 5649");
	bool ok = wait_for_desktop();
	if (ok && !sScreen.Open()) {
		say("cannot open the node: %s\n", strerror(errno));
		ok = false;
	}
	const bigtime_t begin = system_time();
	if (sleeps)
		ok = ok && test_sleep();
	else
		ok = ok && prepare() && hold();
	const bigtime_t start = sleeps ? begin : system_time();
	if (ok && !sleeps) {
		// The driver gives the screen back when this ends, also when that is here.
		alarm(kMostSeconds);
		sWidth = sScreen.ask.width;
		sHeight = sScreen.ask.height;
		sBytesPerRow = sScreen.ask.bytes_per_row;
		say("screen: %ux%u, %u bytes per row\n", sWidth, sHeight, sBytesPerRow);
		ok = make_pictures() && measure(start + kLastWay);
		if (sScreen.isLost && !sTrials[kNow].IsDone()) {
			say("app_server took the screen back; once more\n");
			for (uint32 i = 0; i < B_COUNT_OF(sTrials); i++) {
				Trial& trial = sTrials[i];
				trial.tried = trial.flashes = trial.restless = trial.backWrong = 0;
				memset(trial.right, 0, sizeof(trial.right));
			}
			ok = hold() && measure(start + kLastWay);
		}
		sScreen.Do(R5_SCREEN_TEST_GIVE_BACK, "give back");
	}
	if (!sleeps)
		conclude();
	say("%s after %.1f s\n", ok ? "done" : "NOT DONE",
		(system_time() - start) / 1000000.0);
	fsync(fileno(sLog));
	fclose(sLog);
	return ok ? 0 : 1;
}
