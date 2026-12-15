/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PipelineDump.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>

#include <map>
#include <string>
#include <vector>


namespace PipelineDump {


static const char* kRoot = "/boot/system/var/log/r5-gpu";
static const char* kPipelines = "/boot/system/var/log/r5-gpu/pipelines";
// at most this many pipelines per boot: a cold start had about 50
static const int32 kMaxPipelines = 96;

static int32 sEnabled = 0;
static pthread_mutex_t sLock = PTHREAD_MUTEX_INITIALIZER;
static std::map<uint64, std::vector<uint32> > sModules;
static std::map<uint64, std::string> sSetLayouts;
static std::map<uint64, std::string> sLayouts;
static std::map<uint64, std::string> sRenderPasses;
static std::map<uint64, std::string> sSamplers;
static std::string sDevice;
static char sRun[256];
static int32 sWritten = 0;

static PFN_vkCreateShaderModule sCreateShaderModule;
static PFN_vkDestroyShaderModule sDestroyShaderModule;
static PFN_vkCreateDescriptorSetLayout sCreateSetLayout;
static PFN_vkDestroyDescriptorSetLayout sDestroySetLayout;
static PFN_vkCreatePipelineLayout sCreateLayout;
static PFN_vkDestroyPipelineLayout sDestroyLayout;
static PFN_vkCreateRenderPass sCreateRenderPass;
static PFN_vkCreateRenderPass2 sCreateRenderPass2;
static PFN_vkDestroyRenderPass sDestroyRenderPass;
static PFN_vkCreateSampler sCreateSampler;
static PFN_vkDestroySampler sDestroySampler;


class Locker {
public:
	Locker() { pthread_mutex_lock(&sLock); }
	~Locker() { pthread_mutex_unlock(&sLock); }
};


// a non-dispatchable handle, a pointer on 64-bit
template<typename Handle>
static uint64
key(Handle handle)
{
	return (uint64)(uintptr_t)handle;
}


static void
add(std::string& text, const char* format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	text += line;
}


// a float exactly, as C's %a
static std::string
exact(float value)
{
	char text[64];
	snprintf(text, sizeof(text), "%a", (double)value);
	return text;
}


// the pNext chain of a struct the dump does not follow: its sTypes, so the
// replay says what it left out
static void
add_next(std::string& text, const char* where, const void* next)
{
	for (const VkBaseInStructure* item = (const VkBaseInStructure*)next;
			item != NULL; item = item->pNext) {
		add(text, "next %s %u\n", where, (unsigned)item->sType);
	}
}


//	#pragma mark - kept state


static std::string
sampler_text(const VkSamplerCreateInfo& info)
{
	std::string text;
	add(text, "%u %u %u %u %u %u %u %s %u %s %u %u %s %s %u %u",
		(unsigned)info.flags, (unsigned)info.magFilter,
		(unsigned)info.minFilter, (unsigned)info.mipmapMode,
		(unsigned)info.addressModeU, (unsigned)info.addressModeV,
		(unsigned)info.addressModeW, exact(info.mipLodBias).c_str(),
		(unsigned)info.anisotropyEnable, exact(info.maxAnisotropy).c_str(),
		(unsigned)info.compareEnable, (unsigned)info.compareOp,
		exact(info.minLod).c_str(), exact(info.maxLod).c_str(),
		(unsigned)info.borderColor, (unsigned)info.unnormalizedCoordinates);
	return text;
}


static VKAPI_ATTR VkResult VKAPI_CALL
create_shader_module(VkDevice device, const VkShaderModuleCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkShaderModule* module)
{
	VkResult result = sCreateShaderModule(device, info, allocator, module);
	if (result == VK_SUCCESS && info->pCode != NULL) {
		std::vector<uint32> code(info->pCode,
			info->pCode + info->codeSize / sizeof(uint32));
		Locker locker;
		sModules[key(*module)].swap(code);
	}
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
destroy_shader_module(VkDevice device, VkShaderModule module,
	const VkAllocationCallbacks* allocator)
{
	{
		Locker locker;
		sModules.erase(key(module));
	}
	sDestroyShaderModule(device, module, allocator);
}


static VKAPI_ATTR VkResult VKAPI_CALL
create_sampler(VkDevice device, const VkSamplerCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkSampler* sampler)
{
	VkResult result = sCreateSampler(device, info, allocator, sampler);
	if (result == VK_SUCCESS) {
		std::string text = sampler_text(*info);
		// a YCbCr conversion, for one, is in the chain
		if (info->pNext != NULL)
			text += " chained";
		Locker locker;
		sSamplers[key(*sampler)] = text;
	}
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
destroy_sampler(VkDevice device, VkSampler sampler,
	const VkAllocationCallbacks* allocator)
{
	{
		Locker locker;
		sSamplers.erase(key(sampler));
	}
	sDestroySampler(device, sampler, allocator);
}


static VKAPI_ATTR VkResult VKAPI_CALL
create_set_layout(VkDevice device,
	const VkDescriptorSetLayoutCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkDescriptorSetLayout* layout)
{
	VkResult result = sCreateSetLayout(device, info, allocator, layout);
	if (result != VK_SUCCESS)
		return result;
	Locker locker;
	// "%s" is the set's index, filled in by the pipeline layout
	std::string text;
	add(text, "set_flags %%u %u\n", (unsigned)info->flags);
	add_next(text, "set_layout", info->pNext);
	for (uint32 i = 0; i < info->bindingCount; i++) {
		const VkDescriptorSetLayoutBinding& binding = info->pBindings[i];
		bool immutable = binding.pImmutableSamplers != NULL;
		add(text, "binding %%u %u %u %u %u %u\n", binding.binding,
			(unsigned)binding.descriptorType, binding.descriptorCount,
			(unsigned)binding.stageFlags, immutable ? 1u : 0u);
		for (uint32 s = 0; immutable && s < binding.descriptorCount; s++) {
			std::map<uint64, std::string>::iterator found
				= sSamplers.find(key(binding.pImmutableSamplers[s]));
			add(text, "sampler %%u %u %u %s\n", binding.binding, s,
				found != sSamplers.end() ? found->second.c_str() : "unknown");
		}
	}
	sSetLayouts[key(*layout)] = text;
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
destroy_set_layout(VkDevice device, VkDescriptorSetLayout layout,
	const VkAllocationCallbacks* allocator)
{
	{
		Locker locker;
		sSetLayouts.erase(key(layout));
	}
	sDestroySetLayout(device, layout, allocator);
}


// The set layout's lines with the set's index put in.
static void
add_set(std::string& text, uint32 set, const std::string& lines)
{
	size_t start = 0;
	while (start < lines.size()) {
		size_t end = lines.find('\n', start);
		if (end == std::string::npos)
			end = lines.size();
		std::string line = lines.substr(start, end - start);
		size_t mark = line.find("%u");
		if (mark != std::string::npos) {
			char index[16];
			snprintf(index, sizeof(index), "%u", set);
			line.replace(mark, 2, index);
		}
		text += line;
		text += '\n';
		start = end + 1;
	}
}


static VKAPI_ATTR VkResult VKAPI_CALL
create_layout(VkDevice device, const VkPipelineLayoutCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkPipelineLayout* layout)
{
	VkResult result = sCreateLayout(device, info, allocator, layout);
	if (result != VK_SUCCESS)
		return result;
	Locker locker;
	std::string text;
	add(text, "layout %u %u\n", (unsigned)info->flags, info->setLayoutCount);
	add_next(text, "layout", info->pNext);
	for (uint32 i = 0; i < info->setLayoutCount; i++) {
		std::map<uint64, std::string>::iterator found
			= sSetLayouts.find(key(info->pSetLayouts[i]));
		if (info->pSetLayouts[i] == VK_NULL_HANDLE)
			add(text, "set_null %u\n", i);
		else if (found == sSetLayouts.end())
			add(text, "set_unknown %u\n", i);
		else
			add_set(text, i, found->second);
	}
	for (uint32 i = 0; i < info->pushConstantRangeCount; i++) {
		const VkPushConstantRange& range = info->pPushConstantRanges[i];
		add(text, "push %u %u %u\n", (unsigned)range.stageFlags, range.offset,
			range.size);
	}
	sLayouts[key(*layout)] = text;
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
destroy_layout(VkDevice device, VkPipelineLayout layout,
	const VkAllocationCallbacks* allocator)
{
	{
		Locker locker;
		sLayouts.erase(key(layout));
	}
	sDestroyLayout(device, layout, allocator);
}


static void
add_attachment(std::string& text, const VkAttachmentDescription& a)
{
	add(text, "rp_attachment %u %u %u %u %u %u %u %u %u\n",
		(unsigned)a.flags, (unsigned)a.format, (unsigned)a.samples,
		(unsigned)a.loadOp, (unsigned)a.storeOp, (unsigned)a.stencilLoadOp,
		(unsigned)a.stencilStoreOp, (unsigned)a.initialLayout,
		(unsigned)a.finalLayout);
}


static void
add_reference(std::string& text, const char* kind, uint32 subpass,
	const VkAttachmentReference& reference)
{
	add(text, "%s %u %u %u\n", kind, subpass, reference.attachment,
		(unsigned)reference.layout);
}


static VKAPI_ATTR VkResult VKAPI_CALL
create_render_pass(VkDevice device, const VkRenderPassCreateInfo* info,
	const VkAllocationCallbacks* allocator, VkRenderPass* pass)
{
	VkResult result = sCreateRenderPass(device, info, allocator, pass);
	if (result != VK_SUCCESS)
		return result;
	std::string text;
	add(text, "render_pass %u\n", (unsigned)info->flags);
	add_next(text, "render_pass", info->pNext);
	for (uint32 i = 0; i < info->attachmentCount; i++)
		add_attachment(text, info->pAttachments[i]);
	for (uint32 i = 0; i < info->subpassCount; i++) {
		const VkSubpassDescription& s = info->pSubpasses[i];
		add(text, "rp_subpass %u %u %u\n", i, (unsigned)s.flags,
			(unsigned)s.pipelineBindPoint);
		for (uint32 n = 0; n < s.inputAttachmentCount; n++)
			add_reference(text, "rp_input", i, s.pInputAttachments[n]);
		for (uint32 n = 0; n < s.colorAttachmentCount; n++) {
			add_reference(text, "rp_color", i, s.pColorAttachments[n]);
			if (s.pResolveAttachments != NULL) {
				add_reference(text, "rp_resolve", i,
					s.pResolveAttachments[n]);
			}
		}
		if (s.pDepthStencilAttachment != NULL)
			add_reference(text, "rp_depth", i, *s.pDepthStencilAttachment);
		for (uint32 n = 0; n < s.preserveAttachmentCount; n++)
			add(text, "rp_preserve %u %u\n", i, s.pPreserveAttachments[n]);
	}
	for (uint32 i = 0; i < info->dependencyCount; i++) {
		const VkSubpassDependency& d = info->pDependencies[i];
		add(text, "rp_dependency %u %u %u %u %u %u %u\n", d.srcSubpass,
			d.dstSubpass, (unsigned)d.srcStageMask, (unsigned)d.dstStageMask,
			(unsigned)d.srcAccessMask, (unsigned)d.dstAccessMask,
			(unsigned)d.dependencyFlags);
	}
	Locker locker;
	sRenderPasses[key(*pass)] = text;
	return result;
}


// vkCreateRenderPass2: kept in the same lines as the first version; what
// only the second has (view masks, aspect masks, chained structs) is
// named, so the replay says it made a simpler pass
static VKAPI_ATTR VkResult VKAPI_CALL
create_render_pass2(VkDevice device, const VkRenderPassCreateInfo2* info,
	const VkAllocationCallbacks* allocator, VkRenderPass* pass)
{
	VkResult result = sCreateRenderPass2(device, info, allocator, pass);
	if (result != VK_SUCCESS)
		return result;
	std::string text;
	add(text, "render_pass %u\n", (unsigned)info->flags);
	add(text, "render_pass_2 %u\n", info->correlatedViewMaskCount);
	add_next(text, "render_pass", info->pNext);
	for (uint32 i = 0; i < info->attachmentCount; i++) {
		const VkAttachmentDescription2& a = info->pAttachments[i];
		VkAttachmentDescription one = { a.flags, a.format, a.samples,
			a.loadOp, a.storeOp, a.stencilLoadOp, a.stencilStoreOp,
			a.initialLayout, a.finalLayout };
		add_attachment(text, one);
		add_next(text, "rp_attachment", a.pNext);
	}
	for (uint32 i = 0; i < info->subpassCount; i++) {
		const VkSubpassDescription2& s = info->pSubpasses[i];
		add(text, "rp_subpass %u %u %u\n", i, (unsigned)s.flags,
			(unsigned)s.pipelineBindPoint);
		if (s.viewMask != 0)
			add(text, "rp_view_mask %u %u\n", i, s.viewMask);
		add_next(text, "rp_subpass", s.pNext);
		for (uint32 n = 0; n < s.inputAttachmentCount; n++) {
			VkAttachmentReference one = { s.pInputAttachments[n].attachment,
				s.pInputAttachments[n].layout };
			add_reference(text, "rp_input", i, one);
		}
		for (uint32 n = 0; n < s.colorAttachmentCount; n++) {
			VkAttachmentReference one = { s.pColorAttachments[n].attachment,
				s.pColorAttachments[n].layout };
			add_reference(text, "rp_color", i, one);
			if (s.pResolveAttachments != NULL) {
				VkAttachmentReference resolve = {
					s.pResolveAttachments[n].attachment,
					s.pResolveAttachments[n].layout };
				add_reference(text, "rp_resolve", i, resolve);
			}
		}
		if (s.pDepthStencilAttachment != NULL) {
			VkAttachmentReference one = {
				s.pDepthStencilAttachment->attachment,
				s.pDepthStencilAttachment->layout };
			add_reference(text, "rp_depth", i, one);
		}
		for (uint32 n = 0; n < s.preserveAttachmentCount; n++)
			add(text, "rp_preserve %u %u\n", i, s.pPreserveAttachments[n]);
	}
	for (uint32 i = 0; i < info->dependencyCount; i++) {
		const VkSubpassDependency2& d = info->pDependencies[i];
		add(text, "rp_dependency %u %u %u %u %u %u %u\n", d.srcSubpass,
			d.dstSubpass, (unsigned)d.srcStageMask, (unsigned)d.dstStageMask,
			(unsigned)d.srcAccessMask, (unsigned)d.dstAccessMask,
			(unsigned)d.dependencyFlags);
		add_next(text, "rp_dependency", d.pNext);
	}
	Locker locker;
	sRenderPasses[key(*pass)] = text;
	return result;
}


static VKAPI_ATTR void VKAPI_CALL
destroy_render_pass(VkDevice device, VkRenderPass pass,
	const VkAllocationCallbacks* allocator)
{
	{
		Locker locker;
		sRenderPasses.erase(key(pass));
	}
	sDestroyRenderPass(device, pass, allocator);
}


//	#pragma mark - writing


// The run's folder, made at the first pipeline: run-1, run-2, ... so the
// boots of one stick keep their own.
static bool
make_run()
{
	if (sRun[0] != '\0')
		return true;
	mkdir(kRoot, 0755);
	mkdir(kPipelines, 0755);
	for (int32 n = 1; n < 1000; n++) {
		char path[sizeof(sRun)];
		snprintf(path, sizeof(path), "%s/run-%" B_PRId32, kPipelines, n);
		if (mkdir(path, 0755) == 0) {
			strlcpy(sRun, path, sizeof(sRun));
			return true;
		}
		if (errno != EEXIST)
			break;
	}
	syslog(LOG_INFO, "app_server: gpu draw pipeline dump: no folder in %s"
		" (%s)\n", kPipelines, strerror(errno));
	return false;
}


static bool
write_file(const char* path, const void* data, size_t size)
{
	FILE* file = fopen(path, "wb");
	if (file == NULL)
		return false;
	bool ok = fwrite(data, 1, size, file) == size;
	return fclose(file) == 0 && ok;
}


static void
add_stage(std::string& text, int32 index, uint32 pipeline,
	const VkPipelineShaderStageCreateInfo& stage)
{
	std::map<uint64, std::vector<uint32> >::iterator found
		= sModules.find(key(stage.module));
	const uint32* code = NULL;
	size_t words = 0;
	if (found != sModules.end()) {
		code = found->second.data();
		words = found->second.size();
	}
	// VkShaderModuleCreateInfo in the chain instead of a module
	// (maintenance5)
	for (const VkBaseInStructure* item = (const VkBaseInStructure*)stage.pNext;
			item != NULL; item = item->pNext) {
		if (item->sType == VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO) {
			const VkShaderModuleCreateInfo* inline_
				= (const VkShaderModuleCreateInfo*)item;
			code = inline_->pCode;
			words = inline_->codeSize / sizeof(uint32);
		} else
			add(text, "next stage %u\n", (unsigned)item->sType);
	}
	char name[64];
	snprintf(name, sizeof(name), "pipeline-%" B_PRId32 "-%" B_PRIu32
		"-stage-%" B_PRIu32 ".spv", index, pipeline, (uint32)stage.stage);
	if (code == NULL) {
		add(text, "stage %u %u %s module_unknown\n", (unsigned)stage.stage,
			(unsigned)stage.flags, stage.pName);
	} else {
		char path[sizeof(sRun) + 64];
		snprintf(path, sizeof(path), "%s/%s", sRun, name);
		if (!write_file(path, code, words * sizeof(uint32)))
			add(text, "stage %u %u %s write_failed\n", (unsigned)stage.stage,
				(unsigned)stage.flags, stage.pName);
		else {
			add(text, "stage %u %u %s %s %zu\n", (unsigned)stage.stage,
				(unsigned)stage.flags, stage.pName, name, words);
		}
	}
	const VkSpecializationInfo* special = stage.pSpecializationInfo;
	if (special != NULL) {
		std::string data;
		for (size_t i = 0; i < special->dataSize; i++)
			add(data, "%02x", ((const uint8*)special->pData)[i]);
		add(text, "spec %u %zu %s\n", (unsigned)stage.stage,
			special->dataSize, special->dataSize > 0 ? data.c_str() : "-");
		for (uint32 i = 0; i < special->mapEntryCount; i++) {
			const VkSpecializationMapEntry& entry = special->pMapEntries[i];
			add(text, "spec_entry %u %u %u %zu\n", (unsigned)stage.stage,
				entry.constantID, entry.offset, entry.size);
		}
	}
}


static void
add_states(std::string& text, const VkGraphicsPipelineCreateInfo& info)
{
	if (const VkPipelineVertexInputStateCreateInfo* vi
			= info.pVertexInputState) {
		add(text, "vertex_input %u\n", (unsigned)vi->flags);
		add_next(text, "vertex_input", vi->pNext);
		for (uint32 i = 0; i < vi->vertexBindingDescriptionCount; i++) {
			const VkVertexInputBindingDescription& b
				= vi->pVertexBindingDescriptions[i];
			add(text, "vi_binding %u %u %u\n", b.binding, b.stride,
				(unsigned)b.inputRate);
		}
		for (uint32 i = 0; i < vi->vertexAttributeDescriptionCount; i++) {
			const VkVertexInputAttributeDescription& a
				= vi->pVertexAttributeDescriptions[i];
			add(text, "vi_attribute %u %u %u %u\n", a.location, a.binding,
				(unsigned)a.format, a.offset);
		}
	}
	if (const VkPipelineInputAssemblyStateCreateInfo* ia
			= info.pInputAssemblyState) {
		add(text, "input_assembly %u %u\n", (unsigned)ia->topology,
			(unsigned)ia->primitiveRestartEnable);
		add_next(text, "input_assembly", ia->pNext);
	}
	if (const VkPipelineTessellationStateCreateInfo* ts
			= info.pTessellationState) {
		add(text, "tessellation %u\n", ts->patchControlPoints);
		add_next(text, "tessellation", ts->pNext);
	}
	if (const VkPipelineViewportStateCreateInfo* vp = info.pViewportState) {
		add(text, "viewport_state %u %u\n", vp->viewportCount,
			vp->scissorCount);
		add_next(text, "viewport_state", vp->pNext);
		for (uint32 i = 0; vp->pViewports != NULL && i < vp->viewportCount;
				i++) {
			const VkViewport& v = vp->pViewports[i];
			add(text, "viewport %s %s %s %s %s %s\n", exact(v.x).c_str(),
				exact(v.y).c_str(), exact(v.width).c_str(),
				exact(v.height).c_str(), exact(v.minDepth).c_str(),
				exact(v.maxDepth).c_str());
		}
		for (uint32 i = 0; vp->pScissors != NULL && i < vp->scissorCount;
				i++) {
			const VkRect2D& r = vp->pScissors[i];
			add(text, "scissor %d %d %u %u\n", r.offset.x, r.offset.y,
				r.extent.width, r.extent.height);
		}
	}
	if (const VkPipelineRasterizationStateCreateInfo* rs
			= info.pRasterizationState) {
		add(text, "rasterization %u %u %u %u %u %u %s %s %s %s\n",
			(unsigned)rs->depthClampEnable,
			(unsigned)rs->rasterizerDiscardEnable,
			(unsigned)rs->polygonMode, (unsigned)rs->cullMode,
			(unsigned)rs->frontFace, (unsigned)rs->depthBiasEnable,
			exact(rs->depthBiasConstantFactor).c_str(),
			exact(rs->depthBiasClamp).c_str(),
			exact(rs->depthBiasSlopeFactor).c_str(),
			exact(rs->lineWidth).c_str());
		add_next(text, "rasterization", rs->pNext);
	}
	if (const VkPipelineMultisampleStateCreateInfo* ms
			= info.pMultisampleState) {
		// the mask has one word per 32 samples
		uint32 maskWords = ((uint32)ms->rasterizationSamples + 31) / 32;
		std::string mask = "-";
		if (ms->pSampleMask != NULL) {
			mask.clear();
			for (uint32 i = 0; i < maskWords; i++)
				add(mask, i == 0 ? "%x" : ",%x", ms->pSampleMask[i]);
		}
		add(text, "multisample %u %u %s %s %u %u\n",
			(unsigned)ms->rasterizationSamples,
			(unsigned)ms->sampleShadingEnable,
			exact(ms->minSampleShading).c_str(), mask.c_str(),
			(unsigned)ms->alphaToCoverageEnable,
			(unsigned)ms->alphaToOneEnable);
		add_next(text, "multisample", ms->pNext);
	}
	if (const VkPipelineDepthStencilStateCreateInfo* ds
			= info.pDepthStencilState) {
		add(text, "depth_stencil %u %u %u %u %u %u %s %s\n",
			(unsigned)ds->flags, (unsigned)ds->depthTestEnable,
			(unsigned)ds->depthWriteEnable, (unsigned)ds->depthCompareOp,
			(unsigned)ds->depthBoundsTestEnable,
			(unsigned)ds->stencilTestEnable,
			exact(ds->minDepthBounds).c_str(),
			exact(ds->maxDepthBounds).c_str());
		const VkStencilOpState* faces[2] = { &ds->front, &ds->back };
		for (int f = 0; f < 2; f++) {
			const VkStencilOpState& s = *faces[f];
			add(text, "stencil %d %u %u %u %u %u %u %u\n", f,
				(unsigned)s.failOp, (unsigned)s.passOp,
				(unsigned)s.depthFailOp, (unsigned)s.compareOp,
				s.compareMask, s.writeMask, s.reference);
		}
		add_next(text, "depth_stencil", ds->pNext);
	}
	if (const VkPipelineColorBlendStateCreateInfo* cb
			= info.pColorBlendState) {
		add(text, "color_blend %u %u %u %s %s %s %s\n", (unsigned)cb->flags,
			(unsigned)cb->logicOpEnable, (unsigned)cb->logicOp,
			exact(cb->blendConstants[0]).c_str(),
			exact(cb->blendConstants[1]).c_str(),
			exact(cb->blendConstants[2]).c_str(),
			exact(cb->blendConstants[3]).c_str());
		for (uint32 i = 0; cb->pAttachments != NULL && i < cb->attachmentCount;
				i++) {
			const VkPipelineColorBlendAttachmentState& a = cb->pAttachments[i];
			add(text, "blend_attachment %u %u %u %u %u %u %u %u\n",
				(unsigned)a.blendEnable, (unsigned)a.srcColorBlendFactor,
				(unsigned)a.dstColorBlendFactor, (unsigned)a.colorBlendOp,
				(unsigned)a.srcAlphaBlendFactor,
				(unsigned)a.dstAlphaBlendFactor, (unsigned)a.alphaBlendOp,
				(unsigned)a.colorWriteMask);
		}
		if (cb->pAttachments == NULL)
			add(text, "blend_attachments_dynamic %u\n", cb->attachmentCount);
		add_next(text, "color_blend", cb->pNext);
	}
	if (const VkPipelineDynamicStateCreateInfo* dyn = info.pDynamicState) {
		std::string states;
		for (uint32 i = 0; i < dyn->dynamicStateCount; i++)
			add(states, " %u", (unsigned)dyn->pDynamicStates[i]);
		add(text, "dynamic %u%s\n", dyn->dynamicStateCount, states.c_str());
		add_next(text, "dynamic", dyn->pNext);
	}
}


// The create info's own chain: dynamic rendering is followed, the rest
// is named.
static void
add_info_next(std::string& text, const void* next)
{
	for (const VkBaseInStructure* item = (const VkBaseInStructure*)next;
			item != NULL; item = item->pNext) {
		switch (item->sType) {
			case VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO:
			{
				const VkPipelineRenderingCreateInfo* r
					= (const VkPipelineRenderingCreateInfo*)item;
				std::string formats;
				for (uint32 i = 0; i < r->colorAttachmentCount; i++) {
					add(formats, " %u",
						(unsigned)r->pColorAttachmentFormats[i]);
				}
				add(text, "rendering %u %u %u %u%s\n", r->viewMask,
					(unsigned)r->depthAttachmentFormat,
					(unsigned)r->stencilAttachmentFormat,
					r->colorAttachmentCount, formats.c_str());
				break;
			}
			case VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_LOCATION_INFO:
			{
				const VkRenderingAttachmentLocationInfo* l
					= (const VkRenderingAttachmentLocationInfo*)item;
				std::string locations;
				for (uint32 i = 0; l->pColorAttachmentLocations != NULL
						&& i < l->colorAttachmentCount; i++) {
					add(locations, " %u", l->pColorAttachmentLocations[i]);
				}
				add(text, "attachment_locations %u%s\n",
					l->pColorAttachmentLocations != NULL
						? l->colorAttachmentCount : 0, locations.c_str());
				break;
			}
			case VK_STRUCTURE_TYPE_RENDERING_INPUT_ATTACHMENT_INDEX_INFO:
			{
				const VkRenderingInputAttachmentIndexInfo* x
					= (const VkRenderingInputAttachmentIndexInfo*)item;
				std::string indices;
				for (uint32 i = 0; x->pColorAttachmentInputIndices != NULL
						&& i < x->colorAttachmentCount; i++) {
					add(indices, " %u", x->pColorAttachmentInputIndices[i]);
				}
				add(text, "input_indices %u %d %d%s\n",
					x->pColorAttachmentInputIndices != NULL
						? x->colorAttachmentCount : 0,
					x->pDepthInputAttachmentIndex != NULL
						? (int)*x->pDepthInputAttachmentIndex : -1,
					x->pStencilInputAttachmentIndex != NULL
						? (int)*x->pStencilInputAttachmentIndex : -1,
					indices.c_str());
				break;
			}
			case VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO:
				// SkiaGpu.cpp's own
				break;
			default:
				add(text, "next pipeline %u\n", (unsigned)item->sType);
				break;
		}
	}
}


static void
write_device()
{
	if (sDevice.empty())
		return;
	char path[sizeof(sRun) + 16];
	snprintf(path, sizeof(path), "%s/device.txt", sRun);
	write_file(path, sDevice.data(), sDevice.size());
}


void
SetEnabled(bool enabled)
{
	atomic_set(&sEnabled, enabled ? 1 : 0);
}


bool
Enabled()
{
	return atomic_get(&sEnabled) != 0;
}


PFN_vkVoidFunction
Wrap(const char* name, PFN_vkVoidFunction function)
{
	if (!Enabled() || function == NULL)
		return function;
#define WRAP(vulkanName, raw, type, wrapper) \
	if (strcmp(name, vulkanName) == 0) { \
		raw = (type)function; \
		return (PFN_vkVoidFunction)wrapper; \
	}
	WRAP("vkCreateShaderModule", sCreateShaderModule, PFN_vkCreateShaderModule,
		create_shader_module)
	WRAP("vkDestroyShaderModule", sDestroyShaderModule,
		PFN_vkDestroyShaderModule, destroy_shader_module)
	WRAP("vkCreateDescriptorSetLayout", sCreateSetLayout,
		PFN_vkCreateDescriptorSetLayout, create_set_layout)
	WRAP("vkDestroyDescriptorSetLayout", sDestroySetLayout,
		PFN_vkDestroyDescriptorSetLayout, destroy_set_layout)
	WRAP("vkCreatePipelineLayout", sCreateLayout, PFN_vkCreatePipelineLayout,
		create_layout)
	WRAP("vkDestroyPipelineLayout", sDestroyLayout,
		PFN_vkDestroyPipelineLayout, destroy_layout)
	WRAP("vkCreateRenderPass", sCreateRenderPass, PFN_vkCreateRenderPass,
		create_render_pass)
	WRAP("vkCreateRenderPass2", sCreateRenderPass2, PFN_vkCreateRenderPass2,
		create_render_pass2)
	WRAP("vkCreateRenderPass2KHR", sCreateRenderPass2, PFN_vkCreateRenderPass2,
		create_render_pass2)
	WRAP("vkDestroyRenderPass", sDestroyRenderPass, PFN_vkDestroyRenderPass,
		destroy_render_pass)
	WRAP("vkCreateSampler", sCreateSampler, PFN_vkCreateSampler,
		create_sampler)
	WRAP("vkDestroySampler", sDestroySampler, PFN_vkDestroySampler,
		destroy_sampler)
#undef WRAP
	return function;
}


// The size of each features struct Skia may chain
// (skgpu::VulkanPreferredFeatures, Skia m158); another is only named.
static size_t
features_size(VkStructureType type)
{
	switch (type) {
#define SIZE(sType, structure) \
		case sType: return sizeof(structure);
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
			VkPhysicalDeviceVulkan11Features)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
			VkPhysicalDeviceVulkan12Features)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
			VkPhysicalDeviceVulkan13Features)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES,
			VkPhysicalDeviceVulkan14Features)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RASTERIZATION_ORDER_ATTACHMENT_ACCESS_FEATURES_EXT,
			VkPhysicalDeviceRasterizationOrderAttachmentAccessFeaturesEXT)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BLEND_OPERATION_ADVANCED_FEATURES_EXT,
			VkPhysicalDeviceBlendOperationAdvancedFeaturesEXT)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT,
			VkPhysicalDeviceExtendedDynamicStateFeaturesEXT)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT,
			VkPhysicalDeviceExtendedDynamicState2FeaturesEXT)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_INPUT_DYNAMIC_STATE_FEATURES_EXT,
			VkPhysicalDeviceVertexInputDynamicStateFeaturesEXT)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT,
			VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES,
			VkPhysicalDeviceSamplerYcbcrConversionFeatures)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RGBA10X6_FORMATS_FEATURES_EXT,
			VkPhysicalDeviceRGBA10X6FormatsFeaturesEXT)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES,
			VkPhysicalDeviceDynamicRenderingFeatures)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_LOCAL_READ_FEATURES,
			VkPhysicalDeviceDynamicRenderingLocalReadFeatures)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTISAMPLED_RENDER_TO_SINGLE_SAMPLED_FEATURES_EXT,
			VkPhysicalDeviceMultisampledRenderToSingleSampledFeaturesEXT)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_IMAGE_COPY_FEATURES,
			VkPhysicalDeviceHostImageCopyFeatures)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_PROTECTED_ACCESS_FEATURES,
			VkPhysicalDevicePipelineProtectedAccessFeatures)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_CREATION_CACHE_CONTROL_FEATURES,
			VkPhysicalDevicePipelineCreationCacheControlFeatures)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES,
			VkPhysicalDeviceSubgroupSizeControlFeatures)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_MAXIMAL_RECONVERGENCE_FEATURES_KHR,
			VkPhysicalDeviceShaderMaximalReconvergenceFeaturesKHR)
		SIZE(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAME_BOUNDARY_FEATURES_EXT,
			VkPhysicalDeviceFrameBoundaryFeaturesEXT)
#undef SIZE
		default:
			return 0;
	}
}


void
SetDevice(const VkPhysicalDeviceProperties& properties,
	uint32 extensionCount, const char* const* extensions,
	const VkPhysicalDeviceFeatures2* features)
{
	if (!Enabled())
		return;
	std::string text = "r5device 1\n";
	add(text, "device %#x %#x %#x %#x\n", properties.vendorID,
		properties.deviceID, properties.driverVersion, properties.apiVersion);
	add(text, "name %s\n", properties.deviceName);
	for (uint32 i = 0; i < extensionCount; i++)
		add(text, "extension %s\n", extensions[i]);
	if (features != NULL) {
		const VkBool32* core = (const VkBool32*)&features->features;
		std::string values;
		size_t count = sizeof(features->features) / sizeof(VkBool32);
		for (size_t i = 0; i < count; i++)
			add(values, " %u", core[i]);
		add(text, "features %zu%s\n", count, values.c_str());
		// the chained structs, whole after their sType and pNext
		for (const VkBaseInStructure* item
				= (const VkBaseInStructure*)features->pNext;
				item != NULL; item = item->pNext) {
			size_t size = features_size(item->sType);
			if (size <= sizeof(VkBaseInStructure)) {
				add(text, "feature_unknown %u\n", (unsigned)item->sType);
				continue;
			}
			std::string bytes;
			const uint8* data = (const uint8*)item;
			for (size_t i = sizeof(VkBaseInStructure); i < size; i++)
				add(bytes, "%02x", data[i]);
			add(text, "feature_struct %u %zu %s\n", (unsigned)item->sType,
				size - sizeof(VkBaseInStructure), bytes.c_str());
		}
	}
	Locker locker;
	sDevice = text;
	if (sRun[0] != '\0')
		write_device();
}


void
Write(uint32 count, const VkGraphicsPipelineCreateInfo* infos,
	bigtime_t wall, bigtime_t cpu, bigtime_t kernel)
{
	if (!Enabled())
		return;
	Locker locker;
	if (sWritten >= kMaxPipelines)
		return;
	if (sRun[0] == '\0') {
		if (!make_run())
			return;
		write_device();
	}
	int32 index = ++sWritten;
	for (uint32 p = 0; p < count; p++) {
		const VkGraphicsPipelineCreateInfo& info = infos[p];
		std::string text = "r5pipe 1\n";
		add(text, "r5_time %" B_PRId64 " %" B_PRId64 " %" B_PRId64 " %u %u\n",
			wall, cpu, kernel, count, p);
		add(text, "flags %u %d\n", (unsigned)info.flags,
			(int)info.basePipelineIndex);
		add_info_next(text, info.pNext);
		for (uint32 s = 0; s < info.stageCount; s++)
			add_stage(text, index, p, info.pStages[s]);
		add_states(text, info);
		std::map<uint64, std::string>::iterator layout
			= sLayouts.find(key(info.layout));
		if (layout != sLayouts.end())
			text += layout->second;
		else
			add(text, "layout_unknown\n");
		if (info.renderPass != VK_NULL_HANDLE) {
			std::map<uint64, std::string>::iterator pass
				= sRenderPasses.find(key(info.renderPass));
			if (pass != sRenderPasses.end())
				text += pass->second;
			else
				add(text, "render_pass_unknown\n");
			add(text, "subpass %u\n", info.subpass);
		}
		text += "end\n";
		char path[sizeof(sRun) + 64];
		snprintf(path, sizeof(path), "%s/pipeline-%" B_PRId32 "-%" B_PRIu32
			".txt", sRun, index, p);
		if (!write_file(path, text.data(), text.size())) {
			syslog(LOG_INFO, "app_server: gpu draw pipeline dump: %s not"
				" written (%s)\n", path, strerror(errno));
			return;
		}
	}
	syslog(LOG_INFO, "app_server: gpu draw pipeline dump: %s/pipeline-%"
		B_PRId32 "-*.txt\n", sRun, index);
}


}	// namespace PipelineDump
