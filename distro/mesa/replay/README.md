<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->
# Slow pipelines, compiled again on Linux

X1 boot 54 (14 Dec 2026): on the first start one Skia pipeline took 4 to 10 s on ANV. To see whether Linux's ANV is just as slow with the same shaders, app_server writes each slow pipeline to disk, and this folder's program compiles them again with Mesa's ANV on Linux, in WSL, without Intel hardware.

## On R5

With `gpu_debug true` in the GPU driver's settings (`boot-next i7` and `boot-next i7p` write it), `distro/app_server/skia/PipelineDump.cpp` keeps the SPIR-V of every shader module, and what each render pass, descriptor set layout, pipeline layout and sampler was made with. A `vkCreateGraphicsPipelines` call of 250 ms or more is written to `/boot/system/var/log/r5-gpu/pipelines/run-<n>/`, at most 96 calls per boot. One run folder per boot. The syslog says `gpu draw pipeline dump: <folder>/pipeline-<n>-*.txt`. `scripts/read-stick-logs.py` copies `/boot/system/var/log/r5-gpu` to `generated/boot-5625u-<n>/r5-gpu/`.

## On Linux

```sh
scripts/anv-replay-wsl.sh generated/boot-5625u-55/r5-gpu/pipelines/run-1
```

The first run builds libdrm 2.4.134 and Mesa 26.3.2 for Linux (ANV and the intel_noop drm-shim) in `/home/nickr/r5os/mesa-build/linux-anv`. That takes a few minutes; later runs only replay. The drm-shim acts as the device of the dump (`INTEL_STUB_GPU_DEVICE_ID`, 0x9b41 on the X1 Carbon Gen 8). ANV's disk cache is off. One line per pipeline:

```
pipeline-3-0.txt: linux 41.2 ms (cpu 41.0 ms); R5 8197.0 ms (cpu 8193.0, kernel 1463.0); stages 0x1:3.1 ms 0x10:37.9 ms
```

and a total at the end. A warning line names what the replay left out (a struct in a `pNext` chain it does not know, a render pass made with `vkCreateRenderPass2`), so a timing is compared only with what was really the same.

## The format

Plain text, one item per line, numbers in decimal (enums and flags as their values), floats exactly in C's `%a` form. `device.txt`:

| Line | Meaning |
|---|---|
| `r5device 1` | format version |
| `device <vendor> <device> <driver> <api>` | `VkPhysicalDeviceProperties`, hexadecimal |
| `name <text>` | the device name |
| `extension <name>` | each enabled device extension |
| `features <n> <values>` | the `VkPhysicalDeviceFeatures` of `VkPhysicalDeviceFeatures2` |
| `feature_struct <sType> <bytes> <hex>` | a chained features struct, everything after `sType` and `pNext` |
| `feature_unknown <sType>` | a chained struct whose size the dump does not know |

`pipeline-<call>-<index>.txt` (the SPIR-V of each stage in `pipeline-<call>-<index>-stage-<bit>.spv`):

| Line | Meaning |
|---|---|
| `r5pipe 1` | format version |
| `r5_time <wall> <cpu> <kernel> <count> <index>` | the call's times on R5 in microseconds, its pipeline count and this one's index |
| `flags <flags> <basePipelineIndex>` | `VkGraphicsPipelineCreateInfo` |
| `stage <bit> <flags> <entry> <file> <words>` | a shader stage; `module_unknown` instead of the file when the module was made before the dump |
| `spec <bit> <bytes> <hex>`, `spec_entry <bit> <id> <offset> <size>` | specialization |
| `vertex_input`, `vi_binding`, `vi_attribute` | vertex input |
| `input_assembly`, `tessellation`, `viewport_state`, `viewport`, `scissor` | the states of the same names |
| `rasterization`, `multisample`, `depth_stencil`, `stencil <0 front, 1 back>` | the states of the same names |
| `color_blend`, `blend_attachment`, `blend_attachments_dynamic`, `dynamic <n> <states>` | the states of the same names |
| `layout <flags> <sets>`, `set_flags`, `binding <set> <binding> <type> <count> <stages> <immutable>`, `sampler <set> <binding> <n> <fields>`, `set_null`, `push` | the pipeline layout, with each set layout and immutable sampler inline |
| `render_pass`, `rp_attachment`, `rp_subpass`, `rp_input`, `rp_color`, `rp_resolve`, `rp_depth`, `rp_preserve`, `rp_dependency`, `subpass <n>` | the render pass and the subpass |
| `rendering`, `attachment_locations`, `input_indices` | dynamic rendering, instead of a render pass |
| `next <where> <sType>` | a chained struct the dump does not follow |
| `layout_unknown`, `render_pass_unknown`, `set_unknown` | made before the dump started; the replay skips the pipeline |
| `end` | the last line |
