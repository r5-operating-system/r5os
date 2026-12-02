/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Vulkan WSI backend for R5 / Haiku using VK_RFIVE_view_surface on SDL_BWin's
 * BView. Follows the structure of SDL_androidvulkan.c.
 */
#include "SDL_internal.h"

#if defined(SDL_VIDEO_VULKAN) && defined(SDL_VIDEO_DRIVER_HAIKU)

#include "SDL_BWin.h"
#include "SDL_bvulkan.h"

extern "C" {

bool HAIKU_Vulkan_LoadLibrary(SDL_VideoDevice *_this, const char *path)
{
    VkExtensionProperties *extensions = NULL;
    Uint32 i, extensionCount = 0;
    bool hasSurfaceExtension = false;
    bool hasR5ViewSurfaceExtension = false;
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = NULL;

    if (_this->vulkan_config.loader_handle) {
        return SDL_SetError("Vulkan already loaded");
    }

    if (!path) {
        path = SDL_GetHint(SDL_HINT_VULKAN_LIBRARY);
    }
    if (!path) {
        path = "libvulkan.so.1";
    }

    _this->vulkan_config.loader_handle = SDL_LoadObject(path);
    if (!_this->vulkan_config.loader_handle) {
        return false;
    }
    SDL_strlcpy(_this->vulkan_config.loader_path, path,
                SDL_arraysize(_this->vulkan_config.loader_path));

    vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)SDL_LoadFunction(
        _this->vulkan_config.loader_handle, "vkGetInstanceProcAddr");
    if (!vkGetInstanceProcAddr) {
        goto fail;
    }
    _this->vulkan_config.vkGetInstanceProcAddr = (SDL_FunctionPointer)vkGetInstanceProcAddr;
    _this->vulkan_config.vkEnumerateInstanceExtensionProperties =
        (SDL_FunctionPointer)vkGetInstanceProcAddr(
            VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
    if (!_this->vulkan_config.vkEnumerateInstanceExtensionProperties) {
        goto fail;
    }

    extensions = SDL_Vulkan_CreateInstanceExtensionsList(
        (PFN_vkEnumerateInstanceExtensionProperties)
            _this->vulkan_config.vkEnumerateInstanceExtensionProperties,
        &extensionCount);
    if (!extensions) {
        goto fail;
    }

    for (i = 0; i < extensionCount; i++) {
        if (SDL_strcmp(VK_KHR_SURFACE_EXTENSION_NAME, extensions[i].extensionName) == 0) {
            hasSurfaceExtension = true;
        } else if (SDL_strcmp(VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME, extensions[i].extensionName) == 0) {
            hasR5ViewSurfaceExtension = true;
        }
    }
    SDL_free(extensions);

    if (!hasSurfaceExtension) {
        SDL_SetError("Installed Vulkan doesn't implement the " VK_KHR_SURFACE_EXTENSION_NAME " extension");
        goto fail;
    } else if (!hasR5ViewSurfaceExtension) {
        SDL_SetError("Installed Vulkan doesn't implement the " VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME " extension");
        goto fail;
    }

    return true;

fail:
    SDL_UnloadObject(_this->vulkan_config.loader_handle);
    _this->vulkan_config.loader_handle = NULL;
    return false;
}

void HAIKU_Vulkan_UnloadLibrary(SDL_VideoDevice *_this)
{
    if (_this->vulkan_config.loader_handle) {
        SDL_UnloadObject(_this->vulkan_config.loader_handle);
        _this->vulkan_config.loader_handle = NULL;
    }
}

char const * const *HAIKU_Vulkan_GetInstanceExtensions(SDL_VideoDevice *_this, Uint32 *count)
{
    static const char *const extensionsForHaiku[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME
    };
    if (count) {
        *count = SDL_arraysize(extensionsForHaiku);
    }
    return extensionsForHaiku;
}

bool HAIKU_Vulkan_CreateSurface(SDL_VideoDevice *_this,
                                SDL_Window *window,
                                VkInstance instance,
                                const struct VkAllocationCallbacks *allocator,
                                VkSurfaceKHR *surface)
{
    SDL_BWin *bwin = (SDL_BWin *)window->internal;
    PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr =
        (PFN_vkGetInstanceProcAddr)_this->vulkan_config.vkGetInstanceProcAddr;
    PFN_vkCreateViewSurfaceRFIVE vkCreateViewSurfaceRFIVE;
    BView *view;
    VkViewSurfaceCreateInfoRFIVE createInfo;
    VkResult result;

    if (!_this->vulkan_config.loader_handle) {
        return SDL_SetError("Vulkan is not loaded");
    }

    vkCreateViewSurfaceRFIVE = (PFN_vkCreateViewSurfaceRFIVE)vkGetInstanceProcAddr(
        instance, "vkCreateViewSurfaceRFIVE");
    if (!vkCreateViewSurfaceRFIVE) {
        return SDL_SetError(VK_RFIVE_VIEW_SURFACE_EXTENSION_NAME
                            " extension is not enabled in the Vulkan instance.");
    }

    if (!bwin) {
        return SDL_SetError("Haiku window is not available for Vulkan surface creation");
    }

    view = bwin->CreateView();
    if (!view) {
        return SDL_SetError("Failed to create Haiku BView for Vulkan surface");
    }

    SDL_zero(createInfo);
    createInfo.sType = VK_STRUCTURE_TYPE_VIEW_SURFACE_CREATE_INFO_RFIVE;
    createInfo.pNext = NULL;
    createInfo.flags = 0;
    createInfo.view = view;

    result = vkCreateViewSurfaceRFIVE(instance, &createInfo, allocator, surface);
    if (result != VK_SUCCESS) {
        return SDL_SetError("vkCreateViewSurfaceRFIVE failed: %s",
                            SDL_Vulkan_GetResultString(result));
    }

    return true;
}

void HAIKU_Vulkan_DestroySurface(SDL_VideoDevice *_this,
                                 VkInstance instance,
                                 VkSurfaceKHR surface,
                                 const struct VkAllocationCallbacks *allocator)
{
    if (_this->vulkan_config.loader_handle) {
        SDL_Vulkan_DestroySurface_Internal((void *)_this->vulkan_config.vkGetInstanceProcAddr,
                                           instance, surface, allocator);
    }
}

} // extern "C"

#endif // SDL_VIDEO_VULKAN && SDL_VIDEO_DRIVER_HAIKU
