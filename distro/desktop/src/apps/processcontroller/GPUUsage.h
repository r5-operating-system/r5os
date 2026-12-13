/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The GPU time of one team, for the GPU bar in "Threads and CPU usage"
 * (docs/design/GPU-SENSORS.md, decision 18).
 */
#ifndef _GPU_USAGE_H_
#define _GPU_USAGE_H_


#include <OS.h>


// The share of one GPU's time the team used since the last reading, 0 to
// 1; -1 when the team has no GPU file open, so it shows no GPU bar.
double	gpu_team_load(team_id team);


#endif	// _GPU_USAGE_H_
