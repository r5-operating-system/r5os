/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

#include <OS.h>

#define B_PREFERRED_TOKEN (-2)


class BMessenger {
public:
	class Private {
	public:
		Private(BMessenger&) {}
		void SetTo(team_id, port_id, int32) {}
	};
};
