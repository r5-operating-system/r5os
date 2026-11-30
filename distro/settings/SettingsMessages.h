/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETTINGS_MESSAGES_H
#define R5_SETTINGS_MESSAGES_H


#include <SupportDefs.h>


const uint32 kMsgOpenHome = 'r5sh';
const uint32 kMsgOpenCategory = 'r5sy';
const uint32 kMsgOpenPage = 'r5sp';
const uint32 kMsgGoBack = 'r5sb';
const uint32 kMsgSearch = 'r5ss';
const uint32 kMsgSave = 'r5sv';
const uint32 kMsgRevert = 'r5sr';
const uint32 kMsgDefaults = 'r5sd';
const uint32 kMsgModuleChanged = 'r5sm';
const uint32 kMsgLockButton = 'r5sl';
const uint32 kMsgLockTick = 'r5st';
const uint32 kMsgRefreshPage = 'r5rf';
// The arguments after "--page <id>" on the command line ("args", strings),
// for that page's view, after the page is shown. The Printers page takes
// "--printer <name>" and "--add <transport> <port>" (a notification).
const uint32 kMsgPageArguments = 'r5pa';
// The desktop colour changed outside Settings (a colour dropped on the
// desktop in Tracker). Carries "RGBColor" (B_RGB_COLOR_TYPE).
const uint32 kMsgDesktopColorChanged = 'r5dc';


#endif
