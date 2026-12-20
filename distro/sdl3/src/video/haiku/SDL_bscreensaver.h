/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SDL_DisableScreenSaver() on R5: a hold with the power service
 * (docs/design/KEEP-SCREEN-ON.md).
 */
#ifndef SDL_bscreensaver_h_
#define SDL_bscreensaver_h_

#include "SDL_internal.h"

#ifdef SDL_VIDEO_DRIVER_HAIKU

#include "../SDL_sysvideo.h"

#ifdef __cplusplus
extern "C" {
#endif

extern bool HAIKU_SuspendScreenSaver(SDL_VideoDevice* _this);
extern void HAIKU_QuitScreenSaver(void);

#ifdef __cplusplus
}
#endif

#endif // SDL_VIDEO_DRIVER_HAIKU

#endif // SDL_bscreensaver_h_
