/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "RenameVolumePanel.h"

#include <Button.h>
#include <Catalog.h>
#include <MenuField.h>
#include <Partition.h>
#include <PopUpMenu.h>
#include <String.h>
#include <TextControl.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RenameVolumePanel"


RenameVolumePanel::RenameVolumePanel(BWindow* window, BPartition* partition)
	:
	ChangeParametersPanel(window)
{
	SetTitle(B_TRANSLATE("Rename volume"));

	fNameTextControl = new BTextControl("Name Control",
		B_TRANSLATE("Volume name:"), partition->ContentName().String(), NULL);
	fSupportsName = partition->CanSetContentName();

	// No type to choose: an empty menu, which AddControls() leaves out.
	fTypePopUpMenu = new BPopUpMenu("Partition Type");
	fTypeMenuField = new BMenuField(B_TRANSLATE("Partition type:"),
		fTypePopUpMenu);
	fSupportsType = false;

	fOkButton->SetLabel(B_TRANSLATE("Rename"));

	// The file system's own add-on has no editor for this, so only the name
	// is shown; the partition's parent is not asked for its properties.
	Init(B_PROPERTIES_PARAMETER_EDITOR, partition->ContentType(), partition);
}


RenameVolumePanel::~RenameVolumePanel()
{
	// Go() reads the type menu, so it exists, but it is never added to the
	// window, which therefore does not delete it. The field owns its menu.
	if (fTypeMenuField->Parent() == NULL)
		delete fTypeMenuField;
}


status_t
RenameVolumePanel::Go(BString& name)
{
	BString type, parameters;
	return ChangeParametersPanel::Go(name, type, parameters);
}
