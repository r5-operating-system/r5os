/*
 * Copyright 2008, François Revol, revol@free.fr. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef SYSTEM_INFO_HANDLER_H
#define SYSTEM_INFO_HANDLER_H


#include <Handler.h>
#include <String.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <SensorRoster.h>
// SPDX-SnippetEnd


class SystemInfoHandler : public BHandler {
public:
						SystemInfoHandler();
	virtual				~SystemInfoHandler();

	virtual	status_t	Archive(BMessage* data, bool deep = true) const;

			void		StartWatching();
			void		StopWatching();

			void		MessageReceived(BMessage* message);

			uint32		RunningApps() const;
			uint32		ClipboardSize() const;
			uint32		ClipboardTextSize() const;
			uint32		MediaNodes() const;
			uint32		MediaConnections() const;
			uint32		MediaBuffers() const;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// A replicant in another program (Tracker) must not start a
			// Media Kit roster of its own: its looper would outlive the
			// add-on image when the replicant is removed (F5).
			void		SetMayStartMediaRoster(bool mayStart);

			// The sensors, as BSensorRoster found them when this handler
			// was made (docs/design/GPU-SENSORS.md). NULL without the
			// Power Kit.
	const	BSensorRoster* Sensors() const;
// SPDX-SnippetEnd

private:
			void		_UpdateClipboardData();

	uint32				fRunningApps;
	uint32				fClipboardSize;
	uint32				fClipboardTextSize;
	uint32				fMediaNodes;
	uint32				fMediaConnections;
	uint32				fMediaBuffers;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BSensorRoster*		fSensors;
	bool				fMayStartMediaRoster;
// SPDX-SnippetEnd
};

#endif	// SYSTEM_INFO_HANDLER_H
