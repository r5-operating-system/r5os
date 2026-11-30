/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display_amd: the AMD engine (AMD Display Core). Register it with
 * r5_display_register_engine(&r5_display_engine_amd) before
 * r5_display_open().
 */
#ifndef R5_DISPLAY_AMD_H
#define R5_DISPLAY_AMD_H

#include "R5Display.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const struct r5_display_engine r5_display_engine_amd;

#ifdef __cplusplus
}
#endif

#endif /* R5_DISPLAY_AMD_H */
