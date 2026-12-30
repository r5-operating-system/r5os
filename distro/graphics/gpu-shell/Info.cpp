/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the card says about itself: its description, what it is doing and for
 * whom.
 */


#include "Shell.h"

#include <string.h>

#include <kernel.h>
#include <KernelExport.h>


namespace R5Shell {


/*!	The description, then the vendor's block, then the rings, as far as the
	program has room.
*/
status_t
Card::_Info(File* file, void* buffer, size_t length)
{
	if (buffer == NULL || length < 8)
		return B_BAD_VALUE;
	uint32 claimed;
	if (!is_user_address_range(buffer, length)
		|| user_memcpy(&claimed, buffer, sizeof(claimed)) != B_OK)
		return B_BAD_ADDRESS;
	if (claimed > length)
		return B_BAD_VALUE;

	r5_gpu_info out = fFacts.info;
	out.size = sizeof(out);
	out.version = 1;
	out.api_major = R5_GPU_API_MAJOR;
	out.api_minor = R5_GPU_API_MINOR;
	out.gtt_bytes = fMemoryLimit - (file->fDesktop ? 0 : fDesktopPart);
	out.capabilities = 0;
	r5_gpu_engine_table engines;

	_Lock();
	if (fSettings.render && !fLost)
		out.capabilities |= R5_GPU_CAP_RENDER;
	if (fSettings.available && !fLost) {
		out.capabilities |= R5_GPU_CAP_AVAILABLE;
		if (fSettings.release)
			out.capabilities |= R5_GPU_CAP_RELEASE;
	}
	if (_Gone(file)) {
		out.capabilities |= R5_GPU_CAP_LOST;
		if (file->fGuilty)
			out.capabilities |= R5_GPU_CAP_GUILTY;
	}
	out.vram_usage = fUsed[R5_GPU_DOMAIN_VRAM];
	// which part of it is where the computer sees it, changes all the time
	out.visible_vram_usage = out.visible_vram_bytes != 0
		? min_c(out.vram_usage, out.visible_vram_bytes) : out.vram_usage;
	out.gtt_usage = fUsed[R5_GPU_DOMAIN_GTT];
	_Engines(&engines);
	_Unlock();

	for (uint32 i = 0; !fSettings.render && i < engines.ring_count; i++)
		engines.ring[i].flags = 0;

	size_t bytes = length < sizeof(out) ? length : sizeof(out);
	if (user_memcpy(buffer, &out, bytes) != B_OK)
		return B_BAD_ADDRESS;
	uint8* to = (uint8*)buffer + sizeof(out);
	// All of the block or nothing: a library that does not know the longer block
	// of a new card would take its first part for the one of an older card.
	if (length < sizeof(out) + out.vendor_block_size)
		return B_OK;
	if (user_memcpy(to, fFacts.vendor_block, out.vendor_block_size) != B_OK)
		return B_BAD_ADDRESS;
	to += out.vendor_block_size;
	if (length < sizeof(out) + out.vendor_block_size + sizeof(engines))
		return B_OK;
	return user_memcpy(to, &engines, sizeof(engines)) == B_OK
		? B_OK : B_BAD_ADDRESS;
}


/*! The page tables are the core's, and are not counted. */
status_t
Card::_Counters(File* file, void* buffer, size_t length)
{
	if (buffer == NULL || length < sizeof(r5_gpu_counters))
		return B_BAD_VALUE;
	r5_gpu_counters out;
	memset(&out, 0, sizeof(out));
	out.size = sizeof(out);
	out.version = 1;

	_Lock();
	out.bo_count = fHandles;
	out.bo_count_space = file->fHandleCount;
	for (File* other = fFiles; other != NULL; other = other->fNext)
		out.trees++;
	_Unlock();
	out.trees_space = 1;
	out.vmids = out.trees;
	out.vmids_space = 1;
	return copy_out(buffer, length, &out, sizeof(out));
}


/*! The rings are the core's, too: this is what an idle one of R5 has. */
status_t
Card::_RingFill(void* buffer, size_t length)
{
	r5_gpu_ring_fill out;
	status_t status = copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != 1)
		return B_BAD_VALUE;
	out.waits = 0;
	out.max_fill = 0;
	out.dwords = 1024;
	return copy_out(buffer, length, &out, sizeof(out));
}


status_t
Card::_InterruptCounts(void* buffer, size_t length)
{
	r5_gpu_ih_counts out;
	status_t status = copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != 1)
		return B_BAD_VALUE;
	out.msi = 0;
	out.early = 0;
	out.eop = 0;
	out.wake = atomic_get(&fWakes);
	return copy_out(buffer, length, &out, sizeof(out));
}


status_t
Card::_ReadRegister(void* buffer, size_t length)
{
	r5_gpu_read_reg in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (fOps->read_reg == NULL)
		return B_NOT_SUPPORTED;
	status = to_status(fOps->read_reg(fCore, in.offset, in.instance,
		&in.value));
	if (status != B_OK)
		return status;
	return copy_out(buffer, length, &in, sizeof(in));
}


status_t
Card::_Sensors(void* buffer, size_t length)
{
	r5_gpu_sensors out;
	status_t status = copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != R5_GPU_SENSORS_VERSION)
		return B_BAD_VALUE;

	memset(&out, 0, sizeof(out));
	if (fOps->read_sensors != NULL)
		fOps->read_sensors(fCore, &out);
	if (out.count > R5_GPU_SENSOR_MAX)
		out.count = R5_GPU_SENSOR_MAX;
	out.size = sizeof(out);
	out.version = R5_GPU_SENSORS_VERSION;
	if (out.time == 0)
		out.time = system_time();
	return copy_out(buffer, length, &out, sizeof(out));
}


status_t
Card::_Activity(void* buffer, size_t length)
{
	r5_gpu_activity out;
	status_t status = copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != R5_GPU_ACTIVITY_VERSION)
		return B_BAD_VALUE;

	memset(&out, 0, sizeof(out));
	out.size = sizeof(out);
	out.version = R5_GPU_ACTIVITY_VERSION;
	out.vendor = fFacts.info.vendor;
	out.device = fFacts.info.device;
	out.vram_total = fFacts.info.vram_bytes;
	out.shared_total = fMemoryLimit;
	strlcpy(out.name, fFacts.name, sizeof(out.name));
	if (fOps->name != NULL)
		strlcpy(out.driver, fOps->name, sizeof(out.driver));
	r5_gpu_engine_table engines;

	bigtime_t now = system_time();
	_Lock();
	out.time = now;
	if (fSettings.render && !fLost)
		out.capabilities |= R5_GPU_CAP_RENDER;
	if (fLost)
		out.capabilities |= R5_GPU_CAP_LOST;
	else if (fSettings.available)
		out.capabilities |= R5_GPU_CAP_AVAILABLE;
	_Engines(&engines);
	out.engine_count = engines.ring_count;
	for (uint32 i = 0; i < engines.ring_count; i++) {
		out.engine[i].engine = engines.ring[i].engine;
		out.engine[i].flags = R5_GPU_ACTIVITY_MEASURED;
		out.engine[i].busy_ns = _BusyNow(engines.ring[i].ring, now) * 1000;
		out.engine[i].percent_x100 = -1;
	}
	out.vram_used = fUsed[R5_GPU_DOMAIN_VRAM];
	out.shared_used = fUsed[R5_GPU_DOMAIN_GTT];
	_Unlock();

	if (fOps->read_activity != NULL)
		fOps->read_activity(fCore, &out);
	return copy_out(buffer, length, &out, sizeof(out));
}


/*!	The next team that has the card open. The cookie is the first team to look
	at, so nobody is left out when files open and close between two calls.
*/
status_t
Card::_Clients(void* buffer, size_t length)
{
	r5_gpu_client out;
	status_t status = copy_in(buffer, length, &out, sizeof(out));
	if (status != B_OK)
		return status;
	if (out.version != R5_GPU_CLIENT_VERSION || out.cookie < 0)
		return B_BAD_VALUE;
	int32 from = out.cookie;
	memset(&out, 0, sizeof(out));
	out.size = sizeof(out);
	out.version = R5_GPU_CLIENT_VERSION;

	_Lock();
	team_id team = -1;
	for (File* file = fFiles; file != NULL; file = file->fNext) {
		if (file->fTeam >= from && (team < 0 || file->fTeam < team))
			team = file->fTeam;
	}
	for (File* file = fFiles; file != NULL; file = file->fNext) {
		if (file->fTeam != team)
			continue;
		out.files++;
		out.uid = file->fUid;
		for (uint32 i = 0; i < fFacts.engines.ring_count; i++) {
			const r5_gpu_ring& ring = fFacts.engines.ring[i];
			out.busy_ns[ring.engine - 1] += file->fBusy[ring.ring] * 1000;
		}
		out.vram_bytes += file->fMade[R5_GPU_DOMAIN_VRAM];
		out.shared_bytes += file->fMade[R5_GPU_DOMAIN_GTT];
	}
	_Unlock();

	if (team < 0)
		return B_BAD_VALUE;
	out.team = team;
	out.cookie = team + 1;
	return copy_out(buffer, length, &out, sizeof(out));
}


}	// namespace R5Shell
