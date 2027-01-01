/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of distro/bluetooth/server/R5LinkKey.h: the orders in which a
 * radio can send the events of a pairing, and what happens to the key.
 */


#include <stdio.h>

#include "R5LinkKey.h"


static int sFailures = 0;


static void
check(bool ok, const char* what)
{
	if (!ok) {
		printf("FAILED: %s\n", what);
		sFailures++;
	}
}


static void
test_command()
{
	uint8 commands[64] = {};
	R5KeySizeCommand command;
	check(!command.IsMissing(), "no answer yet: the size is asked");

	command.SetCommands(commands);
	check(command.IsMissing(), "not in the list: the command is missing");
	commands[20] = 0xef;
	command.SetCommands(commands);
	check(command.IsMissing(), "only the other bits of the octet");
	commands[20] = 0x10;
	command.SetCommands(commands);
	check(!command.IsMissing(), "in the list: the size is asked");
	command.SetCommands(NULL);
	check(command.IsMissing(), "a radio without the list");

	check(R5KeySizeCommand::IsEnough(0, 16), "a full key");
	check(!R5KeySizeCommand::IsEnough(0, 15), "a shorter key");
	check(!R5KeySizeCommand::IsEnough(0, 0), "no size");
	check(!R5KeySizeCommand::IsEnough(0x01, 16),
		"in the list, but answered with Unknown Command");
}


static void
test_new_pairing()
{
	// Simple Pairing Complete, Link Key Notification, Authentication
	// Complete, Encryption Change
	R5PairingWait pairing;
	pairing.Clear();
	check(!pairing.Authenticated(false, 100), "new: waits for the key");
	pairing.KeyStored(false);
	check(pairing.IsWaiting(), "new: still waits");
	check(pairing.Encrypted(), "new: worked");
	check(!pairing.Encrypted(), "new: said once");
	check(pairing.Refused(false) == R5PairingWait::kNoPairing,
		"new: a refusal later is no pairing");

	// The same with a key that is too short
	pairing.Clear();
	pairing.Authenticated(false, 100);
	pairing.KeyStored(false);
	check(pairing.Refused(false) == R5PairingWait::kNewKeyFailed,
		"new: a short key is not kept");
	check(!pairing.IsWaiting(), "new: over after the refusal");

	// With a PIN the key comes before Authentication Complete
	pairing.Clear();
	pairing.KeyStored(true);
	check(!pairing.Authenticated(false, 100), "pin: waits");
	check(!pairing.IsLate(100), "pin: in time");
	check(pairing.IsLate(101), "pin: late");
	check(pairing.Refused(false) == R5PairingWait::kNewKeyFailed,
		"pin: late, the new key is not kept");
}


static void
test_paired_before()
{
	// Pair on a device that has a key: no new one is made
	R5PairingWait pairing;
	pairing.Clear();
	check(!pairing.Authenticated(false, 100), "again: waits");
	check(pairing.IsLate(101), "again: late");
	check(pairing.Refused(false) == R5PairingWait::kPairingFailed,
		"again: late, the stored key stays");
	check(!pairing.IsLate(102), "again: late once");

	// Refused before Authentication Complete
	pairing.Clear();
	check(pairing.Refused(true) == R5PairingWait::kPairingFailed,
		"again: refused early, the stored key stays");

	// A key made in an earlier pairing does not count for this one
	pairing.Clear();
	pairing.KeyStored(true);
	pairing.Authenticated(true, 100);
	pairing.Clear();
	pairing.Authenticated(false, 200);
	check(pairing.Refused(false) == R5PairingWait::kPairingFailed,
		"again: the key of the first pairing stays");

	// A key made without a pairing here
	pairing.Clear();
	pairing.KeyStored(false);
	pairing.Authenticated(false, 100);
	check(pairing.Refused(false) == R5PairingWait::kPairingFailed,
		"again: no new key of this pairing");
}


static void
test_device_first()
{
	// The device starts encryption: the size is in before Authentication
	// Complete, and no other event comes after it
	R5PairingWait pairing;
	pairing.Clear();
	check(!pairing.Encrypted(), "device first: nothing waits yet");
	check(pairing.Authenticated(true, 100), "device first: worked at once");
	check(!pairing.IsWaiting() && !pairing.IsLate(1000),
		"device first: no time limit is left");

	// Encryption Change came before, the size comes after
	pairing.Clear();
	check(!pairing.Authenticated(false, 100), "device first: size not in");
	check(pairing.Encrypted(), "device first: worked with the size");
}


int
main()
{
	test_command();
	test_new_pairing();
	test_paired_before();
	test_device_first();

	if (sFailures == 0)
		printf("test-bt-link-key: ok\n");
	return sFailures == 0 ? 0 : 1;
}
