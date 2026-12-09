/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "HostName.h"

#include "AccountAdmin.h"

#include <Message.h>
#include <Messenger.h>
#include <R5Admin.h>
#include <String.h>

#include <string.h>
#include <unistd.h>


// Login writes the machine settings (kMsgAdminWriteMachineFile).
static const char* kLoginSignature = "application/x-vnd.Haiku-Login";


status_t
settings_set_host_name(const char* name)
{
	if (name == NULL || name[0] == '\0')
		return B_BAD_VALUE;
	if (geteuid() == 0)
		return sethostname(name, strlen(name)) == 0 ? B_OK : B_ERROR;

	// The file as sethostname() writes it: the name and a newline.
	BString content(name);
	content << "\n";
	BMessage request(kMsgAdminWriteMachineFile);
	request.AddString("target", "network/hostname");
	request.AddData("data", B_RAW_TYPE, content.String(), content.Length());
	BMessenger login(kLoginSignature);
	if (!login.IsValid())
		return B_PERMISSION_DENIED;
	BMessage reply;
	status_t status = r5_admin_send(login, &request, &reply);
	if (status != B_OK)
		return status;
	return reply.GetInt32("error", B_PERMISSION_DENIED);
}
