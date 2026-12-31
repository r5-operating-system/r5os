/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Step V1 of docs/design/VIDEO-DECODE.md: the same film from the graphics card
 * and from the processor, picture by picture, before any change of colors. The
 * formats prescribe the exact result, so one other bit is a mistake.
 *
 * The card is used the way the player uses it: with HardwareVideo of the
 * FFmpeg add-on, on the device of the Graphics Kit. The player goes on with
 * the processor when the card fails. This test does not, it says so.
 */


#include "FilmTest.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <algorithm>
#include <string>
#include <vector>

#include <GPUDevice.h>

#include "HardwareVideo.h"

extern "C" {
	#include "avformat.h"
	#include "imgutils.h"
	// Haiku has an md5.h too.
	#include "libavutil/md5.h"
	#include "pixdesc.h"
	#include "swscale.h"
}

using BGraphicsKit::BGPUDevice;


enum film_result {
	FILM_SAME,
	FILM_WRONG,
	FILM_NOT_ON_CARD
};


static std::string
error_text(int error)
{
	char text[AV_ERROR_MAX_STRING_SIZE];
	av_strerror(error, text, sizeof(text));
	return text;
}


// #pragma mark - Film


/*!	The pictures of a film in the order of the screen, from one decoder. */
class Film {
public:
								Film();
								~Film();

			// Without a device the processor decodes.
			int					Open(const char* path, AVBufferRef* device);
			// The next picture in memory of the processor, AVERROR_EOF after
			// the last one, or another error.
			int					Next(AVFrame*& _picture);
			// The driver does not have the format or the size.
			bool				IsRefused() const { return fRefused; }

private:
	static	AVPixelFormat		_ChooseFormat(AVCodecContext* context,
									const AVPixelFormat* formats);
			int					_SendPacket();

			AVFormatContext*	fFile;
			AVCodecContext*		fCodec;
			AVPacket*			fPacket;
			AVFrame*			fPicture;
			AVFrame*			fCopy;
			int					fTrack;
			bool				fRefused;
};


Film::Film()
	:
	fFile(NULL),
	fCodec(NULL),
	fPacket(av_packet_alloc()),
	fPicture(av_frame_alloc()),
	fCopy(av_frame_alloc()),
	fTrack(-1),
	fRefused(false)
{
}


Film::~Film()
{
	av_frame_free(&fCopy);
	av_frame_free(&fPicture);
	av_packet_free(&fPacket);
	avcodec_free_context(&fCodec);
	avformat_close_input(&fFile);
}


int
Film::Open(const char* path, AVBufferRef* device)
{
	if (fPacket == NULL || fPicture == NULL || fCopy == NULL)
		return AVERROR(ENOMEM);
	int error = avformat_open_input(&fFile, path, NULL, NULL);
	if (error == 0)
		error = avformat_find_stream_info(fFile, NULL);
	if (error < 0)
		return error;

	const AVCodec* decoder = NULL;
	fTrack = av_find_best_stream(fFile, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder,
		0);
	if (fTrack < 0)
		return fTrack;
	const AVCodecParameters* parameters = fFile->streams[fTrack]->codecpar;
	if (device != NULL) {
		// Also a format that FFmpeg decodes with shaders: who names the file
		// wants to know.
		hardware_video_settings settings = {};
		settings.testAnyCodec = true;
		decoder = HardwareVideo::FindDecoder(parameters->codec_id, settings);
		if (decoder == NULL) {
			fRefused = true;
			return AVERROR_DECODER_NOT_FOUND;
		}
	}

	fCodec = avcodec_alloc_context3(decoder);
	if (fCodec == NULL)
		return AVERROR(ENOMEM);
	error = avcodec_parameters_to_context(fCodec, parameters);
	if (error < 0)
		return error;
	fCodec->pkt_timebase = fFile->streams[fTrack]->time_base;
	// Without this FFmpeg hides some errors.
	fCodec->err_recognition |= AV_EF_EXPLODE;
	fCodec->thread_count = 0;
		// one for each processor
	if (device != NULL) {
		// as AVCodecDecoder::_TryHardware()
		fCodec->thread_count = 1;
		fCodec->hw_device_ctx = av_buffer_ref(device);
		if (fCodec->hw_device_ctx == NULL)
			return AVERROR(ENOMEM);
		fCodec->get_format = &_ChooseFormat;
		fCodec->opaque = this;
	}
	return avcodec_open2(fCodec, decoder, NULL);
}


int
Film::Next(AVFrame*& _picture)
{
	int error;
	while ((error = avcodec_receive_frame(fCodec, fPicture))
			== AVERROR(EAGAIN)) {
		error = _SendPacket();
		if (error != 0)
			return error;
	}
	if (error != 0)
		return error;

	_picture = fPicture;
	if (fPicture->format != AV_PIX_FMT_VULKAN) {
		// A picture of the processor would always be the same as itself.
		fRefused = fCodec->hw_device_ctx != NULL;
		return fRefused ? AVERROR(ENOSYS) : 0;
	}

	// as AVCodecDecoder::_CopyFromHardware()
	av_frame_unref(fCopy);
	error = av_hwframe_transfer_data(fCopy, fPicture, 0);
	if (error == 0)
		error = av_frame_copy_props(fCopy, fPicture);
	if (error == 0)
		error = av_frame_apply_cropping(fCopy, AV_FRAME_CROP_UNALIGNED);
	_picture = fCopy;
	return error;
}


/*!	FFmpeg asks again without Vulkan when the driver does not have the format
	or the size.
*/
AVPixelFormat
Film::_ChooseFormat(AVCodecContext* context, const AVPixelFormat* formats)
{
	for (int i = 0; formats[i] != AV_PIX_FMT_NONE; i++) {
		if (formats[i] == AV_PIX_FMT_VULKAN)
			return formats[i];
	}
	((Film*)context->opaque)->fRefused = true;
	return AV_PIX_FMT_NONE;
}


/*!	Gives the decoder the next packet, or the end of the film. */
int
Film::_SendPacket()
{
	int error;
	while ((error = av_read_frame(fFile, fPacket)) == 0) {
		if (fPacket->stream_index == fTrack)
			break;
		av_packet_unref(fPacket);
	}
	if (error != 0 && error != AVERROR_EOF)
		return error;
	error = avcodec_send_packet(fCodec, error == 0 ? fPacket : NULL);
	av_packet_unref(fPacket);
	return error;
}


// #pragma mark - pictures


/*!	The picture of the processor in the layout of the card's: the same samples,
	but with the two colors in one plane.
*/
class SameLayout {
public:
	SameLayout()
		:
		fPicture(av_frame_alloc()),
		fScaler(NULL)
	{
	}

	~SameLayout()
	{
		av_frame_free(&fPicture);
		sws_freeContext(fScaler);
	}

	int Convert(AVFrame*& picture, AVPixelFormat format)
	{
		if (picture->format == format)
			return 0;
		if (fPicture == NULL)
			return AVERROR(ENOMEM);
		if (fPicture->width != picture->width
			|| fPicture->height != picture->height
			|| fPicture->format != format) {
			av_frame_unref(fPicture);
			fPicture->width = picture->width;
			fPicture->height = picture->height;
			fPicture->format = format;
			int error = av_frame_get_buffer(fPicture, 0);
			if (error != 0)
				return error;
		}
		fScaler = sws_getCachedContext(fScaler, picture->width,
			picture->height, (AVPixelFormat)picture->format, picture->width,
			picture->height, format, SWS_BICUBIC, NULL, NULL, NULL);
		if (fScaler == NULL)
			return AVERROR(EINVAL);
		int lines = sws_scale(fScaler, picture->data, picture->linesize, 0,
			picture->height, fPicture->data, fPicture->linesize);
		if (lines != picture->height)
			return AVERROR_EXTERNAL;
		picture = fPicture;
		return 0;
	}

private:
	AVFrame*	fPicture;
	SwsContext*	fScaler;
};


/*!	The layout of the checksums: what a graphics card gives. */
static AVPixelFormat
checksum_layout(int format)
{
	switch (format) {
		case AV_PIX_FMT_YUV420P:
			return AV_PIX_FMT_NV12;
		case AV_PIX_FMT_YUV420P10LE:
			return AV_PIX_FMT_P010LE;
		default:
			return (AVPixelFormat)format;
	}
}


/*!	As "ffmpeg -f framemd5" writes it. */
static std::string
checksum(const AVFrame* picture)
{
	AVPixelFormat format = (AVPixelFormat)picture->format;
	int size = av_image_get_buffer_size(format, picture->width,
		picture->height, 1);
	if (size < 0)
		return "";
	std::vector<uint8_t> bytes(size);
	av_image_copy_to_buffer(bytes.data(), size, picture->data,
		picture->linesize, format, picture->width, picture->height, 1);
	uint8_t sum[16];
	av_md5_sum(sum, bytes.data(), size);
	std::string text;
	for (size_t i = 0; i < sizeof(sum); i++) {
		char digits[3];
		snprintf(digits, sizeof(digits), "%02x", sum[i]);
		text += digits;
	}
	return text;
}


/*!	Says where two pictures of one layout are not the same. Empty when they
	are.
*/
static std::string
difference(const AVFrame* card, const AVFrame* processor)
{
	if (card->width != processor->width || card->height != processor->height) {
		char text[80];
		snprintf(text, sizeof(text), "%dx%d and not %dx%d", card->width,
			card->height, processor->width, processor->height);
		return text;
	}
	const AVPixelFormat format = (AVPixelFormat)card->format;
	const AVPixFmtDescriptor* info = av_pix_fmt_desc_get(format);
	const int planes = av_pix_fmt_count_planes(format);
	std::string text;
	for (int plane = 0; plane < planes; plane++) {
		const int bytes = av_image_get_linesize(format, card->width, plane);
		const int shift = plane == 1 || plane == 2 ? info->log2_chroma_h : 0;
		const int lines = AV_CEIL_RSHIFT(card->height, shift);
		int first = -1;
		int wrong = 0;
		for (int y = 0; y < lines; y++) {
			if (memcmp(card->data[plane] + y * card->linesize[plane],
					processor->data[plane] + y * processor->linesize[plane],
					bytes) != 0) {
				if (first < 0)
					first = y;
				wrong++;
			}
		}
		if (wrong > 0) {
			char part[80];
			snprintf(part, sizeof(part), "%splane %d: %d of %d lines from "
				"line %d", text.empty() ? "" : ", ", plane, wrong, lines,
				first);
			text += part;
		}
	}
	return text;
}


/*!	The checksums in the file that make-video-tests.sh puts next to a film:
	the last field of each line without "#".
*/
static std::vector<std::string>
read_checksums(const std::string& path)
{
	std::vector<std::string> sums;
	FILE* file = fopen(path.c_str(), "r");
	if (file == NULL)
		return sums;
	char line[512];
	while (fgets(line, sizeof(line), file) != NULL) {
		line[strcspn(line, "\r\n")] = '\0';
		const char* last = strrchr(line, ',');
		if (line[0] != '#' && last != NULL)
			sums.push_back(last + 1 + strspn(last + 1, " "));
	}
	fclose(file);
	return sums;
}


// #pragma mark - test


static film_result
test_film(const std::string& path, AVBufferRef* device)
{
	const size_t slash = path.rfind('/');
	const std::string name = slash == std::string::npos
		? path : path.substr(slash + 1);
	const std::vector<std::string> sums = read_checksums(path + ".framemd5");

	Film processor;
	int error = processor.Open(path.c_str(), NULL);
	if (error < 0) {
		printf("video-test: FAIL %s: the processor: %s\n", name.c_str(),
			error_text(error).c_str());
		return FILM_WRONG;
	}
	Film card;
	int cardError = card.Open(path.c_str(), device);

	SameLayout forCard;
	SameLayout forChecksum;
	size_t pictures = 0;
	size_t cardPictures = 0;
	size_t same = 0;
	size_t rightSums = 0;
	std::string firstWrong;
	while (true) {
		AVFrame* expected;
		error = processor.Next(expected);
		// After an error the card's decoder is left alone. After the last
		// picture of the processor the card has none either.
		AVFrame* picture;
		if (cardError == 0)
			cardError = card.Next(picture);
		if (cardError == 0)
			cardPictures++;
		if (error != 0)
			break;
		pictures++;

		if (cardError == 0) {
			AVFrame* converted = expected;
			std::string wrong;
			int convertError = forCard.Convert(converted,
				(AVPixelFormat)picture->format);
			if (convertError != 0) {
				wrong = std::string("no comparison with ")
					+ av_get_pix_fmt_name((AVPixelFormat)picture->format);
			} else
				wrong = difference(picture, converted);
			if (wrong.empty())
				same++;
			else if (firstWrong.empty()) {
				firstWrong = "the first wrong one is "
					+ std::to_string(pictures) + ", " + wrong;
			}
		}
		if (pictures <= sums.size()
			&& forChecksum.Convert(expected,
				checksum_layout(expected->format)) == 0
			&& checksum(expected) == sums[pictures - 1]) {
			rightSums++;
		}
	}

	bool good = error == AVERROR_EOF && pictures > 0;
	if (error != AVERROR_EOF) {
		printf("video-test: FAIL %s: the processor stops after %zu pictures: "
			"%s\n", name.c_str(), pictures, error_text(error).c_str());
	} else if (pictures == 0)
		printf("video-test: FAIL %s: no pictures\n", name.c_str());
	if (!sums.empty() && (rightSums != sums.size() || pictures != rightSums)) {
		good = false;
		printf("video-test: FAIL %s: the processor has %zu of %zu checksums "
			"right, in %zu pictures\n", name.c_str(), rightSums, sums.size(),
			pictures);
	}
	const char* known = sums.empty() ? ", no checksums to compare with"
		: good ? ", and the checksums are right" : "";

	if (card.IsRefused() && cardPictures == 0) {
		printf("video-test: %s: not decoded by the graphics card%s\n",
			name.c_str(), known);
		return good ? FILM_NOT_ON_CARD : FILM_WRONG;
	}
	if (cardError != AVERROR_EOF || same != pictures
		|| cardPictures != pictures) {
		good = false;
		printf("video-test: FAIL %s: %zu of %zu pictures the same, %zu "
			"decoded", name.c_str(), same, pictures, cardPictures);
		if (!firstWrong.empty())
			printf("; %s", firstWrong.c_str());
		if (cardError != AVERROR_EOF && cardError != 0)
			printf("; the card stops: %s", error_text(cardError).c_str());
		printf("\n");
	} else {
		printf("video-test: %s: %zu of %zu pictures the same%s\n",
			name.c_str(), same, pictures, known);
	}
	return good ? FILM_SAME : FILM_WRONG;
}


static bool
is_film(const std::string& name)
{
	const size_t dot = name.rfind('.');
	const std::string end = dot == std::string::npos ? "" : name.substr(dot);
	return end == ".mp4" || end == ".webm" || end == ".mkv";
}


/*!	The films of a folder by name, or the path itself. */
static std::vector<std::string>
find_films(const char* path)
{
	std::vector<std::string> films;
	struct stat info;
	if (stat(path, &info) != 0 || !S_ISDIR(info.st_mode)) {
		films.push_back(path);
		return films;
	}
	DIR* folder = opendir(path);
	if (folder == NULL)
		return films;
	while (const dirent* entry = readdir(folder)) {
		if (is_film(entry->d_name))
			films.push_back(std::string(path) + "/" + entry->d_name);
	}
	closedir(folder);
	std::sort(films.begin(), films.end());
	return films;
}


int
test_films(char** paths, int count)
{
	av_log_set_level(AV_LOG_ERROR);

	std::vector<std::string> films;
	for (int i = 0; i < count; i++) {
		const std::vector<std::string> found = find_films(paths[i]);
		if (found.empty()) {
			printf("video-test: FAIL no films in %s\n", paths[i]);
			return kExitFailed;
		}
		films.insert(films.end(), found.begin(), found.end());
	}

	hardware_video_settings settings = {};
	settings.testAnyCodec = true;
	AVBufferRef* device = HardwareVideo::GetDevice(settings);
	if (device == NULL) {
		printf("video-test: FAIL no Vulkan device for FFmpeg\n");
		return kExitFailed;
	}
	{
		// the same device: a program has one
		BGPUDevice shared;
		if (shared.InitCheck() == B_OK) {
			printf("video-test: device \"%s\"%s\n", shared.Name(),
				shared.IsSoftware() ? ", the processor" : "");
		}
	}

	int results[3] = {};
	for (size_t i = 0; i < films.size(); i++) {
		results[test_film(films[i], device)]++;
		fflush(stdout);
	}
	HardwareVideo::PutDevice(device);

	printf("video-test: %d films the same, %d wrong, %d not decoded by the "
		"graphics card\n", results[FILM_SAME], results[FILM_WRONG],
		results[FILM_NOT_ON_CARD]);
	if (results[FILM_WRONG] > 0)
		return kExitFailed;
	return results[FILM_SAME] > 0 ? kExitGood : kExitNoEngine;
}
