# Native graphics and Vulkan

Long-term plan for a physical GPU. The architecture (kernel interface, RADV, default and fallback, Mesa updates) is `docs/GPU-ARCHITECTURE.md`. VirtualBox guest devices are `docs/VBOX-GUEST.md`. A framebuffer mode is not GPU acceleration. A Vulkan loader that only finds Lavapipe is not GPU acceleration.

On the Ryzen 5 5625U the USB boots at 17:38 and 18:11 Europe/Amsterdam on 3 Nov 2026 reached the desktop through `radeon_hd`. That driver claimed `1002:15e7` and mapped the firmware framebuffer, `1920x1080`, pitch `7680`. It did not modeset DCN. The 18:11 syslog also has `skip encoder DPMS`, `command ring stays off`, and `CONFIG_MEMSIZE unused`. Acceleration below has not been shown. The desktop is software painting in `app_server`.

## What the daily image has

R5 has Mesa 26.3.2 with LLVM 23 since 11 Dec 2026. Where this document names Mesa 25.3.6 or LLVM 21, it describes the build of that time.

Build 10018. OpenGL on that disk is libglvnd 1.7.0 plus Mesa 25.3.6. Jam compiles OpenGL apps against that devel package. Mesa 22 is not the pin and is not on the image.

| Piece | Role here |
|---|---|
| `vesa`, `framebuffer` | Linear framebuffer. This is the VirtualBox desktop when `vboxvideo` is absent. |
| `vboxvideo` | VirtualBox display on the daily image. Not a physical GPU. |
| `virtio` / `virtio_gpu` | QEMU display. Not the 5625U. |
| `radeon` | Old Radeon, not HD / GCN / Vega. |
| `radeon_hd` | Modesetting for many later AMD IDs, including Vega and some Navi. Not a Vulkan driver. |
| `intel_extreme` | Intel display, with a Tiger Lake PLL in tree. Not Arc, and not proof of 3D. R5's own copy is in `distro/graphics` (step I1a). `intel_ring true` in its driver settings (off by default) keeps the render engine free for the R5 GPU backend: no legacy ring, no 2D or overlay hooks. |
| `nvidia` | Legacy kernel driver (`driver.c`). Not NVK, not Turing-and-newer. |
| Accelerants | Userspace mode and blit hooks beside those drivers. |
| `app_server` `drawing/BitmapDrawingEngine` | CPU bitmaps. Windows are not GPU surfaces. |
| libglvnd 1.7.0 + Mesa 25.3.6 | `libGL.so.1` and llvmpipe. Headers come from `mesa_devel` 25.3.6. |
| Lavapipe + Vulkan loader 1.4.367 | Installed. Not shown as the library an OpenGL app loaded. |

There is no libdrm and no amdgpu/i915/nouveau kernel driver. OpenGL, where it runs, is Mesa software. A QEMU probe of an earlier test image reported `llvmpipe (LLVM 21.1.8, 128 bits)` and `Mesa 25.3.6`. On 2026-11-01 the VirtualBox daily showed GLTeapot drawing a teapot. That boot did not print a renderer string. It is not a GPU result.

The device table that Haiku had inside `#if 0` is compiled. Linux `amdgpu_drv.c` from v6.12 is the PCI reference, and every explicit ID in that list is in the table. `1002:15e7`, `1636`, `1638` and `164c` are Renoir, DCN 2.1. `15e7` is the GPU on the Ryzen 5 5625U. DCE rows keep their DCE version. DCN rows store that version separately and leave the DCE generation at 0. After Beige Goby, Linux matches any AMD VGA, display-other, or processing-accelerator device as `CHIP_IP_DISCOVERY`. The table does the same and leaves the display version at 0. It does not read the GPU IP table. A DCN row, and the IP-discovery row, is a claim, not a modeset: the firmware scanout stays. A DCE row is a modeset. Tonga, Fiji, Carrizo, Stoney, Polaris, Vega M and Vega 10, 12 and 20 were inside `#if 0` in Haiku. They now run the DCE modeset and the Evergreen memory-controller setup. None of those families has been tested. The IP-discovery row also claims an AMD display-other device that does not drive the panel, such as the dGPU in a hybrid laptop. That case has not been tested either.

Visible memory is the PCI framebuffer BAR, the same window Linux `gmc_v9_0_mc_init` records as `aper_base` and `aper_size` before an APU replaces that base with the memory-controller offset. The CPU mapping stays the BAR. Haiku creates one write-combining area for it. `amdgpu_gmc_get_vbios_allocations` keeps the firmware picture out of the heap; Raven and Renoir also keep at least 9 MiB because a client writes the start of VRAM on resume. This driver reserves the live boot picture, aligned to 4 KiB, on every chip whose picture sits inside the BAR. The pool is the larger remaining side. `radeon_vram_alloc` bumps that pool and does not free it. On Raven and Renoir that pool holds a GFX9 ring and a 4 KiB fence word. The ring is the next power of two that holds `gfx_v9_0_cp_gfx_start` plus the scratch packet. For the v6.12 clear-state table that is 4 KiB and 914 dwords. The stream is the clear-state preamble, context control, the `SECT_CONTEXT` extents, clear state, the CE partition base, `VGT_INDEX_TYPE`, and then `PACKET3_SET_UCONFIG_REG` of scratch register 0 to `0xDEADBEEF`. The rest is type-2 NOPs. The fence word is `0xCAFEDEAD`. A boot of that allocation on the 5625U kept the desktop: ring `0x7e9000+0x1000`, packet `0xc0017900`, fence read `0xcafedead`. For PCI `1002:15e7`, `1636`, and `1638`, a non-zero `MP0` `C2PMSG_81` means the PSP secure OS is already running. The driver then halts RLC F32, creates the PSP v12 GPCOM ring, sends `GFX_CMD_ID_SETUP_TMR` for a 4 MiB region in the visible pool, and sends `GFX_CMD_ID_LOAD_IP_FW` for RLC, PFP, CE, ME, and the MEC body and jump table. `15e7` and `1638` load `green_sardine_*.bin`. `1636` loads `renoir_*.bin`. It does not load the PSP bootloader and does not reroute interrupts. It does not send a mode-1 reset. Linux `soc15_need_reset_on_init` is true only for `CHIP_RENOIR` in this series. Raven and Picasso return false, and `soc15_asic_reset` returns before a reset for those chips. `15e7`, `1636`, `1638` and `164c` are `CHIP_RENOIR` in v6.12. MP1 12.0.1 then uses mode 2: `smu_v12_0_mode2_reset` writes `PPSMC_MSG_GfxDeviceDriverReset` (`0x1E`) with argument `2` to the MP1 mailbox (`C2PMSG_66`, `C2PMSG_82`, `C2PMSG_90`). The ring start sends that message before any command-processor register write, and only when the response is `1`. An RLC header 2.1 also sends the CNTL, GPM and SRM lists (PSP types 22, 20 and 21) before `RLC_G`. `SRM_ENABLE` is set only after those three are accepted. `CP_PG_DISABLE` is set. The RLC jump table is not programmed. A mailbox that stays `0`, or any other response, leaves the ring unprogrammed. Lucienne `164c` is in the Linux set and is not reset here, because its firmware stays unloaded and DCN is not reprogrammed. The firmware scanout is not rewritten after the message. A missing sign of life still uses the direct writes in `gfx_v9_0_cp_gfx_load_microcode`. The address register must read back the header version on that direct path. `gfx_v9_0_cp_gfx_resume` then sets `CP_RB0_CNTL`, the pointers, and `CP_RB0_BASE` from `MC_VM_FB_LOCATION_BASE << 24` plus the byte offset. `MC_VM_FB_OFFSET << 24` is the physical carveout. The system-aperture default and `SETUP_TMR` `system_phy_addr` use that carveout. `FB_LOCATION` is not overwritten with the offset. That preamble is written into the ring before the scratch packet. `CP_RB0_CNTL` follows the ring size, and the write pointer is the dword count. Scratch is polled for `0xDEADBEEF` for 100 ms. A miss logs `CP_RB0_RPTR`, restores the ring registers, and halts the command processor. After the PSP accepts the firmware, `RLC_CGCG_CGLS_CTRL` is cleared and `RLC_ENABLE_F32` is set, then restored if the scratch word does not change. MEC is loaded through the PSP and started before the GFX ring. MEC2 is not loaded. The Renoir golden list is programmed, including `GCEA_PROBE_MAP` (`0x070c`, value `0x0000cccc`). GART is still not programmed. `gfxinfo` prints `/boot/system/cache/radeon-gfx.txt`. The 10:23 stick reached the desktop. `RLC_CNTL` was already `0x1` and stayed `0x1`. Scratch stayed `0xcafedead` and the ring was restored. The stick written at 09:56 Europe/Amsterdam on 4 Nov 2026 reached the desktop. The PSP accepted the four firmware files. Scratch stayed `0xcafedead` and the ring was restored. Lucienne `164c` does not get the Renoir blobs. Navi is GFX10 and does not take these registers. Hainan and Topaz do not either. The R600 reset below the old ring path stays unreachable. VRAM past the BAR is not allocatable. GART is not set up. DCN still does not program the memory controller. DCE still programs its own controller and still scans the start of the BAR.

USB boot of this Ryzen 5 5625U on 3 Nov 2026, read back from the stick’s BeFS syslog: the VGA device is `1002:15e7` revision `c2`, bus 4 device 0 function 0, subsystem `103c:8a31`. The kernel names it Barcelo. The old `radeon` driver logged `no supported devices found`. The loaded graphics driver on that boot was `framebuffer`, reusing the firmware buffer at `0xfce0000000`, size `0x7e9000` (1920×1080, 32-bit). HDMI audio on the same device is `1002:1637`.

`1002:15e7` is Renoir, DCN 2.1, `CHIP_APU`. Init does not run the DCE encoder, display clock, AUX, modeset, or encoder DPMS. It does place the Raven/Renoir ring and fence in the visible pool, and it does not submit that ring. The bootloader framebuffer stays the scanout. `CONFIG_MEMSIZE` is unused on this APU. The PCI aperture stays the upper bound. The 17:38 boot confirmed the firmware scanout: eDP attached, `1920x1080`, and the desktop appeared. The 18:11 boot confirmed `CONFIG_MEMSIZE unused`, `command ring stays off`, and `skip encoder DPMS`, and the desktop appeared again. Picasso `1002:15d8` is in the same Raven group, DCN 1.0, and is compiled. The stick written at 14:48 Europe/Amsterdam on 3 Nov 2026 did boot. `radeon_hd` opened the device, read the video memory size as 4194303 MB, mapped 256 MB, and then logged `0 attached monitors` and closed. `framebuffer` kept the firmware buffer.

That BIOS is AtomBIOS master format 2. The old object-header walk counted 235 paths and stopped on `usSize`. The driver now reads a display-object table of revision 1.4 or newer as a flat path list, takes the GPIO pin LUT from index 12, treats a missing `GPIO_I2C_Info` as normal, runs `SetDCEClock` 2.2 with the 2.1 argument block, and ignores a `CONFIG_MEMSIZE` of 0 or above 65536 MB in favour of the PCI BAR. eDP falls back to the boot loader's VESA EDID when AUX fails. Raven does not write Evergreen memory-controller registers. On DCN (`RADEON_RAVEN` and later) it also does not program the DCE 5 CRTC registers. The image built at 15:35 Europe/Amsterdam on 3 Nov 2026 contains the probe and was written to the USB stick. It does not contain the CRTC skip. A later image, jammed at 15:59 Europe/Amsterdam the same day (exit 0, 1176 targets), contains the CRTC skip. That image has not been written to the stick. Neither image has been booted. Do not claim `radeon_hd` drives the panel until a later syslog shows a mode. A table match is still modesetting, not command submission and not RADV. A bad modeset can leave the panel black until reboot.

Those six sources live in `distro/graphics` and are copied over the Haiku tree by `scripts/apply-radeon.py`. Haiku, Inc. keeps the MIT license on the original work; the copyright and MIT header stay at the top of each file. R5 changes are the `SPDX-Snippet` blocks and are MIT. The syslog lines that start with `R5 radeon_hd` come from that copy. The CPU log writer is a separate R5 program, `distro/cpu/r5_pstate_log.cpp`, MIT.

## Other people’s work

Reuse before rewriting. Do not paste Linux `amdgpu` into the kernel.

- **HaikuPorts Mesa 25.3.6** is the llvmpipe already on the image, plus Lavapipe. Lavapipe is a software Vulkan implementation. A headless Lavapipe demo has been shown by Haiku developers; that is CPU Vulkan, and it was not what the OpenGL probe loaded.
- **Vulkan loader** 1.4.367 is on the image. Loader presence is not a GPU.
- **radeon_hd** (kallisti5 and others) is the display driver to extend for AMD, not a second modesetting stack.
- **RADV** needs a kernel that can allocate GPU memory, submit rings, and signal fences. Haiku does not have that for Vega. Porting RADV alone cannot light the GPU.
- **Intel `intel_extreme`** can mean a picture on older and some recent Intel iGPUs. ANV (Mesa Vulkan) is a separate kernel interface. A working panel is not 3D.
- **NVIDIA.** The in-tree driver is the old one. Experimental Haiku work that talks about NVK or Zink is not in this tree and is not a supported path. Do not treat a forum driver as production, and do not mix it with the Mesa package until the license and the kernel boundary are written down.
- **Zink** (OpenGL on Vulkan) is useful after a real Vulkan device exists. It does not create one.
- **app_server_neo** and similar display-server experiments are reference material. Replacing `app_server` is not required to put a bitmap on a GPU later. Existing apps stay on the current `BView` / `BBitmap` path.

Licenses follow `docs/LICENSING.md`. Mesa and libglvnd are MIT. The Vulkan loader is Apache 2.0. LLVM 21 is Apache-2.0 with the LLVM exception. VirtualBox 7.2.22 additions are GPL-3.0-only; how they ship is `docs/LICENSING.md` and `docs/VBOX-GUEST.md`. Linux kernel DRM drivers are GPL. Importing one into the kernel is an uncertain combination: report it and wait for legal review. Do not reject a better driver only because it is GPL, and do not relicense it.

## Two problems

**Acceleration.** An app or the display server submits GPU work and waits for it to finish.

**Display.** Modes, refresh, more than one monitor, cursor, planes, vsync, and putting a finished frame on the panel.

Either one can exist without the other. Test them separately, then connect them. A Vulkan swapchain that only copies back to a VESA framebuffer is still software presentation.

**Display today** (`DISPLAY-CORE.md`):
- AMD Display Core sets the panel and HDMI up on the 5625U: on by default on a release-supported GPU since 1 Dec 2026, opt-in elsewhere.
- With Display Core on, app_server shows one desktop over both (`multi_screen`, on by default). Each screen has its own scanout buffer in VRAM, and app_server copies each screen's part into it by CPU.
- Not yet: GPU composition per screen, vsync per screen, and seamless boot (tried 1 Dec 2026, froze the machine, removed).

## Reference machine

AMD64 first. The reference GPU is the 5625U’s Vega 7, after its PCI ID is read on the metal (USB boot or a later native boot). ARM64 and RISC-V 64 stay behind that. Do not add abstraction for GPUs nobody can boot.

QEMU and VirtualBox may test the software path and `virtio_gpu` / VESA / `vboxvideo`. They do not count as the 5625U.

## Order

1. **Name the device.** On the 5625U, record the VGA PCI ID from `r5-hardware.txt` on the anyboot EFI partition (FAT, Windows can open it; `listdev` is in that file). Confirm whether this tree’s `radeon_hd` table contains it. No driver change before that.
2. **Picture, software stack unchanged.** If the ID matches, boot the panel with `radeon_hd` (or VESA if it does not). Desktop still painted by `app_server` on the CPU. This is the display milestone, and it is not acceleration.
3. **Software Vulkan.** Done as a CPU test. Lavapipe’s manifest is `add-ons/vulkan/icd.d/lvp_icd.json`. On 1 Nov 2026 the user ran `vulkaninfo --summary` on the 21:36 VirtualBox image. The device was `PHYSICAL_DEVICE_TYPE_CPU`, name `llvmpipe (LLVM 21.1.8, 256 bits)`, driver `llvmpipe`, driver info `Mesa 25.3.6 (LLVM 21.1.8)`. Lavapipe is the ICD; the device string is llvmpipe, not the word Lavapipe. Keep this as the API test and the fallback. vkcube and the Vulkan-Tools mock ICD are not required for this step.
4. **One kernel submission path.** The visible pool is in place for every chip. Raven and Renoir get a ring and a fence word there. Renoir `15e7`, `1636`, and `1638` ask the PSP to load RLC, PFP, ME, and CE when `C2PMSG_81` shows the secure OS, then program the GFX9 ring. The 09:19 stick reached the desktop on the direct path. PFP, CE, and ME were written. Their address registers still read `0xffffffff`. Scratch stayed `0xcafedead`, and the ring registers were restored. The stick written at 09:56 Europe/Amsterdam on 4 Nov 2026 reached the desktop. The PSP accepted RLC, PFP, CE, and ME. Scratch stayed `0xcafedead` and the ring was restored. The ring now also carries the clear-state preamble before that scratch packet. The stick written at 10:57 Europe/Amsterdam on 4 Nov 2026 reached the desktop. Scratch stayed `0xcafedead` and `CP_RB0_RPTR` was `0x98`. The CP ring base remains the framebuffer MC address. The GFXHUB system aperture is widened to cover that window, the way `gfxhub_v1_0` does for Renoir and Cezanne. The aperture default is a zero page in that window. MEC is loaded and left halted. The 13:23 stick reached the desktop. PSP accepted RLC, PFP, CE, and ME, and refused the combined MEC image with status `0x80000203`. The MEC file is now split the way `amdgpu_ucode_init_single_fw` does: body as type 4, jump table as type 5. GC 9.3 does not load MEC2. `jam -q @r5-anyboot` wrote `r5-os-anyboot.iso` at 13:45 Europe/Amsterdam on 4 Nov 2026. That image was written to the General UDisk at 13:48 and reached the desktop. The MEC body was still refused with status 0x80000203. The next image, written at 14:05 Europe/Amsterdam on 4 Nov 2026 and put on the General UDisk at 14:09, sends SETUP_TMR before the firmware. That boot reached the desktop and the TMR command returned status 0xffff0006. The image built at 14:27 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 14:31 reached the desktop. Both SETUP_TMR forms returned status 0xffff0006, and the ring was not submitted. The image built at 14:50 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 14:53 skips SETUP_TMR, keeps going when MEC is refused, and waits for the RLC serdes before the clear-state buffer. That image reached the desktop. The command processor fetched 152 dwords from a read pointer of 0 and stopped. Scratch stayed 0xcafedead. The loaded PFP, ME, and CE were still the renoir blobs. The image built at 15:16 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 15:19 loads green_sardine for 15e7 and 1638, and renoir for 1636 and 164c. That boot reached the desktop. The green_sardine PFP, ME, and CE were accepted, and the read pointer still stopped at 0x98. Scratch stayed 0xcafedead. The image built at 15:52 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 15:56 maps PCI BAR 2 and publishes the write pointer the way gfx_v9_0_ring_set_wptr_gfx does: the 64-bit count in the poll slot, then doorbell qword 0x8b at byte 0x458. A missing BAR still writes the poll slot and uses CP_RB0_WPTR. That stick reached the desktop. BAR 2 is 0xfcf0000000, 2 MiB. The doorbell control read back 0x40000458 and the poll slot read back 914, but both the writeback and CP_RB0_RPTR stayed 0. Scratch stayed 0xcafedead. The 15:19 stick still fetched 152 dwords through CP_RB0_WPTR. The image built at 16:18 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 16:22 sets RCC_DOORBELL_APER_EN before the doorbell store and logs that bit plus the SDMA, IH and MMSCH ranges. That stick reached the desktop. The aperture read 0 and then 1. The SDMA, IH and MMSCH ranges read 0. The MMIO read pointer was 0x80 immediately after the doorbell and 0x98 after 100 ms. The writeback stayed 0. Scratch stayed 0xcafedead. The image built at 17:02 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 17:07 submits the scratch packet alone, then the preamble and context control, then one context register. A completed single register is bisected up to the 212 values of the first SET_CONTEXT. The 914-dword stream is still submitted last. That stick reached the desktop. The scratch probe stopped with both read-pointer samples at `0x3` and scratch `0xcafedead`. The preamble probe published write pointer 8, the one-register probe published 11, and both read back `0x98`, which is past those write pointers. The 914-dword probe also stayed at `0x98`. A doorbell of 0 between probes wraps the 1024-dword ring once the read pointer is 3, so the short rings were not isolated. The image built at 17:33 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 17:37 removes those probes. The ring holds the three-dword scratch packet from gfx_v9_0_ring_test_ring and one doorbell publishes write pointer 3. The clear-state stream is not written into that buffer. The calls are marked REMOVE-GFX9-SCRATCH-TEST. That stick reached the desktop. The read pointer was `0x3` immediately and after the wait, the write pointer was 3, and scratch stayed `0xcafedead`. The three dwords were fetched and `SCRATCH_REG0` did not change. The image built at 17:55 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 17:59 puts the preamble and context control in front of that scratch packet. The write pointer is 8. The 212 context registers are not in the buffer. The calls stay marked REMOVE-GFX9-SCRATCH-TEST. That stick reached the desktop. The read pointer was `0x8` immediately and after the wait, the write pointer was 8, and scratch stayed `0xcafedead`. All eight dwords were fetched. The preamble and context control did not make the scratch write land. The image built at 18:18 Europe/Amsterdam on 4 Nov 2026 runs three rings in one boot, still marked REMOVE-GFX9-SCRATCH-TEST. The package inside that ISO was checked: the accelerant contains GFX9 ring tests. It was written again to the General UDisk at 18:46. The first is SET_UCONFIG plus NOPs with write pointer 256, past one fetch block of 128 dwords. The second is WRITE_DATA to register 0xC040, also write pointer 256, in a fresh buffer. The third is the 914-dword clear-state stream, also in a fresh buffer. The command processor is halted and the read pointer is forced to 0 before the second and third doorbells. A doorbell of 0 is written only when that readback is 0. The log lines start with try. That stick reached the desktop. The uconfig ring, write pointer 256, stopped at read pointer 0x98 with scratch cafedead. The read pointer could not be forced back to 0, so the write-data ring and the clear-state ring were not submitted. The image built at 19:20 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 20:22 forces GRBM_GFX_CNTL to 0 and sets VMID 0 SH_MEM_CONFIG to 0x1018 and SH_MEM_BASES to 0 before the doorbell, then logs GRBM_STATUS, CP_STAT, CP_INT_STATUS and the VM fault registers at the stall. That stick reached the desktop. SH_MEM read back 0x1018 and scratch stayed cafedead. CP_STAT was 0x80808200: the PFP and the register interface were busy, the ME was not. There was no VM fault and no opcode error. GRBM_STATUS2 0x50000008 is ME0 pipe 1 fifo level 8, CPF_BUSY and CPG_BUSY. RLC_BUSY is bit 24 and ME1 pipe 2 is bit 8, and both were clear. The open RSMU request is the graphics register write. The 22:03 stick reached the desktop. Mode 2 answered 1. The PSP accepted the RLC 2.1 lists, RLC, PFP, CE and ME. Scratch stayed `cafedead` and the read pointer stopped at `0x98`. `RLC_GPM_GENERAL_6` stayed `0x59` while the file version is `0x3c`, and the system aperture was moved from `0x3d0000` to `0x20400`. The image built at 22:41 Europe/Amsterdam on 4 Nov 2026 and written to the General UDisk at 22:46 reached the desktop. `FB_LOCATION` read `0xf400-0xf41f`, the aperture was left at `0x3d0000-0x3d0800`, and `SETUP_TMR` and the MEC body returned status `0x0`. Scratch stayed `cafedead` and the read pointer stopped at `0x98`. `CP_STAT` is `0x80008200`. The image written to the General UDisk at 23:22 Europe/Amsterdam on 4 Nov 2026 turns on the GFXHUB L1 TLB and L2 cache before that ring and submits the 914-dword clear-state stream first. That stick reached the desktop. `L1_TLB` became `0x3d59` and `L2_CNTL` became `0x80603`. Scratch stayed `cafedead` and the read pointer stopped at `0x98`. `CP_STAT` is `0x84808200` and `CP_CPF_STALLED_STAT1` is `0x1`. Memory beyond the BAR, GART, and a fault that does not panic are still open. This is not a Linux DRM dump. Navi does not use the GFX9 ring registers. The first packet executed on the 5625U on 5 Nov 2026: the stick written at 08:11 Europe/Amsterdam, and the same image booted again, both left scratch `0xdeadbeef` with the read pointer at `0x392`. MEC is started before that ring. The ring stays off unless the driver settings say `gfx9_ring true`. Tonga through Vega 20 are not claimed. The IP-discovery row is compiled out. A DCN chip without the boot framebuffer is not claimed. `ECO_BITS` and the type-2 NOP padding are the known differences above.
5. **One Vulkan ICD** (RADV, through the R5 DRM library in `docs/GPU-ARCHITECTURE.md`) whose `vulkaninfo` names that GPU, not Lavapipe. A triangle that stays correct for a while, with the GPU actually busy.
6. **Present.** The same triangle on the panel, vsync noted, fallback to the software bitmap if init fails.
7. **Desktop.** Only after (5) and (6). app_server keeps its design and its API. It gets a GPU mode next to the CPU mode, never mixed in one session: first the last copy (M8), then compositing on the GPU (M11), then the GPU drawing everything through Skia (M12). The CPU mode (Painter) stays as the fallback. Plan and rules: `docs/GPU-ARCHITECTURE.md`, "2D in app_server".

OpenGL apps keep the Mesa 25 / libglvnd path. Experimental ICDs are not required to boot.

## GFX9 ring on GC 9.3 (fixed)

This is the sequence in the code after the test scaffolding came out. The 08:11 boot and the repeat boot are the evidence. A step that differs from an earlier outline is the step the code writes.

1. Mode 2. `smu_v12_0_mode2_reset`. Message `PPSMC_MSG_GfxDeviceDriverReset` (`0x1E`), argument 2, through MP1 `C2PMSG_90`. The mailbox has to answer 1.
2. PSP v12, `GFX_CMD_ID_LOAD_IP_FW`, after `GFX_CMD_ID_SETUP_TMR` (command 5, 4 MiB). Order: CE type 3, PFP type 2, ME type 1, MEC body type 4, MEC jump table type 5, RLC list 22, list 20, list 21, then RLC_G type 8. RLC_G is what starts the RLC. MEC2 is not sent on GC 9.3. Then, when the radeon_hd setting `dcn_psp_dmub_first` is on (default on `0x15e7`), the display firmware `green_sardine_dmcub.bin` as type 51 (`GFX_FW_TYPE_DMUB`), after RLC_G and before the ring, as Linux `psp_load_non_psp_fw()` does (DMCUB comes after every GFX ucode in `AMDGPU_UCODE_ID`). Owner-approved 30 Nov 2026 for AMD Display Core (`DISPLAY-CORE.md`). The result is published in the shared info (`dmub_psp_loaded`, `dmub_fw_version`, `dmub_psp_status`), and the kernel sets 1 MiB of VRAM aside for the DMUB windows after the whole start (`dmub_window_*`). Verified 30 Nov 2026 on stick 72: the DMCUB at status 0, then `GFX9 scratch 0xdeadbeef` and `fence landed` (`CHANGELOG.md`).
3. RLC stop, clear-state buffer, F32 start. `gfx_v9_0_rlc_stop`, `gfx_v9_0_rlc_resume`. `RLC_CNTL` bit 0 is left set.
4. MEC start. `CP_MEC_CNTL` (`0x008d`) is written 0 and the driver waits 50 µs, the same as `gfx_v9_0_cp_compute_enable(true)` inside `gfx_v9_0_kiq_resume` before `gfx_v9_0_cp_gfx_resume`. Both MEC PSP items have to return status 0. This step stays.
5. `FB_LOCATION` is read and not written. The system aperture is widened only when it does not already cover the framebuffer. `MC_VM_MX_L1_TLB_CNTL` becomes `(read & ~0x00003879) | 0x00003859`. `VM_L2_CNTL` sets bits 0 and 1, clears bit 8 and bit 18, sets bits 19–20 to 1, and clears bits 21–25. `VM_L2_CNTL3` is `0x80130009`. The twelve golden rows are written, and the last is `GCEA_PROBE_MAP` `0x070c` = `0x0000cccc`.
6. The ring is 914 dwords: the clear-state stream, then one `SET_UCONFIG` of scratch `0xDEADBEEF`. Doorbell qword byte `0x458`. Poll slot at the fence page plus 512. Writeback rptr at the fence page plus 256. `CP_RB0_CNTL` is the buffer-size encoding for that ring: 8 KiB, value `0x80a` (RB_BUFSZ 10, RB_BLKSZ 8), Linux's GFX ring size, since the owner's decision of 15 Dec 2026 (GPU performance round 1, K6); 4 KiB and `0x709` before. The first fill and its 914 dwords are unchanged. `GRBM_GFX_CNTL` is 0. `SH_MEM_CONFIG` is `0x1018`. `SH_MEM_BASES` is 0. `CP_RB0_VMID` is 0. Max context is 7. Device id is 1.
7. Before the ME is unhalted, the driver reads those registers back. Every mismatch is logged as `GFX9 ring contract:`. A mismatch restores the ring and does not ring the doorbell. `VM_L2_CNTL` is compared with mask `0x03fc0103` and expected `0x00080003`, which is the set of bits step 5 writes. `SH_MEM_BASES` is in that readback as well. The doorbell range upper is written `0x0ffffffc` and is not part of the readback mask.
8. One doorbell of write pointer 914. Success leaves the CP and MEC running.

The fence page is not cleared as a page. Programming the ring stores 0 at `+256` (read-pointer writeback, 64 bit) and `+512` (poll, 64 bit). Since the owner OK of 20 Nov 2026 it also stores 0 at `+2048` (user fence, 64 bit) and `+2064` (irq fence, 32 bit), before the same visible flush of that page. The cond-exec dword at `+2080` is not written. The sequence slot at `+1088` is not cleared here. `r5_next_sequence` returns one more than the low 32 bits it finds, and K1, the K2 DMA and the K2 indirect buffer each take one. A zero page ends at 3 (sticks 60 and 62). All ones wrap in those 32 bits, so the first boot ends at 2 and each later boot that keeps the page adds 3: stick 64 was 2, then 5, 8 and 11. Stick 61 ended at 16843012 (`0x01010104`, three above `0x01010101`). Stick 63 ended at 3132733624 (`0xBABABAB8`). On every stick 64 boot the user fence read `0xffffffffffffffff` before any user job. The first pipeline sync waits for 0 there. Stick 65 (20 Nov 2026, merge `3aa387f809` of #4475) booted it on the 5625U: on all five `boot-next m13f` boots K1 was ok, scratch `0xDEADBEEF` landed and the K2 fence landed. The first boot started at sequence 16777218, so the page still held old values, and RADV did not stall.

The ring is off unless `/boot/system/settings/kernel/drivers/radeon_hd` contains `gfx9_ring true`. Userland `load_driver_settings("radeon_hd")` opens `B_USER_SETTINGS_DIRECTORY` plus `/kernel/drivers/` plus the driver name (`src/system/libroot/os/driver_settings.cpp`). The image does not ship that file. Tonga through Vega 20 are not claimed. The IP-discovery row is not compiled in. A DCN chip with no boot framebuffer returns `B_ERROR` from `radeon_hd_init`. `device_open` returns that error. `AccelerantHWInterface` then asks for the next graphics device, and once the index passes the published devices it opens VESA or the framebuffer.

Tested: the 08:11 stick, the repeat boot, boot 1 on 5 Nov 2026 with `gfx9_ring true` (`GFX9 ring contract verified`, `fence landed`), and boot 2 the same morning without that file (`GFX9 ring off`, no mode 2, no PSP load). The DMCUB in step 2: stick 72 on 30 Nov 2026 (`PSP first-pass green_sardine_dmcub.bin ver 0x0101002b type 51 … status 0x0`, then `GFX9 scratch 0xdeadbeef rptr 0x392 dwords 914, fence landed`), and stick 73 the same evening with the same lines and Display Core using the machine; the HDMI branch's sticks 68 to 70 sent the same PSP item. With `dcn_psp_dmub_first false` step 2 is the list without it. Changing this sequence requires a new boot on the 5625U that lands the fence, recorded in CHANGELOG.md.

## GFX9 workload on GC 9.3 (fixed)

This runs only after the fence above is `0xDEADBEEF`. The first ring, its registers, the PSP load and the firmware blobs stay as they are. The next packets are written at the current write pointer, over the type-2 padding. A submission that passes the end of the 8 KiB ring wraps. The index and the space check are in `GFX9 kernel on GC 9.3 (fixed)`.

The same settings file has to contain `gfx9_workload true`. The image does not ship that file. With the ring on and this key absent, the log is `GFX9 workload off` and the first ring is unchanged. `gfx9_paint` is not a setting. Nothing is drawn into the firmware picture.

Fence page, 4 KiB. The first ring already uses `+0` for the scratch word, `+256` for the read-pointer writeback, and `+512` for the write-pointer poll. The workload adds four slots, 64 bytes apart, each below 4096:

- `+1024`, the indirect-buffer writeback, 32 bit
- `+1088`, the fence sequence, 64 bit
- `+1152`, the start timestamp, 64 bit
- `+1216`, the end timestamp, 64 bit

One submission is 12 dwords:

1. `PACKET3(INDIRECT_BUFFER, 2)`
2. indirect-buffer address, low, aligned down to 4
3. high half, masked to 16 bits
4. `INDIRECT_BUFFER_VALID` plus the indirect-buffer length, vmid 0
5. `PACKET3(RELEASE_MEM, 6)`
6. the four EOP actions, event `0x14`, event index 5
7. `DATA_SEL(1)`, no interrupt
8. sequence address, low
9. sequence address, high
10. sequence, low
11. sequence, high
12. 0

The sequence starts at 1 and increases by one. The CPU writes 0 into `+1088` before each submission. A miss writes `CP_ME_CNTL` with the halt mask and does not restore the stage-1 registers. The scanout stays the firmware picture.

The first indirect buffer is 5 dwords: `WRITE_DATA` to `+1024` with destination select 5, write confirm, and data `0xDEADBEEF`. The CPU writes `0xCAFEDEAD` there first. Success is writeback `deadbeef`, the seen sequence equal to the submitted sequence, and the read pointer equal to the new write pointer `0x39e` (926).

The fill comes after that check. The CPU zeros 8 MiB. The first fill submission writes the GPU counter to `+1152`, one `DMA_DATA` of 1 MiB, then the counter to `+1216`. The second does the same around eight 1 MiB packets, so the whole 8 MiB. `DATA_SEL(3)` is the 64-bit GPU counter from Linux v6.12 `soc15d.h`. One fill packet is 7 dwords: `PACKET3(DMA_DATA, 5)`, `CP_SYNC` with destination select 0, source select 2 and engine 0, the constant `0xA5A5A5A5`, a zero source high half, the destination address, and `CMD_RAW_WAIT` with byte count `0x100000`. The byte count is bits 20:0. `CMD_DAS` is not set. Linux `gfx_v9_0_ring_emit_ib_gfx` does not set `INDIRECT_BUFFER_VALID`. These submissions do.

Tested on the Ryzen 5 5625U, 5 Nov 2026. The stick sha256 `2a5cb8dbc5cfcd52af5d74a6e1149b0f563ba313876ce3ff6a2909786ff6295a`, written at 10:05 Europe/Amsterdam, reached the desktop with `ib_wb deadbeef`, `ib_seq 1 seen 1` and `ib_rptr 0000039e wptr 0000039e`. The stick sha256 `221a4837006941b4f23981db9ef35bb831bb05404a1b70ebb247fba1f252e9a4`, written at 10:59 Europe/Amsterdam, repeated that and then recorded `dma_1m_bad 0 ticks_1m 8470`, `dma_8m_bad 0 ticks_8m 67209` and `dma_ratio 7.9`. A boot with the ring on and `gfx9_workload` absent was not repeated after this fill.

## GFX9 compute on GC 9.3 (fixed)

This is milestone M2. It runs only after the fence and the indirect-buffer check above. The first ring, its registers, the PSP load, the firmware blobs, and the workload packets stay as they are. The new packets are written at the current write pointer. A submission that passes the end of the 8 KiB ring wraps, as in `GFX9 kernel on GC 9.3 (fixed)`.

The same settings file has to contain `gfx9_compute true`. The image does not ship that file. With the ring on and this key absent, the log is `GFX9 compute off`. `gfx9_workload` is independent. This stick does not set it, so the DMA fill does not run. If both are set, the fill runs only after the four dispatches and uses sequences 6 and 7. The workload-only path still uses sequences 2 and 3.

The shader source is `gfx9_compute.s`. `gfx9_compute_shader.h` is generated from that file and is not edited by hand. The recorded command is Ubuntu LLVM 18.1.8: `llvm-mc -triple=amdgcn-amd-amdhsa -mcpu=gfx90c -mattr=-xnack -filetype=obj gfx9_compute.s -o gfx9_compute.o`. `r5_empty` is `s_endpgm` (4 bytes, `0xbf810000`). `r5_fill` is 36 bytes. Both kernel descriptors have `COMPUTE_PGM_RSRC1` `0x000c0000` and `COMPUTE_PGM_RSRC2` `0x00000084` (`USER_SGPR` 2, `TGID_X_EN` 1, `TIDIG_COMP_CNT` 0). The shader address is 256-byte aligned. `COMPUTE_PGM_LO` is that address shifted right by 8.

One compute indirect buffer is 73 dwords. The order is `ACQUIRE_MEM`, `SET_UCONFIG_REG` of `GRBM_GFX_INDEX` to broadcast `0xe0000000` (offset `0x200`), the `SET_SH_REG` block, a GPU-counter `RELEASE_MEM`, `DISPATCH_DIRECT` with `COMPUTE_SHADER_EN`, `EVENT_WRITE` of `CS_PARTIAL_FLUSH` (7, event index 4), and a second GPU-counter `RELEASE_MEM`. `GRBM_GFX_INDEX` is not read over MMIO. The submission is the same 12 dwords as the workload, including `INDIRECT_BUFFER_VALID`.

Sequence 1 is the indirect-buffer check. Sequence 2 is one group of `r5_empty`. Sequence 3 is one group of `r5_fill` (64 threads) into 4 KiB that the CPU filled with `0xCAFEDEAD`. Sequence 4 is 16384 groups (1,048,576 threads, 4 MiB). Sequence 5 is 65536 groups (4,194,304 threads, 16 MiB). Thread `i` stores `i * 3 + 7`. The rest of the 4 KiB buffer stays `0xCAFEDEAD`. Timestamps reuse `+1152` and `+1216`. A miss logs the stage and halts `CP_ME_CNTL`. It does not run a later stage and does not restore the stage-1 registers. The ring use is 914 + 12 + four times 12 = 974 dwords.

Tested on the Ryzen 5 5625U, 5 Nov 2026. The stick sha256 `e978a0c67f23d3d3104c1ad641e55e906373f5d6a53cdf87a334fe0a4f5de410`, written at 12:03 Europe/Amsterdam, reached Tracker with `GFX9 ring contract verified`, scratch `0xdeadbeef`, read pointer `0x392`, `ib_wb deadbeef`, `ib_seq 1 seen 1`, `ib_rptr 0000039e wptr 0000039e`, `compute_c0 ok seq 2 seen 2`, `compute_c1 ok bad 0`, `compute_c2 ok bad 0 ticks 16664`, `compute_c3 ok bad 0 ticks 65426` and `compute_ratio 3.9`. The readback was `pgm f4010030 00000000`, `rsrc 000c0000 00000084`, `threads 64`, `user 01004000 000000f4`, `se0 ffffffff`. There is one boot-loader welcome and no panic. The scanout was not changed. A boot with `gfx9_compute` absent was not run. Other AMD GPUs, VirtualBox, ARM64 and RISC-V were not tested.

## GFX9 kernel on GC 9.3 (fixed)

This is milestone M3. The first ring, the workload packets and the compute packets stay as they are. The same settings file has to contain `gfx9_kernel true` together with `gfx9_ring true`. The image does not ship that file. The PCI id has to be `15e7`, `1636` or `1638`. The kernel maps only the visible pool, with kernel protection and write combining, and the accelerant then logs `GFX9 owned by the kernel` and does not start the command processor. A second open in the same boot logs `GFX9 kernel start already done this boot` and does not start it again. `gfx9_irq` and `gfx9_gart` default to false. With `gfx9_kernel` off, the driver maps nothing extra.

`gfx9_irq true` asks for one MSI vector and enables the Vega10 interrupt ring 0 and `CP_INT_CNTL_RING0`. The K1 packet is the same 12 dwords as the workload, with `INT_SEL(2)`. Success is an end-of-pipe interrupt, client `0x14`, source 181, ring 0.

`gfx9_gart true` places a 256 MiB window immediately under the framebuffer. `MC_VM_AGP_BOT` and `MC_VM_AGP_TOP` are read and not written. Bot 0 and top 0 are the window `0`-`0x1000000`. A GART block that overlaps that window is refused. The page-table base is `(MC_VM_FB_OFFSET << 24) + tableOffset`, then `AMDGPU_PTE_VALID`. The address is rejected when it fails the mask `0xFFFF00000000003F`. A system page is valid, system, snooped, executable, readable and writable, with `MTYPE_UC` (3) at bit 57. After the table is filled, the CPU issues an `sfence` and reads the last mapped PTE back before `VM_CONTEXT0_CNTL` and before the TLB flush. The invalidate request for VMID 0 and flush type 0 is `0x007c0001`.

The DMA packet and the check both use `kK2Pattern` (`0xA5A5A5A5`). The CPU first fills the 1 MiB buffer with `0xCAFEDEAD`. The log is the first four dwords, then the count equal to the pattern, the count still `0xCAFEDEAD`, and the count of anything else. The GART indirect buffer runs only when the submission landed and every dword matches. That buffer is five dwords of `WRITE_DATA` of `0xDEADBEEF`.

The ring is 2048 dwords (1024 before 15 Dec 2026). The write pointer keeps counting. Dword `i` of a submission is stored at `(wptr + i) & (dwords - 1)`. The doorbell and the poll slot receive that continuing write pointer. Space is `ringDwords - (wptr - rptr) - 1`. The read pointer is `CP_RB0_RPTR`, since 20 Nov 2026: the 64-bit writeback at the fence page plus 256 stayed at the kernel-stage value on sticks 61 and 63 while the register moved, and a stale value masked into the ring can sit ahead of the real read pointer. The writeback is still programmed, and the `gpu_debug` room line prints it. The first fill of 914 dwords is not rewritten. The host test checks the twelve indexes from 1022: 1022, 1023, then 0 through 9.

`radeon_hd_uninit` calls `r5_gfx9_kernel_stop` before any `delete_area`. Stop halts the command processor (ME, PFP and CE) and the MEC, writes the saved `VM_CONTEXT0_CNTL` when K2 stored one, issues the same TLB invalidate, clears `IH_RB_CNTL` and `CP_INT_CNTL_RING0`, removes the interrupt handler, turns MSI off, and then deletes the system area and the pool mapping. Linux v6.18 also stops the RLC, disables all 16 VM contexts, and asks the PSP to release the TMR and its ring. That comparison is `docs/GPU-M6.md`. The stop order here is unchanged.

These keys stay opt-in. GC 9.3 is not `release-supported`, and the GPU is not the default.

Tested on the Ryzen 5 5625U, 5 Nov 2026. The stick sha256 `7f137a27d566fa2493648b1852e92620baf1c404cad43f8f71da98a1e4e85d47`, written at 15:29 Europe/Amsterdam, reached the desktop. The lines are `k0 ok fence`, `k1 ok msi irq 61 eop 1 client 20 src 181 ring 0`, `k1_wait_us 1132`, `k2 map count 8 pages 256`, `k2 ptb 0000000812c18001 got 12c18001 00000008`, `k2 inv 007c0001`, `k2 ok gart`, `k2 dma a5a5a5a5 a5a5a5a5 a5a5a5a5 a5a5a5a5`, `k2 dma pattern 262144 cafe 0 other 0`, and `k2_ib wb deadbeef seq 10 seen 10`. There is no `k2 fault` line. The user shut that session down and reported no panic. The syslog exported while the desktop was up does not contain the stop lines. A boot with `gfx9_kernel` absent was not run. Other AMD GPUs, VirtualBox, ARM64 and RISC-V were not tested.

## GFX9 reset on GC 9.3 (fixed)

Fixed on 13 Nov 2026 by the M10 stick, round 5, on the 5625U (`0x15e7`). Do not change this order, the PSP ring stop, the reset frame, the restart or the hang policy unless the user asks; a change needs a boot on the 5625U that passes boots 2 and 3 of the M10 stick (`check`), recorded in `CHANGELOG.md`, and an update of this section. The sections above do not change: a reset runs them again, it does not edit them.

A hang is a GFX job whose fence is still out after the watchdog, 10 s, the same as `amdgpu.lockup_timeout`. A job whose fence a later job already passed is not a hang (`r5_fence_reached`: at or past, never equal). The policy is one pure function, `r5_hang_step()` in `r5_hang.h`. Order after the first hang of a boot:

1. `radeon_hd: gpu hang ring gfx seq <n> after <ms> ms`. Every file with a context is marked lost. Parked buffers stay until the reset has stopped the CP.
2. The mode-2 reset from the kernel (`r5_gfx9_kernel_reset`, `r5_smu12_mode2_reset()` in `r5_smu12.cpp`, after Linux v6.12 `smu_v12_0_mode2_reset` and `smu_cmn_send_smc_msg_with_param`), without the GPU lock; every other path that can reach the chip waits. The interrupt ring is switched off: `IH_RB_CNTL` (OSS) = 0 and `CP_INT_CNTL_RING0` (GC) = 0. These two writes are new in this draft, in no fixed section; the restart programs both again through K1 as at boot. Then the PSP ring is stopped, as Linux v6.12 `psp_suspend()` does before a reset (`psp_v12_0_ring_stop()`: `GFX_CTRL_CMD_ID_DESTROY_RINGS` `0x00030000` to `C2PMSG_64`, 20 ms, then bit 31 within 100 ms): `radeon_hd: reset psp ring stop ok|timeout <hex>`. Without it the M10 stick's boot 2 (13 Nov) had `reset mode2 ok`, then `PSP ring init 0x80020115` in the restart, `k0 fail fence` and `gpu off until reboot: reset failed`. The 64-byte PCI header is kept and bus mastering cleared. Then wait for a non-zero `C2PMSG_90`, write 0 to it, `C2PMSG_82` = 2, `C2PMSG_66` = `0x1E`, and wait at least 2 s for 1. `radeon_hd: reset mode2 before <hex> after <hex>`. The header goes back, the command word last. Then `RCC_CONFIG_MEMSIZE` (NBIO segment 2, `0x00c3`) is read until it is not `0xffffffff`, at least 100 ms: `radeon_hd: reset mode2 memsize ok|timeout after <n> steps`. That frame is Linux v6.12 `amdgpu_device.c:5188-5242` (`amdgpu_device_mode1_reset`); Linux's Renoir mode-2 path sends the message without it. Then `radeon_hd: gpu reset mode2 ok` or `failed`.
3. `r5_gfx9_kernel_restart()`, without the GPU lock: `r5_gfx9_prepare` and `r5_gfx9_start` unchanged (the soc15 reset-on-init step, the PSP load (including the DMCUB of step 2 when `dcn_psp_dmub_first` is on; the shared-info result is refreshed, the DMUB window is kept), MEC before the GFX ring, the 914-dword ring, the fence and its readback check), `k0 ok fence`, then K1 (the handler and the MSI vector from boot stay; the ring is programmed again; only here are the end-of-pipe counts from before taken first) and K2 with the GART, `k2 ok gart`. K1 at boot is unchanged. VMID 1 is programmed again on its next use from its existing page tables. The new user fence reads the last sequence before the reset. File VMIDs keep their owners and flush on their next use. After a restart that worked every parked buffer is freed. A restart fails when `k0`, K1 (with `gfx9_irq`) or K2 (with `gfx9_gart`) fails; that counts as a failed reset (`gpu off until reboot: reset failed`), with no self-test line.
4. The self-test: the stage P marker, one `WRITE_DATA` through VMID 1 and its read-back, `mark selftest ok <n> ms` (a wrong read-back adds `mark selftest readback <hex>`). Then `radeon_hd: gpu selftest after reset ok` or `failed`.
5. New contexts and submits work again. The guilty file keeps `R5_GPU_CAP_GUILTY` while it is lost; when it destroys its context, lost and guilty are cleared. A file that was lost gets `ECANCELED` on submits and waits, and `R5_GPU_CAP_LOST` in `GET_INFO`, until it destroys its context.

A second hang, a failed reset or a failed self-test: `radeon_hd: gpu off until reboot: <second hang|reset failed|selftest failed>`. The `gpu_hang_test` pages are freed (the hang word is set to 1 first). Parked buffers are freed only when the mode-2 reset of this hang worked; after a second hang or a failed reset they stay allocated until reboot, because the CP may still reach them. Then the node refuses new contexts (`ECANCELED`) and submits, and `GET_INFO` reports `R5_GPU_CAP_LOST` without `R5_GPU_CAP_RENDER` for every file.

Each restart takes new ring, fence, interrupt-ring and GART pages from the boot pool. There is at most one restart per boot.

The fault line is `radeon_hd: vm fault vmid <n> addr <hex> status <hex>`, at most once per second. The status is read and cleared only for a printed line, so it is the first fault since the last line. The M5 lines `vm fault pasid <n> vmid <n> addr <hex>` and `vm fault pasid <n> unknown addr <hex>` stay one per fault. The status is `VM_L2_PROTECTION_FAULT_STATUS` of the GFX hub only (R5 submits on the GFX ring), after one dummy read (Linux v6.12 `gmc_v9_0.c:656-665`). The register write is `VM_L2_PROTECTION_FAULT_CNTL` |= 1, bit 0 `CLEAR_PROTECTION_FAULT_STATUS_ADDR`, as `WREG32_P(hub->vm_l2_pro_fault_cntl, 1, ~1)` (`gmc_v9_0.c:675-676`). Linux never clears that bit again, and neither does R5.

`gpu_hang_test <n>` (off by default, a test switch): after the last call of the sign-in self-test, the kernel submits n jobs one after another that never finish: one `WAIT_REG_MEM` (memory, equal to 1) on a GTT dword that stays 0 (`r5_hang_ib.h`, checked by `scripts/check-pm4.py`). The next job goes out only after the GPU came back. Each must give one hang line and one reset.

Owner-approved change (21 Nov 2026, PR #4488, pending 5625U stick verification with `gpu_hang_test`): `gpu_retire_thread()` in `r5_gpu_core.cpp` sleeps with `B_INFINITE_TIMEOUT` when no GPU jobs are in flight and `gpu_hang_test` is not armed, and wakes immediately on job submit via `r5_gpu_retire_wake()`. Whenever any job is live (or `gpu_hang_test` is armed), the 1 s watchdog timeout remains active so a lost interrupt or hung job is still detected after 10 s (`kWatchdogUs`). The reset order, PSP ring stop, mode-2 reset frame, restart, and hang policy (`r5_hang_step()`) are unchanged. Pending a 5625U stick run with `gpu_hang_test` proving the hang is still detected and reset.

Recorded on the stick (round 5). Boot 2 (`gpu_hang_test 1`): `gpu hang ring gfx seq 53661 after 10001 ms`, `reset psp ring stop ok 80030000`, `reset mode2 before 00000001 after 00000001`, `reset mode2 memsize ok after 0 steps`, `gpu reset mode2 ok`, then the restart with the second `GFX9 scratch 0xdeadbeef`, `fence landed` and `k2 ok gart`, `gpu selftest after reset ok`, and r5-gl-test (Zink on RADV) and VulkanTeapot (RADV) `pixels ok max 2` after the reset. Boot 3 (`gpu_hang_test 2`): two hang lines and `gpu off until reboot: second hang`; afterwards `egl: opengl llvmpipe: gpu not available`, r5-gl-test `pixels ok llvmpipe only`, VulkanTeapot `pixels ok lavapipe only`. Rounds 1 and 2, without the PSP ring stop, had `PSP ring init 0x80020115`, `k0 fail fence` and `gpu off until reboot: reset failed` after the same reset. Combined stick (13 Nov, image `d0856ac3bf`, syslog with time stamps), a hang in the middle of a session (the isolation test as standard account): `[125.799] gpu hang ring gfx seq 1662 after 10004 ms`, `[125.824] reset psp ring stop ok 80030000`, `[125.825] gpu reset mode2 ok`, `[125.944] gpu selftest after reset ok`: 0.15 s from the hang line to a working GPU, after the 10 s watchdog.

## The GPU around S0ix

**Built 26 Dec 2026, not tested on a computer (#4669).** Only for S0ix, which is off by default (`docs/POWER.md`, section 6), and only on GC 9.3 with the kernel stage, the interrupt and the GART on. From S3 the graphics card still says no. What Linux does comes from a register trace of a whole sleep on an AMD computer (25 Dec 2026, Linux 7.3.6).

The function stays in D0. **No register of the graphics engine is touched for the sleep itself**, as in Linux: no CP or RLC halt, no PSP command, no change of the ring, of its fence or of the GFXHUB. The fixed sequences above are unchanged. GFXOFF is not sent; whether the processor gets to S0i3 without it is what the first test has to show.

**Going to sleep** (`amd_sleep_hook()`, `r5_gpu_sleep()`, `r5_gfx9_sleep_off()`):

1. Wait until every job on the ring has ended, with the watchdog's limit of 10 s. A job in a queue that waits for a stopped program stays in the queue. Then `sSleeping` keeps every path away from the chip, as `sResetting` does in a reset.
2. The MMHUB answers, and no screen is drawn any more (`OTG_CONTROL` of the four timing generators). The screens go off before the programs stop, in app_server. Without that part the computer stays awake here.
3. Keep the PCI header, the MSI capability and 169 registers: NBIO, HDP, MMHUB, interrupt ring, SDMA.
4. SDMA off, interrupt ring off with its pointers at 0, the 16 contexts of the MMHUB off, its L1 and L2 off, doorbells off.

An error in 1 or 2 changes nothing in the hardware: the GPU goes on, the computer stays awake, and the notification names the driver. The syslog has the reason.

**Waking** (`r5_gfx9_sleep_on()`, `r5_gpu_wake()`):

1. PCI values that are different go back. Then it waits until the MMHUB answers, at most 1 second, as long as the reset waits for the chip. When it does not answer, nothing is written to the chip and no reset is tried: the GPU is off until the next start, and step 5 decides.
2. The registers go back with the values from before, in the order of Linux: NBIO and HDP, MMHUB, interrupt ring (empty, from 0), SDMA. The syslog says how many registers the sleep had lost, and how many are not back.
3. One job of the kernel, the self-test that also runs after a reset. It has to end, and its interrupt has to come within 200 ms.
4. When it does not, the hang policy decides, as for a job that never ends: the reset above, once for each start of the computer, or else the GPU off until the next start.
5. When the GPU is off after that *and* the display engine does not answer (every read of DMCUB and of the timing generators is `0xffffffff`), the computer restarts as soon as the disks are awake. After the start sleep is off until an administrator turns it on again, as after any wake that failed. The mark on the disk has the reason, so the next start prints it, also when the syslog did not reach the disk before the restart. When the display engine does answer, drawing goes on without the GPU.

### Compared with Linux

`r5_s0ix_regs.h` has the registers. `scripts/test-r5-s0ix-regs.cpp` ran on registers with the values of the trace, and its writes were compared with those of Linux from the moment that SDMA goes off. **R5 writes no register that Linux does not write, and the first write to each comes in the same order.** Of the 171 registers that both write on the way back, the last value is the same in all.

| Difference | Why |
|---|---|
| The contexts of the MMHUB: Linux writes `0x1` and `0x555487`, and `0x2aaa01` and `0x7ffe87` when the picture is back. R5 writes the last value at once | The bits in between report page faults. R5 has only one value, the one from before |
| `VM_L2_CNTL2`: R5 writes it a second time | Its two bits empty the caches. The second time is after every other value of the hub |
| The contexts off, on the way in: Linux writes 0 twice | The same value |
| The page table of the GART, written again in memory | R5's table is in memory that the sleep keeps, and nothing changes it |
| MSI-X vector | R5 uses MSI, which is in the PCI configuration space. It goes back when it is different |
| SMU: address of the driver's table (`0x1a`, `0x1b`) | R5 sends it before the next sensor read |
| SMU: messages for the video blocks, `0x3c`, `0x1c`, `0x15`, `0x2c`, `0x2d` | R5 does not use the video blocks and never sent one of these messages, so there is nothing to undo |
| SMU: display clocks, and everything of the display engine (`0x000` to `0x6ff`, `0x14000` to `0x25fff`, VGA) | Display Core in app_server, not the kernel |
| PSP: one command before the sleep, three after | The trace does not show which. R5 sends none: the PSP and its memory keep their power, and the ring does not change |
| Clock gating of NBIO, HDP, OSS and the MMHUB off before the sleep and on after it (`0x38`/`0x3c`, `0x30a8`, `0x3fd0`, `0x45ec`, `0x586e8`, `0x6818c`, `0x6838c`, `0x69928`) | Linux turned these on at its start and takes them back for the change. R5 never turned them on |
| `SDMA0_F32_CNTL`: Linux reads 0 and writes 0 | Nothing changes |
| `0x3bcc`, the doorbells of the video blocks | Not used, and the read before the write gave the same value |
| `0x3fc4`, empty the read cache of HDP | R5 does this before each read of the sensor table, the only thing it reads through it |

Not known: whether the values of R5 differ from those of Linux where it matters for the sleep, because R5 leaves the MMHUB as the firmware set it up. They go back as they were in any case.

## GFX9 stop at shutdown on GC 9.3 (draft)

An addition after the reset; it changes no step above. Haiku's `system_shutdown()` calls no driver: after `sync()` it restarts or powers off at once. The command processor, the PSP ring and the interrupts then ran on into the firmware's start (the 5625U's caps lock blinked after a restart from R5). Linux stops them in `amdgpu_pci_shutdown()` (`amdgpu_device_ip_suspend`).

- The kernel has R5 shutdown hooks (`r5_shutdown.h`, `r5_register_shutdown_hook()`, at most 8): `system_shutdown()` calls them after `sync()`, newest first, with interrupts on. Since the air/OS robustness port (Dec 2026) the sync and the hooks run in a kernel thread named `shutdown` that `system_shutdown()` watches: 60 s for the sync, 20 s for each hook. A hook that ends within that runs to its end as before; one that takes longer is left running and the machine restarts or powers off without it (`shutdown: a driver's shutdown hook did not finish in N s; going on without it`).
- `radeon_hd` registers one when `r5_gfx9_kernel_start` starts the GFX9 path, and removes it in `r5_gfx9_kernel_stop`. Without the GFX9 path (another GPU, `gpu false`, `gfx9_ring false`) there is no hook and nothing changes.
- The hook, in the reverse of the start order, as Linux: the CP halt (`CP_ME_CNTL` bits 24, 26, 28; `CP_MEC_CNTL` bits 28, 30, the same writes as `r5_gfx9_kernel_stop`), the PSP ring stop (`r5_gfx9_psp_ring_stop`, the reset's), `IH_RB_CNTL` and `CP_INT_CNTL_RING0` = 0, then `VM_CONTEXT0_CNTL` back to the value from before the start and the VM 0 invalidate (as `r5_gfx9_kernel_stop`). Nothing is freed. Bus mastering stays on (Linux clears it only for kexec).
- `radeon_hd: shutdown gpu stop reboot|power off, psp ring stop ok|timeout <hex>` on the serial line (the syslog is written before it).
- M13 addition (17 Nov 2026, not booted): the caps lock still blinked after restarts from RADV boots on sticks 3 and 4. A comparison with Linux v6.12 for Renoir found three steps the hook did not do. `mp1_state` UNLOAD sends nothing on Renoir (`renoir_ppt.c` has no `set_mp1_state`), so it is not one of them. The hook now runs, in this order:
  1. The CP halt.
  2. The RLC halt (`r5_gfx9_rlc_halt`, from `gfx_v9_0_rlc_stop`): `RLC_CNTL` bit 0 off, then the serdes wait from the start.
  3. DESTROY_TMR (`r5_gfx9_psp_tmr_destroy`, from `psp_suspend` → `psp_tmr_terminate`): command 0x7 on the GPCOM ring, only when SETUP_TMR landed and the ring is still up; `r5_gfx9_kernel_stop` forgets the ring (`r5_gfx9_psp_forget`). The PSP fence number now goes up on every submit, also one that timed out.
  4. The PSP ring stop.
  5. Interrupts off.
  6. VM 0 back, then `VM_CONTEXT1..15_CNTL` = 0, as Linux (the saved copy of context 1 is taken after R5's VMID 1 setup, so it cannot be restored).
  7. The VM 0 invalidate.
  8. The GFXHUB GART off (from `gfxhub_v1_0_gart_disable`): `MC_VM_MX_L1_TLB_CNTL` bits 0 and 6 off, `VM_L2_CNTL` bit 0 off, `VM_L2_CNTL3` = 0.

  A second line follows: `radeon_hd: shutdown rlc quiet|busy, tmr destroy ok|failed <hex>, gart off`. The reset after a hang is unchanged: it still sends no DESTROY_TMR.

Not yet booted on the 5625U (17 Nov 2026). Proof: a restart and a power off from R5 without the caps lock blinking, and the next start's `GFX9 scratch 0xdeadbeef`.

## GPU and display around S0ix (design)

**The design (26 Dec 2026, #4669). Steps 1 and 2 are built in pull requests of their own, #6160 and #6161, and not tested on a computer. Step 3 waits for the owner's go, step 4 for a recording (#6162). Nothing of the fixed sequences above changes.** What Linux does comes from the recording of 25 Dec 2026 on the AMD computer (Linux 7.3.6, register trace of a whole sleep). The rest of the sleep is in `docs/POWER.md`, section 6.

**Until this is built the computer stays awake.** `radeon_hd` had no sleep hook when this was written, and `intel_extreme` had none until 29 Dec 2026, so the check before a sleep names the graphics card, nothing is turned off, and the person gets the notification with the reason. That is on purpose: a GPU that loses its registers without anybody setting them up again gives a black screen after the wake.

### What Linux does

- **No register of the graphics engine (GC) is read or written**, not on the way in and not on the way out. During the start there are 789 such accesses, so the trace does see them. Linux turns GFXOFF on during its start (message 7 to the SMU): the engine is then switched off by the firmware whenever it has nothing to do, and the firmware saves and restores it.
- **Going to sleep, in order:** cursor and planes to a black pattern, planes off, power of HUBP and DPP off, backlight off (through DMUB), DisplayPort stream off, the panel to its sleep state over AUX, panel power off, PHY off, OTG off, watermarks, "no display" to the SMU, hot plug interrupts off. Then SDMA off, the interrupt ring off with its pointers at 0, all contexts of the MMHUB off, its TLB and L2 off, doorbells off.
- **Waking, in order:** the MSI-X vector, HDP and doorbells, the whole MMHUB (149 writes), the interrupt ring, the messages of the SMU that give it its table and turn the video blocks on and off, SDMA (without new firmware), the display engine with its power domains, backlight, hot plug, clocks, PHY, link training over AUX, planes. The picture is back 0.65 s after the first write. DMUB goes on where it was: it kept its memory.
- **PSP** gets one command before and three after the sleep. A register trace does not say which. Not known.

### What R5 does then

One sleep hook for the whole driver, in the order of Linux, that only runs for S0ix. S3 is another design: there everything is lost, also the firmware in the PSP and the TMR.

1. **No new work.** The compositor and every program are stopped by then (step "programs"), so no new submission comes. The hook closes the render node's gate (`R5SleepGate`), waits for the last fence of each ring with the limit that the hang policy has, and stays awake when one does not come. It never resets a ring to be able to sleep.
2. **Display off** with Display Core's own calls for a sleep, asked by the power service through app_server before the programs stop. The mode, the scale and the place of every screen stay in memory. (An earlier version of this text named the path of the lid and the timer. That path does nothing on these chips: `radeon_dpms_set()` only remembers it.)
3. **SDMA, interrupt ring, MMHUB off,** each with what the driver has now for its stop, and their settings kept.
4. **The graphics engine is left alone**, as in Linux: no CP halt, no RLC halt, no PSP command, no change of the ring. The stop at shutdown (above) is *not* used for a sleep: it takes the TMR and the PSP ring away, and the only way back from that is the whole start.
5. **PCI:** the function stays in D0. Linux does not put it in D3hot in S0ix either. The core of `docs/POWER.md` leaves display devices alone for that reason.
6. **Wake:** MMHUB, interrupt ring, SDMA, display engine, link training, planes; then the gate opens. The first frame is the lock screen, because Login locked before the sleep.
7. **Is it still alive?** The first thing after the MMHUB is one fence on the graphics ring, with the limit of the hang policy. When it does not land, the existing reset (`GFX9 reset on GC 9.3`) runs. When that fails too, drawing goes on without the GPU, as after a failed reset.

### Decisions for the owner

1. **GFXOFF.** Linux counts on it, and R5 never sends that message (`gfx9_start.cpp`). Whether the processor reaches S0i3 with the graphics engine on is not known. Proposal: first measure without it, with steps 1 to 7. The log of the power controller shows whether the processor got there (#6158). Only then add GFXOFF, sent right before the sleep and taken back right after it, so that nothing changes while the computer is on. It needs its own go and boots on the test computer, because it touches the fixed GFX9 path.
2. **What to do when the picture does not come back.** Proposal: restart the computer when neither the fence nor the reset works *and* the display engine does not answer, because a computer without a picture cannot be used. Open files were written before the sleep.

### Order of the work

1. Display off and on around a sleep, with the engine idle. No GFX9 code. Test: `r5sleep --wake 30`, the picture is back, the log says what the deepest state was.
2. MMHUB, SDMA and the interrupt ring.
3. GFXOFF, only after decision 1 and only when step 2 shows that it is needed.
4. Intel: built in `intel_extreme` ("The screen of an Intel card around sleep"), read from Linux's source. A register recording of a sleep on the Intel computer still does not exist.

## GFX9 user address space (draft)

This section is still a draft. Stick 19 did not draw the teapot without SAM (`pixels MISMATCH`). The register list is what the code programs. The stick lines below are what booted. The K sections above are not part of this draft.

## Render node (draft)

The node is `/dev/gpu/radeon_hd/<n>`, and it is published only when `gfx9_kernel`, `gfx9_irq` and `gfx9_gart` are on. Without those three it does not exist. The interface is API 1.0. The calls, from `R5_GPU_OP_BASE` 30479, are `GET_INFO`, `READ_REG`, `CTX_CREATE`, `CTX_DESTROY`, `BO_CREATE`, `BO_FREE`, `BO_MAP`, `VA_MAP`, `VA_UNMAP`, `CS_SUBMIT`, `FENCE_WAIT`, and the syncobj calls through `SYNCOBJ_TRANSFER`, then `VA_REPLACE`, `VA_CLEAR`, and `SELFTEST` (`R5_GPU_OP_BASE + 23`). `SELFTEST` runs when `gpu_selftest` is true and returns `B_NOT_ALLOWED` otherwise. It does not run on open. A shipped call does not change.

Stick 18 and stick 19 both reached the desktop with this node. On stick 19, `vulkaninfo --summary` exited 0 and named RADV Renoir next to llvmpipe. The SAM teapot submitted indirect buffers `ffff800100284000` (24 dwords) and `ffff800100001000` (752 dwords), `vkQueueWaitIdle` returned 0, and the six sample pixels matched (`pixels ok`, exit 0). The teapot without SAM used the same two buffers, `vkQueueWaitIdle` returned 0, and the samples were `00000000`, `b87214f0`, `00000000`, `00000000`, `00000000`, `00000000` (`pixels MISMATCH`, exit 2).

## VMID 1 (draft)

VMID 1 is one shared address space. The walk is four levels and 48 bits. `PAGE_TABLE_DEPTH` is 3 and `PAGE_TABLE_BLOCK_SIZE` is 0, because `translate_further` is off on GC 9.3. The 6 Nov 2026 Linux capture on this machine logs `vm size is 262144 GB, 4 levels, block size is 9-bit, fragment size is 9-bit`.

| Field | Value | Source |
|---|---|---|
| `virtual_address_offset` | `0x10000` | `AMDGPU_VA_RESERVED_BOTTOM` |
| `virtual_address_max` | `0x800000000000` | `AMDGPU_GMC_HOLE_START` |
| `high_va_offset` | `0xffff800000000000` | `AMDGPU_GMC_HOLE_END` |
| `high_va_max` | `0xffffffffffbfe000` | hole end or the byte size, minus `AMDGPU_VA_RESERVED_TOP` (`0x402000`). v6.18 `amdgpu_vm.h:175` is `AMDGPU_VA_RESERVED_TRAP_SIZE (2ULL << 12)`. The line becomes `(1ULL << 16)` in `31b8de5e55666f26ea7ece5f412b83eab3f56dbb` (`drm/amdgpu: Change AMDGPU_VA_RESERVED_TRAP_SIZE to 64KB`); stable carries it as `4487571ef17a30d274600b3bd6965f497a881299`, which is what v6.18.60 has. R5 keeps the v6.18 value. |

Linux 6.12 `amdgpu_gmc.h` does not reserve the first page of that high range. `gmc_v9_0_get_vm_pde` adds no flags when translate-further is off. The 6 Nov 2026 capture grep does not show whether AMD-Vi was present. A canonical high address and the same address masked with `AMDGPU_GMC_HOLE_MASK` (`0x0000ffffffffffff`) select the same slots. The host walk shows the software slots. It does not show what the hardware did. Adding the filled byte count to a GPU address inside the range does not wrap, and an address inside the hole is rejected.

The root is `VM_CONTEXT1_PAGE_TABLE_BASE_ADDR` (`0x08ed`/`0x08ee`). The end page is `2^36 - 1` (`0x092d`/`0x092e`). `VM_CONTEXT1_CNTL` (`0x0881`) is `0x007ffe07` on the third stick of 6 Nov 2026, and bit 7 (retry) stays off. The identity aperture (`0x0851`–`0x0854`) is empty (`LOW` `0xffffffff`/`0xf`, `HIGH` 0), so an unmapped VMID 1 address faults instead of becoming a system-aperture physical address. `SYSTEM_ACCESS_MODE` stays 3. The TLB flush uses engine 17, the MMIO engine. Engine 0 belongs to the GFX ring. A user job also writes that flush on the ring when the page table changed (on a release-supported GPU only then since stick 1 of GPU performance round 1, `gfx9_flush_on_change`; `false`, and every other GPU, flush on every job): pipeline sync, the page-table base as two `WRITE_DATA` packets with control `0x40100000` (`WRITE_DATA_ENGINE_SEL(1) | WR_CONFIRM`), one `WAIT_REG_MEM` with control `0x143` (write-wait-write on the PFP, request `0x28a3`, ack `0x28b5`), and `PFP_SYNC_ME`, 26 dwords, with no PASID. The register fields are dword offsets `0x2000 + index` (`0x28ed`, `0x28ee`, `0x28a3`, `0x28b5` for VMID 1, engine 0), not the MMIO byte address. VMID 1 through 15 get `SH_MEM_CONFIG` `0x1018` and `SH_MEM_BASES` `0x20001000`. VMID 0 stays bases 0. Stick 19 logged `vmid1 ptb` and no `vmid1 fail`.

`CP_IB1_BASE_HI` keeps bits 15:0. A user indirect buffer writes the full upper 32 bits, as Linux does. On stick 19 the hung U2d buffer at `0xffff800000000000` read back as `CP_IB1` base `0000800000000000`, size 0, offset 0.

A user GTT page is `MTYPE_NC` and `SNOOPED`. `gfx9_wc_gtt` does not change that page-table entry. It changes the CPU mapping of a GTT buffer that asks for `CPU_GTT_USWC`, and on AMD64 the kernel physical map of those RAM pages follows (`docs/KERNEL.md`). On a release-supported GPU the switch is on unless the setting says `false`. Every other GPU stays off unless it says `true`. `CPU_GTT_USWC` is accepted either way and does not change the snoop bit. If the direct map cannot be updated, the buffer stays cached. User VRAM is `MTYPE_NC` on a release-supported GPU since stick 1 of GPU performance round 1 (15 Dec 2026, `gfx9_vram_cached`, `radeon_hd: k1 vram pte … mtype 0`); `gfx9_vram_cached false` keeps it `MTYPE_UC`, and every other GPU stays `MTYPE_UC` unless the setting says `true`. The K2 page stays `MTYPE_UC`. Stick 19 printed `gtt wc area`, `gtt wc clone` and `stage wc area` with `status 0x0`. U2c, a write-combined GTT indirect buffer at `00007fffffffe000`, printed `ok 1 ms`. U2d, the same packet at `0xffff800000000000`, printed `timeout 5000 ms`. The page-table entry was `000000002442f073` (write-combined, no `SNOOPED`) and `fault` stayed 0. Stick 21's U2c, on a fresh write-combined page, hung: the CPU read of that page was zeros before the submit. Stick 22 does not give a RAM area a write-combined type. A new leaf table is filled with `AMDGPU_PTE_EXECUTABLE` (`0x10`). A new directory page is filled with `AMDGPU_PDE_PTE` (bit 54). An unmap (`pte == 0`) unconditionally writes `0x10`, clearing `AMDGPU_PTE_PRT` as well (matching Linux v6.12 `amdgpu_vm_clear_freed()` and `amdgpu_vm_pte_update_flags()`, which test the new flags rather than the old PTE; #5631), and skips missing page-table levels without allocating new tables. `r5_gfx9_vm_map_batch(0)` touches VMID 1 only when a batched map targeted the shared tree (`&sVm`) or `gfx9_flush_on_change` is off (#5631). Stage U prints the variable MTRRs, then U-self, U2a-n, U2a-f and U2b-n. Group B keeps the indirect buffer at a fresh low address: B1 writes VRAM at `0xffff800000041040`, B2 writes GTT there, B3 writes VRAM at `0xffff800000001040`, B4 copies 128 bytes from GTT at `0xffff800000041000` into a fresh low VRAM page, and B5 copies from VRAM at that address. Group A then fetches a VRAM indirect buffer, with the destination on the next page, in this order: A2 `0xffff800100000000`, A1 `0xffffffffffbfc000`, A3 `0xffff808000000000`, A8 `0x01000000`, A7 `0x00100000`, A4 `0xffff8000c0000000`, A5 `0xffff800040000000`, A6 `0xffff800000200000`. C1 is last: a VRAM indirect buffer at `0xffff800000001000` and the next page. Each of those steps prints the page-table words. A miss continues. A busy command processor at 5 seconds stops the series, which is why C1 is last. There is no write-combined step and no `-lx` step. The `clflush` before a GTT indirect buffer is submitted stays.

Stick 25 maps a second CPU window at `MC_VM_FB_OFFSET << 24` for VMID 1 and later. The K sequence keeps the BAR window. Stage U on that stick is the HDP probe first (eight BAR writes, read back through the carveout, then again after `sfence`), then B1, B2, B3, B5, A2, A1, A3, A8, A7, A4, A5, A6, and C1 last. Boot 1 read every probe word back. The carveout stays. The misses are a stale VMID 1 translation, which the ring flush above is for.

## User job (draft)

A user job is the non-MCBP frame Linux puts around the indirect buffers: two `SWITCH_BUFFER` packets, `CONTEXT_CONTROL`, both `FRAME_CONTROL` packets, the indirect buffers, both `RELEASE_MEM` packets, and a closing `SWITCH_BUFFER`. `CONTEXT_CONTROL` follows Linux v6.12 `gfx_v9_ring_emit_cntxcntl`. `load_enable` (`0x80000000`) is always set. `amdgpu_ib_schedule` sets `AMDGPU_HAVE_CTX_SWITCH` when `ring->current_ctx` differs from the job's fence context. R5 keeps that as the open file plus the `AMDGPU_CTX` id. A switch adds `0x8001`, `0x01000000` and `0x10002`, which is `0x81018003`. The same file and the same id again stay at `0x80000000`. Kernel jobs (`mark`, stage P, the copies) are file 0 and id 0, so the first of those loads and a later one of those does not. Each RADV process is its own file, so each gets the load bits on its first job. `AMDGPU_PREAMBLE_IB_PRESENT` on a switch, or `AMDGPU_PREAMBLE_IB_PRESENT_FIRST` without one, also sets `load_ce_ram` (`0x10000000`). A preamble IB is left out only when there is no switch and it is not that first presentation. The ioctl still rejects every IB flag, including `AMDGPU_IB_FLAG_PREAMBLE`, so RADV's jobs do not take that path. `COND_EXEC` and the pipeline-sync `WAIT_REG_MEM` are not written while every client shares VMID 1. The indirect-buffer packet is opcode `0x3f`. The VMID is bits 24–27.

`CP_IB1_BASE_HI` and `CP_IB2_BASE_HI` keep bits 15:0. The dump sign-extends VA bit 47, so `0x800100001000` is read back as `0xffff800100001000` and matches the length stored at submit. With `gpu_submit_log`, each user job logs `system_time()`, whether the VM flush prefix was written, the `cntx` dword, the file and context id, and the first eight dwords on the ring. `gpu_debug` does not print that line. The self-test stage lines carry `system_time()` as well.

The user fence is the kernel MC address of the fence page plus 2048, a 64-bit sequence, `INT_SEL` 0. The interrupt fence is 16 bytes later, 32-bit, `INT_SEL` 2. The fence page is not mapped in VMID 1. Stick 19's SAM teapot reached `vkQueueWaitIdle` 0, so that fence retired. The userspace IB stage after U2d printed `fence timeout` and the watchdog printed `gpu lost watchdog` with `seen` still 37.

`AMDGPU_CTX_OP_QUERY_STATE2` returns 0 while the device is usable. After the watchdog it returns `RESET` and `GUILTY`. The watchdog is 10 seconds. A client timeout does not mark the device lost.

## E2, not applied

Stick 27 run 2 stopped in RADV's `WAIT_REG_MEM` for its own `RELEASE_MEM` (`CACHE_FLUSH_AND_INV_TS_EVENT`). The page at `0xffff800000040000` was still 0. This names the Linux path that write takes, and the VMID-switch work Linux can emit that R5 does not. Nothing in this section is in the ring.

The data dword is written by the command processor. Linux v6.12 `gfx_v9_0_ring_emit_fence` (`gfx_v9_0.c`, from line 5279) builds `PACKET3(PACKET3_RELEASE_MEM, 6)`. The event dword is `CACHE_FLUSH_AND_INV_TS_EVENT` with `EVENT_INDEX(5)` and `EOP_TC_WB_ACTION_EN`. Unless the fence is `AMDGPU_FENCE_FLAG_TC_WB_ONLY`, it also sets `EOP_TCL1_ACTION_EN`, `EOP_TC_ACTION_EN` and `EOP_TC_MD_ACTION_EN`. `DATA_SEL` is 2 for a 64-bit write. That is an end-of-pipe timestamp: the CP writes it through the texture cache and GL2, and the write leaves through the memory client (EA) into the page the packet's VMID translates. The TLB is the GFXHUB TLB of that VMID. These jobs use VMID 1. It is not the VMID 0 TLB and it is not an HDP store. A stale GFXHUB L1 or L2 translation for VMID 1 sends the dword to the previous page.

`amdgpu_ib_schedule` (`amdgpu_ib.c`) calls `amdgpu_vm_flush` before `CONTEXT_CONTROL`. `amdgpu_vm_flush` (`amdgpu_vm.c`, from line 642) returns at once when there is no VM flush, no GDS switch and no pipeline sync. Otherwise, in order:

- `amdgpu_ring_emit_pipeline_sync` when `need_pipe_sync` is true. `amdgpu_vm_need_pipeline_sync` (from line 608) is false for VMID 0. For any other VMID it is true when `job->vm_needs_flush` is set, when the ring has the compute VM bug, when a GDS switch is needed, or when that VMID saw a GPU reset.
- `amdgpu_ring_emit_vm_flush` when `job->vm_needs_flush`, the ring has `emit_vm_flush`, and the page-table address is valid. R5's 26-dword prefix is this GFX9 packet (pipeline sync, the page-table base, the invalidate, `PFP_SYNC_ME`). It is not the rest of this function.
- `amdgpu_gmc_emit_pasid_mapping` when the VMID's PASID mapping is missing or not yet signaled. R5 does not emit this.
- `update_spm_vmid` when `job->spm_update_needed`. R5 does not emit this.
- `emit_gds_switch` (`gfx_v9_0_ring_emit_gds_switch`, from line 4022) when `job->gds_switch_needed`. That writes `GDS_VMID0_BASE`, `GDS_VMID0_SIZE`, `GDS_GWS_VMID0` and `GDS_OA_VMID0` for the VMID. RADV's GFX context can set `gds_switch_needed`. R5 never writes these.
- After a VM flush or a PASID update, `amdgpu_fence_emit` on that flush.
- Two `emit_switch_buffer` packets that `COND_EXEC` must not cover. The body above can sit under `COND_EXEC`. These two cannot. R5's user frame already opens with two `SWITCH_BUFFER` packets. It does not emit this extra pair after the flush.

A cleaner shader can be emitted before that early return, and only when `enable_cleaner_shader`, `emit_cleaner_shader` and `job->enforce_isolation` are all set. R5 does not emit one.

`amdgpu_ib_schedule` also calls `amdgpu_device_flush_hdp` before `emit_cntxcntl`, and `amdgpu_device_invalidate_hdp` after the indirect buffers (`amdgpu_device.c`). On GFX9 the flush function would be `gfx_v9_0_ring_emit_hdp_flush` (from line 5098): a `WAIT_REG_MEM` on the NBIO HDP flush request and done registers, engine 1 (PFP) for the GFX ring, reference `ref_and_mask_cp0`. On x86-64 that function returns before the packet when the device is an APU and not a passthrough. Renoir is that APU, including device `15e7`. `invalidate_hdp` returns on the same condition and does not write a ring packet. So Linux does not put an HDP flush on this machine's GFX ring. The CPU `clflush` of a GTT indirect buffer is a different step. `emit_mem_sync` runs only when the IB has `AMDGPU_IB_FLAG_EMIT_MEM_SYNC`. Stick 27's jobs had flags 0, so that call was not taken.

The GDS switch, the PASID mapping and the SPM VMID update are the VMID-switch packets R5 does not emit. They stay out of the ring until a later stick copies one Linux function.

## Device info (draft)

`GET_INFO` fills the vendor block. `num_rb_pipes` and `enabled_rb_pipes_mask` come from `CC_RB_BACKEND_DISABLE` and `GC_USER_RB_BACKEND_DISABLE`. Stick 19 logged `rb num 2 mask 3` on every read of that pair. One shader engine means `GRBM_GFX_INDEX` is not written. The GC 9.3 chip row (shader engines 1, arrays 1, 8 CUs per array, 2 render backends) is the cross-check. When the carveout is mapped, discovery at the end of that window replaces a field that disagrees and the log says `passport mismatch`. Clocks, `gpu_counter_freq`, and the memory type and width come from the ATOM tables. A missing table leaves those fields 0. Firmware versions still come from the ucode headers. `gb_addr_config` is the `READ_MMR_REG` of `0x063e`. This has not been booted on the 5625U.

## Submission (draft)

`CS_SUBMIT` takes one context, one ring, and at most eight indirect buffers. Stick 19's two teapots both submitted the 24-dword and 752-dword buffers named above. The `clflush` at submit covers the indirect buffer, a VRAM buffer that has a kernel mapping, and one chained buffer found in it. A second chain is not flushed. Write-combined GTT follows `gfx9_wc_gtt` (`docs/KERNEL.md`). On a release-supported GPU it is on unless the setting says `false`.

## Fence by interrupt (draft)

`FENCE_WAIT` waits on the sequence `CS_SUBMIT` returned. The K1 interrupt in `GFX9 kernel on GC 9.3 (fixed)` is a different fence and stays as it is. Stick 19 has no source 184. The SAM teapot's wait returned. The wait after the U2d hang did not: `seen` stayed 37 and the watchdog fired.

## Intel fence on Gen 9 (draft)

Step I1b of `docs/design/INTEL-GPU-PLAN.md`. The X1's Comet Lake GT2 (`8086:9b41`, graphics version 9) wakes its render engine and lands one fence. It is off unless `/boot/system/settings/kernel/drivers/intel_extreme` says `intel_fence true`; that switch turns `intel_ring` on with it (no legacy ring, no 2D or overlay hooks, I1a). `boot-next intel` writes it for the next boot. Only GPUs in the table in `intel_gpu_device.cpp` get it, and only graphics version 9. Nothing here is booted yet: this section is the contract the first X1 boot checks.

The code is `intel_gpu_*.cpp` in the `intel_extreme` kernel driver. The values come from the X1 trace of 11 Dec 2026 (`generated/trace-x1-gpu-1`, local) and from Linux 6.18 i915 (MIT); each file names the i915 functions it follows. It runs once, when `intel_extreme` opens the device, after the display interrupt and its MSI vector are installed.

1. One aperture allocation of 37 pages, physically contiguous, bound in the global GTT by R5's `intel_gart` (fixed for Gen 8 and later in the same change: 8-byte entries at the middle of BAR 0). The kernel touches the pages only through its own kernel-only, write-back mapping of them (`map_physical_memory()`): the aperture is mapped with user access for the accelerant, so a kernel write through it faults under SMAP (X1 stick, 12 Dec 2026). Pages: engine status page, 22 context pages, a 16 KiB ring, the indirect context batch, a GT scratch page, the null render state, R5's batch, the target page, and a 4-level PPGTT scratch chain.
2. Forcewake: reset `0xffff0000` to render `0xa278`, GT `0xa188` and media `0xa270`; then GT, render, media each wait for a clear ack, write `0x00010001` and wait for the ack (`0x130044`, `0xd84`, `0xd88`, 50 ms). An ack that does not come gets Linux's fallback (WaRsForcewakeAddDelayForAck: the fallback bit 15 set and cleared, up to ten passes, 10 µs more each), with one log line. Held until the end.
3. Reset as at Linux probe: `HWSTAM` ~0 on the four engines, the error registers cleared, `RING_RESET_CTL` request and ready on the four engines, `GDRST` `0x941c` = 1 twice, release. GT interrupts off (IMR ~0, IER 0, IIR twice, banks 0 to 3). `0x101008` = 1. PAT `0x40e0` = `0x00030907`, `0x40e4` = `0x3b2b1b0b`. The second reset is the trace's second sanitize, in its order: the full reset and the CSB pointers `0xffff0505` (twice per engine), the GuC domain (`GDRST` = `0x20`), per engine `MI_MODE` stop (wait for idle) and the CSB pointers, then the full reset and the CSB pointers again (Intel A, 13 Dec 2026).
4. GT workarounds, then read back: MCR steering from the fuses, `GAM_ECOCHK` bit 25, `0x4ab0` bit 18, `MMCD_MISC_CTRL` bits 31 and 27, `UCGCTL4` bit 14, `FBC_LLC_READ_CTRL` `0x9044` bit 30 (WAC6entrylatency:cfl); `0x4dd4` = `0x67f1427f`, `0x4080` |= `0xf`, `0x4024` = `0xf0007fff`.
5. Render engine workarounds and whitelist, then read back: `0x20d4` = `0x00040004`, `0x20e0` = `0x40004000`, `0xb004` bit 7, `0xb008` bit 0 cleared, `0xb118` bit 21 set and bit 22 cleared, `0xb11c` bit 2 set and bit 8 cleared; `RING_FORCE_TO_NONPRIV` `0x24d0`… = `0x2248`, `0x2580`, `0x7014`, `0x7304`, `0x10002349`, then `0x2094` in the other seven slots.
6. MOCS and L3CC, then read back: 64 entries for each of render `0xc800`, video `0xc900`, video enhancement `0xcb00` and blitter `0xcc00` (entry 0 `0x09`, entry 2 `0x3b`, entry 63 `0x37`, the rest `0x30`); 32 L3CC words at `0xb020` (`0x00300010`, then `0x00300030`, last `0x00100030`), written before and after the MOCS tables.
7. The context: the register state page laid out as `gen9_rcs_offsets`, restore inhibited, the PML4 in PDP0, the indirect context batch (`gen9_init_indirectctx_bb()`, 64 bytes) and its offset `0x980`, `STOP_RING` cleared, `R_PWR_CLK_STATE` from the fuses (`0x80000088` with 8 EUs per subslice).
8. The ring, one request: invalidate (null PIPE_CONTROL, then the invalidate PIPE_CONTROL), the initial breadcrumb, the ten context workarounds in one LRI between two barriers, the null render state batch (Intel's `gen9_renderstate.c`, relocated), R5's batch (`MI_STORE_DWORD_IMM` of `0xDEADBEEF` into the target page), the final breadcrumb (PIPE_CONTROL write of seqno 1 into status page byte `0x100`), `MI_USER_INTERRUPT`, the preemption busywait. Tail `0x180`.
9. Engine start in the trace's order: `RING_IMR` `0xfffff6f7`, `HWSTAM` ~0, `RING_MODE` `0x80008000`, `MI_MODE` `0x01000000`, `HWS_PGA`, then `EMR` ~0, `EIR` ~0, `ESR` read, `EMR` ~1. GT interrupts on: IER `0x09090909` and IMR `0xf6f6f6f6` on banks 0 and 1, bank 2 off, bank 3 `0x909` / `0xfffff6f6`. The user interrupt is unmasked in `RING_IMR` (`0xfffff6f6`).
10. ELSP `0x2230`: 0, 0, `0x20`, then the descriptor (context GGTT address | `0x51d`: valid, 64-bit, privileged, force restore, high priority, as Linux's kernel context; `0x31d`, normal priority, before Intel A).
11. Wait up to 500 ms for seqno 1 in the status page; the MSI handler counts the user interrupt and wakes the waiter. Then up to 50 ms for the context to go idle. `RING_IMR` back to `0xfffff6f7`, GT interrupts off, forcewake released.

The syslog lines, all starting `intel_fence:`:

| Line | PASS means |
|---|---|
| `forcewake: PASS` | GT, render and media acked |
| `reset: PASS` | every `GDRST` cleared in time |
| `workarounds: PASS` | the GT, GTT and render workarounds and the twelve whitelist slots read back as written |
| `mocs: PASS` | 256 MOCS entries and 32 L3CC words read back |
| `context: PASS` | the seqno landed, the CSB shows idle-to-active and active-to-idle, and the saved ring head equals the tail |
| `scratch 0xDEADBEEF: PASS` | the target page holds `0xDEADBEEF` |
| `MSI breadcrumb: PASS` | the seqno landed, the interrupt is MSI and at least one render user interrupt arrived |
| `result PASS` | all of the above |

When the seqno does not land, the engine registers go into the syslog (`rcs0 state (fence timeout)`), the GT is reset as in step 3 and its interrupts masked, and the line `timeout: GT reset, display untouched` follows. The display engine is not in those reset domains, so the desktop goes on. At the last close of the device the driver resets the GT again and frees the pages.

### Compared with the Linux trace

Every GT register write Linux makes from probe to its first fence, against R5's path.

| Linux (trace order) | R5 | Why different |
|---|---|---|
| Forcewake reset twice, GT, then render and media | Same, reset once | One reset write per domain is the documented step; the second is Linux's own re-init path |
| Forcewake released and taken again between stages | Held for the whole stage | One short stage; nothing else runs on the GT |
| `CTC_MODE` read, `PCODE` mailbox, `PMINTRMSK`, RC6 and RPS writes | Not done | Power management is step I6 (risk 7); the GPU runs at its boot clock |
| `0x9044` (FBC) | Bit 30 set with the GT workarounds (Intel A) | WAC6entrylatency:cfl lets the GT enter RC6 sooner; the display lines of the same Linux function stay with the display driver (#5263) |
| Fence registers `0x100000`… cleared | Not done | R5 uses no tiled aperture fences |
| Sanitize reset, then the reset with stop, GuC and CSB | Same, in that order | — |
| GT IRQ off, `0x101008`, PAT | Same values | — |
| GT and GTT workarounds, verify | Same values, R5 also verifies the GTT ones | Readback is the done-check |
| L3CC at GT init and at engine init | Same | — |
| MOCS for all four engines | Same | The other engines are not started, but their tables are written as Linux does |
| Render whitelist | Same; the other engines' whitelists not written | Those engines are not started (#5282) |
| Kernel context submitted first (`0xfffe651d`, high priority), then the record-defaults context (`0xfffc231d`) | One context, made like the record-defaults one, high priority (normal before Intel A) | The first fence needs one context; a kernel context comes with the render node (I2b) |
| Context objects at the top of the GGTT | In the aperture range, where `intel_gart` hands them out | Global GTT through `intel_gart` (plan, decision on the GTT) |
| Breadcrumb into a timeline page | Into the engine status page's seqno slot (`0x100`) | No timelines yet |
| Other engines started (`bcs0`, `vcs0`, `vecs0`) | Not started | Not needed for the fence |
| Driver keeps GT interrupts on | GT interrupts off after the test | No waiter after the test; I2b turns them on with the render node |

## Intel GPU interface on Gen 9 (draft)

Step I2b of `docs/design/INTEL-GPU-PLAN.md`: the R5 GPU interface on the Intel render engine, `intel_extreme/intel_gpu_r5.cpp`, built on the I1b fence and the vendor-neutral core of I2a. Opt-in on every Intel GPU: the node `/dev/gpu/intel_extreme/0` is published only when `/boot/system/settings/kernel/drivers/intel_extreme` says `intel_kernel true` and `gpu_render true` (and not `gpu false`), and only for a device in `intel_gpu_device.cpp`'s table. `intel_kernel` turns `intel_fence` and `intel_ring` on with it. Every Intel row is below release-supported, so the log says `gpu not available: not release-supported` and every switch stays opt-in. Not tested on hardware yet.

- **Address spaces.** Each file gets its own 4-level PPGTT (scratch chain per space, as Linux `gen8_ppgtt`; unmapped addresses read 0 and writes go nowhere, because Gen 9 has no recoverable page fault) and its own logical ring context with an 8-page ring in the GGTT. Up to 64 spaces; the hardware ID the core sees is the slot + 1. Context and ring are written through a kernel-only write-back mapping, never the aperture (SMAP). Every page-table write is flushed out of the CPU cache (`clflush`), as Linux does even on an LLC part, and an unmap also clears the render engine's TLB through `GEN8_RTCR` `0x4260` (= 1, bit 0 clears within 4 ms) when the GT is awake, as Linux's `mmio_invalidate_full()` (Intel A, 13 Dec 2026).
- **Default context image (I3c).** After the first passed fence, the kernel context's saved image (22 pages: the context workarounds and the null render state have run) is kept as the default image, once per boot; a reset keeps it, as Linux keeps `engine->default_state`. Every file context starts as a copy of it: the PPHWSP cleared, the LRI offsets of `gen9_rcs_offsets` rewritten without closing the list, `CONTEXT_CONTROL` without restore inhibit, then its own PML4, indirect context batch, ring and `R_PWR_CLK_STATE`. So a program starts from the same 3D state on every run, never from another program's (`lrc_init_state()`). The kernel context itself still starts inhibited. Syslog: `intel_fence: default context: recorded, CONTEXT_CONTROL …`. Until it is recorded (or when its memory is missing) file contexts start inhibited, as in I2b.
- **Hang test (I4).** `gpu_hang_test <n>` in the `intel_extreme` settings works as on AMD: after the self-test's last call the core submits n jobs, one at a time, that never finish by themselves. On Intel the job is a batch with `MI_SEMAPHORE_WAIT` (poll, equal to 1) on a word that stays 0, in its own address space, entered in the core's job list. The watchdog (10 s) finds it and the M10 policy runs the full GT reset (the handshake the trace shows at load), the I1b start, the rebuilt contexts and the kernel fence. The self-test after the reset frees the job's pages; when the GPU is turned off, the word is set to 1 first. Stick: `boot-next i4` (boots 5 and 6).
- **Hang and off, against Linux 6.18 (23 Dec 2026).** Three rules from i915 that R5 did not follow. (1) An illegal command raises the engine's error interrupt; `intel_gpu_irq.cpp` reads `EIR`, masks it and starts the hang policy at once, as `intel_execlists_submission.c` does, instead of after 10 s. (2) When the policy turns the GPU off, the engine is stopped with a full GT reset first, as `__intel_gt_set_wedged()` does; before, the hung batch kept running on memory the driver went on to free. The line is `intel_kernel: GT reset for gpu off ok` (or `failed`: then the old path keeps that memory until reboot). (3) The guilty file is the one whose context is on the engine (`hang_state` in `r5_gpu_backend.h`), not the oldest job in the list, because contexts finish out of order. AMD has no `hang_state` and keeps its path. After the shutdown hook ran, no call reads GT registers any more.
- **Stop at shutdown (I5).** When the engine stays on after a passed fence, `intel_extreme` registers a shutdown hook (`<r5_shutdown.h>`). Before a restart or power off it takes forcewake, writes `GEN9_PG_ENABLE` (`0xa210`) and `GEN6_RC_CONTROL` (`0xa090`) 0, turns the GT interrupts off, stops the engines and runs the full GT reset (the load handshake), then releases forcewake: Linux's `i915_driver_shutdown()` (`intel_gt_suspend_prepare()`, `intel_gt_suspend_late()`). Nothing is freed; the display engine is not touched. The line `intel_extreme: shutdown gpu stop reboot|power off, rc6 off, irq off, GT reset ok|timeout` goes to the serial line only (the syslog is written before it). The check is the next start: the fence passes and every forcewake domain acks. Since I6 the hook stops RPS and RC6 through `intel_gpu_power_stop()` (`RP_CONTROL`, `PG_ENABLE`, `RC_CONTROL` and `RC_STATE` 0, PM interrupts off), also when `intel_power` is off. With the R5 GPU interface on, the hook first takes the GPU lock (`gpu_try_lock()`, at most 500 ms; it takes the benaphore only when it is free, so giving up leaves it as it was), and wakes a GT that is asleep under `intel_power` without the domain reset of a first forcewake get, because the backend may hold forcewake. Afterwards the interface counts as off, so a retire pass that waited for the lock touches nothing. When the lock is not taken the line ends in `, GPU lock not taken`. Without the interface (fence boots) it takes forcewake as before.
- **Power and speed (I6).** `intel_power true` (with `intel_kernel true`; off by default) turns on RPS and RC6 (`intel_gpu_power.cpp`). At start, in the X1 trace's order: RC6 off, the limits from `GEN6_RP_STATE_CAP` `0x145998`, the efficient frequency from PCODE (`0x1a`), all PM interrupts masked, RPS at the lowest frequency with the low-power thresholds (evaluation intervals in CS timestamp ticks / 16), the PCODE frequency table (`0x8`, RP0 down to RPn, ring = GPU frequency), then RC6 (wake rate limit, evaluation interval, hysteresis, engine idle limits, power gating). At run time as Linux 6.18 `gt/intel_rps.c`: the GT is unparked when it gets work (forcewake taken, `RC_CONTROL` 0, the last request, the RPS up and down interrupts on in GT bank 2) and parked when the queue is empty and the engine idle (interrupts off, the idle frequency, `RC_CONTROL` and `RC_STATE` `0x40000`, forcewake released). `rps_work()` moves the request on each up or down event; there is no client boost. A valid `RING_FAULT_REG` keeps the GT awake until the next retire pass reads it. One log line a second at most while unparked: `intel_kernel: power: request <n> MHz, actual <n> MHz, ..., RC6 <n> ms since power on` (the 32-bit counter is added up across wraps, as Linux does). Stick: `boot-next i6` (boot 7).
- **Desktop on ANV (I7).** app_server finds the render node and reads its driver's settings (`GPUNode`, #5335). A named `gpu_compositor true` in the `intel_extreme` settings lets the compositor and Skia use ANV without `R5_GPU_CAP_AVAILABLE` (the development override). The GPU copy and the direct scanout stay AMD only; on Intel the screen gets the CPU copy. Stick: `boot-next i7` (boot 8).
- **Submission.** CS_SUBMIT writes one request into the file's ring: a TLB-invalidating PIPE_CONTROL, the initial breadcrumb (the low 32 bits of the sequence into the space's "started" word, byte `0x800` + slot × 8 of the fence page, then `MI_ARB_CHECK`; Intel A), each batch with `MI_BATCH_BUFFER_START_GEN8 | BIT(8)` (PPGTT, unprivileged), then a PIPE_CONTROL that writes the 64-bit global sequence to the space's slot in the backend's fence page, and a user interrupt. Only ELSP port 0 is used; a context goes in when the CSB says the engine is idle. A tail that does not move forward (the ring wrapped) gets `FORCE_RESTORE`, as Linux's `execlists_update_context()` (WaIdleLiteRestore). `user_seen` is the highest sequence below which every request finished, so completion can be out of order between spaces without a job retiring early.
- **Interrupts.** With the interface on, the user interrupt and the context-switch interrupt wake the core's retire thread; forcewake stays held (RC6 stays off).
- **GET_INFO.** vendor 0x8086, no VRAM, VA 0x1000 to 2^48, `timestamp_hz` from `CTC_MODE` (i915 `gen9_read_clock_frequency`: 12 MHz on the X1), and the Intel block (`r5_gpu_intel_info`, the same header as I3a): graphics 90, LLC, MOCS gen9, slices, subslices and EUs from `FUSE2` and `EU_DISABLE`, one render engine.
- **Stage P on Intel.** With `gpu_selftest true`: p1 a store through the PPGTT, p2 a copy, p3 an unmapped read (0 from the scratch page), p4 the same address in a second space, p5 two spaces at once. `r5-gpu-selftest` uses the Intel node when there is no radeon_hd node: render node, bo (`r5-gpu-isolation store`), P, and with `gpu_isolation_test true` isolation, kill and pair.
- **Hang.** The core's watchdog (10 s) and hang policy: `reset_mode2` is the GT reset of I1b, `restart` the I1b start again with every context image rebuilt (page tables kept), `selftest` the I1b fence. Every file with a context at that moment is lost, as on AMD. The dump before the reset (`rcs0 state`) also has `ACTHD` and `BBADDR` with their upper halves, `BBSTATE`, `DMA_FADD`, `INSTPS`, `RING_MODE`, `HWS_PGA`, `PDP0`, `EMR`, `ERROR_GEN6`, `DONE_REG`, `SC_INSTDONE` and the fault TLB data, then the space's fence and started words and, for `BBADDR` and `ACTHD`, the four page-table entries the GPU walks and the first eight dwords there (or "scratch: reads zeros"), so a dump tells a missing mapping from a batch that runs (Intel A).
- **Stop.** `intel_extreme_uninit()` stops the interface before the fence backend: the files are lost, the engine is reset, then the context memory is freed. The core stays lost until the next start of the driver.

## Ice Lake in intel_extreme (not tested on one)

Haiku has the six Ice Lake chips (`0x8a51` to `0x8a5c`) in its table as Coffee Lake, so they got the interrupt registers of graphics version 9. `intel_device_model()` in `intel_extreme.h` gives them `INTEL_GROUP_ICL`, version 11, in `intel_extreme` and in `intel_gart`; Haiku's rows stay as they are. No Ice Lake computer was available. The register facts are from Linux 6.18's i915 (the MIT files).

- **Interrupts.** The master is `0x190010`, and `0x44200` is the display's own, as on Jasper Lake and Tiger Lake. Before the handler comes, `EDP_PSR_IMR` (`0x64834`) is masked and `EDP_PSR_IIR` (`0x64838`) cleared, as `gen11_display_irq_reset()` does: the handler acknowledges the panel self refresh bit of `DE_MISC`, not what is behind it.
- **DisplayPort link rate.** `_SetPortLinkGen8()` needs it for the M and N values. Ports A and B read it back from the PLL that the firmware set (`IceLakePLL.h`: `0x164280` for the PLL, `0x46010`/`0x46014` for whether it is on, `0x164000`/`04` and `0x164080`/`84` for its values). Ports C to F have another kind of PLL, and there the firmware's M and N stay, as they do when the rate is not one that DisplayPort has. The values go to the transcoder of the pipe; a laptop panel on port A runs on the eDP transcoder, whose values (`0x6f030`) the driver never writes.
- **Not done.** `ConfigureClocksSKL()` uses the PLL registers of Skylake on versions 9 to 11. Ice Lake and Jasper Lake do not have those, so an HDMI mode other than the firmware's does not get its own clock. The AUX channel gets power for channel A only.

## Sharing an Intel card (draft)

Step L2b of `docs/design/GPU-LINUX-CORE.md`. `intel_extreme` keeps the screen while another kernel driver has the drawing engines of the same card. Nothing in R5 uses this yet, and without a second driver the screen side works as before.

- **The way in.** `intel_extreme` has a private kernel module, `drivers/bin/intel_extreme/share/v2` (`intel_extreme_share.h`): `acquire()`, `set_interrupt_hook()`, `interrupt_done()`, `release()` and, since version 2, `set_power_hook()` for sleep (next section). The version is in the name. It is the same image as the driver, so it shares the driver's lock and its cards. Whichever comes first, the driver or the module, finds the cards; the last one to go forgets them.
- **One counter.** The aperture, the register mapping and the interrupt belong to the card. Opening the screen and `acquire()` each take one count, and the last one out turns the card off. So a second start of app_server maps no aperture (which would write every entry of the page table) and does not touch the GT interrupt registers. The shared area, the cursor, the overlay, the blank semaphore and all aperture memory of the screen go when the screen closes. The driver keeps a list of that memory, because unmapping the aperture used to free what the accelerant left behind.
- **Refused.** `acquire()` gives `B_NOT_SUPPORTED` for graphics versions outside 8 to 12.0, for Cherryview (another encoding of the table size), and when the page table reaches no further than the aperture. It gives `B_BUSY` when another driver has the card, when R5's own drawing side runs or its switches are on, and when the screen is open with the old ring.
- **The old ring.** `legacy_ring` is false when the card is taken at the moment the screen opens. The accelerant then leaves the ring registers alone.
- **The interrupt.** `intel_extreme` has the only handler. It gives the GT bits of the master register to the hook: 0 to 6 of `0x44200` before Gen 11, 0 and 1 of `0x190010` from Gen 11 on. The master register stays off after the hook until `interrupt_done()`, because i915 clears its registers in a thread; from Gen 11 on that is `0x190010`, not the display's `0x44200`. Screen interrupts wait for it too; how long that takes on a card is not measured. An interrupt that was on its way sees to its screen part and leaves the hook and the master alone. GT bits without a hook are cleared. `acquire()` masks and clears the GT interrupts before the handler can meet one, and so does the screen on Gen 8 and 9 when nobody has the card. Without MSI, an interrupt that comes while the master is held and has nothing for the screen is "unhandled", so that another device on the same line gets its turn. Taking the hook away returns only when no handler runs in it any more, and ends an interrupt whose `interrupt_done()` is missing. The hook goes first and the thread that calls `interrupt_done()` stops after it: a late call is harmless while there is no hook. That thread must have stopped before another hook is set or the card is released.
- **How long it is held.** `release()` logs the longest time since `acquire()` in microseconds. While the card is in use, a time of 1 ms or more is logged each time the longest one doubles.
- **Put away without `release()`.** The hook goes, the GT interrupts are masked and the log says so, but the card stays taken until a restart. Giving it back needs two locks that other threads hold while they wait for the lock of the modules, which the kernel holds at that moment. The kernel keeps the driver's image in memory. The screen goes on.
- **A new driver file while the card is taken.** When the file of `intel_extreme` is replaced (an update) and app_server then stops, the kernel loads the new file next to the old one, which still has the card. `intel_gart` has one aperture and refuses a second (`the aperture is in use already` in the log), so the new driver cannot open the screen and the other drawing driver goes on undisturbed. app_server then looks for another graphics driver, at the end the plain frame buffer of the start-up. That one does not set the screen mode, so expect a frozen or black screen until the computer is restarted. This follows from the code; it was not tried.
- **`GU_MISC` and pipe D.** Pipe D (Gen 12) stays masked: the driver does not use it and would not clear it. `GU_MISC` stays masked from Gen 11 on. Haiku switched on its `GSE` event, which no code cleared, so the first one would have come back without end.
- **Test.** `scripts/test-intel-share.cpp` runs the driver's own sources on a model of the card. `scripts/test-intel-gart.cpp` does it for `agp_gart` and `intel_gart`: the refused second aperture, and what freeing memory leaves alone.

## The screen of an Intel card around sleep

**Built 29 Dec 2026, not tested on a computer.** `intel_extreme` has a sleep hook for graphics version 9 with a Sunrise Point or Cannon Point chipset: Skylake, Kaby Lake, Coffee Lake and Comet Lake. Every other Intel card has none, and then the kernel refuses to sleep and names the card, as before. `intel_sleep false` in the settings of `intel_extreme` does the same for these. Sleep itself stays off by default (`docs/POWER.md`, section 6).

The firmware set these screens up, and R5 only changed the mode on top of that. So `intel_sleep_screen.cpp` reads every value while the screen works and writes it back afterwards. The order, the waits and the bits come from the source of Linux 7.3.11 (`i915/display`, MIT); the functions are named in the code. **No register recording of a sleep on an Intel computer was made.** When a stick shows a difference, make that recording first (`docs/HARDWARE-BRINGUP.md`).

**Going to sleep:**

1. Refuse when something is not known (below). Read all values, and from each DisplayPort screen its revision, speed and lanes over AUX. Save the screen's part of the global page table.
2. For each screen: lamp off, planes and cursor off, pipe off, port taken from the pipe, scalers off, the screen told to rest (DPCD `0x600`), port off, panel power off, clock off. Then the power of the ports and the PLLs.
3. The screen's interrupts off, and the other drawing driver to rest (`set_power_hook()`). It can say no: then steps 2 and 1 are undone, and the computer stays awake.
4. The master interrupt off. The buffer of the screens, power well 2, CDCLK with PLL 0, and power well 1 off.

**Waking up:**

1. What the firmware turned on by itself goes off. Power well 1, CDCLK with PLL 0 and the voltage it needs, the buffer, power well 2, then the values that belong to no screen.
2. The interrupts as at the start of the driver. The other drawing driver wakes up. The screen's part of the page table is written back.
3. For each screen: panel power (after the pause that the panel asks for), PLL, power and clock of the port, link training or HDMI, pipe, colors, planes, lamp. A screen counts as on when its pipe moves and its link is good. It gets three tries.
4. When no screen has a picture, the computer restarts (`r5_sleep_restart()`). A second screen that was pulled out is no reason. When only the drawing side does not wake up, the picture is there and programs draw in software until the next start.

**Refused, with the reason in the notification:** the card is not in use; R5's own drawing side has the card; another drawing driver that cannot sleep; several screens on one cable (MST); HDMI above 340 MHz; a panel that refreshes itself (PSR); a clock or a color table that the file does not know; a panel that does not answer.

**Other than Linux:**

- The card stays in D0, also in S0ix. Linux puts it in D3hot. Whether the processor reaches its deepest state this way is not known.
- The firmware's OpRegion hears nothing, and sound over HDMI or DisplayPort is not set up again.
- Not saved, because R5 never sets them: the strength per lane (`iboost`), and the memory clock changes (SAGV).
- What was in stolen memory may be gone after S3. The screen shows what is there until it is drawn again.
- A new screen that is plugged in during the sleep is not looked for.

**In the log:** lines with `intel_extreme: sleep:`. A good wake has `port A is on after N ms` and `awake: power N ms, drawing side N ms, screens N ms`.

**Tested:** `scripts/test-intel-sleep.cpp`, the real files on a made-up card that has Linux's rules (what needs which power and clock, link training, the pause of the panel). It was written from the same source as the code, so a mistake in reading can be in both.

## Kernel access to mapped VRAM and the aperture (SMAP)

Some areas that a graphics driver maps in the kernel have user access, so that the accelerant can draw through the same kernel address: the `radeon_hd` frame buffer (`shared_info->frame_buffer`) and the Intel GTT aperture (`graphics_memory`, every `intel_allocate_memory()` address). The accelerant does not clone them. Those flags stay. The kernel never reads or writes through these addresses, because under SMAP the CPU faults (#5320; the Intel render backend hit it on the X1 in #5293). Kernel code that needs these pages maps the physical range again with `B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA` only, as the Intel backend does, or uses `user_memset()` / `user_memcpy()` for a one-off access, as `intel_extreme` does for its overlay page. A new area that only the kernel uses, or that the accelerant clones, is `B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA | B_CLONEABLE_AREA`, like the other `radeon_hd` areas. Checked on 12 Dec 2026: no kernel code on `main` reads or writes through these addresses. `scripts/check-smap.py` checks this mechanically before every build (`scripts/build-locked.sh`) and on every pull request (`check-pr-policy.py`, check `smap`): it follows the address of every area with user access, the Intel aperture and every ioctl buffer and system-call pointer through the kernel side of `distro/`, and fails on a direct read or write through one. Every area with user access that kernel code creates, and every reviewed exception, has a line with its reason in `scripts/check-smap-allow.tsv`.

## Known GFX9 differences

`MC_VM_MX_L1_TLB_CNTL` keeps `ECO_BITS`. Linux writes 0 in those bits. The boot that landed the fence left the register at `0x3d59`, so those bits stay.

The ring is padded with `kType2Nop`. Linux pads with `PACKET3(NOP, 0x3FFF)`, which is `0xFFFF1000`, and aligns the ring to 256 dwords. Later packets overwrite that padding. A submission that crosses 1024 uses the wrap in `GFX9 kernel on GC 9.3 (fixed)`. The 15:29 boot ran that submission: `k2_ib` sequence 10 was seen.

## GFXHUB setup compared with Linux

`gfxhub_v1_0_gart_enable` in Linux v6.12. R5 already writes the L1 TLB, the L2 cache controls, the system aperture (high address plus one, which is the Renoir and Green Sardine workaround), and the identity aperture low and high. Those stay. `gfx9_hub_linux` defaults off and adds only the rows marked write.

| Register | Linux | R5 with the setting off | `gfx9_hub_linux` |
|---|---|---|---|
| `MC_VM_MX_L1_TLB_CNTL` | enable, access mode 3, advanced model, unmapped 0, MTYPE UC, ATC | same fields (`0x3859` after the clear of `0x3879`) | no extra write |
| `VM_L2_CNTL`, `CNTL2`, `CNTL3`, `CNTL4` | cache on, invalidate L1 and L2, bank 9, bigk 6, physical taps off | same fields in `radeon_gfx9_prepare_hw` | no extra write |
| `MC_VM_AGP_BASE` | 0 | not written | write 0 |
| `MC_VM_AGP_BOT`, `MC_VM_AGP_TOP` | `agp_start >> 24`, `agp_end >> 24` from `amdgpu_gmc_agp_location` | read only | not written. That function is not ported |
| system aperture low, high, default | from `fb_start`, `fb_end` and the scratch page. High is `fb_end >> 18` plus 1 on Renoir and Green Sardine | already done in `radeon_gfx9_prepare_hw` | no extra write |
| `VM_L2_PROTECTION_FAULT_DEFAULT_ADDR` | dummy page | K2 dummy page | no extra write |
| `VM_L2_PROTECTION_FAULT_CNTL2` retry bit | 1 | not written | set bit 0x12 |
| identity physical offset low and high | 0 | not written | write 0 |
| `VM_CONTEXT0_CNTL` | `enable_system_domain` | K2. Fixed contract | print only, behind `gpu_debug` |

`gpu_debug` prints the L1, L2, aperture, AGP, identity, fault and VMID 0 registers whether or not `gfx9_hub_linux` is on.

## COND_EXEC and the DE meta

`amdgpu_ib_schedule` calls `init_cond_exec` when the ring has that function (`amdgpu_ib.c` around the call before the context control). The GFX ring does (`gfx_v9_0_ring_funcs_gfx`). `gfx_v9_0_ring_emit_init_cond_exec` writes `PACKET3_COND_EXEC` (`0x22`) and a dword count that `amdgpu_ring_patch_cond_exec` fills in. The CP skips those dwords only when the dword at `cond_exe_gpu_addr` is 0. Linux keeps that dword at 1, so the packet does not skip the frame. `gfx9_cond_exec` does the same and defaults off. The dword is fence-page offset 32.

`gfx_v9_0_ring_emit_de_meta` runs only from `gfx_v9_0_ring_emit_ib_gfx` when the IB has `AMDGPU_IB_FLAG_PREEMPT` (`gfx_v9_0.c` at that `if`). R5 still rejects every IB flag, so the flag is 0 and the meta is not emitted. The packet writes `struct v9_de_ib_state` to the CSA (`amdgpu_csa_vaddr`). That struct and the CSA mapping are not copied while the flag cannot be set. This is the stop in night step N5.

## GDS switch

`gfx_v9_0_ring_emit_gds_switch` writes `GDS_VMIDn_BASE`, `SIZE`, `GWS` and `OA` with four `WRITE_DATA` packets. `amdgpu_vmid_gds_switch_needed` is true when those six values differ, and `amdgpu_vm_flush` also forces it after a GPU reset. `gfx9_gds_switch` defaults off. The first job after start is that forced write. Later jobs with the same values do not write again.

The R5 command-submit ioctl has no GDS chunk, so the six values are 0. That is the GFX9 RADV job that does not ask for GDS. A chunk in the ioctl is what it would take to pass other sizes through.

## PASID

`amdgpu_pasid_alloc` in `amdgpu_ids.c` hands out an id from the top of the requested width first. Each open of the render node takes one. The bitmap here is 16 bits wide. The function accepts up to 31; a wider bitmap is not built. `gmc_v9_0_emit_pasid_mapping` writes `mmIH_VMID_0_LUT` plus the VMID through `gfx_v9_0_ring_emit_wreg` (`WRITE_DATA_ENGINE_SEL(1) | WR_CONFIRM`) when that VMID's PASID changes. The 26-dword VM flush does not include it. A k2 fault line prints the PASID and the open-file pointer stored for that VMID.

## VMID per open file

`r5_vmid.h` is `amdgpu_vmid_grab` for VMIDs 1–15: an idle VMID, the same owner while its fence has not retired, otherwise the least recently used idle VMID, and a flush when the owner or the recorded TLB sequence changes. Fifteen busy VMIDs make the next grab return none. VMID 0 is not in the table.

`gfx9_vmid_per_file` defaults off. Off keeps the one root from `r5_gfx9_vmid1_setup` and submits on VMID 1. On, the first call for an open file builds a root with the same page allocator, and a submit grabs a VMID with `r5_vmid_reserve`. The existing VM flush writes that file's root into the grabbed VMID, then writes the shared root back so a later VMID 1 job is unchanged. The debug switch still refuses the bit: the root is created from the boot setting, not from a flip while files are open. Page-table pages are not freed until the next boot. A grabbed VMID above 1 still needs `gfx9_vmids` for its context bounds. The host test maps one address in two trees and reads two pages. It has not been booted.

## Deferred free

`gfx9_deferred_free` defaults off. When it is on, a freed VRAM offset stays out of the allocator until the next user-job VM flush has been submitted and that fence has been seen. The retire thread prints the offset when it comes back. An unmap still clears the page-table entry at once. The list holds 256 offsets, one per buffer object. A full list frees that offset immediately.

## REVIEW-39 section 2

| # | Linux | R5 | Setting | Commit |
|---|---|---|---|---|
| H1 | `gfxhub_v1_0_program_invalidation` | read of engines 0 and 17 always; write of all 18 engines after VMID setup | `gfx9_inv_range` on unless the line says false | `b5c0df3d66` |
| H2 | `init_tlb_regs` | the value already matches the field set | none | `2a619add46` names |
| H3 | `init_cache_regs` | already written | none | `2a619add46` names |
| H4 | `init_system_aperture_regs` | AGP base 0, identity offsets 0, migration retry. AGP bot and top are not written | `gfx9_hub_linux` off | `6226ff8f85` |
| H5 | `enable_system_domain` | VMID 0 stays the K2 contract | none | unchanged |
| H6 | `disable_identity_aperture` | the physical offsets are the hub setting | `gfx9_hub_linux` off | `6226ff8f85` |
| H7 | `setup_vmid_config` | VMIDs 1–15 | `gfx9_vmids` off | `06480f993f` |
| J1 | pipeline sync | unchanged | none | — |
| J2 | `emit_vm_flush` | 26 dwords, unchanged | none | — |
| J3 | fence after the VM flush | `RELEASE_MEM` then the job takes the next sequence | `gfx9_flush_fence` off | `98b0f8dd21` |
| J4 | two `SWITCH_BUFFER` after that fence | they move with J3 | `gfx9_flush_fence` off | `98b0f8dd21` |
| J5 | `COND_EXEC` and the DE meta | `COND_EXEC` only. The meta needs `AMDGPU_IB_FLAG_PREEMPT` and the CSA | `gfx9_cond_exec` off | `0dd5c153b6` |
| J6 | HDP flush | no packet on this APU, same as Linux | none | — |
| J7 | `dma_fence_context_alloc` | a counter that only goes up. 0 is the kernel | always | `c7304b3ae0` |
| J8 | frame, user fence, ring fence | unchanged when the new settings are off | none | — |
| J9 | `emit_gds_switch` | four `WRITE_DATA`s, once, sizes 0 | `gfx9_gds_switch` off | `cbee68e33d` |
| J10 | `emit_mem_sync` | IB flags stay rejected | none | — |
| J11 | `emit_pasid_mapping` | one PASID per open, LUT write when it changes | always | `040026c7c9` |
| P1 | `amdgpu_vmid_grab` | the allocator is tested and not called | not read | `52a1f44b64` |
| P2 | root and PASID per file | PASID is J11. The root is still one | not read | `040026c7c9`, `52a1f44b64` |
| P3 | `amdgpu_vm_clear_freed` | VRAM offset waits for the next flush fence | `gfx9_deferred_free` off | `64f47ab138` |

## GFXHUB invalidation range (fixed)

`gfxhub_v1_0_program_invalidation` writes 18 engines. The addresses are `mmVM_INVALIDATE_ENG0_ADDR_RANGE_LO32` (`0x8c7`) and `mmVM_INVALIDATE_ENG0_ADDR_RANGE_HI32` (`0x8c8`) in `r5_gc9_regs.h`, plus `engine * R5_GC9_ENG_ADDR_DISTANCE`. The stored values are `0xffffffff` and `0x1f`. The write is `r5_gfx9_inv_range_program`, called from `r5_gfx9_vmid1_setup` after the VMID setup. `gfx9_inv_range` defaults on. `gfx9_inv_range false` leaves the registers as they were.

Stick 29, `generated/boot-5625u-29/syslog`, is the evidence:

- At K2 the range covered no addresses: line 2321 `inv range k2 eng 0 lo 00000000 hi 00000000`, line 2322 the same for engine 17.
- With the setting off, R1a and R1b wrote the second value onto the old GTT page: line 3268 `r1a gtt 22222222 vram 00000000`, line 3275 `r1b gtt 22222222 vram 00000000`.
- The run-time switch then wrote the range: line 3277 `inv range wrote eng 0 lo ffffffff hi 0000001f`, line 3278 the same for engine 17.
- With that range on, the old page kept `11111111` and the new page received `22222222`: line 3286 for R1a, line 3293 for R1b. R1c's destination was `44444444` (line 3731).
- Each new process took the next fence context, 2 through 8, with the load bits `81018003`: lines 3396, 3465, 3527, 3590, 3660, 3722 and 3951.
- The log has no `vm fault` and no `gpu lost`.

**Limit.** Stick 29 wrote the range at run time, after stage P. The boot position, before the first user job, has not been booted. The next GPU stick confirms it. That stick also tries a USB 3 stick on an HP machine, plugged in and out, to see whether the mouse and keyboard keep working.

Built, and not needed for M4, still default off: `gfx9_hub_linux`, `gfx9_vmids`, `gfx9_flush_fence`, `gfx9_cond_exec`, `gfx9_pasid_map`, `gfx9_gds_switch`, `gfx9_ce_meta`, `gfx9_deferred_free`.

## Self-test switch

`R5_GPU_DEBUG_SWITCH` is accepted only while `gpu_debug` is on. It flushes VMID 1 and waits until the newest user fence has been seen, then sets the bits for `gfx9_inv_range`, `gfx9_hub_linux`, `gfx9_vmids`, `gfx9_flush_fence`, `gfx9_cond_exec`, `gfx9_gds_switch` and `gfx9_deferred_free`. `gfx9_vmid_per_file` is still refused by this switch. The boot setting of that name is separate and defaults off. The line carries the time and the bits.

R1a and R1b run once after stage P. R1c runs after the teapots. The result file prints pass when the old page is `11111111` and the new page is `22222222`.

## vulkaninfo

The driver watchdog is 10 seconds (`kWatchdogUs`), the same value as `amdgpu.lockup_timeout`. No other R5 wait of about 10 seconds was found on the vulkaninfo path. Whether the pause is that watchdog or the Vulkan loader is not known until a QEMU run shows the stack. QEMU has no Renoir, so it does not run the GFX ring.

## Fallback

No supported GPU: VESA, `framebuffer`, or `vboxvideo`, software `app_server`, optional Lavapipe. A GPU reset or a failed accelerant must not take down Login. The standard image boots with the experimental GPU driver absent.

## Tests that count

| Claim | Evidence |
|---|---|
| Desktop works | Boot, Tracker, a window. True in VirtualBox. |
| Software OpenGL | GLTeapot drew on the VirtualBox daily (2026-11-01). A QEMU probe named llvmpipe and Mesa 25.3.6. |
| Panel driver | 5625U syslog names the PCI ID and a mode. Not done. |
| Software Vulkan | User ran `vulkaninfo --summary` on the 21:36 VirtualBox image. Device type CPU, name `llvmpipe (LLVM 21.1.8, 256 bits)`, driver info `Mesa 25.3.6 (LLVM 21.1.8)`. |
| GPU Vulkan | Device string is the Vega/Cezanne GPU, and a workload moves GPU counters or an equivalent busy signal. Not done. |
| Accelerated desktop | A measured `app_server` path submits that GPU. Not done. |

## Reporting

Say software or GPU. Name the PCI ID, the ICD, and the machine. VirtualBox is never the 5625U result.
