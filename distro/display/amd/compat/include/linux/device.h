/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * R5 stand-in for <linux/device.h>: Display Core and <linux/hdmi.h> only
 * name the type.
 */
#ifndef R5_COMPAT_LINUX_DEVICE_H
#define R5_COMPAT_LINUX_DEVICE_H
#include "r5_linux_compat.h"
struct device { int unused; };
#endif
