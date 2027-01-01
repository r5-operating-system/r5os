/*
 * Copyright 2018-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "AppUtils.h"

#include <AppFileInfo.h>
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <AutoLocker.h>
#include <Locker.h>
#include <image.h>
// SPDX-SnippetEnd
#include <MenuItem.h>
#include <Roster.h>
#include <String.h>

#include "HaikuDepotConstants.h"
#include "Logger.h"


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
static BLocker sReportTargetLock("report target");
static BMessenger sReportTarget;


/*static*/ void
AppUtils::SetReportTarget(const BMessenger& target)
{
	AutoLocker<BLocker> locker(&sReportTargetLock);
	sReportTarget = target;
}


/*static*/ BMessenger
AppUtils::ReportTarget()
{
	AutoLocker<BLocker> locker(&sReportTargetLock);
	return sReportTarget;
}


/*static*/ status_t
AppUtils::PostReport(BMessage* message)
{
	BMessenger target = ReportTarget();
	if (!target.IsValid()) {
		HDINFO("no report target; the report [%c%c%c%c] is only logged",
			static_cast<char>(message->what >> 24), static_cast<char>(message->what >> 16),
			static_cast<char>(message->what >> 8), static_cast<char>(message->what));
		return B_NO_INIT;
	}
	return target.SendMessage(message);
}


/*! This method can be called to pop up an error in the user interface;
    typically in a background thread.
 */

/*static*/ void
AppUtils::NotifySimpleError(const SimpleAlert& alertSimple)
{
	HDERROR("%s: %s", alertSimple.Title().String(), alertSimple.Text().String());
	BMessage message(MSG_ALERT_SIMPLE_ERROR);
	if (alertSimple.Archive(&message) != B_OK)
		HDERROR("unable to archive alert");
	else
		PostReport(&message);
}


/*static*/ void
AppUtils::NotifySimpleInfo(const SimpleAlert& alertSimple)
{
	HDINFO("%s: %s", alertSimple.Title().String(), alertSimple.Text().String());
	BMessage message(MSG_ALERT_SIMPLE_INFO);
	if (alertSimple.Archive(&message) != B_OK)
		HDERROR("unable to archive alert");
	else
		PostReport(&message);
}
// SPDX-SnippetEnd


/*static*/ status_t
AppUtils::MarkItemWithKeyValueInMenuOrFirst(BMenu* menu, const BString& key, const BString& value)
{
	status_t result = AppUtils::MarkItemWithKeyValueInMenu(menu, key, value);
	if (result != B_OK && menu->CountItems() > 0)
		menu->ItemAt(0)->SetMarked(true);
	return result;
}


/*static*/ status_t
AppUtils::MarkItemWithKeyValueInMenu(BMenu* menu, const BString& key, const BString& value)
{
	if (menu->CountItems() == 0)
		HDFATAL("menu contains no items; not able to mark the item");

	int32 index = AppUtils::IndexOfKeyValueInMenu(menu, key, value);

	if (index == -1) {
		HDINFO("unable to find the menu item with [%s] = [%s]", key.String(), value.String());
		return B_ERROR;
	}

	menu->ItemAt(index)->SetMarked(true);
	return B_OK;
}


/*static*/ int32
AppUtils::IndexOfKeyValueInMenu(BMenu* menu, const BString& key, const BString& value)
{
	BString itemCode;
	for (int32 i = 0; i < menu->CountItems(); i++) {
		if (AppUtils::GetValueForKeyAtIndexInMenu(menu, i, key, &itemCode) == B_OK) {
			if (itemCode == value)
				return i;
		}
	}

	return -1;
}


/*static*/ status_t
AppUtils::GetValueForKeyAtIndexInMenu(BMenu* menu, int32 index, const BString& key, BString* result)
{
	BMessage *itemMessage = menu->ItemAt(index)->Message();
	if (itemMessage == NULL)
		return B_ERROR;
	return itemMessage->FindString(key, result);
}


/*static*/ status_t
AppUtils::GetAppVersionString(BString& result)
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The program's own file, without asking be_app: the engine also runs
	// where no BApplication exists.
	image_info imageInfo;
	int32 cookie = 0;
	bool found = false;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &imageInfo) == B_OK) {
		if (imageInfo.type == B_APP_IMAGE) {
			found = true;
			break;
		}
	}

	if (!found) {
		HDERROR("Unable to get the application info");
		return B_ERROR;
	}

	BFile file(imageInfo.name, B_READ_ONLY);
// SPDX-SnippetEnd

	if (file.InitCheck() != B_OK) {
		HDERROR("Unable to access the application info file");
		return B_ERROR;
	}

	BAppFileInfo appFileInfo(&file);
	version_info versionInfo;

	if (appFileInfo.GetVersionInfo(
			&versionInfo, B_APP_VERSION_KIND) != B_OK) {
		HDERROR("Unable to establish the application version");
		return B_ERROR;
	}

	result.SetToFormat("%" B_PRId32 ".%" B_PRId32 ".%" B_PRId32,
		versionInfo.major, versionInfo.middle, versionInfo.minor);

	return B_OK;
}
