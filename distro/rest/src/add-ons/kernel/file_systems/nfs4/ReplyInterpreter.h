/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef REPLYINTERPRETER_H
#define REPLYINTERPRETER_H


#include <SupportDefs.h>

#include "FileInfo.h"
#include "NFS4Defs.h"
#include "RPCReply.h"


struct FSLocation {
	const char**		fRootPath;

	const char**		fLocations;
	uint32				fCount;

						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						// SPDX-License-Identifier: MIT
						FSLocation();
						// SPDX-SnippetEnd
						~FSLocation();
};

struct FSLocations {
	const char**		fRootPath;

	FSLocation*			fLocations;
	uint32				fCount;

						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						// SPDX-License-Identifier: MIT
						FSLocations();
						// SPDX-SnippetEnd
						~FSLocations();
};

struct AttrValue {
			AttrValue();
			~AttrValue();

	uint8	fAttribute;
	bool	fFreePointer;
	union {
			uint32			fValue32;
			uint64			fValue64;
			void*			fPointer;
			FSLocations*	fLocations;
	} fData;
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The server decides which attributes it returns, also when RFC 7530 makes
	them mandatory. Has to be checked before a value is used: one that is taken
	for another may be used as a pointer.
*/
static inline bool
sHasAttribute(const AttrValue* values, uint32 count, uint32 index,
	Attribute attribute)
{
	return index < count && values[index].fAttribute == attribute;
}
// SPDX-SnippetEnd


struct DirEntry {
	const char*			fName;
	AttrValue*			fAttrs;
	uint32				fAttrCount;

						DirEntry();
						~DirEntry();
};

struct LockInfo;

class ReplyInterpreter {
public:
						ReplyInterpreter(RPC::Reply* reply = NULL);
						~ReplyInterpreter();

	inline	status_t	SetTo(RPC::Reply* reply);
	inline	void		Reset();

	inline	uint32		NFS4Error();

			status_t	Access(uint32* supported, uint32* allowed);
			status_t	Close();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t	Commit(uint64* verifier);
			// SPDX-SnippetEnd
			status_t	Create(uint64* before, uint64* after, bool& atomic);
	inline	status_t	DelegReturn();
			status_t	GetAttr(AttrValue** attrs, uint32* count);
			status_t	GetFH(FileHandle* fh);
			status_t	Link(uint64* before, uint64* after, bool& atomic);
			status_t	Lock(LockInfo* linfo);
			status_t 	LockT(uint64* pos, uint64* len, LockType* type);
			status_t	LockU(LockInfo* linfo);
	inline	status_t	LookUp();
	inline	status_t	LookUpUp();
	inline	status_t	Nverify();
			status_t	Open(uint32* id, uint32* seq, bool* confirm,
							OpenDelegationData* delegData,
							ChangeInfo* changeInfo = NULL);
	inline	status_t	OpenAttrDir();
			status_t	OpenConfirm(uint32* stateSeq);
	inline	status_t	PutFH();
	inline	status_t	PutRootFH();
			status_t	Read(void* buffer, uint32* size, bool* eof);
			status_t	ReadDir(uint64* cookie, uint64* cookieVerf,
							DirEntry** dirents, uint32* count, bool* eof);
			status_t	ReadLink(void* buffer, uint32* size, uint32 maxSize);
			status_t	Remove(uint64* before, uint64* after, bool& atomic);
			status_t	Rename(uint64* fromBefore, uint64* fromAfter,
							bool& fromAtomic, uint64* toBefore, uint64* toAfter,
							bool& toAtomic);
	inline	status_t	Renew();
	inline	status_t	SaveFH();
			status_t	SetAttr();
			status_t	SetClientID(uint64* clientid, uint64* verifier);
	inline	status_t	SetClientIDConfirm();
	inline	status_t	Verify();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t	Write(uint32* size, bool* stable, uint64* verifier);
			// SPDX-SnippetEnd
	inline	status_t	ReleaseLockOwner();

private:
			void		_ParseHeader();

	static	const char** _GetPath(XDR::ReadStream& stream);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	static	status_t	_GetLocations(XDR::ReadStream& stream,
							FSLocations* locations);
	// SPDX-SnippetEnd

			status_t	_DecodeAttrs(XDR::ReadStream& stream, AttrValue** attrs,
							uint32* count);
			status_t	_OperationError(Opcode op);

	static	status_t	_NFS4ErrorToHaiku(uint32 x);

			uint32		fNFS4Error;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The first operation that failed. The server does not do the ones
			// after it, so their answers are not there.
			status_t	fOperationError;
			bool		fDecodeError;
			// SPDX-SnippetEnd
			RPC::Reply*	fReply;
};


inline status_t
ReplyInterpreter::SetTo(RPC::Reply* _reply)
{
	if (fReply != NULL)
		return B_DONT_DO_THAT;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fDecodeError = false;
	fOperationError = B_OK;
	fReply = _reply;
	// SPDX-SnippetEnd

	if (fReply != NULL)
		_ParseHeader();

	return B_OK;
}


inline void
ReplyInterpreter::Reset()
{
	delete fReply;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fReply = NULL;
	fDecodeError = false;
	fOperationError = B_OK;
	// SPDX-SnippetEnd
}


inline uint32
ReplyInterpreter::NFS4Error()
{
	return fNFS4Error;
}


inline status_t
ReplyInterpreter::DelegReturn()
{
	return _OperationError(OpDelegReturn);
}


inline status_t
ReplyInterpreter::LookUp()
{
	return _OperationError(OpLookUp);
}


inline status_t
ReplyInterpreter::LookUpUp()
{
	return _OperationError(OpLookUpUp);
}


inline status_t
ReplyInterpreter::OpenAttrDir()
{
	return _OperationError(OpOpenAttrDir);
}


inline status_t
ReplyInterpreter::Nverify()
{
	return _OperationError(OpNverify);
}


inline status_t
ReplyInterpreter::PutFH()
{
	return _OperationError(OpPutFH);
}


inline status_t
ReplyInterpreter::PutRootFH()
{
	return _OperationError(OpPutRootFH);
}


inline status_t
ReplyInterpreter::Renew()
{
	return _OperationError(OpRenew);
}


inline status_t
ReplyInterpreter::SaveFH()
{
	return _OperationError(OpSaveFH);
}


inline status_t
ReplyInterpreter::SetClientIDConfirm()
{
	return _OperationError(OpSetClientIDConfirm);
}


inline status_t
ReplyInterpreter::Verify()
{
	return _OperationError(OpVerify);
}


inline status_t
ReplyInterpreter::ReleaseLockOwner()
{
	return _OperationError(OpReleaseLockOwner);
}


#endif	// REPLYINTERPRETER_H

