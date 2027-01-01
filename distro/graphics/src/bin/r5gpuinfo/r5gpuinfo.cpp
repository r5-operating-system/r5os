/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Prints GET_INFO from the R5 GPU interface. The node is absent when the
 * machine has no radeon_hd render device.
 */


#include "r5_gpu.h"
#include "r5_gpu_node.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>

#include <vector>


int
main()
{
	// The render node by the rule every R5 GPU program uses
	// (r5_gpu_node.h): radeon_hd first, then the first other driver.
	char path[256];
	int fd = -1;
	if (r5_gpu_render_node(path, sizeof(path), NULL, 0) == 0)
		fd = open(path, O_RDWR);
	if (fd < 0) {
		printf("r5gpuinfo: node absent\n");
		return 1;
	}
	// The block of the vendor has a size of its own, on some cards with a
	// table of the chip in it.
	r5_gpu_info first;
	memset(&first, 0, sizeof(first));
	first.size = (uint32_t)sizeof(first);
	first.version = 1;
	bool answered = ioctl(fd, R5_GPU_GET_INFO, &first, sizeof(first)) == 0;
	std::vector<uint8_t> bytes(sizeof(first) + (size_t)first.vendor_block_size
		+ sizeof(r5_gpu_engine_table));
	memcpy(bytes.data(), &first, sizeof(first));
	r5_gpu_info* info = (r5_gpu_info*)bytes.data();
	if (!answered
		|| ioctl(fd, R5_GPU_GET_INFO, bytes.data(), bytes.size()) != 0) {
		printf("r5gpuinfo: GET_INFO failed\n");
		close(fd);
		return 1;
	}
	r5_gpu_sensors sensors;
	memset(&sensors, 0, sizeof(sensors));
	sensors.size = (uint32_t)sizeof(sensors);
	sensors.version = R5_GPU_SENSORS_VERSION;
	if (ioctl(fd, R5_GPU_GET_SENSORS, &sensors, sizeof(sensors)) != 0
		|| sensors.count > R5_GPU_SENSOR_MAX)
		sensors.count = 0;
	close(fd);
	// kinds and units: R5_GPU_SENSOR_* in r5_gpu.h
	for (uint32_t i = 0; i < sensors.count; i++) {
		printf("r5gpuinfo: sensor %u value %lld\n", sensors.sensor[i].kind,
			(long long)sensors.sensor[i].value);
	}
	printf("r5gpuinfo: api %u.%u vendor %04x device %04x rev %u cap %08x\n",
		info->api_major, info->api_minor, info->vendor, info->device,
		info->revision, info->capabilities);
	printf("r5gpuinfo: va %llx-%llx high %llx-%llx\n",
		(unsigned long long)info->va_offset,
		(unsigned long long)info->va_max,
		(unsigned long long)info->high_va_offset,
		(unsigned long long)info->high_va_max);
	if (info->vendor != R5_GPU_VENDOR_INTEL
		&& info->vendor_block_size >= sizeof(r5_gpu_amd_info)) {
		r5_gpu_amd_info* amd
			= (r5_gpu_amd_info*)(bytes.data() + sizeof(r5_gpu_info));
		printf("r5gpuinfo: family %u cu %u external %x\n",
			amd->device.family, amd->device.cu_active_number,
			amd->device.external_rev);
	}
	// The rings and video formats follow the vendor block (r5_gpu.h). A
	// driver without that table leaves its size 0.
	size_t offset = sizeof(r5_gpu_info) + (size_t)info->vendor_block_size;
	if (offset <= bytes.size() - sizeof(r5_gpu_engine_table)) {
		r5_gpu_engine_table engines;
		memcpy(&engines, bytes.data() + offset, sizeof(engines));
		if (engines.size != sizeof(engines)
			|| engines.ring_count > R5_GPU_RING_MAX
			|| engines.format_count > R5_GPU_VIDEO_FORMAT_MAX)
			return 0;
		for (uint32_t i = 0; i < engines.ring_count; i++) {
			printf("r5gpuinfo: ring %u engine %u %s\n", engines.ring[i].ring,
				engines.ring[i].engine,
				(engines.ring[i].flags & R5_GPU_RING_USABLE) != 0
					? "usable" : "off");
		}
		for (uint32_t i = 0; i < engines.format_count; i++) {
			const r5_gpu_video_format& format = engines.format[i];
			printf("r5gpuinfo: video codec %u engine %u bits %#x up to %ux%u "
				"level %u\n", format.codec, format.engine, format.bits,
				format.max_width, format.max_height, format.max_level);
		}
	}
	return 0;
}
