/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "Cookie.h"
#include "FileSystem.h"
#include "NFS4Object.h"
#include "OpenState.h"
#include "Request.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// What the caller keeps in "attempt" between two calls of HandleErrors(): how
// often it tried, how often something was repaired for it (a new client ID,
// file handle or server), and whether its sequence number was corrected.
static const uint32 kTriesMask = 0x0000ffff;
static const uint32 kRepairsMask = 0x00ff0000;
static const uint32 kRepairsShift = 16;
static const uint32 kSequenceCorrected = 0x01000000;

// A server that keeps sending the same error after this many repairs will not
// stop doing so: with the pauses in MayRepair() that is after 13 seconds.
static const uint32 kMaxRepairs = 8;
// SPDX-SnippetEnd


static inline bigtime_t
RetryDelay(uint32 attempt, uint32 leaseTime = 0)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	attempt = min_c(attempt & kTriesMask, 10);
	// SPDX-SnippetEnd

	bigtime_t delay = (bigtime_t(1) << (attempt - 1)) * 100000;
	if (leaseTime != 0)
		delay = min_c(delay, sSecToBigTime(leaseTime));
	return delay;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Waits before the next try. Returns false when the thread is killed. */
static bool
Pause(bigtime_t delay)
{
	return snooze_etc(delay, B_SYSTEM_TIMEBASE,
		B_RELATIVE_TIMEOUT | B_KILL_CAN_INTERRUPT) == B_OK;
}


/*!	Whether the server asked to wait for so long that a "soft" volume gives up:
	as long as it waits for a server that does not answer. A "hard" volume never
	gives up.
*/
static bool
WaitedTooLong(FileSystem* fileSystem, uint32 attempt, uint32 leaseTime = 0)
{
	const MountConfiguration& configuration = fileSystem->GetConfiguration();
	if (configuration.fHard)
		return false;

	const bigtime_t limit
		= (configuration.fRetryLimit + 1) * configuration.fRequestTimeout;
	const uint32 tries = attempt & kTriesMask;
	bigtime_t waited = 0;
	for (uint32 i = 1; i < tries && waited < limit; i++)
		waited += RetryDelay(i, leaseTime);
	return waited >= limit;
}


/*!	Counts a repair after which the request is sent again. Returns false when
	that was done often enough, then the error goes to the caller. The first
	repair is at once, before each next one is a longer pause.
	The caller must not hold the open owner sequence lock.
*/
static bool
MayRepair(uint32& attempt)
{
	const uint32 repairs = (attempt & kRepairsMask) >> kRepairsShift;
	if (repairs >= kMaxRepairs)
		return false;

	attempt += 1 << kRepairsShift;
	return repairs == 0 || Pause(RetryDelay(repairs));
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
NFS4Object::HandleErrors(uint32& attempt, uint32 nfs4Error, RPC::Server* server,
	OpenStateCookie* cookie, OpenState* state, uint32* sequence,
	const RPC::Credentials* user)
// SPDX-SnippetEnd
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner (RenkuOS)
	// SPDX-License-Identifier: MIT
	// The server decides which error it sends, so none of them may stop the
	// kernel. NFS4ERR_BAD_STATEID is even part of normal operation, when a
	// delegation was just recalled. What has no case below is returned to the
	// caller.
	attempt++;
	// SPDX-SnippetEnd

	if (cookie != NULL)
		state = cookie->fOpenState;

	uint32 leaseTime;
	status_t result;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool retry;
	// SPDX-SnippetEnd
	switch (nfs4Error) {
		case NFS4_OK:
			return false;

		// retransmission of CLOSE caused seqid to fall back
		case NFS4ERR_BAD_SEQID:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner (RenkuOS)
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Only OPEN, OPEN_CONFIRM, CLOSE and the LOCK of a new lock owner
			// use the open-owner sequence, and it is corrected once. READ,
			// WRITE and SETATTR have no sequence, a retry would not help them.
			// The other LOCKs and LOCKU use the sequence of the lock owner:
			// see AcquireLock() and ReleaseLock().
			if (sequence != NULL && (attempt & kSequenceCorrected) == 0) {
				attempt |= kSequenceCorrected;
				(*sequence)++;
				return true;
			}
			// SPDX-SnippetEnd
			return false;

		// resource is locked, we need to wait
		case NFS4ERR_DENIED:
			if (cookie == NULL)
				return false;

			if (sequence != NULL)
				fFileSystem->OpenOwnerSequenceUnlock(*sequence);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			result = acquire_sem_etc(cookie->fSnoozeCancel, 1,
				B_RELATIVE_TIMEOUT | B_KILL_CAN_INTERRUPT,
				RetryDelay(attempt));
			// SPDX-SnippetEnd

			if (sequence != NULL)
				*sequence = fFileSystem->OpenOwnerSequenceLock();

			if (result != B_TIMED_OUT) {
				if (result == B_OK)
					release_sem(cookie->fSnoozeCancel);
				return false;
			}
			return true;

		// server needs more time, we need to wait
		case NFS4ERR_LOCKED:
		case NFS4ERR_DELAY:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (WaitedTooLong(fFileSystem, attempt))
				return false;
			// SPDX-SnippetEnd
			if (sequence != NULL)
				fFileSystem->OpenOwnerSequenceUnlock(*sequence);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (cookie == NULL) {
				retry = Pause(RetryDelay(attempt));

				if (sequence != NULL)
					*sequence = fFileSystem->OpenOwnerSequenceLock();

				return retry;
			}
			// SPDX-SnippetEnd

			if ((cookie->fMode & O_NONBLOCK) == 0) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				result = acquire_sem_etc(cookie->fSnoozeCancel, 1,
					B_RELATIVE_TIMEOUT | B_KILL_CAN_INTERRUPT,
					RetryDelay(attempt));
				// SPDX-SnippetEnd

				if (sequence != NULL)
					*sequence = fFileSystem->OpenOwnerSequenceLock();

				if (result != B_TIMED_OUT) {
					if (result == B_OK)
						release_sem(cookie->fSnoozeCancel);
					return false;
				}
				return true;
			}

			if (sequence != NULL)
				*sequence = fFileSystem->OpenOwnerSequenceLock();
			return false;

		// server is in grace period, we need to wait
		case NFS4ERR_GRACE:
			leaseTime = fFileSystem->NFSServer()->LeaseTime();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (WaitedTooLong(fFileSystem, attempt, leaseTime))
				return false;
			// SPDX-SnippetEnd
			if (sequence != NULL)
				fFileSystem->OpenOwnerSequenceUnlock(*sequence);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (cookie == NULL) {
				retry = Pause(RetryDelay(attempt, leaseTime));
				if (sequence != NULL)
					*sequence = fFileSystem->OpenOwnerSequenceLock();
				return retry;
			}
			// SPDX-SnippetEnd

			if ((cookie->fMode & O_NONBLOCK) == 0) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				result = acquire_sem_etc(cookie->fSnoozeCancel, 1,
					B_RELATIVE_TIMEOUT | B_KILL_CAN_INTERRUPT,
					RetryDelay(attempt, leaseTime));
				// SPDX-SnippetEnd

				if (sequence != NULL)
					*sequence = fFileSystem->OpenOwnerSequenceLock();

				if (result != B_TIMED_OUT) {
					if (result == B_OK)
						release_sem(cookie->fSnoozeCancel);
					return false;
				}
				return true;
			}

			if (sequence != NULL)
				*sequence = fFileSystem->OpenOwnerSequenceLock();
			return false;

		// server has rebooted, reclaim share and try again
		case NFS4ERR_STALE_CLIENTID:
		case NFS4ERR_STALE_STATEID:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A lost state is not given back, but an OPEN can replace it.
			if (state == NULL || (state->fStateLost
					&& (sequence == NULL
						|| nfs4Error == NFS4ERR_STALE_STATEID))) {
				return false;
			}

			if (sequence != NULL)
				fFileSystem->OpenOwnerSequenceUnlock(*sequence);

			retry = MayRepair(attempt);
			if (retry) {
				// This gives the open files back for the new client ID. A file
				// with another one was not among them.
				const uint64 clientID = fFileSystem->NFSServer()
					->ServerRebooted(state->fClientID);
				if (state->fOpened && state->fClientID != clientID)
					state->fStateLost = true;
			}

			if (sequence != NULL)
				*sequence = fFileSystem->OpenOwnerSequenceLock();

			// The server may have refused to give the state back.
			return retry && (!state->fStateLost
				|| nfs4Error == NFS4ERR_STALE_CLIENTID);
			// SPDX-SnippetEnd

		// File Handle has expired, is invalid or the node has been deleted
		case NFS4ERR_BADHANDLE:
		case NFS4ERR_FHEXPIRED:
		case NFS4ERR_STALE:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A named attribute has no path to look its handle up with.
			if (fInfo.fNames == NULL)
				return false;

			if (sequence != NULL)
				fFileSystem->OpenOwnerSequenceUnlock(*sequence);

			retry = MayRepair(attempt)
				&& fInfo.UpdateFileHandles(fFileSystem, user) == B_OK;

			if (sequence != NULL)
				*sequence = fFileSystem->OpenOwnerSequenceLock();

			// Requests for an open file use the handle in its state. The state
			// of a named attribute of the file has another handle and no ID.
			if (retry && state != NULL
				&& state->fInfo.fFileId == fInfo.fFileId) {
				state->fInfo.fHandle = fInfo.fHandle;
			}
			return retry;
			// SPDX-SnippetEnd

		// filesystem has been moved
		case NFS4ERR_LEASE_MOVED:
		case NFS4ERR_MOVED:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (sequence != NULL)
				fFileSystem->OpenOwnerSequenceUnlock(*sequence);

			retry = MayRepair(attempt)
				&& fFileSystem->Migrate(server) == B_OK;

			if (sequence != NULL)
				*sequence = fFileSystem->OpenOwnerSequenceLock();
			return retry;
			// SPDX-SnippetEnd

		// lease has expired
		case NFS4ERR_EXPIRED:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (state == NULL || (state->fStateLost && sequence == NULL))
				return false;

			if (state->fOpened && !state->fStateLost) {
				// The server has dropped the open file and its locks, and
				// others may have changed the file since. It must not be
				// reclaimed (RFC 7530, 9.6.3.1): this goes to the program,
				// and opening the file again makes a new state.
				state->fStateLost = true;
				fFileSystem->NFSServer()->ClientId(state->fClientID, true);
				return false;
			}

			// an OPEN: again with the new client ID
			if (sequence != NULL)
				fFileSystem->OpenOwnerSequenceUnlock(*sequence);

			retry = MayRepair(attempt);
			if (retry)
				fFileSystem->NFSServer()->ClientId(state->fClientID, true);

			if (sequence != NULL)
				*sequence = fFileSystem->OpenOwnerSequenceLock();
			return retry;
			// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner (RenkuOS)
		// SPDX-License-Identifier: MIT
		// NFS4ERR_OPENMODE has no case here: the callers that can go on
		// without the delegation do that themselves, once. A retry from here
		// had no limit.
		// SPDX-SnippetEnd

		default:
			return false;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
NFS4Object::ConfirmOpen(const FileHandle& fh, OpenState* state,
	uint32* sequence, const RPC::Credentials* user)
// SPDX-SnippetEnd
{
	ASSERT(state != NULL);
	ASSERT(sequence != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		Request request(serv, fFileSystem,
			user != NULL ? *user : RPC::Credentials::Current());
		// SPDX-SnippetEnd

		RequestBuilder& req = request.Builder();

		req.PutFH(fh);
		req.OpenConfirm(*sequence, state->fStateID, state->fStateSeq);

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		result = reply.PutFH();
		if (result == B_OK)
			*sequence += IncrementSequence(reply.NFS4Error());

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Without the state: when the server has restarted there is nothing
		// left to confirm, and reclaiming the open files from here would wait
		// for the sequence lock that this thread holds. When the volume moved,
		// the new server does not know this open file, and Migrate() would wait
		// for the list of open files, which Reclaim() holds.
		if (reply.NFS4Error() != NFS4ERR_MOVED
			&& reply.NFS4Error() != NFS4ERR_LEASE_MOVED
			&& HandleErrors(attempt, reply.NFS4Error(), serv, NULL, NULL,
				sequence, user)) {
			continue;
		}
		// SPDX-SnippetEnd

		result = reply.OpenConfirm(&state->fStateSeq);
		if (result != B_OK)
			return result;

		return B_OK;
	} while (true);
}


uint32
NFS4Object::IncrementSequence(uint32 error)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// the list of RFC 7530, 9.1.7
	if (error != NFS4ERR_STALE_CLIENTID && error != NFS4ERR_STALE_STATEID
		&& error != NFS4ERR_BAD_STATEID && error != NFS4ERR_BAD_SEQID
		&& error != NFS4ERR_BADXDR && error != NFS4ERR_RESOURCE
		&& error != NFS4ERR_NOFILEHANDLE && error != NFS4ERR_MOVED)
		return 1;
	// SPDX-SnippetEnd

	return 0;
}

