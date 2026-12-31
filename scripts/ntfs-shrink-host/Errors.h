/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-ntfs-shrink.cpp, see ShrinkHost.h. */
#pragma once

// On a disk that ignores case, this is also what <string.h> finds.
#include_next <string.h>

#include "ShrinkHost.h"
