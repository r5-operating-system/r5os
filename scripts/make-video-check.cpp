/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Writes VideoCheckFilms.h of the FFmpeg add-on: the very short films that a
 * graphics card has to decode right before R5 uses it for a format, with the
 * checksum of each picture as the processor decodes it. The pictures come from
 * FFmpeg's own test source, so no licence comes with them.
 *
 * scripts/make-video-check.sh builds and runs it.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

extern "C" {
	#include <libavcodec/avcodec.h>
	#include <libavfilter/avfilter.h>
	#include <libavfilter/buffersink.h>
	#include <libavutil/opt.h>
}

#include "VideoCheck.h"

// 180 lines are no whole number of blocks in any format, so the card has to cut
// off the rest right.
static const int kWidth = 320;
static const int kHeight = 180;
static const int kPictures = 12;

struct format {
	const char*		name;
	AVCodecID		codec;
	const char*		id;
	const char*		encoder;
	const char*		decoder;
	int				bits;
	const char*		extension;
	const char*		options;
};

// References to later pictures, two key frames and pictures that are never
// shown (VP9, AV1) are in them. No film grain: no card does that yet.
static const format kFormats[] = {
	{"H264", AV_CODEC_ID_H264, "AV_CODEC_ID_H264", "libx264", "h264", 8, "h264",
		"preset=slow:profile=high:crf=30:g=8:bf=3:refs=3:threads=1:x264-params=slices=2"},
	{"H265", AV_CODEC_ID_HEVC, "AV_CODEC_ID_HEVC", "libx265", "hevc", 8, "h265",
		"preset=medium:profile=main:crf=32:g=8:"
		"x265-params=log-level=none\\:pools=none\\:frame-threads=1\\:info=0"},
	{"H26510", AV_CODEC_ID_HEVC, "AV_CODEC_ID_HEVC", "libx265", "hevc", 10, "h265",
		"preset=medium:profile=main10:crf=32:g=8:"
		"x265-params=log-level=none\\:pools=none\\:frame-threads=1\\:info=0"},
	{"VP9", AV_CODEC_ID_VP9, "AV_CODEC_ID_VP9", "libvpx-vp9", "vp9", 8, "vp9",
		"profile=0:crf=40:b=0:g=8:lag-in-frames=8:auto-alt-ref=1:deadline=good:cpu-used=2:threads=1"},
	{"VP910", AV_CODEC_ID_VP9, "AV_CODEC_ID_VP9", "libvpx-vp9", "vp9", 10, "vp9",
		"profile=2:crf=40:b=0:g=8:lag-in-frames=8:auto-alt-ref=1:deadline=good:cpu-used=2:threads=1"},
	{"AV1", AV_CODEC_ID_AV1, "AV_CODEC_ID_AV1", "libaom-av1", "libaom-av1", 8, "av1",
		"crf=42:b=0:g=8:lag-in-frames=8:cpu-used=3:threads=1"},
	{"AV110", AV_CODEC_ID_AV1, "AV_CODEC_ID_AV1", "libaom-av1", "libaom-av1", 10, "av1",
		"crf=42:b=0:g=8:lag-in-frames=8:cpu-used=3:threads=1"},
};


static void
must(bool good, const char* what)
{
	if (!good) {
		fprintf(stderr, "make-video-check: %s\n", what);
		exit(1);
	}
}


/*!	x264 writes its name and options in the first packet, as a note (SEI, type 6)
	between two start codes. No decoder needs it.
*/
static void
remove_note(AVPacket* packet)
{
	const uint8_t start[] = {0, 0, 1};
	uint8_t* const end = packet->data + packet->size;
	uint8_t* unit = std::search(packet->data, end, start, start + 3);
	while (unit < end) {
		uint8_t* next = std::search(unit + 3, end, start, start + 3);
		if (next == end || (unit[3] & 0x1f) != 6) {
			unit = next;
			continue;
		}
		memmove(unit, next, end - next);
		packet->size -= next - unit;
		return;
	}
}


static void
print_bytes(const uint8_t* bytes, size_t count)
{
	for (size_t i = 0; i < count; i++)
		printf("%s0x%02x,%s", i % 12 == 0 ? "\t" : " ", bytes[i],
			i % 12 == 11 || i + 1 == count ? "\n" : "");
}


static void
make(const format& format)
{
	// the pictures
	AVFilterGraph* graph = avfilter_graph_alloc();
	AVFilterContext* source;
	AVFilterContext* layout;
	AVFilterContext* sink;
	const std::string size = "size=" + std::to_string(kWidth) + "x"
		+ std::to_string(kHeight) + ":rate=25";
	must(avfilter_graph_create_filter(&source, avfilter_get_by_name("testsrc2"), "in",
			size.c_str(), NULL, graph) >= 0
		&& avfilter_graph_create_filter(&layout, avfilter_get_by_name("format"), "layout",
			format.bits == 10 ? "yuv420p10le" : "yuv420p", NULL, graph) >= 0
		&& avfilter_graph_create_filter(&sink, avfilter_get_by_name("buffersink"), "out", NULL,
			NULL, graph) >= 0
		&& avfilter_link(source, 0, layout, 0) == 0 && avfilter_link(layout, 0, sink, 0) == 0
		&& avfilter_graph_config(graph, NULL) >= 0, "no test pictures");

	const AVCodec* coder = avcodec_find_encoder_by_name(format.encoder);
	must(coder != NULL, format.encoder);
	AVCodecContext* encoder = avcodec_alloc_context3(coder);
	encoder->width = kWidth;
	encoder->height = kHeight;
	encoder->pix_fmt = format.bits == 10 ? AV_PIX_FMT_YUV420P10LE : AV_PIX_FMT_YUV420P;
	encoder->time_base = {1, 25};
	encoder->framerate = {25, 1};
	encoder->flags |= AV_CODEC_FLAG_BITEXACT;
	must(av_set_options_string(encoder, format.options, "=", ":") >= 0
		&& avcodec_open2(encoder, coder, NULL) == 0, format.options);

	const AVCodec* found = avcodec_find_decoder_by_name(format.decoder);
	must(found != NULL, format.decoder);
	AVCodecContext* decoder = avcodec_alloc_context3(found);
	decoder->thread_count = 1;
	decoder->err_recognition |= AV_EF_EXPLODE;
	must(avcodec_open2(decoder, found, NULL) == 0, "the decoder");

	AVFrame* picture = av_frame_alloc();
	AVPacket* packet = av_packet_alloc();
	std::vector<uint8_t> bytes;
	std::vector<int> sizes;
	std::vector<uint8_t> sums;
	for (int i = 0; i <= kPictures; i++) {
		if (i < kPictures) {
			must(av_buffersink_get_frame(sink, picture) >= 0, "a picture");
			picture->pts = i;
			picture->pict_type = AV_PICTURE_TYPE_NONE;
		}
		must(avcodec_send_frame(encoder, i < kPictures ? picture : NULL) == 0, "the encoder");
		av_frame_unref(picture);
		int error;
		while ((error = avcodec_receive_packet(encoder, packet)) == 0) {
			if (format.codec == AV_CODEC_ID_H264)
				remove_note(packet);
			bytes.insert(bytes.end(), packet->data, packet->data + packet->size);
			sizes.push_back(packet->size);
			must(avcodec_send_packet(decoder, packet) == 0, "a packet");
			av_packet_unref(packet);
			while (avcodec_receive_frame(decoder, picture) == 0) {
				sums.resize(sums.size() + 16);
				must(VideoCheck::Checksum(picture, &sums[sums.size() - 16]), "a checksum");
			}
		}
		must(error == (i < kPictures ? AVERROR(EAGAIN) : AVERROR_EOF), "a packet");
	}
	avcodec_send_packet(decoder, NULL);
	while (avcodec_receive_frame(decoder, picture) == 0) {
		sums.resize(sums.size() + 16);
		must(VideoCheck::Checksum(picture, &sums[sums.size() - 16]), "a checksum");
	}
	must(sums.size() == 16 * kPictures, "not all pictures come back");
	fprintf(stderr, "%s %d bit: %zu bytes, %zu packets\n", avcodec_get_name(format.codec),
		format.bits, bytes.size(), sizes.size());

	printf("\n\nstatic const uint8 k%sPackets[] = {\n", format.name);
	print_bytes(bytes.data(), bytes.size());
	printf("};\n\nstatic const int32 k%sSizes[] = {\n\t", format.name);
	for (size_t i = 0; i < sizes.size(); i++)
		printf("%d%s", sizes[i], i + 1 < sizes.size() ? ", " : "\n");
	printf("};\n\nstatic const uint8 k%sChecksums[][16] = {\n", format.name);
	for (size_t i = 0; i < sums.size(); i += 16) {
		printf("\t{");
		for (int j = 0; j < 16; j++)
			printf("%s0x%02x%s", j == 8 ? "\t\t" : "", sums[i + j],
				j == 7 ? ",\n" : j < 15 ? ", " : "},\n");
	}
	printf("};\n");

	av_packet_free(&packet);
	av_frame_free(&picture);
	avcodec_free_context(&decoder);
	avcodec_free_context(&encoder);
	avfilter_graph_free(&graph);
}


int
main()
{
	av_log_set_level(AV_LOG_ERROR);
	printf("/*\n * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors\n"
		" * SPDX-License-Identifier: MIT\n *\n"
		" * Written by scripts/make-video-check.sh. Do not change it by hand.\n */\n"
		"#ifndef VIDEO_CHECK_FILMS_H\n#define VIDEO_CHECK_FILMS_H\n");
	for (const format& format : kFormats)
		make(format);
	printf("\n\nstatic const video_check_film kVideoCheckFilms[] = {\n");
	for (const format& format : kFormats) {
		printf("\t{%s, %d, \"VK_KHR_video_decode_%s\", %d, %d, NULL, 0,\n"
			"\t\tk%sPackets, k%sSizes,\n\t\tsizeof(k%sSizes) / sizeof(int32), k%sChecksums, %d},\n",
			format.id, format.bits, format.extension, kWidth, kHeight,
			format.name, format.name, format.name, format.name, kPictures);
	}
	printf("};\n\n\n#endif\t// VIDEO_CHECK_FILMS_H\n");
	return 0;
}
