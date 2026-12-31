/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The graphics card for the video decoder (docs/design/VIDEO-DECODE.md,
 * section 7). FFmpeg talks to it through Vulkan. All decoders of a program
 * share one device.
 */
#ifndef HARDWARE_VIDEO_H
#define HARDWARE_VIDEO_H


#include <SupportDefs.h>

extern "C" {
	#include "avcodec.h"
	#include "hwcontext.h"
}


// "Media/video_decoding" in the person's settings folder, in the format of
// the driver settings. It is read for every video that is opened. When it does
// not say anything about the hardware, MediaPlayer uses the graphics card and
// other programs use the processor. The names that start with "test_" are for
// tests.
struct hardware_video_settings {
	bool	enabled;
		// hardware: use the graphics card
	bool	testAnyCodec;
		// test_any_codec: also a codec that needs no video engine
	bool	testPretend;
		// test_pretend: the processor stands in for the graphics card
	int32	testFailPicture;
		// test_fail_picture: the graphics card fails at this picture, 1 is
		// the first one
};


class HardwareVideo {
public:
	static	void				GetSettings(hardware_video_settings& settings);

			// Whether a card has a video engine that takes work now. It asks
			// the kernel only, so without one no Vulkan driver is loaded.
	static	bool				HasEngine();

			// FFmpeg's decoder that can use Vulkan for this codec, or NULL.
	static	const AVCodec*		FindDecoder(AVCodecID codec,
									const hardware_video_settings& settings);

			// A BGraphicsKit::BGPUDevice with a video engine, or NULL: the
			// one of the program's windows, or a graphics card that does not
			// render in windows now. With test_any_codec always the first.
			// Give it back with PutDevice().
	static	AVBufferRef*		GetDevice(
									const hardware_video_settings& settings);
	static	void				PutDevice(AVBufferRef*& device);

			// The windows of the program cannot show a picture of this
			// device, so it has to go to memory first.
	static	bool				NeedsCopy(const AVBufferRef* device);

			// The device failed: this program does not try it again.
	static	void				SetBroken();
};


#endif	// HARDWARE_VIDEO_H
