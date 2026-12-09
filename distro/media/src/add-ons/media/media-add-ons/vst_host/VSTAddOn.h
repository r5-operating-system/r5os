/*
 * Copyright 2012, Gerasim Troeglazov (3dEyes**), 3dEyes@gmail.com.
 * All rights reserved.
 * Distributed under the terms of the MIT License.
 */

#ifndef __VST_ADDON_H__
#define __VST_ADDON_H__

#include <MediaAddOn.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <List.h>
#include <StringList.h>
// SPDX-SnippetEnd
#include "VSTHost.h"

class VSTAddOn : public BMediaAddOn {
public:
	virtual		 			~VSTAddOn();
	explicit 				VSTAddOn(image_id image);
	virtual		status_t 	InitCheck(const char** text);
	virtual		int32 		CountFlavors();
	virtual		status_t 	GetFlavorAt(int32 idx, const flavor_info** info);
	virtual		BMediaNode* InstantiateNodeFor(const flavor_info* info, BMessage* config,
							status_t* err);
	virtual		status_t 	GetConfigurationFor(BMediaNode* node, BMessage* message);
	virtual		bool 		WantsAutoStart();
	virtual		status_t 	AutoStart(int count, BMediaNode** node,	int32* id, bool* more);
private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Names only: a plug-in is loaded when a node is made, in the program
	// that asks (root services audit R16d).
				void		ScanPluginsFolder(const char* path, int32 depth);
				status_t	FindPlugin(const char* name, BString& path);

				BStringList	fNames;
				BStringList	fPaths;
				BList		fFlavors;
					// flavor_info*
				media_format fFormat;
// SPDX-SnippetEnd
};

#endif //__VST_ADDON_H__
