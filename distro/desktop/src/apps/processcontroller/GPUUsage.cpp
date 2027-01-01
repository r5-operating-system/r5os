/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads the R5 GPU core's per-team busy time through libr5power
 * (<SensorRoster.h>, r5_get_next_gpu_client_info()). The sensor node it
 * reads is read-only and costs no GPU address space. The list is read at
 * most four times a second, once for all rows of the menu.
 */


#include "GPUUsage.h"

#include <map>

#include <Autolock.h>
#include <Locker.h>
#include <SensorRoster.h>


namespace {

struct TeamSample {
	uint64		busy;
	bigtime_t	time;
	double		load;
};

static BLocker sLock("gpu usage");
static std::map<team_id, TeamSample> sTeams;
static bigtime_t sLastRead = 0;
static const bigtime_t kReadInterval = 250000;

}	// namespace


static void
read_clients()
{
	bigtime_t now = system_time();
	if (sLastRead != 0 && now - sLastRead < kReadInterval)
		return;
	sLastRead = now;

	std::map<team_id, uint64> busy;
	for (int32 gpu = 0; ; gpu++) {
		r5_gpu_activity_info activity;
		if (r5_get_gpu_activity(gpu, &activity) != B_OK)
			break;

		int32 cookie = 0;
		r5_gpu_client_info client;
		while (r5_get_next_gpu_client_info(gpu, &cookie, &client) == B_OK) {
			uint64 sum = 0;
			for (int32 i = 0; i < B_GPU_MAX_ENGINES; i++)
				sum += client.busy_ns[i];
			busy[client.team] += sum;
		}
	}

	std::map<team_id, TeamSample> teams;
	for (std::map<team_id, uint64>::iterator iterator = busy.begin();
			iterator != busy.end(); iterator++) {
		TeamSample sample = { iterator->second, now, 0.0 };
		std::map<team_id, TeamSample>::iterator previous
			= sTeams.find(iterator->first);
		if (previous != sTeams.end() && now > previous->second.time
			&& sample.busy >= previous->second.busy) {
			sample.load = double(sample.busy - previous->second.busy)
				/ (double(now - previous->second.time) * 1000.0);
			if (sample.load > 1.0)
				sample.load = 1.0;
		}
		teams[iterator->first] = sample;
	}
	sTeams.swap(teams);
}


double
gpu_team_load(team_id team)
{
	BAutolock _(sLock);

	read_clients();

	std::map<team_id, TeamSample>::iterator found = sTeams.find(team);
	if (found == sTeams.end())
		return -1;

	return found->second.load;
}
