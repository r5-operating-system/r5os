/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The host's util/Random.h for the GPU tests.
 */

#ifndef HOST_UTIL_RANDOM_H
#define HOST_UTIL_RANDOM_H

#include "../host_kernel.h"

extern "C" unsigned int secure_random_value(void);


template<typename T> static inline T
secure_get_random()
{
	return (T)secure_random_value();
}

#endif
