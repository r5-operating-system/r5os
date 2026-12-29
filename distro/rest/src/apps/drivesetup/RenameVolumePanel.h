/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef RENAME_VOLUME_PANEL_H
#define RENAME_VOLUME_PANEL_H


#include "ChangeParametersPanel.h"


/*!	Asks for a new name for the file system on a partition that is not
	mounted (BPartition::SetContentName()). Built like
	CreateParametersPanel: a ChangeParametersPanel with its own controls,
	here only the name.
*/
class RenameVolumePanel : public ChangeParametersPanel {
public:
								RenameVolumePanel(BWindow* window,
									BPartition* partition);
	virtual						~RenameVolumePanel();

			status_t			Go(BString& name);
};


#endif // RENAME_VOLUME_PANEL_H
