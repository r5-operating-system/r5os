/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The last copy from the back buffer to the screen. On by default on a
 * release-supported GPU (M13), otherwise only when gpu_app_server is set.
 * gpu_app_server false turns it off. A failure stays on the CPU copy.
 */

#ifndef GPU_COPY_H
#define GPU_COPY_H

#include <OS.h>
#include <Region.h>
#include <SupportDefs.h>

class RenderingBuffer;


class GPUCopy {
public:
	static	RenderingBuffer*	BackBuffer(uint32 width, uint32 height,
									uint32 bytesPerRow);
	static	bool				Copy(const BRegion& region,
									RenderingBuffer* back,
									RenderingBuffer* front,
									clipping_rect* bandBounds = NULL);
	static	bool				TookOff();
	static	void				NoteCpu(bigtime_t microseconds);

	// M11 step 3b, decision 4 (docs/APP-SERVER-COMPOSITOR.md): the back
	// buffer and the scanout as export numbers for the compositor's Vulkan
	// device (app_server is the target and its own team). False when the
	// back buffer is not this GTT buffer. generation changes whenever the
	// back buffer or the scanout is a new one (a mode change).
	static	bool				ExportForCompositor(RenderingBuffer* back,
									uint8 backToken[16], uint8 scanToken[16],
									uint32* scanPitch, uint32* generation);
	static	uint32				Generation();
	// #5434: the accelerant may move the frame buffer at a mode change
	// (intel_extreme frees and allocates it on every set_display_mode),
	// and the scanout's GPU mapping holds the old pages. Called before the
	// mode change, with the compositor drained: the held scanout goes, and
	// a new generation makes the compositor import the new one.
	static	void				FrameBufferGone();
	// The calling thread has put this frame on the front itself: its next
	// CopyBackToFront only draws the cursor. Per thread, so a cursor move
	// on another thread still copies.
	static	void				SetFrontCurrent(bool current);
	static	bool				FrontCurrent();
	// M13: the GPU passed its checks and is release-supported
	// (R5_GPU_CAP_AVAILABLE and R5_GPU_CAP_RELEASE). The default of the
	// GPU paths that were tested on that GPU.
	static	bool				ReleaseDefault();

	// GPU performance round 1, A2 and A3 (docs/GPU-ARCHITECTURE.md,
	// "Scanout buffers and page flip"): a new buffer the display can show
	// (R5_GPU_SCANOUT_BO, R5_GPU_SCANOUT_NEW) in this file, shown with the
	// accelerant's R5_DISPLAY_FLIP hook. bits is its CPU mapping when cpu
	// was asked for, else NULL. False when the kernel refuses the size,
	// the pitch or the VRAM. deep: 10 bits a colour (R5_GPU_SCANOUT_RGB10).
	// always: also on a card for which the copy here is not used.
	struct Scanout {
		uint32					handle;
		uint32					width;
		uint32					height;
		uint32					bytesPerRow;
		uint64					displayOffset;
		uint64					bytes;
		void*					bits;
		area_id					area;
	};
	static	bool				NewScanout(uint32 width, uint32 height,
									uint32 bytesPerRow, bool cpu,
									Scanout* scanout, bool deep = false,
									bool always = false);
	static	void				FreeScanout(Scanout* scanout);
	static	bool				ExportScanout(const Scanout& scanout,
									uint8 token[16]);
	// The buffer that the main screen shows, for the conversion to HDR; also on a
	// card for which the copy here is not used. False when it has another size.
	static	bool				ExportFront(uint32 width, uint32 height,
									uint32 bytesPerRow, uint8 token[16]);
	// A3: as ExportForCompositor, for a back buffer that is the whole
	// desktop of several screens: the main screen (mainWidth x mainHeight)
	// may be smaller than it.
	static	bool				ExportDesktopForCompositor(
									RenderingBuffer* back, uint32 mainWidth,
									uint32 mainHeight, uint8 backToken[16],
									uint8 scanToken[16], uint32* scanPitch,
									uint32* generation);
	// The copy here is not for this card, but the compositor may use the back
	// buffer and the scanout: the maker's own driver has the card, and the
	// settings say gpu_compositor_scanout true, or that driver has the screens of an
	// Intel card (GPUNode::IsIntelWithScreens()).
	static	bool				SharesOnly();
	// The switches gpu_page_flip (A2) and gpu_multi_scanout (A3) in the
	// render node's driver settings. Off by default.
	static	bool				PageFlipWanted();
	static	bool				MultiScanoutWanted();
};

#endif
