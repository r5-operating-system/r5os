/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Pictures on their way from the decoder of the FFmpeg add-on to BVideoView
 * (docs/design/VIDEO-DECODE.md, section 7). What is on the screen must have
 * the colors, the place and the size that the picture has without the graphics
 * card. Lavapipe takes the place of the card. test-media-encoder.sh builds and
 * runs it. With MEDIA_VULKAN=1 Lavapipe also decodes, for which FFmpeg 8 needs
 * its FFV1 encoder and Vulkan.
 */
#include "AVCodecDecoder.h"
#include "Utilities.h"

#include "DecodedPicture.h"
#include "HDRPicture.h"
#include "VideoColors.h"

#include <GraphicsKit.h>
#include <MediaTrack.h>

#include "VulkanShim.h"

#include <math.h>

#include <algorithm>
#include <functional>
#include <vector>

extern "C" {
#if LIBAVUTIL_VERSION_MAJOR >= 60
	#include "csp.h"
#endif
	#include "imgutils.h"
	#include "mastering_display_metadata.h"
	#include "opt.h"
	#include "pixdesc.h"
}

using namespace BGraphicsKit;
using namespace BPrivate::media;


int32 gHostThreads = 4;
std::map<std::string, std::string> gHostSettings;

static std::atomic<int> sFailed(0);
static std::atomic<int> sHeld(0);
	// pictures that are not given back


static void
check(bool good, const std::string& what)
{
	if (!good) {
		printf("FAIL %s\n", what.c_str());
		sFailed++;
	}
}


static bool
wait_until(std::function<bool()> condition)
{
	const bigtime_t end = system_time() + 20000000;
	while (!condition()) {
		if (system_time() > end)
			return false;
		snooze(500);
	}
	return true;
}


AVPixelFormat
colorspace_to_pixfmt(color_space)
{
	return AV_PIX_FMT_BGR0;
}


// #pragma mark - a video


struct Video {
	AVCodecParameters*		parameters = avcodec_parameters_alloc();
	std::vector<AVPacket*>	packets;
	packet_colors			colors = {};
		// what the file says about them

	~Video()
	{
		avcodec_parameters_free(&parameters);
		for (AVPacket* packet : packets)
			av_packet_free(&packet);
	}
};


/*!	Large blocks, so that the middle of one has no colors of its neighbours. */
static void
draw_blocks(AVFrame* frame, int number)
{
	const AVPixFmtDescriptor* info = av_pix_fmt_desc_get((AVPixelFormat)frame->format);
	const int top = (1 << info->comp[0].depth) - 1;
	for (int component = 0; component < info->nb_components; component++) {
		const AVComponentDescriptor& c = info->comp[component];
		const bool chroma = component == 1 || component == 2;
		const int stepX = chroma ? 1 << info->log2_chroma_w : 1;
		const int stepY = chroma ? 1 << info->log2_chroma_h : 1;
		for (int y = 0; y < AV_CEIL_RSHIFT(frame->height, chroma ? info->log2_chroma_h : 0); y++) {
			uint8* row = frame->data[c.plane] + y * frame->linesize[c.plane] + c.offset;
			for (int x = 0; x < AV_CEIL_RSHIFT(frame->width, chroma ? info->log2_chroma_w : 0);
					x++) {
				const int block = x * stepX / 16 + y * stepY / 16 * 7 + number * 3;
				// all of the range, also what is not a color
				const int value = component == 3 ? top
					: top * ((block * (component * 2 + 3)) % 17) / 16;
				if (c.depth > 8)
					*(uint16*)(row + x * c.step) = value << c.shift;
				else
					row[x * c.step] = value;
			}
		}
	}
}


static AVFrame*
make_frame(AVPixelFormat format, int width, int height, int number = 0)
{
	AVFrame* frame = av_frame_alloc();
	frame->format = format;
	frame->width = width;
	frame->height = height;
	av_frame_get_buffer(frame, 0);
	draw_blocks(frame, number);
	return frame;
}


static void
make_video(Video& video, AVCodecID codec, AVPixelFormat pixels, int width, int height, int count,
	AVRational pixelShape = {1, 1}, bool interlaced = false, int first = 0)
{
	const AVCodec* encoder = avcodec_find_encoder(codec);
	AVCodecContext* context = avcodec_alloc_context3(encoder);
	context->width = width;
	context->height = height;
	context->pix_fmt = pixels;
	context->time_base = {1, 25};
	context->framerate = {25, 1};
	context->sample_aspect_ratio = pixelShape;
	context->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;
	// FFV1 decodes with shaders. When a view draws on the same instance of
	// Lavapipe (26.0.8), a picture that needs the one before it is wrong, also
	// with two devices. By itself it is right. So all are key frames here.
	context->gop_size = codec == AV_CODEC_ID_FFV1 ? 1 : 6;
	context->bit_rate = 20000000;
	if (interlaced)
		context->flags |= AV_CODEC_FLAG_INTERLACED_DCT | AV_CODEC_FLAG_INTERLACED_ME;
	if (codec == AV_CODEC_ID_FFV1) {
		// as in test-media-video.cpp
		context->level = 3;
		context->slices = 4;
		av_opt_set(context->priv_data, "coder", "range_def", 0);
	}
	if (avcodec_open2(context, encoder, NULL) != 0) {
		printf("FAIL no encoder for %s\n", avcodec_get_name(codec));
		exit(1);
	}
	if (video.packets.empty())
		avcodec_parameters_from_context(video.parameters, context);

	for (int i = 0; i <= count; i++) {
		AVFrame* frame = NULL;
		if (i < count) {
			frame = make_frame(pixels, width, height, first + i);
			frame->pts = first + i;
			frame->sample_aspect_ratio = pixelShape;
#ifdef AV_FRAME_FLAG_INTERLACED
			if (interlaced)
				frame->flags |= AV_FRAME_FLAG_INTERLACED | AV_FRAME_FLAG_TOP_FIELD_FIRST;
#endif
		}
		avcodec_send_frame(context, frame);
		av_frame_free(&frame);
		AVPacket* packet = av_packet_alloc();
		while (avcodec_receive_packet(context, packet) == 0) {
			av_packet_rescale_ts(packet, context->time_base, av_make_q(1, 1000000));
			video.packets.push_back(av_packet_clone(packet));
			av_packet_unref(packet);
		}
		av_packet_free(&packet);
	}
	avcodec_free_context(&context);
}


class TestDecoder : public AVCodecDecoder {
public:
	TestDecoder(const Video& video)
		:
		packets(video.packets),
		colors(video.colors)
	{
		media_format format = {};
		format.codec = video.parameters->codec_id;
		format.type = B_MEDIA_ENCODED_VIDEO;
		format.u.encoded_video.output.display.line_width = video.parameters->width;
		format.u.encoded_video.output.display.line_count = video.parameters->height;
		format.u.encoded_video.output.field_rate = 25;
		check(Setup(&format, video.parameters->extradata, video.parameters->extradata_size)
			== B_OK, "Setup()");
	}

	const std::vector<AVPacket*>& packets;
	const packet_colors colors;
	size_t			next = 0;
};


status_t
Decoder::GetNextChunk(const void** _chunk, size_t* _size, media_header* header)
{
	TestDecoder* decoder = static_cast<TestDecoder*>(this);
	if (decoder->next >= decoder->packets.size())
		return B_LAST_BUFFER_ERROR;
	const AVPacket* packet = decoder->packets[decoder->next++];
	*header = {};
	header->user_data_type = AVPACKET_USER_DATA_TYPE;
	avpacket_user_data* data = (avpacket_user_data*)header->user_data;
	data->pts = packet->pts;
	data->dts = packet->dts;
	data->flags = packet->flags;
	data->duration = packet->duration;
	*colors_of_packet(header) = decoder->colors;
	header->start_time = packet->pts;
	*_chunk = packet->data;
	*_size = packet->size;
	return B_OK;
}


static void
put_add_on(void*)
{
	sHeld--;
}


/*!	As BMediaTrack of libmedia does it. */
class DecoderTrack : public BMediaTrack {
public:
	DecoderTrack(const Video& video)
		:
		decoder(new TestDecoder(video))
	{
		format = {};
		check(decoder->NegotiateOutputFormat(&format) == B_OK, "no format");
	}

	~DecoderTrack()
	{
		delete decoder;
	}

	virtual status_t Perform(int32 selector, void* data)
	{
		decoder_picture_request* request = (decoder_picture_request*)data;
		status_t status = decoder->Perform(selector, data);
		check(status == request->status, "Perform() and the status are not the same");
		if (status == B_OK) {
			request->picture.put_add_on = &put_add_on;
			sHeld++;
		}
		return status;
	}

	status_t ReadFrame(std::vector<uint32>& pixels, media_header& header)
	{
		const auto& display = format.u.raw_video.display;
		pixels.resize(display.line_width * display.line_count);
		check(display.bytes_per_row == display.line_width * 4, "the row");
		int64 got;
		return decoder->Decode(pixels.data(), &got, &header, NULL);
	}

	TestDecoder*	decoder;
	media_format	format;
};


/*!	Gives one frame of FFmpeg. */
class FrameTrack : public BMediaTrack {
public:
	FrameTrack(const AVFrame* frame, double aspect = 0, AVBufferRef* table = NULL)
		:
		frame(frame),
		aspect(aspect),
		table(table)
	{
	}

	virtual status_t Perform(int32, void* data)
	{
		decoder_picture_request* request = (decoder_picture_request*)data;
		request->status = DecodedPicture::Get(frame, aspect, request->picture, table);
		return request->status;
	}

	const AVFrame*	frame;
	double			aspect;
	AVBufferRef*	table;
};


/*!	A program that knows nothing of pictures, or an old library. */
class OldTrack : public BMediaTrack {
public:
	virtual status_t Perform(int32, void*) { return B_OK; }
};


// #pragma mark - the screen


class TestView : public BVideoView {
public:
	TestView() : BVideoView("video", 0) {}

	virtual void ErrorCallback(status_t status)
	{
		check(errorExpected, std::string("ErrorCallback(): ") + std::to_string(status - B_GENERAL_ERROR_BASE));
		errors++;
	}

	bool				errorExpected = false;
	std::atomic<int>	errors{0};
};


class Screen {
public:
	Screen(int width, int height)
		:
		view(new TestView),
		window(new BWindow(BRect(0, 0, width - 1, height - 1), "video", B_TITLED_WINDOW, 0))
	{
		window->AddChild(view);
		window->ResizeTo(width - 1, height - 1);
		window->Show();
		check(wait_until([&] { return shim_get_picture(view).presents > 0; }), "the first frame");
	}

	~Screen()
	{
		window->Lock();
		view->RemoveSelf();
		window->Unlock();
		delete view;
		window->PostMessage(B_QUIT_REQUESTED);
	}

	Screen(const Screen&) = delete;
	Screen& operator=(const Screen&) = delete;

	/*!	What is on the screen after everything that was asked for. */
	shim_picture Look()
	{
		// A frame that was on its way may be of before, the second one is not.
		for (int i = 0; i < 2; i++) {
			const int presents = shim_get_picture(view).presents;
			view->RequestFrame();
			check(wait_until([&] { return shim_get_picture(view).presents > presents; }),
				"a frame does not come");
		}
		return shim_get_picture(view);
	}

	TestView*	view;
	BWindow*	window;
};


static int
difference(uint32 a, uint32 b)
{
	int most = 0;
	for (int shift = 0; shift < 24; shift += 8)
		most = std::max(most, abs((int)(a >> shift & 255) - (int)(b >> shift & 255)));
	return most;
}


/*!	The largest difference in the middle of the blocks. */
static int
compare_blocks(const shim_picture& shown, const std::vector<uint32>& expected)
{
	if (shown.pixels.size() != expected.size())
		return 999;
	int most = 0;
	for (uint32 y = 8; y < shown.height; y += 16) {
		for (uint32 x = 8; x < shown.width; x += 16) {
			const size_t at = y * shown.width + x;
			most = std::max(most, difference(shown.pixels[at], expected[at]));
		}
	}
	return most;
}


// #pragma mark - tests


/*!	The numbers of BT.709, against the formula in the standard. */
static void
test_formula()
{
	Screen screen(128, 96);
	AVFrame* frame = make_frame(AV_PIX_FMT_YUV444P, 128, 96);
	frame->colorspace = AVCOL_SPC_BT709;
	for (bool full : {false, true}) {
		frame->color_range = full ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
		FrameTrack track(frame);
		BVideoPicture picture;
		picture.ReadFrom(&track);
		screen.view->SetPicture(picture);
		std::vector<uint32> expected;
		for (int y = 0; y < 96; y++) {
			for (int x = 0; x < 128; x++) {
				double number[3];
				for (int i = 0; i < 3; i++)
					number[i] = frame->data[i][y * frame->linesize[i] + x];
				const double luma = full ? number[0] : (number[0] - 16) * 255 / 219;
				const double u = (number[1] - 128) * (full ? 1 : 255.0 / 224);
				const double v = (number[2] - 128) * (full ? 1 : 255.0 / 224);
				const double kr = 0.2126, kb = 0.0722, kg = 1 - kr - kb;
				const double red = luma + 2 * (1 - kr) * v;
				const double blue = luma + 2 * (1 - kb) * u;
				const double green = luma - 2 * kr * (1 - kr) / kg * v
					- 2 * kb * (1 - kb) / kg * u;
				uint32 pixel = 0;
				for (double color : {red, green, blue})
					pixel = pixel << 8 | (uint32)lround(std::min(255.0, std::max(0.0, color)));
				expected.push_back(pixel);
			}
		}
		const int most = compare_blocks(screen.Look(), expected);
		check(most <= 1, "the formula: " + std::to_string(most) + " off");
	}
	av_frame_free(&frame);
}


/*!	The same colors as from libswscale, which the program gets without the
	graphics card, for each format, matrix and range. Its fast way for 8 bits is
	up to 3 off the formula.
*/
static void
test_colors()
{
	const int width = 128, height = 96;
	Screen screen(width, height);
	const AVPixelFormat formats[] = {AV_PIX_FMT_YUV420P, AV_PIX_FMT_YUV422P, AV_PIX_FMT_YUV444P,
		AV_PIX_FMT_YUV411P, AV_PIX_FMT_YUV440P, AV_PIX_FMT_YUVJ420P, AV_PIX_FMT_YUVA420P,
		AV_PIX_FMT_NV12, AV_PIX_FMT_NV21, AV_PIX_FMT_NV16, AV_PIX_FMT_YUV420P10LE,
		AV_PIX_FMT_YUV422P10LE, AV_PIX_FMT_YUV444P12LE, AV_PIX_FMT_YUV420P16LE,
		AV_PIX_FMT_P010LE, AV_PIX_FMT_P016LE, AV_PIX_FMT_GRAY8, AV_PIX_FMT_GRAY10LE,
		AV_PIX_FMT_BGR0};
	int count = 0;
	int worst = 0;
	for (AVPixelFormat format : formats) {
		AVFrame* frame = make_frame(format, width, height);
		check(format == AV_PIX_FMT_BGR0 || DecodedPicture::IsSupported(frame),
			av_get_pix_fmt_name(format));
		for (AVColorSpace matrix : {AVCOL_SPC_UNSPECIFIED, AVCOL_SPC_BT709, AVCOL_SPC_SMPTE170M,
				AVCOL_SPC_BT2020_NCL, AVCOL_SPC_SMPTE240M, AVCOL_SPC_FCC}) {
			for (AVColorRange range : {AVCOL_RANGE_UNSPECIFIED, AVCOL_RANGE_MPEG,
					AVCOL_RANGE_JPEG}) {
				frame->colorspace = matrix;
				frame->color_range = range;
				std::vector<uint32> expected(width * height);
				SwsContext* context = sws_getContext(width, height, format, width, height,
					AV_PIX_FMT_BGR0, SWS_POINT | SWS_ACCURATE_RND, NULL, NULL, NULL);
				set_video_colors(context, video_color_matrix(matrix, width, height),
					video_color_range(range, format));
				uint8* target[4] = {(uint8*)expected.data()};
				int bytesPerRow[4] = {width * 4};
				sws_scale(context, frame->data, frame->linesize, 0, height, target, bytesPerRow);
				sws_freeContext(context);

				FrameTrack track(frame);
				BVideoPicture picture;
				check(picture.ReadFrom(&track) == B_OK, "ReadFrom()");
				screen.view->SetPicture(picture);
				const int most = compare_blocks(screen.Look(), expected);
				// It shows this one as if it has the full range.
				const bool wrongRange = format == AV_PIX_FMT_GRAY8 && range == AVCOL_RANGE_MPEG;
				if (!wrongRange)
					worst = std::max(worst, most);
				check(most <= (wrongRange ? 18 : 3), std::string(av_get_pix_fmt_name(format)) + ", matrix "
					+ std::to_string(matrix) + ", range " + std::to_string(range) + ": "
					+ std::to_string(most) + " off");
				count++;
			}
		}
		av_frame_free(&frame);
	}
	printf("colors: %d kinds, at most %d of 255 off\n", count, worst);

	for (AVPixelFormat format : {AV_PIX_FMT_YUV420P10BE, AV_PIX_FMT_PAL8, AV_PIX_FMT_GBRP,
			AV_PIX_FMT_YUYV422, AV_PIX_FMT_YA8, AV_PIX_FMT_MONOWHITE, AV_PIX_FMT_XYZ12LE}) {
		AVFrame* frame = av_frame_alloc();
		frame->format = format;
		check(!DecodedPicture::IsSupported(frame), std::string(av_get_pix_fmt_name(format))
			+ " is not one for the kit");
		av_frame_free(&frame);
	}
}


/*!	HDR films: the kit shows what the processor makes, for each format, and
	films with other colors one after the other. With FFmpeg 8 the brightness
	is also checked against the curves that FFmpeg has.
*/
static void
test_hdr()
{
	const int width = 128, height = 96;
	Screen screen(width, height);
	int count = 0;
	int worst = 0;
	HDRPicture hdr;
	for (AVPixelFormat format : {AV_PIX_FMT_P010LE, AV_PIX_FMT_YUV420P10LE, AV_PIX_FMT_YUV422P10LE,
			AV_PIX_FMT_YUV444P12LE, AV_PIX_FMT_YUV444P16LE, AV_PIX_FMT_NV12, AV_PIX_FMT_NV21,
			AV_PIX_FMT_YUV420P, AV_PIX_FMT_GRAY10LE, AV_PIX_FMT_GBRP10LE,
			AV_PIX_FMT_YUV420P10BE}) {
		AVFrame* frame = make_frame(format, width, height);
		const AVPixFmtDescriptor* info = av_pix_fmt_desc_get(format);
		for (AVColorTransferCharacteristic curve : {AVCOL_TRC_SMPTE2084, AVCOL_TRC_ARIB_STD_B67}) {
			for (AVColorRange range : {AVCOL_RANGE_MPEG, AVCOL_RANGE_JPEG}) {
				frame->color_trc = curve;
				frame->color_primaries = AVCOL_PRI_BT2020;
				frame->colorspace = (info->flags & AV_PIX_FMT_FLAG_RGB) != 0 ? AVCOL_SPC_RGB
					: AVCOL_SPC_BT2020_NCL;
				frame->color_range = range;
				check(hdr.SetTo(frame), "an HDR film is not one");
				std::vector<uint32> expected(width * height);
				check(hdr.Convert(frame, (uint8*)expected.data(), width * 4) == B_OK, "Convert()");
				if (!DecodedPicture::IsSupported(frame))
					continue;
				FrameTrack track(frame, 0, hdr.Table(format));
				BVideoPicture picture;
				check(picture.ReadFrom(&track) == B_OK, "ReadFrom()");
				screen.view->SetPicture(picture);
				const int most = compare_blocks(screen.Look(), expected);
				worst = std::max(worst, most);
				check(most <= 1, std::string("HDR, ") + info->name + ", curve " + std::to_string(curve)
					+ ", range " + std::to_string(range) + ": " + std::to_string(most) + " off");
				count++;
			}
		}
		// An ordinary film between them is as before.
		frame->color_trc = AVCOL_TRC_BT709;
		check(!hdr.SetTo(frame), "an ordinary film is HDR");
		av_frame_free(&frame);
	}
	printf("HDR: %d kinds, at most %d of 255 between the processor and the kit\n", count, worst);

	AVFrame* frame = av_frame_alloc();
	frame->format = AV_PIX_FMT_YUV420P10LE;
	frame->width = 1024;
	frame->height = 2;
	av_frame_get_buffer(frame, 0);
	for (int y = 0; y < 2; y++) {
		for (int x = 0; x < 1024; x++)
			((uint16*)(frame->data[0] + y * frame->linesize[0]))[x] = x;
	}
	for (int x = 0; x < 512; x++)
		((uint16*)frame->data[1])[x] = ((uint16*)frame->data[2])[x] = 512;

	// The file says it, and the film itself does not.
	hdr.Unset();
	check(!hdr.SetTo(frame), "a film that says nothing is HDR");
	packet_colors colors = {};
	colors.transfer = AVCOL_TRC_SMPTE2084 + 1;
	colors.screen_peak = 203;
	hdr.SetFileColors(colors);
	check(hdr.SetTo(frame), "the file says that it is HDR");
	std::vector<uint32> pixels(2048);
	hdr.Convert(frame, (uint8*)pixels.data(), 4096);
	const uint32 dark = pixels[64 + 438] & 255;
#if LIBAVUTIL_VERSION_MAJOR >= 60
	int most = 0;
	for (int x = 64; x <= 940; x++) {
		double light[3];
		for (double& c : light)
			c = (x - 64) / 876.0;
		av_csp_itu_eotf(AVCOL_TRC_SMPTE2084)(203, 0, light);
		light[0] = light[1] = light[2] = std::min(light[0], 203.0);
		av_csp_itu_eotf_inv(AVCOL_TRC_BT709)(203, 0, light);
		most = std::max(most, abs((int)(pixels[x] & 255) - (int)lrint(light[0] * 255)));
	}
	printf("HDR: at most %d of 255 off the curves of FFmpeg\n", most);
	check(most <= 4, "the curves of FFmpeg");
#endif

	// The film knows it better than the file, and the next picture need not
	// say it again.
	AVMasteringDisplayMetadata* display = av_mastering_display_metadata_create_side_data(frame);
	display->has_luminance = 1;
	display->max_luminance = {40000000, 10000};
	hdr.SetTo(frame);
	hdr.Convert(frame, (uint8*)pixels.data(), 4096);
	const uint32 bright = pixels[64 + 438] & 255;
	check(bright < dark, "the brightness of the film does nothing");
	av_frame_remove_side_data(frame, AV_FRAME_DATA_MASTERING_DISPLAY_METADATA);
	const uint8* table = hdr.Table(AV_PIX_FMT_YUV420P10LE)->data;
	hdr.SetTo(frame);
	check(hdr.Table(AV_PIX_FMT_YUV420P10LE)->data == table, "another table for the same film");
	av_frame_free(&frame);
}


static void test_video(const char* name, const Video& video, bool hardware);


/*!	From the packets to the screen, with the colors only in the file. */
static void
test_hdr_video(bool hardware)
{
	Video video;
	make_video(video, AV_CODEC_ID_FFV1, AV_PIX_FMT_YUV420P10, 320, 192, 14);
	DecoderTrack ordinary(video);
	std::vector<uint32> before, after;
	media_header header;
	ordinary.ReadFrame(before, header);

	video.colors.primaries = AVCOL_PRI_BT2020 + 1;
	video.colors.transfer = AVCOL_TRC_SMPTE2084 + 1;
	video.colors.matrix = AVCOL_SPC_BT2020_NCL + 1;
	DecoderTrack film(video);
	film.ReadFrame(after, header);
	check(before != after, "the colors of the file do nothing");
	test_video(hardware ? "HDR on the card" : "HDR", video, hardware);
}


/*!	An ordinary film must have the numbers that libswscale makes of it, every
	one, also when the file says what its colors are.
*/
static void
test_ordinary_video(AVPixelFormat format)
{
	const int width = 320, height = 192;
	Video video;
	make_video(video, AV_CODEC_ID_FFV1, format, width, height, 1);
	AVFrame* frame = make_frame(format, width, height);
	SwsContext* context = sws_getContext(width, height, format, width, height, AV_PIX_FMT_BGR0,
		SWS_FAST_BILINEAR, NULL, NULL, NULL);
	set_video_colors(context, AVCOL_SPC_SMPTE170M, AVCOL_RANGE_MPEG);
	std::vector<uint32> expected(width * height);
	uint8* target[4] = {(uint8*)expected.data()};
	int bytesPerRow[4] = {width * 4};
	sws_scale(context, frame->data, frame->linesize, 0, height, target, bytesPerRow);
	sws_freeContext(context);

	for (int transfer : {0, AVCOL_TRC_BT709 + 1, AVCOL_TRC_BT2020_10 + 1}) {
		video.colors.transfer = transfer;
		DecoderTrack track(video);
		std::vector<uint32> pixels;
		media_header header;
		check(track.ReadFrame(pixels, header) == B_OK && pixels == expected,
			"an ordinary film has other numbers");
		FrameTrack kit(frame);
		decoder_picture_request request = {};
		kit.Perform(0, &request);
		check(request.picture.table == NULL, "an ordinary film has a table");
		request.picture.release(request.picture.cookie);
	}
	av_frame_free(&frame);
}


static void
test_hdr_processor()
{
	test_ordinary_video(AV_PIX_FMT_YUV420P);
	test_ordinary_video(AV_PIX_FMT_YUV420P10);
	test_hdr_video(false);
}


/*!	All pictures of a video, next to the ones of ReadFrames(). */
static void
test_video(const char* name, const Video& video, bool hardware)
{
	gHostSettings.clear();
	std::vector<std::vector<uint32>> expected;
	std::vector<bigtime_t> times;
	int width, height;
	{
		DecoderTrack track(video);
		width = track.format.u.raw_video.display.line_width;
		height = track.format.u.raw_video.display.line_count;
		std::vector<uint32> pixels;
		media_header header = {};
		while (track.ReadFrame(pixels, header) == B_OK) {
			expected.push_back(pixels);
			times.push_back(header.start_time);
		}
	}

	if (hardware) {
		gHostSettings["hardware"] = "true";
		gHostSettings["test_any_codec"] = "true";
	}
	Screen screen(width, height);
	screen.view->SetVideoFrame(BRect(0, 0, width - 1, height - 1));
	// 0: only ReadFrames(), 1: only pictures, 2: both
	for (int mode = 0; mode < 3; mode++) {
		DecoderTrack* track = new DecoderTrack(video);
		size_t count = 0;
		int onGPU = 0;
		int worst = 0;
		BVideoPicture picture;
		while (true) {
			media_header header = {};
			std::vector<uint32> pixels;
			status_t status;
			if (mode == 0 || (mode == 2 && count % 3 == 1)) {
				status = track->ReadFrame(pixels, header);
				if (status == B_OK && count < expected.size())
					check(pixels == expected[count], std::string(name) + ": ReadFrames(), mode "
						+ std::to_string(mode) + ", picture " + std::to_string(count));
			} else {
				status = picture.ReadFrom(track, &header);
				if (status == B_OK && count < expected.size()) {
					onGPU += picture.IsOnGPU();
					screen.view->SetPicture(picture);
					const int most = compare_blocks(screen.Look(), expected[count]);
					worst = std::max(worst, most);
				}
			}
			if (status != B_OK) {
				check(status == B_LAST_BUFFER_ERROR, "the end is another error");
				break;
			}
			check(count < times.size() && header.start_time == times[count],
				std::string(name) + ": the time");
			count++;
		}
		check(picture.InitCheck() == B_NO_INIT, "a picture after the end");
		check(count == expected.size(), std::string(name) + ": " + std::to_string(count) + " of "
			+ std::to_string(expected.size()) + " pictures");
		check(worst <= 6, std::string(name) + ": " + std::to_string(worst) + " off");
		// The first one was decoded for the format and is in memory.
		if (hardware && mode == 1)
			check(onGPU == (int)count - 1, "only " + std::to_string(onGPU) + " on the GPU");
		else if (!hardware)
			check(onGPU == 0, "on the GPU");

		// The view still has the last one when the decoder goes.
		const shim_picture before = screen.Look();
		delete track;
		check(screen.Look().pixels == before.pixels, "the picture after the decoder");
		printf("%s, mode %d: %zu pictures, %d on the GPU, at most %d off\n", name, mode, count,
			onGPU, worst);
	}
	gHostSettings.clear();
}


static void
expect_place(Screen& screen, const char* what, int left, int top, int width, int height)
{
	const shim_picture shown = screen.Look();
	int wrong = 0;
	for (int y = 0; y < (int)shown.height; y++) {
		for (int x = 0; x < (int)shown.width; x++) {
			const bool in = x >= left && x < left + width && y >= top && y < top + height;
			wrong += ((shown.pixels[y * shown.width + x] & 0xffffff) != 0) != in;
		}
	}
	check(wrong == 0, std::string(what) + ": " + std::to_string(wrong) + " pixels wrong");
}


/*!	Where the picture goes, what is cut off, and a size that changes. */
static void
test_place()
{
	Screen screen(200, 100);
	screen.view->SetPicture(BVideoPicture());
	expect_place(screen, "no picture", 0, 0, 0, 0);

	AVFrame* frame = make_frame(AV_PIX_FMT_GRAY8, 64, 64);
	for (int y = 0; y < 64; y++)
		memset(frame->data[0] + y * frame->linesize[0], 200, 64);
	BVideoPicture picture;
	FrameTrack track(frame);
	picture.ReadFrom(&track);
	check(picture.Width() == 64 && picture.Height() == 64 && picture.Aspect() == 1, "the size");
	screen.view->SetPicture(picture);
	expect_place(screen, "a square one in the middle", 50, 0, 100, 100);
	screen.view->SetVideoFrame(BRect(10, 20, 89, 59));
	expect_place(screen, "in its frame", 10, 20, 80, 40);
	screen.view->SetVideoFrame(BRect(-20, -20, 219, 119));
	expect_place(screen, "larger than the view", 0, 0, 200, 100);
	screen.view->SetVideoFrame(BRect(10, 20, 89, 59));

	track.aspect = 2;
	picture.ReadFrom(&track);
	screen.view->SetPicture(picture);
	expect_place(screen, "a narrower one than the first", 30, 20, 40, 40);
	track.aspect = 0.5;
	picture.ReadFrom(&track);
	screen.view->SetPicture(picture);
	expect_place(screen, "a wider one than the first", 10, 30, 80, 20);
	track.aspect = 1.005;
	picture.ReadFrom(&track);
	screen.view->SetPicture(picture);
	expect_place(screen, "a rounding", 10, 20, 80, 40);

	screen.view->SetVideoFrame(BRect());
	frame->sample_aspect_ratio = {1, 2};
	track.aspect = 0;
	picture.ReadFrom(&track);
	check(picture.Aspect() == 0.5, "Aspect()");
	screen.view->SetPicture(picture);
	expect_place(screen, "pixels that are not square", 75, 0, 50, 100);
	av_frame_free(&frame);

	// Black at the edge, which the video cuts off.
	frame = make_frame(AV_PIX_FMT_YUV420P, 96, 80);
	for (int plane = 0; plane < 3; plane++) {
		const int half = plane > 0 ? 2 : 1;
		for (int y = 0; y < 80 / half; y++) {
			for (int x = 0; x < 96 / half; x++) {
				const bool seen = x >= 16 / half && y >= 8 / half;
				frame->data[plane][y * frame->linesize[plane] + x] = plane > 0
					? (seen ? 90 : 240) : (seen ? 180 : 16);
			}
		}
	}
	frame->crop_left = 16;
	frame->crop_top = 8;
	FrameTrack cropped(frame);
	picture.ReadFrom(&cropped);
	check(picture.Width() == 80 && picture.Height() == 72, "the size without the edge");
	screen.view->SetPicture(picture);
	screen.view->SetVideoFrame(BRect(0, 0, 199, 99));
	shim_picture shown = screen.Look();
	int wrong = 0;
	for (uint32 pixel : shown.pixels)
		wrong += pixel != shown.pixels[0];
	check(wrong == 0, "the edge is to be seen in " + std::to_string(wrong) + " pixels");
	av_frame_free(&frame);

	screen.window->Lock();
	screen.window->ResizeTo(299, 149);
	screen.window->Unlock();
	screen.view->SetVideoFrame(BRect(100, 50, 199, 99));
	check(wait_until([&] { return shim_get_picture(screen.view).width == 300; }), "a new size");
	expect_place(screen, "a new size", 100, 50, 100, 50);
	printf("place: done\n");
}


/*!	Smaller is the mean, larger has the pixels of the video when it is not
	smooth.
*/
static void
test_scale()
{
	AVFrame* frame = make_frame(AV_PIX_FMT_GRAY8, 256, 256);
	for (int y = 0; y < 256; y++) {
		for (int x = 0; x < 256; x++)
			frame->data[0][y * frame->linesize[0] + x] = (x + y) % 2 * 200;
	}
	FrameTrack track(frame);
	BVideoPicture picture;
	picture.ReadFrom(&track);
	for (int size : {128, 64, 32, 20}) {
		Screen screen(size, size);
		screen.view->SetPicture(picture);
		int most = 0;
		for (uint32 pixel : screen.Look().pixels)
			most = std::max(most, difference(pixel, 0x646464));
		check(most <= 16, "smaller, " + std::to_string(size) + ": " + std::to_string(most)
			+ " off the mean");
	}
	av_frame_free(&frame);

	frame = make_frame(AV_PIX_FMT_GRAY8, 4, 4);
	for (int y = 0; y < 4; y++) {
		for (int x = 0; x < 4; x++)
			frame->data[0][y * frame->linesize[0] + x] = (x + y) % 2 * 200;
	}
	FrameTrack small(frame);
	picture.ReadFrom(&small);
	Screen screen(64, 64);
	screen.view->SetPicture(picture);
	check(screen.view->IsSmooth(), "smooth at the start");
	for (bool smooth : {true, false}) {
		screen.view->SetSmooth(smooth);
		const shim_picture shown = screen.Look();
		int between = 0;
		int wrong = 0;
		for (uint32 y = 0; y < 64; y++) {
			for (uint32 x = 0; x < 64; x++) {
				const uint32 pixel = shown.pixels[y * 64 + x] & 0xffffff;
				between += pixel != 0 && pixel != 0xc8c8c8;
				wrong += pixel != ((x / 16 + y / 16) % 2 ? 0xc8c8c8u : 0u);
			}
		}
		check(smooth ? between > 1000 : wrong == 0, smooth ? "not smooth" : "smooth");
	}
	av_frame_free(&frame);
	printf("scale: done\n");
}


static void
test_overlay()
{
	Screen screen(100, 60);
	BBitmap bitmap(BRect(0, 0, 19, 9), B_RGBA32);
	uint32* bits = (uint32*)bitmap.Bits();
	for (int i = 0; i < 200; i++)
		bits[i] = i % 20 < 10 ? 0x80ff0000 : 0xff00ff00;
	for (bool video : {false, true}) {
		BVideoPicture picture;
		AVFrame* frame = make_frame(AV_PIX_FMT_GRAY8, 100, 60);
		for (int y = 0; y < 60; y++)
			memset(frame->data[0] + y * frame->linesize[0], 100, 100);
		FrameTrack track(frame);
		if (video)
			picture.ReadFrom(&track);
		av_frame_free(&frame);
		screen.view->SetPicture(picture);
		check(screen.view->SetOverlay(&bitmap, BPoint(30, 40)) == B_OK, "SetOverlay()");
		shim_picture shown = screen.Look();
		const uint32 behind = video ? 0x646464 : 0;
		int wrong = 0;
		for (int y = 0; y < 60; y++) {
			for (int x = 0; x < 100; x++) {
				uint32 expected = behind;
				if (x >= 30 && x < 40 && y >= 40 && y < 50)
					expected = video ? 0xb23232 : 0x800000;
				else if (x >= 40 && x < 50 && y >= 40 && y < 50)
					expected = 0x00ff00;
				wrong += difference(shown.pixels[y * 100 + x], expected) > 1;
			}
		}
		check(wrong == 0, "the overlay, " + std::to_string(wrong) + " pixels wrong");
		check(screen.view->SetOverlay(NULL) == B_OK, "no overlay");
		shown = screen.Look();
		wrong = 0;
		for (uint32 pixel : shown.pixels)
			wrong += (pixel & 0xffffff) != behind;
		check(wrong == 0, "the overlay is still there");
	}
	BBitmap other(BRect(0, 0, 1, 1), B_NO_COLOR_SPACE);
	check(screen.view->SetOverlay(&other) == B_BAD_VALUE, "a bitmap of another kind");
	printf("overlay: done\n");
}


static void
test_errors()
{
	BVideoPicture picture;
	OldTrack old;
	check(picture.ReadFrom(&old) == B_NOT_SUPPORTED, "a track without pictures");
	check(picture.ReadFrom(NULL) == B_BAD_VALUE, "no track");
	check(picture.InitCheck() == B_NO_INIT && picture.Width() == 0 && picture.Aspect() == 0
		&& !picture.IsOnGPU(), "an empty picture");
	picture = picture;

	const int held = sHeld;
	Video video;
	make_video(video, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 64, 48, 4);
	{
		DecoderTrack track(video);
		check(picture.ReadFrom(&track) == B_OK, "ReadFrom()");
		BVideoPicture copy(picture);
		BVideoPicture other;
		other = copy;
		picture.Unset();
		copy = copy;
		check(sHeld == held + 1 && other.Width() == 64, "a copy");
		other = picture;
		check(sHeld == held + 1, "the copy that is left");
	}
	check(sHeld == held, "the picture is given back");
	printf("errors: done\n");
}


/*!	A film that is closed: the view gives back all its pictures, also when
	nobody asks for another frame and when nobody sees the view.
*/
static void
test_closed()
{
	const int held = sHeld;
	Video video;
	make_video(video, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 64, 48, 6);
	for (bool hidden : {false, true}) {
		Screen screen(64, 48);
		DecoderTrack track(video);
		for (int i = 0; i < 4; i++) {
			BVideoPicture picture;
			check(picture.ReadFrom(&track) == B_OK, "ReadFrom()");
			screen.view->SetPicture(picture);
			picture.Unset();
			screen.Look();
		}
		check(sHeld > held, "the view has no picture");
		if (hidden) {
			screen.window->Lock();
			screen.window->Hide();
			screen.window->Unlock();
			snooze(300000);
		}
		screen.view->SetPicture(BVideoPicture());
		check(wait_until([&] { return sHeld == held; }), std::string(hidden ? "hidden" : "seen")
			+ ": " + std::to_string(sHeld - held) + " pictures stay in the view");
	}
	printf("closed: done\n");
}


#if LIBAVUTIL_VERSION_MAJOR >= 60
/*!	The device goes while the video plays. The view is black until there is a
	picture of the new device; the decoder goes on with the processor.
*/
static void
test_lost(const Video& video, int after)
{
	gHostSettings["hardware"] = "true";
	gHostSettings["test_any_codec"] = "true";
	// The kit gives up software that is lost. A card gets a new device.
	gShim.pretendGPU = true;
	Screen screen(128, 96);
	DecoderTrack* track = new DecoderTrack(video);
	BVideoPicture picture;
	for (int i = 0; i < 4; i++)
		picture.ReadFrom(track);
	check(picture.IsOnGPU(), "not on the GPU");
	screen.view->SetPicture(picture);
	screen.Look();
	gShim.loseAfter = after;
	int count = 4;
	while (picture.ReadFrom(track) == B_OK) {
		screen.view->SetPicture(picture);
		snooze(20000);
		count++;
	}
	gShim.loseAfter = -1;
	delete track;

	// The next video: this program does not try the card again.
	track = new DecoderTrack(video);
	for (int i = 0; i < 3; i++)
		picture.ReadFrom(track);
	screen.view->SetPicture(picture);
	const shim_picture shown = screen.Look();
	int light = 0;
	for (uint32 pixel : shown.pixels)
		light += (pixel & 0xffffff) != 0;
	const std::string name = "lost after " + std::to_string(after);
	check(light > 1000, name + ": black after a new device");
	check(!picture.IsOnGPU(), name + ": the card is tried again");
	delete track;
	printf("%s submits: %d of %zu pictures\n", name.c_str(), count, video.packets.size());
	gHostSettings.clear();
}
#endif


#if LIBAVUTIL_VERSION_MAJOR >= 60
/*!	The decoder has a card that may not render in windows. The view is on
	software, and gets the pictures in memory. */
static void
test_other_device()
{
	gHostSettings["hardware"] = "true";
	gHostSettings["test_any_codec"] = "true";
	gShim.pretendGPU = true;
	gShim.gpuCannotPresent = true;
	Video video;
	make_video(video, AV_CODEC_ID_FFV1, AV_PIX_FMT_YUV420P, 320, 192, 6);
	DecoderTrack* track = new DecoderTrack(video);
	BVideoPicture picture;
	for (int i = 0; i < 3; i++)
		picture.ReadFrom(track);
	check(picture.IsOnGPU(), "not on the GPU before there is a view");
	{
		Screen screen(128, 96);
		screen.view->SetPicture(BVideoPicture());
		screen.Look();
		check(picture.ReadFrom(track) == B_OK && !picture.IsOnGPU(),
			"a picture that the view cannot show");
		screen.view->SetPicture(picture);
		int light = 0;
		for (uint32 pixel : screen.Look().pixels)
			light += (pixel & 0xffffff) != 0;
		check(light > 1000, "black with another device");
	}
	picture.Unset();
	delete track;
	gHostSettings.clear();
}
#endif


/*!	A picture from a bitmap, as MediaPlayer needs for cover art. */
static void
test_bitmap()
{
	Screen screen(40, 30);
	screen.view->SetVideoFrame(BRect(0, 0, 39, 29));
	for (color_space space : {B_RGB32, B_RGBA32, B_GRAY8}) {
		BVideoPicture picture;
		{
			BBitmap bitmap(BRect(0, 0, 39, 29), space);
			uint32* bits = (uint32*)bitmap.Bits();
			if (space == B_GRAY8)
				memset(bits, 0x55, 40 * 30);
			else {
				for (int i = 0; i < 40 * 30; i++)
					bits[i] = i % 40 < 20 ? 0x00ff8010 : 0x802040ff;
			}
			check(picture.SetTo(&bitmap) == B_OK, "SetTo()");
		}
		check(picture.Width() == 40 && picture.Height() == 30 && !picture.IsOnGPU(),
			"the size of a bitmap");
		screen.view->SetPicture(picture);
		const shim_picture shown = screen.Look();
		int wrong = 0;
		for (int i = 0; i < 40 * 30; i++) {
			const uint32 expected = space == B_GRAY8 ? 0x555555
				: i % 40 < 20 ? 0xff8010 : 0x2040ff;
			wrong += (shown.pixels[i] & 0xffffff) != expected;
		}
		check(wrong == 0, "a bitmap, " + std::to_string(wrong) + " pixels wrong");
	}
	BVideoPicture picture;
	check(picture.SetTo(NULL) == B_BAD_VALUE && picture.InitCheck() == B_NO_INIT, "no bitmap");
	BBitmap other(BRect(0, 0, 1, 1), B_NO_COLOR_SPACE);
	check(picture.SetTo(&other) == B_BAD_VALUE && picture.InitCheck() == B_NO_INIT,
		"a bitmap of another kind");
	printf("bitmap: done\n");
}


static void
test_kit()
{
	test_bitmap();
	test_errors();
	test_closed();
	test_place();
	test_scale();
	test_overlay();
}


static void
test_processor()
{
	Video video;
	make_video(video, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 128, 96, 14);
	test_video("MPEG-2", video, false);
	Video interlaced;
	make_video(interlaced, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 128, 96, 14, {1, 1}, true);
	test_video("MPEG-2 interlaced", interlaced, false);
	Video jpeg;
	make_video(jpeg, AV_CODEC_ID_MJPEG, AV_PIX_FMT_YUVJ422P, 128, 96, 6);
	test_video("MJPEG", jpeg, false);
}


#if LIBAVUTIL_VERSION_MAJOR >= 60
static void
test_gpu()
{
	Video rgb;
	make_video(rgb, AV_CODEC_ID_FFV1, AV_PIX_FMT_BGR0, 128, 96, 6);
	test_video("FFV1 with RGB", rgb, false);
	for (AVPixelFormat format : {AV_PIX_FMT_YUV420P, AV_PIX_FMT_YUV420P10LE,
			AV_PIX_FMT_YUV444P}) {
		Video video;
		make_video(video, AV_CODEC_ID_FFV1, format, 320, 192, 14);
		test_video((std::string("FFV1, ") + av_get_pix_fmt_name(format)).c_str(), video, true);
	}
}


static void
test_hdr_gpu()
{
	test_hdr_video(true);
}


// Each in a program of its own: after some losses the kit only takes software.
template<int After>
static void
test_lost()
{
	Video video;
	make_video(video, AV_CODEC_ID_FFV1, AV_PIX_FMT_YUV420P, 320, 192, 14);
	test_lost(video, After);
}
#endif


struct Test {
	const char*	name;
	void		(*function)();
};

static const Test kTests[] = {
	{"kit", &test_kit},
	{"formula", &test_formula},
	{"colors", &test_colors},
	{"processor", &test_processor},
	{"hdr", &test_hdr},
	{"hdr-video", &test_hdr_processor},
#if LIBAVUTIL_VERSION_MAJOR >= 60
	{"gpu", &test_gpu},
	{"hdr-gpu", &test_hdr_gpu},
	{"other-device", &test_other_device},
	{"lost-0", &test_lost<0>},
	{"lost-1", &test_lost<1>},
	{"lost-2", &test_lost<2>},
	{"lost-5", &test_lost<5>},
#endif
};


int
main(int argc, char** argv)
{
	av_log_set_level(getenv("FFMPEG_LOG") != NULL ? AV_LOG_WARNING : AV_LOG_QUIET);
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc != 2)
		return 1;
	if (strcmp(argv[1], "--list") == 0) {
		// Lavapipe only decodes when it is asked to.
		const int count = getenv("MEDIA_VULKAN") != NULL ? B_COUNT_OF(kTests) : 6;
		for (int i = 0; i < count; i++)
			printf("%s\n", kTests[i].name);
		return 0;
	}
	for (const Test& test : kTests) {
		if (strcmp(argv[1], test.name) == 0)
			test.function();
	}

	check(sHeld == 0, std::to_string(sHeld) + " pictures are not given back");
	check(gShimErrors == 0, "a wrong use of Vulkan");
	printf("%s: %s\n", argv[1], sFailed == 0 ? "ok" : "FAILED");
	return sFailed != 0;
}
