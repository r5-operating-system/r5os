/*
Open Tracker License

Terms and Conditions

Copyright (c) 1991-2000, Be Incorporated. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice applies to all licensees
and shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF TITLE, MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
BE INCORPORATED BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF, OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of Be Incorporated shall not be
used in advertising or otherwise to promote the sale, use or other dealings in
this Software without prior written authorization from Be Incorporated.

Tracker(TM), Be(R), BeOS(R), and BeIA(TM) are trademarks or registered trademarks
of Be Incorporated in the United States and other countries. Other brand product
names are registered trademarks or trademarks of their respective holders.
All rights reserved.
*/

//	Icon cache is used for drawing node icons; it caches icons
//	and reuses them for successive draws

#include <Debug.h>

#include "PoseList.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

#include <algorithm>


void
PoseList::_Index(BPose* pose) const
{
	if (!fIndexed)
		return;

	// a pose that is in the list twice is indexed once, and counted
	PoseNodes::iterator found = fPoseNodes.find(pose);
	if (found != fPoseNodes.end()) {
		found->second.count++;
		return;
	}

	Model* model = pose->TargetModel();
	ASSERT(model != NULL);
	fNodes.insert(NodeIndex::value_type(*model->NodeRef(), pose));
	IndexedPose indexed;
	indexed.node = *model->NodeRef();
	indexed.count = 1;
	fPoseNodes[pose] = indexed;
	if (model->IsSymLink())
		fLinks.push_back(pose);
}


void
PoseList::_Unindex(BPose* pose) const
{
	if (!fIndexed)
		return;

	PoseNodes::iterator found = fPoseNodes.find(pose);
	if (found == fPoseNodes.end())
		return;

	// another copy of the pose is still in the list
	if (--found->second.count > 0)
		return;

	std::pair<NodeIndex::iterator, NodeIndex::iterator> range
		= fNodes.equal_range(found->second.node);
	for (NodeIndex::iterator it = range.first; it != range.second; ++it) {
		if (it->second == pose) {
			fNodes.erase(it);
			break;
		}
	}
	fPoseNodes.erase(found);

	std::vector<BPose*>::iterator link = std::find(fLinks.begin(),
		fLinks.end(), pose);
	if (link != fLinks.end())
		fLinks.erase(link);
}


void
PoseList::_BuildIndex() const
{
	if (fIndexed)
		return;

	fIndexed = true;
	int32 count = CountItems();
	fNodes.reserve(count);
	fPoseNodes.reserve(count);
	for (int32 index = 0; index < count; index++)
		_Index(ItemAt(index));
}


// Of several matches, the one a walk of the list finds first. Returns its
// index in the list, or -1.
int32
PoseList::_FirstInListOrder(const std::vector<BPose*>& poses,
	int32* resultingIndex) const
{
	int32 first = -1;
	for (size_t i = 0; i < poses.size(); i++) {
		int32 index = IndexOf(poses[i]);
		if (index >= 0 && (first < 0 || index < first))
			first = index;
	}
	if (first >= 0 && resultingIndex != NULL)
		*resultingIndex = first;
	return first;
}
// SPDX-SnippetEnd


BPose*
PoseList::FindPose(const node_ref* node, int32* resultingIndex) const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	_BuildIndex();
	std::pair<NodeIndex::const_iterator, NodeIndex::const_iterator> range
		= fNodes.equal_range(*node);
	if (range.first == range.second)
		return NULL;

	std::vector<BPose*> matches;
	for (NodeIndex::const_iterator it = range.first; it != range.second; ++it)
		matches.push_back(it->second);
	if (matches.size() == 1 && resultingIndex == NULL)
		return matches[0];

	int32 index = _FirstInListOrder(matches, resultingIndex);
	return index >= 0 ? ItemAt(index) : NULL;
// SPDX-SnippetEnd
}



BPose*
PoseList::FindPose(const entry_ref* entry, int32* resultingIndex) const
{
	int32 count = CountItems();
	for (int32 index = 0; index < count; index++) {
		BPose* pose = ItemAt(index);
		ASSERT(pose->TargetModel());
		if (*pose->TargetModel()->EntryRef() == *entry) {
			if (resultingIndex != NULL)
				*resultingIndex = index;

			return pose;
		}
	}
	return NULL;
}


BPose*
PoseList::FindPose(const Model* model, int32* resultingIndex) const
{
	return FindPose(model->NodeRef(), resultingIndex);
}


BPose*
PoseList::DeepFindPose(const node_ref* node, int32* resultingIndex) const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// a pose of the node itself, or a symlink to it; only symlinks are
	// walked
	_BuildIndex();
	std::vector<BPose*> matches;
	std::pair<NodeIndex::const_iterator, NodeIndex::const_iterator> range
		= fNodes.equal_range(*node);
	for (NodeIndex::const_iterator it = range.first; it != range.second; ++it)
		matches.push_back(it->second);

	for (size_t i = 0; i < fLinks.size(); i++) {
		Model* model = fLinks[i]->TargetModel()->LinkTo();
		if (model != NULL && *model->NodeRef() == *node)
			matches.push_back(fLinks[i]);
	}

	if (matches.empty())
		return NULL;
	if (matches.size() == 1 && resultingIndex == NULL)
		return matches[0];

	int32 index = _FirstInListOrder(matches, resultingIndex);
	return index >= 0 ? ItemAt(index) : NULL;
// SPDX-SnippetEnd
}


PoseList*
PoseList::FindAllPoses(const node_ref* node) const
{
	PoseList *result = new PoseList(5);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// same order as the walk of the whole list did: the poses of the node
	// itself in reverse list order, then the symlinks in list order
	_BuildIndex();
	std::vector<std::pair<int32, BPose*> > direct;
	std::pair<NodeIndex::const_iterator, NodeIndex::const_iterator> range
		= fNodes.equal_range(*node);
	for (NodeIndex::const_iterator it = range.first; it != range.second; ++it)
		direct.push_back(std::make_pair(IndexOf(it->second), it->second));
	std::sort(direct.begin(), direct.end());
	for (size_t i = 0; i < direct.size(); i++)
		result->AddItem(direct[i].second, 0);

	std::vector<std::pair<int32, BPose*> > links;
	for (size_t i = 0; i < fLinks.size(); i++) {
		BPose* pose = fLinks[i];
		if (*pose->TargetModel()->NodeRef() == *node)
			continue;

		Model* model = pose->TargetModel()->LinkTo();
		if (model != NULL) {
			if (*model->NodeRef() == *node)
				links.push_back(std::make_pair(IndexOf(pose), pose));
			continue;
		}

		Model target(pose->TargetModel()->EntryRef(), true);
		if (*target.NodeRef() == *node)
			links.push_back(std::make_pair(IndexOf(pose), pose));
	}
	std::sort(links.begin(), links.end());
	for (size_t i = 0; i < links.size(); i++)
		result->AddItem(links[i].second);
// SPDX-SnippetEnd

	return result;
}


BPose*
PoseList::FindPoseByFileName(const char* name, int32* _index) const
{
	int32 count = CountItems();
	for (int32 index = 0; index < count; index++) {
		BPose* pose = ItemAt(index);
		ASSERT(pose->TargetModel());
		if (strcmp(pose->TargetModel()->EntryRef()->name, name) == 0) {
			if (_index != NULL)
				*_index = index;

			return pose;
		}
	}

	return NULL;
}
