/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Haiku-native test for the key store's own format (#4699):
 * 1. Keys saved in the new format (R5KS format 3, R5KD records), locked,
 *    written, read back and unlocked: the values are the same, a keyring
 *    with its own password needs that password, and no password is in the
 *    file in the clear.
 * 2. A store in the old format (R5KS format 2, BMessages; one keyring
 *    without a password and one sealed with R5KR version 1) is converted:
 *    read, written as format 3 with read-back, read again, and every value
 *    is still there. The keyring with its own password is converted when it
 *    is opened, and opens again after it was saved.
 * 3. A conversion that cannot be written keeps the old file as it was, and
 *    leaves no ".new" file behind.
 * 4. Removing keys, the master keyring entry of a keyring password
 *    (r5_retag_key) and the in-place wipe of a message field.
 *
 * Build (Haiku cross compiler, from distro/keystore/tests, after a jam of
 * libbe and libr5security; private headers app, shared, libroot):
 *   x86_64-unknown-haiku-g++ -o keyring_format_test keyring_format_test.cpp \
 *     ../Keyring.cpp ../KeyStoreFormat.cpp ../KeyStoreCrypto.cpp \
 *     -I<haiku>/headers/private/app -I<haiku>/headers/private/shared \
 *     -I<haiku>/headers/private/libroot -I<distro/security> \
 *     -L<folder with libr5security.so> -lbe -lr5security
 * Run inside R5; it prints ALL KEYRING FORMAT TESTS PASSED.
 */


#include "../KeyStoreCrypto.h"
#include "../KeyStoreFormat.h"
#include "../Keyring.h"

#include <ByteOrder.h>
#include <DataIO.h>
#include <Key.h>
#include <Message.h>
#include <R5Security.h>
#include <String.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


using namespace BPrivate;
using namespace BSecurityKit;


static int sFailures = 0;

#define CHECK(cond, msg) do { \
	if (!(cond)) { \
		fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
		sFailures++; \
	} \
} while (0)


static const char* kWifiPassword = "wifi-secret-4699";
static const char* kMailPassword = "mail-secret-4699";
static const char* kRingPassword = "ring-password-4699";


static status_t
flat_password_key(const char* password, BKeyPurpose purpose,
	const char* identifier, const char* secondary, BSecureBuffer& out)
{
	BPasswordKey key(password, purpose, identifier, secondary);
	BMessage message;
	status_t status = key.Flatten(message);
	if (status == B_OK)
		status = r5_flatten_secure(message, out);
	r5_wipe_message(message);
	return status;
}


static status_t
add_password(Keyring& keyring, const char* password, BKeyPurpose purpose,
	const char* identifier, const char* secondary)
{
	BSecureBuffer flat;
	status_t status = flat_password_key(password, purpose, identifier,
		secondary, flat);
	if (status != B_OK)
		return status;
	return keyring.AddKey(identifier, secondary != NULL ? secondary : "",
		B_KEY_TYPE_PASSWORD, purpose, flat.Data(), flat.Size());
}


static bool
has_password(const Keyring& keyring, const char* identifier,
	const char* secondary, const char* expected)
{
	KeyView view;
	if (keyring.FindKey(identifier, secondary != NULL ? secondary : "", false,
			&view) != B_OK)
		return false;
	BMessage message;
	if (r5_unflatten_secret(view.flat, view.flatSize, message) != B_OK)
		return false;
	BPasswordKey key;
	bool same = key.Unflatten(message) == B_OK
		&& strcmp(key.Password(), expected) == 0
		&& strcmp(key.Identifier(), identifier) == 0;
	r5_wipe_message(message);
	return same;
}


static Keyring*
find_keyring(KeyringList& keyrings, const char* name)
{
	BString key(name);
	return keyrings.BinarySearchByKey(key, &Keyring::Compare);
}


static bool
file_contains(const char* path, const char* text)
{
	uint8* data = NULL;
	size_t size = 0;
	if (R5KeyStoreCrypto::ReadFileBounded(path, &data, &size) != B_OK)
		return false;
	bool found = false;
	size_t length = strlen(text);
	for (size_t i = 0; i + length <= size && !found; i++)
		found = memcmp(data + i, text, length) == 0;
	free(data);
	return found;
}


static uint32
file_version(const char* path)
{
	uint8* data = NULL;
	size_t size = 0;
	if (R5KeyStoreCrypto::ReadFileBounded(path, &data, &size) != B_OK)
		return 0;
	uint32 version = 0;
	if (size >= 8)
		version = data[4] | (data[5] << 8) | (data[6] << 16) | (data[7] << 24);
	free(data);
	return version;
}


static bool
exists(const char* path)
{
	struct stat st;
	return lstat(path, &st) == 0;
}


/*!	Writes keyrings the way keystore_server does: one R5KD payload, sealed
	as format 3 with read-back.
*/
static status_t
save_store(KeyringList& keyrings, const char* path, const uint8* id,
	const BSecureBuffer& masterKey)
{
	BSecureBuffer payload;
	status_t status = Keyring::WriteStore(keyrings, payload);
	if (status == B_OK) {
		status = R5KeyStoreCrypto::WriteEncryptedStore(path, id, masterKey,
			payload);
	}
	return status;
}


static status_t
load_store(KeyringList& keyrings, const char* path, const uint8* id,
	const BSecureBuffer& masterKey, uint32* _version)
{
	keyrings.MakeEmpty();
	BSecureBuffer payload;
	status_t status = R5KeyStoreCrypto::ReadEncryptedStore(path, id,
		masterKey, payload, _version);
	if (status == B_OK)
		status = Keyring::ReadStore(payload.Data(), payload.Size(), keyrings);
	return status;
}


//! A keyring as R5 kept it before #4699: a container BMessage.
static status_t
old_container(const char* password, BKeyPurpose purpose,
	const char* identifier, const char* secondary, BMallocIO& out)
{
	BPasswordKey key(password, purpose, identifier, secondary);
	BMessage keyMessage;
	BMessage data;
	BMessage applications;
	BMessage container;
	if (key.Flatten(keyMessage) != B_OK
		|| data.AddMessage(identifier, &keyMessage) != B_OK
		|| container.AddMessage("data", &data) != B_OK
		|| container.AddMessage("applications", &applications) != B_OK)
		return B_ERROR;
	return container.Flatten(&out);
}


//! The R5KR version 1 seal of audit P13 (Keyring.cpp before #4699).
static status_t
old_sealed_body(const char* name, const char* password,
	const BMallocIO& container, BMallocIO& out)
{
	BPasswordHash::Parameters params;
	params.memoryKiB = BPasswordHash::kMinMemoryKiB;
	params.passes = 1;
	params.lanes = 1;
	uint8 salt[16];
	if (BRandom::Fill(salt, sizeof(salt)) != B_OK)
		return B_ERROR;

	uint8 header[4 + 4 + 3 * 4 + 16];
	memset(header, 0, sizeof(header));
	memcpy(header, "R5KR", 4);
	header[4] = 1;
	uint32 values[3] = { B_HOST_TO_LENDIAN_INT32(params.memoryKiB),
		B_HOST_TO_LENDIAN_INT32(params.passes),
		B_HOST_TO_LENDIAN_INT32(params.lanes) };
	memcpy(header + 8, values, sizeof(values));
	memcpy(header + 20, salt, 16);

	// As the old _DeriveSealKey: Argon2id of the "data" field of the
	// flattened BPasswordKey, which holds the password with its NUL.
	BPasswordKey unlockKey(password, B_KEY_PURPOSE_KEYRING, "");
	BMessage unlockMessage;
	const void* passwordData = NULL;
	ssize_t passwordLength = 0;
	if (unlockKey.Flatten(unlockMessage) != B_OK
		|| unlockMessage.FindData("data", B_RAW_TYPE, &passwordData,
			&passwordLength) != B_OK || passwordLength <= 0)
		return B_ERROR;
	BSecureBuffer sealKey;
	status_t status = BPasswordHash::DeriveKey(passwordData,
		(size_t)passwordLength, salt, sizeof(salt), params, sealKey,
		BSealedData::kKeySize);
	r5_wipe_message(unlockMessage);
	if (status != B_OK)
		return status;

	BMallocIO aad;
	aad.Write(header, sizeof(header));
	aad.Write(name, strlen(name));
	size_t capacity = container.BufferLength() + BSealedData::kOverhead;
	uint8* sealed = (uint8*)malloc(capacity);
	size_t sealedSize = 0;
	status = BSealedData::Seal(sealKey, container.Buffer(),
		container.BufferLength(), aad.Buffer(), aad.BufferLength(), sealed,
		capacity, &sealedSize);
	if (status == B_OK) {
		out.Write(header, sizeof(header));
		out.Write(sealed, sealedSize);
	}
	free(sealed);
	return status;
}


static void
test_new_format(const char* dir, const uint8* id,
	const BSecureBuffer& masterKey)
{
	BString path(dir);
	path << "/keystore_database";

	KeyringList keyrings(20);
	Keyring* master = new Keyring("Master");
	Keyring* mail = new Keyring("Mail");
	keyrings.BinaryInsert(master, &Keyring::Compare);
	keyrings.BinaryInsert(mail, &Keyring::Compare);

	CHECK(master->Unlock(NULL) == B_OK, "unlock new master keyring");
	CHECK(add_password(*master, kWifiPassword, B_KEY_PURPOSE_NETWORK,
		"MyNetwork", NULL) == B_OK, "add Wi-Fi key");
	CHECK(add_password(*master, kMailPassword, B_KEY_PURPOSE_WEB,
		"mail.example.org", "someone") == B_OK, "add mail key");
	CHECK(add_password(*master, kMailPassword, B_KEY_PURPOSE_WEB,
		"mail.example.org", "someone") == B_NAME_IN_USE,
		"same key twice is refused");

	BSecureBuffer ringKey;
	CHECK(flat_password_key(kRingPassword, B_KEY_PURPOSE_KEYRING, "", NULL,
		ringKey) == B_OK, "flatten keyring password");
	CHECK(mail->Unlock(NULL) == B_OK, "unlock new mail keyring");
	CHECK(mail->SetUnlockKey(ringKey.Data(), ringKey.Size()) == B_OK,
		"give the mail keyring its own password");
	CHECK(add_password(*mail, kMailPassword, B_KEY_PURPOSE_GENERIC,
		"imap", "someone") == B_OK, "add key to the mail keyring");

	master->Lock();
	mail->Lock();
	CHECK(!master->IsUnlocked() && !mail->IsUnlocked(), "keyrings locked");

	CHECK(save_store(keyrings, path.String(), id, masterKey) == B_OK,
		"write format 3 store");
	CHECK(file_version(path.String()) == kR5KSStoreFormatVersion,
		"file is format 3");
	BString newPath(path);
	newPath << kR5KSNewFileSuffix;
	CHECK(!exists(newPath.String()), "no .new file left after a write");
	CHECK(!file_contains(path.String(), kWifiPassword)
		&& !file_contains(path.String(), kMailPassword),
		"no password in the file in the clear");

	KeyringList loaded(20);
	uint32 version = 0;
	CHECK(load_store(loaded, path.String(), id, masterKey, &version) == B_OK
		&& version == kR5KSStoreFormatVersion, "read format 3 store");
	Keyring* loadedMaster = find_keyring(loaded, "Master");
	Keyring* loadedMail = find_keyring(loaded, "Mail");
	CHECK(loadedMaster != NULL && loadedMail != NULL, "both keyrings read");
	if (loadedMaster == NULL || loadedMail == NULL)
		return;

	CHECK(loadedMaster->Unlock(NULL) == B_OK, "unlock read master");
	CHECK(has_password(*loadedMaster, "MyNetwork", NULL, kWifiPassword),
		"Wi-Fi password survives");
	CHECK(has_password(*loadedMaster, "mail.example.org", "someone",
		kMailPassword), "mail password survives");

	CHECK(loadedMail->HasUnlockKey(), "mail keyring keeps its password");
	CHECK(loadedMail->Unlock(NULL) == B_BAD_VALUE,
		"mail keyring does not open without a password");
	BSecureBuffer wrongKey;
	flat_password_key("wrong", B_KEY_PURPOSE_KEYRING, "", NULL, wrongKey);
	CHECK(loadedMail->Unlock(&wrongKey) == B_NOT_ALLOWED,
		"mail keyring does not open with a wrong password");
	CHECK(loadedMail->Unlock(&ringKey) == B_OK,
		"mail keyring opens with its password");
	CHECK(has_password(*loadedMail, "imap", "someone", kMailPassword),
		"key in the mail keyring survives");

	// 4. Enumeration, removal, and the master keyring entry.
	KeyView view;
	CHECK(loadedMaster->FindKey(B_KEY_TYPE_ANY, B_KEY_PURPOSE_ANY, 1, view)
		== B_OK, "second key listed");
	CHECK(loadedMaster->FindKey(B_KEY_TYPE_ANY, B_KEY_PURPOSE_ANY, 2, view)
		== B_ENTRY_NOT_FOUND, "only two keys listed");
	CHECK(loadedMaster->FindKey(B_KEY_TYPE_PASSWORD, B_KEY_PURPOSE_NETWORK,
		0, view) == B_OK && view.identifier == "MyNetwork",
		"key found by type and purpose");

	BSecureBuffer removeKey;
	flat_password_key(kWifiPassword, B_KEY_PURPOSE_NETWORK, "MyNetwork",
		NULL, removeKey);
	CHECK(loadedMaster->RemoveKey("MyNetwork", removeKey.Data(),
		removeKey.Size()) == B_OK, "remove the Wi-Fi key");
	CHECK(!has_password(*loadedMaster, "MyNetwork", NULL, kWifiPassword),
		"Wi-Fi key gone");
	CHECK(has_password(*loadedMaster, "mail.example.org", "someone",
		kMailPassword), "other key kept");

	BSecureBuffer masterEntry;
	CHECK(r5_retag_key(loadedMail->UnlockKey(), "Keyrings", "Mail",
		masterEntry) == B_OK, "relabel the keyring password");
	CHECK(loadedMaster->AddKey("Keyrings", "Mail", B_KEY_TYPE_PASSWORD,
		B_KEY_PURPOSE_KEYRING, masterEntry.Data(), masterEntry.Size())
		== B_OK, "add the keyring password to the master keyring");
	loadedMail->Lock();
	KeyView entry;
	BSecureBuffer fromMaster;
	CHECK(loadedMaster->FindKey("Keyrings", "Mail", false, &entry) == B_OK
		&& fromMaster.SetTo(entry.flat, entry.flatSize) == B_OK
		&& loadedMail->Unlock(&fromMaster) == B_OK,
		"mail keyring opens with the master keyring's entry");
	CHECK(loadedMaster->RemoveKey("Keyrings", masterEntry.Data(),
		masterEntry.Size()) == B_OK, "remove the master keyring entry");
}


static void
test_conversion(const char* dir, const uint8* id,
	const BSecureBuffer& masterKey)
{
	BString path(dir);
	path << "/keystore_database";
	unlink(path.String());

	BMallocIO masterContainer;
	BMallocIO mailContainer;
	BMallocIO mailSealed;
	CHECK(old_container(kWifiPassword, B_KEY_PURPOSE_NETWORK, "MyNetwork",
		"", masterContainer) == B_OK, "old master container");
	CHECK(old_container(kMailPassword, B_KEY_PURPOSE_GENERIC, "imap",
		"someone", mailContainer) == B_OK, "old mail container");
	CHECK(old_sealed_body("Mail", kRingPassword, mailContainer, mailSealed)
		== B_OK, "old R5KR version 1 seal");

	BMessage masterData;
	masterData.AddString("name", "Master");
	masterData.AddBool("hasUnlockKey", false);
	masterData.AddData("data", B_RAW_TYPE, masterContainer.Buffer(),
		masterContainer.BufferLength());
	BMessage mailData;
	mailData.AddString("name", "Mail");
	mailData.AddBool("hasUnlockKey", true);
	mailData.AddData("data", B_RAW_TYPE, mailSealed.Buffer(),
		mailSealed.BufferLength());
	BMessage emptyData;
	emptyData.AddString("name", "Empty");
	emptyData.AddBool("hasUnlockKey", false);
	emptyData.AddBool("noData", true);
	BMessage oldStore;
	oldStore.AddUInt32("format", 1);
	oldStore.AddMessage("keyrings", &masterData);
	oldStore.AddMessage("keyrings", &mailData);
	oldStore.AddMessage("keyrings", &emptyData);
	CHECK(R5KeyStoreCrypto::WriteEncryptedDatabase(path.String(), id,
		masterKey, oldStore) == B_OK, "write format 2 store");
	CHECK(file_version(path.String()) == kR5KSEncryptedFormatVersion,
		"old file is format 2");

	// 3. A conversion that cannot be written: the old file stays.
	uint8* before = NULL;
	size_t beforeSize = 0;
	R5KeyStoreCrypto::ReadFileBounded(path.String(), &before, &beforeSize);
	BString newPath(path);
	newPath << kR5KSNewFileSuffix;
	mkdir(newPath.String(), 0700);
	{
		KeyringList keyrings(20);
		uint32 version = 0;
		CHECK(load_store(keyrings, path.String(), id, masterKey, &version)
			== B_OK && version == kR5KSEncryptedFormatVersion,
			"read format 2 store");
		CHECK(save_store(keyrings, path.String(), id, masterKey) != B_OK,
			"blocked conversion fails");
	}
	uint8* after = NULL;
	size_t afterSize = 0;
	R5KeyStoreCrypto::ReadFileBounded(path.String(), &after, &afterSize);
	CHECK(before != NULL && after != NULL && beforeSize == afterSize
		&& memcmp(before, after, beforeSize) == 0,
		"old file unchanged after a failed conversion");
	free(before);
	free(after);
	rmdir(newPath.String());

	// 2. The conversion, as keystore_server does it at the first unlock.
	{
		KeyringList keyrings(20);
		uint32 version = 0;
		CHECK(load_store(keyrings, path.String(), id, masterKey, &version)
			== B_OK && version == kR5KSEncryptedFormatVersion,
			"read format 2 store again");
		CHECK(keyrings.CountItems() == 3, "three keyrings read");
		CHECK(save_store(keyrings, path.String(), id, masterKey) == B_OK,
			"convert to format 3");
	}
	CHECK(file_version(path.String()) == kR5KSStoreFormatVersion,
		"file is format 3 after the conversion");
	CHECK(!exists(newPath.String()), "no .new file left after a conversion");

	// Read the converted store, as after a restart.
	KeyringList keyrings(20);
	uint32 version = 0;
	CHECK(load_store(keyrings, path.String(), id, masterKey, &version)
		== B_OK && version == kR5KSStoreFormatVersion,
		"read converted store");
	Keyring* master = find_keyring(keyrings, "Master");
	Keyring* mail = find_keyring(keyrings, "Mail");
	Keyring* empty = find_keyring(keyrings, "Empty");
	CHECK(master != NULL && mail != NULL && empty != NULL,
		"all keyrings converted");
	if (master == NULL || mail == NULL || empty == NULL)
		return;

	CHECK(master->Unlock(NULL) == B_OK
		&& has_password(*master, "MyNetwork", "", kWifiPassword),
		"Wi-Fi password survives the conversion");
	CHECK(empty->Unlock(NULL) == B_OK, "empty keyring opens");

	BSecureBuffer ringKey;
	flat_password_key(kRingPassword, B_KEY_PURPOSE_KEYRING, "", NULL,
		ringKey);
	status_t unlockStatus = mail->Unlock(&ringKey);
	if (unlockStatus != B_OK)
		fprintf(stderr, "  converted Mail keyring: Unlock() = %s\n",
			strerror(unlockStatus));
	CHECK(unlockStatus == B_OK,
		"keyring with its own password opens after the conversion");
	CHECK(has_password(*mail, "imap", "someone", kMailPassword),
		"key in that keyring survives the conversion");

	// Locked and saved: now sealed as R5KR version 2; read and open again.
	master->Lock();
	mail->Lock();
	empty->Lock();
	CHECK(save_store(keyrings, path.String(), id, masterKey) == B_OK,
		"save after opening");
	KeyringList again(20);
	CHECK(load_store(again, path.String(), id, masterKey, &version) == B_OK,
		"read saved store");
	Keyring* mailAgain = find_keyring(again, "Mail");
	CHECK(mailAgain != NULL, "Mail keyring read again");
	if (mailAgain == NULL)
		return;
	unlockStatus = mailAgain->Unlock(&ringKey);
	if (unlockStatus != B_OK)
		fprintf(stderr, "  saved Mail keyring: Unlock() = %s\n",
			strerror(unlockStatus));
	CHECK(unlockStatus == B_OK,
		"keyring with its own password opens after it was saved again");
	CHECK(has_password(*mailAgain, "imap", "someone", kMailPassword),
		"key in that keyring survives the second save");
}


static void
test_wipe_field()
{
	BMessage message;
	message.AddData("key", B_RAW_TYPE, "secret", 6);
	const void* data = NULL;
	ssize_t size = 0;
	CHECK(message.FindData("key", B_RAW_TYPE, &data, &size) == B_OK
		&& size == 6, "field added");
	r5_wipe_message_field(message, "key");
	bool zero = true;
	for (ssize_t i = 0; i < size; i++)
		zero = zero && ((const uint8*)data)[i] == 0;
	CHECK(zero, "field wiped where it lies");
	r5_wipe_message(message);
	CHECK(message.IsEmpty(), "message emptied");
}


int
main()
{
	char dir[128];
	snprintf(dir, sizeof(dir), "/tmp/r5-keyring-format-%d", (int)getpid());
	CHECK(mkdir(dir, 0700) == 0, "make test folder");

	uint8 id[kR5KSIdSize];
	BSecureBuffer masterKey;
	CHECK(BRandom::Fill(id, sizeof(id)) == B_OK
		&& BRandom::Fill(masterKey, BSealedData::kKeySize) == B_OK,
		"random master key");

	test_new_format(dir, id, masterKey);
	test_conversion(dir, id, masterKey);
	test_wipe_field();

	BString path(dir);
	path << "/keystore_database";
	unlink(path.String());
	rmdir(dir);

	if (sFailures == 0) {
		printf("ALL KEYRING FORMAT TESTS PASSED\n");
		return 0;
	}
	fprintf(stderr, "%d KEYRING FORMAT TEST(S) FAILED\n", sFailures);
	return 1;
}
