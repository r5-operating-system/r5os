/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5People.h"

#include <stdio.h>
#include <sys/stat.h>

#include <File.h>

#include <R5PrintServer.h>


static const char* kPeopleFile
	= "/boot/system/settings/print_server_people";


static BString
key_for(uid_t uid)
{
	BString key;
	key.SetToFormat("uid %d", (int)uid);
	return key;
}


R5People::R5People()
{
}


void
R5People::Load()
{
	fPeople.MakeEmpty();
	BFile file(kPeopleFile, B_READ_ONLY);
	if (file.InitCheck() == B_OK)
		fPeople.Unflatten(&file);
}


status_t
R5People::Save()
{
	BFile file(kPeopleFile, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	file.SetPermissions(S_IRUSR | S_IWUSR);
	return fPeople.Flatten(&file);
}


BMessage
R5People::_Entry(uid_t uid) const
{
	BMessage entry;
	fPeople.FindMessage(key_for(uid).String(), &entry);
	return entry;
}


void
R5People::_SetEntry(uid_t uid, const BMessage& entry)
{
	BString key = key_for(uid);
	fPeople.RemoveName(key.String());
	fPeople.AddMessage(key.String(), &entry);
}


BString
R5People::Mode(uid_t uid) const
{
	return _Entry(uid).GetString("mode", "");
}


BString
R5People::Fixed(uid_t uid) const
{
	return _Entry(uid).GetString("printer", "");
}


BString
R5People::LastUsed(uid_t uid) const
{
	return _Entry(uid).GetString("last used", "");
}


void
R5People::SetChoice(uid_t uid, const char* mode, const char* printer)
{
	BMessage entry = _Entry(uid);
	entry.RemoveName("mode");
	entry.AddString("mode", mode);
	entry.RemoveName("printer");
	if (printer != NULL && printer[0] != '\0')
		entry.AddString("printer", printer);
	_SetEntry(uid, entry);
}


void
R5People::SetLastUsed(uid_t uid, const char* printer)
{
	BMessage entry = _Entry(uid);
	entry.RemoveName("last used");
	entry.AddString("last used", printer);
	_SetEntry(uid, entry);
}


void
R5People::RenamePrinter(const char* oldName, const char* newName)
{
	char* name;
	type_code type;
	for (int32 i = 0; fPeople.GetInfo(B_MESSAGE_TYPE, i, &name, &type)
			== B_OK; i++) {
		BMessage entry;
		if (fPeople.FindMessage(name, &entry) != B_OK)
			continue;
		bool changed = false;
		const char* fields[] = { "printer", "last used" };
		for (size_t f = 0; f < sizeof(fields) / sizeof(fields[0]); f++) {
			BString value = entry.GetString(fields[f], "");
			if (value != oldName)
				continue;
			entry.RemoveName(fields[f]);
			if (newName != NULL)
				entry.AddString(fields[f], newName);
			changed = true;
		}
		if (changed)
			fPeople.ReplaceMessage(name, &entry);
	}
}


void
R5People::ForgetPrinter(const char* name)
{
	RenamePrinter(name, NULL);
}
