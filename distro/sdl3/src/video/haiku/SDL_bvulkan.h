/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef SDL_bvulkan_h_
#define SDL_bvulkan_h_

#include "SDL_internal.h"

#if defined(SDL_VIDEO_VULKAN) && defined(SDL_VIDEO_DRIVER_HAIKU)

#include "../SDL_vulkan_internal.h"
#include "../SDL_sysvideo.h"

#ifdef __cplusplus
extern "C" {
#endif

extern bool HAIKU_Vulkan_LoadLibrary(SDL_VideoDevice *_this, const char *path);
extern void HAIKU_Vulkan_UnloadLibrary(SDL_VideoDevice *_this);
extern char const * const *HAIKU_Vulkan_GetInstanceExtensions(
    SDL_VideoDevice *_this, Uint32 *count);
extern bool HAIKU_Vulkan_CreateSurface(
    SDL_VideoDevice *_this,
    SDL_Window *window,
    VkInstance instance,
    const struct VkAllocationCallbacks *allocator,
    VkSurfaceKHR *surface);
extern void HAIKU_Vulkan_DestroySurface(
    SDL_VideoDevice *_this,
    VkInstance instance,
    VkSurfaceKHR surface,
    const struct VkAllocationCallbacks *allocator);

#ifdef __cplusplus
}
#endif

#endif // SDL_VIDEO_VULKAN && SDL_VIDEO_DRIVER_HAIKU

#endif // SDL_bvulkan_h_
