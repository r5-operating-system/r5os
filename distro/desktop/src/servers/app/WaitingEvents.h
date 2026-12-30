/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Events for programs that have no room for them now.
 */
#ifndef WAITING_EVENTS_H
#define WAITING_EVENTS_H


#include <new>

#include <Input.h>
#include <InterfaceDefs.h>
#include <Message.h>
#include <Messenger.h>
#include <ObjectList.h>
#include <OS.h>

#include <MessengerPrivate.h>


/*!	EventDispatcher never waits for a program. When the port of a window is
	full, the event is kept here and sent when there is room, so that a key or
	a mouse button is not down forever because its release got lost (#6505).

	The events for one target stay in order. A program that never reads its
	port costs a limited amount of memory. Not locked: it is only used by the
	event loop.
*/
class WaitingEvents {
public:
								WaitingEvents();

			bool				IsEmpty() const
									{ return fEvents.IsEmpty(); }
			int32				CountEvents() const
									{ return fEvents.CountItems(); }

			status_t			Send(const BMessenger& target,
									BMessage* event);
			void				SendWaiting();

			// when to call SendWaiting() again
			bigtime_t			Timeout() const
									{ return IsEmpty()
										? B_INFINITE_TIMEOUT : fDelay; }

private:
			enum event_kind {
				KEEP,
					// a release, or what a program must not miss
				PRESS,
					// kept in half of the room only
				REPLACE,
					// only the last one matters
				DROP
			};

			struct waiting_event {
				waiting_event(const BMessenger& target,
						const BMessage& message, event_kind kind)
					:
					target(target),
					message(message),
					kind(kind)
				{
				}

				BMessenger	target;
				BMessage	message;
				event_kind	kind;
			};

	static	event_kind			_KindOf(const BMessage& event);
	static	event_kind			_KindOfPhase(int32 phase, event_kind changed);
			bool				_Keep(const BMessenger& target,
									const BMessage& event);
			int32				_CountFor(const BMessenger& target, int32 end,
									waiting_event** _last = NULL) const;

private:
	static	const int32			kMaxPerTarget = 128;
	static	const int32			kMaxEvents = 1024;
	static	const bigtime_t		kMinDelay = 20000;
	static	const bigtime_t		kMaxDelay = 320000;

			BObjectList<waiting_event, true> fEvents;
			bigtime_t			fDelay;
};


inline
WaitingEvents::WaitingEvents()
	:
	fEvents(10),
	fDelay(kMinDelay)
{
}


/*!	Sends the event, or keeps it. An error means that it is lost:
	B_WOULD_BLOCK when there was no room anywhere, B_BAD_PORT_ID when the
	target is gone.
*/
inline status_t
WaitingEvents::Send(const BMessenger& target, BMessage* event)
{
	// Nothing may overtake what waits already.
	status_t status = B_WOULD_BLOCK;
	if (_CountFor(target, fEvents.CountItems()) == 0)
		status = target.SendMessage(event, (BHandler*)NULL, 0);
	if (status == B_WOULD_BLOCK && _Keep(target, *event))
		return B_OK;

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 DruSatori
// SPDX-License-Identifier: MIT
/*!	Sends what there is room for now, in order for each target. The events of
	a target that is gone are dropped.
*/
inline void
WaitingEvents::SendWaiting()
{
	bool sent = false;
	for (int32 i = 0; i < fEvents.CountItems();) {
		waiting_event* event = fEvents.ItemAt(i);

		// Look for room first: a large message is sent in an area, which
		// stays in the target's team if the port turns out to be full.
		port_info info;
		if (_CountFor(event->target, i) > 0
			|| (get_port_info(BMessenger::Private(event->target).Port(), &info)
					== B_OK && info.queue_count >= info.capacity)
			|| event->target.SendMessage(&event->message, (BHandler*)NULL, 0)
				== B_WOULD_BLOCK) {
			i++;
			continue;
		}

		delete fEvents.RemoveItemAt(i);
		sent = true;
	}

	// A program can stand still for hours, in the debugger for example.
	fDelay = sent ? kMinDelay : min_c(fDelay * 2, kMaxDelay);
}


/*!	Counts the events for \a target among the first \a end ones. */
inline int32
WaitingEvents::_CountFor(const BMessenger& target, int32 end,
	waiting_event** _last) const
{
	int32 count = 0;
	for (int32 i = 0; i < end; i++) {
		waiting_event* event = fEvents.ItemAt(i);
		if (event->target == target) {
			count++;
			if (_last != NULL)
				*_last = event;
		}
	}

	return count;
}
// SPDX-SnippetEnd


inline WaitingEvents::event_kind
WaitingEvents::_KindOfPhase(int32 phase, event_kind changed)
{
	switch (phase) {
		case B_WHEEL_PHASE_BEGAN:
			return PRESS;
		case B_WHEEL_PHASE_ENDED:
			return KEEP;
		default:
			return changed;
	}
}


inline WaitingEvents::event_kind
WaitingEvents::_KindOf(const BMessage& event)
{
	switch (event.what) {
		case B_MOUSE_IDLE:
			return DROP;

		case B_MOUSE_DOWN:
		case B_KEY_DOWN:
		case B_UNMAPPED_KEY_DOWN:
			// A key that repeats must not take the room of its release.
			return PRESS;

		case B_MOUSE_MOVED:
			return REPLACE;

		case B_MOUSE_WHEEL_CHANGED:
			return _KindOfPhase(event.GetInt32("be:wheel_phase",
				B_WHEEL_PHASE_NONE), DROP);

		case B_PINCH_CHANGED:
			return _KindOfPhase(event.GetInt32("be:pinch_phase",
				B_WHEEL_PHASE_NONE), REPLACE);

		case B_TOUCH_CHANGED:
		{
			// all fingers that are down, each with its phase
			event_kind kind = REPLACE;
			int32 phase;
			for (int32 i = 0; event.FindInt32("be:touch_phase", i, &phase)
					== B_OK; i++) {
				if (phase == B_TOUCH_PHASE_ENDED
					|| phase == B_TOUCH_PHASE_CANCELED)
					return KEEP;
				if (phase == B_TOUCH_PHASE_BEGAN)
					kind = PRESS;
			}
			return kind;
		}

		default:
			return KEEP;
	}
}


inline bool
WaitingEvents::_Keep(const BMessenger& target, const BMessage& event)
{
	event_kind kind = _KindOf(event);
	if (kind == DROP)
		return false;

	waiting_event* last = NULL;
	int32 count = _CountFor(target, fEvents.CountItems(), &last);
	if (kind == REPLACE && last != NULL && last->kind == REPLACE
		&& last->message.what == event.what) {
		last->message = event;
		return true;
	}

	if (fEvents.CountItems() >= kMaxEvents
		|| count >= (kind == KEEP ? kMaxPerTarget : kMaxPerTarget / 2))
		return false;

	waiting_event* waiting
		= new(std::nothrow) waiting_event(target, event, kind);
	if (waiting == NULL || !fEvents.AddItem(waiting)) {
		delete waiting;
		return false;
	}

	fDelay = kMinDelay;
	return true;
}


#endif	// WAITING_EVENTS_H
