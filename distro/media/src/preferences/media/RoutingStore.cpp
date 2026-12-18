/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "RoutingStore.h"

#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <MediaAddOn.h>
#include <MediaNode.h>
#include <MediaRoster.h>
#include <Path.h>

#include <string.h>

#include <vector>

#include "Connection.h"
#include "NodeManager.h"
#include "NodeRef.h"
#include "NodeSetIOContext.h"
#include "route_app_io.h"


__USE_CORTEX_NAMESPACE


static const uint32 kRoutingWhat = 'r5Rt';
static const char* kSettingsFolder = "Media";
static const char* kSettingsFile = "Routing";


// #pragma mark - RoutingEnd, RoutingPatch


RoutingEnd::RoutingEnd()
	:
	kinds(0)
{
}


bool
RoutingEnd::operator==(const RoutingEnd& other) const
{
	return key == other.key && node == other.node && kinds == other.kinds
		&& name == other.name;
}


RoutingNode::RoutingNode()
	:
	kinds(0),
	flavorID(0)
{
}


bool
RoutingNode::operator==(const RoutingNode& other) const
{
	return node == other.node && kinds == other.kinds;
}


RoutingPatch::RoutingPatch()
{
	format.type = B_MEDIA_NO_TYPE;
}


bool
RoutingPatch::operator==(const RoutingPatch& other) const
{
	return output == other.output && input == other.input;
}


// #pragma mark - reading and writing


static void
add_end(BMessage& message, const char* prefix, const RoutingEnd& end)
{
	BString field;
	field.SetToFormat("%s_key", prefix);
	message.AddString(field.String(), end.key);
	field.SetToFormat("%s_node", prefix);
	message.AddString(field.String(), end.node);
	field.SetToFormat("%s_kinds", prefix);
	message.AddInt64(field.String(), end.kinds);
	field.SetToFormat("%s_name", prefix);
	message.AddString(field.String(), end.name);
}


static status_t
find_end(const BMessage& message, const char* prefix, RoutingEnd& end)
{
	BString field;
	field.SetToFormat("%s_key", prefix);
	status_t status = message.FindString(field.String(), &end.key);
	field.SetToFormat("%s_node", prefix);
	if (status == B_OK)
		status = message.FindString(field.String(), &end.node);
	field.SetToFormat("%s_kinds", prefix);
	if (status == B_OK)
		status = message.FindInt64(field.String(), &end.kinds);
	field.SetToFormat("%s_name", prefix);
	if (status == B_OK)
		status = message.FindString(field.String(), &end.name);
	return status;
}


static void
add_patches(BMessage& archive, const char* field,
	const BObjectList<RoutingPatch, true>& patches)
{
	for (int32 i = 0; i < patches.CountItems(); i++) {
		const RoutingPatch* patch = patches.ItemAt(i);
		BMessage message;
		add_end(message, "output", patch->output);
		add_end(message, "input", patch->input);
		message.AddData("format", B_RAW_TYPE, &patch->format,
			sizeof(media_format));
		archive.AddMessage(field, &message);
	}
}


static void
add_nodes(BMessage& archive, const BObjectList<RoutingNode, true>& nodes)
{
	for (int32 i = 0; i < nodes.CountItems(); i++) {
		const RoutingNode* node = nodes.ItemAt(i);
		BMessage message;
		message.AddString("node", node->node);
		message.AddInt64("kinds", node->kinds);
		message.AddString("flavor", node->flavor);
		message.AddInt32("flavor_id", node->flavorID);
		archive.AddMessage("added", &message);
	}
}


static void
find_nodes(const BMessage& archive, BObjectList<RoutingNode, true>& nodes)
{
	BMessage message;
	for (int32 i = 0; archive.FindMessage("added", i, &message) == B_OK; i++) {
		RoutingNode* node = new RoutingNode;
		if (message.FindString("node", &node->node) != B_OK
			|| message.FindInt64("kinds", &node->kinds) != B_OK
			|| message.FindString("flavor", &node->flavor) != B_OK
			|| message.FindInt32("flavor_id", &node->flavorID) != B_OK) {
			delete node;
			continue;
		}
		nodes.AddItem(node);
	}
}


static void
find_patches(const BMessage& archive, const char* field,
	BObjectList<RoutingPatch, true>& patches)
{
	BMessage message;
	for (int32 i = 0; archive.FindMessage(field, i, &message) == B_OK; i++) {
		RoutingPatch* patch = new RoutingPatch;
		const void* data;
		ssize_t size;
		if (find_end(message, "output", patch->output) != B_OK
			|| find_end(message, "input", patch->input) != B_OK) {
			delete patch;
			continue;
		}
		if (message.FindData("format", B_RAW_TYPE, &data, &size) == B_OK
			&& size == (ssize_t)sizeof(media_format)) {
			memcpy(&patch->format, data, sizeof(media_format));
		}
		patches.AddItem(patch);
	}
}


static status_t
settings_path(BPath& path, bool create)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path, create);
	if (status == B_OK)
		status = path.Append(kSettingsFolder);
	if (status == B_OK && create)
		status = create_directory(path.Path(), 0755);
	if (status == B_OK)
		status = path.Append(kSettingsFile);
	return status;
}


// #pragma mark - the live graph


// The node of one end, found as Cortex's LiveNodeIO::getNode() finds it:
// a system node by its key, any other by its name and kinds.
static status_t
find_node(NodeManager* manager, const RoutingEnd& end, NodeRef** _ref)
{
	media_node_id id;
	status_t status;
	if (end.key.Length() > 0)
		status = _match_system_node_key(end.key.String(), manager, &id);
	else
		status = _match_node_signature(end.node.String(), end.kinds, &id);
	if (status != B_OK)
		return status;
	return manager->getNodeRef(id, _ref);
}


// The names of a live connection as RoutingStore keeps them: those from
// before it was made when the node manager knows them (the hints, as
// Cortex's ConnectionIO), otherwise the names it has now.
static void
connection_names(const Connection& connection, BString& output,
	BString& input)
{
	const char* hint;
	media_format format;
	output = connection.outputName();
	input = connection.inputName();
	if (connection.getOutputHint(&hint, &format) == B_OK)
		output = hint;
	if (connection.getInputHint(&hint, &format) == B_OK)
		input = hint;
}


// The live connection of a patch. When no connection between the two nodes
// has those names, the only connection between them is taken.
static status_t
find_connection(NodeManager* manager, const RoutingPatch& patch,
	Connection& _connection)
{
	NodeRef* source;
	NodeRef* destination;
	if (find_node(manager, patch.output, &source) != B_OK
		|| find_node(manager, patch.input, &destination) != B_OK) {
		return B_NAME_NOT_FOUND;
	}

	Autolock lock(manager);
	int32 between = 0;
	Connection only;
	Connection connection;
	void* cookie = NULL;
	while (manager->getNextConnection(&connection, &cookie) == B_OK) {
		if (connection.sourceNode() != source->id()
			|| connection.destinationNode() != destination->id()) {
			continue;
		}
		BString output;
		BString input;
		connection_names(connection, output, input);
		if (output == patch.output.name && input == patch.input.name) {
			manager->disposeConnectionCookie(&cookie);
			_connection = connection;
			return B_OK;
		}
		between++;
		only = connection;
	}
	if (between != 1)
		return B_NAME_NOT_FOUND;
	_connection = only;
	return B_OK;
}


// An added node that is missing is made again from its flavor, as Cortex's
// DormantNodeIO::instantiate() does, in Cortex's add-on host
// (RouteAppNodeManager(true)), so it stays when Media quits.
static status_t
make_node(NodeManager* manager, const RoutingNode& node)
{
	media_node_id id;
	if (_match_node_signature(node.node.String(), node.kinds, &id) == B_OK)
		return B_OK;

	BMediaRoster* roster = BMediaRoster::Roster();
	if (roster == NULL)
		return B_NO_INIT;
	dormant_node_info flavors[32];
	int32 count = B_COUNT_OF(flavors);
	status_t status = roster->GetDormantNodes(flavors, &count, NULL, NULL,
		node.flavor.String());
	if (status != B_OK)
		return status;
	const dormant_node_info* flavor = NULL;
	for (int32 i = 0; i < count; i++) {
		if (flavors[i].flavor_id == node.flavorID)
			flavor = &flavors[i];
	}
	if (flavor == NULL && count > 0)
		flavor = &flavors[0];
	if (flavor == NULL)
		return B_NAME_NOT_FOUND;
	NodeRef* ref;
	// not forever: Media's window waits
	return manager->instantiate(*flavor, &ref, 5000000LL);
}


static status_t
release_node(NodeManager* manager, const RoutingNode& node)
{
	media_node_id id;
	status_t status = _match_node_signature(node.node.String(), node.kinds,
		&id);
	NodeRef* ref;
	if (status == B_OK)
		status = manager->getNodeRef(id, &ref);
	if (status != B_OK)
		return status;
	return ref->releaseNode();
}


static status_t
break_patch(NodeManager* manager, const RoutingPatch& patch)
{
	Connection connection;
	status_t status = find_connection(manager, patch, connection);
	if (status != B_OK)
		return status;
	return manager->disconnect(connection);
}


// Makes the connection as Cortex's ConnectionIO::instantiate() does: a free
// output and a free input with the saved names. A node with one free
// output (or input) that has another name now uses that one.
static status_t
make_patch(NodeManager* manager, const RoutingPatch& patch)
{
	Connection existing;
	if (find_connection(manager, patch, existing) == B_OK)
		return B_OK;

	NodeRef* source;
	NodeRef* destination;
	if (find_node(manager, patch.output, &source) != B_OK
		|| find_node(manager, patch.input, &destination) != B_OK) {
		return B_NAME_NOT_FOUND;
	}

	std::vector<media_output> outputs;
	status_t status = source->getFreeOutputs(outputs);
	if (status != B_OK)
		return status;
	const media_output* output = NULL;
	for (size_t i = 0; i < outputs.size(); i++) {
		if (patch.output.name == outputs[i].name)
			output = &outputs[i];
	}
	if (output == NULL && outputs.size() == 1)
		output = &outputs[0];

	std::vector<media_input> inputs;
	status = destination->getFreeInputs(inputs);
	if (status != B_OK)
		return status;
	const media_input* input = NULL;
	for (size_t i = 0; i < inputs.size(); i++) {
		if (patch.input.name == inputs[i].name)
			input = &inputs[i];
	}
	if (input == NULL && inputs.size() == 1)
		input = &inputs[0];

	if (output == NULL || input == NULL)
		return B_NAME_NOT_FOUND;
	if (patch.format.type != B_MEDIA_NO_TYPE)
		return manager->connect(*output, *input, patch.format);
	return manager->connect(*output, *input);
}


// #pragma mark - RoutingStore


RoutingStore::RoutingStore()
	:
	fShowAll(false)
{
}


RoutingStore::RoutingStore(const RoutingStore& other)
	:
	fShowAll(false)
{
	_Copy(other);
}


RoutingStore&
RoutingStore::operator=(const RoutingStore& other)
{
	if (this != &other)
		_Copy(other);
	return *this;
}


status_t
RoutingStore::Load()
{
	BPath path;
	status_t status = settings_path(path, false);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	BMessage archive;
	status = archive.Unflatten(&file);
	if (status != B_OK)
		return status;
	if (archive.what != kRoutingWhat)
		return B_BAD_DATA;

	fAdded.MakeEmpty();
	fConnect.MakeEmpty();
	fDisconnect.MakeEmpty();
	find_nodes(archive, fAdded);
	find_patches(archive, "connect", fConnect);
	find_patches(archive, "disconnect", fDisconnect);
	if (archive.FindBool("show_all", &fShowAll) != B_OK)
		fShowAll = false;
	if (archive.FindMessage("view", &fViewState) != B_OK)
		fViewState.MakeEmpty();
	return B_OK;
}


status_t
RoutingStore::Save() const
{
	BMessage archive(kRoutingWhat);
	add_nodes(archive, fAdded);
	add_patches(archive, "connect", fConnect);
	add_patches(archive, "disconnect", fDisconnect);
	archive.AddBool("show_all", fShowAll);
	archive.AddMessage("view", &fViewState);

	BPath path;
	status_t status = settings_path(path, true);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	return archive.Flatten(&file);
}


/*static*/ status_t
RoutingStore::PatchFor(RoutingNodeManager* manager,
	const BMessage* routingChanged, RoutingPatch& patch, bool& connected)
{
	int32 source;
	int32 destination;
	const char* output;
	const char* input;
	status_t status = routingChanged->FindBool("connected", &connected);
	if (status == B_OK)
		status = routingChanged->FindInt32("source", &source);
	if (status == B_OK)
		status = routingChanged->FindInt32("destination", &destination);
	if (status == B_OK)
		status = routingChanged->FindString("output", &output);
	if (status == B_OK)
		status = routingChanged->FindString("input", &input);
	if (status != B_OK)
		return status;

	// The signature Cortex writes for a node in a node set.
	NodeSetIOContext context;
	status = _get_node_signature(manager, &context, source, patch.output.key,
		patch.output.node, patch.output.kinds);
	if (status == B_OK) {
		status = _get_node_signature(manager, &context, destination,
			patch.input.key, patch.input.node, patch.input.kinds);
	}
	if (status != B_OK)
		return status;
	patch.output.name = output;
	patch.input.name = input;

	const void* data;
	ssize_t size;
	patch.format.type = B_MEDIA_NO_TYPE;
	if (routingChanged->FindData("format", B_RAW_TYPE, &data, &size) == B_OK
		&& size == (ssize_t)sizeof(media_format)) {
		memcpy(&patch.format, data, sizeof(media_format));
	}
	return B_OK;
}


void
RoutingStore::Connected(const RoutingPatch& patch)
{
	for (int32 i = 0; i < fDisconnect.CountItems(); i++) {
		if (*fDisconnect.ItemAt(i) == patch) {
			// the person put back a connection they broke
			delete fDisconnect.RemoveItemAt(i);
			return;
		}
	}
	for (int32 i = 0; i < fConnect.CountItems(); i++) {
		if (*fConnect.ItemAt(i) == patch)
			return;
	}
	fConnect.AddItem(new RoutingPatch(patch));
}


void
RoutingStore::Disconnected(const RoutingPatch& patch)
{
	for (int32 i = 0; i < fConnect.CountItems(); i++) {
		if (*fConnect.ItemAt(i) == patch) {
			// the person took away a connection they made
			delete fConnect.RemoveItemAt(i);
			return;
		}
	}
	for (int32 i = 0; i < fDisconnect.CountItems(); i++) {
		if (*fDisconnect.ItemAt(i) == patch)
			return;
	}
	fDisconnect.AddItem(new RoutingPatch(patch));
}


static bool
uses_node(const RoutingEnd& end, const RoutingNode& node)
{
	return end.key.Length() == 0 && end.node == node.node
		&& end.kinds == node.kinds;
}


void
RoutingStore::NodeChanged(const BMessage* nodeChanged)
{
	bool added;
	RoutingNode node;
	if (nodeChanged->FindBool("added", &added) != B_OK
		|| nodeChanged->FindString("node", &node.node) != B_OK
		|| nodeChanged->FindInt64("kinds", &node.kinds) != B_OK) {
		return;
	}

	if (added) {
		const void* data;
		ssize_t size;
		if (nodeChanged->FindData("dormant", B_RAW_TYPE, &data, &size) != B_OK
			|| size != (ssize_t)sizeof(dormant_node_info)) {
			return;
		}
		const dormant_node_info* info = (const dormant_node_info*)data;
		node.flavor = info->name;
		node.flavorID = info->flavor_id;
		// Two of the same flavor have the same name: one is kept.
		for (int32 i = 0; i < fAdded.CountItems(); i++) {
			if (*fAdded.ItemAt(i) == node)
				return;
		}
		fAdded.AddItem(new RoutingNode(node));
		return;
	}

	for (int32 i = fAdded.CountItems() - 1; i >= 0; i--) {
		if (*fAdded.ItemAt(i) == node)
			delete fAdded.RemoveItemAt(i);
	}
	BObjectList<RoutingPatch, true>* lists[] = { &fConnect, &fDisconnect };
	for (uint32 l = 0; l < B_COUNT_OF(lists); l++) {
		for (int32 i = lists[l]->CountItems() - 1; i >= 0; i--) {
			RoutingPatch* patch = lists[l]->ItemAt(i);
			if (uses_node(patch->output, node) || uses_node(patch->input, node))
				delete lists[l]->RemoveItemAt(i);
		}
	}
}


bool
RoutingStore::IsEmpty() const
{
	return fAdded.IsEmpty() && fConnect.IsEmpty() && fDisconnect.IsEmpty();
}


static bool
has_patch(const BObjectList<RoutingPatch, true>& patches,
	const RoutingPatch& patch)
{
	for (int32 i = 0; i < patches.CountItems(); i++) {
		if (*patches.ItemAt(i) == patch)
			return true;
	}
	return false;
}


static bool
same_patches(const BObjectList<RoutingPatch, true>& a,
	const BObjectList<RoutingPatch, true>& b)
{
	if (a.CountItems() != b.CountItems())
		return false;
	for (int32 i = 0; i < a.CountItems(); i++) {
		if (!has_patch(b, *a.ItemAt(i)))
			return false;
	}
	return true;
}


static bool
has_node(const BObjectList<RoutingNode, true>& nodes, const RoutingNode& node)
{
	for (int32 i = 0; i < nodes.CountItems(); i++) {
		if (*nodes.ItemAt(i) == node)
			return true;
	}
	return false;
}


bool
RoutingStore::operator==(const RoutingStore& other) const
{
	if (fAdded.CountItems() != other.fAdded.CountItems())
		return false;
	for (int32 i = 0; i < fAdded.CountItems(); i++) {
		if (!has_node(other.fAdded, *fAdded.ItemAt(i)))
			return false;
	}
	return same_patches(fConnect, other.fConnect)
		&& same_patches(fDisconnect, other.fDisconnect);
}


void
RoutingStore::Apply(RoutingNodeManager* manager) const
{
	if (manager == NULL)
		return;
	for (int32 i = 0; i < fAdded.CountItems(); i++)
		make_node(manager, *fAdded.ItemAt(i));
	// First the broken ones: a program that connected itself to the mixer
	// is free again for the connection the person made instead.
	for (int32 i = 0; i < fDisconnect.CountItems(); i++)
		break_patch(manager, *fDisconnect.ItemAt(i));
	for (int32 i = 0; i < fConnect.CountItems(); i++)
		make_patch(manager, *fConnect.ItemAt(i));
}


void
RoutingStore::MoveTo(const RoutingStore& target, RoutingNodeManager* manager)
{
	if (manager != NULL) {
		// Undo the changes that target does not have.
		for (int32 i = 0; i < fConnect.CountItems(); i++) {
			if (!has_patch(target.fConnect, *fConnect.ItemAt(i)))
				break_patch(manager, *fConnect.ItemAt(i));
		}
		for (int32 i = 0; i < fDisconnect.CountItems(); i++) {
			if (!has_patch(target.fDisconnect, *fDisconnect.ItemAt(i)))
				make_patch(manager, *fDisconnect.ItemAt(i));
		}
		for (int32 i = 0; i < fAdded.CountItems(); i++) {
			if (!has_node(target.fAdded, *fAdded.ItemAt(i)))
				release_node(manager, *fAdded.ItemAt(i));
		}
	}

	fAdded.MakeEmpty();
	for (int32 i = 0; i < target.fAdded.CountItems(); i++)
		fAdded.AddItem(new RoutingNode(*target.fAdded.ItemAt(i)));
	fConnect.MakeEmpty();
	fDisconnect.MakeEmpty();
	for (int32 i = 0; i < target.fConnect.CountItems(); i++)
		fConnect.AddItem(new RoutingPatch(*target.fConnect.ItemAt(i)));
	for (int32 i = 0; i < target.fDisconnect.CountItems(); i++)
		fDisconnect.AddItem(new RoutingPatch(*target.fDisconnect.ItemAt(i)));

	// and make those of target
	Apply(manager);
}


void
RoutingStore::_Copy(const RoutingStore& other)
{
	fAdded.MakeEmpty();
	for (int32 i = 0; i < other.fAdded.CountItems(); i++)
		fAdded.AddItem(new RoutingNode(*other.fAdded.ItemAt(i)));
	fConnect.MakeEmpty();
	fDisconnect.MakeEmpty();
	for (int32 i = 0; i < other.fConnect.CountItems(); i++)
		fConnect.AddItem(new RoutingPatch(*other.fConnect.ItemAt(i)));
	for (int32 i = 0; i < other.fDisconnect.CountItems(); i++)
		fDisconnect.AddItem(new RoutingPatch(*other.fDisconnect.ItemAt(i)));
	fShowAll = other.fShowAll;
	fViewState = other.fViewState;
}
