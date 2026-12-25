/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: numbers out of a file's bytes, low byte first. Every read is
 * checked against the end of the data; past it a read gives 0.
 */
#ifndef BYTE_READER_H
#define BYTE_READER_H


#include <stddef.h>
#include <stdint.h>

#include <vector>


namespace TinRocket {


typedef std::vector<uint8_t> ByteVector;


class ByteReader {
public:
								ByteReader(const ByteVector& data)
									: fData(data) {}

			size_t				Size() const { return fData.size(); }
			bool				Has(size_t offset, size_t count) const
									{ return offset <= fData.size()
										&& count <= fData.size() - offset; }
			uint8_t				Byte(size_t offset) const
									{ return offset < fData.size()
										? fData[offset] : 0; }
			uint16_t			Word(size_t offset) const
									{ return Has(offset, 2)
										? (uint16_t)(fData[offset]
											| (fData[offset + 1] << 8)) : 0; }
			uint32_t			Long(size_t offset) const
									{ return Has(offset, 4)
										? Word(offset)
											| ((uint32_t)Word(offset + 2)
												<< 16) : 0; }

private:
			const ByteVector&	fData;
};


}	// namespace TinRocket


#endif	// BYTE_READER_H
