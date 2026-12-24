/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Private: tells programs something and waits until they are done with it.
 * The power service uses it for the watching programs, and libr5power.so for
 * the targets inside one program (docs/POWER.md, section 6).
 */
#ifndef _R5_POWER_TELL_H
#define _R5_POWER_TELL_H


#include <new>
#include <vector>

#include <Message.h>
#include <Messenger.h>
#include <OS.h>


struct power_tell_call {
	BMessenger	target;
	BMessage	message;
	bigtime_t	deadline;
	thread_id	thread;
	status_t	status;
};


static inline status_t
power_tell_thread(void* data)
{
	power_tell_call* call = (power_tell_call*)data;
	bigtime_t left = call->deadline - system_time();
	if (left < 1)
		left = 1;
	// A program need not answer. libbe answers for it (B_NO_REPLY) as soon
	// as the message is deleted, so when MessageReceived() returns. A
	// program that needs longer keeps the message with
	// DetachCurrentMessage() and deletes it when it is done.
	BMessage reply;
	call->status = call->target.SendMessage(&call->message, &reply, left,
		left);
	return B_OK;
}


/*!	Sends \a message to all \a targets at the same time and waits until each
	of them is done with it, at most \a timeout for all together. Returns how
	many were not done; those are in \a _late. A target that is gone counts as
	done. Not from the looper of one of the targets.
*/
static inline int32
power_tell_and_wait(const std::vector<BMessenger>& targets,
	const BMessage& message, bigtime_t timeout,
	std::vector<BMessenger>* _late = NULL)
{
	const bigtime_t deadline = system_time() + timeout;
	std::vector<power_tell_call*> calls;
	for (size_t i = 0; i < targets.size(); i++) {
		power_tell_call* call = new(std::nothrow) power_tell_call;
		if (call == NULL)
			break;
		call->target = targets[i];
		call->message = message;
		call->deadline = deadline;
		call->status = B_OK;
		call->thread = spawn_thread(&power_tell_thread, "tell power change",
			B_NORMAL_PRIORITY, call);
		if (call->thread < 0 || resume_thread(call->thread) != B_OK) {
			// It hears it, but nobody waits for it.
			if (call->thread >= 0)
				kill_thread(call->thread);
			call->target.SendMessage(&call->message, (BHandler*)NULL, 0);
			delete call;
			continue;
		}
		calls.push_back(call);
	}

	int32 late = 0;
	for (size_t i = 0; i < calls.size(); i++) {
		status_t result;
		wait_for_thread(calls[i]->thread, &result);
			// ends at the deadline
		if (calls[i]->status == B_TIMED_OUT
			|| calls[i]->status == B_WOULD_BLOCK) {
			late++;
			if (_late != NULL)
				_late->push_back(calls[i]->target);
		}
		delete calls[i];
	}
	return late;
}


#endif	// _R5_POWER_TELL_H
