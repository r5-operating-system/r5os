/*
 * Copyright 2003-2016, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Copyright 2005-2008, Ingo Weinhold, bonefish@users.sf.net.
 * Copyright 2010, Clemens Zeidler, haiku@clemens-zeidler.de.
 *
 * Distributed under the terms of the MIT License.
 */


#include <fs/node_monitor.h>

#include <stddef.h>
#include <stdlib.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
#include <unistd.h>
// SPDX-SnippetEnd

#include <AppDefs.h>
#include <NodeMonitor.h>

#include <fd.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <condition_variable.h>
#include <fs/r5_ref_access.h>
#include <heap.h>
#include <team.h>
#include <thread.h>
// SPDX-SnippetEnd
#include <lock.h>
#include <messaging.h>
#include <Notifications.h>
#include <vfs.h>
#include <util/AutoLock.h>
#include <util/DoublyLinkedList.h>
#include <util/KMessage.h>
#include <util/list.h>

#include "node_monitor_private.h"
#include "Vnode.h"


//#define TRACE_MONITOR
#ifdef TRACE_MONITOR
#	define TRACE(x) dprintf x
#else
#	define TRACE(x) ;
#endif


// ToDo: add more fine grained locking - maybe using a ref_count in the
//		node_monitor structure?
// ToDo: return another error code than B_NO_MEMORY if the team's maximum is hit


typedef struct monitor_listener monitor_listener;
typedef struct node_monitor node_monitor;

struct monitor_listener {
	list_link			context_link;
	io_context			*context;
	DoublyLinkedListLink<monitor_listener> monitor_link;
	NotificationListener *listener;
	uint32				flags;
	node_monitor		*monitor;
};

typedef DoublyLinkedList<monitor_listener, DoublyLinkedListMemberGetLink<
	monitor_listener, &monitor_listener::monitor_link> > MonitorListenerList;

struct node_monitor {
	node_monitor*		hash_link;
	dev_t				device;
	ino_t				node;
	MonitorListenerList	listeners;
};

struct interested_monitor_listener_list {
	MonitorListenerList::Iterator iterator;
	uint32				flags;
};

static UserMessagingMessageSender sNodeMonitorSender;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5: checked notices (docs/MULTIUSER.md, "Folders by reference"); defined
// in the section "R5 checked notices" below.
struct r5_notice_subject;
static void r5_subject_acquire(r5_notice_subject* subject);
static void r5_subject_release(r5_notice_subject* subject);

// which folders of a move the listener watches itself
enum {
	R5_KNOWN_FROM	= 0x01,
	R5_KNOWN_TO		= 0x02
};

static void r5_queue_watch_move(r5_notice_subject* subject, uint32 known,
	dev_t device, ino_t fromDirectory, const char* fromName,
	ino_t toDirectory, const char* toName, dev_t nodeDevice, ino_t node);
static void r5_permissions_changed();
// SPDX-SnippetEnd

class UserNodeListener : public UserMessagingListener {
	public:
		UserNodeListener(port_id port, int32 token)
			: UserMessagingListener(sNodeMonitorSender, port, token)
		{
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// R5: a listener of a team that is not uid 0 carries the subject
		// its cross-folder moves are checked for (the team and uid that
		// started the watch). Copies share it.
		UserNodeListener(const UserNodeListener& other)
			: UserMessagingListener(other)
		{
			fR5Subject = other.fR5Subject;
			if (fR5Subject != NULL)
				r5_subject_acquire(fR5Subject);
		}

		virtual ~UserNodeListener()
		{
			if (fR5Subject != NULL)
				r5_subject_release(fR5Subject);
		}

		//! Takes over the caller's reference to \a subject.
		void R5SetSubject(r5_notice_subject* subject)
		{
			if (fR5Subject != NULL)
				r5_subject_release(fR5Subject);
			fR5Subject = subject;
		}

		/*!	The same port and token, added by another team that is not
			uid 0: from now on the stricter check applies. */
		void R5AdoptSubject(const UserNodeListener& other)
		{
			if (fR5Subject != NULL || other.fR5Subject == NULL)
				return;
			fR5Subject = other.fR5Subject;
			r5_subject_acquire(fR5Subject);
		}

		r5_notice_subject* R5Subject() const
		{
			return fR5Subject;
		}
		// SPDX-SnippetEnd

		bool operator==(const NotificationListener& _other) const
		{
			const UserNodeListener* other
				= dynamic_cast<const UserNodeListener*>(&_other);
			return other != NULL && other->Port() == Port()
				&& other->Token() == Token();
		}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	private:
		UserNodeListener& operator=(const UserNodeListener& other);

		r5_notice_subject* fR5Subject = NULL;
	// SPDX-SnippetEnd
};

class NodeMonitorService : public NotificationService {
	public:
		NodeMonitorService();
		virtual ~NodeMonitorService();

		status_t InitCheck();

		status_t NotifyEntryCreatedOrRemoved(int32 opcode, dev_t device,
			ino_t directory, const char *name, ino_t node);
		status_t NotifyEntryMoved(dev_t device, ino_t fromDirectory,
			const char *fromName, ino_t toDirectory, const char *toName,
			ino_t node);
		status_t NotifyStatChanged(dev_t device, ino_t directory, ino_t node,
			uint32 statFields);
		status_t NotifyAttributeChanged(dev_t device, ino_t directory,
			ino_t node, const char *attribute, int32 cause);
		status_t NotifyUnmount(dev_t device);
		status_t NotifyMount(dev_t device, dev_t parentDevice,
			ino_t parentDirectory);

		status_t RemoveListeners(io_context *context);

		status_t AddListener(const KMessage *eventSpecifier,
			NotificationListener &listener);
		status_t UpdateListener(const KMessage *eventSpecifier,
			NotificationListener &listener);
		status_t RemoveListener(const KMessage *eventSpecifier,
			NotificationListener &listener);

		status_t AddListener(io_context *context, dev_t device, ino_t node,
			uint32 flags, NotificationListener &notificationListener);
		status_t RemoveListener(io_context *context, dev_t device, ino_t node,
			NotificationListener &notificationListener);

		status_t RemoveUserListeners(struct io_context *context,
			port_id port, uint32 token);
		status_t UpdateUserListener(io_context *context, dev_t device,
			ino_t node, uint32 flags, UserNodeListener &userListener);

		virtual const char* Name() { return "node monitor"; }

	private:
		void _RemoveMonitor(node_monitor *monitor, uint32 flags);
		status_t _RemoveListener(io_context *context, dev_t device, ino_t node,
			NotificationListener& notificationListener, bool isVolumeListener);
		void _RemoveListener(monitor_listener *listener);
		node_monitor *_MonitorFor(dev_t device, ino_t node,
			bool isVolumeListener);
		status_t _GetMonitor(io_context *context, dev_t device, ino_t node,
			bool addIfNecessary, node_monitor **_monitor,
			bool isVolumeListener);
		monitor_listener *_MonitorListenerFor(io_context* context,
			node_monitor* monitor, NotificationListener& notificationListener);
		status_t _AddMonitorListener(io_context *context,
			node_monitor* monitor, uint32 flags,
			NotificationListener& notificationListener);
		status_t _UpdateListener(io_context *context, dev_t device, ino_t node,
			uint32 flags, bool addFlags,
			NotificationListener &notificationListener);
		void _GetInterestedMonitorListeners(dev_t device, ino_t node,
			uint32 flags, interested_monitor_listener_list *interestedListeners,
			int32 &interestedListenerCount);
		void _GetInterestedVolumeListeners(dev_t device, uint32 flags,
			interested_monitor_listener_list *interestedListeners,
			int32 &interestedListenerCount);
		status_t _SendNotificationMessage(KMessage &message,
			interested_monitor_listener_list *interestedListeners,
			int32 interestedListenerCount);
		void _ResolveMountPoint(dev_t device, ino_t directory,
			dev_t& parentDevice, ino_t& parentDirectory);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t _R5SendMovedMessage(KMessage& message,
			interested_monitor_listener_list* interestedListeners,
			int32 interestedListenerCount, int32 fromIndex, int32 toIndex,
			dev_t device, ino_t fromDirectory, const char* fromName,
			ino_t toDirectory, const char* toName, dev_t nodeDevice,
			ino_t node);

	public:
		void R5RecheckWatches();

	private:
		// SPDX-SnippetEnd

		struct monitor_hash_key {
			dev_t	device;
			ino_t	node;
		};

		struct HashDefinition {
			typedef monitor_hash_key* KeyType;
			typedef	node_monitor ValueType;

			size_t HashKey(monitor_hash_key* key) const
				{ return _Hash(key->device, key->node); }
			size_t Hash(node_monitor *monitor) const
				{ return _Hash(monitor->device, monitor->node); }

			bool Compare(monitor_hash_key* key, node_monitor *monitor) const
			{
				return key->device == monitor->device
					&& key->node == monitor->node;
			}

			node_monitor*& GetLink(node_monitor* monitor) const
				{ return monitor->hash_link; }

			uint32 _Hash(dev_t device, ino_t node) const
			{
				return ((uint32)(node >> 32) + (uint32)node) ^ (uint32)device;
			}
		};

		typedef BOpenHashTable<HashDefinition> MonitorHash;

		struct VolumeHashDefinition {
			typedef dev_t KeyType;
			typedef	node_monitor ValueType;

			size_t HashKey(dev_t key) const
				{ return _Hash(key); }
			size_t Hash(node_monitor *monitor) const
				{ return _Hash(monitor->device); }

			bool Compare(dev_t key, node_monitor *monitor) const
			{
				return key == monitor->device;
			}

			node_monitor*& GetLink(node_monitor* monitor) const
				{ return monitor->hash_link; }

			uint32 _Hash(dev_t device) const
			{
				return (uint32)(device >> 16) + (uint16)device;
			}
		};

		typedef BOpenHashTable<VolumeHashDefinition> VolumeMonitorHash;

		MonitorHash	fMonitors;
		VolumeMonitorHash fVolumeMonitors;
		recursive_lock fRecursiveLock;
};

static NodeMonitorService sNodeMonitorService;


//	#pragma mark - NodeMonitorService


NodeMonitorService::NodeMonitorService()
{
	recursive_lock_init(&fRecursiveLock, "node monitor");
}


NodeMonitorService::~NodeMonitorService()
{
	recursive_lock_destroy(&fRecursiveLock);
}


status_t
NodeMonitorService::InitCheck()
{
	return B_OK;
}


/*! Removes the specified node_monitor from the hashtable
	and free it.
	Must be called with monitors lock hold.
*/
void
NodeMonitorService::_RemoveMonitor(node_monitor *monitor, uint32 flags)
{
	if ((flags & B_WATCH_VOLUME) != 0)
		fVolumeMonitors.Remove(monitor);
	else
		fMonitors.Remove(monitor);
	delete monitor;
}


//! Helper function for the RemoveListener function.
status_t
NodeMonitorService::_RemoveListener(io_context *context, dev_t device,
	ino_t node, NotificationListener& notificationListener,
	bool isVolumeListener)
{
	TRACE(("%s(dev = %ld, node = %lld, listener = %p\n",
		__PRETTY_FUNCTION__, device, node, &notificationListener));

	RecursiveLocker _(fRecursiveLock);

	// get the monitor for this device/node pair
	node_monitor *monitor = _MonitorFor(device, node, isVolumeListener);
	if (monitor == NULL)
		return B_BAD_VALUE;

	// see if it has the listener we are looking for
	monitor_listener* listener = _MonitorListenerFor(context, monitor,
		notificationListener);
	if (listener == NULL)
		return B_BAD_VALUE;

	_RemoveListener(listener);
	context->num_monitors--;

	return B_OK;
}


/*! Removes the specified monitor_listener from all lists
	and free it.
	Must be called with monitors lock hold.
*/
void
NodeMonitorService::_RemoveListener(monitor_listener *listener)
{
	uint32 flags = listener->flags;
	node_monitor *monitor = listener->monitor;

	// remove it from the listener and I/O context lists
	monitor->listeners.Remove(listener);
	list_remove_link(&listener->context_link);

	if (dynamic_cast<UserNodeListener*>(listener->listener) != NULL) {
		// This is a listener we copied ourselves in UpdateUserListener(),
		// so we have to delete it here.
		delete listener->listener;
	}

	delete listener;

	if (monitor->listeners.IsEmpty())
		_RemoveMonitor(monitor, flags);
}


/*! Returns the monitor that matches the specified device/node pair.
	Must be called with monitors lock hold.
*/
node_monitor *
NodeMonitorService::_MonitorFor(dev_t device, ino_t node, bool isVolumeListener)
{
	if (isVolumeListener)
		return fVolumeMonitors.Lookup(device);

	struct monitor_hash_key key;
	key.device = device;
	key.node = node;

	return fMonitors.Lookup(&key);
}


/*! Returns the monitor that matches the specified device/node pair.
	If the monitor does not exist yet, it will be created.
	Must be called with monitors lock hold.
*/
status_t
NodeMonitorService::_GetMonitor(io_context *context, dev_t device, ino_t node,
	bool addIfNecessary, node_monitor** _monitor, bool isVolumeListener)
{
	node_monitor* monitor = _MonitorFor(device, node, isVolumeListener);
	if (monitor != NULL) {
		*_monitor = monitor;
		return B_OK;
	}
	if (!addIfNecessary)
		return B_BAD_VALUE;

	// create new monitor
	monitor = new(std::nothrow) node_monitor;
	if (monitor == NULL)
		return B_NO_MEMORY;

	// initialize monitor
	monitor->device = device;
	monitor->node = node;

	status_t status;
	if (isVolumeListener)
		status = fVolumeMonitors.Insert(monitor);
	else
		status = fMonitors.Insert(monitor);
	if (status < B_OK) {
		delete monitor;
		return B_NO_MEMORY;
	}

	*_monitor = monitor;
	return B_OK;
}


/*! Returns the listener that matches the specified port/token pair.
	Must be called with monitors lock hold.
*/
monitor_listener*
NodeMonitorService::_MonitorListenerFor(io_context* context, node_monitor* monitor,
	NotificationListener& notificationListener)
{
	MonitorListenerList::Iterator iterator
		= monitor->listeners.GetIterator();

	while (monitor_listener* listener = iterator.Next()) {
		// does this listener match?
		if (listener->context == context && *listener->listener == notificationListener)
			return listener;
	}

	return NULL;
}


status_t
NodeMonitorService::_AddMonitorListener(io_context *context,
	node_monitor* monitor, uint32 flags,
	NotificationListener& notificationListener)
{
	status_t status = B_OK;

	// check if this team is allowed to have more listeners
	if (context->num_monitors >= context->max_monitors) {
		// the BeBook says to return B_NO_MEMORY in this case, but
		// we should have another one.
		status = B_NO_MEMORY;
	}

	monitor_listener *listener = NULL;
	if (status == B_OK) {
		listener = new(std::nothrow) monitor_listener;
		if (listener == NULL)
			status = B_NO_MEMORY;
	}
	if (status != B_OK) {
		// if we're bailing out, remove the monitor as well if needed
		if (monitor->listeners.IsEmpty())
			_RemoveMonitor(monitor, flags);

		return status;
	}

	// initialize listener, and add it to the lists
	listener->listener = &notificationListener;
	listener->flags = flags;
	listener->monitor = monitor;

	listener->context = context;
	list_add_link_to_head(&context->node_monitors, listener);
	monitor->listeners.Add(listener);

	context->num_monitors++;
	return B_OK;
}


status_t
NodeMonitorService::AddListener(io_context *context, dev_t device, ino_t node,
	uint32 flags, NotificationListener& notificationListener)
{
	TRACE(("%s(dev = %ld, node = %lld, flags = %ld, listener = %p\n",
		__PRETTY_FUNCTION__, device, node, flags, &notificationListener));

	RecursiveLocker _(fRecursiveLock);

	node_monitor *monitor;
	status_t status = _GetMonitor(context, device, node, true, &monitor,
		(flags & B_WATCH_VOLUME) != 0);
	if (status < B_OK)
		return status;

	// add listener
	return _AddMonitorListener(context, monitor, flags, notificationListener);
}


status_t
NodeMonitorService::_UpdateListener(io_context *context, dev_t device,
	ino_t node, uint32 flags, bool addFlags,
	NotificationListener& notificationListener)
{
	TRACE(("%s(dev = %ld, node = %lld, flags = %ld, listener = %p\n",
		__PRETTY_FUNCTION__, device, node, flags, &notificationListener));

	RecursiveLocker _(fRecursiveLock);

	node_monitor *monitor;
	status_t status = _GetMonitor(context, device, node, false, &monitor,
		(flags & B_WATCH_VOLUME) != 0);
	if (status < B_OK)
		return status;

	MonitorListenerList::Iterator iterator = monitor->listeners.GetIterator();
	while (monitor_listener* listener = iterator.Next()) {
		if (listener->context == context && *listener->listener == notificationListener) {
			if (addFlags)
				listener->flags |= flags;
			else
				listener->flags = flags;
			return B_OK;
		}
	}

	return B_BAD_VALUE;
}


/*!	\brief Given device and node ID and a node monitoring event mask, the
		   function checks whether there are listeners interested in any of
		   the events for that node and, if so, adds the respective listener
		   list to a supplied array of listener lists.

	Note, that in general not all of the listeners in an appended list will be
	interested in the events, but it is guaranteed that
	interested_monitor_listener_list::first_listener is indeed
	the first listener in the list, that is interested.

	\param device The ID of the mounted FS, the node lives in.
	\param node The ID of the node.
	\param flags The mask specifying the events occurred for the given node
		   (a combination of \c B_WATCH_* constants).
	\param interestedListeners An array of listener lists. If there are
		   interested listeners for the node, the list will be appended to
		   this array.
	\param interestedListenerCount The number of elements in the
		   \a interestedListeners array. Will be incremented, if a list is
		   appended.
*/
void
NodeMonitorService::_GetInterestedMonitorListeners(dev_t device, ino_t node,
	uint32 flags, interested_monitor_listener_list *interestedListeners,
	int32 &interestedListenerCount)
{
	// get the monitor for the node
	node_monitor *monitor = _MonitorFor(device, node, false);
	if (monitor == NULL)
		return;

	// iterate through the listeners until we find one with matching flags
	MonitorListenerList::Iterator iterator = monitor->listeners.GetIterator();
	while (monitor_listener *listener = iterator.Next()) {
		if ((listener->flags & flags) == flags) {
			interested_monitor_listener_list &list
				= interestedListeners[interestedListenerCount++];
			list.iterator = iterator;
			list.flags = flags;
			return;
		}
	}
}


void
NodeMonitorService::_GetInterestedVolumeListeners(dev_t device, uint32 flags,
	interested_monitor_listener_list *interestedListeners,
	int32 &interestedListenerCount)
{
	// get the monitor for the node
	node_monitor *monitor = _MonitorFor(device, -1, true);
	if (monitor == NULL)
		return;

	// iterate through the listeners until we find one with matching flags
	MonitorListenerList::Iterator iterator = monitor->listeners.GetIterator();
	while (monitor_listener *listener = iterator.Next()) {
		if ((listener->flags & flags) == flags) {
			interested_monitor_listener_list &list
				= interestedListeners[interestedListenerCount++];
			list.iterator = iterator;
			list.flags = flags;
			return;
		}
	}
}


/*!	\brief Sends a notifcation message to the given listeners.
	\param message The message to be sent.
	\param interestedListeners An array of listener lists.
	\param interestedListenerCount The number of elements in the
		   \a interestedListeners array.
	\return
	- \c B_OK, if everything went fine,
	- another error code otherwise.
*/
status_t
NodeMonitorService::_SendNotificationMessage(KMessage &message,
	interested_monitor_listener_list *interestedListeners,
	int32 interestedListenerCount)
{
	// iterate through the lists
	interested_monitor_listener_list *list = interestedListeners;
	for (int32 i = 0; i < interestedListenerCount; i++, list++) {
		// iterate through the listeners
		MonitorListenerList::Iterator iterator = list->iterator;
		do {
			monitor_listener *listener = iterator.Current();
			if (listener->flags & list->flags)
				listener->listener->EventOccurred(*this, &message);
		} while (iterator.Next() != NULL);
	}

	list = interestedListeners;
	for (int32 i = 0; i < interestedListenerCount; i++, list++) {
		// iterate through the listeners
		do {
			monitor_listener *listener = list->iterator.Current();
			if (listener->flags & list->flags)
				listener->listener->AllListenersNotified(*this);
		} while (list->iterator.Next() != NULL);
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	R5: sends a move to another folder (docs/MULTIUSER.md, "Folders by
	reference"). The kernel, uid 0 and listeners without a subject get
	\a message as before. A listener of a person gets it through the notice
	worker, which checks the side the listener does not watch itself: a
	move to a folder they may not reach arrives as B_ENTRY_REMOVED, a move
	from such a folder as B_ENTRY_CREATED. The walk cannot run here, the
	file system's locks are held. One move is queued once per subject, with
	the folders its listeners watch (\a fromIndex, \a toIndex: the lists
	of the source and the target directory, -1 when there is none).
	Must be called with the monitors lock held.
*/
status_t
NodeMonitorService::_R5SendMovedMessage(KMessage& message,
	interested_monitor_listener_list* interestedListeners,
	int32 interestedListenerCount, int32 fromIndex, int32 toIndex,
	dev_t device, ino_t fromDirectory, const char* fromName,
	ino_t toDirectory, const char* toName, dev_t nodeDevice, ino_t node)
{
	struct deferred_listener {
		r5_notice_subject*	subject;
		uint32				known;
	};
	deferred_listener deferred[16];
	int32 deferredCount = 0;

	interested_monitor_listener_list* list = interestedListeners;
	for (int32 i = 0; i < interestedListenerCount; i++, list++) {
		uint32 known = (i == fromIndex ? R5_KNOWN_FROM : 0)
			| (i == toIndex ? R5_KNOWN_TO : 0);

		MonitorListenerList::Iterator iterator = list->iterator;
		do {
			monitor_listener* listener = iterator.Current();
			if ((listener->flags & list->flags) == 0)
				continue;

			UserNodeListener* userListener
				= dynamic_cast<UserNodeListener*>(listener->listener);
			r5_notice_subject* subject = userListener != NULL
				? userListener->R5Subject() : NULL;
			if (subject == NULL) {
				listener->listener->EventOccurred(*this, &message);
				continue;
			}

			// one notice per subject and move
			int32 index = 0;
			while (index < deferredCount && deferred[index].subject != subject)
				index++;
			if (index < deferredCount)
				deferred[index].known |= known;
			else if (deferredCount < (int32)B_COUNT_OF(deferred)) {
				deferred[deferredCount].subject = subject;
				deferred[deferredCount].known = known;
				deferredCount++;
			} else {
				// more subjects than fit: queue this one on its own
				r5_queue_watch_move(subject, known, device, fromDirectory,
					fromName, toDirectory, toName, nodeDevice, node);
			}
		} while (iterator.Next() != NULL);
	}

	list = interestedListeners;
	for (int32 i = 0; i < interestedListenerCount; i++, list++) {
		do {
			monitor_listener* listener = list->iterator.Current();
			if (listener->flags & list->flags)
				listener->listener->AllListenersNotified(*this);
		} while (list->iterator.Next() != NULL);
	}

	for (int32 i = 0; i < deferredCount; i++) {
		r5_queue_watch_move(deferred[i].subject, deferred[i].known, device,
			fromDirectory, fromName, toDirectory, toName, nodeDevice, node);
	}

	return B_OK;
}
// SPDX-SnippetEnd


/*!	\brief Resolves the device/directory node pair to the node it's covered
	by, if any.
*/
void
NodeMonitorService::_ResolveMountPoint(dev_t device, ino_t directory,
	dev_t& parentDevice, ino_t& parentDirectory)
{
	struct vnode* vnode;
	status_t status = vfs_get_vnode(device, directory, true, &vnode);
	if (status == B_OK) {
		if (vnode->covers != NULL)
			status = vfs_resolve_parent(vnode, &parentDevice, &parentDirectory);
		vfs_put_vnode(vnode);
	}
	if (status != B_OK) {
		dprintf("Resolving mount point %" B_PRIdDEV ":%" B_PRIdINO " failed!"
			"\n", device, directory);
	}
}


/*!	\brief Notifies all interested listeners that an entry has been created
		   or removed.
	\param opcode \c B_ENTRY_CREATED or \c B_ENTRY_REMOVED.
	\param device The ID of the mounted FS, the entry lives/lived in.
	\param directory The entry's parent directory ID.
	\param name The entry's name.
	\param node The ID of the node the entry refers/referred to.
	\return
	- \c B_OK, if everything went fine,
	- another error code otherwise.
*/
status_t
NodeMonitorService::NotifyEntryCreatedOrRemoved(int32 opcode, dev_t device,
	ino_t directory, const char *name, ino_t node)
{
	if (!name)
		return B_BAD_VALUE;

	RecursiveLocker locker(fRecursiveLock);

	// get the lists of all interested listeners
	interested_monitor_listener_list interestedListeners[3];
	int32 interestedListenerCount = 0;
	// ... for the volume
	_GetInterestedVolumeListeners(device, B_WATCH_NAME,
		interestedListeners, interestedListenerCount);
	// ... for the node
	if (opcode != B_ENTRY_CREATED) {
		_GetInterestedMonitorListeners(device, node, B_WATCH_NAME,
			interestedListeners, interestedListenerCount);
	}
	// ... for the directory
	_GetInterestedMonitorListeners(device, directory, B_WATCH_DIRECTORY,
		interestedListeners, interestedListenerCount);

	if (interestedListenerCount == 0)
		return B_OK;

	// there are interested listeners: construct the message and send it
	char messageBuffer[1024];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_NODE_MONITOR);
	message.AddInt32("opcode", opcode);
	message.AddInt32("device", device);
	message.AddInt64("directory", directory);
	message.AddInt64("node", node);
	message.AddString("name", name);			// for "removed" Haiku only

	return _SendNotificationMessage(message, interestedListeners,
		interestedListenerCount);
}


inline status_t
NodeMonitorService::NotifyEntryMoved(dev_t device, ino_t fromDirectory,
	const char *fromName, ino_t toDirectory, const char *toName,
	ino_t node)
{
	if (!fromName || !toName)
		return B_BAD_VALUE;

	// If node is a mount point, we need to resolve it to the mounted
	// volume's root node.
	dev_t nodeDevice = device;
	vfs_resolve_vnode_to_covering_vnode(device, node, &nodeDevice, &node);

	RecursiveLocker locker(fRecursiveLock);

	// get the lists of all interested listeners
	interested_monitor_listener_list interestedListeners[4];
	int32 interestedListenerCount = 0;
	// ... for the volume
	_GetInterestedVolumeListeners(device, B_WATCH_NAME,
		interestedListeners, interestedListenerCount);
	// ... for the node
	_GetInterestedMonitorListeners(nodeDevice, node, B_WATCH_NAME,
		interestedListeners, interestedListenerCount);
	// ... for the source directory
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: which list watches which directory, for _R5SendMovedMessage()
	int32 r5FromIndex = interestedListenerCount;
	int32 r5ToIndex = -1;
	// SPDX-SnippetEnd
	_GetInterestedMonitorListeners(device, fromDirectory, B_WATCH_DIRECTORY,
		interestedListeners, interestedListenerCount);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (interestedListenerCount == r5FromIndex)
		r5FromIndex = -1;
	// SPDX-SnippetEnd
	// ... for the target directory
	if (toDirectory != fromDirectory) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		r5ToIndex = interestedListenerCount;
		// SPDX-SnippetEnd
		_GetInterestedMonitorListeners(device, toDirectory, B_WATCH_DIRECTORY,
			interestedListeners, interestedListenerCount);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (interestedListenerCount == r5ToIndex)
			r5ToIndex = -1;
		// SPDX-SnippetEnd
	}

	if (interestedListenerCount == 0)
		return B_OK;

	// there are interested listeners: construct the message and send it
	char messageBuffer[1024];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_NODE_MONITOR);
	message.AddInt32("opcode", B_ENTRY_MOVED);
	message.AddInt32("device", device);
	message.AddInt64("from directory", fromDirectory);
	message.AddInt64("to directory", toDirectory);
	message.AddInt32("node device", nodeDevice);	// Haiku only
	message.AddInt64("node", node);
	message.AddString("from name", fromName);		// Haiku only
	message.AddString("name", toName);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: a move to another folder names both folders; a person's watch
	// only learns the side they may reach (docs/MULTIUSER.md)
	if (toDirectory != fromDirectory) {
		return _R5SendMovedMessage(message, interestedListeners,
			interestedListenerCount, r5FromIndex, r5ToIndex, device,
			fromDirectory, fromName, toDirectory, toName, nodeDevice, node);
	}
	// SPDX-SnippetEnd

	return _SendNotificationMessage(message, interestedListeners,
		interestedListenerCount);
}


inline status_t
NodeMonitorService::NotifyStatChanged(dev_t device, ino_t directory, ino_t node,
	uint32 statFields)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: a new mode or owner may close a folder to someone whose live
	// query or watch could reach it (#5197)
	if ((statFields & (B_STAT_MODE | B_STAT_UID | B_STAT_GID)) != 0)
		r5_permissions_changed();
	// SPDX-SnippetEnd

	RecursiveLocker locker(fRecursiveLock);

	// get the lists of all interested listeners depending on whether its an
	// interim update or not
	interested_monitor_listener_list interestedListeners[3];
	int32 interestedListenerCount = 0;
	uint32 watchFlag = (statFields & B_STAT_INTERIM_UPDATE) != 0
		? B_WATCH_INTERIM_STAT : B_WATCH_STAT;

	// ... for the volume
	_GetInterestedVolumeListeners(device, watchFlag, interestedListeners,
		interestedListenerCount);
	// ... for the directory
	if (directory > 0) {
		dev_t parentDevice = device;
		ino_t parentDirectory = directory;
		if (directory == node) {
			// This is a mount point -- get its file system parent
			_ResolveMountPoint(device, directory, parentDevice,
				parentDirectory);
		}
		_GetInterestedMonitorListeners(parentDevice, parentDirectory,
			B_WATCH_CHILDREN | watchFlag,
			interestedListeners, interestedListenerCount);
	}
	// ... and for the node
	_GetInterestedMonitorListeners(device, node, watchFlag,
		interestedListeners, interestedListenerCount);

	if (interestedListenerCount == 0)
		return B_OK;

	// there are interested listeners: construct the message and send it
	char messageBuffer[1024];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_NODE_MONITOR);
	message.AddInt32("opcode", B_STAT_CHANGED);
	message.AddInt32("device", device);
	message.AddInt64("node", node);
	message.AddInt32("fields", statFields);		// Haiku only

	return _SendNotificationMessage(message, interestedListeners,
		interestedListenerCount);
}


/*!	\brief Notifies all interested listeners that a node attribute has changed.
	\param device The ID of the mounted FS, the node lives in.
	\param node The ID of the node.
	\param attribute The attribute's name.
	\param cause Either of \c B_ATTR_CREATED, \c B_ATTR_REMOVED, or
		   \c B_ATTR_CHANGED, indicating what exactly happened to the attribute.
	\return
	- \c B_OK, if everything went fine,
	- another error code otherwise.
*/
status_t
NodeMonitorService::NotifyAttributeChanged(dev_t device, ino_t directory,
	ino_t node, const char *attribute, int32 cause)
{
	if (!attribute)
		return B_BAD_VALUE;

	RecursiveLocker locker(fRecursiveLock);

	// get the lists of all interested listeners
	interested_monitor_listener_list interestedListeners[3];
	int32 interestedListenerCount = 0;
	// ... for the volume
	_GetInterestedVolumeListeners(device, B_WATCH_ATTR,
		interestedListeners, interestedListenerCount);
	// ... for the directory
	if (directory > 0) {
		dev_t parentDevice = device;
		ino_t parentDirectory = directory;
		if (directory == node) {
			// This is a mount point -- get its file system parent
			_ResolveMountPoint(device, directory, parentDevice,
				parentDirectory);
		}
		_GetInterestedMonitorListeners(parentDevice, parentDirectory,
			B_WATCH_CHILDREN | B_WATCH_ATTR,
			interestedListeners, interestedListenerCount);
	}
	// ... for the node
	_GetInterestedMonitorListeners(device, node, B_WATCH_ATTR,
		interestedListeners, interestedListenerCount);

	if (interestedListenerCount == 0)
		return B_OK;

	// there are interested listeners: construct the message and send it
	char messageBuffer[1024];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_NODE_MONITOR);
	message.AddInt32("opcode", B_ATTR_CHANGED);
	message.AddInt32("device", device);
	if (directory >= 0)
		message.AddInt64("directory", directory);
	message.AddInt64("node", node);
	message.AddString("attr", attribute);
	message.AddInt32("cause", cause);		// Haiku only

	return _SendNotificationMessage(message, interestedListeners,
		interestedListenerCount);
}


inline status_t
NodeMonitorService::NotifyUnmount(dev_t device)
{
	TRACE(("unmounted device: %ld\n", device));

	RecursiveLocker locker(fRecursiveLock);

	// get the lists of all interested listeners
	interested_monitor_listener_list interestedListeners[3];
	int32 interestedListenerCount = 0;
	_GetInterestedMonitorListeners(-1, -1, B_WATCH_MOUNT,
		interestedListeners, interestedListenerCount);

	if (interestedListenerCount == 0)
		return B_OK;

	// there are interested listeners: construct the message and send it
	char messageBuffer[96];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_NODE_MONITOR);
	message.AddInt32("opcode", B_DEVICE_UNMOUNTED);
	message.AddInt32("device", device);

	return _SendNotificationMessage(message, interestedListeners,
		interestedListenerCount);
}


inline status_t
NodeMonitorService::NotifyMount(dev_t device, dev_t parentDevice,
	ino_t parentDirectory)
{
	TRACE(("mounted device: %ld, parent %ld:%lld\n", device, parentDevice,
		parentDirectory));

	RecursiveLocker locker(fRecursiveLock);

	// get the lists of all interested listeners
	interested_monitor_listener_list interestedListeners[3];
	int32 interestedListenerCount = 0;
	_GetInterestedMonitorListeners(-1, -1, B_WATCH_MOUNT,
		interestedListeners, interestedListenerCount);

	if (interestedListenerCount == 0)
		return B_OK;

	// there are interested listeners: construct the message and send it
	char messageBuffer[168];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_NODE_MONITOR);
	message.AddInt32("opcode", B_DEVICE_MOUNTED);
	message.AddInt32("new device", device);
	message.AddInt32("device", parentDevice);
	message.AddInt64("directory", parentDirectory);

	return _SendNotificationMessage(message, interestedListeners,
		interestedListenerCount);
}


inline status_t
NodeMonitorService::RemoveListeners(io_context *context)
{
	RecursiveLocker locker(fRecursiveLock);

	while (!list_is_empty(&context->node_monitors)) {
		// the _RemoveListener() method will also free the node_monitor
		// if it doesn't have any listeners attached anymore
		_RemoveListener(
			(monitor_listener*)list_get_first_item(&context->node_monitors));
	}

	return B_OK;
}


status_t
NodeMonitorService::AddListener(const KMessage* eventSpecifier,
	NotificationListener& listener)
{
	if (eventSpecifier == NULL)
		return B_BAD_VALUE;

	io_context *context = get_current_io_context(
		eventSpecifier->GetBool("kernel", true));

	dev_t device = eventSpecifier->GetInt32("device", -1);
	ino_t node = eventSpecifier->GetInt64("node", -1);
	uint32 flags = eventSpecifier->GetInt32("flags", 0);

	return AddListener(context, device, node, flags, listener);
}


status_t
NodeMonitorService::UpdateListener(const KMessage* eventSpecifier,
	NotificationListener& listener)
{
	if (eventSpecifier == NULL)
		return B_BAD_VALUE;

	io_context *context = get_current_io_context(
		eventSpecifier->GetBool("kernel", true));

	dev_t device = eventSpecifier->GetInt32("device", -1);
	ino_t node = eventSpecifier->GetInt64("node", -1);
	uint32 flags = eventSpecifier->GetInt32("flags", 0);
	bool addFlags = eventSpecifier->GetBool("add flags", false);

	return _UpdateListener(context, device, node, flags, addFlags, listener);
}


status_t
NodeMonitorService::RemoveListener(const KMessage* eventSpecifier,
	NotificationListener& listener)
{
	if (eventSpecifier == NULL)
		return B_BAD_VALUE;

	io_context *context = get_current_io_context(
		eventSpecifier->GetBool("kernel", true));

	dev_t device = eventSpecifier->GetInt32("device", -1);
	ino_t node = eventSpecifier->GetInt64("node", -1);

	return RemoveListener(context, device, node, listener);
}


status_t
NodeMonitorService::RemoveListener(io_context *context, dev_t device,
	ino_t node, NotificationListener& notificationListener)
{
	TRACE(("%s(dev = %ld, node = %lld, listener = %p\n",
		__PRETTY_FUNCTION__, device, node, &notificationListener));

	RecursiveLocker _(fRecursiveLock);

	if (_RemoveListener(context, device, node, notificationListener, false)
		== B_OK)
		return B_OK;

	return _RemoveListener(context, device, node, notificationListener, true);
}


inline status_t
NodeMonitorService::RemoveUserListeners(struct io_context *context,
	port_id port, uint32 token)
{
	UserNodeListener userListener(port, token);
	monitor_listener *listener = NULL;
	int32 count = 0;

	RecursiveLocker _(fRecursiveLock);

	while ((listener = (monitor_listener*)list_get_next_item(
			&context->node_monitors, listener)) != NULL) {
		monitor_listener *removeListener;

		if (*listener->listener != userListener)
			continue;

		listener = (monitor_listener*)list_get_prev_item(
			&context->node_monitors, removeListener = listener);
			// this line sets the listener one item back, allowing us
			// to remove its successor (which is saved in "removeListener")

		_RemoveListener(removeListener);
		context->num_monitors--;
		count++;
	}

	return count > 0 ? B_OK : B_ENTRY_NOT_FOUND;
}


status_t
NodeMonitorService::UpdateUserListener(io_context *context, dev_t device,
	ino_t node, uint32 flags, UserNodeListener& userListener)
{
	TRACE(("%s(dev = %ld, node = %lld, flags = %ld, listener = %p\n",
		__PRETTY_FUNCTION__, device, node, flags, &userListener));

	RecursiveLocker _(fRecursiveLock);

	node_monitor *monitor;
	status_t status = _GetMonitor(context, device, node, true, &monitor,
		(flags & B_WATCH_VOLUME) != 0);
	if (status < B_OK)
		return status;

	MonitorListenerList::Iterator iterator = monitor->listeners.GetIterator();
	while (monitor_listener* listener = iterator.Next()) {
		if (listener->context == context && *listener->listener == userListener) {
			listener->flags |= flags;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			UserNodeListener* existing
				= dynamic_cast<UserNodeListener*>(listener->listener);
			if (existing != NULL)
				existing->R5AdoptSubject(userListener);
			// SPDX-SnippetEnd
			return B_OK;
		}
	}

	UserNodeListener* copiedListener = new(std::nothrow) UserNodeListener(
		userListener);
	if (copiedListener == NULL) {
		if (monitor->listeners.IsEmpty())
			_RemoveMonitor(monitor, flags);
		return B_NO_MEMORY;
	}

	status = _AddMonitorListener(context, monitor, flags, *copiedListener);
	if (status != B_OK)
		delete copiedListener;

	return status;
}


static status_t
notify_query_entry_created_or_removed(int32 opcode, port_id port, int32 token,
	dev_t device, ino_t directory, const char *name, ino_t node)
{
	if (!name)
		return B_BAD_VALUE;

	// construct the message
	char messageBuffer[1024];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_QUERY_UPDATE);
	message.AddInt32("opcode", opcode);
	message.AddInt32("device", device);
	message.AddInt64("directory", directory);
	message.AddInt64("node", node);
	message.AddString("name", name);

	// send the message
	messaging_target target;
	target.port = port;
	target.token = token;

	return send_message(&message, &target, 1);
}


static status_t
notify_query_attr_changed(port_id port, int32 token,
	dev_t device, ino_t directory, ino_t node, const char *attr, int32 cause)
{
	if (!attr)
		return B_BAD_VALUE;

	// construct the message
	char messageBuffer[1024];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_QUERY_UPDATE);
	message.AddInt32("opcode", B_ATTR_CHANGED);
	message.AddInt32("device", device);
	message.AddInt64("directory", directory);
	message.AddInt64("node", node);
	message.AddString("attr", attr);
	message.AddInt32("cause", cause);

	// send the message
	messaging_target target;
	target.port = port;
	target.token = token;

	return send_message(&message, &target, 1);
}


static status_t
notify_query_entry_moved(int32 opcode, port_id port, int32 token,
	dev_t device, ino_t fromDirectory, const char *fromName,
	ino_t toDirectory, const char* toName, ino_t node)
{
	if (!fromName || !toName)
		return B_BAD_VALUE;

	// construct the message
	char messageBuffer[1024];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_QUERY_UPDATE);
	message.AddInt32("opcode", opcode);
	message.AddInt32("device", device);
	message.AddInt64("from directory", fromDirectory);
	message.AddInt64("to directory", toDirectory);
	message.AddInt64("node", node);
	message.AddString("from name", fromName);		// Haiku only
	message.AddString("name", toName);

	// send the message
	messaging_target target;
	target.port = port;
	target.token = token;

	return send_message(&message, &target, 1);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#pragma mark - R5 checked notices


/*!	R5: folders by reference (docs/MULTIUSER.md). A live query notice and a
	move to another folder name a directory. For a person (not uid 0) such a
	notice is only sent when that person may reach the directory as by a
	path walk. The file system sends these notices with its own locks held,
	so the walk cannot run there: the notice is queued and the kernel thread
	"r5 checked notices" checks and sends it.

	The person is the subject: for a live query the team and uid that
	opened it (registered by vfs.cpp in query_open(), never the owner of the
	port, which can be given to another team), for a watch the team and uid
	that started it. Each subject has its own queue, so the notices of one
	query stay in order; the worker takes one notice per subject in turn,
	so one busy subject does not hold up the others.

	- A directory that is busy is not waited for: the subject is tried
	  again after kR5BusyRetryDelay, at most kR5BusyRetries times.
	- The worker keeps its answers for kR5WalkCacheLifetime while it has
	  work, so a burst of notices for one folder walks once.
	- A new mode or owner of any node forgets every answer: the worker's,
	  and every subject's list below (#5197). An answer that was found
	  while the mode changed is found again.
	- After a new mode or owner the worker also checks every watch of a
	  person that is not uid 0 again, at most once per
	  kR5WatchRecheckInterval, and stops the ones whose node that person
	  can no longer reach, without a notice (the owner's choice, 12 Dec
	  2026, #5197).
	- Every answer "may reach" is kept per subject (the last
	  kR5ReachableDirectories folders, also from query_read()). A removal,
	  or the source of a move, whose folder is already gone is sent when
	  that folder is in this list: the person could reach it before.
	  Anything else that cannot be decided is not sent.
	- At most kR5MaxQueuedPerTeam notices wait per team, and
	  kR5MaxQueuedTotal in all. Above that a notice is dropped, and the
	  drops are counted per subject and logged at most once per
	  kR5DropReportInterval. Haiku has no way to tell a live query that it
	  missed notices (docs/MULTIUSER.md, "Limits").

	sR5NoticeLock guards everything here. It is taken under the file system
	locks and the node monitor lock, and nothing is called with it held that
	takes another lock of the file system or the VFS.
*/

static const int32 kR5MaxQueuedPerTeam = 2048;
static const int32 kR5MaxQueuedTotal = 16384;
static const int32 kR5ReachableDirectories = 64;
static const int32 kR5BusyRetries = 50;
static const bigtime_t kR5BusyRetryDelay = 20000;
static const bigtime_t kR5DropReportInterval = 10000000;
static const int32 kR5WalkCacheSize = 8;
static const bigtime_t kR5WalkCacheLifetime = 100000;
static const bigtime_t kR5WatchRecheckInterval = 200000;

enum {
	R5_SUBJECT_QUERY	= 1,
	R5_SUBJECT_WATCH	= 2
};

enum {
	R5_SIDE_HIDDEN		= 0,
	R5_SIDE_VISIBLE,
	R5_SIDE_BUSY
};


struct r5_notice : DoublyLinkedListLinkImpl<r5_notice> {
	int32		opcode;
	dev_t		device;
	dev_t		nodeDevice;
	ino_t		directory;
	ino_t		toDirectory;
	ino_t		node;
	int32		cause;
	uint32		known;
	const char*	name;
	const char*	toName;
		// both point behind the structure, in the same allocation
};

typedef DoublyLinkedList<r5_notice> R5NoticeList;


struct r5_reachable_directory {
	dev_t		device;
	ino_t		directory;
};


struct r5_notice_subject {
	r5_notice_subject(int32 kind, port_id port, int32 token, dev_t device,
		team_id team, uid_t uid)
		:
		kind(kind),
		refCount(1),
		inReady(false),
		processing(false),
		closed(false),
		port(port),
		token(token),
		device(device),
		team(team),
		uid(uid),
		queued(0),
		busyRetries(0),
		retryTime(0),
		reachableCount(0),
		reachableNext(0),
		dropped(0),
		lastDropReport(0)
	{
	}

	DoublyLinkedListLink<r5_notice_subject> registryLink;
	DoublyLinkedListLink<r5_notice_subject> readyLink;

	const int32		kind;
	int32			refCount;
		// the live query registrations or the watch listeners
	bool			inReady;
	bool			processing;
	bool			closed;

	const port_id	port;
	const int32		token;
	const dev_t		device;
		// of a live query; -1 for a watch
	const team_id	team;
	const uid_t		uid;

	R5NoticeList	notices;
	int32			queued;
		// in notices, plus the one the worker holds
	int32			busyRetries;
	bigtime_t		retryTime;

	r5_reachable_directory reachable[kR5ReachableDirectories];
	int32			reachableCount;
	int32			reachableNext;

	int32			dropped;
	bigtime_t		lastDropReport;
};

typedef DoublyLinkedList<r5_notice_subject,
	DoublyLinkedListMemberGetLink<r5_notice_subject,
		&r5_notice_subject::registryLink> > R5SubjectList;
typedef DoublyLinkedList<r5_notice_subject,
	DoublyLinkedListMemberGetLink<r5_notice_subject,
		&r5_notice_subject::readyLink> > R5ReadyList;


//! One opened live query; several may share a subject.
struct r5_live_query_registration
	: DoublyLinkedListLinkImpl<r5_live_query_registration> {
	void*				cookie;
	r5_notice_subject*	subject;
};

typedef DoublyLinkedList<r5_live_query_registration> R5RegistrationList;


struct r5_walk_answer {
	team_id		team;
	uid_t		uid;
	dev_t		device;
	ino_t		directory;
	status_t	status;
	bigtime_t	time;
};

struct r5_walk_cache {
	r5_walk_answer	answers[kR5WalkCacheSize];
	int32			count;
	int32			next;
	uint32			generation;
		// sR5PermissionGeneration the answers were found in
};


static mutex sR5NoticeLock = MUTEX_INITIALIZER("r5 checked notices");
static ConditionVariable sR5NoticeCondition;
static R5SubjectList sR5Subjects;
static R5ReadyList sR5ReadySubjects;
static R5RegistrationList sR5Registrations;
static int32 sR5QueuedTotal = 0;
static uint32 sR5PermissionGeneration = 0;
	// counts the changes of a mode or an owner (#5197)
static bool sR5RecheckWatches = false;
	// the watches are to be checked again (#5197)
static bigtime_t sR5LastWatchRecheck = 0;
static thread_id sR5NoticeThread = -1;


static bool
r5_is_denial(status_t status)
{
	return status == B_PERMISSION_DENIED || status == B_NOT_ALLOWED;
}


static r5_notice*
r5_create_notice(int32 opcode, dev_t device, ino_t directory,
	const char* name, ino_t toDirectory, const char* toName, ino_t node,
	dev_t nodeDevice, int32 cause, uint32 known)
{
	const size_t nameLength = strlen(name) + 1;
	const size_t toNameLength = toName != NULL ? strlen(toName) + 1 : 0;

	// the file system's locks are held: do not wait for memory
	void* buffer = malloc_etc(sizeof(r5_notice) + nameLength + toNameLength,
		HEAP_DONT_WAIT_FOR_MEMORY);
	if (buffer == NULL)
		return NULL;

	r5_notice* notice = new(buffer) r5_notice;
	char* names = (char*)(notice + 1);
	memcpy(names, name, nameLength);
	notice->name = names;
	if (toName != NULL) {
		memcpy(names + nameLength, toName, toNameLength);
		notice->toName = names + nameLength;
	} else
		notice->toName = NULL;

	notice->opcode = opcode;
	notice->device = device;
	notice->nodeDevice = nodeDevice;
	notice->directory = directory;
	notice->toDirectory = toDirectory;
	notice->node = node;
	notice->cause = cause;
	notice->known = known;
	return notice;
}


static void
r5_free_notice(r5_notice* notice)
{
	free(notice);
}


//	#pragma mark - R5 checked notices: subjects (sR5NoticeLock held)


static void
r5_report_drops_locked(r5_notice_subject* subject, bool force)
{
	if (subject->dropped == 0)
		return;

	const bigtime_t now = system_time();
	if (!force && subject->lastDropReport != 0
		&& now - subject->lastDropReport < kR5DropReportInterval) {
		return;
	}

	dprintf("node_monitor: %" B_PRId32 " %s notices dropped for team %"
		B_PRId32 " (port %" B_PRId32 ", token %" B_PRId32 "), too many "
		"waiting\n", subject->dropped,
		subject->kind == R5_SUBJECT_QUERY ? "live query" : "node monitor",
		subject->team, subject->port, subject->token);
	subject->dropped = 0;
	subject->lastDropReport = now;
}


static int32
r5_team_queued_locked(team_id team)
{
	int32 count = 0;
	R5SubjectList::Iterator iterator = sR5Subjects.GetIterator();
	while (r5_notice_subject* subject = iterator.Next()) {
		if (subject->team == team)
			count += subject->queued;
	}
	return count;
}


/*!	Queues \a notice for \a subject, or drops it (also when \a notice is
	NULL, there was no memory). */
static void
r5_enqueue_notice_locked(r5_notice_subject* subject, r5_notice* notice)
{
	if (subject->closed) {
		if (notice != NULL)
			r5_free_notice(notice);
		return;
	}

	if (notice == NULL || sR5QueuedTotal >= kR5MaxQueuedTotal
		|| r5_team_queued_locked(subject->team) >= kR5MaxQueuedPerTeam) {
		if (notice != NULL)
			r5_free_notice(notice);
		subject->dropped++;
		r5_report_drops_locked(subject, false);
		return;
	}

	subject->notices.Add(notice);
	subject->queued++;
	sR5QueuedTotal++;

	if (!subject->inReady && !subject->processing) {
		sR5ReadySubjects.Add(subject);
		subject->inReady = true;
		sR5NoticeCondition.NotifyOne();
	}
}


/*!	Drops a reference. The last one closes the subject: its waiting notices
	are dropped, and it is deleted unless the worker holds it (the worker
	deletes it then). */
static void
r5_release_subject_locked(r5_notice_subject* subject)
{
	if (--subject->refCount > 0)
		return;

	subject->closed = true;
	sR5Subjects.Remove(subject);

	while (r5_notice* notice = subject->notices.RemoveHead()) {
		r5_free_notice(notice);
		subject->queued--;
		sR5QueuedTotal--;
	}
	r5_report_drops_locked(subject, true);

	if (subject->inReady) {
		sR5ReadySubjects.Remove(subject);
		subject->inReady = false;
	}

	if (!subject->processing)
		delete subject;
}


static r5_notice_subject*
r5_find_query_subject_locked(port_id port, int32 token, dev_t device)
{
	R5SubjectList::Iterator iterator = sR5Subjects.GetIterator();
	while (r5_notice_subject* subject = iterator.Next()) {
		if (subject->kind == R5_SUBJECT_QUERY && subject->port == port
			&& subject->token == token && subject->device == device) {
			return subject;
		}
	}
	return NULL;
}


/*!	A mode or an owner changed (#5197): a folder, or one above it, may be
	closed now to a subject that could reach it. Every subject forgets the
	folders it could reach, and the worker its answers. Called from
	notify_stat_changed(), with the file system's locks held. */
static void
r5_permissions_changed()
{
	MutexLocker locker(sR5NoticeLock);
	sR5PermissionGeneration++;
	bool watches = false;
	R5SubjectList::Iterator iterator = sR5Subjects.GetIterator();
	while (r5_notice_subject* subject = iterator.Next()) {
		subject->reachableCount = 0;
		subject->reachableNext = 0;
		if (subject->kind == R5_SUBJECT_WATCH)
			watches = true;
	}

	// a watch that can no longer reach its node is stopped by the worker
	// (it exists: it was started with the first subject)
	if (watches && !sR5RecheckWatches) {
		sR5RecheckWatches = true;
		sR5NoticeCondition.NotifyAll();
	}
}


uint32
r5_permission_generation()
{
	MutexLocker locker(sR5NoticeLock);
	return sR5PermissionGeneration;
}


static r5_live_query_registration*
r5_find_registration_locked(void* cookie)
{
	if (cookie == NULL)
		return NULL;

	R5RegistrationList::Iterator iterator = sR5Registrations.GetIterator();
	while (r5_live_query_registration* registration = iterator.Next()) {
		if (registration->cookie == cookie)
			return registration;
	}
	return NULL;
}


static bool
r5_reachable_find_locked(const r5_notice_subject* subject, dev_t device,
	ino_t directory, int32* _index)
{
	for (int32 i = 0; i < subject->reachableCount; i++) {
		if (subject->reachable[i].device == device
			&& subject->reachable[i].directory == directory) {
			if (_index != NULL)
				*_index = i;
			return true;
		}
	}
	return false;
}


static void
r5_reachable_add_locked(r5_notice_subject* subject, dev_t device,
	ino_t directory)
{
	if (r5_reachable_find_locked(subject, device, directory, NULL))
		return;

	int32 index;
	if (subject->reachableCount < kR5ReachableDirectories)
		index = subject->reachableCount++;
	else {
		index = subject->reachableNext;
		subject->reachableNext
			= (subject->reachableNext + 1) % kR5ReachableDirectories;
	}

	subject->reachable[index].device = device;
	subject->reachable[index].directory = directory;
}


static void
r5_reachable_forget_locked(r5_notice_subject* subject, dev_t device,
	ino_t directory)
{
	int32 index;
	if (!r5_reachable_find_locked(subject, device, directory, &index))
		return;

	subject->reachable[index]
		= subject->reachable[--subject->reachableCount];
	subject->reachableNext = 0;
}


static status_t
r5_start_notice_worker_locked();


static void
r5_subject_acquire(r5_notice_subject* subject)
{
	MutexLocker locker(sR5NoticeLock);
	subject->refCount++;
}


static void
r5_subject_release(r5_notice_subject* subject)
{
	MutexLocker locker(sR5NoticeLock);
	r5_release_subject_locked(subject);
}


/*!	The subject of a watch by (port, token) of the calling team, for a
	person that is not uid 0. Watches of the same port and token share one,
	so their moves stay in order. Returns a new reference. */
static status_t
r5_watch_subject_get(port_id port, int32 token, r5_notice_subject** _subject)
{
	const team_id team = team_get_current_team_id();
	const uid_t uid = geteuid();

	r5_notice_subject* created = new(std::nothrow) r5_notice_subject(
		R5_SUBJECT_WATCH, port, token, -1, team, uid);
	if (created == NULL)
		return B_NO_MEMORY;

	MutexLocker locker(sR5NoticeLock);

	status_t status = r5_start_notice_worker_locked();
	if (status != B_OK) {
		locker.Unlock();
		delete created;
		return status;
	}

	R5SubjectList::Iterator iterator = sR5Subjects.GetIterator();
	while (r5_notice_subject* subject = iterator.Next()) {
		if (subject->kind == R5_SUBJECT_WATCH && subject->port == port
			&& subject->token == token && subject->team == team
			&& subject->uid == uid) {
			subject->refCount++;
			locker.Unlock();
			delete created;
			*_subject = subject;
			return B_OK;
		}
	}

	sR5Subjects.Add(created);
	*_subject = created;
	return B_OK;
}


//	#pragma mark - R5 checked notices: the worker


static bool
r5_walk_cache_lookup(r5_walk_cache& cache, const r5_notice_subject* subject,
	dev_t device, ino_t directory, status_t& _status)
{
	const bigtime_t now = system_time();
	for (int32 i = 0; i < cache.count; i++) {
		const r5_walk_answer& answer = cache.answers[i];
		if (answer.team == subject->team && answer.uid == subject->uid
			&& answer.device == device && answer.directory == directory
			&& now - answer.time < kR5WalkCacheLifetime) {
			_status = answer.status;
			return true;
		}
	}
	return false;
}


static void
r5_walk_cache_store(r5_walk_cache& cache, const r5_notice_subject* subject,
	dev_t device, ino_t directory, status_t status)
{
	int32 index;
	if (cache.count < kR5WalkCacheSize)
		index = cache.count++;
	else {
		index = cache.next;
		cache.next = (cache.next + 1) % kR5WalkCacheSize;
	}

	r5_walk_answer& answer = cache.answers[index];
	answer.team = subject->team;
	answer.uid = subject->uid;
	answer.device = device;
	answer.directory = directory;
	answer.status = status;
	answer.time = system_time();
}


/*!	Whether the subject may reach (device, directory). \a removal: the
	notice takes something away there (a removal, the source of a move), so
	a folder that is gone counts as reachable when the subject could reach
	it before. */
static int32
r5_check_side(r5_walk_cache& cache, r5_notice_subject* subject, dev_t device,
	ino_t directory, bool removal, bool lastTry)
{
	status_t status;
	MutexLocker locker(sR5NoticeLock);
	for (int32 attempt = 0; ; attempt++) {
		// An answer found before a mode or owner changed may be wrong now
		// (#5197): it is found again, and kept only when nothing changed
		// meanwhile.
		const uint32 generation = sR5PermissionGeneration;
		locker.Unlock();

		if (cache.generation != generation) {
			cache.count = 0;
			cache.next = 0;
			cache.generation = generation;
		}
		if (!r5_walk_cache_lookup(cache, subject, device, directory,
				status)) {
			status = r5_vfs_check_dir_reachable_for(device, directory,
				subject->team, subject->uid, false);
			if (status == B_OK || r5_is_denial(status))
				r5_walk_cache_store(cache, subject, device, directory, status);
		}

		locker.Lock();
		if (generation == sR5PermissionGeneration)
			break;
		if (attempt >= 2) {
			// still changing: undecided, as for a busy folder on its last
			// try; the list was just forgotten, so nothing is sent
			status = B_BUSY;
			lastTry = true;
			break;
		}
	}

	if (status == B_OK) {
		r5_reachable_add_locked(subject, device, directory);
		return R5_SIDE_VISIBLE;
	}
	if (r5_is_denial(status)) {
		r5_reachable_forget_locked(subject, device, directory);
		return R5_SIDE_HIDDEN;
	}
	if (status == B_BUSY && !lastTry)
		return R5_SIDE_BUSY;

	// not to be decided: the folder is gone, or stays busy
	if (removal && r5_reachable_find_locked(subject, device, directory, NULL))
		return R5_SIDE_VISIBLE;
	return R5_SIDE_HIDDEN;
}


static void
r5_send_node_entry(const r5_notice_subject* subject, int32 opcode,
	dev_t device, ino_t directory, const char* name, ino_t node)
{
	char messageBuffer[1024];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_NODE_MONITOR);
	message.AddInt32("opcode", opcode);
	message.AddInt32("device", device);
	message.AddInt64("directory", directory);
	message.AddInt64("node", node);
	message.AddString("name", name);

	messaging_target target;
	target.port = subject->port;
	target.token = subject->token;
	send_message(&message, &target, 1);
}


static void
r5_send_node_moved(const r5_notice_subject* subject, const r5_notice* notice)
{
	// the same fields as NodeMonitorService::NotifyEntryMoved()
	char messageBuffer[1024];
	KMessage message;
	message.SetTo(messageBuffer, sizeof(messageBuffer), B_NODE_MONITOR);
	message.AddInt32("opcode", B_ENTRY_MOVED);
	message.AddInt32("device", notice->device);
	message.AddInt64("from directory", notice->directory);
	message.AddInt64("to directory", notice->toDirectory);
	message.AddInt32("node device", notice->nodeDevice);
	message.AddInt64("node", notice->node);
	message.AddString("from name", notice->name);
	message.AddString("name", notice->toName);

	messaging_target target;
	target.port = subject->port;
	target.token = subject->token;
	send_message(&message, &target, 1);
}


/*!	Checks and sends one notice. Returns B_BUSY when a folder was busy and
	the notice must be tried again later, B_OK otherwise (sent or not). */
static status_t
r5_deliver_notice(r5_walk_cache& cache, r5_notice_subject* subject,
	const r5_notice* notice, bool lastTry)
{
	if (subject->kind == R5_SUBJECT_WATCH) {
		// only moves to another folder come here
		int32 from = (notice->known & R5_KNOWN_FROM) != 0 ? R5_SIDE_VISIBLE
			: r5_check_side(cache, subject, notice->device, notice->directory,
				true, lastTry);
		if (from == R5_SIDE_BUSY)
			return B_BUSY;
		int32 to = (notice->known & R5_KNOWN_TO) != 0 ? R5_SIDE_VISIBLE
			: r5_check_side(cache, subject, notice->device,
				notice->toDirectory, false, lastTry);
		if (to == R5_SIDE_BUSY)
			return B_BUSY;

		if (from == R5_SIDE_VISIBLE && to == R5_SIDE_VISIBLE)
			r5_send_node_moved(subject, notice);
		else if (from == R5_SIDE_VISIBLE) {
			r5_send_node_entry(subject, B_ENTRY_REMOVED, notice->device,
				notice->directory, notice->name, notice->node);
		} else if (to == R5_SIDE_VISIBLE) {
			r5_send_node_entry(subject, B_ENTRY_CREATED, notice->device,
				notice->toDirectory, notice->toName, notice->node);
		}
		return B_OK;
	}

	switch (notice->opcode) {
		case B_ENTRY_CREATED:
		case B_ENTRY_REMOVED:
		{
			int32 side = r5_check_side(cache, subject, notice->device,
				notice->directory, notice->opcode == B_ENTRY_REMOVED,
				lastTry);
			if (side == R5_SIDE_BUSY)
				return B_BUSY;
			if (side == R5_SIDE_VISIBLE) {
				notify_query_entry_created_or_removed(notice->opcode,
					subject->port, subject->token, notice->device,
					notice->directory, notice->name, notice->node);
			}
			break;
		}

		case B_ATTR_CHANGED:
		{
			int32 side = r5_check_side(cache, subject, notice->device,
				notice->directory, false, lastTry);
			if (side == R5_SIDE_BUSY)
				return B_BUSY;
			if (side == R5_SIDE_VISIBLE) {
				notify_query_attr_changed(subject->port, subject->token,
					notice->device, notice->directory, notice->node,
					notice->name, notice->cause);
			}
			break;
		}

		case B_ENTRY_MOVED:
		{
			// a move out of sight is a removal, into sight a creation
			int32 from = r5_check_side(cache, subject, notice->device,
				notice->directory, true, lastTry);
			if (from == R5_SIDE_BUSY)
				return B_BUSY;
			int32 to = r5_check_side(cache, subject, notice->device,
				notice->toDirectory, false, lastTry);
			if (to == R5_SIDE_BUSY)
				return B_BUSY;

			if (from == R5_SIDE_VISIBLE && to == R5_SIDE_VISIBLE) {
				notify_query_entry_moved(B_ENTRY_MOVED, subject->port,
					subject->token, notice->device, notice->directory,
					notice->name, notice->toDirectory, notice->toName,
					notice->node);
			} else if (from == R5_SIDE_VISIBLE) {
				notify_query_entry_created_or_removed(B_ENTRY_REMOVED,
					subject->port, subject->token, notice->device,
					notice->directory, notice->name, notice->node);
			} else if (to == R5_SIDE_VISIBLE) {
				notify_query_entry_created_or_removed(B_ENTRY_CREATED,
					subject->port, subject->token, notice->device,
					notice->toDirectory, notice->toName, notice->node);
			}
			break;
		}
	}

	return B_OK;
}


/*!	One watch of a person that is not uid 0, to be checked again. */
struct r5_watch_check {
	dev_t				device;
	ino_t				node;
	port_id				port;
	int32				token;
	r5_notice_subject*	subject;
		// a reference of its own
};


static bool
r5_is_checked_listener(monitor_listener* listener)
{
	UserNodeListener* user
		= dynamic_cast<UserNodeListener*>(listener->listener);
	return user != NULL && user->R5Subject() != NULL;
}


/*!	A mode or an owner changed (#5197): every watch of a person that is not
	uid 0 is checked again, and a watch whose node that person can no longer
	reach is stopped, without a notice: Haiku has no opcode for it, and the
	owner chose a quiet stop (12 Dec 2026). Called by the worker, without
	locks. */
void
NodeMonitorService::R5RecheckWatches()
{
	RecursiveLocker locker(fRecursiveLock);
	int32 count = 0;
	MonitorHash::Iterator hashIterator = fMonitors.GetIterator();
	while (node_monitor* monitor = hashIterator.Next()) {
		MonitorListenerList::Iterator iterator
			= monitor->listeners.GetIterator();
		while (monitor_listener* listener = iterator.Next()) {
			if (r5_is_checked_listener(listener))
				count++;
		}
	}
	locker.Unlock();
	if (count == 0)
		return;

	r5_watch_check* checks
		= (r5_watch_check*)malloc(count * sizeof(r5_watch_check));
	if (checks == NULL) {
		dprintf("node_monitor: no memory to check %" B_PRId32 " watches "
			"again after a permission change\n", count);
		return;
	}

	// A watch added since was checked when it started, after the change.
	locker.Lock();
	int32 collected = 0;
	MonitorHash::Iterator collectIterator = fMonitors.GetIterator();
	while (collected < count) {
		node_monitor* monitor = collectIterator.Next();
		if (monitor == NULL)
			break;
		MonitorListenerList::Iterator iterator
			= monitor->listeners.GetIterator();
		while (collected < count) {
			monitor_listener* listener = iterator.Next();
			if (listener == NULL)
				break;
			if (!r5_is_checked_listener(listener))
				continue;
			UserNodeListener* user
				= static_cast<UserNodeListener*>(listener->listener);
			r5_watch_check& check = checks[collected++];
			check.device = monitor->device;
			check.node = monitor->node;
			check.port = user->Port();
			check.token = user->Token();
			check.subject = user->R5Subject();
			r5_subject_acquire(check.subject);
		}
	}
	locker.Unlock();

	for (int32 i = 0; i < collected; i++) {
		r5_watch_check& check = checks[i];
		status_t status = r5_vfs_check_node_reachable_for(check.device,
			check.node, check.subject->team, check.subject->uid);
		if (r5_is_denial(status)) {
			// the same listener, if it is still there
			locker.Lock();
			node_monitor* monitor = _MonitorFor(check.device, check.node,
				false);
			if (monitor != NULL) {
				MonitorListenerList::Iterator iterator
					= monitor->listeners.GetIterator();
				while (monitor_listener* listener = iterator.Next()) {
					UserNodeListener* user = dynamic_cast<UserNodeListener*>(
						listener->listener);
					if (user == NULL || user->Port() != check.port
						|| user->Token() != check.token
						|| user->R5Subject() != check.subject) {
						continue;
					}
					io_context* context = listener->context;
					_RemoveListener(listener);
					context->num_monitors--;
					dprintf("node_monitor: watch of team %" B_PRId32 " on %"
						B_PRIdDEV ":%" B_PRIdINO " stopped, it can no longer "
						"be reached\n", check.subject->team, check.device,
						check.node);
					break;
				}
			}
			locker.Unlock();
		}
		r5_subject_release(check.subject);
	}

	free(checks);
}


/*!	Waits for a subject whose turn it is and takes it off the ready list.
	sR5NoticeLock is held. */
static r5_notice_subject*
r5_next_ready_subject_locked(r5_walk_cache& cache)
{
	while (true) {
		const bigtime_t now = system_time();
		bigtime_t wakeUp = B_INFINITE_TIMEOUT;

		// the watches are checked again first (#5197); NULL tells the
		// worker so
		if (sR5RecheckWatches) {
			const bigtime_t due = sR5LastWatchRecheck
				+ kR5WatchRecheckInterval;
			if (due <= now)
				return NULL;
			wakeUp = due;
		}

		R5ReadyList::Iterator iterator = sR5ReadySubjects.GetIterator();
		while (r5_notice_subject* subject = iterator.Next()) {
			if (subject->retryTime <= now) {
				sR5ReadySubjects.Remove(subject);
				subject->inReady = false;
				return subject;
			}
			if (subject->retryTime < wakeUp)
				wakeUp = subject->retryTime;
		}

		if (sR5ReadySubjects.IsEmpty() && !sR5RecheckWatches) {
			// idle: answers may be stale by the next notice
			cache.count = 0;
			cache.next = 0;
			sR5NoticeCondition.Wait(&sR5NoticeLock);
		} else {
			sR5NoticeCondition.Wait(&sR5NoticeLock, B_ABSOLUTE_TIMEOUT,
				wakeUp);
		}
	}
}


static status_t
r5_notice_worker(void*)
{
	r5_walk_cache cache;
	cache.count = 0;
	cache.next = 0;
	cache.generation = 0;

	while (true) {
		MutexLocker locker(sR5NoticeLock);

		r5_notice_subject* subject = r5_next_ready_subject_locked(cache);
		if (subject == NULL) {
			// a mode or an owner changed: check the watches again (#5197)
			sR5RecheckWatches = false;
			sR5LastWatchRecheck = system_time();
			locker.Unlock();
			sNodeMonitorService.R5RecheckWatches();
			continue;
		}
		r5_notice* notice = subject->notices.RemoveHead();
		if (notice == NULL) {
			// cannot happen: a subject is only ready with notices
			continue;
		}
		subject->processing = true;
		const bool lastTry = subject->busyRetries >= kR5BusyRetries;
		locker.Unlock();

		// the subject cannot be deleted while it is processed
		status_t status = r5_deliver_notice(cache, subject, notice, lastTry);

		locker.Lock();
		subject->processing = false;

		if (status == B_BUSY && !subject->closed) {
			// back to the head: the notices of a subject stay in order
			subject->notices.Insert(notice, false);
			subject->busyRetries++;
			subject->retryTime = system_time() + kR5BusyRetryDelay;
		} else {
			r5_free_notice(notice);
			subject->queued--;
			sR5QueuedTotal--;
			subject->busyRetries = 0;
			subject->retryTime = 0;
		}

		if (subject->closed) {
			// released while it was processed; its other notices are gone
			delete subject;
			continue;
		}

		if (!subject->notices.IsEmpty() && !subject->inReady) {
			sR5ReadySubjects.Add(subject);
			subject->inReady = true;
		}
	}

	return B_OK;
}


static status_t
r5_start_notice_worker_locked()
{
	if (sR5NoticeThread >= 0)
		return B_OK;

	thread_id thread = spawn_kernel_thread(r5_notice_worker,
		"r5 checked notices", B_NORMAL_PRIORITY, NULL);
	if (thread < 0)
		return thread;

	sR5NoticeThread = thread;
	resume_thread(thread);
	return B_OK;
}


//	#pragma mark - R5 checked notices: entry points


/*!	Called by the notify_query_*() functions, with the file system's locks
	held. Queues the notice when the query was opened by a person and
	returns true; returns false when the caller sends it right away (the
	kernel or uid 0 opened it).
*/
static bool
r5_queue_query_notice(int32 opcode, port_id port, int32 token, dev_t device,
	ino_t directory, const char* name, ino_t toDirectory, const char* toName,
	ino_t node, int32 cause)
{
	if (name == NULL || (opcode == B_ENTRY_MOVED && toName == NULL)) {
		// the plain functions answer B_BAD_VALUE
		return false;
	}

	MutexLocker locker(sR5NoticeLock);

	r5_notice_subject* subject
		= r5_find_query_subject_locked(port, token, device);
	if (subject == NULL)
		return false;

	r5_enqueue_notice_locked(subject, r5_create_notice(opcode, device,
		directory, name, toDirectory, toName, node, device, cause, 0));
	return true;
}


static void
r5_queue_watch_move(r5_notice_subject* subject, uint32 known, dev_t device,
	ino_t fromDirectory, const char* fromName, ino_t toDirectory,
	const char* toName, dev_t nodeDevice, ino_t node)
{
	MutexLocker locker(sR5NoticeLock);
	r5_enqueue_notice_locked(subject, r5_create_notice(B_ENTRY_MOVED, device,
		fromDirectory, fromName, toDirectory, toName, node, nodeDevice, 0,
		known));
}


status_t
r5_live_query_register(dev_t device, port_id port, int32 token,
	team_id team, uid_t uid, void** _handle)
{
	r5_live_query_registration* registration
		= new(std::nothrow) r5_live_query_registration;
	r5_notice_subject* created = new(std::nothrow) r5_notice_subject(
		R5_SUBJECT_QUERY, port, token, device, team, uid);
	if (registration == NULL || created == NULL) {
		delete registration;
		delete created;
		return B_NO_MEMORY;
	}

	MutexLocker locker(sR5NoticeLock);

	status_t status = r5_start_notice_worker_locked();
	r5_notice_subject* subject = NULL;
	if (status == B_OK) {
		subject = r5_find_query_subject_locked(port, token, device);
		if (subject != NULL && (subject->team != team || subject->uid != uid)) {
			// the notices of the two could not be told apart
			status = B_BUSY;
		}
	}
	if (status != B_OK) {
		locker.Unlock();
		delete registration;
		delete created;
		return status;
	}

	if (subject != NULL)
		subject->refCount++;
	else {
		subject = created;
		created = NULL;
		sR5Subjects.Add(subject);
	}

	registration->cookie = NULL;
	registration->subject = subject;
	sR5Registrations.Add(registration);
	*_handle = registration;

	locker.Unlock();
	delete created;
	return B_OK;
}


void
r5_live_query_set_cookie(void* handle, void* cookie)
{
	MutexLocker locker(sR5NoticeLock);
	((r5_live_query_registration*)handle)->cookie = cookie;
}


void*
r5_live_query_detach(void* cookie)
{
	MutexLocker locker(sR5NoticeLock);
	r5_live_query_registration* registration
		= r5_find_registration_locked(cookie);
	if (registration != NULL)
		registration->cookie = NULL;
	return registration;
}


void
r5_live_query_unregister(void* handle)
{
	r5_live_query_registration* registration
		= (r5_live_query_registration*)handle;

	MutexLocker locker(sR5NoticeLock);
	sR5Registrations.Remove(registration);
	r5_release_subject_locked(registration->subject);
	locker.Unlock();

	delete registration;
}


void
r5_live_query_note_reachable(void* cookie, team_id reader, dev_t device,
	ino_t directory, uint32 generation)
{
	MutexLocker locker(sR5NoticeLock);
	// found before a mode or an owner changed: it may be wrong now (#5197)
	if (generation != sR5PermissionGeneration)
		return;
	r5_live_query_registration* registration
		= r5_find_registration_locked(cookie);
	if (registration != NULL && registration->subject->team == reader)
		r5_reachable_add_locked(registration->subject, device, directory);
}


// SPDX-SnippetEnd
//	#pragma mark - private kernel API


status_t
remove_node_monitors(struct io_context *context)
{
	return sNodeMonitorService.RemoveListeners(context);
}


status_t
node_monitor_init(void)
{
	new(&sNodeMonitorSender) UserMessagingMessageSender();
	new(&sNodeMonitorService) NodeMonitorService();

	if (sNodeMonitorService.InitCheck() < B_OK)
		panic("initializing node monitor failed\n");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	new(&sR5Subjects) R5SubjectList;
	new(&sR5ReadySubjects) R5ReadyList;
	new(&sR5Registrations) R5RegistrationList;
	sR5NoticeCondition.Init(&sR5ReadySubjects, "r5 checked notices");
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
notify_unmount(dev_t device)
{
	return sNodeMonitorService.NotifyUnmount(device);
}


status_t
notify_mount(dev_t device, dev_t parentDevice, ino_t parentDirectory)
{
	return sNodeMonitorService.NotifyMount(device, parentDevice,
		parentDirectory);
}


status_t
remove_node_listener(dev_t device, ino_t node, NotificationListener& listener)
{
	return sNodeMonitorService.RemoveListener(get_current_io_context(true),
		device, node, listener);
}


status_t
add_node_listener(dev_t device, ino_t node, uint32 flags,
	NotificationListener& listener)
{
	return sNodeMonitorService.AddListener(get_current_io_context(true),
		device, node, flags, listener);
}


//	#pragma mark - public kernel API


/*!	\brief Notifies all interested listeners that an entry has been created.
  	\param device The ID of the mounted FS, the entry lives in.
  	\param directory The entry's parent directory ID.
  	\param name The entry's name.
  	\param node The ID of the node the entry refers to.
  	\return
  	- \c B_OK, if everything went fine,
  	- another error code otherwise.
*/
status_t
notify_entry_created(dev_t device, ino_t directory, const char *name,
	ino_t node)
{
	return sNodeMonitorService.NotifyEntryCreatedOrRemoved(B_ENTRY_CREATED,
		device, directory, name, node);
}


/*!	\brief Notifies all interested listeners that an entry has been removed.
  	\param device The ID of the mounted FS, the entry lived in.
  	\param directory The entry's former parent directory ID.
  	\param name The entry's name.
  	\param node The ID of the node the entry referred to.
  	\return
  	- \c B_OK, if everything went fine,
  	- another error code otherwise.
*/
status_t
notify_entry_removed(dev_t device, ino_t directory, const char *name,
	ino_t node)
{
	return sNodeMonitorService.NotifyEntryCreatedOrRemoved(B_ENTRY_REMOVED,
		device, directory, name, node);
}


/*!	\brief Notifies all interested listeners that an entry has been moved.
  	\param device The ID of the mounted FS, the entry lives in.
  	\param fromDirectory The entry's previous parent directory ID.
  	\param fromName The entry's previous name.
  	\param toDirectory The entry's new parent directory ID.
  	\param toName The entry's new name.
  	\param node The ID of the node the entry refers to.
  	\return
  	- \c B_OK, if everything went fine,
  	- another error code otherwise.
*/
status_t
notify_entry_moved(dev_t device, ino_t fromDirectory,
	const char *fromName, ino_t toDirectory, const char *toName,
	ino_t node)
{
	return sNodeMonitorService.NotifyEntryMoved(device, fromDirectory,
		fromName, toDirectory, toName, node);
}


/*!	\brief Notifies all interested listeners that a node's stat data have
  		   changed.
  	\param device The ID of the mounted FS, the node lives in.
  	\param node The ID of the node.
  	\param statFields A bitwise combination of one or more of the \c B_STAT_*
  		   constants defined in <NodeMonitor.h>, indicating what fields of the
  		   stat data have changed.
  	\return
  	- \c B_OK, if everything went fine,
  	- another error code otherwise.
*/
status_t
notify_stat_changed(dev_t device, ino_t directory, ino_t node,
	uint32 statFields)
{
	return sNodeMonitorService.NotifyStatChanged(device, directory, node,
		statFields);
}


/*!	\brief Notifies all interested listeners that a node attribute has changed.
  	\param device The ID of the mounted FS, the node lives in.
  	\param node The ID of the node.
  	\param attribute The attribute's name.
  	\param cause Either of \c B_ATTR_CREATED, \c B_ATTR_REMOVED, or
  		   \c B_ATTR_CHANGED, indicating what exactly happened to the attribute.
  	\return
  	- \c B_OK, if everything went fine,
  	- another error code otherwise.
*/
status_t
notify_attribute_changed(dev_t device, ino_t directory, ino_t node,
	const char *attribute, int32 cause)
{
	return sNodeMonitorService.NotifyAttributeChanged(device, directory, node,
		attribute, cause);
}


/*!	\brief Notifies the listener of a live query that an entry has been added
  		   to the query (for whatever reason).
  	\param port The target port of the listener.
  	\param token The BHandler token of the listener.
  	\param device The ID of the mounted FS, the entry lives in.
  	\param directory The entry's parent directory ID.
  	\param name The entry's name.
  	\param node The ID of the node the entry refers to.
  	\return
  	- \c B_OK, if everything went fine,
  	- another error code otherwise.
*/
status_t
notify_query_entry_created(port_id port, int32 token, dev_t device,
	ino_t directory, const char *name, ino_t node)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (r5_queue_query_notice(B_ENTRY_CREATED, port, token, device,
			directory, name, -1, NULL, node, 0))
		return B_OK;
	// SPDX-SnippetEnd
	return notify_query_entry_created_or_removed(B_ENTRY_CREATED, port, token,
		device, directory, name, node);
}


/*!	\brief Notifies the listener of a live query that an entry has been removed
  		   from the query (for whatever reason).
  	\param port The target port of the listener.
  	\param token The BHandler token of the listener.
  	\param device The ID of the mounted FS, the entry lives in.
  	\param directory The entry's parent directory ID.
  	\param name The entry's name.
  	\param node The ID of the node the entry refers to.
  	\return
  	- \c B_OK, if everything went fine,
  	- another error code otherwise.
*/
status_t
notify_query_entry_removed(port_id port, int32 token, dev_t device,
	ino_t directory, const char *name, ino_t node)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (r5_queue_query_notice(B_ENTRY_REMOVED, port, token, device,
			directory, name, -1, NULL, node, 0))
		return B_OK;
	// SPDX-SnippetEnd
	return notify_query_entry_created_or_removed(B_ENTRY_REMOVED, port, token,
		device, directory, name, node);
}


/*!	\brief Notifies the listener of a live query that an entry has been moved.
  	\param port The target port of the listener.
  	\param token The BHandler token of the listener.
  	\param device The ID of the mounted FS, the entry lives in.
	\param fromDirectory The old parent directory ID.
	\param toDirectory The new parent directory ID.
	\param fromName The entry's old name.
	\param toName The entry's new name.
  	\param node The ID of the node the entry refers to.
  	\return
  	- \c B_OK, if everything went fine,
  	- another error code otherwise.
*/
status_t
notify_query_entry_moved(port_id port, int32 token, dev_t device, ino_t fromDirectory,
	const char *fromName, ino_t toDirectory, const char *toName,
	ino_t node)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (r5_queue_query_notice(B_ENTRY_MOVED, port, token, device,
			fromDirectory, fromName, toDirectory, toName, node, 0))
		return B_OK;
	// SPDX-SnippetEnd
	return notify_query_entry_moved(B_ENTRY_MOVED, port, token,
		device, fromDirectory, fromName, toDirectory, toName, node);
}


/*!	\brief Notifies the listener of a live query that an entry has been changed
		and is still in the query (for whatever reason).
	\param port The target port of the listener.
	\param token The BHandler token of the listener.
	\param device The ID of the mounted FS, the entry lives in.
	\param directory The entry's parent directory ID.
	\param name The entry's name.
	\param node The ID of the node the entry refers to.
	\return
	- \c B_OK, if everything went fine,
	- another error code otherwise.
*/
status_t
notify_query_attribute_changed(port_id port, int32 token, dev_t device,
	ino_t directory, ino_t node, const char* attribute, int32 cause)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (r5_queue_query_notice(B_ATTR_CHANGED, port, token, device,
			directory, attribute, -1, NULL, node, cause))
		return B_OK;
	// SPDX-SnippetEnd
	return notify_query_attr_changed(port, token,
		device, directory, node, attribute, cause);
}


//	#pragma mark - User syscalls


// TODO: We should verify that the port specified in the syscalls does actually
// belong to the calling team. The situation is complicated by the fact that a
// port can be transferred to another team. Consequently we should remove all
// associated monitor listeners when a port is transferred/deleted.


status_t
_user_stop_notifying(port_id port, uint32 token)
{
	io_context *context = get_current_io_context(false);

	return sNodeMonitorService.RemoveUserListeners(context, port, token);
}


status_t
_user_start_watching(dev_t device, ino_t node, uint32 flags, port_id port,
	uint32 token)
{
	io_context *context = get_current_io_context(false);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: folders by reference (docs/MULTIUSER.md). A node is watched only
	// when a path walk could reach it; a whole volume only by uid 0.
	if (geteuid() != 0) {
		if ((flags & B_WATCH_VOLUME) != 0)
			return B_PERMISSION_DENIED;
		if ((flags & ~B_WATCH_MOUNT) != 0) {
			status_t status = r5_vfs_check_node_reachable(device, node);
			if (status != B_OK)
				return status;
		}
	}

	// SPDX-SnippetEnd
	UserNodeListener listener(port, token);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: a person's moves to another folder are checked for the team and
	// uid that start the watch (_R5SendMovedMessage())
	if (geteuid() != 0) {
		r5_notice_subject* subject;
		status_t status = r5_watch_subject_get(port, token, &subject);
		if (status != B_OK)
			return status;
		listener.R5SetSubject(subject);
	}
	// SPDX-SnippetEnd
	return sNodeMonitorService.UpdateUserListener(context, device, node, flags,
		listener);
}


status_t
_user_stop_watching(dev_t device, ino_t node, port_id port, uint32 token)
{
	io_context *context = get_current_io_context(false);

	UserNodeListener listener(port, token);
	return sNodeMonitorService.RemoveListener(context, device, node,
		listener);
}

