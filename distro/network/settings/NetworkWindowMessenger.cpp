/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include <Messenger.h>

#include "NetworkWindow.h"


// Where BNetworkSettingsItem::NotifySettingsUpdated() reports a changed item
// (NetworkWindow.h). The program that shows the add-ons sets it: in R5 the
// Discovery page of Settings.
BMessenger gNetworkWindow;
