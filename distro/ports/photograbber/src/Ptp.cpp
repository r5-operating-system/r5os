/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Picture Transfer Protocol (PIMA 15740, ISO 15740) over USB. Plain C++.
 */


#include "Ptp.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>


namespace Ptp {


// What goes over the bulk endpoints: a header of 12 bytes and then the
// parameters or the data. All numbers have the lowest byte first.
static const size_t kHeaderSize = 12;
static const uint16_t kCommand = 1;
static const uint16_t kData = 2;
static const uint16_t kAnswer = 3;

static const uint32_t kUnknownLength = UINT32_MAX;
static const uint32_t kAllStorages = UINT32_MAX;

static const uint16_t kGetDeviceInfo = 0x1001;
static const uint16_t kOpenSession = 0x1002;
static const uint16_t kCloseSession = 0x1003;
static const uint16_t kGetObjectHandles = 0x1007;
static const uint16_t kGetObjectInfo = 0x1008;
static const uint16_t kGetObject = 0x1009;
static const uint16_t kGetThumb = 0x100a;
static const uint16_t kDeleteObject = 0x100b;

static const uint16_t kSessionAlreadyOpen = 0x201e;

// A multiple of every packet size of USB, so that a transfer that does not
// fill it ends at a short packet.
static const size_t kTransferSize = 128 * 1024;
static const int kMostEmptyTransfers = 4;
static const size_t kLargestDataset = 16 * 1024 * 1024;


static void
put(std::vector<uint8_t>* data, uint32_t value, size_t count)
{
	for (size_t i = 0; i < count; i++)
		data->push_back((uint8_t)(value >> (8 * i)));
}


static uint32_t
get(const uint8_t* data, size_t count)
{
	uint32_t value = 0;
	for (size_t i = 0; i < count; i++)
		value |= (uint32_t)data[i] << (8 * i);
	return value;
}


// #pragma mark - Reader


Reader::Reader(const uint8_t* data, size_t size)
	:
	fData(data),
	fSize(size),
	fAt(0),
	fFailed(false)
{
}


uint32_t
Reader::_Bytes(size_t count)
{
	if (fFailed || count > fSize - fAt) {
		fFailed = true;
		return 0;
	}
	const uint32_t value = get(fData + fAt, count);
	fAt += count;
	return value;
}


uint8_t
Reader::U8()
{
	return (uint8_t)_Bytes(1);
}


uint16_t
Reader::U16()
{
	return (uint16_t)_Bytes(2);
}


uint32_t
Reader::U32()
{
	return _Bytes(4);
}


void
Reader::Skip(size_t size)
{
	if (fFailed || size > fSize - fAt)
		fFailed = true;
	else
		fAt += size;
}


static void
add_utf8(std::string* text, uint32_t letter)
{
	if (letter < 0x80) {
		*text += (char)letter;
	} else if (letter < 0x800) {
		*text += (char)(0xc0 | letter >> 6);
		*text += (char)(0x80 | (letter & 0x3f));
	} else if (letter < 0x10000) {
		*text += (char)(0xe0 | letter >> 12);
		*text += (char)(0x80 | (letter >> 6 & 0x3f));
		*text += (char)(0x80 | (letter & 0x3f));
	} else {
		*text += (char)(0xf0 | letter >> 18);
		*text += (char)(0x80 | (letter >> 12 & 0x3f));
		*text += (char)(0x80 | (letter >> 6 & 0x3f));
		*text += (char)(0x80 | (letter & 0x3f));
	}
}


/*!	The number of UTF-16 letters with the 0 at the end, and then the letters.
*/
std::string
Reader::String()
{
	const uint8_t count = U8();
	std::string text;
	bool ended = false;
	uint32_t high = 0;
	for (uint8_t i = 0; i < count && !fFailed; i++) {
		uint32_t letter = U16();
		if (letter == 0)
			ended = true;
		if (ended)
			continue;
		if (letter >= 0xd800 && letter < 0xdc00) {
			high = letter;
			continue;
		}
		if (letter >= 0xdc00 && letter < 0xe000) {
			if (high == 0)
				continue;
			letter = 0x10000 + ((high - 0xd800) << 10) + (letter - 0xdc00);
		}
		high = 0;
		add_utf8(&text, letter);
	}
	return text;
}


std::vector<uint16_t>
Reader::Codes()
{
	const uint32_t count = U32();
	std::vector<uint16_t> codes;
	if (fFailed || count > (fSize - fAt) / 2) {
		fFailed = true;
		return codes;
	}
	for (uint32_t i = 0; i < count; i++)
		codes.push_back(U16());
	return codes;
}


std::vector<uint32_t>
Reader::Handles()
{
	const uint32_t count = U32();
	std::vector<uint32_t> handles;
	if (fFailed || count > (fSize - fAt) / 4) {
		fFailed = true;
		return handles;
	}
	for (uint32_t i = 0; i < count; i++)
		handles.push_back(U32());
	return handles;
}


// #pragma mark - datasets


// mktime() without a time zone; timegm() is not in every C library.
static time_t
utc_time(const struct tm& parts)
{
	static const int kDaysBefore[] = { 0, 31, 59, 90, 120, 151, 181, 212,
		243, 273, 304, 334 };
	const int year = parts.tm_year + 1900;
	// leap days until the end of last year, or of this one after February
	const int last = parts.tm_mon > 1 ? year : year - 1;
	const time_t days = (time_t)(year - 1970) * 365 + last / 4 - last / 100
		+ last / 400 - 477 + kDaysBefore[parts.tm_mon] + parts.tm_mday - 1;
	return ((days * 24 + parts.tm_hour) * 60 + parts.tm_min) * 60
		+ parts.tm_sec;
}


time_t
parse_time(const std::string& text)
{
	struct tm parts;
	memset(&parts, 0, sizeof(parts));
	int read = 0;
	if (sscanf(text.c_str(), "%4d%2d%2dT%2d%2d%2d%n", &parts.tm_year,
			&parts.tm_mon, &parts.tm_mday, &parts.tm_hour, &parts.tm_min,
			&parts.tm_sec, &read) != 6
		|| parts.tm_year < 1970 || parts.tm_mon < 1 || parts.tm_mon > 12
		|| parts.tm_mday < 1 || parts.tm_mday > 31 || parts.tm_hour < 0
		|| parts.tm_hour > 23 || parts.tm_min < 0 || parts.tm_min > 59
		|| parts.tm_sec < 0 || parts.tm_sec > 60) {
		return 0;
	}
	parts.tm_year -= 1900;
	parts.tm_mon -= 1;
	parts.tm_isdst = -1;
	size_t at = read;
	if (at < text.size() && text[at] == '.') {
		at++;
		while (at < text.size() && text[at] >= '0' && text[at] <= '9')
			at++;
	}
	if (at >= text.size())
		return std::max((time_t)0, mktime(&parts));
	int offset = 0;
	int hours = 0;
	int minutes = 0;
	if (text[at] == '+' || text[at] == '-') {
		if (sscanf(text.c_str() + at + 1, "%2d%2d", &hours, &minutes) != 2)
			return std::max((time_t)0, mktime(&parts));
		offset = (hours * 60 + minutes) * 60;
		if (text[at] == '-')
			offset = -offset;
	} else if (text[at] != 'Z') {
		return std::max((time_t)0, mktime(&parts));
	}
	return std::max((time_t)0, utc_time(parts) - offset);
}


bool
parse_object_info(const uint8_t* data, size_t size, ObjectInfo* info)
{
	Reader reader(data, size);
	info->storage = reader.U32();
	info->format = reader.U16();
	reader.Skip(2);
		// protection
	info->size = reader.U32();
	reader.Skip(2 + 4 * 6);
		// the thumbnail, and the size of the picture
	reader.Skip(4 + 2 + 4 + 4);
		// parent, association, sequence number
	info->name = reader.String();
	if (reader.Failed())
		return false;
	// A camera may leave out what comes after the name.
	info->taken = parse_time(reader.String());
	if (info->taken == 0)
		info->taken = parse_time(reader.String());
	return true;
}


// #pragma mark - Session


Session::Session(Transport* transport)
	:
	fTransport(transport),
	fTransaction(0),
	fResponse(0),
	fCanDelete(false),
	fBuffer(kTransferSize),
	fStart(0),
	fEnd(0),
	fShort(true)
{
}


// One transfer into the empty buffer.
result
Session::_Fill()
{
	fStart = 0;
	fEnd = 0;
	const long size = fTransport->Read(fBuffer.data(), fBuffer.size());
	if (size < 0 || (size_t)size > fBuffer.size())
		return kNoConnection;
	fEnd = (size_t)size;
	fShort = fEnd < fBuffer.size();
	return kOK;
}


/*!	A camera ends data that is a multiple of the packet size with an empty
	packet, or does not and goes on with the answer. Both are read here.
*/
result
Session::_FillHeader()
{
	for (int i = 0; fStart == fEnd; i++) {
		if (i == kMostEmptyTransfers)
			return kBadAnswer;
		const result status = _Fill();
		if (status != kOK)
			return status;
	}
	if (fEnd - fStart < kHeaderSize)
		return kBadAnswer;
	const uint32_t length = get(&fBuffer[fStart], 4);
	return length < kHeaderSize ? kBadAnswer : kOK;
}


result
Session::_ReadData(const Receiver& receiver, uint32_t length, bool* stopped)
{
	// Without a known length the data ends at a short packet.
	const bool known = length != kUnknownLength;
	uint64_t left = known ? length - kHeaderSize : 0;
	fStart += kHeaderSize;
	while (true) {
		size_t size = fEnd - fStart;
		if (known)
			size = (size_t)std::min((uint64_t)size, left);
		if (size > 0 && !*stopped && !receiver(&fBuffer[fStart], size)) {
			// The rest still has to be read, or the camera does not listen.
			*stopped = true;
		}
		fStart += size;
		if (known) {
			left -= size;
			if (left == 0)
				return kOK;
		} else if (fShort) {
			// Many cameras send the header by itself.
			if (size > 0)
				return kOK;
		}
		const bool wasShort = fShort;
		const result status = _Fill();
		if (status != kOK)
			return status;
		if (fEnd == 0) {
			if (!known)
				return kOK;
			if (wasShort)
				return kBadAnswer;
		}
	}
}


result
Session::_Run(uint16_t operation, const std::vector<uint32_t>& parameters,
	const Receiver& receiver)
{
	fResponse = 0;
	fStart = 0;
	fEnd = 0;
	const uint32_t transaction = fTransaction++;
	std::vector<uint8_t> command;
	put(&command, (uint32_t)(kHeaderSize + 4 * parameters.size()), 4);
	put(&command, kCommand, 2);
	put(&command, operation, 2);
	put(&command, transaction, 4);
	for (const uint32_t parameter : parameters)
		put(&command, parameter, 4);
	if (!fTransport->Write(command.data(), command.size()))
		return kNoConnection;

	bool stopped = false;
	bool hadData = false;
	while (true) {
		result status = _FillHeader();
		if (status != kOK)
			return status;
		const uint32_t length = get(&fBuffer[fStart], 4);
		const uint16_t kind = (uint16_t)get(&fBuffer[fStart + 4], 2);
		const uint16_t code = (uint16_t)get(&fBuffer[fStart + 6], 2);
		const uint32_t owner = get(&fBuffer[fStart + 8], 4);
		if (kind == kAnswer) {
			fStart = fEnd;
			// An answer to an earlier command, that was given up.
			if (owner != transaction && owner < transaction)
				continue;
			fResponse = code;
			if (code != kResponseOK)
				return kRefused;
			return stopped ? kStopped : kOK;
		}
		if (kind != kData || hadData || code != operation)
			return kBadAnswer;
		hadData = true;
		status = _ReadData(receiver, length, &stopped);
		if (status != kOK)
			return status;
	}
}


result
Session::_RunSmall(uint16_t operation,
	const std::vector<uint32_t>& parameters, std::vector<uint8_t>* data)
{
	data->clear();
	return _Run(operation, parameters,
		[data](const uint8_t* bytes, size_t size) {
			if (size > kLargestDataset - data->size())
				return false;
			data->insert(data->end(), bytes, bytes + size);
			return true;
		});
}


result
Session::Open(std::string* model)
{
	const Receiver nothing = [](const uint8_t*, size_t) { return true; };
	fTransaction = 0;
	result status = _Run(kOpenSession, { 1 }, nothing);
	if (status == kRefused && fResponse == kSessionAlreadyOpen) {
		// left open by a program that did not close it
		_Run(kCloseSession, {}, nothing);
		fTransaction = 0;
		status = _Run(kOpenSession, { 1 }, nothing);
	}
	if (status != kOK)
		return status;
	fTransaction = 1;

	std::vector<uint8_t> data;
	status = _RunSmall(kGetDeviceInfo, {}, &data);
	if (status != kOK)
		return status;
	Reader reader(data.data(), data.size());
	reader.Skip(2 + 4 + 2);
		// the versions
	reader.String();
	reader.Skip(2);
		// the mode
	const std::vector<uint16_t> operations = reader.Codes();
	reader.Codes();
	reader.Codes();
	reader.Codes();
	reader.Codes();
		// events, properties, and the formats to take and to keep
	reader.String();
		// who made it
	*model = reader.String();
	fCanDelete = std::find(operations.begin(), operations.end(),
		kDeleteObject) != operations.end();
	return kOK;
}


void
Session::Close()
{
	_Run(kCloseSession, {}, [](const uint8_t*, size_t) { return true; });
}


result
Session::GetHandles(std::vector<uint32_t>* handles)
{
	std::vector<uint8_t> data;
	const result status = _RunSmall(kGetObjectHandles, { kAllStorages, 0, 0 },
		&data);
	if (status != kOK)
		return status;
	Reader reader(data.data(), data.size());
	*handles = reader.Handles();
	return reader.Failed() ? kBadAnswer : kOK;
}


result
Session::GetInfo(uint32_t handle, ObjectInfo* info)
{
	std::vector<uint8_t> data;
	const result status = _RunSmall(kGetObjectInfo, { handle }, &data);
	if (status != kOK)
		return status;
	return parse_object_info(data.data(), data.size(), info)
		? kOK : kBadAnswer;
}


result
Session::GetThumbnail(uint32_t handle, std::vector<uint8_t>* data)
{
	return _RunSmall(kGetThumb, { handle }, data);
}


result
Session::GetObject(uint32_t handle, const Receiver& receiver)
{
	return _Run(kGetObject, { handle }, receiver);
}


result
Session::Delete(uint32_t handle)
{
	return _Run(kDeleteObject, { handle, 0 },
		[](const uint8_t*, size_t) { return true; });
}


}	// namespace Ptp
