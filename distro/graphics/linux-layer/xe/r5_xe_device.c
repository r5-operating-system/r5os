/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_device.c as it is. Where its screen code would take over the picture that
 * the computer's firmware left, R5 keeps that picture (r5_xe_picture.c).
 */


#include "display/xe_display.h"
#include "r5_xe_picture.h"


#define xe_display_init_early r5_xe_keep_picture

#include "xe_device.c"
