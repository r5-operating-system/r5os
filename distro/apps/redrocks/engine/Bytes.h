/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reading numbers out of a file that nobody has checked: every read says
 * whether it was inside the data.
 */
#ifndef REDROCKS_BYTES_H
#define REDROCKS_BYTES_H


#include <stddef.h>
#include <stdint.h>

#include <vector>


typedef std::vector<uint8_t> Bytes;


class ByteReader {
public:
	ByteReader(const uint8_t* data, size_t size, size_t position = 0)
		:
		fData(data),
		fSize(size),
		fPosition(position),
		fGood(position <= size)
	{
	}

	ByteReader(const Bytes& data, size_t position = 0)
		:
		ByteReader(data.data(), data.size(), position)
	{
	}

	// False from the first read past the end on; such a read gives 0.
	bool IsGood() const { return fGood; }
	size_t Position() const { return fPosition; }
	size_t Remaining() const { return fGood ? fSize - fPosition : 0; }

	void Skip(size_t count)
	{
		if (_Has(count))
			fPosition += count;
	}

	uint8_t U8()
	{
		if (!_Has(1))
			return 0;
		return fData[fPosition++];
	}

	// Little endian, as everything in the files.
	uint16_t U16()
	{
		if (!_Has(2))
			return 0;
		const uint16_t value = (uint16_t)(fData[fPosition]
			| fData[fPosition + 1] << 8);
		fPosition += 2;
		return value;
	}

	int16_t S16() { return (int16_t)U16(); }

	uint32_t U32()
	{
		const uint32_t low = U16();
		return low | (uint32_t)U16() << 16;
	}

	int32_t S32() { return (int32_t)U32(); }

private:
	bool _Has(size_t count)
	{
		if (fGood && fSize - fPosition < count)
			fGood = false;
		return fGood;
	}

	const uint8_t*	fData;
	size_t			fSize;
	size_t			fPosition;
	bool			fGood;
};


#endif	// REDROCKS_BYTES_H
