/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef PIPELINE_DUMP_H
#define PIPELINE_DUMP_H


#include <OS.h>

#include <vulkan/vulkan_core.h>


/*!	X1 boot 54 (14 Dec 2026): a graphics pipeline that took 250 ms or more
	is written to /boot/system/var/log/r5-gpu/pipelines/run-<n>/, with its
	SPIR-V and every state needed to make it again, so the same pipelines
	can be compiled by Mesa's ANV on Linux (distro/mesa/replay,
	scripts/anv-replay-wsl.sh). Only with gpu_debug: the calls that make
	shader modules, render passes, layouts and samplers are then wrapped
	to keep what they were given. The format is plain text, described in
	distro/mesa/replay/README.md.
*/
namespace PipelineDump {

void				SetEnabled(bool enabled);
bool				Enabled();

// Wraps the creating and destroying calls the dump needs; any other name
// gives function back.
PFN_vkVoidFunction	Wrap(const char* name, PFN_vkVoidFunction function);

// The device Skia draws with: written once as device.txt.
void				SetDevice(const VkPhysicalDeviceProperties& properties,
						uint32 extensionCount, const char* const* extensions,
						const VkPhysicalDeviceFeatures2* features);

// One slow call: every pipeline of it, with the call's times.
void				Write(uint32 count, const VkGraphicsPipelineCreateInfo* infos,
						bigtime_t wall, bigtime_t cpu, bigtime_t kernel);


}	// namespace PipelineDump


#endif	// PIPELINE_DUMP_H
