/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The camera protocol against a camera made here, and the names of files.
 */


#include "Photo.cpp"
#include "Ptp.cpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <deque>


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("line %d: %s\n", __LINE__, #condition); \
			sFailures++; \
		} \
	} while (false)


typedef std::vector<uint8_t> Bytes;

static const size_t kPacket = 512;


static void
put(Bytes& data, uint32_t value, int count)
{
	for (int i = 0; i < count; i++)
		data.push_back((uint8_t)(value >> (8 * i)));
}


static uint32_t
get(const Bytes& data, size_t at, int count)
{
	uint32_t value = 0;
	for (int i = 0; i < count; i++)
		value |= (uint32_t)data[at + i] << (8 * i);
	return value;
}


static void
put_string(Bytes& data, const char* text)
{
	data.push_back((uint8_t)(strlen(text) + 1));
	for (; *text != '\0'; text++)
		put(data, (uint8_t)*text, 2);
	put(data, 0, 2);
}


static Bytes
object_info(const char* name, const char* taken, uint32_t size)
{
	Bytes data;
	put(data, 0x10001, 4);
	put(data, 0x3801, 2);
	put(data, 0, 2);
	put(data, size, 4);
	put(data, 0x3808, 2);
	for (int i = 0; i < 6; i++)
		put(data, 1, 4);
	put(data, 0, 4);
	put(data, 0, 2);
	put(data, 0, 4);
	put(data, 0, 4);
	put_string(data, name);
	put_string(data, taken);
	put_string(data, "");
	put_string(data, "");
	return data;
}


// A camera with one photo, number 7. What it sends is a row of packets.
class FakeCamera : public Ptp::Transport {
public:
	FakeCamera()
		:
		splitHeader(false),
		noEmptyPacket(false),
		unknownLength(false),
		sessionOpen(false),
		broken(false),
		photo(1000, 0x5a)
	{
	}

	virtual bool Write(const void* data, size_t size)
	{
		if (broken)
			return false;
		const Bytes command((const uint8_t*)data, (const uint8_t*)data + size);
		CHECK(size >= 12 && get(command, 0, 4) == size
			&& get(command, 4, 2) == 1);
		const uint16_t code = get(command, 6, 2);
		const uint32_t transaction = get(command, 8, 4);
		uint16_t answer = 0x2001;
		Bytes payload;
		switch (code) {
			case 0x1002:
				if (sessionOpen)
					answer = 0x201e;
				sessionOpen = true;
				break;
			case 0x1003:
				sessionOpen = false;
				break;
			case 0x1001:
				put(payload, 100, 2);
				put(payload, 6, 4);
				put(payload, 100, 2);
				put_string(payload, "vendor");
				put(payload, 0, 2);
				put(payload, 2, 4);
				put(payload, 0x1009, 2);
				put(payload, 0x100b, 2);
				for (int i = 0; i < 4; i++)
					put(payload, 0, 4);
				put_string(payload, "Maker");
				put_string(payload, "Camera 5");
				put_string(payload, "1.0");
				put_string(payload, "123");
				break;
			case 0x1007:
				put(payload, 1, 4);
				put(payload, 7, 4);
				break;
			case 0x1008:
				payload = object_info("IMG_1.JPG", "20261225T104512",
					photo.size());
				break;
			case 0x1009:
			case 0x100a:
				payload = photo;
				break;
			case 0x100b:
				answer = 0x200e;
				break;
			default:
				answer = 0x2005;
				break;
		}
		if ((code == 0x1008 || code == 0x1009) && get(command, 12, 4) != 7) {
			payload.clear();
			answer = 0x2009;
		}
		if (!payload.empty()) {
			Bytes header;
			put(header, unknownLength && code == 0x1009
				? 0xffffffff : payload.size() + 12, 4);
			put(header, 2, 2);
			put(header, code, 2);
			put(header, transaction, 4);
			if (splitHeader) {
				fPackets.push_back(header);
				_Send(payload);
			} else {
				header.insert(header.end(), payload.begin(), payload.end());
				_Send(header);
			}
		}
		Bytes end;
		put(end, 12, 4);
		put(end, 3, 2);
		put(end, answer, 2);
		put(end, transaction, 4);
		fPackets.push_back(end);
		return true;
	}

	virtual long Read(void* data, size_t size)
	{
		if (broken || fPackets.empty())
			return -1;
		size_t read = 0;
		while (read < size && !fPackets.empty()) {
			const Bytes packet = fPackets.front();
			fPackets.pop_front();
			std::copy(packet.begin(), packet.end(), (uint8_t*)data + read);
			read += packet.size();
			if (packet.size() < kPacket)
				break;
		}
		return (long)read;
	}

	bool splitHeader;
	bool noEmptyPacket;
	bool unknownLength;
	bool sessionOpen;
	bool broken;
	Bytes photo;

private:
	void _Send(const Bytes& data)
	{
		for (size_t at = 0; at < data.size(); at += kPacket) {
			const size_t size = std::min(kPacket, data.size() - at);
			fPackets.push_back(Bytes(data.begin() + at,
				data.begin() + at + size));
		}
		if (data.size() % kPacket == 0 && !noEmptyPacket)
			fPackets.push_back(Bytes());
	}

	std::deque<Bytes> fPackets;
};


static void
test_camera(bool splitHeader, bool noEmptyPacket, bool unknownLength)
{
	static const size_t kSizes[] = { 1, 11, 500, 501, 512, 1000, 1012, 1024,
		128 * 1024 - 12, 128 * 1024 - 11, 128 * 1024, 128 * 1024 + 500,
		256 * 1024 - 12, 256 * 1024, 1000000 };
	for (const size_t size : kSizes) {
		FakeCamera camera;
		camera.splitHeader = splitHeader;
		camera.noEmptyPacket = noEmptyPacket;
		camera.unknownLength = unknownLength;
		camera.sessionOpen = size == 500;
		camera.photo.resize(size);
		for (size_t i = 0; i < size; i++)
			camera.photo[i] = (uint8_t)(i * 7 + i / 251);

		Ptp::Session session(&camera);
		std::string model;
		CHECK(session.Open(&model) == Ptp::kOK);
		CHECK(model == "Camera 5");
		CHECK(session.CanDelete());
		std::vector<uint32_t> handles;
		CHECK(session.GetHandles(&handles) == Ptp::kOK);
		CHECK(handles.size() == 1 && handles[0] == 7);
		Ptp::ObjectInfo info;
		CHECK(session.GetInfo(7, &info) == Ptp::kOK);
		CHECK(info.name == "IMG_1.JPG" && info.size == size);
		CHECK(day_folder(info.taken) == "2026-12-25");
		CHECK(session.GetInfo(8, &info) == Ptp::kRefused);
		CHECK(session.Response() == 0x2009);
		Bytes small;
		CHECK(session.GetThumbnail(7, &small) == Ptp::kOK);
		CHECK(small == camera.photo);
		for (int i = 0; i < 2; i++) {
			Bytes whole;
			CHECK(session.GetObject(7, [&whole](const uint8_t* data,
					size_t count) {
				whole.insert(whole.end(), data, data + count);
				return true;
			}) == Ptp::kOK);
			CHECK(whole == camera.photo);
			// Stopping leaves the camera ready for the next question.
			CHECK(session.GetObject(7, [](const uint8_t*, size_t) {
				return false;
			}) == Ptp::kStopped);
		}
		CHECK(session.Delete(7) == Ptp::kRefused);
		CHECK(session.Response() == Ptp::kWriteProtected);
		session.Close();
		CHECK(!camera.sessionOpen);
		camera.broken = true;
		CHECK(session.GetHandles(&handles) == Ptp::kNoConnection);
	}
}


// Sends the same bytes for ever, whatever is asked.
class Nonsense : public Ptp::Transport {
public:
	Nonsense(const Bytes& data)
		:
		fData(data),
		fLeft(50)
	{
	}

	virtual bool Write(const void*, size_t)
	{
		return true;
	}

	virtual long Read(void* data, size_t size)
	{
		if (fLeft-- == 0)
			return -1;
		const size_t count = std::min(size, fData.size());
		std::copy(fData.begin(), fData.begin() + count, (uint8_t*)data);
		return (long)count;
	}

private:
	Bytes fData;
	int fLeft;
};


static void
test_nonsense()
{
	srand(1);
	for (int i = 0; i < 3000; i++) {
		Bytes data(rand() % 80);
		for (uint8_t& byte : data)
			byte = (uint8_t)rand();
		if (data.size() >= 12 && i % 2 == 0) {
			// something that looks like an answer of the camera
			data[0] = (uint8_t)(rand() % 100);
			data[1] = data[2] = data[3] = 0;
			data[4] = (uint8_t)(1 + rand() % 3);
			data[5] = 0;
			data[8] = data[9] = data[10] = data[11] = 0;
		}
		Nonsense camera(data);
		Ptp::Session session(&camera);
		std::string model;
		CHECK(session.Open(&model) != Ptp::kStopped);
		std::vector<uint32_t> handles;
		session.GetHandles(&handles);
		Ptp::ObjectInfo info;
		Ptp::parse_object_info(data.data(), data.size(), &info);
		Ptp::Reader reader(data.data(), data.size());
		reader.Codes();
		reader.String();
		reader.Handles();
		size_t offset;
		size_t length;
		if (data.size() > 4) {
			data[0] = 0xff;
			data[1] = 0xd8;
			data[2] = 0xff;
			data[3] = 0xe1;
			if (find_exif_thumbnail(data.data(), data.size(), &offset,
					&length)) {
				CHECK(offset + length <= data.size());
			}
		}
	}
	// a count that says more than there is
	const Bytes many = { 0xff, 0xff, 0xff, 0x7f, 1, 2 };
	Ptp::Reader reader(many.data(), many.size());
	CHECK(reader.Handles().empty() && reader.Failed());
}


static void
test_times()
{
	setenv("TZ", "UTC", 1);
	tzset();
	CHECK(Ptp::parse_time("19700102T000000") == 86400);
	CHECK(Ptp::parse_time("19700102T000000.5") == 86400);
	CHECK(Ptp::parse_time("19700102T000000Z") == 86400);
	CHECK(Ptp::parse_time("19700102T020000.0+0200") == 86400);
	CHECK(Ptp::parse_time("19700101T230000-0100") == 86400);
	// with Z it is counted here, without by the C library
	static const char* const kTimes[] = { "20000229T120000", "20000301T000000",
		"20240229T235959", "20240301T000000", "20261225T104512",
		"20271231T235959", "21000228T000000", "21000301T000000" };
	for (const char* text : kTimes)
		CHECK(Ptp::parse_time(text) == Ptp::parse_time(std::string(text) + "Z"));
	CHECK(Ptp::parse_time("") == 0);
	CHECK(Ptp::parse_time("20261301T000000") == 0);
	CHECK(Ptp::parse_time("today") == 0);
	CHECK(day_folder(86400) == "1970-01-02");
	CHECK(day_folder(0) == "");
	CHECK(day_number(Ptp::parse_time("20261231T235959"))
		< day_number(Ptp::parse_time("20270101T000000")));
	CHECK(day_number(Ptp::parse_time("20261225T000000"))
		== day_number(Ptp::parse_time("20261225T235959")));
}


static void
test_names()
{
	CHECK(kind_of_name("IMG_1.JPG") == kPhoto);
	CHECK(kind_of_name("a.b.heic") == kPhoto);
	CHECK(kind_of_name("MVI_2.MOV") == kFilm);
	CHECK(kind_of_name("._IMG_1.JPG") == kOtherFile);
	CHECK(kind_of_name("DCIM") == kOtherFile);
	CHECK(kind_of_name("MISC.CTG") == kOtherFile);
	CHECK(kind_of_name("") == kOtherFile);
	CHECK(kind_of_name("photo.") == kOtherFile);

	CHECK(safe_file_name("IMG_1.JPG") == "IMG_1.JPG");
	CHECK(safe_file_name("../../x.jpg") == "_._.._x.jpg");
	CHECK(safe_file_name("..") == "_.");
	CHECK(safe_file_name("") == "photo");
	CHECK(safe_file_name("a\nb") == "a_b");
	std::string longName;
	for (int i = 0; i < 100; i++)
		longName += "\xe2\x82\xac";
	longName += ".jpg";
	const std::string shorter = safe_file_name(longName);
	CHECK(shorter.size() <= 200);
	CHECK(shorter.size() % 3 == 1);
	CHECK(kind_of_name(shorter) == kPhoto);

	CHECK(numbered_name("IMG_1.JPG", 1) == "IMG_1.JPG");
	CHECK(numbered_name("IMG_1.JPG", 2) == "IMG_1 2.JPG");
	CHECK(numbered_name("photo", 3) == "photo 3");

	Photo photo;
	photo.name = "a\nb.jpg";
	photo.size = 12;
	photo.taken = 34;
	CHECK(copied_key(photo) == "12 34 a_b.jpg");
}


static void
test_thumbnail()
{
	Bytes file = { 0xff, 0xd8, 0xff, 0xe0, 0, 4, 1, 2 };
	size_t offset = 0;
	size_t length = 0;
	CHECK(!find_exif_thumbnail(file.data(), file.size(), &offset, &length));
	const Bytes exif = { 0xff, 0xe1, 0, 16, 'E', 'x', 'i', 'f', 0, 0, 9, 9,
		0xff, 0xd8, 0xff, 0xdb, 5, 5 };
	file.insert(file.end(), exif.begin(), exif.end());
	CHECK(find_exif_thumbnail(file.data(), file.size(), &offset, &length));
	CHECK(offset == 20 && length == 6);
	CHECK(!find_exif_thumbnail(file.data(), file.size() - 1, &offset,
		&length));
}


int
main()
{
	test_times();
	test_names();
	test_thumbnail();
	for (int i = 0; i < 8; i++)
		test_camera((i & 1) != 0, (i & 2) != 0, false);
	// A film of 4 GB and more: the camera cannot say how long it is, and an
	// empty packet has to show the end.
	test_camera(false, false, true);
	test_camera(true, false, true);
	test_nonsense();
	printf("ptp_test: %s\n", sFailures == 0 ? "ok" : "FAILED");
	return sFailures == 0 ? 0 : 1;
}
