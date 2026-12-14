/*
 * Copyright 2008-2010, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 changes are MIT, in SPDX-Snippet markers: sensors and GPU activity
 * through BSensorRoster, and tunnel interfaces left out of the network
 * total (docs/design/GPU-SENSORS.md, F4 and F8).
 */


#include "SystemInfo.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <net/if.h>
#include <new>
#include <string.h>
// SPDX-SnippetEnd

#include <NetworkInterface.h>
#include <NetworkRoster.h>

#include "SystemInfoHandler.h"


SystemInfo::SystemInfo(SystemInfoHandler* handler)
	:
	fTime(system_time()),
	fRetrievedNetwork(false),
	fRunningApps(0),
	fClipboardSize(0),
	fClipboardTextSize(0),
	fMediaNodes(0),
	fMediaConnections(0),
	fMediaBuffers(0),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fSensors(NULL),
	fGPUActivity(NULL)
// SPDX-SnippetEnd
{
	get_system_info(&fSystemInfo);
	fCPUInfos = new cpu_info[fSystemInfo.cpu_count];
	get_cpu_info(0, fSystemInfo.cpu_count, fCPUInfos);

	if (handler != NULL) {
		fRunningApps = handler->RunningApps();
		fClipboardSize = handler->ClipboardSize();
		fClipboardTextSize = handler->ClipboardTextSize();
		fMediaNodes = handler->MediaNodes();
		fMediaConnections = handler->MediaConnections();
		fMediaBuffers = handler->MediaBuffers();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fSensors = handler->Sensors();
// SPDX-SnippetEnd
	}
}


SystemInfo::~SystemInfo()
{
	delete[] fCPUInfos;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	delete[] fGPUActivity;
// SPDX-SnippetEnd
}


uint64
SystemInfo::CachedMemory() const
{
#ifdef __HAIKU__
	return fSystemInfo.cached_pages * B_PAGE_SIZE;
#else
	return 0LL;
#endif
}


uint64
SystemInfo::BlockCacheMemory() const
{
	return fSystemInfo.block_cache_pages * B_PAGE_SIZE;
}


uint64
SystemInfo::UsedMemory() const
{
	return fSystemInfo.used_pages * B_PAGE_SIZE;
}


uint64
SystemInfo::MaxMemory() const
{
	return fSystemInfo.max_pages * B_PAGE_SIZE;
}


uint32
SystemInfo::PageFaults() const
{
	return fSystemInfo.page_faults;
}


uint64
SystemInfo::UsedSwapSpace() const
{
	return (fSystemInfo.max_swap_pages - fSystemInfo.free_swap_pages)
		* B_PAGE_SIZE;
}


uint64
SystemInfo::MaxSwapSpace() const
{
	return fSystemInfo.max_swap_pages * B_PAGE_SIZE;
}


uint32
SystemInfo::UsedSemaphores() const
{
	return fSystemInfo.used_sems;
}


uint32
SystemInfo::MaxSemaphores() const
{
	return fSystemInfo.max_sems;
}


uint32
SystemInfo::UsedPorts() const
{
	return fSystemInfo.used_ports;
}


uint32
SystemInfo::MaxPorts() const
{
	return fSystemInfo.max_ports;
}


uint32
SystemInfo::UsedThreads() const
{
	return fSystemInfo.used_threads;
}


uint32
SystemInfo::MaxThreads() const
{
	return fSystemInfo.max_threads;
}


uint32
SystemInfo::UsedTeams() const
{
	return fSystemInfo.used_teams;
}


uint32
SystemInfo::MaxTeams() const
{
	return fSystemInfo.max_teams;
}


void
SystemInfo::_RetrieveNetwork()
{
	if (fRetrievedNetwork)
		return;

	fBytesReceived = 0;
	fBytesSent = 0;
	fRetrievedNetwork = true;

	BNetworkRoster& roster = BNetworkRoster::Default();

	BNetworkInterface interface;
	uint32 cookie = 0;
	while (roster.GetNextInterface(&cookie, interface) == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// A VPN's tunnel carries the same traffic as the interface under
		// it; counting both doubled the speed (Haiku #19365).
		if ((interface.Flags() & IFF_POINTOPOINT) != 0
			|| strncmp(interface.Name(), "tun/", 4) == 0
			|| strncmp(interface.Name(), "tap/", 4) == 0)
			continue;
// SPDX-SnippetEnd
		ifreq_stats stats;
		if (interface.GetStats(stats) == B_OK) {
			fBytesReceived += stats.receive.bytes;
			fBytesSent += stats.send.bytes;
		}
	}
}


uint64
SystemInfo::NetworkReceived()
{
	_RetrieveNetwork();
	return fBytesReceived;
}


uint64
SystemInfo::NetworkSent()
{
	_RetrieveNetwork();
	return fBytesSent;
}


uint32
SystemInfo::UsedRunningApps() const
{
	return fRunningApps;
}


uint32
SystemInfo::MaxRunningApps() const
{
	return fSystemInfo.max_teams;
}


uint32
SystemInfo::ClipboardSize() const
{
	return fClipboardSize;
}


uint32
SystemInfo::ClipboardTextSize() const
{
	return fClipboardTextSize;
}


uint32
SystemInfo::MediaNodes() const
{
	return fMediaNodes;
}


uint32
SystemInfo::MediaConnections() const
{
	return fMediaConnections;
}


uint32
SystemInfo::MediaBuffers() const
{
	return fMediaBuffers;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
SystemInfo::GetSensor(int32 index, r5_sensor_info* info) const
{
	if (fSensors == NULL)
		return B_NO_INIT;

	return fSensors->GetSensorInfo(index, info);
}


status_t
SystemInfo::GetGPUActivity(int32 gpu, r5_gpu_activity_info* info)
{
	if (fSensors == NULL)
		return B_NO_INIT;
	if (gpu < 0 || gpu >= kCachedGPUs)
		return fSensors->GetGPUActivity(gpu, info);

	// Several lines read the same GPU in one refresh: read it once.
	if (fGPUActivity == NULL) {
		fGPUActivity = new(std::nothrow) r5_gpu_activity_info[kCachedGPUs];
		if (fGPUActivity == NULL)
			return fSensors->GetGPUActivity(gpu, info);
		for (int32 i = 0; i < kCachedGPUs; i++)
			fGPUStatus[i] = B_NO_INIT;
	}
	if (fGPUStatus[gpu] == B_NO_INIT)
		fGPUStatus[gpu] = fSensors->GetGPUActivity(gpu, &fGPUActivity[gpu]);
	if (fGPUStatus[gpu] == B_OK)
		*info = fGPUActivity[gpu];

	return fGPUStatus[gpu];
}
// SPDX-SnippetEnd
