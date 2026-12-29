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
 */
#include "AVCodecDecoder.h"
#include "Utilities.h"

#include <math.h>

#include <algorithm>
#include <map>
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


int
main(int argc, char** argv)
{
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
