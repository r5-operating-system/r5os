// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Stand-in for scripts/test-pdf-shapes.sh.
#pragma once
#include "Point.h"
enum cap_mode { B_ROUND_CAP, B_BUTT_CAP, B_SQUARE_CAP };
enum join_mode { B_ROUND_JOIN, B_MITER_JOIN, B_BEVEL_JOIN, B_BUTT_JOIN,
	B_SQUARE_JOIN };
