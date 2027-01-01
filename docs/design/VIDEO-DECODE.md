<!-- SPDX-License-Identifier: MIT -->
# Video decoding on the graphics card

A design. First written on 27 Dec 2026, and rewritten on 29 Dec 2026, when the owner chose to go on with the maker's own drivers for Intel and AMD (`docs/design/GPU-LINUX-CORE.md`). The player's side is built; MediaPlayer uses it on a card that offers video, and the drivers that offer it are the Driver Kit's to turn on. On 29 Dec 2026 an Intel card decoded all ten test films correctly in R5 (section 9, "V1 on a real card"); that is off by default too. Issues: AMD [#6265](https://github.com/r5-operating-system/r5os/issues/6265), Intel [#5282](https://github.com/r5-operating-system/r5os/issues/5282).

## In plain words

Today the processor decodes every video in R5. Graphics cards have a separate part for that work, which R5 leaves off.

**What gets easier.** We were going to write the code that starts that part ourselves, for one AMD chip and one Intel chip. That was the hardest and most risky half of this plan. The driver of the card's maker already contains it, for nearly every card they made, and it is already in what we build. What is left for us is small: pass the video work on to it, and tell programs that it is there.

**What stays.** Everything that was made for the player stays as it is: our FFmpeg, the video code in the Media Kit, and the way MediaPlayer shows a picture without copying it. None of it knows which driver is below. When a card cannot play a video, or something goes wrong halfway, the processor does it, as now.

**Intel comes first now, and its first test passed.** On 29 December 2026 the Intel test computer decoded all ten test videos in R5, and every picture was the same as the processor's. That was a test program. In the evening MediaPlayer played a film this way for a minute; section 9 says what is left. AMD's driver has not started in R5 yet. Video for AMD comes with that first start or right after it.

**Which cards.** Newer cards get the most: AMD from 2019 (Radeon RX 5000 and Ryzen chips of that time) and Intel from 2015 (Skylake). AMD's older cards, from about 2012, can probably play H.264 and some of them H.265, but Mesa calls that experimental, so we have to compare the pictures first. For Intel chips from before Skylake, and AMD cards from before 2012, there is no Vulkan video at all. There the processor goes on doing the work. A second way exists for some of them. It costs a lot, and this plan does not advise it now.

**What people will notice, and when.** Nothing yet. The maker's drivers are off by default and in no released image, and video is off inside them. When both are on: less work for the processor during a video, so probably less noise and a longer battery life, and 4K that plays smoothly where it does not now. None of that has been measured in R5.

**What it asks of the owner.** Three sticks at most, and two of them can be the ones that the Driver Kit needs anyway. The old plan had six. The order and the firmware were decided on 29 Dec 2026 (decisions 5 to 7). A new Mesa package still needs a yes, and so does publishing a new version of the firmware.

"Not looked into yet" and "not known yet" in this document mean what they say: there is no source or measurement for it here.

## Decisions of the owner (27 and 29 Dec 2026)

| # | Decision | Now |
|---|---|---|
| 1 | **Formats.** Mesa is built with H.264 and H.265 as well as the free formats | Stands, and is built (`distro/mesa/build-radv.sh`) |
| 2 | **Route.** R5 gets its own FFmpeg 8.1 with Vulkan and without the GPL parts. FFmpeg's Vulkan decoder is used; R5 does not write its own | Stands, and is built |
| 3 | **The fixed AMD sequences.** Steps for the video engine may be added to R5's own AMD driver, without a change to an existing step | It concerned `radeon_hd`, and nothing of it was built. With the advice of section 9 nothing uses it: `radeon_hd` gets no video, its fixed sequences stay as they are, and `amdgpu` brings an order of its own. The permission stays for the day that `radeon_hd` does need video |
| 4 | **H.265 on Intel.** The GuC and HuC firmware are part of the Intel work from the start | Stands. R5 has to ask for it, because Intel's driver leaves it off on this generation (section 4) |
| 5 | **Order** (29 Dec 2026). Intel first, then AMD | Section 9 |
| 6 | **Firmware** (29 Dec 2026). The four files for Comet Lake may be in R5: `kbl_guc_70.1.1`, `kbl_huc_4.0.0`, `cml_guc_70.1.1` and `cml_huc_4.0.0`. For the AMD test computer: `green_sardine_vcn`, and the three others without which AMD's core does not start, `green_sardine_asd`, `green_sardine_ta` and `green_sardine_sdma` | Done. They are in the two packages of decision 8 |
| 7 | **All cards** (29 Dec 2026). Video has to work in general, not only on the chips of the two test computers. That brings more firmware | "One code for all chips" in section 9, and "How the firmware gets into R5" in section 8 |
| 8 | **The firmware for all cards goes into the image** (29 Dec 2026), in packages of their own, and is not fetched later. Publishing the packages is a separate yes | "How the firmware gets into R5" in section 8 |

## 1. What there is

"The layer", "the glue", "the shell" and "the core" are the words of `GPU-LINUX-CORE.md`: the core is the maker's driver, the layer is what it stands on, the glue connects it to the shell, and the shell gives programs R5's own calls. Linux is 7.3.11 and Mesa is 26.3.2 throughout.

### From the film to the card

| Piece | State | Where it shows |
|---|---|---|
| MediaPlayer, Media Kit, FFmpeg | Built, off by default (section 7) | `HardwareVideo.cpp`, `distro/ffmpeg` |
| Mesa: RADV and ANV | They have the decoder, and are built with H.264 and H.265. ANV hides it behind a flag, RADV does on older cards | `anv_physical_device.c` 366, 2951; `radv_video.c` 96-113 |
| R5 DRM library, Intel | Passes the video engine on when the kernel names one, and the state of the HuC | `r5_translate_i915.c`: `r5_i915_query_engines()`, `r5_i915_exec_ring()`, `I915_PARAM_HUC_STATUS` |
| R5 DRM library, AMD | Answers `HW_IP_COUNT`, `HW_IP_INFO`, `MAX_IBS` and `VIDEO_CAPS`, under the name that the version of the engine has: `UVD`, `VCN_DEC` or `VCN_ENC` | `r5_translate.c`: `r5_video_engine()`, `r5_ring_of()`, `r5_video_caps()`, `r5_amdgpu_info()` |
| Shell | Knows more than one ring: the table, the queue per ring, the activity | `r5_core.h`: `r5_core_facts.engines`, `r5_core_job.ring`, `ring_usable()`; `Card.cpp`, the constructor |
| Glue, Intel | With `gpu_maker_video true` it names the video engine too, and sends each job to its own engine. Without it only the render engine | `r5_i915.c`, `r5_i915_jobs.c`; section 4 |
| Glue, AMD | With `gpu_maker_video true` it names the video ring on VCN 2 and newer, and checks every job. The AMD test computer decoded ten of ten films right with it on 30 Dec 2026 | `r5_amdgpu.c`, `r5_amdgpu_video.c`; section 3 |
| Core, Intel | Starts every engine that the chip has, and runs a job on each before it is ready | `gt/intel_gt.c`, `__engines_record_defaults()`: `for_each_engine` |
| Core, AMD | The files for UVD 5 to 7 and VCN 1 to 5 are in the build. Those for UVD 3 and 4 (GCN 1 and 2) are not, because Linux leaves those cards out unless asked | `gpu-linux-core/amdgpu-7.3.11.tsv`; `amdgpu_device.c` 2016, 2028 |
| Interrupts, Intel | Handled for all engines | `r5_i915_irq.c` runs Linux's handler for the whole GT |

`i915` does not finish its start when an engine does not answer, so the engine very likely ran in the first start of 29 December already. Programs could reach it in a later start on the same day.

### The finished pieces

| Pull request | What | Now |
|---|---|---|
| [#6268](https://github.com/r5-operating-system/r5os/pull/6268) | Rings in the interface, R5's core and the DRM library | Fits. The shell uses the same table and the same scheduler (`r5_sched.h`) |
| [#6278](https://github.com/r5-operating-system/r5os/pull/6278) | RADV with H.264 and H.265, `r5-video-test`, the AMD answers of the DRM library | Fits. The DRM library has all three engine names now (section 6) |
| [#6270](https://github.com/r5-operating-system/r5os/pull/6270), [#6305](https://github.com/r5-operating-system/r5os/pull/6305) | R5's own FFmpeg and the plugin on it | Fits, no change |
| [#6339](https://github.com/r5-operating-system/r5os/pull/6339), [#6338](https://github.com/r5-operating-system/r5os/pull/6338) | The plugin uses the card, and the repairs beside it | Fits, no change |
| [#6306](https://github.com/r5-operating-system/r5os/pull/6306) | The Graphics Kit | Fits, no change |
| [#6337](https://github.com/r5-operating-system/r5os/pull/6337) | The recordings of Linux | Still useful, for another purpose: not to copy a start from, but to compare with when a start fails (section 5) |
| [#6375](https://github.com/r5-operating-system/r5os/pull/6375), draft | MediaPlayer without the copy | Fits, no change. Section 9 says when to merge |
| [#6359](https://github.com/r5-operating-system/r5os/pull/6359), draft | A finished picture does not wait for a later decode job | The rule is right for both cores. The shell has it too |

## 2. Formats per generation

What a card offers is what the chip can do, cut down by what Mesa's Vulkan driver has. "10" means 10 bits as well as 8.

### Intel

ANV drives graphics version 9 and later, and leaves older chips to `hasvk` (`anv_physical_device.c` 3058). It offers H.264 always, H.265 with the HuC, VP9 always and AV1 from version 12 (494-499). All of it is behind `ANV_DEBUG=video-decode`, and no picture may be larger than 4096x4096 (`anv_video.c` 352).

| Chips | Version | Video engines in Linux | H.264 | H.265 | VP9 | AV1 | Mesa |
|---|---|---|---|---|---|---|---|
| Up to G33, Pineview, i965 | 2 to 4 | None | no | no | no | no | |
| G45, GM45, Ironlake, Sandy Bridge | 4 to 6 | 1 | the chip | not looked up yet | not looked up yet | no | **No Vulkan driver** |
| Ivy Bridge, Valleyview, Haswell, Broadwell, Cherryview | 7, 8 | 1; 2 on Broadwell GT3 | the chip | not looked up yet | not looked up yet | no | **`hasvk` has no video code** |
| Skylake | 9 | 1; 2 on GT3 and GT4 | yes | 8 bit only | yes, 10 | no | ANV |
| Broxton, Gemini Lake, Kaby Lake, Coffee Lake, **Comet Lake** | 9 | 1; 2 on GT3 | yes | yes, 10 | yes, 10 | no | ANV |
| Ice Lake, Elkhart Lake, Jasper Lake | 11 | 1 or 2 | yes | yes, 10 | yes, 10 | no | ANV |
| Tiger Lake, Rocket Lake, Alder Lake, Raptor Lake, DG1 | 12 | 1 or 2 | yes | yes, 10 | yes, 10 | yes, 10 | ANV |
| Arc A series, Meteor Lake, Arrow Lake | 12.5, 12.7 | Up to 8 on Arc | yes | see section 4 | yes, 10 | yes, 10 | ANV |
| Lunar Lake, Arc B series, Panther Lake | 20, 30 | `xe`, not looked into yet | yes | yes, 10 | yes, 10 | yes, 10 | ANV |

- The number of engines is `platform_engine_mask` in `i915_pci.c`. Fuses can switch some off.
- "The chip" means that the engine is there (`VCS0`, from G45 on). What it decodes is in Intel's manuals, which were not read for this.
- ANV asks for Skylake's limit on H.265 (`anv_video.c`, `video_profile_supported()`). For VP9 it does not ask which chip it is, so on version 9 the comparison of the pictures has to show it for each chip.
- AV1 with film grain is refused before version 20. The processor does those films.

### AMD

RADV drives GCN 1 and later. Linux tells it what the chip can do (`AMDGPU_INFO_VIDEO_CAPS`), and `ac_video.c` adds what Mesa can do.

| Cards | Engine | H.264 | H.265 | VP9 | AV1 | In RADV |
|---|---|---|---|---|---|---|
| R600 to Northern Islands | UVD 1 to 3, `radeon` | the chip | no | no | no | **No Vulkan driver.** `r600` is OpenGL only |
| GCN 1, GCN 2 | UVD 3.1, 4.2 | yes | no | no | no | Behind a flag |
| Topaz, Hainan | None | | | | | |
| Tonga | UVD 5 | yes | no | no | no | Behind a flag |
| Fiji, Carrizo | UVD 6 | yes | 8 bit | no | no | Behind a flag |
| Stoney, Polaris | UVD 6 | yes | yes, 10 | no | no | Behind a flag. Polaris 10 and 11 need UVD firmware 1.66.16 for H.264 |
| Vega 10, 12, 20 | UVD 7 | yes | yes, 10 | no | no | Behind a flag |
| Raven, Picasso, Raven 2 | VCN 1 | yes | yes, 10 | the chip | no | Behind a flag. VP9 is missing in RADV here |
| RDNA 1, **Renoir and the chips like it** | VCN 2 | yes | yes, 10 | yes, 10 | no | **On** |
| RDNA 2 | VCN 3 | yes | yes, 10 | yes, 10 | yes, 10; not on Navi 24 | **On** |
| RDNA 3, 3.5 | VCN 4 | yes | yes, 10 | yes, 10 | yes, 10 | **On** |
| RDNA 4 and the newest graphics 11 | VCN 5 | yes | yes, 10 | yes, 10 | yes, 10 | **On** |

- Sources: `ac_video.c`, `uvd_caps()` and `vcn_dec_caps()`; the tables in `vi.c`, `cik.c`, `si.c`, `soc15.c`, `nv.c`, `soc21.c` and `soc24.c`; `amdgpu_discovery.c`, `amdgpu_discovery_set_mm_ip_blocks()`.
- H.264 goes up to 2048x1152 on GCN 1 and 2 and to 4096x4096 on the others. The other formats go up to 4096x4096 on UVD and VCN 1, and 8192x4352 from VCN 2 on.
- **"On" needs firmware that is new enough.** The encoder number in it must be at least 24 on VCN 2, 33 on VCN 3 and 22 on VCN 4 (`write_memory_supported()`). VP9 also asks 8.24.4, 4.33.7, 9.23.13 or 9.7.18 (`uncompressed_header_offset_supported()`). The current files for Renoir pass; the others were not looked at.
- **"Behind a flag"** is `RADV_EXPERIMENTAL=video_decode`, which Mesa describes as "experimental video decoding support on GFX6-9" (`docs/envvars.rst`). `radv_probe_video_decode()` says why: the engine cannot write to memory by itself, which Vulkan's `SetEvent` needs, "and is required to pass CTS". FFmpeg 8.1.4 does not call `SetEvent` for video, so that gap does not touch our player. It does not prove that the pictures are right.
- On a card with two engines, only the first one decodes everything (`vcn_v3_0_ring_patch_cs_in_place()`, "The first instance can decode anything"). R5 names one ring, the first.

### Where the chip can and Vulkan cannot

These are: AMD before GCN; Intel from G45 to Broadwell and Cherryview; and VP9 on Raven.

| Choice | What it gives | What it costs |
|---|---|---|
| **The processor goes on** (advice) | Works today, with every format | Nothing |
| VA-API in FFmpeg, with Mesa's `r600` and `radeonsi` | H.264 up to 2048x1152 on AMD before GCN (`r600/radeon_video.c`, `rvid_get_video_param()`), and VP9 on Raven | libva (MIT), a second Mesa driver, a second way through the DRM library, and a second way to show a picture. Mesa's list for VA-API has no Intel driver (`meson.build` 851) |
| VA-API with Intel's `intel-vaapi-driver` | The old Intel chips | The same, and the project is archived: its last change is of October 2024. The text at the head of its `COPYING` is MIT; the whole project was not checked |
| Video in `hasvk` | Vulkan for Ivy Bridge to Broadwell | Code of our own in Mesa for old chips. The author of ANV's first decoder wrote in January 2023 that he had "a port for hasvk" ([Mesa !20782](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/20782)); it is not in 26.3.2. Whether it can still be found was not looked into |

The first choice does not block the others. When the old cards draw in R5 (steps L6 and L7), and somebody has such a computer, `hasvk` is the one to look at first for Intel, because the player then needs no second way. For AMD before GCN there is only VA-API.

## 3. AMD

`amdgpu` does everything that sections 3 and 6 of the old plan asked of us: the start with the table for the security processor, the second memory hub, the interrupt, power off after a time without work (`amdgpu_vcn_idle_work_handler()`), a reset of the engine alone (`vcn_v2_0.c` 2146, `.reset = amdgpu_vcn_ring_reset`), sleep and shutdown. What Linux writes on the AMD test computer is in `docs/design/VIDEO-LINUX-CAPTURE.md`, to compare with.

What it asks of us:

1. **The firmware is not optional.** Without the `vcn` file the whole card does not start, also when nobody wants video. `amdgpu_vcn_early_init()` asks for it as required, and only the answer "not there" (`-ENOENT`) lets a start go on; a missing file gives `-ENODEV` (`amdgpu_ucode_request()`). The made-up card shows the same. R5's package has the file. A card whose video engine is turned off for good, or that never had one, starts and draws, and programs see no video.
2. **The glue** names the video ring, hands jobs to it, and passes on what `amdgpu` says: the version of the engine, the version of its firmware and the formats. There is no list of cards of ours. Built.
3. **Jobs go in through Linux's own check** (`amdgpu_cs.c`), not directly on the ring. Built. On UVD 5 and 6 that check also puts the addresses in the job (`amdgpu_uvd_ring_parse_cs()`).
4. **R5 checks a job first.** Built; the reason is under this list.
5. **Old cards.** GCN 1 and 2 need Linux's option for them, and with it `uvd_v3_1.c`, `uvd_v4_2.c` and their firmware. That belongs to step L7.

### Can a program reach registers that it should not?

In Linux's source nothing stops it, on VCN 2 and newer. This is what is there:

| Engine | What Linux does with a job |
|---|---|
| UVD 5 and 6 | Reads it, and refuses every register but five (`amdgpu_uvd_cs_reg()`) |
| UVD 7, VCN 1 | Looks at it for other reasons, or not at all. VCN 1 sets `UVD_RBC_XX_IB_REG_CHECK` to 3 |
| VCN 2 and 3 | No list. The same register is set only when the engine starts with dynamic power gating, and not when it starts without (`vcn_v2_0_start()`, `vcn_v2_5_start()`, `vcn_v3_0_start()`) |
| VCN 4 and 5 | A job is a list of packages. Linux only looks for AV1 |

A list of registers alone is not enough. The register for commands also takes those of the kernel, and one of them writes any register of the card: `VCN_DEC_KMD_CMD` with `VCN_DEC_CMD_WRITE_REG`, as in `vcn_v2_0_dec_ring_emit_wreg()`. So R5 also checks the values of that register. A program can change its buffer after a check, so the card runs a copy.

With that, a job for VCN 2 or 3 holds only writes to five registers, "nothing", and the ten commands that RADV sends. For VCN 4 and 5 it holds only the packages for decoding, for a time stamp and for writing one word in the program's own memory.

**What stays unknown:**

- What the value 3 in `UVD_RBC_XX_IB_REG_CHECK` stops, and whether the engine refuses the kernel's commands in a program's job. Nothing in the source says it. R5 does not depend on it.
- What the firmware does with a message that is wrong on purpose. The message, the film and the tables are read by AMD's firmware from the program's memory; neither Linux nor R5 reads all of it. The engine reaches memory through the program's own table of addresses. This is the same on Linux.

**VCN 1 and UVD get no jobs.** On VCN 1 the kernel's "write a register" and the program's "table of chances" are the same number, so a list cannot tell them apart. RADV hides its decoder on those engines behind a flag. The processor decodes there, and the log says why. These belong to V4.

`radeon_hd` gets no video engine of its own. If AMD's core turns out not to work on the AMD test computer, the old section 3 is the way back; it is in the git history of this file, before 29 Dec 2026.

## 4. Intel

`i915` starts the engine and does its interrupt, workarounds, hang, power saving and shutdown. What it asks of us:

### The engine

**Written on 29 Dec 2026, for all cards that the glue takes. It ran on a real card, Comet Lake, on the same day** (section 9, "V1 on a real card"). Points 1 to 3 below say why it is as it is. Point 4 is solved: the shell now limits programs by the computer's memory, not by 512 buffers (#6452).

1. **Name it.** `fill_block()` and `i915_facts()` take the engines from `i915`'s own list, `VCS0` first.
2. **Send the job there.** `i915_submit()` takes the engine from `job->ring`: `I915_EXEC_BSD`, with `I915_EXEC_BSD_RING1` for the first one when there are two. On version 9 only the first can do H.265 (`anv_physical_device.c` 2952), so R5 names only that one there.
3. **One line of jobs per engine.** The glue makes one context for a program, with `I915_CONTEXT_CREATE_FLAGS_SINGLE_TIMELINE`: every job waits for the one before it, on whatever engine. The pictures would be right, but the window would wait for films that are decoded ahead, and a long decode would hold up drawing. It needs a context for each engine, with the same addresses, and `wait_fence()` may then only skip waits of the same context.
4. **Buffers.** The glue passes no limits on, so one buffer may be 64 MB and one program may have 512. The Driver Kit has this on its list already, for drawing. Video adds many buffers to a program that draws as well, so it has to be done first.

### H.265 and the HuC

- The HuC is a small processor beside the engine, and the GuC checks its signature. On version 9 and 11, and on Tiger Lake and Rocket Lake, `i915` leaves both off by itself (`intel_uc.c`, `uc_expand_default_options()`). R5 has to set `enable_guc` to 2, "HuC load", before `i915` starts. Nothing sets it today. Jobs still go the same way as now: only the value 1 gives them to the GuC.
- With that value the start asks for two files. For Comet Lake they are `cml_guc_70.1.1.bin` and `cml_huc_4.0.0.bin` from revision 5 on, and the `kbl` files of the same versions before that (`intel_uc_fw.c` 105-128). The recording names `kbl` for the Intel test computer.
- **A missing file is safe:** `i915` writes "GuC is uninitialized" and goes on, without H.265 (for VP9 see section 10, point 4). **A file that does not start is not safe:** `i915` then gives up the whole card (`__uc_init_hw()` answers `-EIO`, and `i915_gem_init()` declares it "wedged"), and R5 draws in software. That is why video has a setting of its own, off by default. **It cannot start again without video in the same session:** once a firmware was tried, its place in the card's memory is locked until the computer starts again, and `i915` then refuses to go on without it, because the card could hang (`__uc_check_hw()`). So R5 writes down that a start with video began (`gpu-driver/VideoStart.cpp`, #6427). When the last one did not end well, the next start is without video, until R5 or the firmware has a new version.
- After a reset of the whole card `i915` loads both again (`intel_uc_init_hw()`, called when the GT starts again).
- The glue has to report the state (`intel_huc_check_status()`), and the DRM library has to pass it on as `HUC_STATUS`.
- **The place of the firmware.** `i915` keeps the top 18 MB of the card's address table for it (`ggtt_reserve_guc_top()`), and R5 has taken out the part of the screen (`intel_vgt_balloon()`). These two may not overlap. On the Intel test computer that has to be read from the log.
- **Arc A series and Meteor Lake.** On Arc the HuC may be loaded through another device of the chip (`check_huc_loading_mode()`), whose Linux driver is not in the layer. Meteor Lake has its video engines on a second GT; the glue knows that since 31 Dec 2026, tried on a made-up card only. Both belong to step L6. Without the HuC, H.264 does not depend on it; VP9 is section 10, point 4.

### Why ANV hides it

`ANV_DEBUG=video-decode` has been needed since the first decoder of January 2023. Its author wrote then: "It's disabled by default, needs to be validated on newer hw and is missing at least one feature around status queries" ([Mesa !20782](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/20782)). A newer reason was not found; the comments below that request could not be read without an account. What does count for us:

- Mesa's own test machines run video with the flag set (`src/intel/ci/gitlab-ci-inc.yml` 401). Their lists of known failures name no H.264, H.265 or VP9 decoding. On Alder Lake two questions about AV1 formats fail.
- H.265 was developed on Comet Lake: "Tested only on gen9 (CometLake)" ([Mesa #8700](https://gitlab.freedesktop.org/mesa/mesa/-/issues/8700)).
- **In our own recording of Linux on the Intel test computer all ten films gave the same pictures as the processor**, with this flag and the HuC loaded.

So the flag means "nobody at Mesa has said that it is finished". R5's patch `haiku-anv-video-engine.patch` asks the kernel instead: when the kernel names a video engine, ANV offers video, for every chip. R5's kernel names one only with `gpu_maker_video true`, so without that setting nothing changes. Whether the pictures are right on a chip that nobody tested is found by the check in section 9. The flag still works for a test.

The patch does two more things. VP9 needs the HuC firmware, as H.265 does, because ANV's decoder of VP9 uses `HUC_*` commands and nobody has seen it work without that firmware. And the queue names the same formats as the extensions do; it named H.265 and VP9 always.

The patch is in Mesa from -15 on. `r5-video-test` still sets the flag for itself, so that it also works with an older package.

RADV already works this way: it asks the kernel for the engine and its firmware (`radv_probe_video_decode()`), and only UVD and VCN 1 need `RADV_EXPERIMENTAL=video_decode`. Lavapipe has no video.

### Which chips the glue takes

`is_known_id()` in `r5_i915.c` takes versions 8 to 12 with a shared cache and four levels of page tables. It also takes Broxton, Gemini Lake and Meteor Lake, which have no shared cache but can look into the processor's, and Elkhart Lake and Jasper Lake, which have shorter addresses. Until 31 Dec 2026 it did so only with video on. Then one bad start with video, which turns video off, would have turned off the card as well. Broxton is always refused behind an IOMMU, because `i915` stops all processors there and the layer cannot. Cherryview and separate cards are refused.

## 5. The recording of Linux

Made on 28 Dec 2026 on both test computers, before any code. `docs/design/VIDEO-LINUX-CAPTURE.md` says what was recorded and how, and what it has found.

- **Test files.** `scripts/hw-trace/make-video-tests.sh` makes ten films from FFmpeg's test pictures, so no licence comes with them: H.264 8 bit, H.265 8 and 10 bit, VP9 8 and 10 bit, each 1920x1080 and 3840x2160, 120 pictures. FFmpeg's `framemd5` from the processor goes with them. The same files are used in R5: `r5-video-test <folder>` decodes each film with the card and with the processor, compares every picture, and compares the processor's with `framemd5`. It uses the add-on's `HardwareVideo`, so it takes the player's way to the card. For a wrong picture it names the number and the plane.
- **Intel:** complete. All ten films gave the processor's pictures, with `i915.enable_guc=2`.
- **AMD:** nine of the ten. One H.265 film with 10 bits did not start in Linux itself. Why was not looked into, and it has to be known before R5 is blamed for the same.
- **Missing:** a sleep on AMD while a film plays.

It was made to copy a start from. With the maker's own driver it has two other uses. When an engine does not start in R5, the list of register writes shows where R5's start leaves Linux's. And when a film gives other pictures in R5, it shows that the card and Mesa can do that film. The recording is of Linux 7.3.6 and the core is of 7.3.11, so a difference is not always a mistake.

## 6. R5 GPU interface and R5 DRM library

The interface has what video needs since step A2, and both cores use it: a table of rings and a table of formats after the vendor block, `ring` in `CS_SUBMIT`, and one queue per program per ring. `docs/GPU-ARCHITECTURE.md` describes it. What is left:

| Part | Change |
|---|---|
| Intel block | The state of the HuC, as a new field at the end. The engine table is there already |
| `r5_translate_i915.c` | `HUC_STATUS` from that field, instead of always "no" |
| `r5_translate.c` | Done: three names for the same ring. `UVD` for cards up to Vega, `VCN_DEC` for VCN 1 to 3, and `VCN_ENC` for VCN 4 and 5, where one ring does both and RADV asks for it by that name (`vcn_dec_caps()`: `ip_type`). The driver goes by the version of the engine, and its vendor block has a ring for that one only. `HW_IP_COUNT`, `HW_IP_INFO`, `MAX_IBS` and `r5_ring_of()` go with it; the versions of the firmware come from the block |
| `BO_PRESENT_MARK` | Nothing any more. It records the file's last job on ring 0 only (section 7), in R5's core and in the shell |
| Activity | Nothing. Time on the video ring is counted under `R5_GPU_ENGINE_VIDEO_DEC` in both cores |

**Buffers.** Video needs no new kind of buffer. ANV and RADV make ordinary ones for the stream, the pictures and the engine's own memory. The shared page and the stack of the engine belong to the kernel driver. The marks "put this in an error report" and "protected" are not needed: ANV leaves protected contents out of its video queue (`anv_physical_device.c` 2962), R5's library refuses it, and the layer builds `i915` without it (`r5_i915_config.h`). Films with copy protection stay out of reach.

**What the review of step A2 left for A3 and A6** was about R5's own core:

| Point | With the maker's core |
|---|---|
| The wait for a hardware ID, 100 ms | Gone: the core gives those out. The shell has another wait of 100 ms, for room on a ring (`r5_core.h`, `submit()`), and it only counts when nothing on that ring runs |
| Room for 16 jobs on the ring | The core's. It answers "busy" and the shell tries again |
| The TLB of the video engine | The core's |
| `ring_holds`, closing the device, shutdown, start after a sleep | The core's. The shell already keeps the memory of a job until its fence is there |
| Export of a sync file, up to 5 seconds | Not the same code any more. Not measured |

One limit of the shell matters here (`CHANGELOG.md`, 29 Dec 2026, "The shell"): jobs that wait keep their places, so one program can keep a ring from others for 15 seconds. Two players at once is a test for V2.

## 7. Media Kit and MediaPlayer

### The route

| Route | For | Against |
|---|---|---|
| **FFmpeg's Vulkan decoder** (chosen) | One route for AMD and Intel. FFmpeg reads the stream, keeps the reference pictures and can go back to its software decoder | R5 has to keep its own FFmpeg recipe up to date |
| FFmpeg with VA-API | Most used on Linux | Needs libva and a second driver interface: Mesa's Gallium driver for AMD, which R5 does not build, and Intel's separate media driver |
| Our own code on Vulkan Video | FFmpeg could stay at 6.1 | We would write the reading of every format ourselves, with all the damaged files that exist |

The FFmpeg recipe lives in the repository, as those of Mesa and PDFium do. It is built with `--enable-vulkan`, without `--enable-gpl` and `--enable-nonfree`, and with the libraries that the HaikuPorts package uses, after a check of each licence. HaikuPorts programs that need `ffmpeg6` can keep that package next to it.

The libraries are not a package of their own on a computer. They are in `haiku_datatranslators`, the package of the plugin, under names that only the plugin asks for (`docs/FFMPEG.md`). The update service replaces packages that a computer has and never brings a new one, so a separate package would not reach a computer that updates. The recipe's own package, `r5_ffmpeg`, is an input of the build, like Skia's and PDFium's.

### The decoder

- The plugin makes one Vulkan device per program, the first time a video could use it. app_server's device is not involved.
- FFmpeg asks which picture format to use (`get_format`). The plugin answers "Vulkan" when the driver has the format, the bits and the size, and the software format otherwise.
- **First version, with a copy.** The graphics card copies the picture into memory that the processor can read quickly (`av_hwframe_transfer_data`). The plugin converts it as it does now, from NV12 or P010. This works for every existing application, because `BMediaTrack::ReadFrames()` does not change.
- **When something goes wrong during a video,** the plugin opens the software decoder and gives it the packets since the last key frame again, which it keeps for this purpose. The video stands still for a moment and goes on. The amount kept is limited; when it is not enough, the picture stays until the next key frame.
- It never tries the graphics card again for that file. After a lost device it does not try again in that program.
- A setting in the Media Kit's own settings file turns hardware decoding on and off. It is for testing and support. There is no switch in Settings.
- A video that changes size halfway keeps the size that the application was told. Later pictures are made to fit in it, with black at two sides when their shape is another one.

**Built in step A5** (`HardwareVideo.cpp` and `AVCodecDecoder.cpp` of the plugin, `docs/FFMPEG.md`, "Video on the graphics card"). It is off by default until it has worked on a computer with a video engine. The packets that are kept are at most 64 MiB and at most 2048. An error from the driver counts as a lost device; an error in the stream does not.

### Without the copy

4K video at 60 pictures per second is 0.75 GB per second as NV12 and 2 GB per second as `B_RGB32`, for each time it is copied. That is worth avoiding.

MediaPlayer gets a second way to show video:

1. It asks the decoder for the picture as a Vulkan image instead of pixels.
2. It converts colours, scales and draws the subtitles in one shader, on the graphics card.
3. It shows the result through `VK_RFIVE_view_surface`. app_server already takes such pictures without a copy, also under glass, shadows and rounded corners.

**A finished picture must not wait for a later decode job.** The present mark recorded the last job of the file on every ring. MediaPlayer decodes ahead, so the mark of a finished picture also named a decode job of a later one, and app_server would show the picture too late. Since step A7 the kernel records only the last job on ring 0. Every image that is shown is drawn there, by RADV, ANV and Zink. That is enough: the drawing waits for its own decode job, so when the drawing is done, the decoding of that picture is done too. The program still cannot give a number of its own. An earlier version of this design gave the call a field for the ring, set by Mesa. That is not needed, because the answer is always ring 0, and Mesa and the R5 DRM library stay as they are.

app_server does not change for this. The colours must match those of the software path for BT.601, BT.709 and BT.2020, in full and limited range. HDR films (PQ and HLG) are converted for an ordinary screen with one table on both paths (`docs/FFMPEG.md`, "HDR films").

The call for step 1 is new, and applications outside R5 can use it too. The owner chose `BVideoPicture` and `BVideoView` in the Graphics Kit for it (28 Dec 2026, `docs/design/GRAPHICS-KIT.md`, "Video"). MediaPlayer uses them for all videos, also for those that the processor decodes.

In MediaPlayer the frame still goes from the producer to the consumer in a media buffer, so the timing and the dropping of late frames are those of before. The picture itself waits in the node manager under the ID of that buffer, and the buffer stays empty. The view says each moment whether it wants pictures or bitmaps. When that changes, or when there is a new device, the producer reads the current frame again, also while the film is paused.

Written on 28 Dec 2026 and off by default (`docs/FFMPEG.md`, "Showing it without a copy"). The change of the present mark is a pull request of its own.

Showing the video on a plane of its own in the display engine, with the graphics engine asleep, saves the most power in full screen. It depends on Display Core and is not part of this plan.

### What an application sees

Nothing changes in the Haiku API or ABI. An application that reads frames gets the same frames. `GetCodecInfo()` keeps its short name, and its long name says when the graphics card does the work, so that MediaPlayer's file information can show it.

## 8. Licences and patents

These are facts for the owner, not legal advice. **No firmware comes in without the owner's yes.** Decisions 6 to 8 are that yes for the cards that R5 drives. The packages are published and in the list of the image (29 Dec 2026).

### Firmware

The names are from Linux 7.3.11 (`intel_uc_fw.c`, `amdgpu_vcn.c`, `amdgpu_uvd.c`), the licences from `WHENCE` of linux-firmware, read on 29 Dec 2026.

| Cards | Files | Licence | Needed for |
|---|---|---|---|
| **Comet Lake (Intel test computer)** | `kbl_guc_70.1.1`, `kbl_huc_4.0.0`; from revision 5 `cml_guc_70.1.1`, `cml_huc_4.0.0` | `LICENSE.i915` | H.265 |
| Skylake; Broxton; Kaby and Coffee Lake; Gemini Lake | `skl`, `bxt`, `kbl` and `glk` files: GuC 70.1.1, HuC 2.0.0 or 4.0.0 | `LICENSE.i915` | H.265 |
| Ice Lake; Elkhart and Jasper Lake | `icl` and `ehl` files: GuC 70.1.1, HuC 9.0.0 | `LICENSE.i915` | H.265 |
| Tiger Lake, Rocket Lake, Alder Lake-S | `tgl_guc_70`, `tgl_huc` | `LICENSE.i915` | H.265 |
| Alder Lake-P, DG1, Arc A, Meteor Lake | `adlp_guc_70` with `tgl_huc`; `dg1_`, `dg2_` and `mtl_` files | `LICENSE.i915` | The GuC for drawing too, the HuC for H.265 |
| Lunar Lake and later, `xe` | `lnl_`, `bmg_` and `ptl_` files | `LICENSE.xe` | Not looked into yet |
| **Renoir and the chips like it (AMD test computer)** | `green_sardine_vcn`, `renoir_vcn` | `LICENSE.amdgpu` | **The start of the card**, and all video |
| Other cards with VCN | One `vcn` file per chip, from `raven_vcn` to `vcn_5_3_0` | `LICENSE.amdgpu` | The same |
| GCN 1 to Vega | One `uvd` file per chip, from `tahiti_uvd` to `vega20_uvd` | `LICENSE.amdgpu` | The same; the start asks for the file of the encoder (`vce`) in the same way |
| AMD before GCN, `radeon` | `R600_uvd` to `SUMO_uvd` | `LICENSE.radeon` | Only with VA-API |

- `LICENSE.amdgpu` is the licence of the AMD firmware that R5 has already. `LICENSE.i915` allows passing the files on in binary form without changes, with the notice, forbids reverse engineering, and has a limited patent licence for use with an operating system under an OSI-approved licence. `LICENSE.xe` has the same terms. `LICENSE.radeon` allows passing the files on in binary form with the notice and forbids reverse engineering, and it points to the export laws of the United States.
- On Intel "H.265" may turn out to be "H.265 and VP9" (section 10, point 4).
- **Agreed on 29 Dec 2026:** the two `kbl` files, the two `cml` files for later revisions, `green_sardine_vcn`, and the three that AMD's core needs to start and that are not for video (`green_sardine_asd`, `_ta` and `_sdma`). That answers the question in #6413.
- Each file comes in with its SHA-256 and licence in `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`, and the licence text beside it.
- The layer gives a driver only the files of that list, each with the SHA-256 that is there (`linux-layer/README.md`).

### How the firmware gets into R5

**Chosen by the owner on 29 Dec 2026: all in the image** (decision 8). `distro/gpu-firmware/pack-gpu-firmware.sh` makes the packages, from linux-firmware 20261224:

| Package | Cards | Files | Unpacked | The package |
|---|---|---|---|---|
| `r5_amd_gpu_firmware` | `amdgpu`, and `radeon` for the cards before GCN | 985 and 4 links | 128.0 MB | 43.6 MB |
| `r5_intel_gpu_firmware` | `i915` and `xe` | 140 and 4 links | 36.5 MB | 16.6 MB |

Together 60.2 MB. The image of 29 Dec 2026 is a volume of 2147 MB with 871 MB in use, so the packages fit without making it larger. The download of the image grows by about their size, because they are compressed already.

The packages have every file of the four folders, also for compute cards and in older versions. One file is not in them: `isp_4_1_1.bin`, for a camera, is under `LICENSE.amdisp`, which allows it for one series of chips only, and which AMD can end. The owner chose to leave it out (29 Dec 2026). Linux 7.3.11 also names 38 files that linux-firmware does not have.

The rest of this section is how the choice was made. The sizes in it are of linux-firmware of 4 Dec 2026, not compressed, read from the list of files of a mirror.

| Files | Number | Size |
|---|---|---|
| Video, AMD: UVD, VCE and VCN, all chips | 66 | 21 MB |
| GuC, HuC and GSC, Intel, the versions that `i915` asks for first | 26 | 10 MB |
| Everything of `amdgpu`, also for drawing, for cards that R5 leaves out, and older versions | 739 | 125 MB |
| Everything of `xe` and of `radeon` | 261 | 15 MB |

So all of it together is at most about 150 MB, next to an image of Alpha 1 that is a download of 816 MB.

| Choice | For | Against |
|---|---|---|
| **All in the image, in packages of their own** (advice) | Every card works at the first start, also without a network, and when somebody puts in another card | The image grows by at most about 150 MB, less when the files for cards that R5 leaves out are taken off |
| Fetch what the card needs after the first start | A small image | The first start is without the card, it needs a network, and it needs a service that knows which card wants which files |
| In the image what most people have, the rest fetched | Something between | Both kinds of work |

With this choice nothing has to be fetched on a person's computer:

1. **Done.** `distro/gpu-firmware/firmware.tsv` names every file, its size, its SHA-256 and its licence. `make-list.py` writes it from `WHENCE` and stops at a licence that nobody has read. It makes no selection, and stops at a file that `WHENCE` does not name.
2. **Done.** `pack-gpu-firmware.sh` takes those files from one fixed commit of linux-firmware, compares each with the list and makes the packages. The files do not go into git.
3. **Done**, with the owner's yes of 29 Dec 2026. The packages go the way of every R5 package (`distro/packages/README.md`): a GitHub Release with a SHA-256 in `packages.sha256`. A new version needs a new yes. `distro/UserBuildConfig` installs them.
4. **Done.** The same list makes the table that the layer checks before it gives a file to a driver.

**The very first start, and no internet.** With the advice these need nothing special: the files are on the stick, in the installed system and in the recovery partition. It is also the reason not to fetch: Wi-Fi may not work yet on a new computer, and people start R5 from a stick to see whether it runs.

**A card without its file must still show a picture,** whatever is chosen. A file can be missing, damaged, or not made yet for a brand-new card.

| Card | What happens without the file | What the person sees |
|---|---|---|
| Intel up to version 11, Tiger Lake, Rocket Lake, Alder Lake-S | The drawing side starts without it (`uc_expand_default_options()`). Only H.265 is gone, and perhaps VP9 | Nothing, but the processor plays those films |
| Intel that needs the GuC to draw: DG1, Alder Lake-P, Raptor Lake and later | The core gives up the drawing side | The same picture. `intel_extreme` or the computer's own firmware makes it, and R5 draws in software |
| AMD | `amdgpu` stops while it collects its files, before it starts an engine (`early_init`, `amdgpu_ucode_request()`) | The picture that the computer's own firmware made has to stay, and R5 draws in software in it. For AMD the screen part is in the same driver, so the resolution cannot be changed then |

For AMD the made-up card shows it: a start without the `vcn` file fails, and the computer goes on. `amdgpu` then keeps the files that it had read already, almost 1 MB, until R5 starts again. A real card has not shown it yet. It becomes a test of the first AMD stick or of the made-up card: take one file away, and the desktop has to come. The person gets a message that says which card has no firmware, and that R5 works without it. Where that message belongs is a question for the Driver Kit.

One thing has to be solved: the update service never brings a new package to a computer that has R5 already (section 7). Either it learns to, or the files go into a package that every computer has.

This is for all firmware of the makers' drivers and not only for video, so the Driver Kit has to agree with it.

### The rest

| Part | Licence | Notes |
|---|---|---|
| Linux's `i915` and `amdgpu` | MIT files only | `docs/LICENSING.md` has the report. The video files on the lists carry the MIT text or an MIT line |
| FFmpeg 8.1, without GPL parts | LGPL-2.1-or-later | Shared library, source offer. In R5 (`docs/FFMPEG-LICENSE-REPORT.md`) |
| Mesa (RADV, ANV) | MIT | In R5 |
| R5's shell, glue, interface and library | MIT | |

- **Mesa** calls H.264, H.265 and VC-1 its patent codecs. `-Dvideo-codecs` leaves them out by default (`all_free`), and its description says that distributors may want to ask their legal department.
- **R5 already ships** software decoders for H.264 and H.265, in FFmpeg. Decision 1 adds the code that drives the hardware decoders in Mesa.
- Whether a licence for the hardware covers the software that drives it is a legal question. This document does not answer it.
- Decision 1 is one build option: `-Dvideo-codecs=all_free,h264dec,h265dec`. No encoder and no VC-1. Going back means building Mesa without the last two; the applications then use the processor again.
- Before anything is added: the report that `docs/LICENSING.md` asks for, the rows there, `THIRD_PARTY_NOTICES.md`, and the licence texts.

## 9. Steps

"Compare" always means: the decoded picture before colour conversion, by checksum, against the processor's. These formats prescribe the exact result, so one different bit is an error.

### What became of the old steps

| Old step | What it was | Now |
|---|---|---|
| **A0**, **I0** Recordings | Linux on both test computers | Done, except a sleep while a film plays on AMD |
| **A1**, **A2** FFmpeg; rings | | Done |
| **A3** AMD: firmware, start, ring, interrupt, stop | Kernel code of our own | **Gone** as kernel code. The firmware file and the check of a job stay, in V3 |
| **A4** RADV, `r5-video-test`, comparison | Stick 2 | **Changed.** The code is done. The comparison comes in V1 for Intel and V3 for AMD |
| **A5** The plugin | | **Same**, and done. It has not met a real card yet |
| **A6** AMD: hang, sleep, power off when idle | Kernel code of our own | **Gone** as kernel code. The tests stay. Sleep waits for the Driver Kit: with the maker's core the computer refuses to sleep |
| **A7** MediaPlayer without the copy | | **Same**: written, in #6375 and #6359 |
| **A8** On by default | | **Changed.** It cannot come before the maker's core itself is on by default, which is the owner's choice |
| **I1** Intel: engine, context, interrupt, reset, stop | Kernel code of our own | **Gone**, except for a little glue (section 4) |
| **I2** GuC and HuC | Kernel code of our own | **Changed**: one setting, two files, one answer |
| **I3** ANV and all formats | | **Same**, in V1 |
| **I4** Hang, sleep, on by default | Partly kernel code | The kernel part is **gone**. The rest is V2 and V4 |

This says what is no longer needed if the maker's core works. For Intel and for AMD a real computer has shown that it renders and that it decodes.

### The order: Intel first

**Intel first (decision 5), together with the open checks of L4. AMD right after it, on the stick of L5.**

- Intel's core rendered on a real computer first. AMD's followed on 30 Dec 2026.
- ANV's flag is no reason to wait. Linux gave the right pictures on the same computer with it.
- What Intel shows about the shell (two rings, the mark, the player) counts for AMD too.
- The one thing in favour of AMD is Mesa: there it is on by default.

| Step | What it gives | On a PC or in QEMU | Stick | How a mistake shows |
|---|---|---|---|---|
| **V1** Intel, first pictures | `gpu_maker_video true` in the settings of the screen's driver. With it the glue sets `enable_guc` to 2 and names the engine. Without it all stays as it is | The made-up card of `scripts/linux-layer-test` has a video engine: a job on each ring, order between them, a missing firmware file, a refused one | **Stick 1, the one with the open checks of L4** | **Done on 29 Dec 2026: all ten films are right** (below the table). `r5-video-test` compares them, and names the first picture that differs and the plane |
| **V2** Intel, it can stay on | MediaPlayer without the copy, a hang while a film plays, two players, an hour of playing, power against the processor | The fallback with `test_fail_picture`, the look with colour bars, and the card's own check with a wrong checksum | **Stick 2.** Free for L4b too, if that is ready | The desktop has to go on; the film goes on with the processor |
| **V3** AMD | The same for the AMD test computer: glue, firmware, the list of registers, both checks above | Done: jobs on the made-up AMD card, `scripts/test-linux-amdgpu.sh` | **Stick 3, one of those of L5**, after the card draws. The steps are in `gpu-linux-core/AMD-START.md`, "The stick" | As V1 and V2. The recording is there for a start that fails |
| **V4** More cards, on by default | Per family, when L6 and L7 bring it: UVD and VCN 1 by a patch in RADV, with the card's own check to decide; GCN 1 and 2; Arc; `xe` | | With the sticks of those steps | The same ten films on each |

**Packages.** V1 needed Mesa 26.3.2-14 and libdrm 2.4.134-13, which have the H.264 and H.265 decoders and pass on the state of the HuC. They are in the image since 29 Dec 2026.

Three sticks, of which 1 and 3 are needed anyway. The old plan had four for AMD and two for Intel. If V3 fails, everything that differs is found in one round against the recording and fixed together, as `docs/HARDWARE-BRINGUP.md` says.

### V1 on a real card

29 Dec 2026, on the Intel test computer: Comet Lake (8086:9b41), Intel's own driver with `gpu_maker_video true`, Mesa 26.3.2-14, libdrm 2.4.134-13. The GuC and HuC loaded (`kbl_guc_70.1.1`, `kbl_huc_4.0.0`) and the log says that the firmware for H.265 runs. The desktop was drawn by the same card meanwhile.

| Format | 1920x1080 | 3840x2160 |
|---|---|---|
| H.264, 8 bit | 120 of 120 | 120 of 120 |
| H.265, 8 bit | 120 of 120 | 120 of 120 |
| H.265, 10 bit | 120 of 120 | 120 of 120 |
| VP9, 8 bit | 120 of 120 | 120 of 120 |
| VP9, 10 bit | 120 of 120 | 120 of 120 |

The numbers are pictures of the card that are the same, bit for bit, as those of the processor. The processor's pictures also had the checksums made on a PC. The syslog of that start has no hang, reset or panic, and ends with a normal shutdown.

What this does not show:

- **Speed and power.** The program decodes every film twice and compares, so its times say nothing about playing.
- **MediaPlayer.** The program uses the player's code to reach the card (`HardwareVideo`), but not its decoder class, its copy or its window.
- **Other films.** These are ten films of FFmpeg's test pictures, of 120 pictures each. Interlaced video, a change of size, jumping in a film and damaged files were not tried on the card.
- **Other chips,** and VP9 without the HuC (section 10, point 4).

### What is left before MediaPlayer uses it by itself

The owner said yes on 29 Dec 2026 to drawing and video by Intel's own driver, on by default on Comet Lake (`8086:9b41`). The table says what was seen on that card by then, and what is still open.

| # | What | Who | State |
|---|---|---|---|
| 1 | **Mesa has to offer video without a switch.** ANV hides it behind `ANV_DEBUG=video-decode`. The test program sets that for itself; MediaPlayer does not. A patch in ANV: on when the kernel names a video engine. It needs a new Mesa package, and publishing that needs the owner's yes | Video | Written ([#6462](https://github.com/r5-operating-system/r5os/pull/6462)), in the packages from Mesa 26.3.2-15 on |
| 2 | **The card's own check** ("One code for all chips" below), so that a chip that nobody tested cannot show wrong pictures without R5 noticing | Video | In R5 ([#6463](https://github.com/r5-operating-system/r5os/pull/6463)). On the Intel card H.264 with 8 bits passed, in 24 ms; the other formats were not asked for yet |
| 3 | **Playing in MediaPlayer on this card,** first with the copy and then without: jumping, a change of size, two players at once, an hour of playing, damaged files, and the power it takes against the processor | Video, stick 2 | On 29 Dec 2026 one H.264 film of 1920x1080 played for a minute from the Intel card: 1777 pictures, and the processor did not have to help. Without the copy it gave 387 pictures in 13 seconds; then a person closed it. Still open: two films at once, an hour, jumping, a change of size, damaged files and the power |
| 4 | **A hang while a film plays.** The desktop has to go on and the processor has to finish the film | Driver Kit, then stick 2 | Half. On 29 Dec 2026 `gpu-check` hung the Intel card five times, twice of those in the video engine. Each time only the program that hung was ended, and others went on, also on the video engine. No film was playing |
| 5 | **Turning it on.** `gpu_maker_core` and `gpu_maker_video` in the settings of the screen's driver, and `hardware` in `Media/video_decoding` | The owner said yes for this card | `hardware` is on for MediaPlayer. The other two come with the Driver Kit's list of cards ([#6474](https://github.com/r5-operating-system/r5os/pull/6474)). Showing the picture without the copy (`show`) stays off until it has played for longer |

Points 1 and 2 are code and need no stick. Points 3 and 4 fit on one stick.

**The stick.** `plant-m10-stick.sh` puts `play-test` on it when `PLAY` names the folder with the two films of `scripts/make-play-films.sh`. That one command plays in MediaPlayer, in less than three minutes: one film, one film without the copy, two films at once, a film whose card stops after 300 pictures, a film while `r5-gpu-hang` hangs the engine for video, and the same film from the processor. `play-test hour` plays one film for an hour. Nobody has to watch, a player that a person closes is not a failure, and Ctrl+C puts the person's settings back. It looks in the log whether the graphics card really did it, writes down the memory and the sensors, and puts the person's settings back. The answers are in `~/m10/video`. The stick needs Mesa -15, because without it MediaPlayer has no decoder.

Not in it: jumping through a film, a change of size and damaged files. The first two are done by hand while a film plays. Damaged files are tested on the host only.

**The switch for point 5.** Without a line `hardware` in the file, MediaPlayer uses the graphics card and every other program uses the processor (`HardwareVideo::GetSettings()`). For a thumbnail Vulkan would have to start each time to give one picture, and no other program was tried on a card. `hardware true` turns it on for all programs, `hardware false` turns it off for all.

There is no list of cards here. `HardwareVideo::HasEngine()` asks the kernel whether a card has a video engine that takes work now. A driver says so only where video is on, so on another card, with Lavapipe, in Safe mode and with `gpu false` the answer is no. Then no Vulkan driver is loaded, nothing is written in the log, and the processor decodes as before. When the answer is yes, the card's own check comes next, and the processor still takes over when the card fails.

**One limit that stays.** ANV says that it does H.264 up to level 5.1 (`anv_video.c` 376), and FFmpeg refuses a film above that. 4K at 60 pictures per second is level 5.2 in H.264, so the processor plays those films. H.265 is not limited in this way. ANV gives VP9 a level too, 3.0, which is too low for 4K. It does no harm here, because FFmpeg 8.1.4 does not read a level from a VP9 film.

QEMU has no video engine, and Lavapipe has no video decoder. FFmpeg can decode FFV1 with ordinary shaders, though, and Lavapipe runs those. An FFV1 file with the setting `test_any_codec` therefore goes the whole way in QEMU: the Vulkan device, pictures in its memory, the copy back and the switch to the processor.

### AMD on a real card, 30 Dec 2026

The AMD test computer decoded all ten films, H.264, H.265 and VP9, with 8 and 10 bits and in 1080p and 2160p. In each film 120 of 120 pictures were right. In MediaPlayer one film gave 598 pictures from the card, and when the card stopped after 300 pictures the processor went on. The desktop was rendered by the processor in that start. Two films at once was closed by hand, and `r5-gpu-hang` was not on the stick.

The part "without a copy" failed. In that start `gpu_present false` kept the card out of windows, so it could not work. But the film should have come from the card with a copy, and it came from the processor. The view got Lavapipe, and after that the kit gave every part of the program Lavapipe, the decoder too. Now the decoder asks for a device with a video engine (`BGPUDevice(B_GPU_QUEUE_VIDEO_DECODE)`). `play-test` says that this part is not judged when the card does not render in windows, and still wants the film from the card. This repair has not run on a card yet.

### One code for all chips

Decision 7. The test computers prove the code; they do not limit it.

- **Nothing in our code names one chip.** The glue takes the engines, the versions and the formats from the maker's driver, which knows them for each chip. Two places in Intel's glue do name one now: `block->platform` knows only Comet Lake and `block->mocs_version` only version 9 (`fill_block()`). Drawing needs those for the other chips as well, so they are on the list of the Driver Kit below.
- **The setting is the same on every card.** `gpu_maker_video` does not ask which chip it is. A chip for which the driver names no engine gets no video, and the processor plays the film.
- **R5 checks the card itself.** Nobody can bring a computer with every chip. So the first time a card is used for a format, the plugin lets it decode a very short film that is in R5, and compares each picture with the known checksums. When they are the same, the card is used for that format from then on. When not, the processor does it, and the log says so. The result is kept with the chip and the versions of the driver, Mesa and the firmware, and the check is done again when one of those changes. The code is `VideoCheck.cpp` in the FFmpeg add-on (`docs/FFMPEG.md`, "Video on the graphics card"); it did not meet a real card yet. It finds wrong pictures, not every fault: a film with other features can still go wrong.
- **We say what was tested.** A card that no one has tried is "not tested" in our texts, also when the code is there for it.
- **What this cannot do:** chips without a Vulkan video driver (section 2) and cards that the makers' drivers do not drive in R5 yet (steps L6 and L7).

### The two open pull requests

- **#6375, MediaPlayer without the copy: finish and merge it now, off by default.** It asks the Graphics Kit for a device and knows no driver, so nothing of this change touches it. Waiting only makes it grow away from `main`. It needs `main` merged in; only `CHANGELOG.md` conflicts.
- **#6359, the mark: done for both cores.** As long as no driver has a second ring it changes nothing that a person can see. It has to be in before V1.

### What the Driver Kit is asked for

A work list, smallest first. None of it is in this pull request.

1. `Buffers.cpp`, `Shell.h`: the mark on ring 0 only. Done in #6359, by the video work.
2. The limits for buffers of `i915` (on its list already).
Items 3, 4, 5, 7 and 9 are written by the video work (29 Dec 2026, step V1).

3. Intel, in `r5_i915.c`: the engines in `fill_block()` and `i915_facts()`, `ring_usable()`, and the state of the HuC.
4. Intel, in `r5_i915_jobs.c`: the engine from `job->ring`, and a context per engine.
5. Intel: `enable_guc` set to 2 before `i915` starts, only with `gpu_maker_video true`.
6. **Done.** The table of SHA-256 in the layer (section 8). The list of firmware and the packages are in `distro/gpu-firmware`.
7. Two engines on the made-up card of the test, with a program that uses both.
8. **Done, and off** (`add_video()` in `r5_amdgpu.c`). AMD's glue: the first video ring with its version, firmware version and formats, and jobs through `amdgpu_cs.c`, for UVD, VCN 1 to 3, and VCN 4 and later. It needs the lists of registers and the setting before it may be on. `amdgpu` does not say which formats have 10 bits, so the table says 8.
9. Intel, all chips: `platform` and `mocs_version` for more than Comet Lake and version 9, and Broxton, Gemini Lake, Elkhart Lake and Jasper Lake, which `is_known()` refuses (section 4).

Items 3, 4, 5 and 7 can also be done by the video work, when the Driver Kit agrees. They touch files that it is not working in now.

The video work does: the DRM library (`HUC_STATUS`, `UVD`, `VCN_ENC`), the patch for ANV, `r5-video-test` with the ten films, the lists of registers for VCN 1 to 3, the card's own check, and the plan of the stick.

## 10. Risks, and what people notice

What people notice is in "In plain words". Nothing goes in What's new before it is measured.

1. **The maker's core is new in R5.** It has run for minutes at a time, not for hours. Video makes it do more: two engines at once, firmware, many buffers.
2. **Firmware that does not start takes drawing with it** on Intel (section 4). Hence a setting of its own, and one start without it on the same stick.
3. **Power saving on Intel.** The GuC writes one of the registers of the deepest sleep of the GPU. Whether RC6 still works with it has to be measured in V1.
4. **Version 9 and VP9.** ANV uses HuC commands to copy data for VP9. The recording had the HuC loaded, so it does not say whether VP9 works without it. If the firmware is not there, R5 offers H.264 only until that is known.
5. **ANV's flag, and "experimental" in RADV.** Fewer people test these. A format that fails the card's own check stays on the processor.
6. **A job is a list of register writes** on AMD up to VCN 3. R5 checks each one and runs a copy; section 3 says what stays unknown.
7. **Our own FFmpeg.** Security fixes are our job. The recipe needs an owner and a place in the update steps.
8. **Damaged and hostile files.** The stream now also reaches a firmware and a kernel driver. The set of damaged files goes with V2; the computer must stay up and the processor must take over.
9. **If the maker's core is dropped**, R5 has no video engine. The old sections 3 and 4 are then the way back, for one chip of each maker.

## Not in this plan

- Making videos (encoding), and JPEG pictures on the graphics card. The engines and the firmware are there; Mesa is built without the encoders.
- The browsers. They have their own FFmpeg and their own video process. The kernel part and Mesa will be ready for them.
- A display plane for full-screen video.
- The blitter engine of Intel, the other half of #5282. `i915` starts it too, so it would be the same kind of change.
