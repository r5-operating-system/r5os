/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Who asked: the userlandfs server runs as uid 0, and the kernel puts the
 * uid and group of the calling thread in every request. The FUSE layer of
 * userlandfs reads them the same way for its fuse_context.
 */


#include "RequestThread.h"

#include "caller.h"


using namespace UserlandFS;


bool
archivefs_caller(uid_t* _user, gid_t* _group)
{
	RequestThread* thread = RequestThread::GetCurrentThread();
	if (thread == NULL)
		return false;
	RequestThreadContext* context = thread->GetContext();
	if (context == NULL || context->GetRequest() == NULL)
		return false;
	*_user = context->GetRequest()->user;
	*_group = context->GetRequest()->group;
	return true;
}
