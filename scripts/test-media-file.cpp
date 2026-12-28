/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Saves sound and pictures with the encoder and the writer of the FFmpeg
 * add-on, in the order of BMediaFile, and reads them back with its decoder.
 * Everything that went in must come out: the last samples and pictures
 * (issue #6276), with one thread and with eight (#6296). A track without a
 * usable format is refused, and does no harm to the others (#6295).
 *
 * test-media-encoder.sh builds and runs it with an FFmpeg for the host.
 */
#include "AVCodecDecoder.h"
#include "AVCodecEncoder.h"
#include "AVFormatWriter.h"
#include "Utilities.h"

#include <math.h>

#include <algorithm>
#include <vector>


static const uint32 kFloat = media_raw_audio_format::B_AUDIO_FLOAT;
static const uint32 kShort = media_raw_audio_format::B_AUDIO_SHORT;
static const int kWidth = 160;
static const int kHeight = 96;
static const int kPictures = 50;
static const int kChannels = 2;

int32 gHostThreads = 1;
std::map<std::string, std::string> gHostSettings;

const EncoderDescription gEncoderTable[] = {
	{{"", "aac", 0, AV_CODEC_ID_AAC}, 10},
	{{"", "ac3", 0, AV_CODEC_ID_AC3}, 10},
	{{"", "flac", 0, AV_CODEC_ID_FLAC}, 10},
	{{"", "pcm", 0, 0}, 1},
	{{"", "mjpeg", 0, AV_CODEC_ID_MJPEG}, 5},
	{{"", "mpeg1video", 0, AV_CODEC_ID_MPEG1VIDEO}, 10},
	{{"", "mpeg2video", 0, AV_CODEC_ID_MPEG2VIDEO}, 15},
	{{"", "mpeg4", 0, AV_CODEC_ID_MPEG4}, 10}
};
const size_t gEncoderCount = sizeof(gEncoderTable) / sizeof(gEncoderTable[0]);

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


AVCodecID
raw_audio_codec_id_for(const media_format& format)
{
	return format.u.raw_audio.format == kShort ? AV_CODEC_ID_PCM_S16LE : AV_CODEC_ID_PCM_F32LE;
}


// #pragma mark - a file in memory


class MemoryFile : public BPositionIO {
public:
	virtual ssize_t Write(const void* buffer, size_t size)
	{
		if (position + size > bytes.size())
			bytes.resize(position + size);
		memcpy(&bytes[position], buffer, size);
		position += size;
		return size;
	}

	virtual off_t Seek(off_t offset, int whence)
	{
		if (whence == SEEK_CUR)
			offset += position;
		else if (whence == SEEK_END)
			offset += bytes.size();
		if (offset < 0)
			return -1;
		return position = offset;
	}

	virtual status_t GetSize(off_t* _size) const
	{
		*_size = bytes.size();
		return B_OK;
	}

	static int Read(void* cookie, uint8_t* buffer, int size)
	{
		MemoryFile* file = (MemoryFile*)cookie;
		size = std::min<off_t>(size, file->bytes.size() - file->position);
		if (size <= 0)
			return AVERROR_EOF;
		memcpy(buffer, &file->bytes[file->position], size);
		file->position += size;
		return size;
	}

	static int64_t SeekTo(void* cookie, int64_t offset, int whence)
	{
		MemoryFile* file = (MemoryFile*)cookie;
		return whence == AVSEEK_SIZE ? file->bytes.size() : file->Seek(offset, whence);
	}

	std::vector<uint8>	bytes;
	off_t				position = 0;
};


// #pragma mark - saving


class SavingEncoder : public AVCodecEncoder {
public:
	SavingEncoder(const EncoderDescription& description)
		:
		AVCodecEncoder(description.codec_info.sub_id, description.bit_rate_scale)
	{
	}

	Writer*	writer = NULL;
	void*	cookie = NULL;
	int		lost = 0;
	int		chunks = 0;
};


status_t
Encoder::WriteChunk(const void* chunk, size_t size, media_encode_info* info)
{
	SavingEncoder* encoder = static_cast<SavingEncoder*>(this);
	encoder->chunks++;
	if (encoder->writer == NULL)
		return B_OK;
	status_t status = encoder->writer->WriteChunk(encoder->cookie, chunk, size, info);
	encoder->lost += status != B_OK;
	return status;
}


static const EncoderDescription&
encoder_named(const char* name)
{
	for (const EncoderDescription& description : gEncoderTable) {
		if (strcmp(description.codec_info.short_name, name) == 0)
			return description;
	}
	abort();
}


static media_format
sound_format(float rate, uint32 sampleFormat)
{
	media_format format = {};
	format.type = B_MEDIA_RAW_AUDIO;
	format.u.raw_audio.frame_rate = rate;
	format.u.raw_audio.channel_count = kChannels;
	format.u.raw_audio.format = sampleFormat;
	format.u.raw_audio.byte_order = B_MEDIA_LITTLE_ENDIAN;
	return format;
}


static media_format
picture_format(float rate)
{
	media_format format = {};
	format.type = B_MEDIA_RAW_VIDEO;
	format.u.raw_video.field_rate = rate;
	format.u.raw_video.pixel_width_aspect = 1;
	format.u.raw_video.pixel_height_aspect = 1;
	format.u.raw_video.display = {B_RGB32, kWidth, kHeight, kWidth * 4};
	return format;
}


static double
sample_at(int64 frame, int channel, float rate)
{
	return 0.5 * sin(frame * 2 * M_PI * (channel == 0 ? 440 : 660) / rate);
}


static uint8
gray_at(int picture)
{
	return 20 + picture * 4;
}


static std::vector<uint8>
make_sound(const media_format& format, int64 first, int frames)
{
	std::vector<uint8> bytes(
		frames * kChannels * (format.u.raw_audio.format & media_raw_audio_format::B_AUDIO_SIZE_MASK));
	for (int i = 0; i < frames * kChannels; i++) {
		double sample = sample_at(first + i / kChannels, i % kChannels,
			format.u.raw_audio.frame_rate);
		if (format.u.raw_audio.format == kFloat)
			((float*)bytes.data())[i] = sample;
		else
			((int16*)bytes.data())[i] = sample * 32767;
	}
	return bytes;
}


/*!	Saves one track. With a pause the program calls BMediaTrack::Flush() halfway,
	and goes on.
*/
static void
save(MemoryFile& file, const char* container, const char* codec, media_format format,
	int64 frames, bool pause, const std::string& name)
{
	AVFormatWriter writer;
	writer.fTarget = &file;
	media_file_format fileFormat = {};
	strcpy(fileFormat.short_name, container);
	if (writer.Init(&fileFormat) != B_OK) {
		printf("FAIL this FFmpeg does not write %s\n", container);
		exit(1);
	}

	// refused, and the file must not notice
	void* cookie;
	media_format bad = sound_format(0, kFloat);
	check(writer.AllocateCookie(&cookie, &bad, &encoder_named("pcm").codec_info) != B_OK,
		name + ": sound without a rate is taken");
	bad = picture_format(0);
	check(writer.AllocateCookie(&cookie, &bad, &encoder_named("mjpeg").codec_info) != B_OK,
		name + ": a picture without a rate is taken");

	const EncoderDescription& description = encoder_named(codec);
	SavingEncoder encoder(description);
	encoder.writer = &writer;
	check(writer.Flush() != B_OK, name + ": Flush() before the header");
	check(writer.AllocateCookie(&encoder.cookie, &format, &description.codec_info) == B_OK,
		name + ": the track");
	check(encoder.SetUp(&format) == B_OK, name + ": the encoder");
	check(writer.CommitHeader() == B_OK, name + ": the header");

	const bool sound = format.type == B_MEDIA_RAW_AUDIO;
	int refused = 0;
	for (int64 done = 0; done < frames;) {
		int count = sound ? std::min<int64>(1000, frames - done) : 1;
		std::vector<uint8> data = sound ? make_sound(format, done, count)
			: std::vector<uint8>(kWidth * kHeight * 4, gray_at(done));
		media_encode_info info;
		refused += encoder.Encode(data.data(), count, &info) != B_OK;
		if (pause && done < frames / 2 && done + count >= frames / 2) {
			check(encoder.Flush() == B_OK && writer.Flush() == B_OK, name + ": Flush() halfway");
		}
		done += count;
	}
	check(refused == 0, name + ": " + std::to_string(refused) + " calls refused");

	// as BMediaFile::CloseFile() does it
	check(encoder.Flush() == B_OK, name + ": Flush() at the end");
	check(writer.Close() == B_OK, name + ": Close()");
	check(encoder.lost == 0, name + ": " + std::to_string(encoder.lost) + " chunks lost");

	// a complete file stays as it is
	std::vector<uint8> bytes = file.bytes;
	media_encode_info info;
	check(writer.Close() != B_OK, name + ": closed twice");
	check(writer.WriteChunk(encoder.cookie, "late", 4, &info) != B_OK, name + ": a late chunk");
	check(encoder.Flush() == B_OK, name + ": Flush() after the end");
	check(file.bytes == bytes, name + ": the file changed after Close()");
	writer.FreeCookie(encoder.cookie);
}


// #pragma mark - reading


class ReadingDecoder : public AVCodecDecoder {
public:
	ReadingDecoder(MemoryFile& file)
	{
		file.position = 0;
		context = avformat_alloc_context();
		context->pb = avio_alloc_context((uint8_t*)av_malloc(4096), 4096, 0, &file,
			MemoryFile::Read, NULL, MemoryFile::SeekTo);
		if (avformat_open_input(&context, NULL, NULL, NULL) < 0
			|| avformat_find_stream_info(context, NULL) < 0 || context->nb_streams != 1) {
			printf("FAIL the file cannot be read\n");
			exit(1);
		}
		stream = context->streams[0];
		AVCodecParameters* parameters = stream->codecpar;

		format = {};
		format.codec = parameters->codec_id;
		if (parameters->codec_type == AVMEDIA_TYPE_AUDIO) {
			format.type = B_MEDIA_ENCODED_AUDIO;
			format.u.encoded_audio.output.frame_rate = parameters->sample_rate;
			format.u.encoded_audio.output.channel_count = parameters->ch_layout.nb_channels;
			format.u.encoded_audio.output.buffer_size = parameters->block_align;
			format.u.encoded_audio.bit_rate = parameters->bit_rate;
		} else {
			format.type = B_MEDIA_ENCODED_VIDEO;
			format.u.encoded_video.output.display.line_width = parameters->width;
			format.u.encoded_video.output.display.line_count = parameters->height;
			format.u.encoded_video.output.field_rate = av_q2d(stream->r_frame_rate);
		}
		check(Setup(&format, parameters->extradata, parameters->extradata_size) == B_OK,
			"Setup()");
	}

	~ReadingDecoder()
	{
		AVIOContext* io = context->pb;
		av_packet_free(&packet);
		avformat_close_input(&context);
		av_freep(&io->buffer);
		avio_context_free(&io);
	}

	void ToStart()
	{
		check(av_seek_frame(context, 0, INT64_MIN / 2, AVSEEK_FLAG_BACKWARD) >= 0
			|| av_seek_frame(context, 0, 0, AVSEEK_FLAG_BACKWARD) >= 0, "seek");
		SeekedTo(0, 0);
	}

	AVFormatContext*	context;
	AVStream*			stream;
	AVPacket*			packet = av_packet_alloc();
	media_format		format;
	bool				empty = false;
	bool				oneByOne = false;
		// one chunk and then the end, as BMediaBufferDecoder
	bool				given = false;
	bool				ended = false;
	bool				withoutTimes = false;
};


status_t
Decoder::GetNextChunk(const void** _chunk, size_t* _size, media_header* header)
{
	// as AVFormatReader does it
	ReadingDecoder* decoder = static_cast<ReadingDecoder*>(this);
	AVPacket* packet = decoder->packet;
	av_packet_unref(packet);
	if (decoder->oneByOne && decoder->given)
		return B_LAST_BUFFER_ERROR;
	decoder->given = true;
	if (decoder->empty || av_read_frame(decoder->context, packet) < 0) {
		decoder->ended = true;
		return B_LAST_BUFFER_ERROR;
	}

	const AVRational microseconds = av_make_q(1, 1000000);
	*header = {};
	header->user_data_type = AVPACKET_USER_DATA_TYPE;
	avpacket_user_data* data = (avpacket_user_data*)header->user_data;
	data->pts = packet->pts == AV_NOPTS_VALUE ? AV_NOPTS_VALUE
		: av_rescale_q(packet->pts, decoder->stream->time_base, microseconds);
	data->dts = packet->dts == AV_NOPTS_VALUE ? AV_NOPTS_VALUE
		: av_rescale_q(packet->dts, decoder->stream->time_base, microseconds);
	if (decoder->withoutTimes)
		data->pts = data->dts = AV_NOPTS_VALUE;
	data->flags = packet->flags;
	header->start_time = data->pts;
	*_chunk = packet->data;
	*_size = packet->size;
	return B_OK;
}


/*!	Reads the rest of a sound track. */
static std::vector<uint8>
read_sound(ReadingDecoder& decoder, const media_format& format, bigtime_t tolerance,
	const std::string& name)
{
	std::vector<uint8> sound;
	std::vector<uint8> buffer(format.u.raw_audio.buffer_size);
	const int frameSize = kChannels
		* (format.u.raw_audio.format & media_raw_audio_format::B_AUDIO_SIZE_MASK);
	bigtime_t first = 0;
	int late = 0;
	while (true) {
		int64 count = 0;
		media_header header = {};
		status_t status = decoder.Decode(buffer.data(), &count, &header, NULL);
		if (status != B_OK) {
			check(status == B_LAST_BUFFER_ERROR, name + ": the end is another error");
			break;
		}
		if (sound.empty())
			first = header.start_time;
		bigtime_t expected = first
			+ sound.size() / frameSize * 1000000 / format.u.raw_audio.frame_rate;
		late += llabs(header.start_time - expected) > tolerance;
		sound.insert(sound.end(), buffer.begin(), buffer.begin() + count * frameSize);
	}
	check(late == 0, name + ": " + std::to_string(late) + " buffers have a wrong time");

	int64 count = 0;
	media_header header = {};
	check(decoder.Decode(buffer.data(), &count, &header, NULL) == B_LAST_BUFFER_ERROR,
		name + ": after the end");
	return sound;
}


static void
test_sound(const char* container, const char* codec, float rate, uint32 sampleFormat,
	bool lossless, bool pause)
{
	std::string name = std::string(container) + " " + codec + (pause ? ", with a pause" : "");
	const int64 frames = rate * 2 + 777;
	media_format input = sound_format(rate, sampleFormat);
	MemoryFile file;
	save(file, container, codec, input, frames, pause, name);
	std::vector<uint8> expected = make_sound(input, 0, frames);
	// At a pause a codec with loss fills its frame with silence.
	const bigtime_t tolerance = pause && !lossless ? 40000 : 2000;

	for (int threads : {1, 8}) {
		gHostThreads = threads;
		std::string now = name + ", " + std::to_string(threads) + " threads";
		ReadingDecoder decoder(file);
		media_format format = {};
		check(decoder.NegotiateOutputFormat(&format) == B_OK, now + ": the format");
		// a program may ask again, for a larger buffer
		format.u.raw_audio.buffer_size *= 7;
		check(decoder.NegotiateOutputFormat(&format) == B_OK, now + ": the format, again");

		for (int round = 0; round < 2; round++) {
			std::vector<uint8> sound = read_sound(decoder, format, tolerance, now);
			size_t frameSize = kChannels
				* (format.u.raw_audio.format & media_raw_audio_format::B_AUDIO_SIZE_MASK);
			int64 count = sound.size() / frameSize;
			if (round == 0)
				printf("%s: %" PRId64 " of %" PRId64 " samples\n", now.c_str(), count, frames);
			if (lossless) {
				check(sound == expected, now + ": the sound is not the same");
			} else {
				// The codec adds some at the start and at the end.
				check(count >= frames && count < frames + 5000, now + ": the length");
				double sum = 0;
				for (int64 i = frames - 400; i < std::min(frames, count); i++)
					sum += pow(((float*)sound.data())[i * kChannels], 2);
				check(sqrt(sum / 400) > 0.25, now + ": the end is silent");
			}
			decoder.ToStart();
		}
	}
}


static void
test_pictures(const char* container, const char* codec, float rate, bool pause)
{
	char title[100];
	snprintf(title, sizeof(title), "%s %s at %g%s", container, codec, rate,
		pause ? ", with a pause" : "");
	std::string name = title;
	MemoryFile file;
	save(file, container, codec, picture_format(rate), kPictures, pause, name);

	for (int threads : {1, 8}) {
		gHostThreads = threads;
		std::string now = name + ", " + std::to_string(threads) + " threads";
		ReadingDecoder decoder(file);
		media_format format = {};
		check(decoder.NegotiateOutputFormat(&format) == B_OK, now + ": the format");
		check(decoder.NegotiateOutputFormat(&format) == B_OK, now + ": the format, again");
		// FFmpeg guesses 120 for a file with 119.88
		check(fabs(format.u.raw_video.field_rate - rate) < (rate > 100 ? 0.3 : 0.01), now + ": the rate is "
			+ std::to_string(format.u.raw_video.field_rate));

		std::vector<uint8> picture(format.u.raw_video.display.bytes_per_row * kHeight);
		int count = 0;
		int wrong = 0;
		int late = 0;
		bigtime_t first = 0;
		while (true) {
			int64 got = 0;
			media_header header = {};
			if (decoder.Decode(picture.data(), &got, &header, NULL) != B_OK)
				break;
			if (count == 0)
				first = header.start_time;
			int gray = picture[(kHeight / 2 * kWidth + kWidth / 2) * 4];
			wrong += abs(gray - gray_at(count)) > 3;
			late += llabs(header.start_time - first - (bigtime_t)(count * 1000000.0 / rate)) > 1500;
			count++;
		}
		printf("%s: %d of %d pictures, %d wrong, %d with a wrong time\n", now.c_str(), count,
			kPictures, wrong, late);
		check(count == kPictures && wrong == 0 && late == 0, now);
	}
}


/*!	Chunks that come one by one, each with an end after it, as
	BMediaBufferDecoder gives them. A program must get the same as from a track.
*/
static void
test_one_by_one(const char* container, const char* codec, media_format input)
{
	const bool isSound = input.type == B_MEDIA_RAW_AUDIO;
	std::string name = std::string("one by one, ") + codec;
	MemoryFile file;
	save(file, container, codec, input, isSound ? 96777 : kPictures, false, name);
	for (int threads : {1, 8}) {
		gHostThreads = threads;
		std::vector<uint8> result[2];
		for (bool oneByOne : {false, true}) {
			ReadingDecoder decoder(file);
			decoder.oneByOne = oneByOne;
			media_format format = {};
			while (decoder.NegotiateOutputFormat(&format) != B_OK) {
				if (!oneByOne || decoder.ended) {
					check(false, name + ": the format");
					return;
				}
				decoder.given = false;
			}
			const size_t frameSize = isSound ? kChannels * (format.u.raw_audio.format
					& media_raw_audio_format::B_AUDIO_SIZE_MASK) : kWidth * kHeight * 4;
			std::vector<uint8> buffer(isSound ? format.u.raw_audio.buffer_size : frameSize);
			while (true) {
				int64 count = 0;
				media_header header = {};
				if (decoder.Decode(buffer.data(), &count, &header, NULL) == B_OK) {
					result[oneByOne].insert(result[oneByOne].end(), buffer.begin(),
						buffer.begin() + count * frameSize);
					continue;
				}
				// the next DecodeBuffer(), until the file has no more
				if (!oneByOne || decoder.ended)
					break;
				decoder.given = false;
			}
		}
		printf("%s, %d threads: %zu of %zu bytes\n", name.c_str(), threads, result[1].size(),
			result[0].size());
		check(result[0] == result[1], name + ": not the same as from a track");
	}
}


/*!	A track after another one, of a larger format. */
static void
test_other_track()
{
	MemoryFile file;
	save(file, "matroska", "mjpeg", picture_format(25), 10, false, "small track");
	ReadingDecoder decoder(file);
	media_format format = {};
	check(decoder.NegotiateOutputFormat(&format) == B_OK, "small track: the format");

	media_format large = picture_format(25);
	large.u.raw_video.display = {B_RGB32, 4 * kWidth, 4 * kHeight, 16 * kWidth};
	SavingEncoder encoder(encoder_named("mjpeg"));
	MemoryFile second;
	AVFormatWriter writer;
	writer.fTarget = &second;
	media_file_format fileFormat = {};
	strcpy(fileFormat.short_name, "matroska");
	writer.Init(&fileFormat);
	encoder.writer = &writer;
	writer.AllocateCookie(&encoder.cookie, &large, &encoder_named("mjpeg").codec_info);
	encoder.SetUp(&large);
	writer.CommitHeader();
	std::vector<uint8> picture(16 * kWidth * 4 * kHeight, 100);
	media_encode_info info;
	encoder.Encode(picture.data(), 1, &info);
	encoder.Flush();
	writer.Close();
	writer.FreeCookie(encoder.cookie);

	ReadingDecoder other(second);
	std::swap(decoder.context, other.context);
	std::swap(decoder.stream, other.stream);
	check(decoder.Setup(&other.format, NULL, 0) == B_OK, "large track: Setup()");
	check(decoder.NegotiateOutputFormat(&format) == B_OK, "large track: the format");
	int64 count = 0;
	media_header header = {};
	check(decoder.Decode(picture.data(), &count, &header, NULL) == B_OK
		&& header.size_used == picture.size() && abs(picture[picture.size() / 2] - 100) < 4,
		"large track: the picture");
}


/*!	Hours into a recording the time still tells two packets apart. */
static void
test_long_recording(float rate, int frames)
{
	SavingEncoder encoder(encoder_named("pcm"));
	media_format format = sound_format(rate, kShort);
	check(encoder.SetUp(&format) == B_OK, "long recording: the encoder");
	encoder.fFramesWritten = (int64)rate * 3600 * 24;
	std::vector<uint8> sound = make_sound(format, 0, frames);
	for (int i = 0; i < 1000; i++) {
		media_encode_info info;
		check(encoder.Encode(sound.data(), frames, &info) == B_OK, "long recording: Encode()");
	}
	printf("a day at %g: %d of 1000 packets\n", rate, encoder.chunks);
	check(encoder.chunks == 1000, "long recording: packets are missing");
}


/*!	After a seek, pictures without a time go on from where the seek went. */
static void
test_seek_without_times()
{
	MemoryFile file;
	save(file, "matroska", "mjpeg", picture_format(25), kPictures, false, "without times");
	ReadingDecoder decoder(file);
	decoder.withoutTimes = true;
	media_format format = {};
	check(decoder.NegotiateOutputFormat(&format) == B_OK, "without times: the format");
	std::vector<uint8> picture(kWidth * kHeight * 4);
	for (bigtime_t start : {0, 800000, 200000}) {
		if (start > 0) {
			av_seek_frame(decoder.context, 0, start / 1000, AVSEEK_FLAG_BACKWARD);
			decoder.SeekedTo(start / 40000, start);
		}
		for (int i = 0; i < 3; i++) {
			int64 count;
			media_header header = {};
			check(decoder.Decode(picture.data(), &count, &header, NULL) == B_OK
				&& header.start_time == start + i * 40000, "without times: picture "
				+ std::to_string(i) + " after " + std::to_string(start) + " has "
				+ std::to_string(header.start_time));
		}
	}
}


/*!	A track that gives nothing has no format, and nothing to read. */
static void
test_empty(const char* container, const char* codec, media_format format)
{
	MemoryFile file;
	std::string name = std::string("no format, ") + codec;
	save(file, container, codec, format, 60, false, name);
	ReadingDecoder decoder(file);
	decoder.empty = true;
	media_format output = {};
	check(decoder.NegotiateOutputFormat(&output) != B_OK, name + ": a format from nothing");
	uint8 buffer[16];
	int64 count = 0;
	media_header header = {};
	status_t status = decoder.Decode(buffer, &count, &header, NULL);
	printf("%s: Decode() returns %" PRId32 "\n", name.c_str(), status);
	check(status == B_NO_INIT, name + ": Decode()");

	// and it works when the chunks come after all
	decoder.empty = false;
	check(decoder.NegotiateOutputFormat(&output) == B_OK, name + ": the format, later");
}


int
main()
{
	av_log_set_level(getenv("FFMPEG_LOG") != NULL ? AV_LOG_WARNING : AV_LOG_FATAL);
	setvbuf(stdout, NULL, _IONBF, 0);

	for (bool pause : {false, true}) {
		test_sound("wav", "pcm", 44100, kFloat, true, pause);
		test_sound("matroska", "flac", 48000, kShort, true, pause);
		test_sound("matroska", "aac", 44100, kFloat, false, pause);
		test_sound("matroska", "ac3", 48000, kFloat, false, pause);
		test_sound("avi", "ac3", 48000, kFloat, false, pause);
		for (float rate : {25.0f, 29.97f}) {
			test_pictures("avi", "mjpeg", rate, pause);
			test_pictures("matroska", "mjpeg", rate, pause);
			test_pictures("matroska", "mpeg1video", rate, pause);
			test_pictures("matroska", "mpeg4", rate, pause);
			test_pictures("matroska", "mpeg2video", rate, pause);
			test_pictures("mpeg", "mpeg2video", rate, pause);
			test_pictures("mpeg", "mpeg1video", rate, pause);
		}
	}
	test_pictures("avi", "mjpeg", 0.5f, false);
	test_pictures("avi", "mjpeg", 12.5f, false);
	test_pictures("avi", "mpeg4", 119.88f, false);
	test_pictures("avi", "mpeg4", 239.76f, false);
	test_pictures("avi", "mpeg4", 59.94f, false);
	test_one_by_one("wav", "pcm", sound_format(44100, kFloat));
	test_one_by_one("matroska", "flac", sound_format(48000, kShort));
	test_one_by_one("matroska", "aac", sound_format(44100, kFloat));
	test_one_by_one("matroska", "ac3", sound_format(48000, kFloat));
	test_one_by_one("matroska", "mjpeg", picture_format(25));
	test_other_track();
	test_long_recording(44100, 1);
	test_long_recording(48000, 16);
	test_seek_without_times();
	test_empty("matroska", "flac", sound_format(48000, kShort));
	test_empty("matroska", "mjpeg", picture_format(25));

	printf("%s\n", sFailed == 0 ? "ok" : "FAILED");
	return sFailed != 0;
}
