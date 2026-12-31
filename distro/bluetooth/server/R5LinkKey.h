/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What bluetooth_server decides about the key of a Classic link and about a
 * pairing that waits for it. No Haiku classes, so that
 * scripts/test-bt-link-key.cpp can try the orders in which a radio sends its
 * events.
 */
#ifndef R5_LINK_KEY_H
#define R5_LINK_KEY_H


#include <SupportDefs.h>


// The key of an encrypted link, Classic and LE, has all of its 16 bytes.
#define R5_ENCRYPTION_KEY_SIZE				16

// Read Encryption Key Size in the answer to Read Local Supported Commands:
// octet 20, bit 4 (Core 5.4, Vol 4, Part E, 6.27). The command came with
// Core 3.0 + HS (the same part, chapter 3).
#define R5_KEY_SIZE_COMMAND_OCTET			20
#define R5_KEY_SIZE_COMMAND_BIT				0x10


/*!	Whether the radio can tell the size of a key. */
class R5KeySizeCommand {
public:
	// The answer to Read Local Supported Commands: 64 bytes, or NULL when
	// the radio does not know that command either (before Core 1.2).
	void SetCommands(const uint8* commands)
	{
		fState = commands != NULL && (commands[R5_KEY_SIZE_COMMAND_OCTET]
				& R5_KEY_SIZE_COMMAND_BIT) != 0
			? kListed : kMissing;
	}

	// Only a radio that said so has no command. One that did not answer is
	// asked for the size, and an error then ends the link.
	bool IsMissing() const
	{
		return fState == kMissing;
	}

	static bool IsEnough(uint8 status, uint8 keySize)
	{
		return status == 0 && keySize >= R5_ENCRYPTION_KEY_SIZE;
	}

private:
	enum state {
		kUnknown,
		kListed,
		kMissing
	};

	state				fState = kUnknown;
};


/*!	A pairing asked for on this computer, from its authentication until the
	link is encrypted. \c asked is ServerRemoteDevice::user_pairing: true
	from the request until the authentication.
*/
class R5PairingWait {
public:
	enum refusal {
		kNoPairing,			// a link of a device that was paired before
		kPairingFailed,		// the pairing failed; what was stored stays
		kNewKeyFailed		// the pairing failed, and so did its new key
	};

	// A new request, or the end of the link.
	void Clear()
	{
		fWaiting = false;
		fNewKey = false;
		fDeadline = 0;
	}

	bool IsWaiting() const
	{
		return fWaiting;
	}

	// Link Key Notification: before Authentication Complete, and after
	// Simple Pairing Complete.
	void KeyStored(bool asked)
	{
		if (asked || fWaiting)
			fNewKey = true;
	}

	// The device authenticated itself. True: the link is encrypted already,
	// because the device was first, and the pairing has worked. False: it
	// waits until \a deadline.
	bool Authenticated(bool encrypted, bigtime_t deadline)
	{
		fWaiting = !encrypted;
		fDeadline = deadline;
		return encrypted;
	}

	// The link is encrypted with a key that is good enough. True: a pairing
	// waited for that, and has worked.
	bool Encrypted()
	{
		const bool waited = fWaiting;
		fWaiting = false;
		return waited;
	}

	bool IsLate(bigtime_t now) const
	{
		return fWaiting && now > fDeadline;
	}

	// The link may not be used.
	refusal Refused(bool asked)
	{
		const refusal result = !asked && !fWaiting ? kNoPairing
			: fNewKey ? kNewKeyFailed : kPairingFailed;
		Clear();
		return result;
	}

private:
	bool				fWaiting = false;
	bool				fNewKey = false;
	bigtime_t			fDeadline = 0;
};


#endif	// R5_LINK_KEY_H
