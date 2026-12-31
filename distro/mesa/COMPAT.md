# Mesa host build notes

Mesa 26.3.2 since #5248; the rows below were written for 25.3.6 and still
apply unless the last section says otherwise. Each row is a compile or
configure error and the fix. Compat headers live in
`distro/mesa/compat/include` and are copied to `~/r5os/r5-sysroot/include`.

| Error | Fix |
|---|---|
| `glslangValidator` not found | `distro/mesa/native.ini` points at the existing binary |
| Python mako missing for `/usr/bin/python3` | mako 1.3.10 unpacked into `~/.local/lib/python3.14/site-packages` |
| LLVM component `bitreader` missing | `mesa-build/bin/llvm-config` lists `bitreader` |
| `radv_physical_device.c:2143` `major`/`minor` undeclared | `sys/sysmacros.h` in the R5 sysroot. Meson then sets `MAJOR_IN_SYSMACROS` |
| `libsync.h:57` `_IOWR` undeclared | `r5/haiku_ioc.h` forced with `-include` from the cross file. The sync-file ioctls are not implemented |
| `libvulkan_radeon.so` undefined `drmGetVersion`, `drmGetDevice2`, `vk_drm_syncobj_*` | Haiku is not in Mesa's KMS list, so `dep_libdrm` was a null dependency and `vk_drm_syncobj.c` was not built. `patches/haiku-libdrm-dep.patch` looks up libdrm when RADV is enabled. After that, `ninja` exited 0 |
| Zink compiled to `libzink.a` and was not linked. After linking, `driParseConfigFiles` was undefined | Haiku EGL only linked `driver_swrast`. `patches/haiku-zink-link.patch` links `driver_zink` and `idep_xmlconfig`, and includes `zink_public.h` before `inline_sw_helper.h`. `GALLIUM_DRIVER=zink` then selects it. llvmpipe stays the default |
| `radv_amdgpu_winsys.c` treats `ac_drm_query_info` as `< 0` | `os_drm.h` returns `-errno`, which is positive on Haiku. `patches/haiku-errno-nonzero.patch` tests `!= 0`. Syncobj helpers that return `drmIoctl`'s `-1` are unchanged |
| gcc: `integer overflow in expression '-2147483648'` at `radv_amdgpu_cs.c` (`-ENOMEM`), and more `< 0` tests on `-errno` | Haiku's `ENOMEM` is `INT_MIN`. `patches/haiku-errno-sign.patch` (12 Dec 2026): `os_drm_neg_errno()` and `OS_DRM_NEG_ENOMEM` in `os_drm.h`; `!= 0` in `radv_set_pstate()` and the display probe; `os_file.c` `readN()` tests `errno` itself; `os_file.c` and `os_socket.c` set positive `ENOMEM`/`ENOSYS`; the intel perf reads give a negative error on Haiku. `-errno` stays the DRM convention, so every `== -E*` to `VkResult` mapping is unchanged. The list is in the patch header |
| RADV calls `drm_ioctl()` in `os_drm.h` | On Haiku that helper calls `drmIoctl`, so the Linux request reaches the R5 translation. `patches/haiku-os-drm-ioctl.patch`. The remaining `__ioctl` calls are `SYNC_IOC_MERGE` on a sync-file descriptor, not the render node |
| Zink frames never reached a window: `haiku_swap_buffers()` presents with `flush_frontbuffer()`, and `zink_flush_frontbuffer()` returns at once without a kopper swapchain. GLTeapot with Zink on Lavapipe showed a white window | `patches/haiku-zink-present.patch` (M9, package `mesa-25.3.6-3`): the colour buffers of a Zink screen have no `PIPE_BIND_DISPLAY_TARGET`, and `hgl_buffer.present` reads the back buffer into a `BBitmap` for `BitmapHook::SetBitmap()`. The same patch adds the driver choice (`gpu_opengl true`). `build-radv.sh` applies it with a grep guard. `docs/GPU-OPENGL.md` |
| `vulkaninfo` `mutex->owner == -1` in `radv_unregister_queue` | A zeroed `pthread_mutex_t` is not initialised on Haiku. `patches/haiku-sqtt-mutex.patch` initialises the SQTT mutexes for every device, because teardown locks them when RGP is off |
| Zink only with `gpu_opengl true`, RADV presenting only with `gpu_present true`, even on a GPU that passed its checks | M10: `patches/haiku-zink-available.patch` (package `mesa-25.3.6-4`) and `wsi/wsi_common_haiku.cpp` (`mesa_radv-25.3.6-6`) read `R5_GPU_CAP_AVAILABLE` from the first 32 bytes of `GET_INFO`. With the settings silent the bit decides; `false` still turns each off. `docs/GPU-OPENGL.md` |
| An OpenGL window could be treated as multisample, and llvmpipe's threads crashed in `lp_rast_triangle_ms_*` (#3968) | `hgl_get_st_visual()` fills a struct from the caller's stack, never sets `samples`, and adds bits to an uncleared `buffer_mask`. `patches/haiku-egl-visual.patch` clears it first. Needs a Mesa package after `26.3.2-17` |

## Mesa 26.3.2 (#5248)

Checked by reading the 26.3.2 tarball and applying the patches; nothing in
this section has been compiled yet.

| Change in 26.3.2 | What R5 does |
|---|---|
| `meson.build` asks for `libdrm` and `libdrm_amdgpu` 2.4.133 or newer | libdrm 2.4.134 with the five R5 patches, regenerated against 2.4.134 |
| LLVM 22 and 23 code (`gallivm`, `amd/llvm`) | LLVM 23.1.6 from HaikuPorts, unpacked and wrapped by `setup-llvm.sh` (`llvm-config.py`). The LLVM 21 files in `mesa-build/sysroot` are moved to `mesa-build/llvm-from-sysroot`; moving them back is the rollback |
| `ac_query_gpu_info` refuses DRM below 3.59 | the R5 DRM library reports 3.59 |
| RADV opens the render node again with `drmGetDeviceFromDevId` | `r5_drm_get_device_from_devid` in the R5 DRM library, redirected in `haiku-drmioctl.patch` |
| `radv_amdgpu_winsys_bo` is one flat struct (no union) | `haiku-bo-cpu-map.patch` puts `r5_area` after `cpu_map` |
| `radv_sqtt.c` moved to `src/amd/vulkan/tools/` | `haiku-sqtt-mutex.patch` follows it |
| `lvp_CreateInstance` puts the instance on `instance_list` before `vk_instance_init` | `haiku-view-surface.patch` filters the R5 extension before that, so its early return leaves no list entry |
| Every patch | applies to the 26.3.2 tarball with no offset and no fuzz; `build-radv.sh` now also applies the five RADV and libdrm build patches that were applied by hand before |
| `pack-radv.py` and `pack-lavapipe.py` repacked older packages, which kept `lib:libllvm_21` | removed; `scripts/build-gpu-packages.py mesa` packs RADV, Lavapipe and the EGL vendor new |

## ANV, step I3b (#5262)

`-Dvulkan-drivers=amd,intel,swrast -Dmesa-clc=system`. Written by reading
the 26.3.2 tarball; the patches apply after the RADV ones with no offset
and no fuzz. The first compile (12 Dec 2026) needed the last two rows.

| Needed for ANV | What R5 does |
|---|---|
| `intel_shaders` runs `mesa_clc` and `vtn_bindgen2` at build time; in a cross build they must run on the build machine | `build-mesa-clc.sh` builds both for Linux from the same tarball (Ubuntu LLVM and Clang 21, SPIRV-LLVM-Translator 21.1.5, SPIRV-Tools 2026.1, unpacked without root); `native.ini` points at them |
| `dep_libdrm` for ANV (Haiku is not a KMS platform) | `patches/haiku-anv-libdrm-dep.patch` |
| `intel_ioctl()` calls `ioctl()` directly | `patches/haiku-anv-intel-ioctl.patch`: `drmIoctl` on Haiku |
| `i915_gem_mmap()` maps through the render node | `patches/haiku-anv-bo-cpu-map.patch`: `r5_bo_cpu_map`; no `munmap` of the kernel's area; no `VK_EXT_map_memory_placed` |
| `intel_i915_query()` and `anv_gem_handle_to_fd()` return `-errno` to `< 0` tests | `patches/haiku-anv-errno-nonzero.patch` |
| The state table's 1 GiB anonymous file (no memfd on Haiku, no sparse files on BFS) | `patches/haiku-anv-state-table.patch`: one anonymous `MAP_NORESERVE` reservation |
| `anv_gem_stubs.c` includes `sys/syscall.h` | `patches/haiku-anv-no-syscall-h.patch` |
| ANV reads `vk_image.drm_format_mod`, which the common runtime has only on Linux and the BSDs | `patches/haiku-vk-image-drm-modifier.patch`: the field on Haiku too |
| `util/futex.h` has no futex on Haiku: `simple_mtx`, the `util_queue` fences and ANV's pools fall back | `patches/haiku-futex.patch`: R5's `r5_futex_wait()` and `r5_futex_wake()` (`docs/KERNEL.md`, "Futex"); replaced `haiku-anv-futex.patch` on 12 Dec 2026 |
| No R5 window surface in ANV | I3c: `patches/haiku-anv-view-surface.patch`, the same `VK_RFIVE_view_surface` as RADV (`wsi_common_haiku.cpp` in ANV's build) |
| EGL read the OpenGL switches only from the `radeon_hd` settings (#5335) | I3c: `patches/haiku-egl-driver-settings.patch`, the settings of the render node's driver; a named `gpu_opengl true` uses a GPU that renders but is not release-supported |
