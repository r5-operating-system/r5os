/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * The video decoder of the FFmpeg add-on when the graphics card is on
 * (docs/design/VIDEO-DECODE.md, section 7). The program must get the same
 * pictures with the same times as from the processor alone, also when the card
 * fails halfway. The processor stands in for the card, so this needs none.
 *
 * test-media-encoder.sh builds and runs it. With files as arguments it takes
 * those in place of the videos it makes itself; for a damaged file, one with
 * "-bits", "-cut", "-lost" or "-nokey" in its name, the pictures may differ with
 * more than one thread.
 * MEDIA_THREADS sets the threads of the processor, 8 by itself.
 * With MEDIA_VULKAN=1 it also lets the Vulkan driver of the computer decode.
 * With --check and a folder it tests the check of a graphics card
 * (VideoCheck.h) in that folder, on the Vulkan driver of the computer.
 */
#include "AVCodecDecoder.h"
#include "Utilities.h"

#include <sys/ioctl.h>

// The kernel's answer about the rings of a card.
extern "C" int test_ioctl(int fd, unsigned long what, ...);
#define ioctl test_ioctl
// for what is static in it
#include "HardwareVideo.cpp"
#undef ioctl
#include "VideoCheck.cpp"

#include <math.h>
#include <sys/file.h>
#include <sys/stat.h>

#include <fstream>
#include <iterator>

#include <algorithm>
#include <map>
#include <numeric>
#include <vector>

extern "C" {
	#include "avformat.h"
	#include "opt.h"
}


int32 gHostThreads = 8;
std::map<std::string, std::string> gHostSettings;

static int sFailed;


static void
check(bool good, const std::string& what)
{
	if (!good) {
		printf("FAIL %s\n", what.c_str());
		sFailed++;
	}
}


AVPixelFormat
colorspace_to_pixfmt(color_space)
{
	return AV_PIX_FMT_BGR0;
}


// #pragma mark - videos


struct Video {
	std::string				name;
	AVCodecParameters*		parameters = avcodec_parameters_alloc();
	float					rate = 25;
	std::vector<AVPacket*>	packets;
		// times in microseconds
	bool					damaged = false;
	bool					otherSize = false;

	~Video()
	{
		avcodec_parameters_free(&parameters);
		for (AVPacket* packet : packets)
			av_packet_free(&packet);
	}

	void Add(const AVPacket* packet, AVRational base)
	{
		AVPacket* copy = av_packet_clone(packet);
		av_packet_rescale_ts(copy, base, av_make_q(1, 1000000));
		packets.push_back(copy);
	}
};


/*!	Adds 4:2:0 pictures of a moving pattern, with key frames and B-frames. */
static void
make_video(Video& video, AVCodecID codec, AVPixelFormat pixels, int width, int height, int count,
	int bFrames, int first = 0, AVRational pixelShape = {1, 1}, bool interlaced = false,
	int keyFrames = 12)
{
	const AVCodec* encoder = avcodec_find_encoder(codec);
	if (encoder == NULL) {
		printf("FAIL this FFmpeg has no encoder for %s\n", avcodec_get_name(codec));
		exit(1);
	}
	AVCodecContext* context = avcodec_alloc_context3(encoder);
	context->width = width;
	context->height = height;
	context->pix_fmt = pixels;
	context->time_base = {1, 25};
	context->framerate = {25, 1};
	context->sample_aspect_ratio = pixelShape;
	context->gop_size = keyFrames;
	context->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;
	context->max_b_frames = bFrames;
	context->bit_rate = 2000000;
	if (interlaced)
		context->flags |= AV_CODEC_FLAG_INTERLACED_DCT | AV_CODEC_FLAG_INTERLACED_ME;
	if (codec == AV_CODEC_ID_FFV1) {
		// FFmpeg 8.1.4 decodes this kind right with Lavapipe. With its other
		// coder the pictures are wrong, also without the add-on.
		context->level = 3;
		context->slices = 4;
		av_opt_set(context->priv_data, "coder", "range_def", 0);
	}
	check(avcodec_open2(context, encoder, NULL) == 0, "the encoder");
	if (video.packets.empty()) {
		avcodec_parameters_from_context(video.parameters, context);
		video.name = avcodec_get_name(codec);
	}

	AVFrame* frame = av_frame_alloc();
	frame->width = width;
	frame->height = height;
	frame->format = pixels;
	frame->sample_aspect_ratio = pixelShape;
	av_frame_get_buffer(frame, 0);
	AVPacket* packet = av_packet_alloc();
	for (int i = 0; i <= count; i++) {
		av_frame_make_writable(frame);
		for (int plane = 0; plane < 3; plane++) {
			const int half = plane > 0 ? 2 : 1;
			for (int y = 0; y < height / half; y++) {
				for (int x = 0; x < width / half; x++) {
					frame->data[plane][y * frame->linesize[plane] + x]
						= 60 + ((x + i * 3) / 8 * 16 + y / 8 * 8 + (first + i) * 5) % 140;
				}
			}
		}
		frame->pts = first + i;
#ifdef AV_FRAME_FLAG_INTERLACED
		if (interlaced)
			frame->flags |= AV_FRAME_FLAG_INTERLACED | AV_FRAME_FLAG_TOP_FIELD_FIRST;
#endif
		avcodec_send_frame(context, i < count ? frame : NULL);
		while (avcodec_receive_packet(context, packet) == 0) {
			video.Add(packet, context->time_base);
			av_packet_unref(packet);
		}
	}
	av_packet_free(&packet);
	av_frame_free(&frame);
	avcodec_free_context(&context);
}


static void
read_video(Video& video, const char* path)
{
	AVFormatContext* context = NULL;
	if (avformat_open_input(&context, path, NULL, NULL) < 0
		|| avformat_find_stream_info(context, NULL) < 0) {
		printf("FAIL %s cannot be read\n", path);
		exit(1);
	}
	const int index = av_find_best_stream(context, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	AVStream* stream = context->streams[index];
	video.name = strrchr(path, '/') != NULL ? strrchr(path, '/') + 1 : path;
	for (const char* part : {"-bits", "-cut", "-lost", "-nokey"})
		video.damaged |= video.name.find(part) != std::string::npos;
	video.otherSize = video.name.find("-size") != std::string::npos;
	avcodec_parameters_copy(video.parameters, stream->codecpar);
	video.rate = av_q2d(stream->r_frame_rate);
	AVPacket* packet = av_packet_alloc();
	while (av_read_frame(context, packet) >= 0) {
		if (packet->stream_index == index)
			video.Add(packet, stream->time_base);
		av_packet_unref(packet);
	}
	av_packet_free(&packet);
	avformat_close_input(&context);
}


// #pragma mark - decoding


class TestDecoder : public AVCodecDecoder {
public:
	TestDecoder(const Video& first)
		:
		video(first)
	{
		SetTo(first);
	}

	/*!	Another track in the same decoder, as in BMediaTrack. */
	void SetTo(const Video& video)
	{
		packets = &video.packets;
		next = 0;
		media_format format = {};
		format.codec = video.parameters->codec_id;
		format.type = B_MEDIA_ENCODED_VIDEO;
		format.u.encoded_video.output.display.line_width = video.parameters->width;
		format.u.encoded_video.output.display.line_count = video.parameters->height;
		format.u.encoded_video.output.field_rate = video.rate;
		check(Setup(&format, video.parameters->extradata, video.parameters->extradata_size)
			== B_OK, video.name + ": Setup()");
	}

	const Video&	video;
	const std::vector<AVPacket*>*	packets;
	size_t			next = 0;
	bool			oneByOne = false;
		// one chunk and then the end, as BMediaBufferDecoder
	bool			given = false;
};


status_t
Decoder::GetNextChunk(const void** _chunk, size_t* _size, media_header* header)
{
	TestDecoder* decoder = static_cast<TestDecoder*>(this);
	if (decoder->next >= decoder->packets->size()
		|| (decoder->oneByOne && decoder->given)) {
		return B_LAST_BUFFER_ERROR;
	}
	decoder->given = true;
	const AVPacket* packet = (*decoder->packets)[decoder->next++];

	// as AVFormatReader does it
	*header = {};
	header->user_data_type = AVPACKET_USER_DATA_TYPE;
	avpacket_user_data* data = (avpacket_user_data*)header->user_data;
	data->pts = packet->pts;
	data->dts = packet->dts;
	data->flags = packet->flags;
	data->duration = packet->duration;
	header->start_time = packet->pts;
	*_chunk = packet->data;
	*_size = packet->size;
	return B_OK;
}


struct Picture {
	uint64_t	hash;
	bigtime_t	time;

	bool operator==(const Picture& other) const
	{
		return hash == other.hash && time == other.time;
	}
};


typedef std::vector<Picture> Pictures;


static void
read_pictures(TestDecoder& decoder, const media_format& format, Pictures& pictures, size_t limit)
{
	const auto& display = format.u.raw_video.display;
	std::vector<uint8> buffer(display.bytes_per_row * display.line_count);
	while (pictures.size() < limit) {
		int64 got = 0;
		media_header header = {};
		status_t status = decoder.Decode(buffer.data(), &got, &header, NULL);
		if (status != B_OK) {
			check(status == B_LAST_BUFFER_ERROR, "the end is another error");
			break;
		}
		if (header.size_used != buffer.size()
			|| header.u.raw_video.display_line_width != display.line_width
			|| header.u.raw_video.display_line_count != display.line_count
			|| header.u.raw_video.bytes_per_row != display.bytes_per_row) {
			check(false, decoder.video.name + ": a picture of another size than the format");
			break;
		}
		uint64_t hash = 14695981039346656037u;
		for (size_t i = 0; i + 8 <= buffer.size(); i += 8) {
			uint64_t part;
			memcpy(&part, &buffer[i], 8);
			hash = (hash ^ (part & 0x00ffffff00ffffff)) * 1099511628211u;
		}
		pictures.push_back({hash, header.start_time});
	}
}


struct Settings {
	const char*	name;
	bool		hardware;
	bool		pretend;
	int			fail;
};


static void
use_settings(const Settings& settings)
{
	gHostSettings.clear();
	if (settings.hardware) {
		gHostSettings["hardware"] = "true";
		gHostSettings["test_any_codec"] = "true";
	}
	if (settings.pretend)
		gHostSettings["test_pretend"] = "true";
	gHostSettings["test_fail_picture"] = std::to_string(settings.fail);
}


/*!	All pictures, or with a seek some from the start and then all from that key
	frame on.
*/
static Pictures
decode(const Video& video, const Settings& settings, int seekAfter = 0, size_t seekTo = 0,
	std::string* _codecName = NULL)
{
	use_settings(settings);
	Pictures pictures;
	TestDecoder decoder(video);
	media_format format = {};
	if (decoder.NegotiateOutputFormat(&format) != B_OK) {
		check(video.damaged, video.name + ", " + settings.name + ": no format");
		return pictures;
	}
	if (seekAfter > 0) {
		read_pictures(decoder, format, pictures, seekAfter);
		decoder.next = seekTo;
		decoder.SeekedTo(0, 0);
	}
	read_pictures(decoder, format, pictures, SIZE_MAX);
	if (_codecName != NULL) {
		media_codec_info info;
		decoder.GetCodecInfo(&info);
		*_codecName = info.pretty_name;
	}
	return pictures;
}


static void
compare(const Video& video, const Pictures& expected, const Pictures& got, const std::string& what)
{
	size_t different = 0;
	for (size_t i = 0; i < std::min(expected.size(), got.size()); i++)
		different += !(expected[i] == got[i]);
	const bool same = different == 0 && expected.size() == got.size();
	if (!same || getenv("MEDIA_VERBOSE") != NULL) {
		printf("%s, %s: %zu of %zu pictures, %zu different\n", video.name.c_str(), what.c_str(),
			got.size(), expected.size(), different);
	}
	// What FFmpeg makes of a damaged part differs from run to run with threads.
	check(same || (video.damaged && gHostThreads > 1), video.name + ", " + what);
}


/*!	How many pictures FFmpeg gives when nothing is between it and the test. It
	can be one less than went in: MPEG-2 drops the picture that it still holds
	when the size changes.
*/
static size_t
count_pictures(const Video& video)
{
	AVCodecContext* context = avcodec_alloc_context3(NULL);
	avcodec_parameters_to_context(context, video.parameters);
	check(avcodec_open2(context, avcodec_find_decoder(video.parameters->codec_id), NULL) == 0,
		video.name + ": the plain decoder");
	AVFrame* frame = av_frame_alloc();
	size_t count = 0;
	for (size_t i = 0; i <= video.packets.size(); i++) {
		avcodec_send_packet(context, i < video.packets.size() ? video.packets[i] : NULL);
		while (avcodec_receive_frame(context, frame) == 0)
			count++;
	}
	av_frame_free(&frame);
	avcodec_free_context(&context);
	return count;
}


static void
test_video(const Video& video)
{
	const Settings processor = {"processor", false, false, 0};
	const Pictures expected = decode(video, processor);
	if (!video.damaged) {
		const size_t all = count_pictures(video);
		check(expected.size() == all && all + 1 >= video.packets.size(), video.name + ": "
			+ std::to_string(expected.size()) + " of " + std::to_string(all) + " pictures, "
			+ std::to_string(video.packets.size()) + " packets");
	}
	std::vector<uint64_t> hashes;
	for (const Picture& picture : expected)
		hashes.push_back(picture.hash);
	std::sort(hashes.begin(), hashes.end());
	hashes.erase(std::unique(hashes.begin(), hashes.end()), hashes.end());
	check(hashes.size() > expected.size() / 2, video.name + ": the pictures are all the same");

	const int count = expected.size();
	std::vector<int> fails = {0, 1, 2, 3, 11, 12, 13, 14, 15, 16, count / 2, count - 1, count};
	if (video.packets.size() > 100)
		fails = {0, 1, 2, count / 3, count / 2 + 1, count};
	for (int fail : fails) {
		compare(video, expected, decode(video, {"pretend", true, true, fail}),
			"fails at " + std::to_string(fail));
	}

	// a seek before and after the failure
	size_t key = video.packets.size() / 2;
	while (key > 0 && (video.packets[key]->flags & AV_PKT_FLAG_KEY) == 0)
		key--;
	const Pictures seek = decode(video, processor, 5, key);
	for (int fail : {0, 3, 7, 20}) {
		compare(video, seek, decode(video, {"pretend", true, true, fail}, 5, key),
			"seek, fails at " + std::to_string(fail));
	}

	if (getenv("MEDIA_VULKAN") != NULL) {
		std::string name;
		Pictures got = decode(video, {"Vulkan", true, false, 0}, 0, 0, &name);
		printf("%s, Vulkan: \"%s\"\n", video.name.c_str(), name.c_str());
		compare(video, expected, got, "Vulkan");
		if (name.find("graphics card") != std::string::npos) {
			for (int fail : {1, 13, 20}) {
				compare(video, expected, decode(video, {"Vulkan", true, false, fail}),
					"Vulkan, fails at " + std::to_string(fail));
			}
			compare(video, seek, decode(video, {"Vulkan", true, false, 0}, 5, key),
				"Vulkan, seek");
		}
	}
	printf("%s: %d pictures\n", video.name.c_str(), count);
}


/*!	The second half has another shape. It must fit in the first, with black
	beside it.
*/
static void
test_size(int width, int height, int left, int top)
{
	Video video;
	make_video(video, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 160, 96, 24, 0);
	make_video(video, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, width, height, 24, 0, 24);
	video.name += " to " + std::to_string(width) + "x" + std::to_string(height);
	test_video(video);

	gHostSettings.clear();
	TestDecoder decoder(video);
	media_format format = {};
	check(decoder.NegotiateOutputFormat(&format) == B_OK, video.name + ": the format");
	std::vector<uint8> buffer(160 * 96 * 4);
	media_header header;
	int64 got;
	while (decoder.Decode(buffer.data(), &got, &header, NULL) == B_OK)
		;
	int wrong = 0;
	for (int y = 0; y < 96; y++) {
		for (int x = 0; x < 160; x++) {
			// not on the border itself, where the colours run into each other
			const int in = std::min({x - left, 159 - left - x, y - top, 95 - top - y});
			const uint8* pixel = &buffer[(y * 160 + x) * 4];
			const bool black = pixel[0] + pixel[1] + pixel[2] == 0;
			wrong += (in < 0 && !black) || (in > 2 && black);
		}
	}
	check(wrong == 0, video.name + ": " + std::to_string(wrong) + " pixels wrong");
}


/*!	With too many pictures after a key frame they are not kept. After the
	failure the video goes on at the next key frame.
*/
static void
test_long()
{
	const int key = 2060;
	Video video;
	make_video(video, AV_CODEC_ID_MPEG4, AV_PIX_FMT_YUV420P, 64, 48, key + 20, 0, 0, {1, 1},
		false, key);
	video.name += ", few key frames";
	int keys = 0;
	for (AVPacket* packet : video.packets)
		keys += (packet->flags & AV_PKT_FLAG_KEY) != 0;
	check(keys == 2 && (video.packets[key]->flags & AV_PKT_FLAG_KEY) != 0, "the key frames");

	Pictures expected = decode(video, {"processor", false, false, 0});
	const int fail = key - 5;
	expected.erase(expected.begin() + fail - 1, expected.begin() + key);
	compare(video, expected, decode(video, {"pretend", true, true, fail}), "fails at the end");
	printf("%s: %zu pictures\n", video.name.c_str(), expected.size());
}


/*!	A second track in a decoder that still has packets of the first one. */
static void
test_other_track()
{
	Video first;
	make_video(first, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 160, 96, 30, 2);
	Video second;
	make_video(second, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 160, 96, 30, 0, 100);
	second.name += ", second track";
	const Pictures expected = decode(second, {"processor", false, false, 0});
	for (int fail : {0, 1, 5, 14, 30}) {
		// the first track fails later than the test reads, or not at all
		use_settings({"pretend", true, true, fail});
		for (size_t before : {1, 10, 29}) {
			TestDecoder decoder(first);
			media_format format = {};
			check(decoder.NegotiateOutputFormat(&format) == B_OK, "first track: the format");
			Pictures pictures;
			read_pictures(decoder, format, pictures, before);
			decoder.SetTo(second);
			format = {};
			check(decoder.NegotiateOutputFormat(&format) == B_OK, "second track: the format");
			pictures.clear();
			read_pictures(decoder, format, pictures, SIZE_MAX);
			compare(second, expected, pictures, "after " + std::to_string(before)
				+ " pictures of another, fails at " + std::to_string(fail));
		}
	}
	printf("%s: %zu pictures\n", second.name.c_str(), expected.size());
}


/*!	Chunks that come one by one, each with an end after it. A codec that holds
	pictures back starts anew after an end, so its pictures are only the same
	when each is a key frame.
*/
static void
test_one_by_one(Video& video, bool sameAsTrack)
{
	video.name += ", one by one";
	const Pictures expected = decode(video, {"processor", false, false, 0});
	for (int fail : {-1, 0, 1, 2, 7, 30}) {
		use_settings({"", fail >= 0, true, std::max(fail, 0)});
		TestDecoder decoder(video);
		decoder.oneByOne = true;
		media_format format = {};
		while (decoder.NegotiateOutputFormat(&format) != B_OK
			&& decoder.next < video.packets.size()) {
			decoder.given = false;
		}
		Pictures pictures;
		read_pictures(decoder, format, pictures, SIZE_MAX);
		while (decoder.next < video.packets.size()) {
			decoder.given = false;
			read_pictures(decoder, format, pictures, SIZE_MAX);
		}
		if (sameAsTrack)
			compare(video, expected, pictures, "fails at " + std::to_string(fail));
		else {
			check(pictures.size() > 0 && pictures.size() <= expected.size(), video.name + ": "
				+ std::to_string(pictures.size()) + " pictures, fails at "
				+ std::to_string(fail));
		}
	}
	printf("%s: %zu pictures\n", video.name.c_str(), expected.size());
}


// #pragma mark - the check of a graphics card


#if LIBAVUTIL_VERSION_MAJOR >= 60


static r5_gpu_engine_table sEngines;
static uint32 sVendorBlock = sizeof(r5_gpu_intel_info);
static int sAsked;


int
test_ioctl(int, unsigned long what, ...)
{
	va_list arguments;
	va_start(arguments, what);
	uint8* answer = va_arg(arguments, uint8*);
	const size_t size = va_arg(arguments, size_t);
	va_end(arguments);
	sAsked++;
	r5_gpu_info info;
	memcpy(&info, answer, sizeof(info));
	check(what == R5_GPU_GET_INFO && info.size == sizeof(info), "the question to the kernel");
	info.vendor_block_size = sVendorBlock;
	memcpy(answer, &info, sizeof(info));
	const size_t offset = sizeof(info) + (size_t)sVendorBlock;
	if (offset < size) {
		memcpy(answer + offset, &sEngines, std::min(size - offset, sizeof(sEngines)));
	}
	return 0;
}


/*!	Who uses the graphics card without a line in the person's file, and that a
	computer without a video engine does not even load Vulkan.
*/
static void
test_default(const char* folder)
{
	check(chdir(folder) == 0, "the folder");
	struct {
		const char*	signature;
		const char*	line;
		bool		enabled;
	} const kCases[] = {
		{"application/x-vnd.Haiku-MediaPlayer", NULL, true},
		{"application/x-vnd.Haiku-MediaPlayer", "true", true},
		{"application/x-vnd.Haiku-MediaPlayer", "false", false},
		{"application/x-vnd.R5-Thumbnailer", NULL, false},
		{"application/x-vnd.R5-Thumbnailer", "true", true}
	};
	hardware_video_settings settings;
	for (const auto& test : kCases) {
		for (bool file : {false, true}) {
			if (!file && test.line != NULL)
				continue;
			gHostSettings.clear();
			if (file)
				gHostSettings["show"] = "true";
			if (test.line != NULL)
				gHostSettings["hardware"] = test.line;
			BApplication app(test.signature);
			HardwareVideo::GetSettings(settings);
			check(settings.enabled == test.enabled, std::string("the default of ")
				+ test.signature + (test.line != NULL ? test.line : ""));
		}
	}
	gHostSettings.clear();
	HardwareVideo::GetSettings(settings);
	check(!settings.enabled, "the default without an application");

	// R5's own film of H.264, long enough to see that no picture is lost
	const video_check_film& film = kVideoCheckFilms[0];
	check(film.codec == AV_CODEC_ID_H264, "the film of H.264");
	Video video;
	video.name = "h264";
	video.parameters->codec_type = AVMEDIA_TYPE_VIDEO;
	video.parameters->codec_id = film.codec;
	video.parameters->width = film.width;
	video.parameters->height = film.height;
	video.parameters->extradata = (uint8_t*)av_mallocz(film.headerSize
		+ AV_INPUT_BUFFER_PADDING_SIZE);
	if (film.headerSize > 0)
		memcpy(video.parameters->extradata, film.header, film.headerSize);
	video.parameters->extradata_size = film.headerSize;
	const uint8* data = film.packets;
	for (int32 i = 0; i < film.packetCount; i++) {
		AVPacket* packet = av_packet_alloc();
		av_new_packet(packet, film.packetSizes[i]);
		memcpy(packet->data, data, packet->size);
		data += packet->size;
		packet->pts = packet->dts = i * 40000;
		if (i == 0)
			packet->flags |= AV_PKT_FLAG_KEY;
		video.packets.push_back(packet);
	}
	const Settings none = {"no line", false, false, 0};
	const Pictures expected = decode(video, none);
	check((int32)expected.size() == film.pictureCount, "the pictures of H.264: "
		+ std::to_string(expected.size()));

	// Without Vulkan a decoder that asks for it leaves sBroken behind.
	BApplication app(kPlayer);
	const r5_gpu_ring drawing = {R5_GPU_ENGINE_3D, 0, R5_GPU_RING_USABLE, 4, 4, 0};
	const r5_gpu_ring engine = {R5_GPU_ENGINE_VIDEO_DEC, 1, R5_GPU_RING_USABLE, 4, 4, 0};
	auto asks = [&](const std::string& what, bool vulkan) {
		sBroken = false;
		gShim.noVulkan = true;
		compare(video, expected, decode(video, none), what);
		check(sBroken == vulkan, what + (vulkan ? ": Vulkan is not tried" : ": Vulkan is tried"));
		gShim.noVulkan = false;
		sBroken = false;
	};
	asks("no GPU at all", false);
	check(sAsked == 0, "a node that is not there");
	mkdir(R5_GPU_NODE_DIR, 0755);
	asks("a folder without a driver", false);
	mkdir(R5_GPU_NODE_DIR "/radeon_hd", 0755);
	std::ofstream(R5_GPU_NODE_DIR "/radeon_hd/0") << "";
	asks("a driver without a table", false);
	check(sAsked == 1, "the kernel is asked " + std::to_string(sAsked) + " times");
	sEngines.size = sizeof(sEngines);
	sEngines.ring_count = 1;
	sEngines.ring[0] = drawing;
	asks("only a 3D engine", false);
	sEngines.ring_count = 2;
	sEngines.ring[1] = engine;
	sEngines.ring[1].flags = 0;
	asks("a video engine that takes no work", false);
	sEngines.ring[1] = engine;
	asks("a video engine", true);
	sVendorBlock = sizeof(r5_gpu_amd_info);
	asks("a video engine of AMD", true);
	sVendorBlock = 0xffffffff;
	asks("a block that is too large", false);
	sVendorBlock = sizeof(r5_gpu_intel_info);
	sEngines.ring_count = R5_GPU_RING_MAX + 1;
	asks("too many rings", false);
	sEngines.ring_count = 2;

	// a card that says it has the engine, and a driver that has no video
	compare(video, expected, decode(video, none), "a driver without video");
	check(sBroken, "a driver without video is asked for every film");
	sBroken = false;

	const bigtime_t start = system_time();
	for (int i = 0; i < 1000; i++)
		HardwareVideo::HasEngine();
	printf("asking for a video engine: %d us\n", (int)((system_time() - start) / 1000));
	unlink(R5_GPU_NODE_DIR "/radeon_hd/0");
}


/*!	The checksums of R5's own films, from the decoders of this FFmpeg. */
static void
test_films()
{
	for (int32 i = 0; i < VideoCheck::sFilmCount; i++) {
		const video_check_film& film = VideoCheck::sFilms[i];
		const std::string name = std::string(avcodec_get_name(film.codec)) + " "
			+ std::to_string(film.bits) + " bit";
		// FFmpeg's own decoder of AV1 has only the graphics card
		const AVCodec* codec = film.codec == AV_CODEC_ID_AV1
			? avcodec_find_decoder_by_name("libdav1d") : avcodec_find_decoder(film.codec);
		if (codec == NULL) {
			printf("%s: not tested, this FFmpeg has no decoder\n", name.c_str());
			continue;
		}
		AVCodecContext* context = avcodec_alloc_context3(codec);
		check(avcodec_open2(context, codec, NULL) == 0, name + ": the decoder");
		AVPacket* packet = av_packet_alloc();
		AVFrame* frame = av_frame_alloc();
		const uint8* data = film.packets;
		int32 count = 0;
		int32 right = 0;
		for (int32 j = 0; j <= film.packetCount; j++) {
			if (j < film.packetCount) {
				av_new_packet(packet, film.packetSizes[j]);
				memcpy(packet->data, data, packet->size);
				data += packet->size;
			}
			avcodec_send_packet(context, j < film.packetCount ? packet : NULL);
			av_packet_unref(packet);
			while (avcodec_receive_frame(context, frame) == 0) {
				uint8 sum[16];
				check(VideoCheck::Checksum(frame, sum), name + ": the checksum");
				if (count < film.pictureCount)
					right += memcmp(sum, film.checksums[count], sizeof(sum)) == 0;
				count++;
			}
		}
		printf("%s: %d of %d pictures right\n", name.c_str(), (int)right, (int)film.pictureCount);
		check(count == film.pictureCount && right == count, name + ": the pictures");
		av_frame_free(&frame);
		av_packet_free(&packet);
		avcodec_free_context(&context);
	}
}


static std::string
read_answers()
{
	std::ifstream file(gHostFolder + "/cache/video_check");
	return std::string(std::istreambuf_iterator<char>(file), {});
}


static void
write_answers(const std::string& text)
{
	std::ofstream(gHostFolder + "/cache/video_check") << text;
}


/*!	What a new program does: it knows nothing yet. */
static video_check_answer
ask(BString& fault, AVPixelFormat pixels = AV_PIX_FMT_YUV420P)
{
	sAnswers.clear();
	sBroken = false;
	fault = BString();
	hardware_video_settings settings = {};
	settings.testAnyCodec = true;
	AVBufferRef* device = HardwareVideo::GetDevice(settings);
	if (device == NULL) {
		printf("FAIL no Vulkan device\n");
		exit(1);
	}
	video_check_answer answer = VideoCheck::Ask(device, AV_CODEC_ID_FFV1, pixels, fault);
	HardwareVideo::PutDevice(device);
	return answer;
}


/*!	FFV1 on Lavapipe stands in for a codec of a graphics card. */
static void
test_check(const char* folder)
{
	gHostFolder = folder;
	for (const char* part : {"/cache", "/data", "/data/firmware", "/data/firmware/i915",
			"/data/firmware/amdgpu"}) {
		mkdir((gHostFolder + part).c_str(), 0755);
	}
	test_films();
	test_default(folder);

	Video video;
	make_video(video, AV_CODEC_ID_FFV1, AV_PIX_FMT_YUV420P, 320, 192, 12, 0);
	std::vector<uint8> packets;
	std::vector<int32> sizes;
	std::vector<uint8> sums;
	AVCodecContext* context = avcodec_alloc_context3(NULL);
	avcodec_parameters_to_context(context, video.parameters);
	avcodec_open2(context, avcodec_find_decoder(AV_CODEC_ID_FFV1), NULL);
	AVFrame* frame = av_frame_alloc();
	for (size_t i = 0; i <= video.packets.size(); i++) {
		AVPacket* packet = i < video.packets.size() ? video.packets[i] : NULL;
		if (packet != NULL) {
			packets.insert(packets.end(), packet->data, packet->data + packet->size);
			sizes.push_back(packet->size);
		}
		avcodec_send_packet(context, packet);
		while (avcodec_receive_frame(context, frame) == 0) {
			sums.resize(sums.size() + 16);
			VideoCheck::Checksum(frame, &sums[sums.size() - 16]);
		}
	}
	av_frame_free(&frame);
	avcodec_free_context(&context);
	video_check_film film = {AV_CODEC_ID_FFV1, 8, NULL, 320, 192, video.parameters->extradata,
		video.parameters->extradata_size, packets.data(), sizes.data(), (int32)sizes.size(),
		(const uint8 (*)[16])sums.data(), (int32)(sums.size() / 16)};
	check(film.pictureCount == 12, "the film");
	VideoCheck::sFilms = &film;
	VideoCheck::sFilmCount = 1;

	BString fault;
	const std::string where = gHostFolder + "/cache/video_check";
	check(ask(fault) == VIDEO_CHECK_GOOD, "a good card: " + fault);
	const std::string good = read_answers();
	printf("%s", good.c_str());
	check(good.find("\nffv1 8 good\n") != std::string::npos, "good is not kept");
	const std::string versions = good.substr(0, good.find("ffv1"));
	check(std::count(versions.begin(), versions.end(), '\n') == 3, "the versions");

	// formats without a film, and one that the driver does not have
	check(ask(fault, AV_PIX_FMT_YUV420P10) == VIDEO_CHECK_NO_FILM, "10 bit");
	check(ask(fault, AV_PIX_FMT_YUV444P) == VIDEO_CHECK_NO_FILM, "4:4:4");
	film.extension = "VK_KHR_video_decode_none";
	check(ask(fault) == VIDEO_CHECK_NOT_OFFERED, "without the extension");
	film.extension = NULL;

	// a wrong picture; the answer of before counts until something changes
	sums[16 * 4] ^= 1;
	check(ask(fault) == VIDEO_CHECK_GOOD, "the answer is not kept");
	unlink(where.c_str());
	check(ask(fault) == VIDEO_CHECK_FAILED
		&& fault == "ffv1 8 bit: picture 5 of 12 is wrong", "a wrong picture: " + fault);
	sums[16 * 4] ^= 1;
	check(ask(fault) == VIDEO_CHECK_FAILED
		&& fault == "ffv1 8 bit: picture 5 of 12 is wrong", "a failure is not kept: " + fault);

	// the decoder goes to the processor without a picture less
	const Pictures expected = decode(video, {"processor", false, false, 0});
	std::string name;
	compare(video, expected, decode(video, {"Vulkan", true, false, 0}, 0, 0, &name),
		"a card that fails");
	check(name.find("graphics card") == std::string::npos, "a card that fails is used: " + name);
	unlink(where.c_str());
	compare(video, expected, decode(video, {"Vulkan", true, false, 0}, 0, 0, &name),
		"a good card");
	check(name.find("graphics card") != std::string::npos, "a good card is not used: " + name);

	// new firmware, another R5, a check that did not end, a damaged file
	sums[0] ^= 1;
	for (const char* maker : {"i915", "amdgpu"})
		std::ofstream(gHostFolder + "/data/firmware/" + maker + "/new.bin") << "new";
	printf("firmware of Lavapipe: none, so its number stays\n");
	check(ask(fault) == VIDEO_CHECK_GOOD, "firmware of another maker");
	check(firmware_number(0x8086) != 0 && firmware_number(0x8086) != firmware_number(0x1002)
		&& firmware_number(0x10005) == 0, "the number of the firmware");
	write_answers("system old\n" + good.substr(good.find('\n') + 1));
	check(ask(fault) == VIDEO_CHECK_FAILED, "another R5 keeps the answer");
	sums[0] ^= 1;
	write_answers(versions + "ffv1 8 began\n");
	check(ask(fault) == VIDEO_CHECK_FAILED && fault == "ffv1 8 bit: the check did not end",
		"a check that did not end: " + fault);
	write_answers(good.substr(0, 10));
	check(ask(fault) == VIDEO_CHECK_GOOD && read_answers() == good, "a damaged file");
	write_answers(versions + "hevc 8 picture 3 of 12 is wrong\n");
	check(ask(fault) == VIDEO_CHECK_GOOD
		&& read_answers() == good + "hevc 8 picture 3 of 12 is wrong\n", "another format");

	// packets that are cut off, and pictures that are missing
	unlink(where.c_str());
	sizes[3] /= 2;
	check(ask(fault) == VIDEO_CHECK_FAILED, "a damaged film");
	printf("%s\n", fault.c_str());
	sizes[3] *= 2;
	sizes[3] += (int)(packets.size() - std::accumulate(sizes.begin(), sizes.end(), 0));
	unlink(where.c_str());
	film.pictureCount = 13;
	sums.resize(16 * 13);
	film.checksums = (const uint8 (*)[16])sums.data();
	check(ask(fault) == VIDEO_CHECK_FAILED && fault == "ffv1 8 bit: it gives 12 of 13 pictures",
		"a picture too few: " + fault);
	film.pictureCount = 12;

	// a device that is lost
	unlink(where.c_str());
	gShim.loseAfter = 6;
	check(ask(fault) == VIDEO_CHECK_FAILED && read_answers() != good, "a lost device");
	gShim.loseAfter = -1;
	printf("%s\n", fault.c_str());

	// another program is busy, and a folder that cannot be written
	unlink(where.c_str());
	int lock = open((where + ".lock").c_str(), O_RDWR);
	check(lock >= 0 && flock(lock, LOCK_EX) == 0, "the lock");
	check(ask(fault) == VIDEO_CHECK_FAILED && read_answers().empty(), "another program: " + fault);
	printf("%s\n", fault.c_str());
	close(lock);
	check(ask(fault) == VIDEO_CHECK_GOOD, "after another program: " + fault);
	gHostFolder += "/none";
	check(ask(fault) == VIDEO_CHECK_FAILED, "a folder that is not there");
	printf("%s\n", fault.c_str());
}


#endif	// LIBAVUTIL_VERSION_MAJOR >= 60


#if LIBAVUTIL_VERSION_MAJOR < 60
int
test_ioctl(int, unsigned long, ...)
{
	return -1;
}
#endif


int
main(int argc, char** argv)
{
#if LIBAVUTIL_VERSION_MAJOR >= 60
	if (argc == 3 && strcmp(argv[1], "--check") == 0) {
		av_log_set_level(AV_LOG_QUIET);
		setvbuf(stdout, NULL, _IONBF, 0);
		test_check(argv[2]);
		printf("%s\n", sFailed == 0 ? "ok" : "FAILED");
		return sFailed != 0;
	}
#endif
	av_log_set_level(getenv("FFMPEG_LOG") != NULL ? AV_LOG_WARNING : AV_LOG_QUIET);
	setvbuf(stdout, NULL, _IONBF, 0);
	if (getenv("MEDIA_THREADS") != NULL)
		gHostThreads = atoi(getenv("MEDIA_THREADS"));

	for (int i = 1; i < argc; i++) {
		Video video;
		read_video(video, argv[i]);
		test_video(video);
		// with one thread VP9 holds nothing back
		if (video.parameters->codec_id == AV_CODEC_ID_VP9 && gHostThreads == 1)
			test_one_by_one(video, true);
	}
	if (argc == 1) {
		for (int bFrames : {0, 2}) {
			for (bool interlaced : {false, true}) {
				Video video;
				make_video(video, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 160, 96, 50,
					bFrames, 0, {1, 1}, interlaced);
				video.name += " B" + std::to_string(bFrames) + (interlaced ? " interlaced" : "");
				test_video(video);
			}
		}
		Video intra;
		make_video(intra, AV_CODEC_ID_MJPEG, AV_PIX_FMT_YUVJ420P, 160, 96, 30, 0);
		test_video(intra);
		if (getenv("MEDIA_VULKAN") != NULL) {
			Video ffv1;
			make_video(ffv1, AV_CODEC_ID_FFV1, AV_PIX_FMT_YUV420P, 320, 192, 30, 0);
			test_video(ffv1);
		}
		test_long();
		test_other_track();
		test_one_by_one(intra, true);
		Video bFrames;
		make_video(bFrames, AV_CODEC_ID_MPEG2VIDEO, AV_PIX_FMT_YUV420P, 160, 96, 30, 2);
		test_one_by_one(bFrames, false);
		test_size(160, 96, 0, 0);
		test_size(320, 192, 0, 0);
		test_size(96, 96, 32, 0);
		test_size(320, 96, 0, 24);
	}

	printf("%s\n", sFailed == 0 ? "ok" : "FAILED");
	return sFailed != 0;
}
