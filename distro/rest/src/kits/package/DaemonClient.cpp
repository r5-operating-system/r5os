/*
 * Copyright 2013-2014, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold <ingo_weinhold@gmx.de>
 */


#include <package/DaemonClient.h>

#include <time.h>

#include <Directory.h>
#include <Entry.h>
#include <package/CommitTransactionResult.h>
#include <package/InstallationLocationInfo.h>
#include <package/PackageInfo.h>

#include <package/ActivationTransaction.h>
#include <package/PackagesDirectoryDefs.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Catalog.h>
#include <R5Admin.h>

#include <Application.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DaemonClient"


static const uint32 kMsgR5CreateTransaction = 'r5ct';
// SPDX-SnippetEnd


namespace BPackageKit {
namespace BPrivate {


BDaemonClient::BDaemonClient()
	:
	fDaemonMessenger()
{
}


BDaemonClient::~BDaemonClient()
{
}


status_t
BDaemonClient::GetInstallationLocationInfo(
	BPackageInstallationLocation location, BInstallationLocationInfo& _info)
{
	status_t error = _InitMessenger();
	if (error != B_OK)
		return error;

	BMessage request(B_MESSAGE_GET_INSTALLATION_LOCATION_INFO);
	error = request.AddInt32("location", location);
	if (error != B_OK)
		return error;

	// Get our filesystem root node. If we are in a chroot this is not the same
	// as the package_daemon root node, so we must provide it.
	struct stat st;
	if (stat("/boot", &st) == 0) {
		error = request.AddInt32("volume", st.st_dev);
		if (error != B_OK)
			return error;
		error = request.AddInt64("root", st.st_ino);
		if (error != B_OK)
			return error;
	}

	// send the request
	BMessage reply;
	error = fDaemonMessenger.SendMessage(&request, &reply);
	if (error != B_OK)
		return error;
	if (reply.what != B_MESSAGE_GET_INSTALLATION_LOCATION_INFO_REPLY)
		return B_BAD_REPLY;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// package_daemon could not read the installed packages (#5393).
	int32 replyError;
	if (reply.FindInt32("error", &replyError) == B_OK)
		return replyError < 0 ? (status_t)replyError : B_ERROR;
// SPDX-SnippetEnd

	// extract the location info
	int32 baseDirectoryDevice;
	int64 baseDirectoryNode;
	int32 packagesDirectoryDevice;
	int64 packagesDirectoryNode;
	int64 changeCount;
	BPackageInfoSet latestActivePackages;
	BPackageInfoSet latestInactivePackages;
	if ((error = reply.FindInt32("base directory device", &baseDirectoryDevice))
			!= B_OK
		|| (error = reply.FindInt64("base directory node", &baseDirectoryNode))
			!= B_OK
		|| (error = reply.FindInt32("packages directory device",
			&packagesDirectoryDevice)) != B_OK
		|| (error = reply.FindInt64("packages directory node",
			&packagesDirectoryNode)) != B_OK
		|| (error = _ExtractPackageInfoSet(reply, "latest active packages",
			latestActivePackages)) != B_OK
		|| (error = _ExtractPackageInfoSet(reply, "latest inactive packages",
			latestInactivePackages)) != B_OK
		|| (error = reply.FindInt64("change count", &changeCount)) != B_OK) {
		return error;
	}

	BPackageInfoSet currentlyActivePackages;
	error = _ExtractPackageInfoSet(reply, "currently active packages",
		currentlyActivePackages);
	if (error != B_OK && error != B_NAME_NOT_FOUND)
		return error;

	BString activeStateName;
	error = reply.FindString("active state", &activeStateName);
	if (error != B_OK && error != B_NAME_NOT_FOUND)
		return error;

	_info.Unset();
	_info.SetLocation(location);
	_info.SetBaseDirectoryRef(node_ref(baseDirectoryDevice, baseDirectoryNode));
	_info.SetPackagesDirectoryRef(
		node_ref(packagesDirectoryDevice, packagesDirectoryNode));
	_info.SetLatestActivePackageInfos(latestActivePackages);
	_info.SetLatestInactivePackageInfos(latestInactivePackages);
	_info.SetCurrentlyActivePackageInfos(currentlyActivePackages);
	_info.SetActiveStateName(activeStateName);
	_info.SetChangeCount(changeCount);

	return B_OK;
}


status_t
BDaemonClient::CommitTransaction(const BActivationTransaction& transaction,
	BCommitTransactionResult& _result)
{
	if (transaction.InitCheck() != B_OK)
		return B_BAD_VALUE;

	status_t error = _InitMessenger();
	if (error != B_OK)
		return error;

	// send the request
	BMessage request(B_MESSAGE_COMMIT_TRANSACTION);
	error = transaction.Archive(&request);
	if (error != B_OK)
		return error;

	BMessage reply;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	error = r5_admin_send(fDaemonMessenger, &request, &reply,
		B_INFINITE_TIMEOUT);
	if (error != B_OK)
		return error;
// SPDX-SnippetEnd
	if (reply.what != B_MESSAGE_COMMIT_TRANSACTION_REPLY)
		return B_ERROR;

	// extract the result
	error = _result.ExtractFromMessage(reply);
	if (error == B_OK && _result.Error() == B_TRANSACTION_INTERNAL_ERROR
		&& _result.SystemError() == B_NOT_ALLOWED) {
		return B_NOT_ALLOWED;
	}
	return error;
}


status_t
BDaemonClient::CreateTransaction(BPackageInstallationLocation location,
	BActivationTransaction& _transaction, BDirectory& _transactionDirectory)
{
	// get an info for the location
	BInstallationLocationInfo info;
	status_t error = GetInstallationLocationInfo(location, info);
	if (error != B_OK)
		return error;

	// open admin directory
	entry_ref entryRef;
	entryRef.device = info.PackagesDirectoryRef().device;
	entryRef.directory = info.PackagesDirectoryRef().node;
	error = entryRef.set_name(PACKAGES_DIRECTORY_ADMIN_DIRECTORY);
	if (error != B_OK)
		return error;

	BDirectory adminDirectory;
	error = adminDirectory.SetTo(&entryRef);
	if (error != B_OK)
		return error;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Ask package_daemon over its kernel-verified admin port to create the
	// transaction directory (owned by the caller, mode 0700) so non-root
	// administrators can install/update system packages while non-admins are
	// refused.
	// The administrator prompt (2 Dec 2026): a program with windows
	// (HaikuDepot, SoftwareUpdater) asks the person at the screen before it
	// changes the system packages; package_daemon only takes the request
	// with a Yes. pkgman in Terminal has no be_app and gets the refusal
	// text, with "use sudo".
	if (location == B_PACKAGE_INSTALLATION_LOCATION_SYSTEM && geteuid() != 0
		&& be_app != NULL) {
		BAdminKit::BAdminRequest elevation(
			B_TRANSLATE("Install or update software"));
		error = elevation.Go();
		if (error == B_CANCELED || error == B_TIMED_OUT)
			return B_CANCELED;
		if (error != B_OK)
			return B_NOT_ALLOWED;
	}

	BMessage createRequest(kMsgR5CreateTransaction);
	error = createRequest.AddInt32("location", location);
	if (error != B_OK)
		return error;

	struct stat st;
	if (stat("/boot", &st) == 0) {
		createRequest.AddInt32("volume", st.st_dev);
		createRequest.AddInt64("root", st.st_ino);
	}

	BMessage createReply;
	error = r5_admin_send(fDaemonMessenger, &createRequest, &createReply);
	if (error != B_OK)
		return error;

	status_t replyStatus = createReply.GetInt32("status", B_ERROR);
	if (replyStatus != B_OK)
		return replyStatus;

	BString directoryName;
	int64 changeCount = info.ChangeCount();
	if ((error = createReply.FindString("directory name", &directoryName))
			!= B_OK) {
		return error;
	}
	createReply.FindInt64("change count", &changeCount);

	error = _transactionDirectory.SetTo(&adminDirectory, directoryName);
	if (error != B_OK)
		return error;

	// init the transaction
	error = _transaction.SetTo(location, changeCount, directoryName);
	if (error != B_OK) {
		_transactionDirectory.Unset();
		return error;
	}
// SPDX-SnippetEnd

	return B_OK;
}


status_t
BDaemonClient::_InitMessenger()
{
	if (fDaemonMessenger.IsValid())
		return B_OK;

		// get the package daemon's address
	status_t error;
	fDaemonMessenger = BMessenger(B_PACKAGE_DAEMON_APP_SIGNATURE, -1, &error);
	return error;
}


status_t
BDaemonClient::_ExtractPackageInfoSet(const BMessage& message,
	const char* field, BPackageInfoSet& _infos)
{
	// get the number of items
	type_code type;
	int32 count;
	if (message.GetInfo(field, &type, &count) != B_OK) {
		// the field is missing
		return B_OK;
	}
	if (type != B_MESSAGE_TYPE)
		return B_BAD_DATA;

	for (int32 i = 0; i < count; i++) {
		BMessage archive;
		status_t error = message.FindMessage(field, i, &archive);
		if (error != B_OK)
			return error;

		BPackageInfo info(&archive, &error);
		if (error != B_OK)
			return error;

		error = _infos.AddInfo(info);
		if (error != B_OK)
			return error;
	}

	return B_OK;
}


}	// namespace BPrivate
}	// namespace BPackageKit
