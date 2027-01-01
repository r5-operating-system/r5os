/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * The part of r5-video-test that decodes films (FilmTest.cpp), on Lavapipe. That
 * has no video engine, but FFmpeg decodes FFV1 with shaders, on the same way
 * through Vulkan. FFV1 loses nothing, so the checksums come from the pictures
 * that went in. test-media-encoder.sh builds and runs it.
 *
 * With films or folders as arguments it is r5-video-test itself.
 */
#include "FilmTest.cpp"

#include <unistd.h>

#include "VulkanShim.h"

extern "C" {
	#include "opt.h"
}


int32 gHostThreads = 8;
std::map<std::string, std::string> gHostSettings;

static const int kPictures = 12;
static int sFailed;


static void
check(bool good, const std::string& what)
{
	if (!good) {
		printf("FAIL %s\n", what.c_str());
		sFailed++;
	}
}


static int
write_packets(AVCodecContext* encoder, AVFormatContext* file, AVPacket* packet)
{
	int error;
	while ((error = avcodec_receive_packet(encoder, packet)) == 0) {
		av_packet_rescale_ts(packet, encoder->time_base, file->streams[0]->time_base);
		packet->stream_index = 0;
		error = av_interleaved_write_frame(file, packet);
		if (error != 0)
			break;
	}
	return error;
}


/*!	A film of a moving pattern and its checksums. */
static void
make_film(const std::string& path, AVCodecID codec, int wrongSum)
{
	const int width = 320;
	const int height = 180;
	const AVCodec* found = avcodec_find_encoder(codec);
	AVCodecContext* encoder = avcodec_alloc_context3(found);
	encoder->width = width;
	encoder->height = height;
	encoder->pix_fmt = AV_PIX_FMT_YUV420P;
	encoder->time_base = {1, 25};
	encoder->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
	if (codec == AV_CODEC_ID_FFV1) {
		// the kind that Lavapipe decodes right, see test-media-video.cpp
		encoder->level = 3;
		encoder->slices = 4;
		av_opt_set(encoder->priv_data, "coder", "range_def", 0);
	}
	check(avcodec_open2(encoder, found, NULL) == 0, "the encoder");

	AVFormatContext* file = NULL;
	avformat_alloc_output_context2(&file, NULL, "matroska", path.c_str());
	AVStream* stream = avformat_new_stream(file, NULL);
	stream->time_base = encoder->time_base;
	avcodec_parameters_from_context(stream->codecpar, encoder);
	check(avio_open(&file->pb, path.c_str(), AVIO_FLAG_WRITE) == 0
		&& avformat_write_header(file, NULL) >= 0, "the film's file");

	FILE* sums = fopen((path + ".framemd5").c_str(), "w");
	fprintf(sums, "#format: frame checksums\n");
	AVFrame* picture = av_frame_alloc();
	picture->width = width;
	picture->height = height;
	picture->format = AV_PIX_FMT_YUV420P;
	av_frame_get_buffer(picture, 0);
	AVPacket* packet = av_packet_alloc();
	for (int i = 0; i < kPictures; i++) {
		av_frame_make_writable(picture);
		std::vector<uint8_t> bytes;
		for (int plane = 0; plane < 3; plane++) {
			const int half = plane > 0 ? 2 : 1;
			for (int y = 0; y < height / half; y++) {
				for (int x = 0; x < width / half; x++) {
					picture->data[plane][y * picture->linesize[plane] + x]
						= 40 + (x * 3 + y * 5 + i * 7 + plane * 31) % 160;
				}
			}
		}
		for (int y = 0; y < height; y++) {
			const uint8_t* line = picture->data[0] + y * picture->linesize[0];
			bytes.insert(bytes.end(), line, line + width);
		}
		for (int y = 0; y < height / 2; y++) {
			for (int x = 0; x < width / 2; x++) {
				bytes.push_back(picture->data[1][y * picture->linesize[1] + x]);
				bytes.push_back(picture->data[2][y * picture->linesize[2] + x]);
			}
		}
		if (i == wrongSum)
			bytes[0]++;
		uint8_t sum[16];
		av_md5_sum(sum, bytes.data(), bytes.size());
		fprintf(sums, "0, %d, %d, 1, %zu, ", i, i, bytes.size());
		for (uint8_t byte : sum)
			fprintf(sums, "%02x", byte);
		fprintf(sums, "\n");

		picture->pts = i;
		avcodec_send_frame(encoder, picture);
		check(write_packets(encoder, file, packet) == AVERROR(EAGAIN), "a packet");
	}
	avcodec_send_frame(encoder, NULL);
	check(write_packets(encoder, file, packet) == AVERROR_EOF, "the last packet");
	av_write_trailer(file);
	avio_closep(&file->pb);
	avformat_free_context(file);
	av_packet_free(&packet);
	av_frame_free(&picture);
	avcodec_free_context(&encoder);
	fclose(sums);
}


/*!	What the test prints for these paths, and its exit code. */
static std::string
run(std::vector<std::string> paths, int* _code)
{
	fflush(stdout);
	const int screen = dup(STDOUT_FILENO);
	FILE* output = tmpfile();
	dup2(fileno(output), STDOUT_FILENO);
	std::vector<char*> arguments;
	for (std::string& path : paths)
		arguments.push_back(&path[0]);
	*_code = test_films(arguments.data(), arguments.size());
	fflush(stdout);
	dup2(screen, STDOUT_FILENO);
	close(screen);

	std::string text;
	rewind(output);
	char part[512];
	while (fgets(part, sizeof(part), output) != NULL)
		text += part;
	fclose(output);
	return text;
}


static void
expect(const char* what, const std::vector<std::string>& paths, int code,
	const std::vector<std::string>& lines)
{
	int got;
	const std::string text = run(paths, &got);
	bool good = got == code;
	for (const std::string& line : lines)
		good &= text.find("video-test: " + line) != std::string::npos;
	if (!good)
		printf("FAIL %s: exit %d\n%s", what, got, text.c_str());
	else
		printf("ok films: %s\n", what);
	sFailed += !good;
}


/*!	One other sample in each plane has to be found, and nothing outside of the
	picture.
*/
static void
test_difference()
{
	AVFrame* pictures[2];
	for (AVFrame*& picture : pictures) {
		picture = av_frame_alloc();
		picture->width = 34;
		picture->height = 18;
		picture->format = AV_PIX_FMT_NV12;
		av_frame_get_buffer(picture, 64);
		memset(picture->data[0], 50, picture->linesize[0] * 18);
		memset(picture->data[1], 60, picture->linesize[1] * 9);
	}
	AVFrame* card = pictures[0];
	const AVFrame* processor = pictures[1];
	card->data[0][34] = 1;
	card->data[1][34] = 1;
	check(difference(card, processor).empty(), "what is beside the picture counts");
	card->data[0][17 * card->linesize[0] + 33] = 1;
	check(difference(card, processor) == "plane 0: 1 of 18 lines from line 17", "plane 0");
	card->data[1][8 * card->linesize[1] + 33] = 1;
	check(difference(card, processor)
		== "plane 0: 1 of 18 lines from line 17, plane 1: 1 of 9 lines from line 8", "plane 1");
	card->width = 32;
	check(difference(card, processor) == "32x18 and not 34x18", "the size");
	av_frame_free(&pictures[0]);
	av_frame_free(&pictures[1]);
}


int
main(int argc, char** argv)
{
	if (argc > 1)
		return test_films(argv + 1, argc - 1);

	test_difference();
	if (LIBAVUTIL_VERSION_MAJOR < 60) {
		printf("ok films: left out, the add-on uses Vulkan from FFmpeg 8 on\n");
		return sFailed != 0;
	}

	char folder[] = "/tmp/r5-films-XXXXXX";
	if (mkdtemp(folder) == NULL)
		return 1;
	const std::string base = std::string(folder) + "/";
	const std::string good = base + "a-good.mkv";
	const std::string engine = base + "b-engine.mkv";
	const std::string wrong = base + "wrong.mkv";
	make_film(good, AV_CODEC_ID_FFV1, -1);
	make_film(engine, AV_CODEC_ID_MPEG4, -1);
	make_film(wrong, AV_CODEC_ID_FFV1, 4);

	expect("the card is right", {good}, kExitGood, {
		"a-good.mkv: 12 of 12 pictures the same, and the checksums are right\n",
		"1 films the same, 0 wrong, 0 not decoded by the graphics card\n"});
	expect("another checksum", {wrong}, kExitFailed, {
		"FAIL wrong.mkv: the processor has 11 of 12 checksums right, in 12 pictures\n",
		"0 films the same, 1 wrong, 0 not decoded by the graphics card\n"});
	expect("a folder", {folder}, kExitFailed, {"device \"", "a-good.mkv: 12 of 12"});

	unlink((engine + ".framemd5").c_str());
	expect("not for the card", {engine}, kExitNoEngine, {
		"b-engine.mkv: not decoded by the graphics card, no checksums to compare with\n",
		"0 films the same, 0 wrong, 1 not decoded by the graphics card\n"});
	expect("no film", {base + "none.mkv"}, kExitFailed, {"FAIL none.mkv: the processor: "});

	gShim.loseAfter = 6;
	expect("the card stops halfway", {good}, kExitFailed, {
		"FAIL a-good.mkv: ", "0 films the same, 1 wrong, 0 not decoded by the graphics card\n"});
	gShim.loseAfter = -1;
	expect("a new device after that", {good}, kExitGood, {"a-good.mkv: 12 of 12 pictures the same"});

	for (const std::string& film : {good, engine, wrong}) {
		unlink(film.c_str());
		unlink((film + ".framemd5").c_str());
	}
	rmdir(folder);
	check(gShimErrors == 0, "Vulkan was used in a wrong way");
	return sFailed != 0;
}
