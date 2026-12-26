/*
 * Copyright 2007, Ingo Weinhold, ingo_weinhold@gmx.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef _BFS_ADD_ON_H
#define _BFS_ADD_ON_H

/*
 * R5 changes in this file are MIT, like the original work. They are wrapped
 * in SPDX-Snippet markers, or marked "R5 (MIT)" on the line itself where they
 * sit inside an initializer. The copyright and license notice above still
 * cover the original work.
 */

#include <DiskSystemAddOn.h>


class BFSAddOn : public BDiskSystemAddOn {
public:
								BFSAddOn();
	virtual						~BFSAddOn();

	virtual	status_t			CreatePartitionHandle(
									BMutablePartition* partition,
									BPartitionHandle** handle);
	virtual	status_t			GetParameterEditor(
									B_PARAMETER_EDITOR_TYPE type,
									BPartitionParameterEditor** editor);

	virtual	bool				CanInitialize(
									const BMutablePartition* partition);
	virtual	status_t			ValidateInitialize(
									const BMutablePartition* partition,
									BString* name, const char* parameters);
	virtual	status_t			Initialize(BMutablePartition* partition,
									const char* name, const char* parameters,
									BPartitionHandle** handle);
};


class BFSPartitionHandle : public BPartitionHandle {
public:
								BFSPartitionHandle(
									BMutablePartition* partition);
								~BFSPartitionHandle();

			status_t			Init();

	virtual	uint32				SupportedOperations(uint32 mask);

	virtual	status_t			Repair(bool checkOnly);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	virtual	status_t			ValidateSetContentName(BString* name);
	virtual	status_t			SetContentName(const char* name);
// SPDX-SnippetEnd
};


#endif	// _BFS_ADD_ON_H
