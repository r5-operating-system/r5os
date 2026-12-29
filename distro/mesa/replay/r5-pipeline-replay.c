/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Compiles the graphics pipelines app_server wrote on R5
 * (distro/app_server/skia/PipelineDump.cpp, format in README.md) with a
 * Vulkan driver loaded directly, without the Vulkan loader, and prints the
 * time of each. Made for Mesa's ANV on Linux with the intel_noop drm-shim
 * (scripts/anv-replay-wsl.sh), so the same SPIR-V and state are compiled
 * as on the X1 Carbon, without Intel hardware.
 *
 * usage: r5-pipeline-replay <driver.so> <run folder>
 */

#define _GNU_SOURCE
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>


#define MAX_STAGES 8
#define MAX_SPEC 64
#define MAX_BINDINGS 32
#define MAX_ATTRIBUTES 32
#define MAX_BLEND 8
#define MAX_DYNAMIC 96
#define MAX_SETS 8
#define MAX_SET_BINDINGS 64
#define MAX_SAMPLERS 64
#define MAX_PUSH 8
#define MAX_RP_ATTACHMENTS 16
#define MAX_SUBPASSES 4
#define MAX_REFS 16
#define MAX_DEPENDENCIES 16
#define MAX_VIEWPORTS 4
#define MAX_FEATURE_STRUCTS 32
#define MAX_EXTENSIONS 128


typedef PFN_vkVoidFunction (VKAPI_PTR *icd_proc)(VkInstance, const char*);
typedef VkResult (VKAPI_PTR *icd_negotiate)(uint32_t*);


static icd_proc sIcdProc;
static PFN_vkGetDeviceProcAddr sDeviceProc;
static PFN_vkCreateShaderModule sCreateShaderModule;
static PFN_vkDestroyShaderModule sDestroyShaderModule;
static PFN_vkCreateDescriptorSetLayout sCreateSetLayout;
static PFN_vkDestroyDescriptorSetLayout sDestroySetLayout;
static PFN_vkCreatePipelineLayout sCreateLayout;
static PFN_vkDestroyPipelineLayout sDestroyLayout;
static PFN_vkCreateRenderPass sCreateRenderPass;
static PFN_vkDestroyRenderPass sDestroyRenderPass;
static PFN_vkCreateSampler sCreateSampler;
static PFN_vkDestroySampler sDestroySampler;
static PFN_vkCreateGraphicsPipelines sCreatePipelines;
static PFN_vkDestroyPipeline sDestroyPipeline;


static void
die(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	fprintf(stderr, "r5-pipeline-replay: ");
	vfprintf(stderr, format, args);
	fprintf(stderr, "\n");
	va_end(args);
	exit(1);
}


static double
now_ms(clockid_t clock)
{
	struct timespec time;
	clock_gettime(clock, &time);
	return time.tv_sec * 1000.0 + time.tv_nsec / 1000000.0;
}


static char*
read_text(const char* path, size_t* _size)
{
	FILE* file = fopen(path, "rb");
	if (file == NULL)
		return NULL;
	fseek(file, 0, SEEK_END);
	long size = ftell(file);
	fseek(file, 0, SEEK_SET);
	char* data = malloc(size + 1);
	if (data == NULL || fread(data, 1, size, file) != (size_t)size) {
		fclose(file);
		free(data);
		return NULL;
	}
	fclose(file);
	data[size] = '\0';
	if (_size != NULL)
		*_size = size;
	return data;
}


static int
hex_bytes(const char* text, uint8_t* out, size_t size)
{
	if (strcmp(text, "-") == 0)
		return size == 0 ? 0 : -1;
	if (strlen(text) != size * 2)
		return -1;
	for (size_t i = 0; i < size; i++) {
		unsigned value;
		if (sscanf(text + 2 * i, "%2x", &value) != 1)
			return -1;
		out[i] = (uint8_t)value;
	}
	return 0;
}


//	#pragma mark - the device


typedef struct feature_struct {
	VkStructureType type;
	size_t size;
	uint8_t bytes[1024];
} feature_struct;


typedef struct device_dump {
	uint32_t vendor, device, driver, api;
	char name[256];
	char extensions[MAX_EXTENSIONS][128];
	int extensionCount;
	VkBool32 core[64];
	int coreCount;
	feature_struct structs[MAX_FEATURE_STRUCTS];
	int structCount;
	int unknownStructs;
} device_dump;


static void
read_device(const char* folder, device_dump* dump)
{
	char path[4096];
	snprintf(path, sizeof(path), "%s/device.txt", folder);
	char* text = read_text(path, NULL);
	if (text == NULL)
		die("no %s", path);
	memset(dump, 0, sizeof(*dump));
	char* save = NULL;
	for (char* line = strtok_r(text, "\n", &save); line != NULL;
			line = strtok_r(NULL, "\n", &save)) {
		if (sscanf(line, "device %x %x %x %x", &dump->vendor, &dump->device,
				&dump->driver, &dump->api) == 4)
			continue;
		if (strncmp(line, "name ", 5) == 0) {
			snprintf(dump->name, sizeof(dump->name), "%s", line + 5);
		} else if (strncmp(line, "extension ", 10) == 0
				&& dump->extensionCount < MAX_EXTENSIONS) {
			snprintf(dump->extensions[dump->extensionCount++], 128, "%s",
				line + 10);
		} else if (strncmp(line, "features ", 9) == 0) {
			char* cursor = line + 9;
			int count = (int)strtol(cursor, &cursor, 10);
			for (int i = 0; i < count && i < 64; i++)
				dump->core[i] = (VkBool32)strtoul(cursor, &cursor, 10);
			dump->coreCount = count < 64 ? count : 64;
		} else if (strncmp(line, "feature_struct ", 15) == 0
				&& dump->structCount < MAX_FEATURE_STRUCTS) {
			feature_struct* item = &dump->structs[dump->structCount];
			unsigned type;
			size_t size;
			char hex[2100];
			if (sscanf(line, "feature_struct %u %zu %2099s", &type, &size,
					hex) == 3 && size <= sizeof(item->bytes)
				&& hex_bytes(hex, item->bytes, size) == 0) {
				item->type = (VkStructureType)type;
				item->size = size;
				dump->structCount++;
			}
		} else if (strncmp(line, "feature_unknown ", 16) == 0)
			dump->unknownStructs++;
	}
	free(text);
}


typedef struct device_state {
	VkInstance instance;
	VkPhysicalDevice physical;
	VkDevice device;
} device_state;


#define INSTANCE_PROC(instance, name) \
	((PFN_##name)sIcdProc(instance, #name))
#define DEVICE_PROC(device, name) \
	((PFN_##name)sDeviceProc(device, #name))


// The header of every features struct: sType and pNext, then VkBool32s.
typedef struct feature_header {
	VkStructureType sType;
	void* pNext;
} feature_header;


static void
make_device(const char* driverPath, const device_dump* dump,
	device_state* state)
{
	void* driver = dlopen(driverPath, RTLD_NOW | RTLD_LOCAL);
	if (driver == NULL)
		die("dlopen %s: %s", driverPath, dlerror());
	icd_negotiate negotiate = (icd_negotiate)dlsym(driver,
		"vk_icdNegotiateLoaderICDInterfaceVersion");
	if (negotiate != NULL) {
		uint32_t version = 5;
		negotiate(&version);
	}
	sIcdProc = (icd_proc)dlsym(driver, "vk_icdGetInstanceProcAddr");
	if (sIcdProc == NULL)
		die("%s has no vk_icdGetInstanceProcAddr", driverPath);

	VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
	app.pApplicationName = "r5-pipeline-replay";
	app.apiVersion = dump->api != 0 ? dump->api : VK_API_VERSION_1_3;
	VkInstanceCreateInfo instanceInfo
		= { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	instanceInfo.pApplicationInfo = &app;
	PFN_vkCreateInstance createInstance = INSTANCE_PROC(NULL,
		vkCreateInstance);
	if (createInstance == NULL
		|| createInstance(&instanceInfo, NULL, &state->instance)
			!= VK_SUCCESS)
		die("no Vulkan instance");

	uint32_t count = 1;
	VkResult result = INSTANCE_PROC(state->instance,
		vkEnumeratePhysicalDevices)(state->instance, &count,
			&state->physical);
	if ((result != VK_SUCCESS && result != VK_INCOMPLETE) || count == 0)
		die("no physical device (is the drm-shim preloaded?)");
	VkPhysicalDeviceProperties properties;
	INSTANCE_PROC(state->instance, vkGetPhysicalDeviceProperties)(
		state->physical, &properties);
	printf("device: %s %#x (R5 dump: %s %#x), driver %#x (R5 dump %#x)\n",
		properties.deviceName, properties.deviceID, dump->name, dump->device,
		properties.driverVersion, dump->driver);
	if (properties.deviceID != dump->device)
		printf("warning: not the device of the dump\n");

	// the extensions of the dump that this driver has
	uint32_t available = 0;
	PFN_vkEnumerateDeviceExtensionProperties enumerate = INSTANCE_PROC(
		state->instance, vkEnumerateDeviceExtensionProperties);
	enumerate(state->physical, NULL, &available, NULL);
	VkExtensionProperties* list = calloc(available + 1, sizeof(*list));
	enumerate(state->physical, NULL, &available, list);
	const char* enabled[MAX_EXTENSIONS];
	uint32_t enabledCount = 0;
	for (int i = 0; i < dump->extensionCount; i++) {
		bool found = false;
		for (uint32_t n = 0; n < available && !found; n++)
			found = strcmp(list[n].extensionName, dump->extensions[i]) == 0;
		if (found)
			enabled[enabledCount++] = dump->extensions[i];
		else
			printf("warning: extension %s missing here\n", dump->extensions[i]);
	}
	free(list);

	// The features of the dump, each also asked of this driver: one it
	// lacks is turned off and named.
	VkPhysicalDeviceFeatures2 wanted
		= { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	VkPhysicalDeviceFeatures2 has
		= { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
	void* wantedStructs[MAX_FEATURE_STRUCTS];
	void* hasStructs[MAX_FEATURE_STRUCTS];
	void** wantedNext = &wanted.pNext;
	void** hasNext = &has.pNext;
	for (int i = 0; i < dump->structCount; i++) {
		size_t size = sizeof(feature_header) + dump->structs[i].size;
		feature_header* w = calloc(1, size);
		feature_header* h = calloc(1, size);
		w->sType = h->sType = dump->structs[i].type;
		memcpy(w + 1, dump->structs[i].bytes, dump->structs[i].size);
		*wantedNext = w;
		wantedNext = &w->pNext;
		*hasNext = h;
		hasNext = &h->pNext;
		wantedStructs[i] = w;
		hasStructs[i] = h;
	}
	INSTANCE_PROC(state->instance, vkGetPhysicalDeviceFeatures2)(
		state->physical, &has);
	memcpy(&wanted.features, dump->core,
		sizeof(VkBool32) * (size_t)dump->coreCount);
	VkBool32* w = (VkBool32*)&wanted.features;
	VkBool32* h = (VkBool32*)&has.features;
	for (size_t i = 0; i < sizeof(wanted.features) / sizeof(VkBool32); i++) {
		if (w[i] && !h[i]) {
			printf("warning: core feature %zu missing here\n", i);
			w[i] = VK_FALSE;
		}
	}
	for (int s = 0; s < dump->structCount; s++) {
		VkBool32* ws = (VkBool32*)((feature_header*)wantedStructs[s] + 1);
		VkBool32* hs = (VkBool32*)((feature_header*)hasStructs[s] + 1);
		for (size_t i = 0; i < dump->structs[s].size / sizeof(VkBool32);
				i++) {
			if (ws[i] && !hs[i]) {
				printf("warning: feature %zu of struct %u missing here\n", i,
					(unsigned)dump->structs[s].type);
				ws[i] = VK_FALSE;
			}
		}
	}
	if (dump->unknownStructs > 0) {
		printf("warning: %d features structs of the dump not known\n",
			dump->unknownStructs);
	}

	float priority = 1.0f;
	VkDeviceQueueCreateInfo queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
	queue.queueFamilyIndex = 0;
	queue.queueCount = 1;
	queue.pQueuePriorities = &priority;
	VkDeviceCreateInfo deviceInfo = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
	deviceInfo.pNext = &wanted;
	deviceInfo.queueCreateInfoCount = 1;
	deviceInfo.pQueueCreateInfos = &queue;
	deviceInfo.enabledExtensionCount = enabledCount;
	deviceInfo.ppEnabledExtensionNames = enabled;
	result = INSTANCE_PROC(state->instance, vkCreateDevice)(state->physical,
		&deviceInfo, NULL, &state->device);
	if (result != VK_SUCCESS)
		die("vkCreateDevice: %d", (int)result);

	sDeviceProc = INSTANCE_PROC(state->instance, vkGetDeviceProcAddr);
	VkDevice d = state->device;
	sCreateShaderModule = DEVICE_PROC(d, vkCreateShaderModule);
	sDestroyShaderModule = DEVICE_PROC(d, vkDestroyShaderModule);
	sCreateSetLayout = DEVICE_PROC(d, vkCreateDescriptorSetLayout);
	sDestroySetLayout = DEVICE_PROC(d, vkDestroyDescriptorSetLayout);
	sCreateLayout = DEVICE_PROC(d, vkCreatePipelineLayout);
	sDestroyLayout = DEVICE_PROC(d, vkDestroyPipelineLayout);
	sCreateRenderPass = DEVICE_PROC(d, vkCreateRenderPass);
	sDestroyRenderPass = DEVICE_PROC(d, vkDestroyRenderPass);
	sCreateSampler = DEVICE_PROC(d, vkCreateSampler);
	sDestroySampler = DEVICE_PROC(d, vkDestroySampler);
	sCreatePipelines = DEVICE_PROC(d, vkCreateGraphicsPipelines);
	sDestroyPipeline = DEVICE_PROC(d, vkDestroyPipeline);
}


//	#pragma mark - one pipeline


typedef struct set_dump {
	bool present;
	VkDescriptorSetLayoutCreateFlags flags;
	VkDescriptorSetLayoutBinding bindings[MAX_SET_BINDINGS];
	uint32_t bindingCount;
	VkSampler samplers[MAX_SET_BINDINGS][MAX_SAMPLERS];
	VkDescriptorSetLayout layout;
} set_dump;


typedef struct pipeline_dump {
	double r5Wall, r5Cpu, r5Kernel;
	int warnings;
	bool broken;

	VkPipelineCreateFlags flags;
	VkPipelineShaderStageCreateInfo stages[MAX_STAGES];
	VkShaderModule modules[MAX_STAGES];
	char names[MAX_STAGES][64];
	VkSpecializationInfo spec[MAX_STAGES];
	VkSpecializationMapEntry specEntries[MAX_STAGES][MAX_SPEC];
	uint8_t specData[MAX_STAGES][1024];
	uint32_t stageCount;

	bool hasVertexInput;
	VkPipelineVertexInputStateCreateInfo vertexInput;
	VkVertexInputBindingDescription viBindings[MAX_BINDINGS];
	VkVertexInputAttributeDescription viAttributes[MAX_ATTRIBUTES];
	bool hasInputAssembly;
	VkPipelineInputAssemblyStateCreateInfo inputAssembly;
	bool hasTessellation;
	VkPipelineTessellationStateCreateInfo tessellation;
	bool hasViewport;
	VkPipelineViewportStateCreateInfo viewport;
	VkViewport viewports[MAX_VIEWPORTS];
	VkRect2D scissors[MAX_VIEWPORTS];
	uint32_t viewportValues, scissorValues;
	bool hasRasterization;
	VkPipelineRasterizationStateCreateInfo rasterization;
	bool hasMultisample;
	VkPipelineMultisampleStateCreateInfo multisample;
	VkSampleMask sampleMask[2];
	bool hasDepthStencil;
	VkPipelineDepthStencilStateCreateInfo depthStencil;
	bool hasColorBlend;
	VkPipelineColorBlendStateCreateInfo colorBlend;
	VkPipelineColorBlendAttachmentState blend[MAX_BLEND];
	bool hasDynamic;
	VkPipelineDynamicStateCreateInfo dynamic;
	VkDynamicState dynamicStates[MAX_DYNAMIC];

	set_dump sets[MAX_SETS];
	uint32_t setCount;
	VkPipelineLayoutCreateFlags layoutFlags;
	VkPushConstantRange push[MAX_PUSH];
	uint32_t pushCount;
	bool hasLayout;

	bool hasRenderPass;
	VkAttachmentDescription rpAttachments[MAX_RP_ATTACHMENTS];
	uint32_t rpAttachmentCount;
	VkSubpassDescription subpasses[MAX_SUBPASSES];
	VkAttachmentReference inputs[MAX_SUBPASSES][MAX_REFS];
	VkAttachmentReference colors[MAX_SUBPASSES][MAX_REFS];
	VkAttachmentReference resolves[MAX_SUBPASSES][MAX_REFS];
	VkAttachmentReference depth[MAX_SUBPASSES];
	uint32_t preserve[MAX_SUBPASSES][MAX_REFS];
	uint32_t subpassCount;
	VkSubpassDependency dependencies[MAX_DEPENDENCIES];
	uint32_t dependencyCount;
	uint32_t subpass;

	bool hasRendering;
	VkPipelineRenderingCreateInfo rendering;
	VkFormat renderingFormats[MAX_REFS];
	bool hasLocations;
	VkRenderingAttachmentLocationInfo locations;
	uint32_t locationValues[MAX_REFS];
	bool hasInputIndices;
	VkRenderingInputAttachmentIndexInfo inputIndices;
	uint32_t inputIndexValues[MAX_REFS];
	uint32_t depthInputIndex, stencilInputIndex;
} pipeline_dump;


static void
warn(pipeline_dump* p, const char* file, const char* format, ...)
{
	va_list args;
	va_start(args, format);
	printf("  %s: ", file);
	vprintf(format, args);
	printf("\n");
	va_end(args);
	p->warnings++;
}


static int
stage_index(pipeline_dump* p, unsigned bit)
{
	for (uint32_t i = 0; i < p->stageCount; i++) {
		if ((unsigned)p->stages[i].stage == bit)
			return (int)i;
	}
	return -1;
}


static set_dump*
set_at(pipeline_dump* p, unsigned set)
{
	if (set >= MAX_SETS)
		return NULL;
	if (set + 1 > p->setCount)
		p->setCount = set + 1;
	p->sets[set].present = true;
	return &p->sets[set];
}


static VkSampler
make_sampler(VkDevice device, char* fields)
{
	unsigned v[12];
	char bias[64], aniso[64], minLod[64], maxLod[64];
	if (sscanf(fields, "%u %u %u %u %u %u %u %63s %u %63s %u %u %63s %63s %u %u",
			&v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], bias, &v[7],
			aniso, &v[8], &v[9], minLod, maxLod, &v[10], &v[11]) != 16)
		return VK_NULL_HANDLE;
	VkSamplerCreateInfo info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
	info.flags = v[0];
	info.magFilter = (VkFilter)v[1];
	info.minFilter = (VkFilter)v[2];
	info.mipmapMode = (VkSamplerMipmapMode)v[3];
	info.addressModeU = (VkSamplerAddressMode)v[4];
	info.addressModeV = (VkSamplerAddressMode)v[5];
	info.addressModeW = (VkSamplerAddressMode)v[6];
	info.mipLodBias = strtof(bias, NULL);
	info.anisotropyEnable = v[7];
	info.maxAnisotropy = strtof(aniso, NULL);
	info.compareEnable = v[8];
	info.compareOp = (VkCompareOp)v[9];
	info.minLod = strtof(minLod, NULL);
	info.maxLod = strtof(maxLod, NULL);
	info.borderColor = (VkBorderColor)v[10];
	info.unnormalizedCoordinates = v[11];
	VkSampler sampler = VK_NULL_HANDLE;
	if (sCreateSampler(device, &info, NULL, &sampler) != VK_SUCCESS)
		return VK_NULL_HANDLE;
	return sampler;
}


static bool
read_pipeline(VkDevice device, const char* folder, const char* file,
	pipeline_dump* p)
{
	char path[4096];
	snprintf(path, sizeof(path), "%s/%s", folder, file);
	char* text = read_text(path, NULL);
	if (text == NULL) {
		printf("  %s: cannot read\n", file);
		return false;
	}
	memset(p, 0, sizeof(*p));
	char* save = NULL;
	for (char* line = strtok_r(text, "\n", &save); line != NULL;
			line = strtok_r(NULL, "\n", &save)) {
		char word[64] = "";
		sscanf(line, "%63s", word);
		unsigned a, b, c, d, e, f, g, h, i;
		char s1[64], s2[64], s3[64], s4[64], s5[64], s6[64];

		if (strcmp(word, "r5_time") == 0) {
			long long wall, cpu, kernel;
			if (sscanf(line, "r5_time %lld %lld %lld", &wall, &cpu, &kernel)
					== 3) {
				p->r5Wall = wall / 1000.0;
				p->r5Cpu = cpu / 1000.0;
				p->r5Kernel = kernel / 1000.0;
			}
		} else if (strcmp(word, "flags") == 0) {
			if (sscanf(line, "flags %u", &a) == 1)
				p->flags = a;
		} else if (strcmp(word, "stage") == 0) {
			char name[64], spv[256];
			size_t words;
			if (p->stageCount >= MAX_STAGES)
				continue;
			int fields = sscanf(line, "stage %u %u %63s %255s %zu", &a, &b,
				name, spv, &words);
			if (fields < 4 || strcmp(spv, "module_unknown") == 0
				|| strcmp(spv, "write_failed") == 0 || fields != 5) {
				warn(p, file, "stage %#x has no SPIR-V (%s)", a, spv);
				p->broken = true;
				continue;
			}
			char spvPath[4096];
			snprintf(spvPath, sizeof(spvPath), "%s/%s", folder, spv);
			size_t size = 0;
			char* code = read_text(spvPath, &size);
			if (code == NULL || size != words * 4) {
				warn(p, file, "%s missing or short", spv);
				free(code);
				p->broken = true;
				continue;
			}
			VkShaderModuleCreateInfo moduleInfo
				= { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
			moduleInfo.codeSize = size;
			moduleInfo.pCode = (const uint32_t*)code;
			uint32_t index = p->stageCount;
			VkResult result = sCreateShaderModule(device, &moduleInfo, NULL,
				&p->modules[index]);
			free(code);
			if (result != VK_SUCCESS) {
				warn(p, file, "vkCreateShaderModule %d", (int)result);
				p->broken = true;
				continue;
			}
			snprintf(p->names[index], sizeof(p->names[index]), "%s", name);
			VkPipelineShaderStageCreateInfo* stage = &p->stages[index];
			stage->sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
			stage->flags = b;
			stage->stage = (VkShaderStageFlagBits)a;
			stage->module = p->modules[index];
			stage->pName = p->names[index];
			p->stageCount++;
		} else if (strcmp(word, "spec") == 0) {
			size_t size;
			char hex[2100];
			if (sscanf(line, "spec %u %zu %2099s", &a, &size, hex) != 3)
				continue;
			int index = stage_index(p, a);
			if (index < 0 || size > sizeof(p->specData[0])
				|| hex_bytes(hex, p->specData[index], size) != 0) {
				warn(p, file, "bad spec line");
				p->broken = true;
				continue;
			}
			p->spec[index].dataSize = size;
			p->spec[index].pData = p->specData[index];
			p->spec[index].pMapEntries = p->specEntries[index];
			p->stages[index].pSpecializationInfo = &p->spec[index];
		} else if (strcmp(word, "spec_entry") == 0) {
			size_t size;
			if (sscanf(line, "spec_entry %u %u %u %zu", &a, &b, &c, &size) != 4)
				continue;
			int index = stage_index(p, a);
			if (index < 0 || p->spec[index].mapEntryCount >= MAX_SPEC)
				continue;
			VkSpecializationMapEntry* entry
				= &p->specEntries[index][p->spec[index].mapEntryCount++];
			entry->constantID = b;
			entry->offset = c;
			entry->size = size;
		} else if (strcmp(word, "vertex_input") == 0) {
			p->hasVertexInput = true;
			p->vertexInput.sType
				= VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
			p->vertexInput.pVertexBindingDescriptions = p->viBindings;
			p->vertexInput.pVertexAttributeDescriptions = p->viAttributes;
		} else if (strcmp(word, "vi_binding") == 0) {
			if (sscanf(line, "vi_binding %u %u %u", &a, &b, &c) == 3
				&& p->vertexInput.vertexBindingDescriptionCount
					< MAX_BINDINGS) {
				VkVertexInputBindingDescription* x = &p->viBindings[
					p->vertexInput.vertexBindingDescriptionCount++];
				x->binding = a;
				x->stride = b;
				x->inputRate = (VkVertexInputRate)c;
			}
		} else if (strcmp(word, "vi_attribute") == 0) {
			if (sscanf(line, "vi_attribute %u %u %u %u", &a, &b, &c, &d) == 4
				&& p->vertexInput.vertexAttributeDescriptionCount
					< MAX_ATTRIBUTES) {
				VkVertexInputAttributeDescription* x = &p->viAttributes[
					p->vertexInput.vertexAttributeDescriptionCount++];
				x->location = a;
				x->binding = b;
				x->format = (VkFormat)c;
				x->offset = d;
			}
		} else if (strcmp(word, "input_assembly") == 0) {
			if (sscanf(line, "input_assembly %u %u", &a, &b) == 2) {
				p->hasInputAssembly = true;
				p->inputAssembly.sType
					= VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
				p->inputAssembly.topology = (VkPrimitiveTopology)a;
				p->inputAssembly.primitiveRestartEnable = b;
			}
		} else if (strcmp(word, "tessellation") == 0) {
			if (sscanf(line, "tessellation %u", &a) == 1) {
				p->hasTessellation = true;
				p->tessellation.sType
					= VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO;
				p->tessellation.patchControlPoints = a;
			}
		} else if (strcmp(word, "viewport_state") == 0) {
			if (sscanf(line, "viewport_state %u %u", &a, &b) == 2) {
				p->hasViewport = true;
				p->viewport.sType
					= VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
				p->viewport.viewportCount = a;
				p->viewport.scissorCount = b;
			}
		} else if (strcmp(word, "viewport") == 0) {
			if (sscanf(line, "viewport %63s %63s %63s %63s %63s %63s", s1, s2,
					s3, s4, s5, s6) == 6 && p->viewportValues < MAX_VIEWPORTS) {
				VkViewport* v = &p->viewports[p->viewportValues++];
				v->x = strtof(s1, NULL);
				v->y = strtof(s2, NULL);
				v->width = strtof(s3, NULL);
				v->height = strtof(s4, NULL);
				v->minDepth = strtof(s5, NULL);
				v->maxDepth = strtof(s6, NULL);
				p->viewport.pViewports = p->viewports;
			}
		} else if (strcmp(word, "scissor") == 0) {
			int x, y;
			if (sscanf(line, "scissor %d %d %u %u", &x, &y, &a, &b) == 4
				&& p->scissorValues < MAX_VIEWPORTS) {
				VkRect2D* r = &p->scissors[p->scissorValues++];
				r->offset.x = x;
				r->offset.y = y;
				r->extent.width = a;
				r->extent.height = b;
				p->viewport.pScissors = p->scissors;
			}
		} else if (strcmp(word, "rasterization") == 0) {
			if (sscanf(line, "rasterization %u %u %u %u %u %u %63s %63s %63s"
					" %63s", &a, &b, &c, &d, &e, &f, s1, s2, s3, s4) == 10) {
				p->hasRasterization = true;
				VkPipelineRasterizationStateCreateInfo* r = &p->rasterization;
				r->sType
					= VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
				r->depthClampEnable = a;
				r->rasterizerDiscardEnable = b;
				r->polygonMode = (VkPolygonMode)c;
				r->cullMode = d;
				r->frontFace = (VkFrontFace)e;
				r->depthBiasEnable = f;
				r->depthBiasConstantFactor = strtof(s1, NULL);
				r->depthBiasClamp = strtof(s2, NULL);
				r->depthBiasSlopeFactor = strtof(s3, NULL);
				r->lineWidth = strtof(s4, NULL);
			}
		} else if (strcmp(word, "multisample") == 0) {
			if (sscanf(line, "multisample %u %u %63s %63s %u %u", &a, &b, s1,
					s2, &c, &d) == 6) {
				p->hasMultisample = true;
				VkPipelineMultisampleStateCreateInfo* m = &p->multisample;
				m->sType
					= VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
				m->rasterizationSamples = (VkSampleCountFlagBits)a;
				m->sampleShadingEnable = b;
				m->minSampleShading = strtof(s1, NULL);
				if (strcmp(s2, "-") != 0) {
					char* cursor = s2;
					for (int n = 0; n < 2 && *cursor != '\0'; n++) {
						p->sampleMask[n] = (VkSampleMask)strtoul(cursor,
							&cursor, 16);
						if (*cursor == ',')
							cursor++;
					}
					m->pSampleMask = p->sampleMask;
				}
				m->alphaToCoverageEnable = c;
				m->alphaToOneEnable = d;
			}
		} else if (strcmp(word, "depth_stencil") == 0) {
			if (sscanf(line, "depth_stencil %u %u %u %u %u %u %63s %63s", &a,
					&b, &c, &d, &e, &f, s1, s2) == 8) {
				p->hasDepthStencil = true;
				VkPipelineDepthStencilStateCreateInfo* x = &p->depthStencil;
				x->sType
					= VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
				x->flags = a;
				x->depthTestEnable = b;
				x->depthWriteEnable = c;
				x->depthCompareOp = (VkCompareOp)d;
				x->depthBoundsTestEnable = e;
				x->stencilTestEnable = f;
				x->minDepthBounds = strtof(s1, NULL);
				x->maxDepthBounds = strtof(s2, NULL);
			}
		} else if (strcmp(word, "stencil") == 0) {
			int face;
			if (sscanf(line, "stencil %d %u %u %u %u %u %u %u", &face, &a, &b,
					&c, &d, &e, &f, &g) == 8) {
				VkStencilOpState* s = face == 0 ? &p->depthStencil.front
					: &p->depthStencil.back;
				s->failOp = (VkStencilOp)a;
				s->passOp = (VkStencilOp)b;
				s->depthFailOp = (VkStencilOp)c;
				s->compareOp = (VkCompareOp)d;
				s->compareMask = e;
				s->writeMask = f;
				s->reference = g;
			}
		} else if (strcmp(word, "color_blend") == 0) {
			if (sscanf(line, "color_blend %u %u %u %63s %63s %63s %63s", &a,
					&b, &c, s1, s2, s3, s4) == 7) {
				p->hasColorBlend = true;
				VkPipelineColorBlendStateCreateInfo* x = &p->colorBlend;
				x->sType
					= VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
				x->flags = a;
				x->logicOpEnable = b;
				x->logicOp = (VkLogicOp)c;
				x->blendConstants[0] = strtof(s1, NULL);
				x->blendConstants[1] = strtof(s2, NULL);
				x->blendConstants[2] = strtof(s3, NULL);
				x->blendConstants[3] = strtof(s4, NULL);
				x->pAttachments = p->blend;
			}
		} else if (strcmp(word, "blend_attachment") == 0) {
			if (sscanf(line, "blend_attachment %u %u %u %u %u %u %u %u", &a,
					&b, &c, &d, &e, &f, &g, &h) == 8
				&& p->colorBlend.attachmentCount < MAX_BLEND) {
				VkPipelineColorBlendAttachmentState* x
					= &p->blend[p->colorBlend.attachmentCount++];
				x->blendEnable = a;
				x->srcColorBlendFactor = (VkBlendFactor)b;
				x->dstColorBlendFactor = (VkBlendFactor)c;
				x->colorBlendOp = (VkBlendOp)d;
				x->srcAlphaBlendFactor = (VkBlendFactor)e;
				x->dstAlphaBlendFactor = (VkBlendFactor)f;
				x->alphaBlendOp = (VkBlendOp)g;
				x->colorWriteMask = h;
			}
		} else if (strcmp(word, "blend_attachments_dynamic") == 0) {
			if (sscanf(line, "blend_attachments_dynamic %u", &a) == 1) {
				p->colorBlend.attachmentCount = a;
				p->colorBlend.pAttachments = NULL;
			}
		} else if (strcmp(word, "dynamic") == 0) {
			char* cursor = line + strlen("dynamic");
			uint32_t count = (uint32_t)strtoul(cursor, &cursor, 10);
			p->hasDynamic = true;
			p->dynamic.sType
				= VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
			p->dynamic.pDynamicStates = p->dynamicStates;
			for (uint32_t n = 0; n < count && n < MAX_DYNAMIC; n++) {
				p->dynamicStates[p->dynamic.dynamicStateCount++]
					= (VkDynamicState)strtoul(cursor, &cursor, 10);
			}
		} else if (strcmp(word, "layout") == 0) {
			if (sscanf(line, "layout %u %u", &a, &b) == 2) {
				p->hasLayout = true;
				p->layoutFlags = a;
				if (b > p->setCount && b <= MAX_SETS)
					p->setCount = b;
			}
		} else if (strcmp(word, "set_flags") == 0) {
			if (sscanf(line, "set_flags %u %u", &a, &b) == 2) {
				set_dump* set = set_at(p, a);
				if (set != NULL)
					set->flags = b;
			}
		} else if (strcmp(word, "set_null") == 0) {
			// an empty slot of the layout: an empty set layout below
			if (sscanf(line, "set_null %u", &a) == 1)
				set_at(p, a);
		} else if (strcmp(word, "binding") == 0) {
			if (sscanf(line, "binding %u %u %u %u %u %u", &a, &b, &c, &d, &e,
					&f) != 6)
				continue;
			set_dump* set = set_at(p, a);
			if (set == NULL || set->bindingCount >= MAX_SET_BINDINGS)
				continue;
			VkDescriptorSetLayoutBinding* x
				= &set->bindings[set->bindingCount];
			x->binding = b;
			x->descriptorType = (VkDescriptorType)c;
			x->descriptorCount = d;
			x->stageFlags = e;
			if (f != 0) {
				if (d > MAX_SAMPLERS) {
					warn(p, file, "too many immutable samplers");
					p->broken = true;
				}
				x->pImmutableSamplers = set->samplers[set->bindingCount];
			}
			set->bindingCount++;
		} else if (strcmp(word, "sampler") == 0) {
			int used = 0;
			if (sscanf(line, "sampler %u %u %u %n", &a, &b, &c, &used) != 3
				|| a >= MAX_SETS || c >= MAX_SAMPLERS)
				continue;
			set_dump* set = &p->sets[a];
			for (uint32_t n = 0; n < set->bindingCount; n++) {
				if (set->bindings[n].binding != b)
					continue;
				if (strstr(line + used, "chained") != NULL) {
					warn(p, file, "sampler with a chained struct (YCbCr?)"
						" made without it");
				}
				set->samplers[n][c] = make_sampler(device, line + used);
				if (set->samplers[n][c] == VK_NULL_HANDLE) {
					warn(p, file, "immutable sampler not made");
					p->broken = true;
				}
			}
		} else if (strcmp(word, "push") == 0) {
			if (sscanf(line, "push %u %u %u", &a, &b, &c) == 3
				&& p->pushCount < MAX_PUSH) {
				VkPushConstantRange* x = &p->push[p->pushCount++];
				x->stageFlags = a;
				x->offset = b;
				x->size = c;
			}
		} else if (strcmp(word, "render_pass") == 0) {
			p->hasRenderPass = true;
		} else if (strcmp(word, "render_pass_2") == 0) {
			warn(p, file, "made with vkCreateRenderPass2; replayed as a"
				" first-version pass");
		} else if (strcmp(word, "rp_attachment") == 0) {
			if (sscanf(line, "rp_attachment %u %u %u %u %u %u %u %u %u", &a,
					&b, &c, &d, &e, &f, &g, &h, &i) == 9
				&& p->rpAttachmentCount < MAX_RP_ATTACHMENTS) {
				VkAttachmentDescription* x
					= &p->rpAttachments[p->rpAttachmentCount++];
				x->flags = a;
				x->format = (VkFormat)b;
				x->samples = (VkSampleCountFlagBits)c;
				x->loadOp = (VkAttachmentLoadOp)d;
				x->storeOp = (VkAttachmentStoreOp)e;
				x->stencilLoadOp = (VkAttachmentLoadOp)f;
				x->stencilStoreOp = (VkAttachmentStoreOp)g;
				x->initialLayout = (VkImageLayout)h;
				x->finalLayout = (VkImageLayout)i;
			}
		} else if (strcmp(word, "rp_subpass") == 0) {
			if (sscanf(line, "rp_subpass %u %u %u", &a, &b, &c) == 3
				&& a < MAX_SUBPASSES) {
				VkSubpassDescription* x = &p->subpasses[a];
				x->flags = b;
				x->pipelineBindPoint = (VkPipelineBindPoint)c;
				x->pInputAttachments = p->inputs[a];
				x->pColorAttachments = p->colors[a];
				x->pPreserveAttachments = p->preserve[a];
				if (a + 1 > p->subpassCount)
					p->subpassCount = a + 1;
			}
		} else if (strcmp(word, "rp_input") == 0
			|| strcmp(word, "rp_color") == 0
			|| strcmp(word, "rp_resolve") == 0
			|| strcmp(word, "rp_depth") == 0) {
			if (sscanf(line, "%*s %u %u %u", &a, &b, &c) != 3
				|| a >= MAX_SUBPASSES)
				continue;
			VkSubpassDescription* x = &p->subpasses[a];
			VkAttachmentReference reference = { b, (VkImageLayout)c };
			if (strcmp(word, "rp_input") == 0
				&& x->inputAttachmentCount < MAX_REFS)
				p->inputs[a][x->inputAttachmentCount++] = reference;
			else if (strcmp(word, "rp_color") == 0
				&& x->colorAttachmentCount < MAX_REFS)
				p->colors[a][x->colorAttachmentCount++] = reference;
			else if (strcmp(word, "rp_resolve") == 0) {
				// one per colour attachment, after its colour line
				uint32_t n = x->colorAttachmentCount;
				if (n > 0) {
					p->resolves[a][n - 1] = reference;
					x->pResolveAttachments = p->resolves[a];
				}
			} else if (strcmp(word, "rp_depth") == 0) {
				p->depth[a] = reference;
				x->pDepthStencilAttachment = &p->depth[a];
			}
		} else if (strcmp(word, "rp_preserve") == 0) {
			if (sscanf(line, "rp_preserve %u %u", &a, &b) == 2
				&& a < MAX_SUBPASSES
				&& p->subpasses[a].preserveAttachmentCount < MAX_REFS) {
				p->preserve[a][p->subpasses[a].preserveAttachmentCount++] = b;
			}
		} else if (strcmp(word, "rp_dependency") == 0) {
			if (sscanf(line, "rp_dependency %u %u %u %u %u %u %u", &a, &b, &c,
					&d, &e, &f, &g) == 7
				&& p->dependencyCount < MAX_DEPENDENCIES) {
				VkSubpassDependency* x
					= &p->dependencies[p->dependencyCount++];
				x->srcSubpass = a;
				x->dstSubpass = b;
				x->srcStageMask = c;
				x->dstStageMask = d;
				x->srcAccessMask = e;
				x->dstAccessMask = f;
				x->dependencyFlags = g;
			}
		} else if (strcmp(word, "rp_view_mask") == 0) {
			warn(p, file, "a subpass view mask is left out");
		} else if (strcmp(word, "subpass") == 0) {
			if (sscanf(line, "subpass %u", &a) == 1)
				p->subpass = a;
		} else if (strcmp(word, "rendering") == 0) {
			char* cursor = line + strlen("rendering");
			p->hasRendering = true;
			p->rendering.sType
				= VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
			p->rendering.viewMask = (uint32_t)strtoul(cursor, &cursor, 10);
			p->rendering.depthAttachmentFormat
				= (VkFormat)strtoul(cursor, &cursor, 10);
			p->rendering.stencilAttachmentFormat
				= (VkFormat)strtoul(cursor, &cursor, 10);
			uint32_t count = (uint32_t)strtoul(cursor, &cursor, 10);
			for (uint32_t n = 0; n < count && n < MAX_REFS; n++) {
				p->renderingFormats[n]
					= (VkFormat)strtoul(cursor, &cursor, 10);
			}
			p->rendering.colorAttachmentCount = count < MAX_REFS
				? count : MAX_REFS;
			p->rendering.pColorAttachmentFormats = p->renderingFormats;
		} else if (strcmp(word, "attachment_locations") == 0) {
			char* cursor = line + strlen("attachment_locations");
			uint32_t count = (uint32_t)strtoul(cursor, &cursor, 10);
			p->hasLocations = true;
			p->locations.sType
				= VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_LOCATION_INFO;
			for (uint32_t n = 0; n < count && n < MAX_REFS; n++)
				p->locationValues[n] = (uint32_t)strtoul(cursor, &cursor, 10);
			p->locations.colorAttachmentCount = count < MAX_REFS
				? count : MAX_REFS;
			p->locations.pColorAttachmentLocations = count > 0
				? p->locationValues : NULL;
		} else if (strcmp(word, "input_indices") == 0) {
			char* cursor = line + strlen("input_indices");
			uint32_t count = (uint32_t)strtoul(cursor, &cursor, 10);
			long depthIndex = strtol(cursor, &cursor, 10);
			long stencilIndex = strtol(cursor, &cursor, 10);
			p->hasInputIndices = true;
			p->inputIndices.sType
				= VK_STRUCTURE_TYPE_RENDERING_INPUT_ATTACHMENT_INDEX_INFO;
			for (uint32_t n = 0; n < count && n < MAX_REFS; n++) {
				p->inputIndexValues[n]
					= (uint32_t)strtoul(cursor, &cursor, 10);
			}
			p->inputIndices.colorAttachmentCount = count < MAX_REFS
				? count : MAX_REFS;
			p->inputIndices.pColorAttachmentInputIndices = count > 0
				? p->inputIndexValues : NULL;
			p->depthInputIndex = (uint32_t)depthIndex;
			p->stencilInputIndex = (uint32_t)stencilIndex;
			p->inputIndices.pDepthInputAttachmentIndex = depthIndex >= 0
				? &p->depthInputIndex : NULL;
			p->inputIndices.pStencilInputAttachmentIndex = stencilIndex >= 0
				? &p->stencilInputIndex : NULL;
		} else if (strcmp(word, "next") == 0) {
			warn(p, file, "left out: %s", line + 5);
		} else if (strcmp(word, "layout_unknown") == 0
			|| strcmp(word, "render_pass_unknown") == 0
			|| strcmp(word, "set_unknown") == 0) {
			warn(p, file, "%s: R5 did not see it made", word);
			p->broken = true;
		}
	}
	free(text);
	return !p->broken;
}


static void
free_pipeline(VkDevice device, pipeline_dump* p)
{
	for (uint32_t i = 0; i < MAX_STAGES; i++) {
		if (p->modules[i] != VK_NULL_HANDLE)
			sDestroyShaderModule(device, p->modules[i], NULL);
	}
	for (uint32_t s = 0; s < MAX_SETS; s++) {
		set_dump* set = &p->sets[s];
		if (set->layout != VK_NULL_HANDLE)
			sDestroySetLayout(device, set->layout, NULL);
		for (uint32_t b = 0; b < MAX_SET_BINDINGS; b++) {
			for (uint32_t n = 0; n < MAX_SAMPLERS; n++) {
				if (set->samplers[b][n] != VK_NULL_HANDLE)
					sDestroySampler(device, set->samplers[b][n], NULL);
			}
		}
	}
}


typedef struct totals {
	int pipelines, failed;
	double r5Wall, wall, cpu;
} totals;


static void
replay(VkDevice device, const char* folder, const char* file, totals* sum)
{
	pipeline_dump* p = calloc(1, sizeof(*p));
	if (p == NULL)
		die("out of memory");
	if (!read_pipeline(device, folder, file, p)) {
		printf("%s: skipped\n", file);
		free_pipeline(device, p);
		free(p);
		sum->failed++;
		return;
	}

	VkDescriptorSetLayout setLayouts[MAX_SETS];
	for (uint32_t s = 0; s < p->setCount; s++) {
		VkDescriptorSetLayoutCreateInfo info
			= { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
		info.flags = p->sets[s].flags;
		info.bindingCount = p->sets[s].bindingCount;
		info.pBindings = p->sets[s].bindings;
		if (sCreateSetLayout(device, &info, NULL, &p->sets[s].layout)
				!= VK_SUCCESS)
			die("%s: vkCreateDescriptorSetLayout", file);
		setLayouts[s] = p->sets[s].layout;
	}
	VkPipelineLayout layout = VK_NULL_HANDLE;
	VkPipelineLayoutCreateInfo layoutInfo
		= { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
	layoutInfo.flags = p->layoutFlags;
	layoutInfo.setLayoutCount = p->setCount;
	layoutInfo.pSetLayouts = setLayouts;
	layoutInfo.pushConstantRangeCount = p->pushCount;
	layoutInfo.pPushConstantRanges = p->push;
	if (sCreateLayout(device, &layoutInfo, NULL, &layout) != VK_SUCCESS)
		die("%s: vkCreatePipelineLayout", file);

	VkRenderPass pass = VK_NULL_HANDLE;
	if (p->hasRenderPass) {
		VkRenderPassCreateInfo info
			= { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
		info.attachmentCount = p->rpAttachmentCount;
		info.pAttachments = p->rpAttachments;
		info.subpassCount = p->subpassCount;
		info.pSubpasses = p->subpasses;
		info.dependencyCount = p->dependencyCount;
		info.pDependencies = p->dependencies;
		if (sCreateRenderPass(device, &info, NULL, &pass) != VK_SUCCESS)
			die("%s: vkCreateRenderPass", file);
	}

	VkPipelineCreationFeedback total = { 0 };
	VkPipelineCreationFeedback stages[MAX_STAGES];
	memset(stages, 0, sizeof(stages));
	VkPipelineCreationFeedbackCreateInfo feedback
		= { VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO };
	feedback.pPipelineCreationFeedback = &total;
	feedback.pipelineStageCreationFeedbackCount = p->stageCount;
	feedback.pPipelineStageCreationFeedbacks = stages;
	const void* next = &feedback;
	if (p->hasRendering) {
		p->rendering.pNext = next;
		next = &p->rendering;
	}
	if (p->hasLocations) {
		p->locations.pNext = next;
		next = &p->locations;
	}
	if (p->hasInputIndices) {
		p->inputIndices.pNext = next;
		next = &p->inputIndices;
	}

	VkGraphicsPipelineCreateInfo info
		= { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
	info.pNext = next;
	info.flags = p->flags;
	info.stageCount = p->stageCount;
	info.pStages = p->stages;
	info.pVertexInputState = p->hasVertexInput ? &p->vertexInput : NULL;
	info.pInputAssemblyState = p->hasInputAssembly ? &p->inputAssembly : NULL;
	info.pTessellationState = p->hasTessellation ? &p->tessellation : NULL;
	info.pViewportState = p->hasViewport ? &p->viewport : NULL;
	info.pRasterizationState = p->hasRasterization ? &p->rasterization
		: NULL;
	info.pMultisampleState = p->hasMultisample ? &p->multisample : NULL;
	info.pDepthStencilState = p->hasDepthStencil ? &p->depthStencil : NULL;
	info.pColorBlendState = p->hasColorBlend ? &p->colorBlend : NULL;
	info.pDynamicState = p->hasDynamic ? &p->dynamic : NULL;
	info.layout = layout;
	info.renderPass = pass;
	info.subpass = p->subpass;
	info.basePipelineIndex = -1;

	VkPipeline pipeline = VK_NULL_HANDLE;
	double wallStart = now_ms(CLOCK_MONOTONIC);
	double cpuStart = now_ms(CLOCK_THREAD_CPUTIME_ID);
	VkResult result = sCreatePipelines(device, VK_NULL_HANDLE, 1, &info,
		NULL, &pipeline);
	double cpu = now_ms(CLOCK_THREAD_CPUTIME_ID) - cpuStart;
	double wall = now_ms(CLOCK_MONOTONIC) - wallStart;

	printf("%s: %s %.1f ms (cpu %.1f ms); R5 %.1f ms (cpu %.1f, kernel %.1f);"
		" stages", file, result == VK_SUCCESS ? "linux" : "FAILED", wall, cpu,
		p->r5Wall, p->r5Cpu, p->r5Kernel);
	for (uint32_t s = 0; s < p->stageCount; s++) {
		printf(" %#x:%.1f ms", (unsigned)p->stages[s].stage,
			(stages[s].flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT) != 0
				? stages[s].duration / 1e6 : 0.0);
	}
	printf("%s\n", p->warnings > 0 ? " (see the warnings above)" : "");
	if (result == VK_SUCCESS) {
		sum->pipelines++;
		sum->wall += wall;
		sum->cpu += cpu;
		sum->r5Wall += p->r5Wall;
		sDestroyPipeline(device, pipeline, NULL);
	} else
		sum->failed++;

	if (pass != VK_NULL_HANDLE)
		sDestroyRenderPass(device, pass, NULL);
	sDestroyLayout(device, layout, NULL);
	free_pipeline(device, p);
	free(p);
}


static int
compare_names(const struct dirent** a, const struct dirent** b)
{
	return strverscmp((*a)->d_name, (*b)->d_name);
}


static int
is_pipeline(const struct dirent* entry)
{
	size_t length = strlen(entry->d_name);
	return strncmp(entry->d_name, "pipeline-", 9) == 0 && length > 4
		&& strcmp(entry->d_name + length - 4, ".txt") == 0;
}


int
main(int argc, char** argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: %s <driver.so> <run folder>\n", argv[0]);
		return 2;
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	device_dump* dump = calloc(1, sizeof(*dump));
	if (dump == NULL)
		die("out of memory");
	read_device(argv[2], dump);
	device_state state;
	memset(&state, 0, sizeof(state));
	make_device(argv[1], dump, &state);

	struct dirent** entries = NULL;
	int count = scandir(argv[2], &entries, is_pipeline, compare_names);
	if (count < 0)
		die("cannot list %s: %s", argv[2], strerror(errno));
	totals sum = { 0 };
	for (int i = 0; i < count; i++) {
		replay(state.device, argv[2], entries[i]->d_name, &sum);
		free(entries[i]);
	}
	free(entries);
	printf("total: %d pipelines, linux %.1f ms (cpu %.1f ms), R5 %.1f ms;"
		" %d skipped or failed\n", sum.pipelines, sum.wall, sum.cpu,
		sum.r5Wall, sum.failed);
	INSTANCE_PROC(state.instance, vkDestroyDevice)(state.device, NULL);
	INSTANCE_PROC(state.instance, vkDestroyInstance)(state.instance, NULL);
	free(dump);
	return sum.failed > 0 ? 1 : 0;
}
