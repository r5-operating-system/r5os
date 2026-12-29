/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "VideoCheck.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <syslog.h>
#include <unistd.h>

#include <map>
#include <string>
#include <vector>

#include <Autolock.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <OS.h>
#include <Path.h>

#include "HardwareVideo.h"
#include "VideoCheckFilms.h"

extern "C" {
	#include "mem.h"
	#include "pixdesc.h"
}

#if LIBAVUTIL_VERSION_MAJOR >= 60
extern "C" {
	#include "hwcontext_vulkan.h"
}
#endif


const video_check_film* VideoCheck::sFilms = kVideoCheckFilms;
int32 VideoCheck::sFilmCount
	= sizeof(kVideoCheckFilms) / sizeof(kVideoCheckFilms[0]);


#if LIBAVUTIL_VERSION_MAJOR >= 60


static BLocker sCheckLock("video check");
static const int kLockTries = 100;
	// of a tenth of a second, while another program decodes a film
static std::map<const video_check_film*, video_check_answer> sAnswers;
	// what this program knows already; not a failure, for its reason is in
	// the file


// #pragma mark - Answers


/*!	The answers that were found before, in a file of the person: "h264 8 good"
	after the lines that name the card, its driver and its firmware. With other
	lines there nothing in it counts.

	"began" is written before a film is decoded. When it is still there later,
	the card may have stopped the computer, so it is not tried again. One
	program at a time has this object, so nobody finds the "began" of a check
	that still runs.
*/
class Answers {
public:
								Answers();
								~Answers();

			// Waits for another program, but not forever.
			status_t			Lock();
			void				Read(const std::string& versions);

			std::string			Find(const std::string& format) const;
			// An empty answer takes it away.
			status_t			Set(const std::string& format,
									const std::string& answer);

private:
			int					fLock;
			std::string			fPath;
			std::string			fFolder;
			std::string			fVersions;
			std::map<std::string, std::string> fAnswers;
};


Answers::Answers()
	:
	fLock(-1)
{
}


Answers::~Answers()
{
	if (fLock >= 0)
		close(fLock);
}


status_t
Answers::Lock()
{
	BPath path;
	status_t status = find_directory(B_USER_CACHE_DIRECTORY, &path, true);
	if (status != B_OK)
		return status;
	fFolder = path.Path();
	fPath = fFolder + "/video_check";
	fLock = open((fPath + ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
	if (fLock < 0)
		return errno;
	for (int i = 0; flock(fLock, LOCK_EX | LOCK_NB) != 0; i++) {
		if (errno != EWOULDBLOCK && errno != EINTR)
			return errno;
		if (i == kLockTries)
			return B_TIMED_OUT;
		snooze(100000);
	}
	return B_OK;
}


void
Answers::Read(const std::string& versions)
{
	fVersions = versions;
	std::string text;
	FILE* file = fopen(fPath.c_str(), "r");
	if (file == NULL)
		return;
	char part[1024];
	size_t length;
	while ((length = fread(part, 1, sizeof(part), file)) > 0)
		text.append(part, length);
	fclose(file);

	if (text.compare(0, fVersions.size(), fVersions) != 0)
		return;
	size_t start = fVersions.size();
	size_t end;
	while ((end = text.find('\n', start)) != std::string::npos) {
		const std::string line = text.substr(start, end - start);
		start = end + 1;
		// the codec, the bits and the answer
		const size_t bits = line.find(' ');
		const size_t answer = bits == std::string::npos
			? bits : line.find(' ', bits + 1);
		if (answer != std::string::npos)
			fAnswers[line.substr(0, answer)] = line.substr(answer + 1);
	}
}


std::string
Answers::Find(const std::string& format) const
{
	auto found = fAnswers.find(format);
	return found == fAnswers.end() ? "" : found->second;
}


status_t
Answers::Set(const std::string& format, const std::string& answer)
{
	if (answer.empty())
		fAnswers.erase(format);
	else
		fAnswers[format] = answer;
	std::string text = fVersions;
	for (const auto& line : fAnswers)
		text += line.first + " " + line.second + "\n";

	// There is an old file or a new one, never half of one.
	const std::string next = fPath + ".new";
	int fd = open(next.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0)
		return errno;
	errno = B_OK;
	status_t status = B_OK;
	if (write(fd, text.data(), text.size()) != (ssize_t)text.size()
		|| fsync(fd) != 0) {
		status = errno != B_OK ? errno : B_ERROR;
	}
	close(fd);
	if (status == B_OK && rename(next.c_str(), fPath.c_str()) != 0)
		status = errno;
	if (status != B_OK) {
		unlink(next.c_str());
		return status;
	}
	// its name in the folder too: the next thing may stop the computer
	fd = open(fFolder.c_str(), O_RDONLY | O_CLOEXEC);
	if (fd >= 0) {
		fsync(fd);
		close(fd);
	}
	return B_OK;
}


// #pragma mark - the card


/*!	One number for the firmware files of a maker: their names, sizes and times,
	in any order. As VideoStart in distro/graphics/gpu-driver, for the kernel.
*/
static uint64
firmware_number(uint32 vendor)
{
	static const directory_which kPlaces[]
		= {B_SYSTEM_DATA_DIRECTORY, B_SYSTEM_NONPACKAGED_DATA_DIRECTORY};
	const char* const maker = vendor == 0x8086 ? "firmware/i915"
		: vendor == 0x1002 ? "firmware/amdgpu" : NULL;
	uint64 sum = 0;
	for (size_t i = 0; i < 2 && maker != NULL; i++) {
		BPath path;
		if (find_directory(kPlaces[i], &path) != B_OK
			|| path.Append(maker) != B_OK) {
			continue;
		}
		const std::string folder = path.Path();
		DIR* files = opendir(folder.c_str());
		if (files == NULL)
			continue;
		while (const dirent* entry = readdir(files)) {
			const std::string file = folder + "/" + entry->d_name;
			struct stat info;
			if (stat(file.c_str(), &info) != 0 || !S_ISREG(info.st_mode))
				continue;
			const std::string line = file + " "
				+ std::to_string((long long)info.st_size) + " "
				+ std::to_string((long long)info.st_mtime);
			// FNV-1a
			uint64 hash = 0xcbf29ce484222325ull;
			for (char c : line)
				hash = (hash ^ (uint8)c) * 0x100000001b3ull;
			sum += hash;
		}
		closedir(files);
	}
	return sum;
}


static const AVVulkanDeviceContext*
vulkan_of(const AVBufferRef* device)
{
	return (const AVVulkanDeviceContext*)
		((const AVHWDeviceContext*)device->data)->hwctx;
}


/*!	Everything that can change what the card gives: the card, R5 with its
	drivers, Mesa and the firmware. Mesa's cache number is another one for each
	build of it.
*/
static std::string
versions_of(const AVBufferRef* device)
{
	const AVVulkanDeviceContext* vulkan = vulkan_of(device);
	VkPhysicalDeviceProperties card = {};
	PFN_vkGetPhysicalDeviceProperties getProperties
		= (PFN_vkGetPhysicalDeviceProperties)vulkan->get_proc_addr(vulkan->inst,
			"vkGetPhysicalDeviceProperties");
	getProperties(vulkan->phys_dev, &card);
	struct utsname system = {};
	uname(&system);

	std::string text = std::string("system ") + system.version + "\n";
	char part[128];
	snprintf(part, sizeof(part), "card %04x:%04x driver %x ", card.vendorID,
		card.deviceID, card.driverVersion);
	text += part;
	for (uint8 byte : card.pipelineCacheUUID) {
		snprintf(part, sizeof(part), "%02x", byte);
		text += part;
	}
	snprintf(part, sizeof(part), "\nfirmware %016llx\n",
		(unsigned long long)firmware_number(card.vendorID));
	return text + part;
}


static bool
has_extension(const AVBufferRef* device, const char* name)
{
	const AVVulkanDeviceContext* vulkan = vulkan_of(device);
	for (int i = 0; i < vulkan->nb_enabled_dev_extensions; i++) {
		if (strcmp(vulkan->enabled_dev_extensions[i], name) == 0)
			return true;
	}
	return false;
}


// #pragma mark - the film


static AVPixelFormat
choose_format(AVCodecContext* context, const AVPixelFormat* formats)
{
	for (int i = 0; formats[i] != AV_PIX_FMT_NONE; i++) {
		if (formats[i] == AV_PIX_FMT_VULKAN)
			return formats[i];
	}
	*(bool*)context->opaque = true;
	return AV_PIX_FMT_NONE;
}


static int
open_film(const video_check_film& film, AVBufferRef* device,
	AVCodecContext*& context, bool* _refused)
{
	hardware_video_settings settings = {};
	settings.testAnyCodec = true;
	const AVCodec* codec = HardwareVideo::FindDecoder(film.codec, settings);
	if (codec == NULL) {
		*_refused = true;
		return AVERROR_DECODER_NOT_FOUND;
	}
	context = avcodec_alloc_context3(codec);
	if (context == NULL)
		return AVERROR(ENOMEM);
	context->width = film.width;
	context->height = film.height;
	if (film.headerSize > 0) {
		context->extradata = (uint8_t*)av_mallocz(film.headerSize
			+ AV_INPUT_BUFFER_PADDING_SIZE);
		if (context->extradata == NULL)
			return AVERROR(ENOMEM);
		memcpy(context->extradata, film.header, film.headerSize);
		context->extradata_size = film.headerSize;
	}
	// as AVCodecDecoder::_TryHardware()
	context->hw_device_ctx = av_buffer_ref(device);
	if (context->hw_device_ctx == NULL)
		return AVERROR(ENOMEM);
	context->get_format = &choose_format;
	context->opaque = _refused;
	context->thread_count = 1;
	context->err_recognition |= AV_EF_EXPLODE;
	return avcodec_open2(context, codec, NULL);
}


/*!	Takes the pictures that the card has ready and compares them.

	\returns 0 when it needs another packet, AVERROR_EOF after the last picture,
		or another error. _wrong is true when a picture is not the right one.
*/
static int
compare_pictures(const video_check_film& film, AVCodecContext* context,
	AVFrame* picture, AVFrame* copy, int32& _count, bool& _wrong)
{
	int error;
	while ((error = avcodec_receive_frame(context, picture)) == 0) {
		if (picture->format != AV_PIX_FMT_VULKAN)
			return AVERROR(ENOSYS);
		// as AVCodecDecoder::_CopyFromHardware()
		av_frame_unref(copy);
		error = av_hwframe_transfer_data(copy, picture, 0);
		if (error == 0)
			error = av_frame_copy_props(copy, picture);
		if (error == 0)
			error = av_frame_apply_cropping(copy, AV_FRAME_CROP_UNALIGNED);
		if (error != 0)
			return error;
		uint8 sum[16];
		if (!VideoCheck::Checksum(copy, sum))
			return AVERROR(ENOMEM);
		if (_count >= film.pictureCount
			|| memcmp(sum, film.checksums[_count], sizeof(sum)) != 0) {
			_wrong = true;
			return 0;
		}
		_count++;
	}
	return error == AVERROR(EAGAIN) ? 0 : error;
}


/*!	Lets the card decode the film.

	\returns 0 or the error of FFmpeg. _fault is empty when all pictures are
		right.
*/
static int
decode_film(const video_check_film& film, AVBufferRef* device, bool& _refused,
	std::string& _fault)
{
	AVCodecContext* context = NULL;
	AVPacket* packet = av_packet_alloc();
	AVFrame* picture = av_frame_alloc();
	AVFrame* copy = av_frame_alloc();
	int32 count = 0;
	bool wrong = false;
	int error = packet == NULL || picture == NULL || copy == NULL
		? AVERROR(ENOMEM) : open_film(film, device, context, &_refused);

	const uint8* data = film.packets;
	// after the last packet once more, for the pictures that it still holds
	for (int32 i = 0; i <= film.packetCount && error == 0 && !wrong; i++) {
		if (i < film.packetCount) {
			error = av_new_packet(packet, film.packetSizes[i]);
			if (error != 0)
				break;
			memcpy(packet->data, data, packet->size);
			data += packet->size;
		}
		error = avcodec_send_packet(context,
			i < film.packetCount ? packet : NULL);
		av_packet_unref(packet);
		if (error == 0) {
			error = compare_pictures(film, context, picture, copy, count,
				wrong);
		}
	}
	if (error == AVERROR_EOF)
		error = 0;

	char text[AV_ERROR_MAX_STRING_SIZE + 64];
	if (wrong) {
		snprintf(text, sizeof(text), "picture %d of %d is wrong",
			(int)count + 1, (int)film.pictureCount);
		_fault = text;
	} else if (error != 0) {
		char reason[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(error, reason, sizeof(reason));
		snprintf(text, sizeof(text), "it stops after %d of %d pictures: %s",
			(int)count, (int)film.pictureCount, reason);
		_fault = text;
	} else if (count != film.pictureCount) {
		snprintf(text, sizeof(text), "it gives %d of %d pictures", (int)count,
			(int)film.pictureCount);
		_fault = text;
	}

	av_frame_free(&copy);
	av_frame_free(&picture);
	av_packet_free(&packet);
	avcodec_free_context(&context);
	return error;
}


// #pragma mark - VideoCheck


video_check_answer
VideoCheck::Ask(AVBufferRef* device, AVCodecID codec, AVPixelFormat pixels,
	BString& _fault)
{
	const AVPixFmtDescriptor* format = av_pix_fmt_desc_get(pixels);
	const video_check_film* film = NULL;
	for (int32 i = 0; i < sFilmCount && format != NULL; i++) {
		if (sFilms[i].codec == codec && sFilms[i].bits == format->comp[0].depth
			&& format->nb_components == 3 && format->log2_chroma_w == 1
			&& format->log2_chroma_h == 1) {
			film = &sFilms[i];
		}
	}
	if (film == NULL)
		return VIDEO_CHECK_NO_FILM;
	if (film->extension != NULL && !has_extension(device, film->extension))
		return VIDEO_CHECK_NOT_OFFERED;

	// Another decoder of this program waits for the answer.
	BAutolock locker(sCheckLock);
	const std::string name = std::string(avcodec_get_name(codec)) + " "
		+ std::to_string(film->bits);
	auto known = sAnswers.find(film);
	if (known != sAnswers.end())
		return known->second;

	Answers answers;
	status_t status = answers.Lock();
	std::string before;
	if (status == B_OK) {
		answers.Read(versions_of(device));
		before = answers.Find(name);
		if (before.empty())
			status = answers.Set(name, "began");
	}
	if (status != B_OK) {
		// Without the file a card that stops the computer would do so again.
		_fault.SetToFormat("%s bit: the answers cannot be kept: %s",
			name.c_str(), strerror(status));
		return VIDEO_CHECK_FAILED;
	}
	if (before == "good")
		return sAnswers[film] = VIDEO_CHECK_GOOD;
	if (!before.empty()) {
		_fault.SetToFormat("%s bit: %s", name.c_str(),
			before == "began" ? "the check did not end" : before.c_str());
		return VIDEO_CHECK_FAILED;
	}

	const bigtime_t start = system_time();
	bool refused = false;
	std::string fault;
	int error = decode_film(*film, device, refused, fault);
	if (error == AVERROR(ENOMEM)) {
		// says nothing about the card, so the next film asks again
		answers.Set(name, "");
		_fault.SetToFormat("%s bit: %s", name.c_str(), fault.c_str());
		return VIDEO_CHECK_FAILED;
	}
	if (refused) {
		answers.Set(name, "");
		return sAnswers[film] = VIDEO_CHECK_NOT_OFFERED;
	}
	answers.Set(name, fault.empty() ? "good" : fault);
	if (fault.empty()) {
		syslog(LOG_INFO, "video: the graphics card decodes %s bit right "
			"(%d ms)\n", name.c_str(), (int)((system_time() - start) / 1000));
		return sAnswers[film] = VIDEO_CHECK_GOOD;
	}
	if (error == AVERROR_EXTERNAL) {
		// as AVCodecDecoder::_HardwareFailed(): the device may be lost
		HardwareVideo::SetBroken();
	}
	_fault.SetToFormat("%s bit: %s", name.c_str(), fault.c_str());
	return VIDEO_CHECK_FAILED;
}


#else


// R5's FFmpeg 6 has no Vulkan.
video_check_answer
VideoCheck::Ask(AVBufferRef*, AVCodecID, AVPixelFormat, BString&)
{
	return VIDEO_CHECK_NO_FILM;
}


#endif	// LIBAVUTIL_VERSION_MAJOR >= 60
