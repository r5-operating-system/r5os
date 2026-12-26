/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Picture Transfer Protocol (PIMA 15740, ISO 15740) over USB. Plain C++.
 */
#ifndef PTP_H
#define PTP_H


#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include <functional>
#include <string>
#include <vector>


namespace Ptp {


// The two bulk endpoints of the camera.
class Transport {
public:
	virtual						~Transport() {}

			// False when not all of it was sent.
	virtual	bool				Write(const void* data, size_t size) = 0;
			// Up to size bytes, one USB transfer: it ends when the buffer is
			// full or at a short packet, so 0 is a valid answer. Below 0 for
			// an error.
	virtual	long				Read(void* data, size_t size) = 0;
};


enum result {
	kOK = 0,
	kNoConnection,
		// the transport gave an error
	kBadAnswer,
		// the camera does not keep to the protocol
	kRefused,
		// the camera answered with an error, see Session::Response()
	kStopped
		// the receiver of the data did not want more
};

// Codes that the program has to know.
static const uint16_t kResponseOK = 0x2001;
static const uint16_t kAccessDenied = 0x200f;
static const uint16_t kWriteProtected = 0x200e;


struct ObjectInfo {
			uint32_t			storage = 0;
			uint16_t			format = 0;
			uint32_t			size = 0;
				// UINT32_MAX for 4 GB and more
			std::string			name;
			time_t				taken = 0;
};


// Reads the values of a dataset one after another. After the end every value
// is 0 and Failed() is true.
class Reader {
public:
								Reader(const uint8_t* data, size_t size);

			uint8_t				U8();
			uint16_t			U16();
			uint32_t			U32();
			std::string			String();
			std::vector<uint16_t> Codes();
			std::vector<uint32_t> Handles();
			void				Skip(size_t size);
			bool				Failed() const { return fFailed; }

private:
			uint32_t			_Bytes(size_t count);

			const uint8_t*		fData;
			size_t				fSize;
			size_t				fAt;
			bool				fFailed;
};


bool		parse_object_info(const uint8_t* data, size_t size,
				ObjectInfo* info);
// "20261225T104512", with ".5" and "Z" or "+0100" after it. 0 when it is not
// a time.
time_t		parse_time(const std::string& text);


// False to stop.
typedef std::function<bool(const uint8_t* data, size_t size)> Receiver;


class Session {
public:
								Session(Transport* transport);
									// the caller keeps the transport

			result				Open(std::string* model);
			void				Close();

			// Everything on all storages.
			result				GetHandles(std::vector<uint32_t>* handles);
			result				GetInfo(uint32_t handle, ObjectInfo* info);
			result				GetThumbnail(uint32_t handle,
									std::vector<uint8_t>* data);
			result				GetObject(uint32_t handle,
									const Receiver& receiver);
			result				Delete(uint32_t handle);

			bool				CanDelete() const { return fCanDelete; }
			uint16_t			Response() const { return fResponse; }

private:
			result				_Run(uint16_t operation,
									const std::vector<uint32_t>& parameters,
									const Receiver& receiver);
			result				_RunSmall(uint16_t operation,
									const std::vector<uint32_t>& parameters,
									std::vector<uint8_t>* data);
			result				_Fill();
			result				_FillHeader();
			result				_ReadData(const Receiver& receiver,
									uint32_t length, bool* stopped);

			Transport*			fTransport;
			uint32_t			fTransaction;
			uint16_t			fResponse;
			bool				fCanDelete;
			std::vector<uint8_t> fBuffer;
			size_t				fStart;
			size_t				fEnd;
			bool				fShort;
				// the last transfer was not full
};


}	// namespace Ptp


#endif	// PTP_H
