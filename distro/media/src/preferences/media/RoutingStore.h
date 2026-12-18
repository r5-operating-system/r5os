/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The connections the person made or broke on Media's Routing page (issue
 * #5680, owner, 18 Dec 2026): only the person's own changes, not what
 * programs connect themselves. Each one is kept the way Cortex keeps a
 * connection in a node set (ConnectionIO, LiveNodeIO): a node by its system
 * key (AUDIO_MIXER, AUDIO_OUTPUT, AUDIO_INPUT, VIDEO_INPUT, VIDEO_OUTPUT)
 * or by its name and kinds, an output and an input by name. A node the
 * person added from the add-ons palette is kept as Cortex's DormantNodeIO
 * keeps one: the add-on's flavor by name and id, so that it is made again
 * when it is missing and its connections can come back. The file is a
 * flattened BMessage, ~/config/settings/Media/Routing, of the person who
 * runs Media. Media puts the changes back while it runs: when it starts,
 * after a restart of the media server and when a node it waits for comes.
 * A change whose node is missing stays in the file until the node is back.
 */
#ifndef ROUTING_STORE_H
#define ROUTING_STORE_H


#include <MediaDefs.h>
#include <Message.h>
#include <ObjectList.h>
#include <String.h>

#include "cortex_defs.h"


__BEGIN_CORTEX_NAMESPACE
class NodeManager;
__END_CORTEX_NAMESPACE

typedef CORTEX_NAMESPACE::NodeManager RoutingNodeManager;


// One end of a saved connection: the node and the output or input name.
struct RoutingEnd {
	BString						key;
	BString						node;
	int64						kinds;
	BString						name;

								RoutingEnd();

			bool				operator==(const RoutingEnd& other) const;
};


// A node the person added from the add-ons palette.
struct RoutingNode {
	// the live node, as RoutingEnd
	BString						node;
	int64						kinds;
	// the flavor it was made from
	BString						flavor;
	int32						flavorID;

								RoutingNode();

			bool				operator==(const RoutingNode& other) const;
};


struct RoutingPatch {
	RoutingEnd					output;
	RoutingEnd					input;
	// the format the connection was asked for; B_MEDIA_NO_TYPE: any
	media_format				format;

								RoutingPatch();

			// The format does not count: the same two ends are the same
			// connection.
			bool				operator==(const RoutingPatch& other) const;
};


class RoutingStore {
public:
								RoutingStore();

			// a copy of other, as when the page was opened
			void				SetTo(const RoutingStore& other);

			status_t			Load();
			status_t			Save() const;

			// From a BMessage of MediaRoutingView::M_ROUTING_CHANGED: the
			// ends of that connection as Cortex saves them. The nodes must
			// still be there.
	static	status_t			PatchFor(RoutingNodeManager* manager,
									const BMessage* routingChanged,
									RoutingPatch& patch, bool& connected);

			// The person connected or broke a connection on the page. One
			// that undoes an earlier change takes that change away.
			void				Connected(const RoutingPatch& patch);
			void				Disconnected(const RoutingPatch& patch);

			// From a BMessage of MediaRoutingView::M_ROUTING_NODE_CHANGED.
			// A released node takes its saved connections with it.
			void				NodeChanged(const BMessage* nodeChanged);

			bool				IsEmpty() const;
			bool				operator==(const RoutingStore& other) const;

			// Makes the added nodes that are missing, breaks the saved
			// broken connections that are there, then makes the saved
			// connections whose nodes and ends are free. Doing it again
			// changes nothing.
			void				Apply(RoutingNodeManager* manager) const;

			// Takes the live connections from this store's changes to
			// those of target (Revert, Defaults), then becomes target.
			void				MoveTo(const RoutingStore& target,
									RoutingNodeManager* manager);

			bool				ShowAll() const { return fShowAll; }
			void				SetShowAll(bool showAll)
									{ fShowAll = showAll; }
			// the place of the boxes (MediaRoutingView::exportState())
			const BMessage&		ViewState() const { return fViewState; }
			void				SetViewState(const BMessage& state)
									{ fViewState = state; }

private:
								RoutingStore(const RoutingStore& other);
			RoutingStore&		operator=(const RoutingStore& other);

			void				_Copy(const RoutingStore& other);

			BObjectList<RoutingNode, true> fAdded;
			BObjectList<RoutingPatch, true> fConnect;
			BObjectList<RoutingPatch, true> fDisconnect;
			bool				fShowAll;
			BMessage			fViewState;
};


#endif	// ROUTING_STORE_H
