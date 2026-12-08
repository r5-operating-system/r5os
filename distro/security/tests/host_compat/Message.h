/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Minimal Haiku BMessage compatibility header for host unit tests only.
 * It holds just what BSecureBuffer::WipeMessageField() calls: AddData(),
 * GetInfo(), FindData() and RemoveName(). RemoveName() records whether
 * every byte of the removed values was zero, so a test can check the wipe.
 */
#ifndef _MESSAGE_H_HAIKU_HOST_COMPAT
#define _MESSAGE_H_HAIKU_HOST_COMPAT

#include <SupportDefs.h>

#include <map>
#include <string>
#include <sys/types.h>
#include <vector>

typedef uint32 type_code;

enum {
	B_RAW_TYPE = 0x52415754,	// 'RAWT'
	B_STRING_TYPE = 0x43535452	// 'CSTR'
};

#ifndef B_NAME_NOT_FOUND
#define B_NAME_NOT_FOUND ((status_t)-2147454969)
#endif


class BMessage {
public:
	BMessage() : fLastRemovedWasZero(false) {}

	status_t AddData(const char* name, type_code type, const void* data,
		ssize_t size)
	{
		if (name == NULL || data == NULL || size < 0)
			return B_BAD_VALUE;
		Field& field = fFields[name];
		if (!field.values.empty() && field.type != type)
			return B_BAD_VALUE;
		field.type = type;
		const uint8* bytes = static_cast<const uint8*>(data);
		field.values.push_back(std::vector<uint8>(bytes, bytes + size));
		return B_OK;
	}

	status_t GetInfo(const char* name, type_code* type, int32* count) const
	{
		if (name == NULL)
			return B_BAD_VALUE;
		std::map<std::string, Field>::const_iterator it = fFields.find(name);
		if (it == fFields.end())
			return B_NAME_NOT_FOUND;
		if (type != NULL)
			*type = it->second.type;
		if (count != NULL)
			*count = (int32)it->second.values.size();
		return B_OK;
	}

	status_t FindData(const char* name, type_code type, int32 index,
		const void** data, ssize_t* size) const
	{
		if (name == NULL || data == NULL || size == NULL)
			return B_BAD_VALUE;
		std::map<std::string, Field>::const_iterator it = fFields.find(name);
		if (it == fFields.end())
			return B_NAME_NOT_FOUND;
		if (it->second.type != type || index < 0
			|| (size_t)index >= it->second.values.size())
			return B_BAD_VALUE;
		const std::vector<uint8>& value = it->second.values[index];
		*data = value.empty() ? NULL : &value[0];
		*size = (ssize_t)value.size();
		return B_OK;
	}

	status_t RemoveName(const char* name)
	{
		if (name == NULL)
			return B_BAD_VALUE;
		std::map<std::string, Field>::iterator it = fFields.find(name);
		if (it == fFields.end())
			return B_NAME_NOT_FOUND;
		fLastRemovedWasZero = true;
		for (size_t i = 0; i < it->second.values.size(); i++) {
			for (size_t j = 0; j < it->second.values[i].size(); j++) {
				if (it->second.values[i][j] != 0)
					fLastRemovedWasZero = false;
			}
		}
		fFields.erase(it);
		return B_OK;
	}

	// Host test only: were the values zero when RemoveName() freed them?
	bool LastRemovedWasZero() const { return fLastRemovedWasZero; }

private:
	struct Field {
		Field() : type(0) {}
		type_code type;
		std::vector<std::vector<uint8> > values;
	};

	std::map<std::string, Field> fFields;
	bool fLastRemovedWasZero;
};

#endif
